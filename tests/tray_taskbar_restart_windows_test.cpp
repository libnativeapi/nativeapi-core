// Regression test for libnativeapi/nativeapi#97:
// Verifies that Windows TrayIcon recovery across Explorer restarts works:
// 1. Even when TrayIcon is constructed on a non-UI thread that never pumps
//    Win32 messages (e.g. Flutter UI isolate under RunOnSeparateThread):
//    - NativeApiHostWindow is created on the pumping UI thread so clicks work.
//    - NativeAPITaskbarRestartWatcher runs on its own dedicated message-loop
//      thread as a hidden top-level WS_OVERLAPPED window and does not confuse
//      FindUiThreadId().
// 2. When the shell drops notification icons and broadcasts TaskbarCreated,
//    visible icons are re-added and stay clickable, while hidden icons stay
//    hidden.
// 3. When Shell_NotifyIconW(NIM_MODIFY) fails because the shell lost the icon,
//    SetTooltip() / SetIcon() / SetVisible() self-heal by re-adding it.
// 4. Destroying TrayIcon cleans up cleanly and a subsequent TaskbarCreated
//    does not crash or re-add a ghost icon.

// clang-format off
#include <windows.h>
#include <shellapi.h>
// clang-format on

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <iostream>
#include <memory>
#include <mutex>
#include <thread>

#include "nativeapi.h"
#include "../src/platform/windows/ui_thread_windows.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* label) {
  std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
  if (!ok) {
    ++g_failures;
  }
}

HWND FindOwnWindow(HWND parent, const wchar_t* class_name) {
  const DWORD self_pid = GetCurrentProcessId();
  HWND cur = nullptr;
  while ((cur = FindWindowExW(parent, cur, class_name, nullptr)) != nullptr) {
    DWORD pid = 0;
    GetWindowThreadProcessId(cur, &pid);
    if (pid == self_pid) {
      return cur;
    }
  }
  return nullptr;
}

bool WaitUntil(const std::function<bool()>& pred, int timeout_ms = 5000) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  while (std::chrono::steady_clock::now() < deadline) {
    if (pred()) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  return pred();
}

}  // namespace

int main() {
  std::mutex ready_mutex;
  std::condition_variable ready_cv;
  HWND app_hwnd = nullptr;
  DWORD platform_tid = 0;
  std::atomic<bool> stop_platform{false};

  // Thread 1: Platform/UI thread owning a visible app window and pumping Win32 messages.
  std::thread platform_thread([&] {
    WNDCLASSW wc = {};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"NativeApiTrayRestartPlatformWindow";
    RegisterClassW(&wc);

    HWND created = CreateWindowExW(0, wc.lpszClassName, L"Tray Restart Test", WS_OVERLAPPEDWINDOW,
                                   80, 80, 320, 200, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(created, SW_SHOWNOACTIVATE);
    UpdateWindow(created);

    {
      std::lock_guard<std::mutex> lock(ready_mutex);
      app_hwnd = created;
      platform_tid = GetCurrentThreadId();
    }
    ready_cv.notify_all();

    MSG msg = {};
    while (!stop_platform.load(std::memory_order_acquire)) {
      while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
      Sleep(5);
    }

    DestroyWindow(created);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
  });

  {
    std::unique_lock<std::mutex> lock(ready_mutex);
    ready_cv.wait(lock, [&] { return app_hwnd != nullptr; });
  }

  const bool has_shell_tray = FindWindowW(L"Shell_TrayWnd", nullptr) != nullptr;
  const UINT taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
  Check(taskbar_created != 0, "RegisterWindowMessageW(TaskbarCreated) succeeded");

  // Thread 2: Non-UI worker thread that NEVER pumps Win32 messages.
  std::thread worker_thread([&] {
    const DWORD worker_tid = GetCurrentThreadId();
    Check(worker_tid != platform_tid, "worker thread is distinct from platform thread");

    auto image = nativeapi::Image::FromBase64(
        "iVBORw0KGgoAAAANSUhEUgAAABAAAAAQCAIAAACQkWg2AAAAFklEQVR4nGP4z8BAEmIY1TCqYfhqAAA7/wH/x4V18wAAAABJRU5ErkJggg==");
    Check(image != nullptr, "loaded test tray icon image");

    auto tray = std::make_shared<nativeapi::TrayIcon>();
    std::atomic<int> click_count{0};
    tray->AddListener<nativeapi::TrayIconClickedEvent>(
        [&](const nativeapi::TrayIconClickedEvent&) { ++click_count; });

    tray->SetIcon(image);
    tray->SetTooltip("Restart Regression #97");
    const bool shown = tray->SetVisible(true);

    // TrayManager::Get / GetAll must discover live trays.
    {
      auto& tm = nativeapi::TrayManager::GetInstance();
      auto found = tm.Get(tray->GetId());
      Check(found != nullptr && found->GetId() == tray->GetId(),
            "TrayManager::Get returns live tray icon");
      Check(found && found->GetTooltip().value_or("") == "Restart Regression #97",
            "TrayManager::Get wrapper shares tray tooltip state");
      bool in_all = false;
      for (const auto& t : tm.GetAll()) {
        if (t && t->GetId() == tray->GetId()) {
          in_all = true;
          break;
        }
      }
      Check(in_all, "TrayManager::GetAll includes live tray icon");
    }

    HWND host_hwnd = FindOwnWindow(HWND_MESSAGE, L"NativeApiHostWindow");
    Check(host_hwnd != nullptr, "NativeApiHostWindow exists");
    const DWORD host_tid = host_hwnd ? GetWindowThreadProcessId(host_hwnd, nullptr) : 0;
    Check(host_tid == platform_tid, "NativeApiHostWindow is owned by the pumping platform thread");

    HWND watcher_hwnd = FindOwnWindow(nullptr, L"NativeAPITaskbarRestartWatcher");
    Check(watcher_hwnd != nullptr, "NativeAPITaskbarRestartWatcher exists as top-level window");
    const DWORD watcher_tid = watcher_hwnd ? GetWindowThreadProcessId(watcher_hwnd, nullptr) : 0;
    Check(watcher_tid != 0 && watcher_tid != worker_tid,
          "NativeAPITaskbarRestartWatcher does not depend on the non-pumping worker thread");
    const LONG_PTR watcher_style = watcher_hwnd ? GetWindowLongPtrW(watcher_hwnd, GWL_STYLE) : 0;
    Check((watcher_style & WS_POPUP) == 0 && (watcher_style & WS_CHILD) == 0,
          "NativeAPITaskbarRestartWatcher uses WS_OVERLAPPED top-level style");

    // Ensure the dedicated watcher window never hijacks FindUiThreadId().
    Check(nativeapi::detail::FindUiThreadId() == platform_tid,
          "FindUiThreadId still resolves to the app platform thread");

    // Verify tray click callbacks work when TrayIcon was created from a non-UI thread.
    if (host_hwnd) {
      // Allow async subclass installation on platform_tid to settle.
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      PostMessageW(host_hwnd, WM_USER + 1, static_cast<WPARAM>(tray->GetId()), WM_LBUTTONUP);
      Check(WaitUntil([&] { return click_count.load() == 1; }),
            "tray click event delivered on platform thread when created from non-UI thread");
    }

    if (has_shell_tray && host_hwnd) {
      Check(shown && tray->IsVisible(), "tray icon is initially visible in the shell");

      // Simulate Explorer restarting and wiping all shell notification icons.
      NOTIFYICONDATAW del{};
      del.cbSize = sizeof(del);
      del.hWnd = host_hwnd;
      del.uID = static_cast<UINT>(tray->GetId());
      Shell_NotifyIconW(NIM_DELETE, &del);
      Check(!tray->IsVisible(), "shell icon is absent after simulated Explorer loss");

      // Broadcast TaskbarCreated to our watcher while worker_thread does NOT pump.
      SendMessageW(watcher_hwnd, taskbar_created, 0, 0);
      Check(WaitUntil([&] { return tray->IsVisible(); }),
            "TaskbarCreated restores visible tray icon even when creator thread does not pump");

      // Clicks must continue working after restore.
      PostMessageW(host_hwnd, WM_USER + 1, static_cast<WPARAM>(tray->GetId()), WM_LBUTTONUP);
      Check(WaitUntil([&] { return click_count.load() == 2; }),
            "tray click event still delivered after taskbar restart restore");

      // Simulate shell losing the icon again, then verify SetTooltip self-heals via NIM_ADD.
      Shell_NotifyIconW(NIM_DELETE, &del);
      Check(!tray->IsVisible(), "shell icon absent before SetTooltip self-heal test");
      tray->SetTooltip("Self-healed tooltip");
      Check(tray->IsVisible(), "SetTooltip self-heals by re-adding icon when NIM_MODIFY fails");

      // Hidden icons must remain hidden across TaskbarCreated.
      Check(tray->SetVisible(false), "SetVisible(false) succeeds");
      Check(WaitUntil([&] { return !tray->IsVisible(); }, 1000),
            "tray icon is hidden after SetVisible(false)");
      SendMessageW(watcher_hwnd, taskbar_created, 0, 0);
      Check(!tray->IsVisible(), "hidden tray icon remains hidden after TaskbarCreated");
      Check(tray->SetVisible(true) && tray->IsVisible(),
            "hidden tray icon can be shown again after TaskbarCreated");
    } else {
      std::cout << "INFO no Shell_TrayWnd in this session; running headless watcher checks"
                << std::endl;
      // Still verify TaskbarCreated dispatch does not hang or crash without a shell.
      if (watcher_hwnd) {
        SendMessageW(watcher_hwnd, taskbar_created, 0, 0);
        Check(true, "TaskbarCreated handled cleanly without Shell_TrayWnd");
      }
    }

    // Teardown safety: destroy icon and fire TaskbarCreated again.
    const nativeapi::TrayIconId destroyed_id = tray->GetId();
    tray.reset();
    Check(nativeapi::TrayManager::GetInstance().Get(destroyed_id) == nullptr,
          "TrayManager::Get returns nullptr after TrayIcon destruction");
    if (watcher_hwnd) {
      SendMessageW(watcher_hwnd, taskbar_created, 0, 0);
      Check(true, "TaskbarCreated after TrayIcon destruction is a safe no-op");
    }

    // C7 UAF regression: destroying a TrayIcon inside its own click listener
    // (with ContextMenuTrigger::Clicked configured) must not UAF `this->pimpl_`.
    if (host_hwnd) {
      auto self_destruct_tray = std::make_shared<nativeapi::TrayIcon>();
      self_destruct_tray->SetContextMenuTrigger(nativeapi::ContextMenuTrigger::Clicked);
      const nativeapi::TrayIconId sd_id = self_destruct_tray->GetId();
      std::atomic<bool> sd_clicked{false};
      self_destruct_tray->AddListener<nativeapi::TrayIconClickedEvent>(
          [&](const nativeapi::TrayIconClickedEvent&) {
            self_destruct_tray.reset();
            sd_clicked.store(true, std::memory_order_release);
          });
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      PostMessageW(host_hwnd, WM_USER + 1, static_cast<WPARAM>(sd_id), WM_LBUTTONUP);
      Check(WaitUntil([&] { return sd_clicked.load(std::memory_order_acquire); }),
            "self-destructing TrayIcon click listener completed without UAF");
      Check(nativeapi::TrayManager::GetInstance().Get(sd_id) == nullptr,
            "self-destructed TrayIcon is removed from TrayManager");
    }
  });

  worker_thread.join();
  stop_platform.store(true, std::memory_order_release);
  platform_thread.join();

  std::cout << (g_failures ? "FAILED " : "OK ") << g_failures << " failure(s)" << std::endl;
  return g_failures == 0 ? 0 : 1;
}
