#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/runtime.h>

#include <cmath>
#include <iostream>
#include <limits>
#include <memory>

#include "../src/application.h"
#include "../src/window.h"
#include "../src/window_drag_session.h"

extern const void* kWindowDragUnconstrainedKey;
void NativeApiInstallUnconstrainedFrameOverride(NSWindow* window);

using nativeapi::Application;
using nativeapi::TitleBarStyle;
using nativeapi::Window;
using nativeapi::WindowCornerPreference;
using nativeapi::WindowDragSession;
using nativeapi::WindowPasteRequestedEvent;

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

    int failures = 0;
    auto check = [&](bool ok, const char* what) {
      if (!ok) {
        std::cerr << "FAIL: " << what << std::endl;
        ++failures;
      }
    };

    Application::GetInstance();

    auto window = std::make_shared<Window>();
    window->SetContentSize({420, 300});
    NSWindow* ns_window = (__bridge NSWindow*)window->GetNativeObject();
    check(ns_window != nil, "NSWindow created");
    if (!ns_window) return 1;

    // 1. TitleBarStyle::Compact
    window->SetTitleBarStyle(TitleBarStyle::Compact);
    check(window->GetTitleBarStyle() == TitleBarStyle::Compact, "GetTitleBarStyle returns Compact");
    check((ns_window.styleMask & NSWindowStyleMaskFullSizeContentView) != 0,
          "Compact enables fullSizeContentView");
    check(ns_window.titleVisibility == NSWindowTitleHidden, "Compact hides title text");
    check(ns_window.titlebarAppearsTransparent == YES, "Compact makes titlebar transparent");
    check(ns_window.toolbar != nil, "Compact installs NSToolbar");
    if (ns_window.toolbar) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      check(ns_window.toolbar.showsBaselineSeparator == NO,
            "Compact toolbar disables baseline separator");
#pragma clang diagnostic pop
    }
    if (@available(macOS 11.0, *)) {
      check(ns_window.toolbarStyle == NSWindowToolbarStyleUnifiedCompact,
            "Compact sets unifiedCompact toolbarStyle");
      check(ns_window.titlebarSeparatorStyle == NSTitlebarSeparatorStyleNone,
            "Compact sets titlebarSeparatorStyle none");
    }
    check(ns_window.delegate != nil &&
              [ns_window.delegate
                  respondsToSelector:@selector(window:willUseFullScreenPresentationOptions:)],
          "Compact provides fullscreen presentation options delegate");
    if (ns_window.delegate &&
        [ns_window.delegate
            respondsToSelector:@selector(window:willUseFullScreenPresentationOptions:)]) {
      const NSApplicationPresentationOptions opts =
          [ns_window.delegate window:ns_window
              willUseFullScreenPresentationOptions:NSApplicationPresentationFullScreen];
      check((opts & NSApplicationPresentationAutoHideToolbar) != 0,
            "Compact fullscreen options include autoHideToolbar");
    }

    // Switching back to Normal removes our compact toolbar.
    window->SetTitleBarStyle(TitleBarStyle::Normal);
    check(window->GetTitleBarStyle() == TitleBarStyle::Normal, "GetTitleBarStyle returns Normal");
    check(ns_window.toolbar == nil, "Switching to Normal clears compact NSToolbar");

    // 2. Corner preference & explicit corner radius
    check(Window::IsCornerPreferenceSupported(), "macOS reports corner preference supported");
    check(window->SetCornerPreference(WindowCornerPreference::Round),
          "SetCornerPreference(Round) succeeds");
    check(window->GetCornerPreference() == WindowCornerPreference::Round,
          "GetCornerPreference returns Round");
    check(std::fabs(window->GetCornerRadius() - 10.0) < 0.01,
          "Round sets 10pt corner radius");
    check(ns_window.contentView.wantsLayer == YES &&
              std::fabs(ns_window.contentView.layer.cornerRadius - 10.0) < 0.01 &&
              ns_window.contentView.layer.masksToBounds == YES,
          "Round applies layer cornerRadius and masksToBounds");

    check(window->SetCornerPreference(WindowCornerPreference::RoundSmall),
          "SetCornerPreference(RoundSmall) succeeds");
    check(std::fabs(window->GetCornerRadius() - 6.0) < 0.01,
          "RoundSmall sets 6pt corner radius");

    check(window->SetCornerRadius(14.5), "SetCornerRadius(14.5) succeeds");
    check(std::fabs(window->GetCornerRadius() - 14.5) < 0.01,
          "GetCornerRadius returns 14.5");
    check(std::fabs(ns_window.contentView.layer.cornerRadius - 14.5) < 0.01,
          "Explicit cornerRadius updates contentView layer");

    check(!window->SetCornerRadius(-1.0), "Negative cornerRadius is rejected");
    check(!window->SetCornerRadius(std::numeric_limits<double>::quiet_NaN()),
          "NaN cornerRadius is rejected");
    check(std::fabs(window->GetCornerRadius() - 14.5) < 0.01,
          "Rejected cornerRadius preserves previous value");

    check(window->SetCornerRadius(0.0), "SetCornerRadius(0.0) succeeds");
    check(std::fabs(window->GetCornerRadius()) < 0.01, "GetCornerRadius returns 0.0");
    check(window->GetCornerPreference() == WindowCornerPreference::DoNotRound,
          "Zero radius maps preference to DoNotRound");

    check(window->SetCornerPreference(WindowCornerPreference::Default),
          "SetCornerPreference(Default) succeeds");
    check(window->GetCornerPreference() == WindowCornerPreference::Default,
          "GetCornerPreference returns Default");
    check(ns_window.contentView.layer.masksToBounds == NO,
          "Default clears masksToBounds");

    // 3. Attached sheet & accessibility
    check(!window->HasAttachedSheet(), "HasAttachedSheet is false without sheet");
    window->SetAccessibilityTitle("Floating Panel");
    check(window->GetAccessibilityTitle() == "Floating Panel",
          "Set/GetAccessibilityTitle round-trips");
    check([[ns_window accessibilityTitle] isEqualToString:@"Floating Panel"],
          "NSWindow accessibilityTitle updated");

    window->SetCloseButtonAccessibilityIdentifier("panel.close");
    check(window->GetCloseButtonAccessibilityIdentifier() == "panel.close",
          "Set/GetCloseButtonAccessibilityIdentifier round-trips");
    NSButton* close_button = [ns_window standardWindowButton:NSWindowCloseButton];
    if (close_button) {
      check([[close_button accessibilityIdentifier] isEqualToString:@"panel.close"],
            "NSWindow close button accessibilityIdentifier updated");
    }

    // 4. WindowDragSession constrainFrameRect override
    NativeApiInstallUnconstrainedFrameOverride(ns_window);
    NSScreen* primary = [NSScreen screens].firstObject;
    if (primary) {
      // Request a frame above the menu bar; normally AppKit clamps this down.
      const NSRect high_frame =
          NSMakeRect(100.0, NSMaxY(primary.frame) - 10.0, 300.0, 200.0);
      const NSRect normal_constrained = [ns_window constrainFrameRect:high_frame toScreen:primary];
      objc_setAssociatedObject(ns_window, kWindowDragUnconstrainedKey, @YES,
                               OBJC_ASSOCIATION_RETAIN_NONATOMIC);
      const NSRect drag_unconstrained = [ns_window constrainFrameRect:high_frame toScreen:primary];
      objc_setAssociatedObject(ns_window, kWindowDragUnconstrainedKey, nil,
                               OBJC_ASSOCIATION_RETAIN_NONATOMIC);
      const NSRect restored_constrained = [ns_window constrainFrameRect:high_frame toScreen:primary];
      check(NSEqualRects(drag_unconstrained, high_frame),
            "constrainFrameRect returns frame unconstrained during active drag");
      check(NSEqualRects(restored_constrained, normal_constrained),
            "constrainFrameRect restores normal AppKit constraints after drag");
    }

    // 5. WindowPasteRequestedEvent on Cmd+V when focus is not in text input
    [ns_window orderBack:nil];
    int paste_count = 0;
    const size_t paste_listener = window->AddListener<WindowPasteRequestedEvent>(
        [&](const WindowPasteRequestedEvent& ev) {
          if (ev.GetWindowId() == window->GetId()) ++paste_count;
        });
    [ns_window makeFirstResponder:ns_window.contentView];
    NSEvent* cmd_v = [NSEvent keyEventWithType:NSEventTypeKeyDown
                                      location:NSZeroPoint
                                 modifierFlags:NSEventModifierFlagCommand
                                     timestamp:0
                                  windowNumber:ns_window.windowNumber
                                       context:nil
                                    characters:@"v"
                   charactersIgnoringModifiers:@"v"
                                     isARepeat:NO
                                       keyCode:9];
    DispatchThroughAppKit(cmd_v);
    check(paste_count == 1, "Cmd+V emits WindowPasteRequestedEvent when focus is not in text input");

    // When an NSTextView holds first responder, Cmd+V must NOT emit WindowPasteRequestedEvent.
    NSTextView* text_view = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 100, 30)];
    [ns_window.contentView addSubview:text_view];
    [ns_window makeFirstResponder:text_view];
    DispatchThroughAppKit(cmd_v);
    check(paste_count == 1, "Cmd+V suppressed when NSTextView holds first responder");
    [text_view removeFromSuperview];
    window->RemoveListener(paste_listener);
    [ns_window orderOut:nil];

    if (failures == 0) {
      std::cout << "window_shell_macos_test: all passed" << std::endl;
    }
    return failures == 0 ? 0 : 1;
  }
}
