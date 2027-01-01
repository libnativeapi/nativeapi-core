#include "../../accessibility_manager.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace nativeapi {

class AccessibilityManager::Impl {};

AccessibilityManager::AccessibilityManager()
    : pimpl_(std::make_unique<Impl>()), enabled_(false) {}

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
  return false;
}

AccessibilityDisplayPreferences AccessibilityManager::GetDisplayPreferences() const {
  return AccessibilityDisplayPreferences{};
}

void AccessibilityManager::StartEventListening() {}

void AccessibilityManager::StopEventListening() {}

bool AccessibilityManager::IsAnnouncementSupported() {
  return false;
}

bool AccessibilityManager::Announce(const std::string& /*message*/,
                                    AccessibilityAnnouncementPriority /*priority*/) {
  return false;
}
}  // namespace nativeapi
