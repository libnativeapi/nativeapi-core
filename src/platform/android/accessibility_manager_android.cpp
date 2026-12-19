#include "../../accessibility_manager.h"

namespace nativeapi {

class AccessibilityManager::Impl {};

AccessibilityManager::AccessibilityManager()
    : pimpl_(std::make_unique<Impl>()), enabled_(false) {}

AccessibilityManager::~AccessibilityManager() {
  ShutdownEmitter();
}

void AccessibilityManager::Enable() {
  // On Android, accessibility features are controlled by system settings
  enabled_ = true;
}

bool AccessibilityManager::IsEnabled() {
  // On Android, accessibility features are controlled by system settings
  return enabled_;
}

bool AccessibilityManager::IsDisplayPreferencesSupported() {
  return false;
}

AccessibilityDisplayPreferences AccessibilityManager::GetDisplayPreferences() const {
  return AccessibilityDisplayPreferences{};
}

void AccessibilityManager::StartEventListening() {}

void AccessibilityManager::StopEventListening() {}

}  // namespace nativeapi
