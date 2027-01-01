#include "web_auth_session.h"

#include <atomic>
#include <exception>
#include <mutex>
#include <optional>
#include <utility>

#include "foundation/dispatcher.h"
#include "foundation/log.h"
#include "web_auth_session_dispatch.h"

namespace nativeapi {
namespace detail {
namespace {

std::mutex g_coordinator_mutex;
std::shared_ptr<WebAuthActiveRun> g_active_run;
uint64_t g_next_session_id = 0;

std::mutex g_override_mutex;
std::optional<WebAuthPlatformOverride> g_platform_override;

void InvokeUserCallbackSafely(std::function<void(const WebAuthResult&)> callback,
                              WebAuthResult result) {
  if (!callback) {
    return;
  }
  try {
    callback(result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("WebAuthSession", "Completion callback threw: " << e.what());
  } catch (...) {
    NATIVEAPI_LOG_ERROR("WebAuthSession", "Completion callback threw an unknown exception");
  }
}

void DeliverResult(std::function<void(const WebAuthResult&)> callback,
                   WebAuthResult result,
                   bool prefer_async_delivery) {
  if (!callback) {
    return;
  }
  if (prefer_async_delivery && IsMainThreadDispatchSupported() && !IsMainThread()) {
    auto shared_cb =
        std::make_shared<std::function<void(const WebAuthResult&)>>(std::move(callback));
    // Keep the original result intact for inline delivery if dispatch is rejected.
    if (RunOnMainThread([shared_cb, result]() mutable {
          InvokeUserCallbackSafely(std::move(*shared_cb), std::move(result));
        })) {
      return;
    }
    InvokeUserCallbackSafely(std::move(*shared_cb), std::move(result));
    return;
  }
  InvokeUserCallbackSafely(std::move(callback), std::move(result));
}

bool QueryPlatformSupported() {
  std::function<bool()> fn;
  {
    std::lock_guard<std::mutex> lock(g_override_mutex);
    if (g_platform_override && g_platform_override->is_supported) {
      fn = g_platform_override->is_supported;
    }
  }
  if (fn) {
    return fn();
  }
  return web_auth_platform::IsSupported();
}

bool QueryPlatformEphemeralSupported() {
  std::function<bool()> fn;
  {
    std::lock_guard<std::mutex> lock(g_override_mutex);
    if (g_platform_override && g_platform_override->is_ephemeral_supported) {
      fn = g_platform_override->is_ephemeral_supported;
    }
  }
  if (fn) {
    return fn();
  }
  return web_auth_platform::IsEphemeralSupported();
}

bool InvokePlatformStart(const WebAuthStartRequest& request,
                         std::shared_ptr<WebAuthActiveRun> run,
                         WebAuthResult& sync_failure) {
  std::function<bool(const WebAuthStartRequest&, std::shared_ptr<WebAuthActiveRun>, WebAuthResult&)>
      fn;
  {
    std::lock_guard<std::mutex> lock(g_override_mutex);
    if (g_platform_override && g_platform_override->start) {
      fn = g_platform_override->start;
    }
  }
  if (fn) {
    return fn(request, std::move(run), sync_failure);
  }
  return web_auth_platform::Start(request, std::move(run), sync_failure);
}

void ClearGlobalActiveIfMatches(uint64_t session_id) {
  std::lock_guard<std::mutex> lock(g_coordinator_mutex);
  if (g_active_run && g_active_run->Id() == session_id) {
    g_active_run.reset();
  }
}

}  // namespace

WebAuthActiveRun::WebAuthActiveRun(uint64_t id,
                                   std::function<void(const WebAuthResult&)> callback,
                                   std::function<void()> on_settled_internal)
    : id_(id),
      callback_(std::move(callback)),
      on_settled_internal_(std::move(on_settled_internal)) {}

void WebAuthActiveRun::SetPlatformCancel(std::function<void()> cancel_fn) {
  bool already_settled = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (settled_.load(std::memory_order_acquire)) {
      already_settled = true;
    } else {
      platform_cancel_ = std::move(cancel_fn);
    }
  }
  if (already_settled && cancel_fn) {
    try {
      cancel_fn();
    } catch (...) {
    }
  }
}

bool WebAuthActiveRun::Complete(WebAuthResult result,
                                bool invoke_platform_cancel,
                                bool prefer_async_delivery) {
  if (settled_.exchange(true, std::memory_order_acq_rel)) {
    return false;
  }

  std::function<void(const WebAuthResult&)> cb;
  std::function<void()> internal_cleanup;
  std::function<void()> cancel_fn;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    cb = std::move(callback_);
    internal_cleanup = std::move(on_settled_internal_);
    cancel_fn = std::move(platform_cancel_);
  }

  ClearGlobalActiveIfMatches(id_);

  if (internal_cleanup) {
    try {
      internal_cleanup();
    } catch (...) {
    }
  }

  if (invoke_platform_cancel && cancel_fn) {
    try {
      cancel_fn();
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_WARN("WebAuthSession", "Platform cancel threw: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_WARN("WebAuthSession", "Platform cancel threw an unknown exception");
    }
  }

  DeliverResult(std::move(cb), std::move(result), prefer_async_delivery);
  return true;
}

void SetWebAuthPlatformOverrideForTesting(const WebAuthPlatformOverride* override_ops) {
  std::lock_guard<std::mutex> lock(g_override_mutex);
  if (override_ops) {
    g_platform_override = *override_ops;
  } else {
    g_platform_override.reset();
  }
}

}  // namespace detail

class WebAuthSession::Impl {
 public:
  struct State : public std::enable_shared_from_this<State> {
    State(std::string auth_url, std::string callback_scheme)
        : auth_url_(std::move(auth_url)), callback_scheme_(std::move(callback_scheme)) {}

    std::string GetAuthUrl() const {
      std::lock_guard<std::mutex> lock(mutex_);
      return auth_url_;
    }

    std::string GetCallbackScheme() const {
      std::lock_guard<std::mutex> lock(mutex_);
      return callback_scheme_;
    }

    void SetCallbackHttpsTarget(const std::string& host, const std::string& path) {
      std::lock_guard<std::mutex> lock(mutex_);
      if (active_run_ && !active_run_->IsSettled()) {
        return;
      }
      callback_https_host_ = host;
      callback_https_path_ = host.empty() ? std::string{} : path;
    }

    std::string GetCallbackHttpsHost() const {
      std::lock_guard<std::mutex> lock(mutex_);
      return callback_https_host_;
    }

    std::string GetCallbackHttpsPath() const {
      std::lock_guard<std::mutex> lock(mutex_);
      return callback_https_path_;
    }

    void SetPrefersEphemeral(bool is_ephemeral) {
      std::lock_guard<std::mutex> lock(mutex_);
      if (active_run_ && !active_run_->IsSettled()) {
        return;
      }
      prefers_ephemeral_ = is_ephemeral;
    }

    bool PrefersEphemeral() const {
      std::lock_guard<std::mutex> lock(mutex_);
      return prefers_ephemeral_;
    }

    void SetParentWindow(std::shared_ptr<Window> window) {
      std::lock_guard<std::mutex> lock(mutex_);
      if (active_run_ && !active_run_->IsSettled()) {
        return;
      }
      parent_window_ = std::move(window);
    }

    std::shared_ptr<Window> GetParentWindow() const {
      std::lock_guard<std::mutex> lock(mutex_);
      return parent_window_;
    }

    bool IsActive() const {
      std::lock_guard<std::mutex> lock(mutex_);
      return active_run_ && !active_run_->IsSettled();
    }

    bool Start(std::function<void(const WebAuthResult&)> callback) {
      auto fail_immediately = [&](WebAuthStatus status, std::string message) -> bool {
        WebAuthResult result;
        result.status = status;
        result.error_message = std::move(message);
        detail::DeliverResult(std::move(callback), std::move(result), false);
        return false;
      };

      if (!detail::QueryPlatformSupported()) {
        return fail_immediately(WebAuthStatus::BrowserUnavailable,
                                "WebAuthSession is not supported on this platform.");
      }

      detail::WebAuthStartRequest request;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        request.auth_url = auth_url_;
        request.callback_scheme = callback_scheme_;
        request.callback_https_host = callback_https_host_;
        request.callback_https_path = callback_https_path_;
        request.prefers_ephemeral = prefers_ephemeral_;
        request.parent_window = parent_window_;
      }

      if (!detail::ValidateWebAuthUrl(request.auth_url)) {
        return fail_immediately(
            WebAuthStatus::InvalidUrl,
            "Invalid auth_url: expected an http:// or https:// URL with a host.");
      }

      std::string target_error;
      if (!detail::BuildWebAuthCallbackTarget(request.callback_scheme, request.callback_https_host,
                                              request.callback_https_path, request.callback_target,
                                              target_error)) {
        return fail_immediately(WebAuthStatus::InvalidUrl, std::move(target_error));
      }

      std::shared_ptr<detail::WebAuthActiveRun> run;
      uint64_t session_id = 0;
      {
        std::lock_guard<std::mutex> global_lock(detail::g_coordinator_mutex);
        if (detail::g_active_run && !detail::g_active_run->IsSettled()) {
          session_id = 0;
        } else {
          session_id = ++detail::g_next_session_id;
          request.session_id = session_id;
          std::weak_ptr<State> weak_self = shared_from_this();
          run = std::make_shared<detail::WebAuthActiveRun>(
              session_id, std::move(callback), [weak_self, session_id]() {
                if (auto self = weak_self.lock()) {
                  self->ClearLocalActiveIfMatches(session_id);
                }
              });
          detail::g_active_run = run;
          {
            std::lock_guard<std::mutex> local_lock(mutex_);
            active_run_ = run;
          }
        }
      }

      if (session_id == 0) {
        return fail_immediately(WebAuthStatus::SessionAlreadyActive,
                                "Another WebAuthSession is already active.");
      }

      WebAuthResult sync_failure;
      sync_failure.status = WebAuthStatus::Failed;
      sync_failure.error_message = "Failed to start WebAuthSession.";

      bool started = false;
      try {
        started = detail::InvokePlatformStart(request, run, sync_failure);
      } catch (const std::exception& e) {
        sync_failure.status = WebAuthStatus::Failed;
        sync_failure.error_message = e.what();
        started = false;
      } catch (...) {
        sync_failure.status = WebAuthStatus::Failed;
        sync_failure.error_message = "Unexpected exception while starting WebAuthSession.";
        started = false;
      }

      if (!started) {
        if (sync_failure.status == WebAuthStatus::Completed) {
          sync_failure.status = WebAuthStatus::Failed;
        }
        run->Complete(std::move(sync_failure), /*invoke_platform_cancel=*/true,
                      /*prefer_async_delivery=*/false);
        return false;
      }
      return true;
    }

    void Cancel() {
      std::shared_ptr<detail::WebAuthActiveRun> run;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        run = active_run_;
      }
      if (!run || run->IsSettled()) {
        return;
      }
      WebAuthResult canceled;
      canceled.status = WebAuthStatus::UserCanceled;
      canceled.error_message = "Authentication session was canceled.";
      run->Complete(std::move(canceled), /*invoke_platform_cancel=*/true,
                    /*prefer_async_delivery=*/false);
    }

   private:
    void ClearLocalActiveIfMatches(uint64_t session_id) {
      std::lock_guard<std::mutex> lock(mutex_);
      if (active_run_ && active_run_->Id() == session_id) {
        active_run_.reset();
      }
    }

    mutable std::mutex mutex_;
    std::string auth_url_;
    std::string callback_scheme_;
    std::string callback_https_host_;
    std::string callback_https_path_;
    bool prefers_ephemeral_ = false;
    std::shared_ptr<Window> parent_window_;
    std::shared_ptr<detail::WebAuthActiveRun> active_run_;
  };

  Impl(std::string auth_url, std::string callback_scheme)
      : state_(std::make_shared<State>(std::move(auth_url), std::move(callback_scheme))) {}

  ~Impl() {
    if (state_) {
      state_->Cancel();
    }
  }

  std::shared_ptr<State> state_;
};

bool WebAuthSession::IsSupported() {
  return detail::QueryPlatformSupported();
}

bool WebAuthSession::IsEphemeralSupported() {
  return detail::QueryPlatformEphemeralSupported();
}

WebAuthSession::WebAuthSession(const std::string& auth_url, const std::string& callback_scheme)
    : pimpl_(std::make_unique<Impl>(auth_url, callback_scheme)) {}

WebAuthSession::~WebAuthSession() = default;

std::string WebAuthSession::GetAuthUrl() const {
  return pimpl_->state_->GetAuthUrl();
}

std::string WebAuthSession::GetCallbackScheme() const {
  return pimpl_->state_->GetCallbackScheme();
}

void WebAuthSession::SetCallbackHttpsTarget(const std::string& host, const std::string& path) {
  pimpl_->state_->SetCallbackHttpsTarget(host, path);
}

std::string WebAuthSession::GetCallbackHttpsHost() const {
  return pimpl_->state_->GetCallbackHttpsHost();
}

std::string WebAuthSession::GetCallbackHttpsPath() const {
  return pimpl_->state_->GetCallbackHttpsPath();
}

void WebAuthSession::SetPrefersEphemeral(bool is_ephemeral) {
  pimpl_->state_->SetPrefersEphemeral(is_ephemeral);
}

bool WebAuthSession::PrefersEphemeral() const {
  return pimpl_->state_->PrefersEphemeral();
}

void WebAuthSession::SetParentWindow(std::shared_ptr<Window> window) {
  pimpl_->state_->SetParentWindow(std::move(window));
}

std::shared_ptr<Window> WebAuthSession::GetParentWindow() const {
  return pimpl_->state_->GetParentWindow();
}

bool WebAuthSession::IsActive() const {
  return pimpl_->state_->IsActive();
}

bool WebAuthSession::Start(std::function<void(const WebAuthResult&)> callback) {
  return pimpl_->state_->Start(std::move(callback));
}

void WebAuthSession::Cancel() {
  pimpl_->state_->Cancel();
}

}  // namespace nativeapi
