#include "../../accessibility_manager.h"
namespace nativeapi {
void AccessibilityManager::Enable() {}
bool AccessibilityManager::IsEnabled() {
  return false;
}
bool AccessibilityManager::IsAnnouncementSupported() {
  return false;
}
bool AccessibilityManager::Announce(const std::string& /*message*/,
                                    AccessibilityAnnouncementPriority /*priority*/) {
  return false;
}
}  // namespace nativeapi
