#import <Cocoa/Cocoa.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

#include "../src/capi/window_c.h"
#include "../src/foundation/keyboard.h"
#include "../src/window.h"

namespace {

void Check(bool condition, const char* message) {
  if (!condition) {
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::exit(1);
  }
}

}  // namespace

@interface ModifierProbeView : NSView
@property(nonatomic, assign) nativeapi::Window* nativeWindow;
@property(nonatomic, assign) uint32_t capturedModifiers;
@property(nonatomic, assign) BOOL handledMouseDown;
@end

@implementation ModifierProbeView
- (BOOL)acceptsFirstMouse:(NSEvent*)event {
  (void)event;
  return YES;
}
- (void)mouseDown:(NSEvent*)event {
  (void)event;
  self.handledMouseDown = YES;
  if (self.nativeWindow) {
    self.capturedModifiers = self.nativeWindow->GetCurrentModifiers();
  }
}
@end

static void DispatchThroughAppKit(NSEvent* event) {
  [NSApp postEvent:event atStart:YES];
  NSEvent* next = [NSApp nextEventMatchingMask:NSEventMaskAny
                                     untilDate:[NSDate dateWithTimeIntervalSinceNow:0.2]
                                        inMode:NSDefaultRunLoopMode
                                       dequeue:YES];
  if (next) {
    [NSApp sendEvent:next];
  }
}

int main() {
  @autoreleasepool {
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
    [NSApp finishLaunching];

    auto window1 = std::make_shared<nativeapi::Window>();
    NSWindow* ns_win1 = (__bridge NSWindow*)window1->GetNativeObject();
    Check(ns_win1 != nil, "window1 should have NSWindow");
    [ns_win1 setFrame:NSMakeRect(100, 100, 300, 200) display:NO];
    [ns_win1 orderBack:nil];

    auto window2 = std::make_shared<nativeapi::Window>();
    NSWindow* ns_win2 = (__bridge NSWindow*)window2->GetNativeObject();
    Check(ns_win2 != nil, "window2 should have NSWindow");
    [ns_win2 setFrame:NSMakeRect(420, 100, 300, 200) display:NO];
    [ns_win2 orderBack:nil];

    // 1. Initial Caps Lock state matches live NSEvent.modifierFlags.
    const bool live_caps = ([NSEvent modifierFlags] & NSEventModifierFlagCapsLock) != 0;
    Check(window1->IsCapsLockOn() == live_caps,
          "IsCapsLockOn should match live NSEvent modifierFlags");

    // 2. Current input event modifier snapshot during a Shift+Cmd click.
    ModifierProbeView* probe = [[ModifierProbeView alloc] initWithFrame:NSMakeRect(0, 0, 300, 200)];
    probe.nativeWindow = window1.get();
    [ns_win1.contentView addSubview:probe];

    NSEvent* click_event =
        [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
                           location:NSMakePoint(50, 50)
                      modifierFlags:(NSEventModifierFlagShift | NSEventModifierFlagCommand)
                          timestamp:0
                       windowNumber:ns_win1.windowNumber
                            context:nil
                        eventNumber:1
                         clickCount:1
                           pressure:1.0];
    DispatchThroughAppKit(click_event);
    Check(probe.handledMouseDown, "probe view should receive synthetic mouseDown");
    const uint32_t expected_click_mods =
        static_cast<uint32_t>(nativeapi::ModifierKey::Shift) |
        static_cast<uint32_t>(nativeapi::ModifierKey::Meta);
    Check((probe.capturedModifiers & expected_click_mods) == expected_click_mods,
          "GetCurrentModifiers during click should capture Shift+Meta from currentEvent");

    // 3. Window-scoped modifier & Caps Lock observation without global keyboard permissions.
    std::vector<uint32_t> observed;
    const size_t listener_id = window1->AddListener<nativeapi::WindowModifiersChangedEvent>(
        [&observed](const nativeapi::WindowModifiersChangedEvent& e) {
          observed.push_back(e.GetModifiers());
        });

    const uint32_t caps_and_shift =
        static_cast<uint32_t>(nativeapi::ModifierKey::CapsLock) |
        static_cast<uint32_t>(nativeapi::ModifierKey::Shift);
    NSEvent* flags_on =
        [NSEvent keyEventWithType:NSEventTypeFlagsChanged
                         location:NSZeroPoint
                    modifierFlags:(NSEventModifierFlagCapsLock | NSEventModifierFlagShift)
                        timestamp:0
                     windowNumber:ns_win1.windowNumber
                          context:nil
                       characters:@""
      charactersIgnoringModifiers:@""
                        isARepeat:NO
                          keyCode:57];
    DispatchThroughAppKit(flags_on);
    Check(observed.size() == 1 && observed.back() == caps_and_shift,
          "window1 should emit WindowModifiersChangedEvent with CapsLock+Shift");

    // Events targeting window2 must not notify window1.
    NSEvent* other_window_flags =
        [NSEvent keyEventWithType:NSEventTypeFlagsChanged
                         location:NSZeroPoint
                    modifierFlags:NSEventModifierFlagControl
                        timestamp:0
                     windowNumber:ns_win2.windowNumber
                          context:nil
                       characters:@""
      charactersIgnoringModifiers:@""
                        isARepeat:NO
                          keyCode:59];
    DispatchThroughAppKit(other_window_flags);
    Check(observed.size() == 1, "window1 must ignore FlagsChanged events for window2");

    // Clearing Caps Lock emits updated modifier bitmask.
    NSEvent* flags_off =
        [NSEvent keyEventWithType:NSEventTypeFlagsChanged
                         location:NSZeroPoint
                    modifierFlags:0
                        timestamp:0
                     windowNumber:ns_win1.windowNumber
                          context:nil
                       characters:@""
      charactersIgnoringModifiers:@""
                        isARepeat:NO
                          keyCode:57];
    DispatchThroughAppKit(flags_off);
    Check(observed.size() == 2 && observed.back() == 0,
          "window1 should emit WindowModifiersChangedEvent with cleared modifiers");

    // Removing the listener stops all notifications.
    window1->RemoveListener(listener_id);
    DispatchThroughAppKit(flags_on);
    Check(observed.size() == 2, "removing listener must stop WindowModifiersChangedEvent delivery");

    // 4. C ABI parity check.
    native_window_t c_win = native_window_create();
    Check(c_win != 0, "C ABI window creation should succeed");
    Check(native_window_is_caps_lock_on(c_win) == live_caps,
          "C ABI native_window_is_caps_lock_on should match live state");
    (void)native_window_get_current_modifiers(c_win);
    native_window_free(c_win);
    Check(native_window_get_current_modifiers(0) == 0,
          "C ABI null handle should return 0 modifiers");
    Check(!native_window_is_caps_lock_on(0), "C ABI null handle should return false for Caps Lock");
    [ns_win1 orderOut:nil];
    [ns_win2 orderOut:nil];
  }

  std::printf("PASS: window_modifiers_macos_test\n");
  return 0;
}
