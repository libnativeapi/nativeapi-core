#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../notification_manager.h"
#include "../notification_utils.h"
#include "ohos_napi.h"
#include "ohos_notifications.h"
#include "ohos_runtime.h"

namespace nativeapi {
namespace {

constexpr int kNotificationId = 0x4e41;
constexpr const char* kArgumentKey = "nativeapi.notification.argument";
constexpr const char* kTagKey = "nativeapi.notification.tag";
constexpr const char* kActionIndexKey = "nativeapi.notification.action_index";
constexpr const char* kPayloadKey = "nativeapi.notification.payload";
constexpr size_t kMaxPendingActivations = 64;
constexpr size_t kMaxOhosActions = 3;

struct PendingActivation {
  std::string argument;
  std::string tag;
  int action_index = -1;
  std::string payload;
};

struct Registration {
  std::mutex mutex;
  bool registered = false;
  bool permission_requested = false;
  uint64_t generation = 0;
  std::string error;
  std::unordered_map<std::string, NotificationChannel> channels;
  std::unordered_set<std::string> active_tags;
  struct PendingTimer {
    uint64_t generation = 0;
    std::shared_ptr<std::atomic<bool>> cancelled;
  };
  uint64_t timer_generation = 0;
  std::unordered_map<std::string, PendingTimer> timers;
};

struct ActivationHub {
  napi_env env = nullptr;
  std::shared_ptr<Registration>* cleanup_data = nullptr;
  std::function<void(std::unique_ptr<NotificationEvent>)> deliver;
  std::deque<PendingActivation> pending;
  bool initialized_once = false;
};

// UI-thread only; outlives the manager's static destruction.
ActivationHub& Hub() {
  static auto* hub = new ActivationHub;
  return *hub;
}

void CancelAllTimersLocked(Registration& reg) {
  for (auto& entry : reg.timers) {
    if (entry.second.cancelled)
      entry.second.cancelled->store(true, std::memory_order_release);
  }
  reg.timers.clear();
}

void CancelTimerLocked(Registration& reg, const std::string& tag) {
  auto it = reg.timers.find(tag);
  if (it == reg.timers.end())
    return;
  if (it->second.cancelled)
    it->second.cancelled->store(true, std::memory_order_release);
  reg.timers.erase(it);
}

void CleanupRegistration(void* data) {
  auto* holder = static_cast<std::shared_ptr<Registration>*>(data);
  auto state = *holder;
  delete holder;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->registered = false;
    ++state->generation;
    CancelAllTimersLocked(*state);
  }
  Hub().cleanup_data = nullptr;
  Hub().env = nullptr;
  Hub().deliver = {};
  Hub().pending.clear();
  Hub().initialized_once = false;
}

void DetachRegistration() {
  auto& hub = Hub();
  if (hub.cleanup_data) {
    napi_remove_env_cleanup_hook(hub.env, CleanupRegistration, hub.cleanup_data);
    delete hub.cleanup_data;
    hub.cleanup_data = nullptr;
    hub.env = nullptr;
  }
  hub.deliver = {};
  hub.pending.clear();
  hub.initialized_once = true;
}

napi_value Text(napi_env env, const std::string& value) {
  napi_value result = nullptr;
  napi_create_string_utf8(env, value.data(), value.size(), &result);
  return result;
}

napi_value Object(napi_env env) {
  napi_value value = nullptr;
  napi_create_object(env, &value);
  return value;
}

bool Set(napi_env env, napi_value object, const char* name, napi_value value) {
  return value && napi_set_named_property(env, object, name, value) == napi_ok;
}

bool TagValid(const std::string& tag) {
  return !tag.empty() && tag.size() <= 192 && tag.find('\0') == std::string::npos;
}

std::string SdkError(napi_env env, napi_value error) {
  if (!env || !error)
    return {};
  napi_valuetype type = napi_undefined;
  napi_typeof(env, error, &type);
  if (type == napi_undefined || type == napi_null)
    return {};
  int32_t code = -1;
  if (ohos::js::ErrorCode(env, error, code) && code == 0)
    return {};
  const std::string message = ohos::js::ErrorMessage(env, error);
  return "Notification SDK error (" + std::to_string(code) + "): " + message;
}

std::string CallWithErrorCapture(napi_env env,
                                 const char* module_name,
                                 const char* method_name,
                                 const std::vector<napi_value>& args,
                                 napi_value& result) {
  result = nullptr;
  napi_value module = nullptr;
  napi_value fn = nullptr;
  if (!ohos::js::Module(env, module_name, module) ||
      !ohos::js::Property(env, module, method_name, fn)) {
    NATIVEAPI_LOG_ERROR("NotificationManager",
                        "Notification SDK method unavailable: " << module_name << "."
                                                                << method_name);
    return "Notification SDK method is unavailable";
  }
  if (napi_call_function(env, module, fn, args.size(), args.data(), &result) != napi_ok) {
    bool pending = false;
    napi_value exception = nullptr;
    napi_is_exception_pending(env, &pending);
    std::string failure = "Notification SDK invocation failed";
    if (pending && napi_get_and_clear_last_exception(env, &exception) == napi_ok) {
      auto detail = SdkError(env, exception);
      if (!detail.empty())
        failure = detail;
    }
    NATIVEAPI_LOG_ERROR("NotificationManager",
                        module_name << "." << method_name << " failed: " << failure);
    result = nullptr;
    return failure;
  }
  return {};
}

// Resolve @ohos.notificationManager.SlotType enum value dynamically with SDK numeric fallback.
int32_t ResolveSlotType(napi_env env, NotificationImportance importance) {
  const char* name = "SERVICE_INFORMATION";
  int32_t fallback = 2;  // SERVICE_INFORMATION
  switch (importance) {
    case NotificationImportance::High:
      name = "SOCIAL_COMMUNICATION";
      fallback = 1;
      break;
    case NotificationImportance::Low:
    case NotificationImportance::Min:
      name = "CONTENT_INFORMATION";
      fallback = 3;
      break;
    case NotificationImportance::Default:
    default:
      name = "SERVICE_INFORMATION";
      fallback = 2;
      break;
  }
  napi_value module = nullptr;
  napi_value slot_enum = nullptr;
  int32_t value = fallback;
  if (ohos::js::Module(env, "@ohos.notificationManager", module) &&
      ohos::js::Property(env, module, "SlotType", slot_enum) &&
      ohos::js::Int32Property(env, slot_enum, name, value)) {
    return value;
  }
  return fallback;
}

void DispatchPermissionResult(std::function<void(const NotificationPermissionResult&)> callback,
                              NotificationPermissionStatus status) {
  if (!callback)
    return;
  NotificationPermissionResult result{status};
  if (!ohos::Post([callback, result] { callback(result); }))
    callback(result);
}

void DispatchBoolResult(std::function<void(bool)> callback, bool ok) {
  if (!callback)
    return;
  if (!ohos::Post([callback, ok] { callback(ok); }))
    callback(ok);
}

napi_value BuildWantAgentInfo(napi_env env,
                              const std::string& bundle,
                              const std::string& ability,
                              const std::string& module_name,
                              const std::string& tag,
                              int action_index,
                              const std::string& payload) {
  const std::string argument = detail::NotificationArgument(tag, action_index);
  napi_value parameters = Object(env);
  napi_value want = Object(env);
  napi_value info = Object(env);
  napi_value wants = nullptr;
  napi_value flags = nullptr;
  napi_create_array_with_length(env, 1, &wants);
  napi_create_array_with_length(env, 1, &flags);
  const int32_t req_code =
      detail::NotificationHashId(tag + "#" + std::to_string(action_index));
  const bool valid =
      Set(env, parameters, kArgumentKey, Text(env, argument)) &&
      Set(env, parameters, kTagKey, Text(env, tag)) &&
      Set(env, parameters, kActionIndexKey, ohos::js::Number(env, action_index)) &&
      Set(env, parameters, kPayloadKey, Text(env, payload)) &&
      Set(env, want, "bundleName", Text(env, bundle)) &&
      Set(env, want, "abilityName", Text(env, ability)) &&
      Set(env, want, "moduleName", Text(env, module_name)) &&
      Set(env, want, "uri", Text(env, "nativeapi-notification://activate?" + argument)) &&
      Set(env, want, "parameters", parameters) &&
      napi_set_element(env, wants, 0, want) == napi_ok &&
      napi_set_element(env, flags, 0, ohos::js::Number(env, 4)) == napi_ok &&
      Set(env, info, "wants", wants) &&
      Set(env, info, "actionType", ohos::js::Number(env, 1)) &&
      Set(env, info, "requestCode", ohos::js::Number(env, req_code)) &&
      Set(env, info, "actionFlags", flags);
  return valid ? info : nullptr;
}

struct PublishChain : std::enable_shared_from_this<PublishChain> {
  NotificationRequest request;
  NotificationImportance importance = NotificationImportance::Default;
  bool has_channel_importance = false;
  std::string bundle;
  std::string ability;
  std::string module_name;
  uint64_t env_generation = 0;
  napi_ref body_agent_ref = nullptr;
  std::vector<napi_ref> button_agent_refs;
  size_t next_button_index = 0;
  std::function<void(bool, const std::string&)> done;
  bool finished = false;

  void ReleaseRefs(napi_env env) {
    if (!env || ohos::EnvironmentGeneration() != env_generation) {
      body_agent_ref = nullptr;
      button_agent_refs.clear();
      return;
    }
    if (body_agent_ref) {
      napi_delete_reference(env, body_agent_ref);
      body_agent_ref = nullptr;
    }
    for (napi_ref ref : button_agent_refs) {
      if (ref)
        napi_delete_reference(env, ref);
    }
    button_agent_refs.clear();
  }

  void Complete(napi_env env, bool ok, const std::string& error) {
    if (finished)
      return;
    finished = true;
    ReleaseRefs(env);
    auto cb = std::move(done);
    if (cb)
      cb(ok, error);
  }

  void RequestNextAgent(napi_env env, bool is_body) {
    const int action_index = is_body ? -1 : static_cast<int>(next_button_index);
    napi_value info = BuildWantAgentInfo(env, bundle, ability, module_name, request.tag,
                                         action_index, request.payload);
    if (!info) {
      Complete(env, false, "Could not construct notification intent");
      return;
    }
    napi_value promise = nullptr;
    const std::string call_err =
        CallWithErrorCapture(env, "@ohos.app.ability.wantAgent", "getWantAgent", {info}, promise);
    if (!call_err.empty()) {
      Complete(env, false, call_err);
      return;
    }
    auto self = shared_from_this();
    const bool attached = ohos::AttachPromiseCallbacks(
        env, promise,
        [self, is_body](napi_env cb_env, napi_value agent) {
          if (!agent) {
            self->Complete(cb_env, false, "Invalid notification WantAgent result");
            return;
          }
          napi_ref ref = nullptr;
          if (napi_create_reference(cb_env, agent, 1, &ref) != napi_ok || !ref) {
            self->Complete(cb_env, false, "Cannot retain notification WantAgent");
            return;
          }
          if (is_body) {
            self->body_agent_ref = ref;
          } else {
            self->button_agent_refs.push_back(ref);
            ++self->next_button_index;
          }
          if (self->next_button_index < self->request.actions.size()) {
            self->RequestNextAgent(cb_env, false);
          } else {
            self->Publish(cb_env);
          }
        },
        [self](napi_env cb_env, napi_value reason) {
          std::string err = SdkError(cb_env, reason);
          if (err.empty())
            err = "Failed to acquire notification WantAgent";
          self->Complete(cb_env, false, err);
        },
        [self]() { self->Complete(nullptr, false, "Notification UI environment was destroyed"); });
    if (!attached) {
      Complete(env, false, "Notification SDK getWantAgent did not return a Promise");
    }
  }

  void Publish(napi_env env) {
    napi_value js_req = Object(env);
    napi_value content = Object(env);
    napi_value normal = Object(env);
    bool valid = Set(env, normal, "title", Text(env, request.title)) &&
                 Set(env, normal, "text", Text(env, request.body));
    if (valid && !request.subtitle.empty())
      valid = Set(env, normal, "additionalText", Text(env, request.subtitle));
    valid = valid &&
            Set(env, content, "notificationContentType", ohos::js::Number(env, 0)) &&
            Set(env, content, "normal", normal) &&
            Set(env, js_req, "content", content) &&
            Set(env, js_req, "id", ohos::js::Number(env, kNotificationId)) &&
            Set(env, js_req, "label", Text(env, "nativeapi:" + request.tag));

    const NotificationImportance effective_importance =
        has_channel_importance
            ? importance
            : (request.is_silent ? NotificationImportance::Low : NotificationImportance::Default);
    if (valid) {
      const int32_t slot = ResolveSlotType(env, effective_importance);
      valid = Set(env, js_req, "notificationSlotType", ohos::js::Number(env, slot));
    }
    if (valid && request.badge_number >= 0) {
      valid = Set(env, js_req, "badgeNumber", ohos::js::Number(env, request.badge_number));
    }
    if (valid && body_agent_ref) {
      napi_value body_agent = nullptr;
      valid = napi_get_reference_value(env, body_agent_ref, &body_agent) == napi_ok && body_agent &&
              Set(env, js_req, "wantAgent", body_agent);
    }
    if (valid && !button_agent_refs.empty()) {
      napi_value buttons = nullptr;
      valid = napi_create_array_with_length(env, button_agent_refs.size(), &buttons) == napi_ok;
      for (size_t i = 0; valid && i < button_agent_refs.size(); ++i) {
        napi_value btn_agent = nullptr;
        napi_value button = Object(env);
        valid = napi_get_reference_value(env, button_agent_refs[i], &btn_agent) == napi_ok &&
                btn_agent && Set(env, button, "title", Text(env, request.actions[i])) &&
                Set(env, button, "wantAgent", btn_agent) &&
                napi_set_element(env, buttons, static_cast<uint32_t>(i), button) == napi_ok;
      }
      if (valid)
        valid = Set(env, js_req, "actionButtons", buttons);
    }

    if (!valid) {
      Complete(env, false, "Cannot construct notification content");
      return;
    }

    napi_value promise = nullptr;
    const std::string call_err =
        CallWithErrorCapture(env, "@ohos.notificationManager", "publish", {js_req}, promise);
    if (!call_err.empty()) {
      Complete(env, false, call_err);
      return;
    }
    auto self = shared_from_this();
    const bool attached = ohos::AttachPromiseCallbacks(
        env, promise,
        [self](napi_env cb_env, napi_value) {
          if (self->request.badge_number >= 0) {
            napi_value badge_promise = nullptr;
            if (CallWithErrorCapture(cb_env, "@ohos.notificationManager", "setBadgeNumber",
                                     {ohos::js::Number(cb_env, self->request.badge_number)},
                                     badge_promise)
                    .empty() &&
                badge_promise && ohos::js::IsPromise(cb_env, badge_promise)) {
              ohos::AttachPromiseCallbacks(
                  cb_env, badge_promise, [](napi_env, napi_value) {},
                  [](napi_env, napi_value) {});
            }
          }
          self->Complete(cb_env, true, {});
        },
        [self](napi_env cb_env, napi_value reason) {
          std::string err = SdkError(cb_env, reason);
          if (err.empty())
            err = "Notification publish failed";
          self->Complete(cb_env, false, err);
        },
        [self]() { self->Complete(nullptr, false, "Notification UI environment was destroyed"); });
    if (!attached) {
      Complete(env, false, "Notification SDK publish did not return a Promise");
    }
  }
};

void StartPublishOnUiThread(const std::shared_ptr<Registration>& state,
                            const NotificationRequest& request,
                            std::function<void(bool, const std::string&)> on_done) {
  NotificationImportance ch_importance = NotificationImportance::Default;
  bool has_channel = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!request.channel_id.empty()) {
      auto it = state->channels.find(request.channel_id);
      if (it != state->channels.end()) {
        has_channel = true;
        ch_importance = it->second.importance;
      }
    }
  }

  auto dispatch = [request, ch_importance, has_channel, on_done = std::move(on_done)]() mutable {
    bool ran = ohos::WithContext([&](napi_env env, napi_value context) {
      napi_value ability_info = nullptr;
      std::string bundle, ability, module_name;
      if (ohos::js::Property(env, context, "abilityInfo", ability_info)) {
        bundle = ohos::js::StringProperty(env, ability_info, "bundleName");
        ability = ohos::js::StringProperty(env, ability_info, "name");
        module_name = ohos::js::StringProperty(env, ability_info, "moduleName");
      }
      if (bundle.empty() || ability.empty()) {
        if (on_done)
          on_done(false, "Notification Ability metadata is unavailable");
        return;
      }
      auto chain = std::make_shared<PublishChain>();
      chain->request = request;
      chain->importance = ch_importance;
      chain->has_channel_importance = has_channel;
      chain->bundle = std::move(bundle);
      chain->ability = std::move(ability);
      chain->module_name = std::move(module_name);
      chain->env_generation = ohos::EnvironmentGeneration();
      chain->done = std::move(on_done);
      chain->RequestNextAgent(env, true);
    });
    if (!ran && on_done) {
      on_done(false, "Notification UIAbilityContext is not attached");
    }
  };

  if (!ohos::Post(std::move(dispatch))) {
    if (on_done)
      on_done(false, "OpenHarmony runtime is not initialized");
  }
}

void StartCancelOnUiThread(const std::string& tag,
                           std::function<void(bool, const std::string&)> on_done) {
  auto work = [tag, on_done = std::move(on_done)]() mutable {
    bool ran = ohos::WithEnvironment([&](napi_env env) {
      napi_value promise = nullptr;
      const std::string call_err = CallWithErrorCapture(
          env, "@ohos.notificationManager", "cancel",
          {ohos::js::Number(env, kNotificationId), Text(env, "nativeapi:" + tag)}, promise);
      if (!call_err.empty()) {
        if (on_done)
          on_done(false, call_err);
        return;
      }
      auto shared_done =
          std::make_shared<std::function<void(bool, const std::string&)>>(std::move(on_done));
      const bool attached = ohos::AttachPromiseCallbacks(
          env, promise,
          [shared_done](napi_env, napi_value) {
            if (*shared_done)
              (*shared_done)(true, {});
          },
          [shared_done](napi_env cb_env, napi_value reason) {
            std::string err = SdkError(cb_env, reason);
            if (err.empty())
              err = "Failed to cancel notification";
            if (*shared_done)
              (*shared_done)(false, err);
          },
          [shared_done]() {
            if (*shared_done)
              (*shared_done)(false, "Notification UI environment was destroyed");
          });
      if (!attached && *shared_done) {
        (*shared_done)(false, "Notification SDK cancel did not return a Promise");
      }
    });
    if (!ran && on_done) {
      on_done(false, "OpenHarmony UI environment is unavailable");
    }
  };
  if (!ohos::Post(std::move(work))) {
    if (on_done)
      on_done(false, "OpenHarmony runtime is not initialized");
  }
}

void StartRequestEnableOnUiThread(const std::shared_ptr<Registration>& state,
                                  std::function<void(bool, const std::string&)> on_done) {
  auto work = [state, on_done = std::move(on_done)]() mutable {
    bool ran = ohos::WithContext([&](napi_env env, napi_value context) {
      napi_value module = nullptr;
      napi_value enabled_val = nullptr;
      bool allowed = false;
      if (ohos::js::Module(env, "@ohos.notificationManager", module) &&
          ohos::js::Call(env, module, "isNotificationEnabledSync", {}, enabled_val)) {
        napi_get_value_bool(env, enabled_val, &allowed);
      }
      if (allowed) {
        if (on_done)
          on_done(true, {});
        return;
      }
      {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->permission_requested = true;
      }
      napi_value promise = nullptr;
      const std::string call_err = CallWithErrorCapture(
          env, "@ohos.notificationManager", "requestEnableNotification", {context}, promise);
      if (!call_err.empty()) {
        if (on_done)
          on_done(false, call_err);
        return;
      }
      auto shared_done =
          std::make_shared<std::function<void(bool, const std::string&)>>(std::move(on_done));
      const bool attached = ohos::AttachPromiseCallbacks(
          env, promise,
          [shared_done](napi_env, napi_value) {
            if (*shared_done)
              (*shared_done)(true, {});
          },
          [shared_done](napi_env cb_env, napi_value reason) {
            std::string err = SdkError(cb_env, reason);
            if (err.empty())
              err = "Notification permission denied";
            if (*shared_done)
              (*shared_done)(false, err);
          },
          [shared_done]() {
            if (*shared_done)
              (*shared_done)(false, "Notification UI environment was destroyed");
          });
      if (!attached && *shared_done) {
        (*shared_done)(false, "Notification SDK requestEnableNotification did not return a Promise");
      }
    });
    if (!ran && on_done) {
      on_done(false, "Notification UIAbilityContext is not attached");
    }
  };
  if (!ohos::Post(std::move(work))) {
    if (on_done)
      on_done(false, "Notification UIAbilityContext is not attached");
  }
}

bool WaitFromWorker(std::function<void(std::function<void(bool, const std::string&)>)> starter,
                    std::string& error) {
  if (IsMainThread()) {
    error = "Run notification operations from a worker; the UI thread must remain responsive";
    return false;
  }
  struct SyncState {
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    bool ok = false;
    std::string error = "Notification SDK did not complete";
  };
  auto sync = std::make_shared<SyncState>();
  starter([sync](bool ok, const std::string& err) {
    {
      std::lock_guard<std::mutex> lock(sync->mutex);
      if (sync->done)
        return;
      sync->ok = ok;
      sync->error = err;
      sync->done = true;
    }
    sync->cv.notify_all();
  });
  std::unique_lock<std::mutex> lock(sync->mutex);
  sync->cv.wait(lock, [&] { return sync->done; });
  error = sync->error;
  return sync->ok;
}

}  // namespace

namespace ohos {
bool HandleNotificationWant(napi_env env, napi_value want) {
  if (!IsMainThread())
    return false;
  napi_value parameters = nullptr;
  if (!js::Property(env, want, "parameters", parameters))
    return false;
  std::string argument = js::StringProperty(env, parameters, kArgumentKey);
  std::string tag = js::StringProperty(env, parameters, kTagKey);
  std::string payload = js::StringProperty(env, parameters, kPayloadKey);
  int32_t action_index = -1;
  const bool has_index = js::Int32Property(env, parameters, kActionIndexKey, action_index);

  if (argument.empty() && tag.empty())
    return false;
  if (tag.empty() || !has_index) {
    NotificationActivatedEvent parsed(argument);
    if (tag.empty())
      tag = parsed.GetTag();
    if (!has_index)
      action_index = parsed.GetActionIndex();
  }
  if (argument.empty())
    argument = detail::NotificationArgument(tag, action_index);

  PendingActivation item{argument, tag, static_cast<int>(action_index), payload};
  auto& hub = Hub();
  if (hub.deliver) {
    hub.deliver(std::make_unique<NotificationActivatedEvent>(
        item.argument, item.tag, item.action_index, item.payload));
  } else if (!hub.initialized_once) {
    if (hub.pending.size() >= kMaxPendingActivations)
      hub.pending.pop_front();
    hub.pending.push_back(std::move(item));
  }
  return true;
}
}  // namespace ohos

namespace {
void RegisterNotificationWantHandlerOnce() {
  static std::once_flag once;
  std::call_once(once, [] {
    ohos::AddWantHandler([](napi_env env, napi_value want, bool /*is_launch*/) {
      return ohos::HandleNotificationWant(env, want);
    });
  });
}

const bool kNotificationWantHandlerRegistered = [] {
  RegisterNotificationWantHandlerOnce();
  return true;
}();
}  // namespace

class NotificationManager::Impl {
 public:
  std::shared_ptr<Registration> state = std::make_shared<Registration>();

  bool RecordResult(bool ok, const std::string& error, uint64_t expected_generation) {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (state->generation != expected_generation) {
      state->error = "Notification registration changed during operation";
      return false;
    }
    state->error = error;
    return ok;
  }
};

NotificationManager::NotificationManager() : pimpl_(std::make_unique<Impl>()) {
  (void)kNotificationWantHandlerRegistered;
  RegisterNotificationWantHandlerOnce();
}

NotificationManager& NotificationManager::GetInstance() {
  static NotificationManager instance;
  return instance;
}

NotificationManager::~NotificationManager() {
  ShutdownEmitter();
  Shutdown();
}

bool NotificationManager::IsSupported() {
  bool supported = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value module = nullptr, method = nullptr;
    napi_valuetype type;
    supported = ohos::js::Module(env, "@ohos.notificationManager", module) &&
                ohos::js::Property(env, module, "publish", method) &&
                napi_typeof(env, method, &type) == napi_ok && type == napi_function;
  });
  return supported;
}

bool NotificationManager::Initialize() {
  uint64_t generation = 0;
  {
    std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
    if (pimpl_->state->registered) {
      pimpl_->state->error.clear();
      return true;
    }
    generation = pimpl_->state->generation;
  }
  std::string op_error;
  const bool ok = WaitFromWorker(
      [state = pimpl_->state](auto done) { StartRequestEnableOnUiThread(state, std::move(done)); },
      op_error);
  if (!pimpl_->RecordResult(ok, op_error, generation) || !ok)
    return false;

  bool attached = false;
  ohos::WithEnvironment([&](napi_env env) {
    std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
    if (pimpl_->state->generation != generation)
      return;
    if (pimpl_->state->registered) {
      attached = true;
      return;
    }
    auto* cleanup_data = new std::shared_ptr<Registration>(pimpl_->state);
    if (napi_add_env_cleanup_hook(env, CleanupRegistration, cleanup_data) != napi_ok) {
      delete cleanup_data;
      pimpl_->state->error = "Cannot attach notification registration cleanup";
      return;
    }
    Hub().env = env;
    Hub().cleanup_data = cleanup_data;
    pimpl_->state->registered = true;
    Hub().initialized_once = true;
    Hub().deliver = CreateGuardedCallback(std::function<void(std::unique_ptr<NotificationEvent>)>(
        [this](auto event) { EmitAsync(std::move(event)); }));
    auto pending = std::move(Hub().pending);
    Hub().pending.clear();
    for (const auto& item : pending) {
      Hub().deliver(std::make_unique<NotificationActivatedEvent>(
          item.argument, item.tag, item.action_index, item.payload));
    }
    attached = true;
  });
  if (!attached) {
    std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
    if (pimpl_->state->error.empty())
      pimpl_->state->error = "Notification host or registration changed during initialization";
  }
  return attached;
}

bool NotificationManager::InitializeForApp(const std::string&, NotificationShortcutPolicy) {
  std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
  pimpl_->state->error = "Use Initialize on OpenHarmony";
  return false;
}

void NotificationManager::Shutdown() {
  {
    std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
    pimpl_->state->registered = false;
    ++pimpl_->state->generation;
    CancelAllTimersLocked(*pimpl_->state);
    pimpl_->state->active_tags.clear();
  }
  ohos::RunSync(DetachRegistration);
}

void NotificationManager::GetPermissionStatusAsync(
    std::function<void(const NotificationPermissionResult&)> callback) const {
  if (!callback)
    return;
  auto state = pimpl_->state;
  auto shared_cb =
      std::make_shared<std::function<void(const NotificationPermissionResult&)>>(std::move(callback));
  const bool posted = ohos::Post([state, shared_cb] {
    bool ran = ohos::WithEnvironment([&](napi_env env) {
      auto resolve_bool = [state, shared_cb](bool enabled) {
        NotificationPermissionStatus status = NotificationPermissionStatus::NotDetermined;
        if (enabled) {
          status = NotificationPermissionStatus::Granted;
        } else {
          std::lock_guard<std::mutex> lock(state->mutex);
          status = state->permission_requested ? NotificationPermissionStatus::Denied
                                               : NotificationPermissionStatus::NotDetermined;
        }
        if (*shared_cb)
          (*shared_cb)(NotificationPermissionResult{status});
      };

      napi_value promise = nullptr;
      if (CallWithErrorCapture(env, "@ohos.notificationManager", "isNotificationEnabled", {},
                               promise)
              .empty() &&
          promise && ohos::js::IsPromise(env, promise)) {
        const bool attached = ohos::AttachPromiseCallbacks(
            env, promise,
            [resolve_bool](napi_env cb_env, napi_value val) {
              bool enabled = false;
              napi_get_value_bool(cb_env, val, &enabled);
              resolve_bool(enabled);
            },
            [shared_cb](napi_env, napi_value) {
              if (*shared_cb)
                (*shared_cb)(NotificationPermissionResult{NotificationPermissionStatus::Denied});
            },
            [shared_cb]() {
              if (*shared_cb)
                (*shared_cb)(
                    NotificationPermissionResult{NotificationPermissionStatus::Unsupported});
            });
        if (attached)
          return;
      }

      napi_value module = nullptr;
      napi_value enabled_val = nullptr;
      bool enabled = false;
      if (ohos::js::Module(env, "@ohos.notificationManager", module) &&
          ohos::js::Call(env, module, "isNotificationEnabledSync", {}, enabled_val) &&
          napi_get_value_bool(env, enabled_val, &enabled) == napi_ok) {
        resolve_bool(enabled);
        return;
      }
      if (*shared_cb)
        (*shared_cb)(NotificationPermissionResult{NotificationPermissionStatus::Unsupported});
    });
    if (!ran && *shared_cb)
      (*shared_cb)(NotificationPermissionResult{NotificationPermissionStatus::Unsupported});
  });
  if (!posted)
    DispatchPermissionResult(*shared_cb, NotificationPermissionStatus::Unsupported);
}

void NotificationManager::RequestPermissionAsync(
    const NotificationPermissionOptions&,
    std::function<void(const NotificationPermissionResult&)> callback) {
  auto state = pimpl_->state;
  auto shared_cb =
      std::make_shared<std::function<void(const NotificationPermissionResult&)>>(std::move(callback));
  StartRequestEnableOnUiThread(state, [state, shared_cb](bool ok, const std::string& error) {
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->error = error;
    }
    const NotificationPermissionStatus status =
        ok ? NotificationPermissionStatus::Granted : NotificationPermissionStatus::Denied;
    DispatchPermissionResult(*shared_cb, status);
  });
}

bool NotificationManager::RegisterChannel(const NotificationChannel& channel) {
  std::string err;
  if (!detail::ValidateNotificationChannel(channel, err)) {
    std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
    pimpl_->state->error = err;
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
    pimpl_->state->channels[channel.id] = channel;
    pimpl_->state->error.clear();
  }
  const NotificationImportance importance = channel.importance;
  ohos::Post([importance] {
    ohos::WithEnvironment([importance](napi_env env) {
      const int32_t slot = ResolveSlotType(env, importance);
      napi_value promise = nullptr;
      if (CallWithErrorCapture(env, "@ohos.notificationManager", "addSlot",
                               {ohos::js::Number(env, slot)}, promise)
              .empty() &&
          promise && ohos::js::IsPromise(env, promise)) {
        ohos::AttachPromiseCallbacks(
            env, promise, [](napi_env, napi_value) {},
            [](napi_env cb_env, napi_value reason) {
              NATIVEAPI_LOG_WARN("NotificationManager",
                                 "addSlot rejected: " << SdkError(cb_env, reason));
            });
      }
    });
  });
  return true;
}

void NotificationManager::PostAsync(const NotificationRequest& request,
                                    std::function<void(bool)> callback) {
  std::string err;
  if (!detail::ValidateNotificationRequest(request, kMaxOhosActions, err) ||
      !TagValid(request.tag) || request.title.empty() || request.body.empty()) {
    if (err.empty()) {
      err = "Notifications require nonempty title/body and a 1-192 byte tag without NUL";
    }
    {
      std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
      pimpl_->state->error = err;
    }
    DispatchBoolResult(std::move(callback), false);
    return;
  }

  auto state = pimpl_->state;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    CancelTimerLocked(*state, request.tag);
  }

  auto emit_event = CreateGuardedCallback(std::function<void(std::unique_ptr<NotificationEvent>)>(
      [this](auto event) { EmitAsync(std::move(event)); }));

  if (request.delay_ms == 0) {
    auto shared_cb = std::make_shared<std::function<void(bool)>>(std::move(callback));
    StartPublishOnUiThread(state, request,
                           [state, tag = request.tag, emit_event, shared_cb](
                               bool ok, const std::string& error) {
                             {
                               std::lock_guard<std::mutex> lock(state->mutex);
                               state->error = error;
                               if (ok)
                                 state->active_tags.insert(tag);
                             }
                             if (ok)
                               emit_event(std::make_unique<NotificationShownEvent>(tag));
                             else
                               emit_event(std::make_unique<NotificationFailedEvent>(tag, error));
                             DispatchBoolResult(*shared_cb, ok);
                           });
    return;
  }

  auto cancelled = std::make_shared<std::atomic<bool>>(false);
  uint64_t timer_gen = 0;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    timer_gen = ++state->timer_generation;
    state->timers[request.tag] = Registration::PendingTimer{timer_gen, cancelled};
    state->active_tags.insert(request.tag);
    state->error.clear();
  }

  std::thread([state, request, cancelled, timer_gen, emit_event] {
    std::this_thread::sleep_for(std::chrono::milliseconds(request.delay_ms));
    if (cancelled->load(std::memory_order_acquire))
      return;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      auto it = state->timers.find(request.tag);
      if (it == state->timers.end() || it->second.generation != timer_gen)
        return;
      state->timers.erase(it);
    }
    StartPublishOnUiThread(state, request,
                           [state, tag = request.tag, emit_event](
                               bool ok, const std::string& error) {
                             {
                               std::lock_guard<std::mutex> lock(state->mutex);
                               state->error = error;
                             }
                             if (ok)
                               emit_event(std::make_unique<NotificationShownEvent>(tag));
                             else
                               emit_event(std::make_unique<NotificationFailedEvent>(tag, error));
                           });
  }).detach();

  DispatchBoolResult(std::move(callback), true);
}

bool NotificationManager::Show(const std::string& title,
                               const std::string& message,
                               const std::string& tag,
                               const std::string& button) {
  uint64_t generation = 0;
  {
    std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
    if (!pimpl_->state->registered) {
      pimpl_->state->error = "Initialize notifications first";
      return false;
    }
    if (!TagValid(tag) || title.empty() || message.empty() || title.find('\0') != std::string::npos ||
        message.find('\0') != std::string::npos || button.find('\0') != std::string::npos) {
      pimpl_->state->error =
          "Notifications require nonempty title/message and a 1-192 byte tag without NUL";
      return false;
    }
    generation = pimpl_->state->generation;
    CancelTimerLocked(*pimpl_->state, tag);
  }
  NotificationRequest request;
  request.tag = tag;
  request.title = title;
  request.body = message;
  request.actions = detail::NotificationButtons(button);

  std::string op_error;
  const bool ok = WaitFromWorker(
      [state = pimpl_->state, request](auto done) {
        StartPublishOnUiThread(state, request, std::move(done));
      },
      op_error);
  if (pimpl_->RecordResult(ok, op_error, generation) && ok) {
    {
      std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
      pimpl_->state->active_tags.insert(tag);
    }
    EmitAsync<NotificationShownEvent>(tag);
    return true;
  }
  return false;
}

bool NotificationManager::ShowLocal(const std::string& tag,
                                    const std::string& title,
                                    const std::string& subtitle,
                                    const std::string& message,
                                    bool is_silent,
                                    const std::vector<std::string>& actions) {
  NotificationRequest request;
  request.tag = tag;
  request.title = title;
  request.subtitle = subtitle;
  request.body = message;
  request.is_silent = is_silent;
  request.actions = actions;
  {
    std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
    if (!pimpl_->state->registered) {
      pimpl_->state->error = "Initialize notifications first";
      return false;
    }
    std::string err;
    if (!detail::ValidateNotificationRequest(request, kMaxOhosActions, err) ||
        !TagValid(request.tag) || request.title.empty() || request.body.empty()) {
      pimpl_->state->error =
          err.empty() ? "Notifications require nonempty title/body and a 1-192 byte tag without NUL"
                      : err;
      return false;
    }
    pimpl_->state->error.clear();
  }
  PostAsync(request, {});
  return true;
}

bool NotificationManager::Remove(const std::string& tag) {
  uint64_t generation = 0;
  {
    std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
    if (!pimpl_->state->registered || !TagValid(tag)) {
      pimpl_->state->error = "Initialize notifications and provide a valid tag first";
      return false;
    }
    generation = pimpl_->state->generation;
    CancelTimerLocked(*pimpl_->state, tag);
  }
  std::string op_error;
  const bool ok = WaitFromWorker(
      [tag](auto done) { StartCancelOnUiThread(tag, std::move(done)); }, op_error);
  if (pimpl_->RecordResult(ok, op_error, generation) && ok) {
    bool was_active = false;
    {
      std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
      was_active = pimpl_->state->active_tags.erase(tag) > 0;
    }
    if (was_active)
      EmitAsync<NotificationClosedEvent>(tag, NotificationCloseReason::Unknown);
    return true;
  }
  return false;
}

bool NotificationManager::RemoveAll() {
  std::unordered_set<std::string> closed_tags;
  {
    std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
    CancelAllTimersLocked(*pimpl_->state);
    closed_tags.swap(pimpl_->state->active_tags);
    pimpl_->state->error.clear();
  }
  const bool posted = ohos::Post([] {
    ohos::WithEnvironment([](napi_env env) {
      napi_value promise = nullptr;
      if (CallWithErrorCapture(env, "@ohos.notificationManager", "cancelAll", {}, promise).empty() &&
          promise && ohos::js::IsPromise(env, promise)) {
        ohos::AttachPromiseCallbacks(
            env, promise, [](napi_env, napi_value) {},
            [](napi_env cb_env, napi_value reason) {
              NATIVEAPI_LOG_WARN("NotificationManager",
                                 "cancelAll rejected: " << SdkError(cb_env, reason));
            });
      }
    });
  });
  if (!posted) {
    std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
    pimpl_->state->error = "OpenHarmony runtime is not initialized";
    return false;
  }
  for (const auto& tag : closed_tags)
    EmitAsync<NotificationClosedEvent>(tag, NotificationCloseReason::Unknown);
  return true;
}

std::string NotificationManager::GetLastError() const {
  std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
  return pimpl_->state->error;
}

}  // namespace nativeapi
