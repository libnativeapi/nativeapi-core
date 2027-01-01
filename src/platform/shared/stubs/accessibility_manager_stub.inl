// Shared unsupported-platform AccessibilityManager stub implementation.
#include "../../../accessibility_manager.h"

namespace nativeapi {

class AccessibilityManager::Impl {};

AccessibilityManager::AccessibilityManager()
    : pimpl_(std::make_unique<Impl>()), enabled_(false) {}

AccessibilityManager::~AccessibilityManager() { ShutdownEmitter(); }

void AccessibilityManager::Enable() {
#if !defined(__wasi__)
  enabled_ = true;
#endif
}

bool AccessibilityManager::IsEnabled() {
#if defined(__wasi__)
  return false;
#else
  return enabled_;
#endif
}

bool AccessibilityManager::OpenPermissionSettings() { return false; }

bool AccessibilityManager::IsDisplayPreferencesSupported() { return false; }

AccessibilityDisplayPreferences AccessibilityManager::GetDisplayPreferences() const {
  return AccessibilityDisplayPreferences{};
}

void AccessibilityManager::StartEventListening() {}
void AccessibilityManager::StopEventListening() {}
bool AccessibilityManager::IsAnnouncementSupported() { return false; }
bool AccessibilityManager::Announce(const std::string&, AccessibilityAnnouncementPriority) {
  return false;
}

}  // namespace nativeapi
