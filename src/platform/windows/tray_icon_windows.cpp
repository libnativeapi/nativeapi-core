// clang-format off
#include <windows.h>
#include <shellapi.h>
// clang-format on
#include <condition_variable>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "../../foundation/geometry.h"
#include "../../foundation/id_allocator.h"
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../menu.h"
#include "../../positioning_strategy.h"
#include "../../tray_icon.h"
#include "../../view.h"
#include "dpi_utils_windows.h"
#include "string_utils_windows.h"
#include "window_message_dispatcher.h"

namespace nativeapi {

// Forward declaration for Windows-specific helper function from
// image_windows.cpp
HICON ImageToHICON(const Image* image, int width, int height);
HICON ImageToTemplateHICON(const Image* image, int width, int height, COLORREF foreground);

namespace {

// The message the shell posts to the icon's window. Every icon on the shared
// host window uses it and tells them apart by wParam (NOTIFYICONDATA::uID).
constexpr UINT kTrayCallbackMessage = WM_USER + 1;

COLORREF TrayForeground() {
  HIGHCONTRASTW contrast = {};
  contrast.cbSize = sizeof(contrast);
  if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
      (contrast.dwFlags & HCF_HIGHCONTRASTON)) {
    return GetSysColor(COLOR_WINDOWTEXT);
  }
  DWORD light = 1;
  DWORD size = sizeof(light);
  RegGetValueW(HKEY_CURRENT_USER,
               L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
               L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
  return light ? RGB(0, 0, 0) : RGB(255, 255, 255);
}

struct ShellTrayIdentity {
  HWND hwnd = nullptr;
  DWORD pid = 0;

  bool operator==(const ShellTrayIdentity& other) const {
    return hwnd == other.hwnd && pid == other.pid;
  }
  bool operator!=(const ShellTrayIdentity& other) const { return !(*this == other); }
};

ShellTrayIdentity CurrentShellTray() {
  ShellTrayIdentity id;
  id.hwnd = FindWindowW(L"Shell_TrayWnd", nullptr);
  if (id.hwnd) {
    GetWindowThreadProcessId(id.hwnd, &id.pid);
  }
  return id;
}

// Tells tray icons when the taskbar has been created again or when system
// appearance changes. Explorer forgets every notification icon when it
// restarts and announces the new taskbar by broadcasting the registered
// "TaskbarCreated" message. The shared host window cannot hear it: it is
// message-only, and broadcasts skip message-only windows.
//
// This watcher keeps a hidden top-level WS_OVERLAPPED window on its own
// dedicated message-loop thread so:
// - TaskbarCreated is delivered even when TrayIcon is constructed from a
//   non-UI thread (e.g. a Flutter UI isolate or worker thread) or while the
//   app's UI thread is busy.
// - Transient Shell_NotifyIconW(NIM_ADD) failures right after Explorer
//   restarts (common on Windows 11 while the XAML notification area is still
//   initializing) are retried with backoff until the icon is back.
// - A lightweight Shell_TrayWnd identity check acts as a safety net if a
//   TaskbarCreated broadcast is ever dropped.
class TaskbarRestartWatcher {
 public:
  // Returns true when the icon is in sync with the shell, or false if a retry
  // should be scheduled.
  using Callback = std::function<bool(bool restarted)>;

  static TaskbarRestartWatcher& GetInstance() {
    static auto* instance = new TaskbarRestartWatcher();  // Outlives exit.
    return *instance;
  }

  int Add(Callback callback) {
    EnsureStarted();
    int id = 0;
    HWND hwnd = nullptr;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      id = next_id_++;
      callbacks_[id] = std::move(callback);
      hwnd = hwnd_;
    }
    if (hwnd) {
      PostMessageW(hwnd, kSyncTimersMessage, 0, 0);
    }
    return id;
  }

  void Remove(int id) {
    HWND hwnd = nullptr;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      callbacks_.erase(id);
      hwnd = hwnd_;
    }
    if (hwnd) {
      PostMessageW(hwnd, kSyncTimersMessage, 0, 0);
    }
  }

  void RequestRetry() {
    HWND hwnd = nullptr;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      hwnd = hwnd_;
    }
    if (hwnd) {
      PostMessageW(hwnd, kRequestRetryMessage, 0, 0);
    }
  }

 private:
  static constexpr UINT kSyncTimersMessage = WM_APP + 1;
  static constexpr UINT kRequestRetryMessage = WM_APP + 2;
  static constexpr UINT_PTR kRetryTimerId = 1;
  static constexpr UINT_PTR kShellWatchTimerId = 2;
  static constexpr UINT kShellWatchIntervalMs = 3000;
  static constexpr UINT kRetryDelaysMs[] = {
      200, 500, 1000, 1500, 2000, 2000, 2000, 2000, 3000, 3000, 3000, 3000};

  TaskbarRestartWatcher() = default;

  void EnsureStarted() {
    std::unique_lock<std::mutex> lock(mutex_);
    if (!started_) {
      started_ = true;
      std::thread(&TaskbarRestartWatcher::ThreadMain, this).detach();
    }
    cv_.wait(lock, [this] { return ready_; });
  }

  void ThreadMain() {
    const UINT taskbar_msg = RegisterWindowMessageW(L"TaskbarCreated");

    HINSTANCE instance = GetModuleHandleW(nullptr);
    const wchar_t* class_name = L"NativeAPITaskbarRestartWatcher";
    WNDCLASSW wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.lpszClassName = class_name;
    RegisterClassW(&wc);  // Fails harmlessly when the class already exists

    HWND hwnd = CreateWindowExW(0, class_name, L"", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr,
                                instance, nullptr);
    if (!hwnd) {
      NATIVEAPI_LOG_ERROR("TrayIcon", "CreateWindowExW for taskbar watcher failed, error="
                                          << GetLastError());
    } else {
      if (taskbar_msg != 0) {
        // An elevated process does not get broadcasts from the (unelevated) shell
        // unless it opts in.
        ChangeWindowMessageFilterEx(hwnd, taskbar_msg, MSGFLT_ALLOW, nullptr);
      }
      // The theme broadcasts come from whichever process changed the setting, so
      // an elevated application has to let them through as well; otherwise its
      // template icons keep the old foreground colour after a theme change.
      ChangeWindowMessageFilterEx(hwnd, WM_SETTINGCHANGE, MSGFLT_ALLOW, nullptr);
      ChangeWindowMessageFilterEx(hwnd, WM_SYSCOLORCHANGE, MSGFLT_ALLOW, nullptr);
      ChangeWindowMessageFilterEx(hwnd, WM_THEMECHANGED, MSGFLT_ALLOW, nullptr);
    }

    last_shell_tray_ = CurrentShellTray();
    {
      std::lock_guard<std::mutex> lock(mutex_);
      taskbar_created_message_ = taskbar_msg;
      hwnd_ = hwnd;
      ready_ = true;
    }
    cv_.notify_all();

    if (!hwnd) {
      return;
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }

  bool HasCallbacks() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return !callbacks_.empty();
  }

  bool NotifyAll(bool restarted) {
    std::vector<Callback> snapshot;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      snapshot.reserve(callbacks_.size());
      for (const auto& entry : callbacks_) {
        snapshot.push_back(entry.second);
      }
    }
    bool all_ok = true;
    for (const auto& cb : snapshot) {
      if (!cb(restarted)) {
        all_ok = false;
      }
    }
    return all_ok;
  }

  void ScheduleRetry(HWND hwnd, bool reset) {
    if (!HasCallbacks()) {
      KillTimer(hwnd, kRetryTimerId);
      retry_attempt_ = 0;
      return;
    }
    if (reset) {
      retry_attempt_ = 0;
    }
    if (retry_attempt_ < std::size(kRetryDelaysMs)) {
      SetTimer(hwnd, kRetryTimerId, kRetryDelaysMs[retry_attempt_++], nullptr);
    }
  }

  void HandleSyncTimers(HWND hwnd) {
    if (HasCallbacks()) {
      if (!shell_watch_active_) {
        last_shell_tray_ = CurrentShellTray();
        SetTimer(hwnd, kShellWatchTimerId, kShellWatchIntervalMs, nullptr);
        shell_watch_active_ = true;
      }
    } else {
      if (shell_watch_active_) {
        KillTimer(hwnd, kShellWatchTimerId);
        shell_watch_active_ = false;
      }
      KillTimer(hwnd, kRetryTimerId);
      retry_attempt_ = 0;
    }
  }

  static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    TaskbarRestartWatcher& self = GetInstance();
    if (message == kSyncTimersMessage) {
      self.HandleSyncTimers(hwnd);
      return 0;
    }
    if (message == kRequestRetryMessage) {
      self.ScheduleRetry(hwnd, /*reset=*/true);
      return 0;
    }
    if (message == WM_TIMER) {
      if (wparam == kRetryTimerId) {
        KillTimer(hwnd, kRetryTimerId);
        self.last_shell_tray_ = CurrentShellTray();
        if (self.NotifyAll(/*restarted=*/true)) {
          self.retry_attempt_ = 0;
        } else {
          self.ScheduleRetry(hwnd, /*reset=*/false);
        }
        return 0;
      }
      if (wparam == kShellWatchTimerId) {
        const ShellTrayIdentity current = CurrentShellTray();
        if (!current.hwnd) {
          self.last_shell_tray_ = {};
        } else if (current != self.last_shell_tray_) {
          self.last_shell_tray_ = current;
          if (self.NotifyAll(/*restarted=*/true)) {
            KillTimer(hwnd, kRetryTimerId);
            self.retry_attempt_ = 0;
          } else {
            self.ScheduleRetry(hwnd, /*reset=*/true);
          }
        }
        return 0;
      }
    }
    const bool restarted =
        self.taskbar_created_message_ != 0 && message == self.taskbar_created_message_;
    if (restarted || message == WM_SETTINGCHANGE || message == WM_THEMECHANGED ||
        message == WM_SYSCOLORCHANGE) {
      if (restarted) {
        self.last_shell_tray_ = CurrentShellTray();
      }
      if (self.NotifyAll(restarted)) {
        if (restarted) {
          KillTimer(hwnd, kRetryTimerId);
          self.retry_attempt_ = 0;
        }
      } else {
        self.ScheduleRetry(hwnd, /*reset=*/true);
      }
      return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
  }

  mutable std::mutex mutex_;
  std::condition_variable cv_;
  bool started_ = false;
  bool ready_ = false;
  HWND hwnd_ = nullptr;
  UINT taskbar_created_message_ = 0;
  int next_id_ = 1;
  std::unordered_map<int, Callback> callbacks_;

  // Accessed only on the watcher thread.
  ShellTrayIdentity last_shell_tray_;
  bool shell_watch_active_ = false;
  size_t retry_attempt_ = 0;
};

constexpr UINT TaskbarRestartWatcher::kRetryDelaysMs[];

}  // namespace

// Private implementation class
class TrayIcon::Impl {
 public:
  struct State {
    std::mutex mutex;
    HWND hwnd = nullptr;
    TrayIconId tray_icon_id = 0;
    NOTIFYICONDATAW nid{};
    HICON icon_handle = nullptr;
    std::shared_ptr<Image> image;
    bool icon_template = false;
    // What SetVisible() last asked for; the shell's own answer is lost when
    // Explorer restarts.
    bool visible = false;
    // Whether the shell currently holds this icon (shown or hidden).
    bool registered = false;
    // Whether this icon should be registered with the shell (set once SetIcon
    // or SetVisible is called so an initial failure while Explorer is absent
    // still recovers once the taskbar appears).
    bool should_register = false;
    bool destroyed = false;

    static HICON LoadDefaultAppSmallIcon() {
      HICON app_icon = static_cast<HICON>(LoadImageW(
          GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON,
          GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
      if (app_icon)
        return app_icon;
      return CopyIcon(LoadIcon(nullptr, IDI_APPLICATION));
    }

    void RefreshIconHandleLocked() {
      HICON icon = nullptr;
      if (image) {
        const int width = GetSystemMetrics(SM_CXSMICON);
        const int height = GetSystemMetrics(SM_CYSMICON);
        icon = icon_template ? ImageToTemplateHICON(image.get(), width, height, TrayForeground())
                             : ImageToHICON(image.get(), width, height);
      }
      if (!icon) {
        icon = LoadDefaultAppSmallIcon();
      }
      if (!icon) {
        return;
      }
      HICON previous = icon_handle;
      icon_handle = icon;
      nid.hIcon = icon;
      if (previous) {
        DestroyIcon(previous);
      }
    }

    // Adds the icon to the shell, or verifies it already exists (e.g. when a
    // duplicate TaskbarCreated arrives after a fallback restore).
    bool AddOrVerifyLocked(const char* context) {
      if (!hwnd || destroyed) {
        return false;
      }
      if (!nid.hIcon) {
        HICON fallback = LoadDefaultAppSmallIcon();
        if (!fallback) {
          return false;
        }
        icon_handle = fallback;
        nid.hIcon = fallback;
      }
      NOTIFYICONDATAW data = nid;
      data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_STATE;
      data.dwState = visible ? 0 : NIS_HIDDEN;
      data.dwStateMask = NIS_HIDDEN;
      if (Shell_NotifyIconW(NIM_ADD, &data)) {
        registered = true;
        return true;
      }
      const DWORD add_error = GetLastError();
      if (Shell_NotifyIconW(NIM_MODIFY, &data)) {
        registered = true;
        return true;
      }
      registered = false;
      NATIVEAPI_LOG_WARN("TrayIcon", context << " failed, add_error=" << add_error
                                             << " modify_error=" << GetLastError());
      return false;
    }

    // Registers the icon with the shell once an image is available or
    // visibility is requested. It goes in hidden when it was not shown yet.
    // An icon that is added later, after another one was deleted, can end up
    // visible but deaf to clicks when the process runs elevated
    // (tray_manager#110), so every icon is registered up front and visibility
    // is only ever toggled afterwards.
    bool RegisterLocked() {
      should_register = true;
      if (!hwnd || destroyed) {
        return false;
      }
      if (registered) {
        return true;
      }
      return AddOrVerifyLocked("Shell_NotifyIconW(NIM_ADD)");
    }

    // Updates an already-registered icon; if the shell lost the entry (e.g.
    // after Explorer restarted), immediately attempts to re-add it.
    bool ModifyOrReaddLocked(UINT flags) {
      if (!hwnd || destroyed) {
        return false;
      }
      if (!registered) {
        return should_register ? AddOrVerifyLocked("Shell_NotifyIconW(NIM_ADD)") : false;
      }
      NOTIFYICONDATAW data = nid;
      data.uFlags = flags;
      if (flags & NIF_STATE) {
        data.dwState = visible ? 0 : NIS_HIDDEN;
        data.dwStateMask = NIS_HIDDEN;
      }
      if (Shell_NotifyIconW(NIM_MODIFY, &data)) {
        return true;
      }
      return AddOrVerifyLocked("Shell_NotifyIconW(NIM_ADD after NIM_MODIFY failure)");
    }

    bool RestoreAfterTaskbarRestartLocked() {
      if (!hwnd || destroyed) {
        return true;
      }
      if (!registered && !should_register && !visible) {
        return true;
      }
      should_register = true;
      if (icon_template) {
        RefreshIconHandleLocked();
      }
      return AddOrVerifyLocked("Shell_NotifyIconW(NIM_ADD after taskbar restart)");
    }

    bool OnWatcherEvent(bool restarted) {
      std::lock_guard<std::mutex> lock(mutex);
      if (destroyed || !hwnd) {
        return true;
      }
      if (restarted) {
        return RestoreAfterTaskbarRestartLocked();
      }
      if (icon_template) {
        RefreshIconHandleLocked();
        if (registered || should_register) {
          return ModifyOrReaddLocked(NIF_MESSAGE | NIF_ICON | NIF_TIP);
        }
      }
      return true;
    }
  };

  std::string identifier_;
  Size icon_size_ = Size{18, 18};
  TrayIconPosition icon_position_ = TrayIconPosition::Left;
  std::shared_ptr<View> content_view_;

  // Callback function types
  using ClickedCallback = std::function<void(TrayIconId)>;
  using RightClickedCallback = std::function<void(TrayIconId)>;
  using DoubleClickedCallback = std::function<void(TrayIconId)>;

  Impl()
      : window_proc_handle_id_(-1),
        event_monitoring_setup_(false),
        context_menu_trigger_(ContextMenuTrigger::None),
        state_(std::make_shared<State>()) {
    state_->tray_icon_id = IdAllocator::Allocate<TrayIcon>();
  }

  Impl(HWND hwnd,
       ClickedCallback clicked_callback,
       RightClickedCallback right_clicked_callback,
       DoubleClickedCallback double_clicked_callback)
      : window_proc_handle_id_(-1),
        clicked_callback_(std::move(clicked_callback)),
        right_clicked_callback_(std::move(right_clicked_callback)),
        double_clicked_callback_(std::move(double_clicked_callback)),
        event_monitoring_setup_(false),
        context_menu_trigger_(ContextMenuTrigger::None),
        state_(std::make_shared<State>()) {
    state_->hwnd = hwnd;
    state_->tray_icon_id = IdAllocator::Allocate<TrayIcon>();
    // Initialize NOTIFYICONDATA structure
    ZeroMemory(&state_->nid, sizeof(NOTIFYICONDATAW));
    state_->nid.cbSize = sizeof(NOTIFYICONDATAW);
    state_->nid.hWnd = hwnd;
    state_->nid.uID = static_cast<UINT>(state_->tray_icon_id);  // Use tray_icon_id directly
    state_->nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    state_->nid.uCallbackMessage = kTrayCallbackMessage;

    // The shell runs at a lower integrity level than an elevated application,
    // so User Interface Privilege Isolation drops the callback message on its
    // way in unless the window opts in. Without this an elevated application's
    // icon is visible but dead to clicks.
    ChangeWindowMessageFilterEx(hwnd, kTrayCallbackMessage, MSGFLT_ALLOW, nullptr);

    std::weak_ptr<State> weak_state = state_;
    taskbar_watch_id_ = TaskbarRestartWatcher::GetInstance().Add(
        [weak_state](bool restarted) -> bool {
          auto state = weak_state.lock();
          return state ? state->OnWatcherEvent(restarted) : true;
        });

    // Event monitoring will be set up when first listener is added
    // via StartEventListening() override
  }

  ~Impl() {
    if (taskbar_watch_id_ != 0) {
      TaskbarRestartWatcher::GetInstance().Remove(taskbar_watch_id_);
    }

    // Clean up event monitoring if it was set up
    if (event_monitoring_setup_) {
      CleanupEventMonitoring();
    }

    std::lock_guard<std::mutex> lock(state_->mutex);
    state_->destroyed = true;
    if (state_->hwnd) {
      Shell_NotifyIconW(NIM_DELETE, &state_->nid);
      // Note: We don't destroy the shared host window
    }
    if (state_->icon_handle) {
      DestroyIcon(state_->icon_handle);
      state_->icon_handle = nullptr;
      state_->nid.hIcon = nullptr;
    }
    state_->registered = false;
  }

  void UpdateIcon() {
    bool needs_retry = false;
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      if (!state_->hwnd || state_->destroyed) {
        return;
      }
      state_->RefreshIconHandleLocked();
      if (!state_->nid.hIcon) {
        return;
      }
      state_->should_register = true;
      const bool ok = state_->registered
                          ? state_->ModifyOrReaddLocked(NIF_MESSAGE | NIF_ICON | NIF_TIP)
                          : state_->RegisterLocked();
      needs_retry = !ok;
    }
    if (needs_retry) {
      TaskbarRestartWatcher::GetInstance().RequestRetry();
    }
  }

  // Handle window procedure delegate
  std::optional<LRESULT> HandleWindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == kTrayCallbackMessage && wparam == static_cast<WPARAM>(state_->tray_icon_id)) {
      if (lparam == WM_LBUTTONUP) {
        // Call clicked callback
        if (clicked_callback_) {
          clicked_callback_(state_->tray_icon_id);
        }
      } else if (lparam == WM_RBUTTONUP) {
        // Call right clicked callback
        if (right_clicked_callback_) {
          right_clicked_callback_(state_->tray_icon_id);
        }
      } else if (lparam == WM_LBUTTONDBLCLK) {
        // Call double clicked callback
        if (double_clicked_callback_) {
          double_clicked_callback_(state_->tray_icon_id);
        }
      }
      return 0;
    }
    return std::nullopt;  // Let default window procedure handle it
  }

  void SetupEventMonitoring() {
    if (event_monitoring_setup_) {
      return;  // Already set up
    }

    if (!state_->hwnd) {
      return;
    }

    // Register window procedure handler
    window_proc_handle_id_ = WindowMessageDispatcher::GetInstance().RegisterHandler(
        state_->hwnd, [this](HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
          return HandleWindowProc(hwnd, message, wparam, lparam);
        });

    event_monitoring_setup_ = true;
  }

  void CleanupEventMonitoring() {
    if (!event_monitoring_setup_) {
      return;  // Not set up
    }

    // Unregister window procedure handler
    if (window_proc_handle_id_ != -1) {
      WindowMessageDispatcher::GetInstance().UnregisterHandler(window_proc_handle_id_);
      window_proc_handle_id_ = -1;
    }

    event_monitoring_setup_ = false;
  }

  int window_proc_handle_id_;
  std::shared_ptr<Menu> context_menu_;
  bool event_monitoring_setup_;
  ContextMenuTrigger context_menu_trigger_;
  int taskbar_watch_id_ = 0;
  std::shared_ptr<State> state_;

  // Callback functions for event emission
  ClickedCallback clicked_callback_;
  RightClickedCallback right_clicked_callback_;
  DoubleClickedCallback double_clicked_callback_;
};

TrayIcon::TrayIcon() : TrayIcon(nullptr) {}

TrayIcon::TrayIcon(const std::string& identifier) : TrayIcon(nullptr) {
  pimpl_->identifier_ = identifier;
}

TrayIcon::TrayIcon(void* native_tray_icon) {
  HWND hwnd = nullptr;

  if (native_tray_icon == nullptr) {
    // Use the shared host window from WindowMessageDispatcher
    hwnd = WindowMessageDispatcher::GetInstance().GetHostWindow();
  } else {
    // Wrap existing native tray icon
    // In a real implementation, you'd extract HWND from the tray parameter
    // For now, this is mainly used by TrayManager for creating uninitialized
    // icons
  }

  // Initialize the Impl with the window handle
  // The tray_icon_id will be allocated inside Impl constructor
  if (hwnd) {
    // Create callback functions that emit events
    auto clicked_callback = [this](TrayIconId id) {
      this->Emit<TrayIconClickedEvent>(id);
      // Auto-trigger context menu if configured
      if (pimpl_ && pimpl_->context_menu_trigger_ == ContextMenuTrigger::Clicked) {
        this->OpenContextMenu();
      }
    };

    auto right_clicked_callback = [this](TrayIconId id) {
      this->Emit<TrayIconRightClickedEvent>(id);
      // Auto-trigger context menu if configured
      if (pimpl_ && pimpl_->context_menu_trigger_ == ContextMenuTrigger::RightClicked) {
        this->OpenContextMenu();
      }
    };

    auto double_clicked_callback = [this](TrayIconId id) {
      this->Emit<TrayIconDoubleClickedEvent>(id);
      // Auto-trigger context menu if configured
      if (pimpl_ && pimpl_->context_menu_trigger_ == ContextMenuTrigger::DoubleClicked) {
        this->OpenContextMenu();
      }
    };

    pimpl_ =
        std::make_unique<Impl>(hwnd, std::move(clicked_callback), std::move(right_clicked_callback),
                               std::move(double_clicked_callback));
  } else {
    if (native_tray_icon == nullptr) {
      NATIVEAPI_LOG_ERROR("TrayIcon", "Failed to obtain host window for tray icon");
    }
    // Failed to create window, create uninitialized Impl
    pimpl_ = std::make_unique<Impl>();
  }
}

TrayIcon::~TrayIcon() {}

void TrayIcon::StartEventListening() {
  // Called automatically when first listener is added
  // Set up platform event monitoring
  pimpl_->SetupEventMonitoring();
}

void TrayIcon::StopEventListening() {
  // Called automatically when last listener is removed
  // Clean up platform event monitoring
  pimpl_->CleanupEventMonitoring();
}

TrayIconId TrayIcon::GetId() {
  return pimpl_->state_->tray_icon_id;
}

std::string TrayIcon::GetIdentifier() const {
  return pimpl_->identifier_;
}

void TrayIcon::SetIcon(std::shared_ptr<Image> image) {
  {
    std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
    pimpl_->state_->image = std::move(image);
  }
  pimpl_->UpdateIcon();
}

std::shared_ptr<Image> TrayIcon::GetIcon() const {
  std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
  return pimpl_->state_->image;
}

void TrayIcon::SetIconTemplate(bool is_icon_template) {
  {
    std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
    pimpl_->state_->icon_template = is_icon_template;
  }
  pimpl_->UpdateIcon();
}

bool TrayIcon::IsIconTemplate() const {
  std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
  return pimpl_->state_->icon_template;
}

void TrayIcon::SetIconSize(Size size) {
  // Recorded only: the notification area dictates the icon size.
  pimpl_->icon_size_ = size;
}

Size TrayIcon::GetIconSize() const {
  return pimpl_->icon_size_;
}

void TrayIcon::SetIconPosition(TrayIconPosition position) {
  // Recorded only: Windows tray icons have no title.
  pimpl_->icon_position_ = position;
}

TrayIconPosition TrayIcon::GetIconPosition() const {
  return pimpl_->icon_position_;
}

void TrayIcon::SetContentView(std::shared_ptr<View> view) {
  // Recorded only: the notification area shows only an icon.
  pimpl_->content_view_ = std::move(view);
}

std::shared_ptr<View> TrayIcon::GetContentView() const {
  return pimpl_->content_view_;
}

void TrayIcon::SetTitle(std::optional<std::string> title) {
  (void)title;  // Unused on Windows
  // Windows tray icons don't support title
}

std::optional<std::string> TrayIcon::GetTitle() {
  // Windows tray icons don't support title
  return std::nullopt;
}

void TrayIcon::SetTooltip(std::optional<std::string> tooltip) {
  bool needs_retry = false;
  {
    std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
    if (pimpl_->state_->hwnd && !pimpl_->state_->destroyed) {
      std::string tooltip_str = tooltip.has_value() ? *tooltip : "";
      std::wstring wtooltip = StringToWString(tooltip_str);
      wcsncpy_s(pimpl_->state_->nid.szTip, _countof(pimpl_->state_->nid.szTip), wtooltip.c_str(),
                _TRUNCATE);

      // Update if the shell knows (or should know) the icon.
      if (pimpl_->state_->registered || pimpl_->state_->should_register) {
        needs_retry = !pimpl_->state_->ModifyOrReaddLocked(NIF_MESSAGE | NIF_ICON | NIF_TIP);
      }
    }
  }
  if (needs_retry) {
    TaskbarRestartWatcher::GetInstance().RequestRetry();
  }
}

std::optional<std::string> TrayIcon::GetTooltip() {
  std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
  if (pimpl_->state_->hwnd && pimpl_->state_->nid.szTip[0] != L'\0') {
    return WCharArrayToString(pimpl_->state_->nid.szTip);
  }
  return std::nullopt;
}

void TrayIcon::SetContextMenu(std::shared_ptr<Menu> menu) {
  pimpl_->context_menu_ = menu;
}

std::shared_ptr<Menu> TrayIcon::GetContextMenu() {
  return pimpl_->context_menu_;
}

Rectangle TrayIcon::GetBounds() {
  Rectangle bounds = {0, 0, 0, 0};

  if (pimpl_->state_->hwnd && IsVisible()) {
    RECT rect;
    NOTIFYICONIDENTIFIER niid = {};
    niid.cbSize = sizeof(NOTIFYICONIDENTIFIER);
    niid.hWnd = pimpl_->state_->hwnd;
    niid.uID = static_cast<UINT>(pimpl_->state_->tray_icon_id);

    // Get the rectangle of the notification icon
    if (Shell_NotifyIconGetRect(&niid, &rect) == S_OK) {
      // In the screen coordinates windows are placed with, so that a popup
      // window can be put next to the icon.
      bounds = PhysicalToLogicalRect(
          rect, GetScaleFactorForMonitor(MonitorFromRect(&rect, MONITOR_DEFAULTTONEAREST)));
    }
  }

  return bounds;
}

bool TrayIcon::SetVisible(bool visible) {
  bool ok = false;
  bool needs_retry = false;
  {
    std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
    if (!pimpl_->state_->hwnd || pimpl_->state_->destroyed) {
      return false;
    }

    // Recorded even when the call below fails (no taskbar at the moment), so the
    // icon comes back once a taskbar exists.
    pimpl_->state_->visible = visible;
    pimpl_->state_->should_register = true;

    ok = pimpl_->state_->registered ? pimpl_->state_->ModifyOrReaddLocked(NIF_STATE)
                                    : pimpl_->state_->RegisterLocked();
    needs_retry = !ok;
  }
  if (needs_retry) {
    TaskbarRestartWatcher::GetInstance().RequestRetry();
  }
  return ok;
}

bool TrayIcon::IsVisible() {
  if (!pimpl_->state_->hwnd) {
    return false;
  }

  // Check if the tray icon is visible by querying its bounds
  NOTIFYICONIDENTIFIER niid = {};
  niid.cbSize = sizeof(NOTIFYICONIDENTIFIER);
  niid.hWnd = pimpl_->state_->hwnd;
  niid.uID = static_cast<UINT>(pimpl_->state_->tray_icon_id);

  RECT rect;
  return Shell_NotifyIconGetRect(&niid, &rect) == S_OK;
}

bool TrayIcon::OpenContextMenu() {
  if (!pimpl_->context_menu_) {
    return false;
  }

  return pimpl_->context_menu_->Open(PositioningStrategy::CursorPosition());
}

bool TrayIcon::CloseContextMenu() {
  if (!pimpl_->context_menu_) {
    return true;  // No menu to close, consider success
  }

  // Close the context menu
  return pimpl_->context_menu_->Close();
}

void TrayIcon::SetContextMenuTrigger(ContextMenuTrigger trigger) {
  pimpl_->context_menu_trigger_ = trigger;
}

ContextMenuTrigger TrayIcon::GetContextMenuTrigger() {
  return pimpl_->context_menu_trigger_;
}

void* TrayIcon::GetNativeObjectInternal() const {
  return reinterpret_cast<void*>(static_cast<uintptr_t>(pimpl_->state_->tray_icon_id));
}

}  // namespace nativeapi
