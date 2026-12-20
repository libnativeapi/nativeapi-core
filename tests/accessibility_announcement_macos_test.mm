#import <Cocoa/Cocoa.h>

#include <iostream>
#include <thread>

#include "../src/accessibility_manager.h"
#include "../src/capi/accessibility_manager_c.h"

namespace {

int g_failures = 0;

void Check(bool condition, const char* description) {
  if (!condition) {
    std::cerr << "FAIL: " << description << "\n";
    ++g_failures;
  }
}

}  // namespace

int main() {
  @autoreleasepool {
    NSApplication* app = [NSApplication sharedApplication];
    [app setActivationPolicy:NSApplicationActivationPolicyProhibited];

    auto& manager = nativeapi::AccessibilityManager::GetInstance();

    Check(nativeapi::AccessibilityManager::IsAnnouncementSupported(),
          "IsAnnouncementSupported returns true on macOS");
    Check(native_accessibility_manager_is_announcement_supported(),
          "C API is_announcement_supported returns true on macOS");

    // Empty messages must be rejected without posting.
    Check(!manager.Announce(""), "Announce rejects empty message with default priority");
    Check(!manager.Announce("", nativeapi::AccessibilityAnnouncementPriority::High),
          "Announce rejects empty message with High priority");
    Check(!native_accessibility_manager_announce(
              "", NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_NORMAL),
          "C API rejects empty message");
    Check(!native_accessibility_manager_announce(
              nullptr, NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_HIGH),
          "C API rejects null message");

    // Create a window with a focused text field and verify announcements do not move focus.
    NSWindow* window =
        [[NSWindow alloc] initWithContentRect:NSMakeRect(100, 100, 320, 160)
                                    styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                      backing:NSBackingStoreBuffered
                                        defer:NO];
    NSTextField* field = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 60, 260, 24)];
    [[window contentView] addSubview:field];
    [window makeFirstResponder:field];
    NSResponder* initial_responder = [window firstResponder];
    Check(initial_responder != nil, "window has an active firstResponder before Announce");

    Check(manager.Announce("Saved successfully"),
          "Announce succeeds with Normal priority");
    Check([window firstResponder] == initial_responder,
          "Normal announcement preserves firstResponder");

    Check(manager.Announce("Validation failed",
                           nativeapi::AccessibilityAnnouncementPriority::High),
          "Announce succeeds with High priority");
    Check([window firstResponder] == initial_responder,
          "High announcement preserves firstResponder");

    Check(native_accessibility_manager_announce(
              "Copied to clipboard", NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_NORMAL),
          "C API Announce succeeds with Normal priority");
    Check(native_accessibility_manager_announce(
              "Connection lost", NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_HIGH),
          "C API Announce succeeds with High priority");
    Check([window firstResponder] == initial_responder,
          "C API announcements preserve firstResponder");

    // Calling from a background thread should also succeed cleanly.
    bool bg_ok = false;
    std::thread bg([&]() {
      bg_ok = manager.Announce("Background status update",
                               nativeapi::AccessibilityAnnouncementPriority::Normal);
    });
    bg.join();
    Check(bg_ok, "Announce succeeds when called from a background thread");

    // Drain the main runloop briefly so the async background dispatch executes.
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
    Check([window firstResponder] == initial_responder,
          "Background announcement preserves firstResponder");

    [window close];
  }

  return g_failures == 0 ? 0 : 1;
}
