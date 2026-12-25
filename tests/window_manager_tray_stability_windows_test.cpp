// Regression test for libnativeapi/nativeapi#138:
// WindowManager::GetCurrent() (and native_window_manager_get_current()) must
// keep returning the application window with a stable WindowId across TrayIcon
// creation, tray clicks / host-window foreground activation, hidden helper
// windows, hide-to-tray, and WindowCloseRequestedEvent interception, and must
// never allocate duplicate WindowIds for the same HWND across threads.
#include <windows.h>

#include <atomic>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>

#include "../src/capi/window_c.h"
#include "../src/capi/window_manager_c.h"
#include "nativeapi.h"
#include "../src/platform/windows/window_message_dispatcher.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* label) {
  std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
  g_failures += !ok;
}

LRESULT CALLBACK TestHostWndProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
  if (message == WM_CLOSE) {
    // Keep window alive if WM_CLOSE is ever reached.
    return 0;
  }
  return DefWindowProcW(hwnd, message, wp, lp);
}

void DrainMessages() {
  MSG msg;
  while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
}

}  // namespace

int main() {
  HINSTANCE hinst = GetModuleHandleW(nullptr);

  WNDCLASSW app_cls = {};
  app_cls.lpfnWndProc = TestHostWndProc;
  app_cls.hInstance = hinst;
  app_cls.lpszClassName = L"NativeApiIssue138MainWindow";
  RegisterClassW(&app_cls);

  // Register a class matching GDI+'s background helper window (titled, hidden,
  // WS_OVERLAPPED, no WS_EX_TOOLWINDOW) to ensure fallback enumeration ignores it.
  WNDCLASSW gdiplus_cls = {};
  gdiplus_cls.lpfnWndProc = DefWindowProcW;
  gdiplus_cls.hInstance = hinst;
  gdiplus_cls.lpszClassName = L"GDI+ Hook Window Class";
  RegisterClassW(&gdiplus_cls);

  HWND gdiplus_helper = CreateWindowExW(
      0, gdiplus_cls.lpszClassName, L"GDI+ Window (issue138_test.exe)", WS_OVERLAPPED, 0, 0, 0, 0,
      nullptr, nullptr, hinst, nullptr);
  Check(gdiplus_helper != nullptr, "created simulated GDI+ helper HWND");

  // Create the main app window hidden first (Flutter runner anti-white-flash pattern).
  HWND main_hwnd = CreateWindowExW(0, app_cls.lpszClassName, L"Issue 138 Main Window",
                                   WS_OVERLAPPEDWINDOW, 100, 100, 480, 320, nullptr, nullptr, hinst,
                                   nullptr);
  Check(main_hwnd != nullptr, "created main app HWND");

  auto& manager = nativeapi::WindowManager::GetInstance();

  // 1. Initial GetCurrent() before first ShowWindow must pick main_hwnd, not gdiplus_helper.
  auto initial = manager.GetCurrent();
  Check(initial != nullptr && initial->GetNativeObject() == main_hwnd,
        "initial hidden GetCurrent() resolves main app window despite GDI+ helper");
  const nativeapi::WindowId initial_id = initial ? initial->GetId() : 0;
  Check(initial_id != 0, "initial WindowId is non-zero");

  // Verify C API path returns the same WindowId.
  native_window_t c_initial = native_window_manager_get_current();
  Check(c_initial != 0 && native_window_get_id(c_initial) == initial_id,
        "native_window_manager_get_current() matches initial WindowId");
  native_window_free(c_initial);

  // Show the main window and install both WindowManager and Window close listeners.
  ShowWindow(main_hwnd, SW_SHOWNORMAL);
  DrainMessages();

  std::vector<nativeapi::WindowId> focused_ids;
  const auto manager_listener =
      manager.AddListener<nativeapi::WindowFocusedEvent>([&](const auto& event) {
        focused_ids.push_back(event.GetWindowId());
      });

  nativeapi::WindowId close_event_id = 0;
  nativeapi::WindowId current_id_during_close = 0;
  int close_count = 0;
  const auto close_listener =
      initial->AddListener<nativeapi::WindowCloseRequestedEvent>([&](const auto& event) {
        ++close_count;
        close_event_id = event.GetWindowId();
        auto cur = manager.GetCurrent();
        current_id_during_close = cur ? cur->GetId() : 0;
        if (event.GetRequest() && event.GetRequest()->IsCancelable()) {
          event.GetRequest()->Cancel();
        }
      });
  DrainMessages();

  // 2. Create TrayIcon (creating NativeApiHostWindow and TaskbarRestartWatcher)
  // and simulate a tray left-click plus host-window foreground activation.
  auto tray = std::make_shared<nativeapi::TrayIcon>();
  std::atomic<int> tray_clicks{0};
  const auto tray_listener =
      tray->AddListener<nativeapi::TrayIconClickedEvent>([&](const auto&) { ++tray_clicks; });

  HWND host_hwnd = nativeapi::WindowMessageDispatcher::GetInstance().GetHostWindow();
  Check(host_hwnd != nullptr, "obtained shared tray host HWND");

  // Simulate tray context menu activating the hidden message-only host window
  // and delivering a left-click callback message.
  SetForegroundWindow(host_hwnd);
  SendMessageW(host_hwnd, WM_USER + 1, static_cast<WPARAM>(tray->GetId()),
               static_cast<LPARAM>(WM_LBUTTONUP));
  DrainMessages();

  Check(tray_clicks.load() == 1, "tray left-click event delivered");
  Check(GetPropW(host_hwnd, L"NativeAPIWindowId") == nullptr,
        "tray host window never receives a NativeAPIWindowId");

  auto after_tray = manager.GetCurrent();
  Check(after_tray != nullptr && after_tray->GetNativeObject() == main_hwnd &&
            after_tray->GetId() == initial_id,
        "GetCurrent() still returns main window with identical WindowId after tray click");

  native_window_t c_after_tray = native_window_manager_get_current();
  Check(c_after_tray != 0 && native_window_get_id(c_after_tray) == initial_id,
        "native_window_manager_get_current() matches initial WindowId after tray click");
  native_window_free(c_after_tray);

  for (nativeapi::WindowId fid : focused_ids) {
    Check(fid == initial_id, "WindowFocusedEvent never fires for internal tray host window");
  }

  // 3. Hide main window to tray: GetCurrent() must still return main_hwnd (not helper/host).
  ShowWindow(main_hwnd, SW_HIDE);
  DrainMessages();
  auto while_hidden = manager.GetCurrent();
  Check(while_hidden != nullptr && while_hidden->GetNativeObject() == main_hwnd &&
            while_hidden->GetId() == initial_id,
        "GetCurrent() still resolves main window while hidden to tray");

  // 4. Show main window and trigger SC_CLOSE: WindowCloseRequestedEvent ID must match initial_id.
  ShowWindow(main_hwnd, SW_SHOWNORMAL);
  DrainMessages();
  SendMessageW(main_hwnd, WM_SYSCOMMAND, SC_CLOSE, 0);
  DrainMessages();
  Check(close_count == 1 && close_event_id == initial_id && current_id_during_close == initial_id,
        "WindowCloseRequestedEvent and GetCurrent() both carry the original WindowId");

  // 5. Concurrent first-time wrapping of a fresh HWND across threads must never
  // allocate duplicate WindowIds for the same HWND.
  HWND fresh_hwnd = CreateWindowExW(0, app_cls.lpszClassName, L"Issue 138 Concurrent HWND",
                                    WS_OVERLAPPEDWINDOW, 160, 160, 300, 200, nullptr, nullptr,
                                    hinst, nullptr);
  Check(fresh_hwnd != nullptr, "created fresh HWND for concurrency test");
  constexpr int kThreads = 8;
  std::atomic<bool> go{false};
  std::vector<nativeapi::WindowId> thread_ids(kThreads, 0);
  std::vector<std::thread> threads;
  threads.reserve(kThreads);
  for (int i = 0; i < kThreads; ++i) {
    threads.emplace_back([&, i] {
      while (!go.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      nativeapi::Window wrapper(fresh_hwnd);
      thread_ids[i] = wrapper.GetId();
    });
  }
  go.store(true, std::memory_order_release);
  for (auto& t : threads) {
    t.join();
  }
  const auto prop_id = static_cast<nativeapi::WindowId>(
      reinterpret_cast<uintptr_t>(GetPropW(fresh_hwnd, L"NativeAPIWindowId")));
  bool all_same = prop_id != 0;
  for (nativeapi::WindowId id : thread_ids) {
    if (id != prop_id) {
      all_same = false;
    }
  }
  Check(all_same, "concurrent Window(hwnd) wrappers assign one stable WindowId");

  tray->RemoveListener(tray_listener);
  tray.reset();
  initial->RemoveListener(close_listener);
  manager.RemoveListener(manager_listener);
  DestroyWindow(fresh_hwnd);
  DestroyWindow(main_hwnd);
  if (gdiplus_helper) {
    DestroyWindow(gdiplus_helper);
  }
  DrainMessages();

  std::cout << (g_failures ? "FAILED " : "OK ") << g_failures << " failure(s)" << std::endl;
  return g_failures ? 1 : 0;
}
