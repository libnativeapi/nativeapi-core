#import <Cocoa/Cocoa.h>

#include <iostream>
#include <memory>

#include "../src/application.h"
#include "../src/capi/window_c.h"
#include "../src/window.h"
#include "../src/window_manager.h"

namespace {

int g_failures = 0;

void Check(bool condition, const char* description) {
  if (!condition) {
    std::cerr << "FAIL: " << description << "\n";
    ++g_failures;
  }
}

bool EffectiveIsDark(NSWindow* window) {
  [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
  if (@available(macOS 10.14, *)) {
    NSAppearanceName match =
        [window.effectiveAppearance bestMatchFromAppearancesWithNames:@[
          NSAppearanceNameAqua, NSAppearanceNameDarkAqua
        ]];
    return [match isEqualToString:NSAppearanceNameDarkAqua];
  }
  return false;
}

}  // namespace

int main() {
  @autoreleasepool {
    NSApplication* app = [NSApplication sharedApplication];
    [app setActivationPolicy:NSApplicationActivationPolicyProhibited];

    Check(nativeapi::Window::IsBrightnessSupported(),
          "Window::IsBrightnessSupported returns true on macOS");
    Check(native_window_is_brightness_supported(),
          "C API native_window_is_brightness_supported returns true on macOS");

    auto win_a = std::make_shared<nativeapi::Window>();
    auto win_b = std::make_shared<nativeapi::Window>();
    NSWindow* ns_a = (__bridge NSWindow*)win_a->GetNativeObject();
    NSWindow* ns_b = (__bridge NSWindow*)win_b->GetNativeObject();
    Check(ns_a != nil && ns_b != nil, "Both native NSWindows created");
    [ns_a orderBack:nil];
    [ns_b orderBack:nil];

    Check(!win_a->IsStatusBarWindow(), "Normal window A is not a status bar window");
    Check(!win_b->IsStatusBarWindow(), "Normal window B is not a status bar window");
    Check(win_a->GetBrightness() == nativeapi::Brightness::System,
          "Window A starts with Brightness::System");
    Check(win_b->GetBrightness() == nativeapi::Brightness::System,
          "Window B starts with Brightness::System");

    // Independent per-window overrides: A = Light, B = Dark.
    Check(win_a->SetBrightness(nativeapi::Brightness::Light),
          "Window A SetBrightness(Light) succeeds");
    Check(win_b->SetBrightness(nativeapi::Brightness::Dark),
          "Window B SetBrightness(Dark) succeeds");
    Check(win_a->GetBrightness() == nativeapi::Brightness::Light,
          "Window A reports Brightness::Light");
    Check(win_b->GetBrightness() == nativeapi::Brightness::Dark,
          "Window B reports Brightness::Dark");
    Check(!EffectiveIsDark(ns_a), "Window A effective appearance is Light");
    Check(EffectiveIsDark(ns_b), "Window B effective appearance is Dark");

    // Precedence: per-window override wins over Application::SetBrightness().
    auto& application = nativeapi::Application::GetInstance();
    Check(application.SetBrightness(nativeapi::Brightness::Dark),
          "Application SetBrightness(Dark) succeeds");
    Check(!EffectiveIsDark(ns_a),
          "Window A Light override takes precedence over Application Dark");
    Check(EffectiveIsDark(ns_b), "Window B remains Dark");

    // Clearing Window A override resumes inheriting Application Dark.
    Check(win_a->SetBrightness(nativeapi::Brightness::System),
          "Window A SetBrightness(System) clears override");
    Check(win_a->GetBrightness() == nativeapi::Brightness::System,
          "Window A reports Brightness::System after clearing");
    Check(ns_a.appearance == nil, "Window A NSWindow.appearance is nil after clearing");
    Check(EffectiveIsDark(ns_a),
          "Window A inherits Application Dark once per-window override is cleared");

    // Switching Application to Light updates Window A, while Window B keeps Dark override.
    Check(application.SetBrightness(nativeapi::Brightness::Light),
          "Application SetBrightness(Light) succeeds");
    Check(!EffectiveIsDark(ns_a), "Window A follows Application Light");
    Check(EffectiveIsDark(ns_b),
          "Window B Dark override takes precedence over Application Light");

    // Clearing Application and Window B overrides returns both to following system.
    Check(application.SetBrightness(nativeapi::Brightness::System),
          "Application SetBrightness(System) succeeds");
    Check(win_b->SetBrightness(nativeapi::Brightness::System),
          "Window B SetBrightness(System) clears override");
    Check(ns_b.appearance == nil, "Window B NSWindow.appearance is nil after clearing");
    const bool sys_is_dark =
        application.GetSystemBrightness() == nativeapi::Brightness::Dark;
    Check(EffectiveIsDark(ns_a) == sys_is_dark,
          "Window A matches system appearance after clearing overrides");
    Check(EffectiveIsDark(ns_b) == sys_is_dark,
          "Window B matches system appearance after clearing overrides");

    // Status bar host window identification and protection.
    NSStatusItem* status_item =
        [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
    NSWindow* status_ns_window = status_item.button.window;
    if (status_ns_window) {
      auto status_win =
          std::make_shared<nativeapi::Window>((__bridge void*)status_ns_window);
      Check(status_win->IsStatusBarWindow(),
            "NSStatusBarWindow is identified by IsStatusBarWindow()");
      NSAppearance* original_appearance = status_ns_window.appearance;
      Check(!status_win->SetBrightness(nativeapi::Brightness::Dark),
            "SetBrightness refuses to mutate NSStatusBarWindow");
      Check(status_ns_window.appearance == original_appearance,
            "NSStatusBarWindow appearance remains unchanged");
    }
    [[NSStatusBar systemStatusBar] removeStatusItem:status_item];

    // Closing windows must not crash subsequent queries/operations.
    win_a->Close();
    win_b->Close();
    (void)win_a->GetBrightness();
    (void)win_b->SetBrightness(nativeapi::Brightness::System);
  }

  return g_failures == 0 ? 0 : 1;
}
