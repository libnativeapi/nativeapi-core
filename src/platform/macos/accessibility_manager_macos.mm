#import <Cocoa/Cocoa.h>

#include <cmath>
#include <mutex>

#include "../../accessibility_manager.h"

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

AccessibilityDisplayPreferences ReadMacDisplayPreferences() {
  AccessibilityDisplayPreferences prefs;
  @autoreleasepool {
    NSWorkspace* workspace = [NSWorkspace sharedWorkspace];
    if (!workspace) {
      return prefs;
    }
    prefs.increase_contrast = workspace.accessibilityDisplayShouldIncreaseContrast
                                  ? AccessibilityPreferenceState::Enabled
                                  : AccessibilityPreferenceState::Disabled;
    prefs.reduce_transparency = workspace.accessibilityDisplayShouldReduceTransparency
                                    ? AccessibilityPreferenceState::Enabled
                                    : AccessibilityPreferenceState::Disabled;
    prefs.reduce_motion = workspace.accessibilityDisplayShouldReduceMotion
                              ? AccessibilityPreferenceState::Enabled
                              : AccessibilityPreferenceState::Disabled;
    // macOS AppKit does not expose a global text-scale multiplier.
    prefs.has_text_scale = false;
    prefs.text_scale = 0.0;
  }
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
    last_snapshot_ = ReadMacDisplayPreferences();

    @autoreleasepool {
      NSNotificationCenter* ws_center = [[NSWorkspace sharedWorkspace] notificationCenter];
      NSNotificationCenter* app_center = [NSNotificationCenter defaultCenter];

      workspace_observer_ = [ws_center
          addObserverForName:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification
                      object:nil
                       queue:[NSOperationQueue mainQueue]
                  usingBlock:^(NSNotification* /*note*/) {
                    HandleNotification(/*emit_if_unchanged=*/true);
                  }];

      active_observer_ = [app_center
          addObserverForName:NSApplicationDidBecomeActiveNotification
                      object:nil
                       queue:[NSOperationQueue mainQueue]
                  usingBlock:^(NSNotification* /*note*/) {
                    HandleNotification(/*emit_if_unchanged=*/false);
                  }];
    }
  }

  void Stop() {
    id ws_obs = nil;
    id app_obs = nil;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!listening_) {
        return;
      }
      listening_ = false;
      ws_obs = workspace_observer_;
      workspace_observer_ = nil;
      app_obs = active_observer_;
      active_observer_ = nil;
    }
    @autoreleasepool {
      if (ws_obs) {
        [[[NSWorkspace sharedWorkspace] notificationCenter] removeObserver:ws_obs];
      }
      if (app_obs) {
        [[NSNotificationCenter defaultCenter] removeObserver:app_obs];
      }
    }
  }

 private:
  void HandleNotification(bool emit_if_unchanged) {
    AccessibilityDisplayPreferences current = ReadMacDisplayPreferences();
    bool should_emit = false;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!listening_) {
        return;
      }
      if (emit_if_unchanged || !PreferencesEqual(current, last_snapshot_)) {
        last_snapshot_ = current;
        should_emit = true;
      }
    }
    if (!should_emit) {
      return;
    }
    if ([NSThread isMainThread]) {
      owner_->Emit<AccessibilityDisplayPreferencesChangedEvent>(current);
    } else {
      owner_->EmitAsync<AccessibilityDisplayPreferencesChangedEvent>(current);
    }
  }

  AccessibilityManager* owner_;
  std::mutex mutex_;
  bool listening_ = false;
  AccessibilityDisplayPreferences last_snapshot_;
  id workspace_observer_ = nil;
  id active_observer_ = nil;
};

AccessibilityManager::AccessibilityManager()
    : pimpl_(std::make_unique<Impl>(this)), enabled_(false) {}

AccessibilityManager::~AccessibilityManager() {
  ShutdownEmitter();
}

void AccessibilityManager::Enable() {
#if !defined(NATIVEAPI_APP_STORE)
  NSDictionary* options = @{(__bridge NSString*)kAXTrustedCheckOptionPrompt : @YES};
  AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)options);
#endif
}

bool AccessibilityManager::IsEnabled() {
#if defined(NATIVEAPI_APP_STORE)
  return false;
#else
  return AXIsProcessTrustedWithOptions(nil);
#endif
}

bool AccessibilityManager::OpenPermissionSettings() {
  @autoreleasepool {
    NSURL* url = [NSURL URLWithString:
        @"x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"];
    if (!url) {
      return false;
    }
    return [[NSWorkspace sharedWorkspace] openURL:url] == YES;
  }
}

bool AccessibilityManager::IsDisplayPreferencesSupported() {
  return true;
}

AccessibilityDisplayPreferences AccessibilityManager::GetDisplayPreferences() const {
  return ReadMacDisplayPreferences();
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
