// Regression test for Issue #237 (Windows): application activation, window
// focus, explicit unsupported key/main window queries, and independent Classic
// Win32 vs WinUI 3 control focus tracking.
//
// Usage:
//   window_focus_state_windows_test [--backend=native|winui3]
//   window_focus_state_windows_test --anchor   (internal helper process)
//
// Each backend runs in its own process with its own independent window A,
// window B, non-activating popup P, and control focus snapshots (never reusing
// snapshots across Win32 and WinUI 3).
//
// Exits with 77 (CTest SKIP) when the desktop session cannot grant foreground
// activation (for example non-interactive session 0) or when --backend=winui3
// is requested on a non-WinUI3 build.

#include <windows.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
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
#ifdef NATIVEAPI_TEST_WINUI3
#include "../src/platform/windows/winui3_runtime_windows.h"
#endif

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
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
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
  Pump(60);
  return done();
}

unsigned long long ForegroundRoot() {
  HWND fg = GetForegroundWindow();
  return reinterpret_cast<unsigned long long>(fg ? GetAncestor(fg, GA_ROOT) : nullptr);
}

int RunAnchor() {
  nativeapi::Window anchor;
  anchor.SetTitle("nativeapi focus-state anchor");
  anchor.SetBounds({80, 420, 360, 220});
  anchor.Show();
  Pump(200);
  anchor.Focus();
  const auto hwnd = reinterpret_cast<unsigned long long>(anchor.GetNativeObject());
  std::cout << "ANCHOR " << hwnd << std::endl;
  Pump(90000);
  return 0;
}

struct AnchorProcess {
  unsigned long long hwnd = 0;
  PROCESS_INFORMATION pi{};
  HANDLE stdout_read = nullptr;

  bool Start() {
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE stdout_write = nullptr;
    if (!CreatePipe(&stdout_read, &stdout_write, &inherit, 0)) {
      return false;
    }
    SetHandleInformation(stdout_read, HANDLE_FLAG_INHERIT, 0);
    wchar_t exe_path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(exe_path) + L"\" --anchor";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = stdout_write;
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                   nullptr, nullptr, &si, &pi);
    CloseHandle(stdout_write);
    if (!ok) {
      return false;
    }
    std::string line;
    char ch = 0;
    DWORD nread = 0;
    while (ReadFile(stdout_read, &ch, 1, &nread, nullptr) && nread == 1) {
      if (ch == '\n') {
        if (line.rfind("ANCHOR ", 0) == 0) {
          hwnd = std::strtoull(line.c_str() + 7, nullptr, 10);
          return hwnd != 0;
        }
        line.clear();
      } else if (ch != '\r') {
        line += ch;
      }
    }
    return false;
  }

  void Stop() {
    if (pi.hProcess) {
      TerminateProcess(pi.hProcess, 0);
      WaitForSingleObject(pi.hProcess, 5000);
      CloseHandle(pi.hProcess);
      CloseHandle(pi.hThread);
      pi = {};
    }
    if (stdout_read) {
      CloseHandle(stdout_read);
      stdout_read = nullptr;
    }
  }
};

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

void PrintSnapshot(const char* backend_name,
                   const char* stage,
                   nativeapi::Application& app,
                   nativeapi::WindowManager& wm,
                   const nativeapi::Window& a,
                   const nativeapi::Window& b,
                   const nativeapi::Window& popup,
                   const nativeapi::TextField& field_a,
                   const nativeapi::TextField& field_b) {
  auto id_of = [](const std::shared_ptr<nativeapi::Window>& w) -> nativeapi::WindowId {
    return w ? w->GetId() : 0;
  };
  std::cout << "[backend=" << backend_name << "][snapshot:" << stage
            << "] appActive=" << app.IsActive()
            << " wmFocused=" << id_of(wm.GetFocused())
            << " wmKey=" << id_of(wm.GetKeyWindow())
            << " wmMain=" << id_of(wm.GetMainWindow())
            << " A(f=" << a.IsFocused() << ",ctrl=" << field_a.IsFocused() << ")"
            << " B(f=" << b.IsFocused() << ",ctrl=" << field_b.IsFocused() << ")"
            << " P(vis=" << popup.IsVisible() << ",f=" << popup.IsFocused() << ")" << std::endl;
}

}  // namespace

int main(int argc, char** argv) {
  using namespace nativeapi;

  SetProcessDPIAware();
  auto& app = Application::GetInstance();
  auto& wm = WindowManager::GetInstance();

  if (argc > 1 && std::strcmp(argv[1], "--anchor") == 0) {
    return RunAnchor();
  }

  ViewBackend requested_backend = View::GetDefaultBackend();
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--backend=native") == 0) {
      requested_backend = ViewBackend::Native;
    } else if (std::strcmp(argv[i], "--backend=winui3") == 0) {
      requested_backend = ViewBackend::WinUI3;
    }
  }

  if (requested_backend == ViewBackend::WinUI3 &&
      !View::IsBackendSupported(ViewBackend::WinUI3)) {
    std::cout << "SKIP WinUI 3 backend not enabled in this build" << std::endl;
    return 77;
  }

  View::SetDefaultBackend(requested_backend);
  const char* backend_name =
      (requested_backend == ViewBackend::WinUI3) ? "WinUI3" : "ClassicWin32";
  std::cout << "Running Windows focus-state regression on backend=" << backend_name << std::endl;

  // 1. Explicit unsupported key-window / main-window reporting on Windows.
  Check(!Window::IsKeyWindowSupported(), "Windows explicitly reports IsKeyWindowSupported() == false");
  Check(!Window::IsMainWindowSupported(),
        "Windows explicitly reports IsMainWindowSupported() == false");
  Check(wm.GetKeyWindow() == nullptr, "Windows GetKeyWindow() returns nullptr");
  Check(wm.GetMainWindow() == nullptr, "Windows GetMainWindow() returns nullptr");

  AnchorProcess anchor;
  if (!anchor.Start()) {
    std::cout << "FAIL could not launch --anchor helper process" << std::endl;
    anchor.Stop();
    return 1;
  }
  const auto anchor_foreground = [&] { return ForegroundRoot() == anchor.hwnd; };
  if (!WaitFor(anchor_foreground, 5000)) {
    std::cout << "SKIP desktop session did not grant foreground to anchor process" << std::endl;
    anchor.Stop();
    return 77;
  }

  int exit_code = 0;
  {
    Window a;
    Window b;
    Window popup;
    a.SetTitle(std::string("focus-state-A-") + backend_name);
    b.SetTitle(std::string("focus-state-B-") + backend_name);
    popup.SetTitle(std::string("focus-state-P-") + backend_name);
    a.SetBounds({120, 120, 340, 220});
    b.SetBounds({500, 120, 340, 220});
    popup.SetBounds({320, 360, 240, 140});
    popup.SetNonActivating(true);

    auto field_a = std::make_shared<TextField>("alpha");
    field_a->SetFrame({20, 20, 240, 32});
    a.GetContentView()->AddSubview(field_a);

    auto field_b = std::make_shared<TextField>("beta");
    field_b->SetFrame({20, 20, 240, 32});
    b.GetContentView()->AddSubview(field_b);

    Check(field_a->GetBackend() == requested_backend && field_b->GetBackend() == requested_backend,
          "windows A and B controls use the requested backend");

    const WindowId id_a = a.GetId();
    const WindowId id_b = b.GetId();
    const WindowId id_p = popup.GetId();

    auto label_for = [&](WindowId id) -> std::string {
      if (id == id_a) return "A";
      if (id == id_b) return "B";
      if (id == id_p) return "P";
      return "other";
    };

    // 2. Read-only queries while anchor is foreground must not activate app or steal focus.
    Check(!app.IsActive(), "initial: Application::IsActive() is false while anchor is foreground");
    Check(wm.GetFocused() == nullptr, "initial: GetFocused() is nullptr while anchor is foreground");
    Check(!a.IsFocused() && !a.IsKeyWindow() && !a.IsMainWindow(),
          "initial: hidden window A is not focused/key/main");
    Check(!field_a->IsFocused() && !field_b->IsFocused(),
          "initial: controls are unfocused");
    Pump(60);
    Check(anchor_foreground() && !app.IsActive(),
          "read-only queries do not activate the app or steal focus from anchor");

    std::vector<std::string> log;
    std::vector<size_t> app_listeners;
    std::vector<size_t> wm_listeners;
    std::vector<size_t> field_a_listeners;
    std::vector<size_t> field_b_listeners;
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

    field_a_listeners.push_back(field_a->AddListener<ViewFocusedEvent>(
        [&](const ViewFocusedEvent&) { log.push_back("view:focused:A"); }));
    field_a_listeners.push_back(field_a->AddListener<ViewBlurredEvent>(
        [&](const ViewBlurredEvent&) { log.push_back("view:blurred:A"); }));
    field_b_listeners.push_back(field_b->AddListener<ViewFocusedEvent>(
        [&](const ViewFocusedEvent&) { log.push_back("view:focused:B"); }));
    field_b_listeners.push_back(field_b->AddListener<ViewBlurredEvent>(
        [&](const ViewBlurredEvent&) { log.push_back("view:blurred:B"); }));

    // 3. Transition other app -> A.
    log.clear();
    a.Show();
    a.Focus();
    Check(WaitFor([&] { return app.IsActive() && a.IsFocused(); }),
          "step ->A: Application::IsActive() and A.IsFocused() become true");
    field_a->Focus();
    Check(WaitFor([&] { return field_a->IsFocused(); }),
          "step ->A: control field_a gains focus");
    PrintSnapshot(backend_name, "->A", app, wm, a, b, popup, *field_a, *field_b);

    Check(wm.GetFocused() && wm.GetFocused()->GetId() == id_a, "step ->A: GetFocused() == A");
    Check(!a.IsKeyWindow() && !a.IsMainWindow() && !wm.GetKeyWindow() && !wm.GetMainWindow(),
          "step ->A: key/main queries stay false/nullptr on Windows");
    Check(ContainsEvent(log, "app:activated") && ContainsEvent(log, "win:focused:A") &&
              ContainsEvent(log, "view:focused:A"),
          "step ->A: emitted app:activated, win:focused:A, and view:focused:A");

    // 4. ClearFocus() blurs control without blurring window A.
    log.clear();
    a.ClearFocus();
    Check(WaitFor([&] { return !field_a->IsFocused(); }),
          "step ClearFocus(A): control field_a loses focus");
    Check(a.IsFocused() && app.IsActive() && wm.GetFocused() && wm.GetFocused()->GetId() == id_a,
          "step ClearFocus(A): window A and app remain focused/active");
    field_a->Focus();
    Check(WaitFor([&] { return field_a->IsFocused(); }),
          "step re-focus field_a: control field_a regains focus");

    // 5. Transition A -> B (must not bounce app activation; field_a must blur).
    log.clear();
    b.Show();
    b.Focus();
    Check(WaitFor([&] { return b.IsFocused() && !a.IsFocused(); }),
          "step A->B: B gains focus and A blurs");
    field_b->Focus();
    Check(WaitFor([&] { return field_b->IsFocused() && !field_a->IsFocused(); }),
          "step A->B: field_b is focused and field_a reports unfocused");
    PrintSnapshot(backend_name, "A->B", app, wm, a, b, popup, *field_a, *field_b);

    Check(app.IsActive(), "step A->B: Application::IsActive() remains true");
    Check(CountEvent(log, "app:deactivated") == 0 && CountEvent(log, "app:activated") == 0,
          "step A->B: switching own windows does not bounce application activation");
    Check(wm.GetFocused() && wm.GetFocused()->GetId() == id_b, "step A->B: GetFocused() == B");
    Check(IndexOfEvent(log, "win:blurred:A") >= 0 && IndexOfEvent(log, "win:focused:B") >= 0 &&
              IndexOfEvent(log, "win:blurred:A") < IndexOfEvent(log, "win:focused:B"),
          "step A->B: win:blurred:A precedes win:focused:B");
    Check(ContainsEvent(log, "view:blurred:A") && ContainsEvent(log, "view:focused:B"),
          "step A->B: view:blurred:A and view:focused:B emitted");

    // 6. Non-activating popup shown via ShowInactive() must not steal focus from B.
    log.clear();
    popup.ShowInactive();
    Pump(150);
    PrintSnapshot(backend_name, "ShowInactive(P)", app, wm, a, b, popup, *field_a, *field_b);
    Check(popup.IsVisible() && !popup.IsFocused(),
          "ShowInactive(P): non-activating popup is visible without focus");
    Check(b.IsFocused() && app.IsActive() && wm.GetFocused() && wm.GetFocused()->GetId() == id_b,
          "ShowInactive(P): B remains focused and app remains active");
    Check(CountEvent(log, "win:blurred:B") == 0 && CountEvent(log, "win:focused:P") == 0,
          "ShowInactive(P): no spurious blur/focus events");
    popup.Hide();
    Pump(60);

    // 7. Transition B -> other app (anchor) -> A.
    log.clear();
    SetForegroundWindow(reinterpret_cast<HWND>(static_cast<uintptr_t>(anchor.hwnd)));
    Check(WaitFor([&] { return anchor_foreground() && !app.IsActive() && !b.IsFocused(); }),
          "step B->other: anchor takes foreground and app deactivates");
    PrintSnapshot(backend_name, "B->other", app, wm, a, b, popup, *field_a, *field_b);

    Check(!app.IsActive() && !a.IsFocused() && !b.IsFocused(),
          "step B->other: app inactive and both windows unfocused");
    Check(wm.GetFocused() == nullptr, "step B->other: GetFocused() is nullptr");
    Check(!field_a->IsFocused() && !field_b->IsFocused(),
          "step B->other: both controls report unfocused");
    Check(ContainsEvent(log, "app:deactivated") && ContainsEvent(log, "win:blurred:B") &&
              ContainsEvent(log, "view:blurred:B"),
          "step B->other: emitted app:deactivated, win:blurred:B, and view:blurred:B");

    // Non-activating popup & read-only queries while deactivated must not steal foreground.
    popup.ShowInactive();
    Pump(120);
    (void)app.IsActive();
    (void)wm.GetFocused();
    (void)a.IsFocused();
    (void)field_a->IsFocused();
    Pump(60);
    Check(anchor_foreground() && !app.IsActive() && !popup.IsFocused(),
          "ShowInactive + read-only queries while inactive do not activate app");
    popup.Hide();
    Pump(60);

    // Return other app -> A.
    log.clear();
    a.Focus();
    Check(WaitFor([&] { return app.IsActive() && a.IsFocused(); }),
          "step other->A: app re-activates and A regains focus");
    field_a->Focus();
    Check(WaitFor([&] { return field_a->IsFocused(); }),
          "step other->A: field_a regains focus");
    PrintSnapshot(backend_name, "other->A", app, wm, a, b, popup, *field_a, *field_b);
    Check(wm.GetFocused() && wm.GetFocused()->GetId() == id_a, "step other->A: GetFocused() == A");
    Check(ContainsEvent(log, "app:activated") && ContainsEvent(log, "win:focused:A") &&
              ContainsEvent(log, "view:focused:A"),
          "step other->A: emitted app:activated, win:focused:A, and view:focused:A");

    // 8. Close currently focused window A while B is open.
    log.clear();
    Check(a.Close(), "step Close(A): Close() initiated");
    Check(WaitFor([&] { return !a.IsFocused() && ContainsEvent(log, "win:closed:A"); }),
          "step Close(A): A closes and reports unfocused");
    Pump(120);
    PrintSnapshot(backend_name, "Close(A)", app, wm, a, b, popup, *field_a, *field_b);
    Check(ContainsEvent(log, "win:blurred:A") && ContainsEvent(log, "win:closed:A"),
          "step Close(A): A emitted blurred and closed events");
    Check(!wm.GetFocused() || wm.GetFocused()->GetId() != id_a,
          "step Close(A): GetFocused() never points to closed window A");

    Check(unsupported_role_events == 0,
          "Windows never fabricates key-window or main-window events");

    // 9. Unsubscribe stops all callbacks on subsequent transitions & destruction.
    for (size_t lid : app_listeners) app.RemoveListener(lid);
    for (size_t lid : wm_listeners) wm.RemoveListener(lid);
    for (size_t lid : field_a_listeners) field_a->RemoveListener(lid);
    for (size_t lid : field_b_listeners) field_b->RemoveListener(lid);

    log.clear();
    b.Focus();
    Pump(80);
    b.Blur();
    Pump(80);
    b.Close();
    popup.Close();
    Pump(150);
    Check(log.empty(), "unsubscribed listeners receive zero callbacks on focus/blur/close");
  }

  anchor.Stop();
#ifdef NATIVEAPI_TEST_WINUI3
  if (requested_backend == ViewBackend::WinUI3) {
    nativeapi::ShutdownWinUI3();
  }
#endif
  exit_code = g_failures == 0 ? 0 : 1;
  std::cout << (exit_code == 0 ? "OK" : "FAILED") << " (backend=" << backend_name
            << ", failures=" << g_failures << ")" << std::endl;
  return exit_code;
}
