#import <Cocoa/Cocoa.h>

#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>

#include "../src/window.h"

int main() {
  @autoreleasepool {
    [NSApplication sharedApplication];

    auto window = std::make_shared<nativeapi::Window>();
    assert(window->GetId() != nativeapi::IdAllocator::kInvalidId);

    // Non-fullscreen desktop window returns zero safe-area & keyboard insets.
    const auto safe = window->GetSafeAreaInsets();
    assert(safe.top == 0.0 && safe.right == 0.0 && safe.bottom == 0.0 && safe.left == 0.0);
    const auto kb = window->GetKeyboardInsets();
    assert(kb.top == 0.0 && kb.right == 0.0 && kb.bottom == 0.0 && kb.left == 0.0);

    // Unsupported mobile-only policies return false / neutral defaults on macOS.
    assert(!window->SetEdgeToEdge(true));
    assert(!window->IsEdgeToEdge());
    assert(!window->SetSystemBarContentBrightness(nativeapi::Brightness::Light));
    assert(window->GetSystemBarContentBrightness() == nativeapi::Brightness::System);
    assert(!window->SetPreferredOrientation(nativeapi::WindowOrientation::Portrait));
    assert(window->GetPreferredOrientation() == nativeapi::WindowOrientation::Unspecified);
    assert(!window->SetScreenLuminance(0.5));
    assert(!window->SetScreenLuminance(std::numeric_limits<double>::quiet_NaN()));
    assert(window->GetScreenLuminance() == -1.0);

    // KeepScreenOn on hidden window records state and releases cleanly on hide/close.
    assert(!window->IsKeepScreenOn());
    assert(window->SetKeepScreenOn(true));
    assert(window->IsKeepScreenOn());

    // Show acquires IOPMAssertion, Hide releases it while retaining requested state.
    window->ShowInactive();
    assert(window->IsKeepScreenOn());
    window->Hide();
    assert(window->IsKeepScreenOn());

    // Explicit disable clears requested state.
    assert(window->SetKeepScreenOn(false));
    assert(!window->IsKeepScreenOn());

    // Re-enable then close native NSWindow -> automatically unregisters keep-screen-on.
    assert(window->SetKeepScreenOn(true));
    assert(window->IsKeepScreenOn());
    NSWindow* ns_win = (__bridge NSWindow*)window->GetNativeObject();
    assert(ns_win != nil);
    [ns_win close];
    assert(!window->IsKeepScreenOn());

    std::cout << "window_mobile_macos_test passed" << std::endl;
  }
  return 0;
}
