// Regression test for Issue #237 (macOS): application activation, window focus,
// native key window, native main window, and control focus state/notifications.
//
// Covers:
// - Explicit capability queries (IsKeyWindowSupported, IsMainWindowSupported)
// - Read-only queries never activating the app or stealing focus
// - Multi-window transitions: A -> B -> non-activating panel -> deactivate -> A
// - Closing the currently focused window while another window exists
// - Agreement between events and query snapshots once transitions settle
// - Complete callback silence after unsubscribing or destroying a window
//
// Exits with 77 (CTest SKIP) if the desktop session refuses application
// activation (for example in a headless or non-interactive environment).

#import <Cocoa/Cocoa.h>

#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "../src/application.h"
#include "../src/view.h"
#include "../src/window.h"
#include "../src/window_manager.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* label) {
  std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
  if (!ok) {
    ++g_failures;
  }
}

void Pump(double seconds) {
  NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:seconds];
  while ([deadline timeIntervalSinceNow] > 0) {
    NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                        untilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]
                                           inMode:NSDefaultRunLoopMode
                                          dequeue:YES];
    if (event) {
      [NSApp sendEvent:event];
    }
    [[NSRunLoop currentRunLoop] runMode:NSDefaultRunLoopMode
                             beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.005]];
  }
}

bool WaitFor(const std::function<bool()>& condition, double seconds = 3.0) {
  NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:seconds];
  while (!condition()) {
    if ([deadline timeIntervalSinceNow] <= 0) {
      return false;
    }
    Pump(0.02);
  }
  Pump(0.06);
  return condition();
}

void PrintSnapshot(const char* stage,
                   nativeapi::Application& app,
                   nativeapi::WindowManager& wm,
                   const nativeapi::Window& a,
                   const nativeapi::Window& b,
                   const nativeapi::Window& panel,
                   const nativeapi::TextField& field_a,
                   const nativeapi::TextField& field_b) {
  auto id_of = [](const std::shared_ptr<nativeapi::Window>& w) -> nativeapi::WindowId {
    return w ? w->GetId() : 0;
  };
  std::cout << "[snapshot:" << stage << "] appActive=" << app.IsActive()
            << " wmFocused=" << id_of(wm.GetFocused())
            << " wmKey=" << id_of(wm.GetKeyWindow())
            << " wmMain=" << id_of(wm.GetMainWindow())
            << " A(f=" << a.IsFocused() << ",k=" << a.IsKeyWindow() << ",m=" << a.IsMainWindow()
            << ",ctrl=" << field_a.IsFocused() << ")"
            << " B(f=" << b.IsFocused() << ",k=" << b.IsKeyWindow() << ",m=" << b.IsMainWindow()
            << ",ctrl=" << field_b.IsFocused() << ")"
            << " P(f=" << panel.IsFocused() << ",k=" << panel.IsKeyWindow()
            << ",m=" << panel.IsMainWindow() << ")" << std::endl;
}

bool ContainsEvent(const std::vector<std::string>& log, const std::string& target) {
  for (const auto& entry : log) {
    if (entry == target) {
      return true;
    }
  }
  return false;
}

int IndexOfEvent(const std::vector<std::string>& log, const std::string& target) {
  for (size_t i = 0; i < log.size(); ++i) {
    if (log[i] == target) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

int CountEvent(const std::vector<std::string>& log, const std::string& target) {
  int count = 0;
  for (const auto& entry : log) {
    if (entry == target) {
      ++count;
    }
  }
  return count;
}

}  // namespace

int main() {
  @autoreleasepool {
    using namespace nativeapi;

    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    [NSApp finishLaunching];

    auto& app = Application::GetInstance();
    auto& wm = WindowManager::GetInstance();

    // 1. Native key/main window capability queries.
    Check(Window::IsKeyWindowSupported(), "macOS reports native key-window support");
    Check(Window::IsMainWindowSupported(), "macOS reports native main-window support");

    Window a;
    Window b;
    Window panel;
    a.SetTitle("focus-state-A");
    b.SetTitle("focus-state-B");
    panel.SetTitle("focus-state-panel");
    a.SetBounds({120, 120, 320, 220});
    b.SetBounds({480, 120, 320, 220});
    panel.SetBounds({300, 380, 260, 160});
    panel.SetNonActivating(true);

    auto field_a = std::make_shared<TextField>("alpha");
    field_a->SetFrame({20, 20, 220, 32});
    a.GetContentView()->AddSubview(field_a);

    auto field_b = std::make_shared<TextField>("beta");
    field_b->SetFrame({20, 20, 220, 32});
    b.GetContentView()->AddSubview(field_b);

    const WindowId id_a = a.GetId();
    const WindowId id_b = b.GetId();
    const WindowId id_p = panel.GetId();

    auto label_for = [&](WindowId id) -> std::string {
      if (id == id_a) return "A";
      if (id == id_b) return "B";
      if (id == id_p) return "P";
      return "other";
    };

    // 2. Read-only queries before activation must not activate or steal focus.
    const bool active_before = app.IsActive();
    (void)wm.GetFocused();
    (void)wm.GetKeyWindow();
    (void)wm.GetMainWindow();
    (void)a.IsFocused();
    (void)a.IsKeyWindow();
    (void)a.IsMainWindow();
    (void)field_a->IsFocused();
    Pump(0.05);
    Check(app.IsActive() == active_before,
          "read-only queries before show do not change Application::IsActive()");
    Check(!a.IsFocused() && !a.IsKeyWindow() && !a.IsMainWindow(),
          "hidden window A reports false for focused/key/main");

    std::vector<std::string> log;
    std::vector<size_t> app_listeners;
    std::vector<size_t> wm_listeners;
    std::vector<size_t> field_a_listeners;
    std::vector<size_t> field_b_listeners;

    app_listeners.push_back(app.AddListener<ApplicationActivatedEvent>(
        [&](const ApplicationActivatedEvent&) { log.push_back("app:activated"); }));
    app_listeners.push_back(app.AddListener<ApplicationDeactivatedEvent>(
        [&](const ApplicationDeactivatedEvent&) { log.push_back("app:deactivated"); }));

    wm_listeners.push_back(wm.AddListener<WindowFocusedEvent>(
        [&](const WindowFocusedEvent& e) { log.push_back("win:focused:" + label_for(e.GetWindowId())); }));
    wm_listeners.push_back(wm.AddListener<WindowBlurredEvent>(
        [&](const WindowBlurredEvent& e) { log.push_back("win:blurred:" + label_for(e.GetWindowId())); }));
    wm_listeners.push_back(wm.AddListener<WindowBecameKeyEvent>(
        [&](const WindowBecameKeyEvent& e) {
          log.push_back("win:became_key:" + label_for(e.GetWindowId()));
        }));
    wm_listeners.push_back(wm.AddListener<WindowResignedKeyEvent>(
        [&](const WindowResignedKeyEvent& e) {
          log.push_back("win:resigned_key:" + label_for(e.GetWindowId()));
        }));
    wm_listeners.push_back(wm.AddListener<WindowBecameMainEvent>(
        [&](const WindowBecameMainEvent& e) {
          log.push_back("win:became_main:" + label_for(e.GetWindowId()));
        }));
    wm_listeners.push_back(wm.AddListener<WindowResignedMainEvent>(
        [&](const WindowResignedMainEvent& e) {
          log.push_back("win:resigned_main:" + label_for(e.GetWindowId()));
        }));
    wm_listeners.push_back(wm.AddListener<WindowClosedEvent>(
        [&](const WindowClosedEvent& e) { log.push_back("win:closed:" + label_for(e.GetWindowId())); }));

    field_a_listeners.push_back(field_a->AddListener<ViewFocusedEvent>(
        [&](const ViewFocusedEvent&) { log.push_back("view:focused:A"); }));
    field_a_listeners.push_back(field_a->AddListener<ViewBlurredEvent>(
        [&](const ViewBlurredEvent&) { log.push_back("view:blurred:A"); }));
    field_b_listeners.push_back(field_b->AddListener<ViewFocusedEvent>(
        [&](const ViewFocusedEvent&) { log.push_back("view:focused:B"); }));
    field_b_listeners.push_back(field_b->AddListener<ViewBlurredEvent>(
        [&](const ViewBlurredEvent&) { log.push_back("view:blurred:B"); }));

    // 3. Transition -> A.
    log.clear();
    a.Show();
    a.Focus();
    if (!WaitFor([&] { return app.IsActive() && a.IsFocused() && a.IsKeyWindow() && a.IsMainWindow(); },
                 3.0)) {
      std::cout << "SKIP desktop session did not grant app activation / window focus" << std::endl;
      a.Close();
      b.Close();
      panel.Close();
      return 77;
    }
    field_a->Focus();
    WaitFor([&] { return field_a->IsFocused(); }, 1.0);
    PrintSnapshot("A", app, wm, a, b, panel, *field_a, *field_b);

    Check(app.IsActive(), "step A: Application::IsActive() is true");
    Check(a.IsFocused() && a.IsKeyWindow() && a.IsMainWindow(),
          "step A: A is focused, key, and main");
    Check(wm.GetFocused() && wm.GetFocused()->GetId() == id_a, "step A: GetFocused() == A");
    Check(wm.GetKeyWindow() && wm.GetKeyWindow()->GetId() == id_a, "step A: GetKeyWindow() == A");
    Check(wm.GetMainWindow() && wm.GetMainWindow()->GetId() == id_a,
          "step A: GetMainWindow() == A");
    Check(field_a->IsFocused(), "step A: control field_a is focused");
    Check(ContainsEvent(log, "win:focused:A") && ContainsEvent(log, "win:became_key:A") &&
              ContainsEvent(log, "win:became_main:A"),
          "step A: received focused, became_key, and became_main events for A");

    // 4. Transition A -> B (must not bounce app activation).
    log.clear();
    b.Show();
    b.Focus();
    Check(WaitFor([&] { return b.IsFocused() && b.IsKeyWindow() && b.IsMainWindow() && !a.IsFocused(); },
                  3.0),
          "step A->B: B becomes focused, key, and main while A loses focus");
    field_b->Focus();
    WaitFor([&] { return field_b->IsFocused(); }, 1.0);
    PrintSnapshot("A->B", app, wm, a, b, panel, *field_a, *field_b);

    Check(app.IsActive(), "step A->B: Application::IsActive() remains true");
    Check(CountEvent(log, "app:deactivated") == 0 && CountEvent(log, "app:activated") == 0,
          "step A->B: switching own windows does not bounce application activation");
    Check(!a.IsFocused() && !a.IsKeyWindow() && !a.IsMainWindow(),
          "step A->B: A is no longer focused/key/main");
    Check(wm.GetFocused() && wm.GetFocused()->GetId() == id_b, "step A->B: GetFocused() == B");
    Check(wm.GetKeyWindow() && wm.GetKeyWindow()->GetId() == id_b,
          "step A->B: GetKeyWindow() == B");
    Check(wm.GetMainWindow() && wm.GetMainWindow()->GetId() == id_b,
          "step A->B: GetMainWindow() == B");
    Check(field_b->IsFocused(), "step A->B: control field_b is focused");
    Check(IndexOfEvent(log, "win:blurred:A") >= 0 && IndexOfEvent(log, "win:focused:B") >= 0 &&
              IndexOfEvent(log, "win:blurred:A") < IndexOfEvent(log, "win:focused:B"),
          "step A->B: blurred:A precedes focused:B");
    Check(IndexOfEvent(log, "win:resigned_main:A") >= 0 &&
              IndexOfEvent(log, "win:became_main:B") >= 0 &&
              IndexOfEvent(log, "win:resigned_main:A") < IndexOfEvent(log, "win:became_main:B"),
          "step A->B: resigned_main:A precedes became_main:B");

    // 5. Non-activating panel: ShowInactive() keeps B key/main; Focus() makes P key while B stays main.
    log.clear();
    panel.ShowInactive();
    Pump(0.15);
    PrintSnapshot("ShowInactive(P)", app, wm, a, b, panel, *field_a, *field_b);
    Check(panel.IsVisible() && !panel.IsFocused() && !panel.IsKeyWindow() && !panel.IsMainWindow(),
          "ShowInactive(P): P is visible without taking key/main");
    Check(b.IsFocused() && b.IsKeyWindow() && b.IsMainWindow(),
          "ShowInactive(P): B remains focused, key, and main");

    log.clear();
    panel.Focus();
    Check(WaitFor([&] { return panel.IsKeyWindow() && panel.IsFocused(); }, 2.0),
          "Focus(non-activating P): P becomes key window");
    PrintSnapshot("Focus(P)", app, wm, a, b, panel, *field_a, *field_b);
    Check(panel.IsKeyWindow() && panel.IsFocused() && !panel.IsMainWindow(),
          "Focus(P): non-activating panel is key/focused but NOT main");
    Check(b.IsMainWindow() && !b.IsKeyWindow() && !b.IsFocused(),
          "Focus(P): B stays main window while resigning key focus to P");
    Check(wm.GetKeyWindow() && wm.GetKeyWindow()->GetId() == id_p,
          "Focus(P): GetKeyWindow() == P");
    Check(wm.GetMainWindow() && wm.GetMainWindow()->GetId() == id_b,
          "Focus(P): GetMainWindow() == B (key != main)");
    Check(ContainsEvent(log, "win:resigned_key:B") && ContainsEvent(log, "win:became_key:P") &&
              !ContainsEvent(log, "win:resigned_main:B"),
          "Focus(P): key moved B->P without B resigning main");

    panel.Hide();
    b.Focus();
    WaitFor([&] { return b.IsFocused() && b.IsKeyWindow() && b.IsMainWindow(); }, 2.0);

    // 6. Transition B -> other app (Deactivate) -> A.
    log.clear();
    const bool deactivate_called = app.Deactivate();
    if (deactivate_called && WaitFor([&] { return !app.IsActive(); }, 2.0)) {
      PrintSnapshot("Deactivated", app, wm, a, b, panel, *field_a, *field_b);
      Check(!app.IsActive(), "step Deactivate: Application::IsActive() is false");
      Check(!a.IsFocused() && !b.IsFocused() && !a.IsKeyWindow() && !b.IsKeyWindow() &&
                !a.IsMainWindow() && !b.IsMainWindow(),
            "step Deactivate: no window of this app is focused/key/main");
      Check(!wm.GetFocused() && !wm.GetKeyWindow() && !wm.GetMainWindow(),
            "step Deactivate: GetFocused/GetKeyWindow/GetMainWindow are all nullptr");
      Check(ContainsEvent(log, "app:deactivated"),
            "step Deactivate: ApplicationDeactivatedEvent emitted");

      // Read-only queries and ShowInactive while deactivated must not re-activate.
      panel.ShowInactive();
      Pump(0.15);
      Check(!app.IsActive(), "ShowInactive while deactivated does not re-activate app");
      (void)wm.GetFocused();
      (void)wm.GetKeyWindow();
      (void)wm.GetMainWindow();
      (void)a.IsFocused();
      (void)b.IsMainWindow();
      Pump(0.05);
      Check(!app.IsActive(), "read-only queries while deactivated do not re-activate app");
      panel.Hide();

      // Return to A.
      log.clear();
      a.Focus();
      Check(WaitFor([&] { return app.IsActive() && a.IsFocused() && a.IsKeyWindow() && a.IsMainWindow(); },
                    3.0),
            "step other->A: app re-activates and A becomes focused/key/main");
      PrintSnapshot("other->A", app, wm, a, b, panel, *field_a, *field_b);
      Check(ContainsEvent(log, "app:activated") && ContainsEvent(log, "win:focused:A") &&
                ContainsEvent(log, "win:became_key:A") && ContainsEvent(log, "win:became_main:A"),
            "step other->A: app:activated and A key/main/focus events emitted");
    } else {
      // Single-app session with no other app to activate: still switch back to A.
      a.Focus();
      WaitFor([&] { return a.IsFocused() && a.IsKeyWindow() && a.IsMainWindow(); }, 2.0);
    }

    // 7. Close currently focused window A while B is still open.
    log.clear();
    Check(a.Close(), "step Close(A): Close() initiated");
    Check(WaitFor([&] { return !a.IsFocused() && !a.IsKeyWindow() && !a.IsMainWindow() && !wm.Get(id_a); },
                  2.0),
          "step Close(A): A is no longer focused/key/main and removed from registry");
    Pump(0.15);
    PrintSnapshot("Close(A)", app, wm, a, b, panel, *field_a, *field_b);

    Check(ContainsEvent(log, "win:resigned_key:A") && ContainsEvent(log, "win:blurred:A") &&
              ContainsEvent(log, "win:resigned_main:A") && ContainsEvent(log, "win:closed:A"),
          "step Close(A): A emitted resigned_key, blurred, resigned_main, and closed");
    Check(CountEvent(log, "win:blurred:A") == 1 && CountEvent(log, "win:resigned_key:A") == 1 &&
              CountEvent(log, "win:resigned_main:A") == 1,
          "step Close(A): no duplicate resign/blur events after close");
    Check(!wm.GetFocused() || wm.GetFocused()->GetId() != id_a,
          "step Close(A): GetFocused() never points to closed window A");
    Check(!wm.GetKeyWindow() || wm.GetKeyWindow()->GetId() != id_a,
          "step Close(A): GetKeyWindow() never points to closed window A");
    Check(!wm.GetMainWindow() || wm.GetMainWindow()->GetId() != id_a,
          "step Close(A): GetMainWindow() never points to closed window A");

    // 8. Unsubscribe stops all callbacks on subsequent transitions & close.
    for (size_t lid : app_listeners) app.RemoveListener(lid);
    for (size_t lid : wm_listeners) wm.RemoveListener(lid);
    for (size_t lid : field_a_listeners) field_a->RemoveListener(lid);
    for (size_t lid : field_b_listeners) field_b->RemoveListener(lid);

    log.clear();
    b.Focus();
    Pump(0.1);
    b.Blur();
    Pump(0.1);
    b.Close();
    panel.Close();
    Pump(0.15);
    Check(log.empty(), "unsubscribed listeners receive zero callbacks on focus/blur/close");
  }

  std::cout << (g_failures == 0 ? "OK" : "FAILED") << " (failures=" << g_failures << ")"
            << std::endl;
  return g_failures == 0 ? 0 : 1;
}
