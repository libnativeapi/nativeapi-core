#include "../../accessibility_manager.h"
namespace nativeapi {
class AccessibilityManager::Impl {};
AccessibilityManager::AccessibilityManager()
    : pimpl_(std::make_unique<Impl>()), enabled_(false) {}
AccessibilityManager::~AccessibilityManager() {
  ShutdownEmitter();
}
void AccessibilityManager::Enable() {}
bool AccessibilityManager::IsEnabled() {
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
}  // namespace nativeapi
