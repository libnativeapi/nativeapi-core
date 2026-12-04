// Regression test for libnativeapi/nativeapi#76:
// WindowManager::GetCurrent() and WindowManager::GetAll() must not deadlock
// when another thread in the same process owns a top-level HWND (such as
// WinRT's MediaPlayer SMTC helper window) and is blocked without pumping
// Win32 messages.
#include <windows.h>

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

#include "nativeapi.h"

namespace {
int g_failures = 0;

void Check(bool ok, const char* label) {
  std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
  g_failures += !ok;
}
}  // namespace

int main() {
  HINSTANCE hinst = GetModuleHandleW(nullptr);

  WNDCLASSW cls = {};
  cls.lpfnWndProc = DefWindowProcW;
  cls.hInstance = hinst;
  cls.lpszClassName = L"NativeApiGetCurrentCrossThreadTestWindow";
  RegisterClassW(&cls);

  HANDLE worker_ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  HANDLE worker_release = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  std::atomic<HWND> blocked_hwnd{nullptr};

  // Worker thread creates a hidden top-level HWND (with no WS_EX_TOOLWINDOW,
  // matching WinRT's MediaPlayer SMTC window) and then blocks without pumping
  // messages. A synchronous cross-thread GetWindowTextLengthW would deadlock.
  std::thread worker([&] {
    HWND hwnd = CreateWindowExW(
        0, cls.lpszClassName, L"Blocked Worker Window", WS_OVERLAPPEDWINDOW,
        0, 0, 200, 100, nullptr, nullptr, hinst, nullptr);
    blocked_hwnd.store(hwnd);
    SetEvent(worker_ready);
    WaitForSingleObject(worker_release, INFINITE);
    if (hwnd) {
      DestroyWindow(hwnd);
    }
  });

  WaitForSingleObject(worker_ready, 5000);
  Check(blocked_hwnd.load() != nullptr, "created blocked worker-thread HWND");

  // Create the app's main window on the calling thread, shown without
  // activation so GetActiveWindow() is null and GetCurrent() must take the
  // EnumWindows fallback path.
  HWND main_hwnd = CreateWindowExW(
      0, cls.lpszClassName, L"Main App Window", WS_OVERLAPPEDWINDOW,
      100, 100, 400, 300, nullptr, nullptr, hinst, nullptr);
  Check(main_hwnd != nullptr, "created main-thread app HWND");
  ShowWindow(main_hwnd, SW_SHOWNOACTIVATE);

  const auto start = std::chrono::steady_clock::now();
  auto current = nativeapi::WindowManager::GetInstance().GetCurrent();
  auto all = nativeapi::WindowManager::GetInstance().GetAll();
  const auto elapsed_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - start)
          .count();

  Check(elapsed_ms < 2000,
        "GetCurrent() and GetAll() return promptly despite blocked worker HWND");
  Check(current != nullptr && current->GetNativeObject() == main_hwnd,
        "GetCurrent() resolves the main app window");

  bool found_main = false;
  for (const auto& w : all) {
    if (w && w->GetNativeObject() == main_hwnd) {
      found_main = true;
      break;
    }
  }
  Check(found_main, "GetAll() includes the visible main app window");

  SetEvent(worker_release);
  worker.join();
  CloseHandle(worker_ready);
  CloseHandle(worker_release);
  if (main_hwnd) {
    DestroyWindow(main_hwnd);
  }
  return g_failures ? 1 : 0;
}
