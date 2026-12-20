#import <Cocoa/Cocoa.h>

#include "../../accessibility_manager.h"

namespace nativeapi {

void AccessibilityManager::Enable() {
  NSDictionary* options = @{(__bridge NSString*)kAXTrustedCheckOptionPrompt : @YES};
  AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)options);
}

bool AccessibilityManager::IsEnabled() {
  return AXIsProcessTrustedWithOptions(nil);
}

bool AccessibilityManager::IsAnnouncementSupported() {
  return true;
}

bool AccessibilityManager::Announce(const std::string& message,
                                    AccessibilityAnnouncementPriority priority) {
  if (message.empty()) {
    return false;
  }

  @autoreleasepool {
    NSString* ns_message = [[NSString alloc] initWithBytes:message.data()
                                                    length:message.size()
                                                  encoding:NSUTF8StringEncoding];
    if (!ns_message) {
      return false;
    }

    NSAccessibilityPriorityLevel ns_priority =
        priority == AccessibilityAnnouncementPriority::High
            ? NSAccessibilityPriorityHigh
            : NSAccessibilityPriorityMedium;

    auto post_announcement = ^{
      @autoreleasepool {
        NSApplication* app = [NSApplication sharedApplication];
        id target = [app keyWindow] ?: [app mainWindow] ?: app;
        if (!target) {
          return;
        }
        NSDictionary* user_info = @{
          NSAccessibilityAnnouncementKey : ns_message,
          NSAccessibilityPriorityKey : @(ns_priority),
        };
        NSAccessibilityPostNotificationWithUserInfo(
            target, NSAccessibilityAnnouncementRequestedNotification, user_info);
      }
    };

    if ([NSThread isMainThread]) {
      post_announcement();
    } else {
      dispatch_async(dispatch_get_main_queue(), post_announcement);
    }

    return true;
  }
}

}  // namespace nativeapi
