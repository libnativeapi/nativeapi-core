// clang-format off
#include <windows.h>
#include <shellapi.h>
// clang-format on
#include <algorithm>
#include <atomic>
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

// Single shared {kTrayCallbackMessage} router per host HWND so tray icons never
// install wildcard handlers on WindowMessageDispatcher and clicks dispatch in O(1).
class TrayCallbackRouter {
 public:
  struct Entry {
    int token = 0;
    HWND hwnd = nullptr;
    TrayIconId tray_id = 0;
    std::shared_ptr<std::atomic<bool>> alive;
    std::function<void(TrayIconId)> clicked;
    std::function<void(TrayIconId)> right_clicked;
    std::function<void(TrayIconId)> double_clicked;
  };

  static TrayCallbackRouter& GetInstance() {
    static auto* instance = new TrayCallbackRouter();
    return *instance;
  }

  int Add(HWND hwnd,
          TrayIconId tray_id,
          std::shared_ptr<std::atomic<bool>> alive,
          std::function<void(TrayIconId)> clicked,
          std::function<void(TrayIconId)> right_clicked,
          std::function<void(TrayIconId)> double_clicked) {
    if (!hwnd) {
      return 0;
    }
    int token = 0;
    bool needs_dispatcher_hook = false;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      token = next_token_++;
      auto entry = std::make_shared<Entry>();
      entry->token = token;
      entry->hwnd = hwnd;
      entry->tray_id = tray_id;
      entry->alive = std::move(alive);
      entry->clicked = std::move(clicked);
      entry->right_clicked = std::move(right_clicked);
      entry->double_clicked = std::move(double_clicked);
      by_token_[token] = entry;
      by_tray_id_[tray_id].push_back(entry);
      if (++hwnd_refcounts_[hwnd] == 1) {
        needs_dispatcher_hook = true;
      }
    }
    if (needs_dispatcher_hook) {
      const int handler_id = WindowMessageDispatcher::GetInstance().RegisterHandler(
          hwnd, {kTrayCallbackMessage},
          [this](HWND h, UINT msg, WPARAM wp, LPARAM lp) {
            return HandleMessage(h, msg, wp, lp);
          });
      int stale_handler = -1;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (hwnd_refcounts_.find(hwnd) != hwnd_refcounts_.end()) {
          hwnd_handlers_[hwnd] = handler_id;
        } else {
          stale_handler = handler_id;
        }
      }
      if (stale_handler != -1) {
        WindowMessageDispatcher::GetInstance().UnregisterHandler(stale_handler);
      }
    }
    return token;
  }

  void Remove(int token) {
    if (token == 0) {
      return;
    }
    int handler_to_unregister = -1;
    std::shared_ptr<Entry> removed;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto it = by_token_.find(token);
      if (it == by_token_.end()) {
        return;
      }
      removed = std::move(it->second);
      by_token_.erase(it);

      auto tid_it = by_tray_id_.find(removed->tray_id);
      if (tid_it != by_tray_id_.end()) {
        auto& list = tid_it->second;
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [token](const std::shared_ptr<Entry>& e) {
                                    return e->token == token;
                                  }),
                   list.end());
        if (list.empty()) {
          by_tray_id_.erase(tid_it);
        }
      }

      auto rit = hwnd_refcounts_.find(removed->hwnd);
      if (rit != hwnd_refcounts_.end() && --rit->second == 0) {
        hwnd_refcounts_.erase(rit);
        auto hit = hwnd_handlers_.find(removed->hwnd);
        if (hit != hwnd_handlers_.end()) {
          handler_to_unregister = hit->second;
          hwnd_handlers_.erase(hit);
        }
      }
    }
    removed.reset();
    if (handler_to_unregister != -1) {
      WindowMessageDispatcher::GetInstance().UnregisterHandler(handler_to_unregister);
    }
  }

 private:
  std::optional<LRESULT> HandleMessage(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message != kTrayCallbackMessage) {
      return std::nullopt;
    }
    const TrayIconId tray_id = static_cast<TrayIconId>(wparam);
    std::vector<std::shared_ptr<Entry>> targets;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto it = by_tray_id_.find(tray_id);
      if (it == by_tray_id_.end()) {
        return std::nullopt;
      }
      targets = it->second;
    }
    bool matched = false;
    for (const auto& entry : targets) {
      if (entry->hwnd != hwnd || !entry->alive->load(std::memory_order_acquire)) {
        continue;
      }
      matched = true;
      if (lparam == WM_LBUTTONUP && entry->clicked) {
        entry->clicked(tray_id);
      } else if (lparam == WM_RBUTTONUP && entry->right_clicked) {
        entry->right_clicked(tray_id);
      } else if (lparam == WM_LBUTTONDBLCLK && entry->double_clicked) {
        entry->double_clicked(tray_id);
      }
    }
    return matched ? std::make_optional<LRESULT>(0) : std::nullopt;
  }

  std::mutex mutex_;
  int next_token_ = 1;
  std::unordered_map<int, std::shared_ptr<Entry>> by_token_;
  std::unordered_map<TrayIconId, std::vector<std::shared_ptr<Entry>>> by_tray_id_;
  std::unordered_map<HWND, size_t> hwnd_refcounts_;
  std::unordered_map<HWND, int> hwnd_handlers_;
};

}  // namespace

// Private implementation class
namespace detail {

struct WindowsTrayState;

// Weak registry of live Windows tray icons keyed by TrayIconId so
// TrayManager::Get() and GetAll() return live wrappers without keeping
// destroyed TrayIcon instances alive.
struct WindowsTrayRegistry {
  std::mutex mutex;
  std::unordered_map<TrayIconId, std::weak_ptr<WindowsTrayState>> by_id;

  static WindowsTrayRegistry& GetInstance() {
    static auto* instance = new WindowsTrayRegistry();
    return *instance;
  }

  void Register(TrayIconId id, const std::shared_ptr<WindowsTrayState>& state) {
    std::lock_guard<std::mutex> lock(mutex);
    by_id[id] = state;
  }

  void Unregister(TrayIconId id, const WindowsTrayState* state_ptr) {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = by_id.find(id);
    if (it != by_id.end()) {
      auto locked = it->second.lock();
      if (!locked || locked.get() == state_ptr) {
        by_id.erase(it);
      }
    }
  }

  std::shared_ptr<WindowsTrayState> Find(TrayIconId id) {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = by_id.find(id);
    if (it == by_id.end()) {
      return nullptr;
    }
    auto state = it->second.lock();
    if (!state) {
      by_id.erase(it);
    }
    return state;
  }

  std::vector<TrayIconId> AllLiveIds() {
    std::lock_guard<std::mutex> lock(mutex);
    std::vector<TrayIconId> ids;
    for (auto it = by_id.begin(); it != by_id.end();) {
      if (it->second.expired()) {
        it = by_id.erase(it);
      } else {
        ids.push_back(it->first);
        ++it;
      }
    }
    return ids;
  }
};

struct WindowsTrayState {
  std::mutex mutex;
  HWND hwnd = nullptr;
  TrayIconId tray_icon_id = 0;
  NOTIFYICONDATAW nid{};
  HICON icon_handle = nullptr;
  std::shared_ptr<Image> image;
  bool icon_template = false;
  std::string identifier;
  Size icon_size = Size{18, 18};
  TrayIconPosition icon_position = TrayIconPosition::Left;
  std::shared_ptr<View> content_view;
  std::shared_ptr<Menu> context_menu;
  ContextMenuTrigger context_menu_trigger = ContextMenuTrigger::None;
  int taskbar_watch_id = 0;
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

  ~WindowsTrayState() {
    if (tray_icon_id != 0) {
      WindowsTrayRegistry::GetInstance().Unregister(tray_icon_id, this);
    }
    if (taskbar_watch_id != 0) {
      TaskbarRestartWatcher::GetInstance().Remove(taskbar_watch_id);
      taskbar_watch_id = 0;
    }
    std::lock_guard<std::mutex> lock(mutex);
    destroyed = true;
    if (hwnd) {
      Shell_NotifyIconW(NIM_DELETE, &nid);
      // Note: We don't destroy the shared host window
    }
    if (icon_handle) {
      DestroyIcon(icon_handle);
      icon_handle = nullptr;
      nid.hIcon = nullptr;
    }
    registered = false;
  }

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

}  // namespace detail

class TrayIcon::Impl {
 public:
  using State = detail::WindowsTrayState;
  using TrayRegistry = detail::WindowsTrayRegistry;

  // Callback function types
  using ClickedCallback = std::function<void(TrayIconId)>;
  using RightClickedCallback = std::function<void(TrayIconId)>;
  using DoubleClickedCallback = std::function<void(TrayIconId)>;

  Impl()
      : router_token_(0),
        event_monitoring_setup_(false),
        alive_(std::make_shared<std::atomic<bool>>(true)),
        state_(std::make_shared<State>()) {
    state_->tray_icon_id = IdAllocator::Allocate<TrayIcon>();
  }

  Impl(HWND hwnd,
       std::shared_ptr<std::atomic<bool>> alive,
       ClickedCallback clicked_callback,
       RightClickedCallback right_clicked_callback,
       DoubleClickedCallback double_clicked_callback)
      : router_token_(0),
        event_monitoring_setup_(false),
        alive_(std::move(alive)),
        state_(std::make_shared<State>()),
        clicked_callback_(std::move(clicked_callback)),
        right_clicked_callback_(std::move(right_clicked_callback)),
        double_clicked_callback_(std::move(double_clicked_callback)) {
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
    state_->taskbar_watch_id = TaskbarRestartWatcher::GetInstance().Add(
        [weak_state](bool restarted) -> bool {
          auto state = weak_state.lock();
          return state ? state->OnWatcherEvent(restarted) : true;
        });

    TrayRegistry::GetInstance().Register(state_->tray_icon_id, state_);

    // Event monitoring will be set up when first listener is added
    // via StartEventListening() override or when a ContextMenuTrigger is set.
  }

  // Wrapper constructor sharing an existing live tray icon's State (for TrayManager::Get/GetAll).
  Impl(std::shared_ptr<State> existing_state,
       std::shared_ptr<std::atomic<bool>> alive,
       ClickedCallback clicked_callback,
       RightClickedCallback right_clicked_callback,
       DoubleClickedCallback double_clicked_callback)
      : router_token_(0),
        event_monitoring_setup_(false),
        alive_(std::move(alive)),
        state_(std::move(existing_state)),
        clicked_callback_(std::move(clicked_callback)),
        right_clicked_callback_(std::move(right_clicked_callback)),
        double_clicked_callback_(std::move(double_clicked_callback)) {}

  ~Impl() {
    if (alive_) {
      alive_->store(false, std::memory_order_release);
    }

    // Clean up event monitoring if it was set up
    if (event_monitoring_setup_) {
      CleanupEventMonitoring();
    }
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

  void SetupEventMonitoring() {
    if (event_monitoring_setup_) {
      return;  // Already set up
    }

    if (!state_->hwnd) {
      return;
    }

    router_token_ = TrayCallbackRouter::GetInstance().Add(
        state_->hwnd, state_->tray_icon_id, alive_, clicked_callback_, right_clicked_callback_,
        double_clicked_callback_);
    event_monitoring_setup_ = (router_token_ != 0);
  }

  void CleanupEventMonitoring() {
    if (!event_monitoring_setup_) {
      return;  // Not set up
    }

    if (router_token_ != 0) {
      TrayCallbackRouter::GetInstance().Remove(router_token_);
      router_token_ = 0;
    }

    event_monitoring_setup_ = false;
  }

  void SyncEventMonitoring(bool has_listeners) {
    ContextMenuTrigger trigger = ContextMenuTrigger::None;
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      trigger = state_->context_menu_trigger;
    }
    if (has_listeners || trigger != ContextMenuTrigger::None) {
      SetupEventMonitoring();
    } else {
      CleanupEventMonitoring();
    }
  }

  int router_token_;
  bool event_monitoring_setup_;
  std::shared_ptr<std::atomic<bool>> alive_;
  std::shared_ptr<State> state_;

  // Callback functions for event emission
  ClickedCallback clicked_callback_;
  RightClickedCallback right_clicked_callback_;
  DoubleClickedCallback double_clicked_callback_;
};

TrayIcon::TrayIcon() : TrayIcon(nullptr) {}

TrayIcon::TrayIcon(const std::string& identifier) : TrayIcon(nullptr) {
  std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
  pimpl_->state_->identifier = identifier;
}

TrayIcon::TrayIcon(void* native_tray_icon) {
  auto alive = std::make_shared<std::atomic<bool>>(true);

  auto make_callback = [this, alive](ContextMenuTrigger expected_trigger, auto emit_event) {
    return [this, alive, expected_trigger, emit_event](TrayIconId id) {
      emit_event(this, id);
      // A listener may destroy this TrayIcon during Emit(). Check `alive`
      // before touching `this` or `pimpl_` to prevent use-after-free.
      if (!alive->load(std::memory_order_acquire)) {
        return;
      }
      ContextMenuTrigger trigger = ContextMenuTrigger::None;
      if (pimpl_ && pimpl_->state_) {
        std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
        trigger = pimpl_->state_->context_menu_trigger;
      }
      if (trigger == expected_trigger) {
        this->OpenContextMenu();
      }
    };
  };

  auto clicked_callback = make_callback(
      ContextMenuTrigger::Clicked,
      [](TrayIcon* self, TrayIconId id) { self->Emit<TrayIconClickedEvent>(id); });
  auto right_clicked_callback = make_callback(
      ContextMenuTrigger::RightClicked,
      [](TrayIcon* self, TrayIconId id) { self->Emit<TrayIconRightClickedEvent>(id); });
  auto double_clicked_callback = make_callback(
      ContextMenuTrigger::DoubleClicked,
      [](TrayIcon* self, TrayIconId id) { self->Emit<TrayIconDoubleClickedEvent>(id); });

  if (native_tray_icon != nullptr) {
    const TrayIconId existing_id =
        static_cast<TrayIconId>(reinterpret_cast<uintptr_t>(native_tray_icon));
    if (auto existing_state = Impl::TrayRegistry::GetInstance().Find(existing_id)) {
      pimpl_ = std::make_unique<Impl>(std::move(existing_state), std::move(alive),
                                      std::move(clicked_callback),
                                      std::move(right_clicked_callback),
                                      std::move(double_clicked_callback));
      return;
    }
    pimpl_ = std::make_unique<Impl>();
    return;
  }

  // Use the shared host window from WindowMessageDispatcher
  HWND hwnd = WindowMessageDispatcher::GetInstance().GetHostWindow();
  if (hwnd) {
    pimpl_ = std::make_unique<Impl>(hwnd, std::move(alive), std::move(clicked_callback),
                                    std::move(right_clicked_callback),
                                    std::move(double_clicked_callback));
  } else {
    NATIVEAPI_LOG_ERROR("TrayIcon", "Failed to obtain host window for tray icon");
    pimpl_ = std::make_unique<Impl>();
  }
}

TrayIcon::~TrayIcon() {
  ShutdownEmitter();
  if (pimpl_ && pimpl_->alive_) {
    pimpl_->alive_->store(false, std::memory_order_release);
  }
}

void TrayIcon::StartEventListening() {
  // Called automatically when first listener is added
  pimpl_->SyncEventMonitoring(true);
}

void TrayIcon::StopEventListening() {
  // Called automatically when last listener is removed
  pimpl_->SyncEventMonitoring(false);
}

TrayIconId TrayIcon::GetId() {
  return pimpl_->state_->tray_icon_id;
}

std::string TrayIcon::GetIdentifier() const {
  std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
  return pimpl_->state_->identifier;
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
  std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
  pimpl_->state_->icon_size = size;
}

Size TrayIcon::GetIconSize() const {
  std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
  return pimpl_->state_->icon_size;
}

void TrayIcon::SetIconPosition(TrayIconPosition position) {
  // Recorded only: Windows tray icons have no title.
  std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
  pimpl_->state_->icon_position = position;
}

TrayIconPosition TrayIcon::GetIconPosition() const {
  std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
  return pimpl_->state_->icon_position;
}

void TrayIcon::SetContentView(std::shared_ptr<View> view) {
  // Recorded only: the notification area shows only an icon.
  std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
  pimpl_->state_->content_view = std::move(view);
}

std::shared_ptr<View> TrayIcon::GetContentView() const {
  std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
  return pimpl_->state_->content_view;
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
  std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
  pimpl_->state_->context_menu = std::move(menu);
}

std::shared_ptr<Menu> TrayIcon::GetContextMenu() {
  std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
  return pimpl_->state_->context_menu;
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
  std::shared_ptr<Menu> menu;
  {
    std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
    menu = pimpl_->state_->context_menu;
  }
  if (!menu) {
    return false;
  }

  return menu->Open(PositioningStrategy::CursorPosition());
}

bool TrayIcon::CloseContextMenu() {
  std::shared_ptr<Menu> menu;
  {
    std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
    menu = pimpl_->state_->context_menu;
  }
  if (!menu) {
    return true;  // No menu to close, consider success
  }

  // Close the context menu
  return menu->Close();
}

void TrayIcon::SetContextMenuTrigger(ContextMenuTrigger trigger) {
  {
    std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
    pimpl_->state_->context_menu_trigger = trigger;
  }
  pimpl_->SyncEventMonitoring(HasAnyListeners());
}

ContextMenuTrigger TrayIcon::GetContextMenuTrigger() {
  std::lock_guard<std::mutex> lock(pimpl_->state_->mutex);
  return pimpl_->state_->context_menu_trigger;
}

void* TrayIcon::GetNativeObjectInternal() const {
  return reinterpret_cast<void*>(static_cast<uintptr_t>(pimpl_->state_->tray_icon_id));
}

namespace detail {

std::shared_ptr<TrayIcon> FindWindowsTrayIcon(TrayIconId id) {
  if (!WindowsTrayRegistry::GetInstance().Find(id)) {
    return nullptr;
  }
  auto tray = std::make_shared<TrayIcon>(reinterpret_cast<void*>(static_cast<uintptr_t>(id)));
  return tray->GetId() == id ? tray : nullptr;
}

std::vector<std::shared_ptr<TrayIcon>> GetAllWindowsTrayIcons() {
  const auto ids = WindowsTrayRegistry::GetInstance().AllLiveIds();
  std::vector<std::shared_ptr<TrayIcon>> trays;
  trays.reserve(ids.size());
  for (TrayIconId id : ids) {
    if (auto tray = FindWindowsTrayIcon(id)) {
      trays.push_back(std::move(tray));
    }
  }
  return trays;
}

}  // namespace detail

}  // namespace nativeapi
