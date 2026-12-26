#include <algorithm>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../url_opener.h"
#include "../shared/protocol_link_utils.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace nativeapi {
namespace {

UrlOpenResult Failure(const std::string& message) {
  return {false, UrlOpenErrorCode::kInvocationFailed, message};
}

UrlOpenResult Success() {
  return {true, UrlOpenErrorCode::kNone, {}};
}

std::string Link(const std::string& raw) {
  std::string link = detail::TrimUri(raw);
  if (link.empty())
    return {};
  auto colon = link.find(':');
  if (colon == link.npos)
    return link;
  std::transform(link.begin(), link.begin() + colon, link.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return link;
}

napi_value Text(napi_env env, const std::string& text) {
  napi_value value = nullptr;
  napi_create_string_utf8(env, text.data(), text.size(), &value);
  return value;
}

std::string Error(napi_env env, napi_value value) {
  napi_value code_value = nullptr;
  int32_t code = 0;
  napi_valuetype type = napi_undefined;
  napi_typeof(env, value, &type);
  if (type == napi_number)
    napi_get_value_int32(env, value, &code);
  else if (ohos::js::Property(env, value, "code", code_value))
    napi_get_value_int32(env, code_value, &code);
  std::string message = ohos::js::ErrorMessage(env, value);
  return "System URL dispatch failed (" + std::to_string(code) + "): " + message;
}

bool HasFunctionProperty(napi_env env, napi_value object, const char* name, napi_value& out) {
  napi_valuetype type = napi_undefined;
  if (!ohos::js::Property(env, object, name, out) || !out ||
      napi_typeof(env, out, &type) != napi_ok || type != napi_function) {
    ohos::js::ClearException(env);
    out = nullptr;
    return false;
  }
  return true;
}

bool ValidLink(napi_env env, const std::string& link) {
  const auto scheme = detail::ExtractUriScheme(link);
  if (!scheme)
    return false;
  if (*scheme == "http" || *scheme == "https") {
    napi_value module = nullptr, constructor = nullptr, parsed = nullptr;
    auto input = Text(env, link);
    if (!ohos::js::Module(env, "@ohos.url", module) ||
        !ohos::js::Property(env, module, "URL", constructor) ||
        napi_new_instance(env, constructor, 1, &input, &parsed) != napi_ok) {
      ohos::js::ClearException(env);
      return false;
    }
    return !ohos::js::StringProperty(env, parsed, "hostname").empty();
  }
  return true;
}

struct AsyncOpenState {
  std::atomic<bool> completed{false};
  std::function<void(const UrlOpenResult&)> callback;

  void Complete(UrlOpenResult result) {
    if (completed.exchange(true, std::memory_order_acq_rel))
      return;
    auto cb = std::move(callback);
    callback = {};
    if (!cb)
      return;
    try {
      cb(result);
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_ERROR("UrlOpener", "OpenAsync callback threw: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_ERROR("UrlOpener", "OpenAsync callback threw an unknown exception");
    }
  }
};

bool AttachOpenPromise(napi_env env,
                       napi_value promise,
                       const std::shared_ptr<AsyncOpenState>& state) {
  if (!ohos::js::IsPromise(env, promise)) {
    state->Complete(Failure("System URL dispatch did not return a Promise"));
    return false;
  }

  const bool attached = ohos::AttachPromiseCallbacks(
      env, promise,
      [state](napi_env, napi_value) { state->Complete(Success()); },
      [state](napi_env callback_env, napi_value reason) {
        const auto detail = Error(callback_env, reason);
        NATIVEAPI_LOG_WARN("UrlOpener", detail);
        state->Complete(Failure(detail));
      },
      [state]() {
        state->Complete(
            Failure("URL dispatch was cancelled because the UIAbility or environment was destroyed"));
      });
  if (!attached) {
    state->Complete(Failure("Failed to attach Promise callbacks for URL dispatch"));
    return false;
  }
  return true;
}

void ReportSyncCallError(napi_env env,
                         const char* method_name,
                         const std::shared_ptr<AsyncOpenState>& state) {
  bool pending = false;
  napi_value exception = nullptr;
  if (napi_is_exception_pending(env, &pending) == napi_ok && pending &&
      napi_get_and_clear_last_exception(env, &exception) == napi_ok && exception) {
    const auto detail = Error(env, exception);
    NATIVEAPI_LOG_ERROR("UrlOpener", detail);
    state->Complete(Failure(detail));
    return;
  }
  ohos::js::ClearException(env);
  const std::string fallback = std::string(method_name) + " invocation failed";
  NATIVEAPI_LOG_ERROR("UrlOpener", fallback);
  state->Complete(Failure(fallback));
}

void StartAsyncViaStartAbility(napi_env env,
                               napi_value context,
                               const std::string& link,
                               const std::shared_ptr<AsyncOpenState>& state) {
  napi_value method = nullptr;
  if (!HasFunctionProperty(env, context, "startAbility", method)) {
    state->Complete(Failure("UIAbilityContext.startAbility is unavailable"));
    return;
  }

  napi_value want = nullptr;
  if (napi_create_object(env, &want) != napi_ok ||
      napi_set_named_property(env, want, "uri", Text(env, link)) != napi_ok ||
      napi_set_named_property(env, want, "action", Text(env, "ohos.want.action.viewData")) !=
          napi_ok) {
    ohos::js::ClearException(env);
    state->Complete(Failure("Failed to construct Want for startAbility"));
    return;
  }

  napi_value promise = nullptr;
  napi_value argv[] = {want};
  if (napi_call_function(env, context, method, 1, argv, &promise) != napi_ok) {
    ReportSyncCallError(env, "startAbility", state);
    return;
  }

  (void)AttachOpenPromise(env, promise, state);
}

void StartAsyncOnUiThread(napi_env env,
                          napi_value context,
                          const std::string& link,
                          const std::shared_ptr<AsyncOpenState>& state) {
  if (!ValidLink(env, link)) {
    state->Complete(Failure("Cannot dispatch URL: invalid link"));
    return;
  }

  const auto scheme = detail::ExtractUriScheme(link);
  const bool prefer_start_ability = scheme && detail::IsNonAuthoritySystemScheme(*scheme);

  napi_value open_link_method = nullptr;
  if (!prefer_start_ability && HasFunctionProperty(env, context, "openLink", open_link_method)) {
    napi_value link_value = Text(env, link);
    napi_value promise = nullptr;
    napi_value argv[] = {link_value};
    if (napi_call_function(env, context, open_link_method, 1, argv, &promise) != napi_ok) {
      ReportSyncCallError(env, "openLink", state);
      return;
    }
    (void)AttachOpenPromise(env, promise, state);
    return;
  }

  StartAsyncViaStartAbility(env, context, link, state);
}

struct Dispatch : std::enable_shared_from_this<Dispatch> {
  std::mutex mutex;
  std::condition_variable changed;
  bool done = false, cleanup_hook = false;
  napi_env env = nullptr;
  UrlOpenResult result = Failure("System URL dispatch did not complete");

  void Finish(UrlOpenResult value) {
    // SDK callbacks and environment cleanup run on the owning UI thread.
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (done)
        return;
    }
    if (cleanup_hook) {
      cleanup_hook = false;
      napi_remove_env_cleanup_hook(env, Cleanup, this);
    }
    {
      std::lock_guard<std::mutex> lock(mutex);
      result = std::move(value);
      done = true;
    }
    changed.notify_all();
  }
  static void Cleanup(void* data) {
    auto self = static_cast<Dispatch*>(data)->shared_from_this();
    self->cleanup_hook = false;
    self->Finish(Failure("URL dispatch UI environment was destroyed"));
  }
  static napi_value Completed(napi_env env, napi_callback_info info) {
    size_t count = 1;
    napi_value error = nullptr, ignored = nullptr;
    void* data = nullptr;
    napi_get_cb_info(env, info, &count, &error, nullptr, &data);
    auto self = *static_cast<std::shared_ptr<Dispatch>*>(data);
    try {
      napi_valuetype type = napi_undefined;
      napi_value null_value = nullptr, code_value = nullptr;
      bool is_null = false;
      napi_get_null(env, &null_value);
      if (count && error) {
        napi_typeof(env, error, &type);
        napi_strict_equals(env, error, null_value, &is_null);
      }
      int32_t code = -1;
      bool zero =
          type == napi_number && napi_get_value_int32(env, error, &code) == napi_ok && code == 0;
      if (type == napi_object && !is_null && ohos::js::Property(env, error, "code", code_value))
        zero = napi_get_value_int32(env, code_value, &code) == napi_ok && code == 0;
      if (type == napi_undefined || is_null || zero) {
        self->Finish(Success());
      } else {
        auto detail = Error(env, error);
        NATIVEAPI_LOG_WARN("UrlOpener", detail);
        self->Finish(Failure(detail));
      }
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_ERROR("UrlOpener", "Completed callback threw: " << e.what());
      self->Finish(Failure("Could not process the URL dispatch result"));
    } catch (...) {
      NATIVEAPI_LOG_ERROR("UrlOpener", "Completed callback threw an unknown exception");
      self->Finish(Failure("Could not process the URL dispatch result"));
    }
    napi_get_undefined(env, &ignored);
    return ignored;
  }
  bool Start(napi_env environment, napi_value context, const std::string& link) {
    env = environment;
    napi_value want = nullptr, callback = nullptr, method = nullptr, ignored = nullptr;
    if (!ValidLink(env, link) || napi_create_object(env, &want) != napi_ok ||
        napi_set_named_property(env, want, "uri", Text(env, link)) != napi_ok ||
        napi_set_named_property(env, want, "action", Text(env, "ohos.want.action.viewData")) !=
            napi_ok ||
        !ohos::js::Property(env, context, "startAbility", method) ||
        napi_add_env_cleanup_hook(env, Cleanup, this) != napi_ok)
      return false;
    cleanup_hook = true;
    auto* holder = new std::shared_ptr<Dispatch>(shared_from_this());
    if (napi_create_function(env, "nativeapi.urlDispatch", NAPI_AUTO_LENGTH, Completed, holder,
                             &callback) != napi_ok) {
      delete holder;
      return false;
    }
    if (napi_add_finalizer(
            env, callback, holder,
            [](napi_env, void* data, void*) {
              delete static_cast<std::shared_ptr<Dispatch>*>(data);
            },
            nullptr, nullptr) != napi_ok) {
      delete holder;
      return false;
    }
    napi_value arguments[] = {want, callback};
    if (napi_call_function(env, context, method, 2, arguments, &ignored) != napi_ok) {
      bool pending = false;
      napi_is_exception_pending(env, &pending);
      napi_value error = nullptr;
      if (pending && napi_get_and_clear_last_exception(env, &error) == napi_ok) {
        auto detail = Error(env, error);
        NATIVEAPI_LOG_ERROR("UrlOpener", detail);
        Finish(Failure(detail));
      } else {
        NATIVEAPI_LOG_ERROR("UrlOpener", "startAbility call failed");
      }
      return false;
    }
    return true;
  }
};

class OhosUrlOpenerImpl final : public UrlOpener::Impl {
 public:
  bool IsSupported() const override {
    bool supported = false;
    ohos::WithContext([&](napi_env env, napi_value context) {
      napi_value method = nullptr;
      supported = HasFunctionProperty(env, context, "openLink", method) ||
                  HasFunctionProperty(env, context, "startAbility", method);
    });
    return supported;
  }

  bool CanOpen(const std::string& raw) const override {
    bool supported = false;
    const auto link = Link(raw);
    ohos::WithContext([&](napi_env env, napi_value) {
      napi_value module = nullptr, value = nullptr;
      if (ValidLink(env, link) && ohos::js::Module(env, "@ohos.bundle.bundleManager", module) &&
          ohos::js::Call(env, module, "canOpenLink", {Text(env, link)}, value))
        napi_get_value_bool(env, value, &supported);
    });
    return supported;
  }

  UrlOpenResult Open(const std::string& raw) const override {
    try {
      if (IsMainThread())
        return Failure(
            "Open URLs from a worker or use OpenAsync(); the ArkTS UI thread must remain responsive");
      auto session = std::make_shared<Dispatch>();
      const auto link = Link(raw);
      if (!ohos::RunSync([&] {
            const bool attached = ohos::WithContext([&](napi_env env, napi_value context) {
              if (!session->Start(env, context, link))
                session->Finish(
                    Failure("Cannot dispatch URL: invalid link or SDK invocation failure"));
            });
            if (!attached)
              session->Finish(Failure("The URL dispatch UIAbilityContext is not attached"));
          }))
        return Failure("The URL dispatch UI host is not initialized or is shutting down");
      std::unique_lock<std::mutex> lock(session->mutex);
      session->changed.wait(lock, [&] { return session->done; });
      return session->result;
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_ERROR("UrlOpener", "Open threw: " << e.what());
      return Failure("Unexpected URL dispatch failure");
    } catch (...) {
      NATIVEAPI_LOG_ERROR("UrlOpener", "Open threw an unknown exception");
      return Failure("Unexpected URL dispatch failure");
    }
  }

  void OpenAsync(const std::string& raw,
                 std::function<void(const UrlOpenResult&)> callback) const override {
    auto state = std::make_shared<AsyncOpenState>();
    state->callback = std::move(callback);
    const auto link = Link(raw);

    const bool posted = ohos::Post([state, link] {
      const bool attached = ohos::WithContext([&](napi_env env, napi_value context) {
        StartAsyncOnUiThread(env, context, link, state);
      });
      if (!attached) {
        state->Complete(Failure("The URL dispatch UIAbilityContext is not attached"));
      }
    });

    if (!posted) {
      state->Complete(Failure("The URL dispatch UI host is not initialized or is shutting down"));
    }
  }
};

}  // namespace

UrlOpener::UrlOpener() : pimpl_(std::make_unique<OhosUrlOpenerImpl>()) {}

UrlOpener::~UrlOpener() = default;

}  // namespace nativeapi
