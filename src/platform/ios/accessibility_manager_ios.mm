#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#include "../../accessibility_manager.h"

namespace nativeapi {

class AccessibilityManager::Impl {};

AccessibilityManager::AccessibilityManager()
    : pimpl_(std::make_unique<Impl>()), enabled_(false) {}

AccessibilityManager::~AccessibilityManager() {
  ShutdownEmitter();
}

void AccessibilityManager::Enable() {
  // On iOS, accessibility features are controlled by system settings
  // This method sets the internal flag
  enabled_ = true;
}

bool AccessibilityManager::IsEnabled() {
  // Return the internal enabled state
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

bool AccessibilityManager::IsAnnouncementSupported() {
  return false;
}

bool AccessibilityManager::Announce(const std::string& /*message*/,
                                    AccessibilityAnnouncementPriority /*priority*/) {
  return false;
}
}  // namespace nativeapi
