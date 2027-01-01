#include "../../accessibility_manager.h"
#include "../../foundation/dispatcher.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

#include <cmath>
#include <mutex>
#include <string>

namespace nativeapi {
namespace {

bool PreferencesEqual(const AccessibilityDisplayPreferences& a,
                      const AccessibilityDisplayPreferences& b) {
  return a.increase_contrast == b.increase_contrast &&
         a.reduce_transparency == b.reduce_transparency &&
         a.reduce_motion == b.reduce_motion &&
         a.has_text_scale == b.has_text_scale &&
         std::fabs(a.text_scale - b.text_scale) < 1e-6;
}

void PopulateFromConfig(napi_env env, napi_value config, AccessibilityDisplayPreferences& prefs) {
  if (!env || !config) {
    return;
  }
  double scale = 0.0;
  if (ohos::js::DoubleProperty(env, config, "fontSizeScale", scale) && scale > 0.0) {
    prefs.has_text_scale = true;
    prefs.text_scale = scale;
  }
}

AccessibilityDisplayPreferences ReadOhosDisplayPreferences(napi_env override_env = nullptr,
                                                           napi_value override_config = nullptr) {
  AccessibilityDisplayPreferences prefs;
  if (override_env && override_config) {
    PopulateFromConfig(override_env, override_config, prefs);
    return prefs;
  }
  ohos::WithContext([&](napi_env env, napi_value context) {
    napi_value config = nullptr;
    if (ohos::js::Property(env, context, "config", config)) {
      PopulateFromConfig(env, config, prefs);
    }
    // Optional system settings lookup for high-contrast text when permitted.
    napi_value settings = nullptr, value = nullptr;
    napi_value key = ohos::js::CreateString(env, "high_text_contrast_enabled");
    napi_value def = ohos::js::CreateString(env, "");
    if (key && def && ohos::js::Module(env, "@ohos.settings", settings) &&
        ohos::js::Call(env, settings, "getValueSync", {context, key, def}, value)) {
      const std::string raw = ohos::js::String(env, value);
      if (raw == "1" || raw == "true") {
        prefs.increase_contrast = AccessibilityPreferenceState::Enabled;
      } else if (raw == "0" || raw == "false") {
        prefs.increase_contrast = AccessibilityPreferenceState::Disabled;
      }
    }
  });
  return prefs;
}

}  // namespace

class AccessibilityManager::Impl {
 public:
  explicit Impl(AccessibilityManager* owner) : owner_(owner) {}

  ~Impl() { Stop(); }

  void Start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (listening_) {
      return;
    }
    listening_ = true;
    last_snapshot_ = ReadOhosDisplayPreferences();
    config_token_ =
        ohos::AddConfigurationUpdateHandler([this](napi_env env, napi_value new_config) {
          AccessibilityDisplayPreferences current = ReadOhosDisplayPreferences(env, new_config);
          {
            std::lock_guard<std::mutex> g(mutex_);
            if (!listening_) {
              return;
            }
            // Carry forward previously queried fields not present in Configuration.
            if (current.increase_contrast == AccessibilityPreferenceState::Unavailable) {
              current.increase_contrast = last_snapshot_.increase_contrast;
            }
            if (PreferencesEqual(current, last_snapshot_)) {
              return;
            }
            last_snapshot_ = current;
          }
          if (IsMainThread()) {
            owner_->Emit<AccessibilityDisplayPreferencesChangedEvent>(current);
          } else {
            owner_->EmitAsync<AccessibilityDisplayPreferencesChangedEvent>(current);
          }
        });
  }

  void Stop() {
    uint64_t token = 0;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!listening_) {
        return;
      }
      listening_ = false;
      token = config_token_;
      config_token_ = 0;
    }
    if (token != 0) {
      ohos::RemoveConfigurationUpdateHandler(token);
    }
  }

 private:
  AccessibilityManager* owner_;
  std::mutex mutex_;
  bool listening_ = false;
  AccessibilityDisplayPreferences last_snapshot_;
  uint64_t config_token_ = 0;
};

AccessibilityManager::AccessibilityManager()
    : pimpl_(std::make_unique<Impl>(this)), enabled_(false) {}

AccessibilityManager::~AccessibilityManager() {
  ShutdownEmitter();
}

void AccessibilityManager::Enable() {
  // The public accessibility module only queries the system state. Enabling an
  // extension requires the system-only config.enableAbility API and
  // WRITE_ACCESSIBILITY_CONFIG. Ordinary applications cannot grant themselves
  // this authority. Do not pretend a local flag enables a system service.
}

bool AccessibilityManager::IsEnabled() {
  bool enabled = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value module = nullptr, result = nullptr;
    if (ohos::js::Module(env, "@ohos.accessibility", module) &&
        ohos::js::Call(env, module, "isOpenAccessibilitySync", {}, result)) {
      napi_get_value_bool(env, result, &enabled);
    }
  });
  return enabled;
}

bool AccessibilityManager::OpenPermissionSettings() {
  return false;
}

bool AccessibilityManager::IsDisplayPreferencesSupported() {
  return true;
}

AccessibilityDisplayPreferences AccessibilityManager::GetDisplayPreferences() const {
  return ReadOhosDisplayPreferences();
}

void AccessibilityManager::StartEventListening() {
  pimpl_->Start();
}

void AccessibilityManager::StopEventListening() {
  pimpl_->Stop();
}

bool AccessibilityManager::IsAnnouncementSupported() {
  return true;
}

bool AccessibilityManager::Announce(const std::string& message,
                                    AccessibilityAnnouncementPriority /*priority*/) {
  if (message.empty()) {
    return false;
  }
  bool dispatched = false;
  ohos::WithContext([&](napi_env env, napi_value context) {
    napi_value module = nullptr;
    if (!ohos::js::Module(env, "@ohos.accessibility", module)) {
      return;
    }
    std::string bundle_name;
    napi_value app_info = nullptr;
    if (ohos::js::Property(env, context, "applicationInfo", app_info)) {
      bundle_name = ohos::js::StringProperty(env, app_info, "name");
    }

    napi_value event_info = nullptr;
    if (napi_create_object(env, &event_info) != napi_ok || !event_info) {
      ohos::js::ClearException(env);
      return;
    }
    napi_value type_val = ohos::js::CreateString(env, "announceForAccessibility");
    napi_value bundle_val = ohos::js::CreateString(env, bundle_name);
    napi_value action_val = ohos::js::CreateString(env, "common");
    napi_value text_val = ohos::js::CreateString(env, message);
    if (!type_val || !bundle_val || !action_val || !text_val) {
      return;
    }
    napi_set_named_property(env, event_info, "type", type_val);
    napi_set_named_property(env, event_info, "bundleName", bundle_val);
    napi_set_named_property(env, event_info, "triggerAction", action_val);
    napi_set_named_property(env, event_info, "textAnnouncedForAccessibility", text_val);

    napi_value promise = nullptr;
    if (ohos::js::Call(env, module, "sendAccessibilityEvent", {event_info}, promise)) {
      if (ohos::js::IsPromise(env, promise)) {
        // Attach empty rejection handler so an inactive screen reader does not
        // produce an unhandled promise rejection warning.
        ohos::AttachPromiseCallbacks(
            env, promise, [](napi_env, napi_value) {}, [](napi_env, napi_value) {});
      }
      dispatched = true;
    }
  });
  return dispatched;
}

}  // namespace nativeapi
