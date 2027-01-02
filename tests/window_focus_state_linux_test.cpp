// Regression test for Issue #237 (Linux GTK 3 / GTK 4): application activation,
// window focus, explicit unsupported key/main window queries, non-activating
// popup behavior, closing the focused window, control focus, and unsubscribe
// silence.
//
// Exits with 77 (CTest SKIP) when no graphical display or active window manager
// is available.

#include "gtk_test_compat.h"

#include <chrono>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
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

void Pump(int milliseconds = 80) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
  do {
    GtkTestPump();
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  } while (std::chrono::steady_clock::now() < end);
}

bool WaitFor(const std::function<bool()>& done, int milliseconds = 3000) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
  while (!done()) {
    if (std::chrono::steady_clock::now() >= end) {
      return false;
    }
    Pump(20);
  }
  Pump(80);
  return done();
}

bool ContainsEvent(const std::vector<std::string>& log, const std::string& target) {
  for (const auto& entry : log) {
    if (entry == target) {
      return true;
    }
  }
  return false;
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

int main(int argc, char** argv) {
  using namespace nativeapi;

  if (!GtkTestInit(&argc, &argv) || !gdk_display_get_default()) {
    std::cout << "SKIP no GTK display available" << std::endl;
    return 77;
  }

  auto& app = Application::GetInstance();
  auto& wm = WindowManager::GetInstance();

  // 1. Explicit unsupported key/main window reporting on Linux.
  Check(!Window::IsKeyWindowSupported(), "Linux explicitly reports IsKeyWindowSupported() == false");
  Check(!Window::IsMainWindowSupported(),
        "Linux explicitly reports IsMainWindowSupported() == false");
  Check(wm.GetKeyWindow() == nullptr, "Linux GetKeyWindow() returns nullptr");
  Check(wm.GetMainWindow() == nullptr, "Linux GetMainWindow() returns nullptr");

  Window a;
  Window b;
  Window popup;
  a.SetTitle("focus-state-A");
  b.SetTitle("focus-state-B");
  popup.SetTitle("focus-state-P");
  a.SetBounds({120, 120, 320, 220});
  b.SetBounds({480, 120, 320, 220});
  popup.SetBounds({300, 360, 240, 140});
  popup.SetNonActivating(true);

  auto field_a = std::make_shared<TextField>("alpha");
  field_a->SetFrame({20, 20, 220, 32});
  a.GetContentView()->AddSubview(field_a);

  auto field_b = std::make_shared<TextField>("beta");
  field_b->SetFrame({20, 20, 220, 32});
  b.GetContentView()->AddSubview(field_b);

  const WindowId id_a = a.GetId();
  const WindowId id_b = b.GetId();
  const WindowId id_p = popup.GetId();

  auto label_for = [&](WindowId id) -> std::string {
    if (id == id_a) return "A";
    if (id == id_b) return "B";
    if (id == id_p) return "P";
    return "other";
  };

  // 2. Read-only queries before showing windows must not activate app.
  Check(!app.IsActive(), "initial: Application::IsActive() is false");
  Check(wm.GetFocused() == nullptr, "initial: GetFocused() is nullptr");
  Check(!a.IsFocused() && !a.IsKeyWindow() && !a.IsMainWindow(),
        "initial: hidden A is not focused/key/main");
  Pump(50);
  Check(!app.IsActive(), "read-only queries do not activate the application");

  std::vector<std::string> log;
  std::vector<size_t> app_listeners;
  std::vector<size_t> wm_listeners;
  int unsupported_role_events = 0;

  app_listeners.push_back(app.AddListener<ApplicationActivatedEvent>(
      [&](const ApplicationActivatedEvent&) { log.push_back("app:activated"); }));
  app_listeners.push_back(app.AddListener<ApplicationDeactivatedEvent>(
      [&](const ApplicationDeactivatedEvent&) { log.push_back("app:deactivated"); }));

  wm_listeners.push_back(wm.AddListener<WindowFocusedEvent>(
      [&](const WindowFocusedEvent& e) { log.push_back("win:focused:" + label_for(e.GetWindowId())); }));
  wm_listeners.push_back(wm.AddListener<WindowBlurredEvent>(
      [&](const WindowBlurredEvent& e) { log.push_back("win:blurred:" + label_for(e.GetWindowId())); }));
  wm_listeners.push_back(wm.AddListener<WindowClosedEvent>(
      [&](const WindowClosedEvent& e) { log.push_back("win:closed:" + label_for(e.GetWindowId())); }));
  wm_listeners.push_back(wm.AddListener<WindowBecameKeyEvent>(
      [&](const WindowBecameKeyEvent&) { ++unsupported_role_events; }));
  wm_listeners.push_back(wm.AddListener<WindowResignedKeyEvent>(
      [&](const WindowResignedKeyEvent&) { ++unsupported_role_events; }));
  wm_listeners.push_back(wm.AddListener<WindowBecameMainEvent>(
      [&](const WindowBecameMainEvent&) { ++unsupported_role_events; }));
  wm_listeners.push_back(wm.AddListener<WindowResignedMainEvent>(
      [&](const WindowResignedMainEvent&) { ++unsupported_role_events; }));

  // 3. Show & focus A.
  log.clear();
  a.Show();
  a.Focus();
  if (!WaitFor([&] { return app.IsActive() && a.IsFocused(); }, 3000)) {
    std::cout << "SKIP window manager did not activate window A" << std::endl;
    a.Close();
    b.Close();
    popup.Close();
    return 77;
  }
  field_a->Focus();
  WaitFor([&] { return field_a->IsFocused(); }, 1000);

  Check(app.IsActive() && a.IsFocused(), "step ->A: app is active and A is focused");
  Check(wm.GetFocused() && wm.GetFocused()->GetId() == id_a, "step ->A: GetFocused() == A");
  Check(!a.IsKeyWindow() && !a.IsMainWindow() && !wm.GetKeyWindow() && !wm.GetMainWindow(),
        "step ->A: key/main queries stay false/nullptr on Linux");
  Check(ContainsEvent(log, "app:activated") && ContainsEvent(log, "win:focused:A"),
        "step ->A: emitted app:activated and win:focused:A");

  // 4. Switch A -> B without bouncing app activation.
  log.clear();
  b.Show();
  b.Focus();
  Check(WaitFor([&] { return b.IsFocused() && !a.IsFocused(); }, 3000),
        "step A->B: B gains focus and A blurs");
  field_b->Focus();
  WaitFor([&] { return field_b->IsFocused(); }, 1000);

  Check(app.IsActive(), "step A->B: Application::IsActive() remains true");
  Check(CountEvent(log, "app:deactivated") == 0 && CountEvent(log, "app:activated") == 0,
        "step A->B: switching own windows does not bounce application activation");
  Check(wm.GetFocused() && wm.GetFocused()->GetId() == id_b, "step A->B: GetFocused() == B");
  Check(ContainsEvent(log, "win:blurred:A") && ContainsEvent(log, "win:focused:B"),
        "step A->B: emitted win:blurred:A and win:focused:B");

  // 5. Non-activating popup shown via ShowInactive() must not steal focus from B.
  log.clear();
  popup.ShowInactive();
  Pump(150);
  Check(popup.IsVisible() && !popup.IsFocused(),
        "ShowInactive(P): non-activating popup is visible without focus");
  Check(b.IsFocused() && app.IsActive() && wm.GetFocused() && wm.GetFocused()->GetId() == id_b,
        "ShowInactive(P): B remains focused and app remains active");
  popup.Hide();
  Pump(60);

  // 6. Close currently focused window B while A is still open.
  log.clear();
  b.Close();
  Check(WaitFor([&] { return !b.IsFocused(); }, 2000), "step Close(B): B is no longer focused");
  Pump(120);
  Check(!wm.GetFocused() || wm.GetFocused()->GetId() != id_b,
        "step Close(B): GetFocused() never points to closed window B");

  // 7. Close remaining window A -> application deactivates cleanly.
  // Without a window manager that automatically refocuses A when B closes, the
  // app may already have deactivated in step 6; ensure A is active before closing.
  if (!app.IsActive() || !a.IsFocused()) {
    a.Focus();
    WaitFor([&] { return app.IsActive() && a.IsFocused(); }, 2000);
  }
  log.clear();
  a.Close();
  Check(WaitFor([&] { return !app.IsActive() && ContainsEvent(log, "app:deactivated"); }, 2500),
        "step Close(last window): Application::IsActive() becomes false and emits deactivated");
  Check(wm.GetFocused() == nullptr, "step Close(last window): GetFocused() is nullptr");
  Check(unsupported_role_events == 0, "Linux never fabricates key-window or main-window events");

  // 8. Unsubscribe stops all callbacks.
  for (size_t lid : app_listeners) app.RemoveListener(lid);
  for (size_t lid : wm_listeners) wm.RemoveListener(lid);

  log.clear();
  Window c;
  c.SetTitle("focus-state-C");
  c.SetBounds({180, 180, 260, 180});
  c.Show();
  c.Focus();
  Pump(150);
  c.Close();
  popup.Close();
  Pump(150);
  Check(log.empty(), "unsubscribed listeners receive zero callbacks");

  std::cout << (g_failures == 0 ? "OK" : "FAILED") << " (failures=" << g_failures << ")"
            << std::endl;
  return g_failures == 0 ? 0 : 1;
}
