#import <Cocoa/Cocoa.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <iostream>
#include <memory>

#include "../src/application.h"
#include "../src/foundation/dispatcher.h"
#include "../src/system_colors.h"
#include "../src/window.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  }
}

unsigned char ToByte(CGFloat v) {
  const double clamped = std::clamp(static_cast<double>(v), 0.0, 1.0);
  return static_cast<unsigned char>(std::clamp<long>(std::lround(clamped * 255.0), 0, 255));
}

nativeapi::Color ExpectedColor(NSAppearance* appearance, NSColor* (^color_block)(void)) {
  __block nativeapi::Color out = nativeapi::Color::Transparent;
  auto resolve = ^{
    NSColor* c = color_block();
    NSColor* srgb = [c colorUsingColorSpace:[NSColorSpace sRGBColorSpace]];
    if (srgb) {
      CGFloat r = 0, g = 0, b = 0, a = 0;
      [srgb getRed:&r green:&g blue:&b alpha:&a];
      out = nativeapi::Color::FromRGBA(ToByte(r), ToByte(g), ToByte(b), ToByte(a));
    }
  };
  if (@available(macOS 11.0, *)) {
    [appearance performAsCurrentDrawingAppearance:resolve];
  } else {
    NSAppearance* prev = [NSAppearance currentAppearance];
    [NSAppearance setCurrentAppearance:appearance];
    resolve();
    [NSAppearance setCurrentAppearance:prev];
  }
  return out;
}

bool SameColor(nativeapi::Color a, nativeapi::Color b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

void VerifyWindowMatchesAppKit(const std::shared_ptr<nativeapi::Window>& win,
                               NSWindow* ns_win,
                               nativeapi::Brightness expected_brightness,
                               const char* tag) {
  [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
  auto snap = nativeapi::SystemColors::GetInstance().GetWindowSnapshot(win);
  Check(snap.valid, tag);
  Check(snap.color_space == nativeapi::SystemColorSpace::SRGB, "SRGB color space");
  Check(snap.effective_brightness == expected_brightness, "effective_brightness matches");
  Check(snap.per_window_appearance_supported, "per_window_appearance_supported is true on macOS");

  NSAppearance* eff = ns_win.effectiveAppearance;
  Check(SameColor(snap.primary_text.color, ExpectedColor(eff, ^{ return [NSColor labelColor]; })),
        "primary_text matches NSColor.labelColor");
  Check(SameColor(snap.secondary_text.color,
                  ExpectedColor(eff, ^{ return [NSColor secondaryLabelColor]; })),
        "secondary_text matches NSColor.secondaryLabelColor");
  Check(SameColor(snap.disabled_text.color,
                  ExpectedColor(eff, ^{ return [NSColor disabledControlTextColor]; })),
        "disabled_text matches NSColor.disabledControlTextColor");
  Check(SameColor(snap.window_background.color,
                  ExpectedColor(eff, ^{ return [NSColor windowBackgroundColor]; })),
        "window_background matches NSColor.windowBackgroundColor");
  Check(SameColor(snap.control_background.color,
                  ExpectedColor(eff, ^{ return [NSColor controlBackgroundColor]; })),
        "control_background matches NSColor.controlBackgroundColor");
  Check(SameColor(snap.separator.color, ExpectedColor(eff, ^{ return [NSColor separatorColor]; })),
        "separator matches NSColor.separatorColor");
  Check(SameColor(snap.accent.color, ExpectedColor(eff, ^{ return [NSColor controlAccentColor]; })),
        "accent matches NSColor.controlAccentColor");
  Check(SameColor(snap.selected_background.color,
                  ExpectedColor(eff, ^{ return [NSColor selectedContentBackgroundColor]; })),
        "selected_background matches NSColor.selectedContentBackgroundColor");
  Check(SameColor(snap.selected_text.color,
                  ExpectedColor(eff, ^{ return [NSColor alternateSelectedControlTextColor]; })),
        "selected_text matches NSColor.alternateSelectedControlTextColor");
  Check(SameColor(snap.unfocused_selected_background.color,
                  ExpectedColor(eff, ^{
                    return [NSColor unemphasizedSelectedContentBackgroundColor];
                  })),
        "unfocused_selected_background matches NSColor.unemphasizedSelectedContentBackgroundColor");
  Check(SameColor(snap.unfocused_selected_text.color,
                  ExpectedColor(eff, ^{ return [NSColor unemphasizedSelectedTextColor]; })),
        "unfocused_selected_text matches NSColor.unemphasizedSelectedTextColor");
  Check(SameColor(snap.focus_ring.color,
                  ExpectedColor(eff, ^{ return [NSColor keyboardFocusIndicatorColor]; })),
        "focus_ring matches NSColor.keyboardFocusIndicatorColor");

  // Translucent semantic colors must preserve non-opaque straight alpha.
  Check(snap.secondary_text.color.a > 0 && snap.secondary_text.color.a < 255,
        "secondary_text preserves native straight alpha");
  Check(snap.separator.color.a > 0 && snap.separator.color.a < 255,
        "separator preserves native straight alpha");
}

}  // namespace

int main() {
  @autoreleasepool {
    NSApplication* app = [NSApplication sharedApplication];
    [app setActivationPolicy:NSApplicationActivationPolicyProhibited];

    auto win_a = std::make_shared<nativeapi::Window>();
    auto win_b = std::make_shared<nativeapi::Window>();
    NSWindow* ns_a = (__bridge NSWindow*)win_a->GetNativeObject();
    NSWindow* ns_b = (__bridge NSWindow*)win_b->GetNativeObject();
    Check(ns_a != nil && ns_b != nil, "Both NSWindows created");
    [ns_a orderBack:nil];
    [ns_b orderBack:nil];

    // Two windows independently override Light and Dark.
    Check(win_a->SetBrightness(nativeapi::Brightness::Light), "win_a Light");
    Check(win_b->SetBrightness(nativeapi::Brightness::Dark), "win_b Dark");
    VerifyWindowMatchesAppKit(win_a, ns_a, nativeapi::Brightness::Light, "win_a Light parity");
    VerifyWindowMatchesAppKit(win_b, ns_b, nativeapi::Brightness::Dark, "win_b Dark parity");

    // Application Dark override must not bleed into win_a.
    auto& native_app = nativeapi::Application::GetInstance();
    Check(native_app.SetBrightness(nativeapi::Brightness::Dark), "App Dark");
    VerifyWindowMatchesAppKit(win_a, ns_a, nativeapi::Brightness::Light,
                              "win_a Light unaffected by App Dark");

    // Clearing win_a resumes inheriting App Dark.
    Check(win_a->SetBrightness(nativeapi::Brightness::System), "win_a clear override");
    VerifyWindowMatchesAppKit(win_a, ns_a, nativeapi::Brightness::Dark,
                              "win_a inherits App Dark after clear");

    // Restore Application and win_b to System.
    Check(native_app.SetBrightness(nativeapi::Brightness::System), "App System");
    Check(win_b->SetBrightness(nativeapi::Brightness::System), "win_b System");

    // Observe appearance change + unsubscribe + close cleanup.
    auto& colors = nativeapi::SystemColors::GetInstance();
    Check(win_a->SetBrightness(nativeapi::Brightness::Light), "win_a Light for observe");
    Check(colors.ObserveWindow(win_a), "ObserveWindow(win_a)");
    std::atomic<int> changes{0};
    const size_t lid = colors.AddListener<nativeapi::SystemColorsChangedEvent>(
        [&](const nativeapi::SystemColorsChangedEvent& ev) {
          if (ev.GetWindowId() == win_a->GetId()) {
            changes.fetch_add(1);
          }
        });
    Check(win_a->SetBrightness(nativeapi::Brightness::Dark), "win_a Dark triggers change");
    nativeapi::RunMainThreadLoopFor(50);
    Check(changes.load() >= 1, "observed macOS appearance change delivered");

    const int before_remove = changes.load();
    colors.RemoveListener(lid);
    Check(win_a->SetBrightness(nativeapi::Brightness::Light), "win_a Light after RemoveListener");
    nativeapi::RunMainThreadLoopFor(50);
    Check(changes.load() == before_remove, "no callback after RemoveListener");

    const nativeapi::WindowId id_a = win_a->GetId();
    win_a->Close();
    nativeapi::RunMainThreadLoopFor(50);
    Check(!colors.IsObservingWindow(id_a), "NSWindowWillCloseNotification detached observation");
    Check(!colors.GetWindowSnapshot(win_a).valid, "closed NSWindow returns invalid snapshot");

    win_b->Close();
  }

  if (g_failures == 0) {
    std::cout << "PASS: system_colors_macos_test" << std::endl;
    return 0;
  }
  std::cerr << "FAILED: system_colors_macos_test (" << g_failures << " failure(s))" << std::endl;
  return 1;
}
