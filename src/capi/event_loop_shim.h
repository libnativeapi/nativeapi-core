#pragma once

// Header-only helper shared by bindings (JS, Python, ...) that pump the native
// desktop event loop from a foreign runtime loop (Node/libuv, asyncio, etc.).
// Intentionally header-only so bindings that vendor `core/` into `cxx_impl/`
// can include `"capi/event_loop_shim.h"` without modifying core's CMake build.

#include <cstdint>

#include "application_c.h"
#include "window_c.h"
#include "../foundation/dispatcher.h"

#if defined(__APPLE__) && defined(__OBJC__)
#import <Cocoa/Cocoa.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif !defined(__APPLE__)
#include <glib.h>
#endif

namespace nativeapi::capi {

inline void ShowPrimaryWindow(uint64_t window) {
  if (window == 0) {
    return;
  }
  native_application_set_primary_window(window);
  native_window_show(window);
  native_window_focus(window);
}

inline bool IsPlatformMainThread() {
  return nativeapi::IsMainThread();
}

#if defined(__APPLE__) && defined(__OBJC__)

inline void StartPlatformEventLoop(uint64_t window) {
  // Creating the Application singleton installs its NSApplication delegate.
  (void)native_application_is_running();
  static bool launched = false;
  if (!launched) {
    launched = true;
    // What -[NSApplication run] does before its first event; posts
    // applicationDidFinishLaunching: (the "started" event).
    [NSApp finishLaunching];
  }
  // A process started from a terminal is not frontmost; bring it forward the
  // way launching an app bundle would.
  [NSApp activateIgnoringOtherApps:YES];
  ShowPrimaryWindow(window);
}

inline int PumpPlatformEventLoop() {
  @autoreleasepool {
    // Running the loop for each event also drains the main dispatch queue,
    // which carries RunOnMainThread() work and EmitAsync() events.
    for (;;) {
      NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                          untilDate:[NSDate distantPast]
                                             inMode:NSDefaultRunLoopMode
                                            dequeue:YES];
      if (event == nil) {
        break;
      }
      [NSApp sendEvent:event];
    }
    [NSApp updateWindows];
  }
  return -1;
}

#elif defined(_WIN32)

inline void StartPlatformEventLoop(uint64_t window) {
  ShowPrimaryWindow(window);
}

inline int PumpPlatformEventLoop() {
  MSG msg;
  while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
    // Application::Quit() posts WM_QUIT, exactly as it would to Run().
    if (msg.message == WM_QUIT) {
      return static_cast<int>(msg.wParam);
    }
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  return -1;
}

#elif !defined(__APPLE__)

inline void StartPlatformEventLoop(uint64_t window) {
  ShowPrimaryWindow(window);
}

inline int PumpPlatformEventLoop() {
  // GTK dispatches everything, including RunOnMainThread() work, through the
  // default main context.
  while (g_main_context_iteration(nullptr, FALSE)) {
  }
  return -1;
}

#endif

}  // namespace nativeapi::capi
