#include <windows.h>
#include <oleauto.h>
#include <uiautomationcore.h>

#include <string>

#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>
#include <vector>

#include "../../accessibility_manager.h"

namespace nativeapi {

namespace {

bool PreferencesEqual(const AccessibilityDisplayPreferences& a,
                      const AccessibilityDisplayPreferences& b) {
  return a.increase_contrast == b.increase_contrast &&
         a.reduce_transparency == b.reduce_transparency &&
         a.reduce_motion == b.reduce_motion &&
         a.has_text_scale == b.has_text_scale &&
         std::fabs(a.text_scale - b.text_scale) < 1e-6;
}

bool ReadHkcuDword(const wchar_t* subkey, const wchar_t* value_name, DWORD* out_value) {
  DWORD value = 0;
  DWORD size = sizeof(value);
  DWORD type = 0;
  LSTATUS status = RegGetValueW(HKEY_CURRENT_USER, subkey, value_name, RRF_RT_REG_DWORD,
                                &type, &value, &size);
  if (status != ERROR_SUCCESS) {
    return false;
  }
  *out_value = value;
  return true;
}

AccessibilityDisplayPreferences ReadWindowsDisplayPreferences() {
  AccessibilityDisplayPreferences prefs;

  HIGHCONTRASTW hc = {};
  hc.cbSize = sizeof(hc);
  if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0)) {
    prefs.increase_contrast = (hc.dwFlags & HCF_HIGHCONTRASTON) != 0
                                  ? AccessibilityPreferenceState::Enabled
                                  : AccessibilityPreferenceState::Disabled;
  }

  DWORD enable_transparency = 0;
  if (ReadHkcuDword(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                    L"EnableTransparency", &enable_transparency)) {
    prefs.reduce_transparency = enable_transparency == 0
                                    ? AccessibilityPreferenceState::Enabled
                                    : AccessibilityPreferenceState::Disabled;
  }

  BOOL client_area_animation = TRUE;
  if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &client_area_animation, 0)) {
    prefs.reduce_motion = !client_area_animation
                              ? AccessibilityPreferenceState::Enabled
                              : AccessibilityPreferenceState::Disabled;
  }

  DWORD text_scale_factor = 0;
  if (ReadHkcuDword(L"Software\\Microsoft\\Accessibility", L"TextScaleFactor",
                    &text_scale_factor) &&
      text_scale_factor > 0) {
    prefs.has_text_scale = true;
    prefs.text_scale = static_cast<double>(text_scale_factor) / 100.0;
  }

  return prefs;
}

using UiaHostProviderFromHwndFn = HRESULT(WINAPI*)(HWND, IRawElementProviderSimple**);
using UiaRaiseNotificationEventFn = HRESULT(WINAPI*)(IRawElementProviderSimple*,
                                                     int,
                                                     int,
                                                     BSTR,
                                                     BSTR);

struct UiaNotificationApi {
  HMODULE module = nullptr;
  UiaHostProviderFromHwndFn host_provider_from_hwnd = nullptr;
  UiaRaiseNotificationEventFn raise_notification_event = nullptr;
};

const UiaNotificationApi& GetUiaNotificationApi() {
  static UiaNotificationApi api = []() {
    UiaNotificationApi loaded;
    loaded.module = LoadLibraryW(L"UIAutomationCore.dll");
    if (loaded.module) {
      loaded.host_provider_from_hwnd = reinterpret_cast<UiaHostProviderFromHwndFn>(
          GetProcAddress(loaded.module, "UiaHostProviderFromHwnd"));
      loaded.raise_notification_event = reinterpret_cast<UiaRaiseNotificationEventFn>(
          GetProcAddress(loaded.module, "UiaRaiseNotificationEvent"));
    }
    return loaded;
  }();
  return api;
}

bool IsOwnedByCurrentProcess(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  return pid == GetCurrentProcessId();
}

struct FindProcessWindowContext {
  DWORD process_id = 0;
  HWND visible_hwnd = nullptr;
  HWND any_hwnd = nullptr;
};

BOOL CALLBACK FindProcessWindowProc(HWND hwnd, LPARAM lparam) {
  auto* ctx = reinterpret_cast<FindProcessWindowContext*>(lparam);
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid != ctx->process_id) {
    return TRUE;
  }
  if (!ctx->any_hwnd) {
    ctx->any_hwnd = hwnd;
  }
  if (IsWindowVisible(hwnd)) {
    ctx->visible_hwnd = hwnd;
    return FALSE;
  }
  return TRUE;
}

HWND FindAnnouncementWindow() {
  HWND hwnd = GetActiveWindow();
  if (IsOwnedByCurrentProcess(hwnd)) {
    return hwnd;
  }
  hwnd = GetForegroundWindow();
  if (IsOwnedByCurrentProcess(hwnd)) {
    return hwnd;
  }
  FindProcessWindowContext ctx;
  ctx.process_id = GetCurrentProcessId();
  EnumWindows(FindProcessWindowProc, reinterpret_cast<LPARAM>(&ctx));
  return ctx.visible_hwnd ? ctx.visible_hwnd : ctx.any_hwnd;
}

std::wstring Utf8ToWide(const std::string& utf8) {
  if (utf8.empty()) {
    return {};
  }
  int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                                nullptr, 0);
  if (len <= 0) {
    return {};
  }
  std::wstring wide(static_cast<size_t>(len), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(),
                      len);
  return wide;
}

}  // namespace

class AccessibilityManager::Impl {
 public:
  explicit Impl(AccessibilityManager* owner) : owner_(owner) {}

  ~Impl() { Stop(); }

  void Start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_.load()) {
      return;
    }
    stop_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stop_event_) {
      return;
    }
    running_.store(true);
    last_snapshot_ = ReadWindowsDisplayPreferences();
    watcher_thread_ = std::thread([this]() { WatchLoop(); });
  }

  void Stop() {
    std::thread to_join;
    HANDLE stop_handle = nullptr;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!running_.load()) {
        return;
      }
      running_.store(false);
      stop_handle = stop_event_;
      if (stop_handle) {
        SetEvent(stop_handle);
      }
      to_join = std::move(watcher_thread_);
    }
    if (to_join.joinable()) {
      to_join.join();
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (stop_event_) {
      CloseHandle(stop_event_);
      stop_event_ = nullptr;
    }
  }

 private:
  void WatchLoop() {
    static const wchar_t* kWatchedKeys[] = {
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"Software\\Microsoft\\Accessibility",
        L"Control Panel\\Accessibility\\HighContrast",
        L"Control Panel\\Desktop",
    };

    std::vector<HKEY> keys;
    std::vector<HANDLE> key_events;
    for (const wchar_t* path : kWatchedKeys) {
      HKEY key = nullptr;
      if (RegOpenKeyExW(HKEY_CURRENT_USER, path, 0, KEY_NOTIFY, &key) == ERROR_SUCCESS) {
        HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (ev) {
          keys.push_back(key);
          key_events.push_back(ev);
        } else {
          RegCloseKey(key);
        }
      }
    }

    auto arm_all = [&]() {
      for (size_t i = 0; i < keys.size(); ++i) {
        RegNotifyChangeKeyValue(keys[i], FALSE, REG_NOTIFY_CHANGE_LAST_SET, key_events[i],
                                TRUE);
      }
    };
    arm_all();

    std::vector<HANDLE> wait_handles;
    wait_handles.push_back(stop_event_);
    for (HANDLE ev : key_events) {
      wait_handles.push_back(ev);
    }

    while (running_.load()) {
      DWORD wait_result =
          WaitForMultipleObjects(static_cast<DWORD>(wait_handles.size()),
                                 wait_handles.data(), FALSE, INFINITE);
      if (wait_result == WAIT_OBJECT_0 || !running_.load()) {
        break;
      }
      if (wait_result > WAIT_OBJECT_0 &&
          wait_result < WAIT_OBJECT_0 + wait_handles.size()) {
        size_t idx = static_cast<size_t>(wait_result - WAIT_OBJECT_0 - 1);
        RegNotifyChangeKeyValue(keys[idx], FALSE, REG_NOTIFY_CHANGE_LAST_SET,
                                key_events[idx], TRUE);

        AccessibilityDisplayPreferences current = ReadWindowsDisplayPreferences();
        bool changed = false;
        {
          std::lock_guard<std::mutex> lock(mutex_);
          if (!PreferencesEqual(current, last_snapshot_)) {
            last_snapshot_ = current;
            changed = true;
          }
        }
        if (changed) {
          owner_->EmitAsync<AccessibilityDisplayPreferencesChangedEvent>(current);
        }
      } else {
        break;
      }
    }

    for (HANDLE ev : key_events) {
      CloseHandle(ev);
    }
    for (HKEY key : keys) {
      RegCloseKey(key);
    }
  }

  AccessibilityManager* owner_;
  std::mutex mutex_;
  std::atomic<bool> running_{false};
  HANDLE stop_event_ = nullptr;
  std::thread watcher_thread_;
  AccessibilityDisplayPreferences last_snapshot_;
};

AccessibilityManager::AccessibilityManager()
    : pimpl_(std::make_unique<Impl>(this)), enabled_(false) {}

AccessibilityManager::~AccessibilityManager() {
  ShutdownEmitter();
}
void AccessibilityManager::Enable() {
  // On Windows, accessibility features are typically enabled through system
  // settings This is a placeholder implementation that doesn't perform actual
  // enabling In a real implementation, you might need to:
  // - Check if accessibility APIs are available
  // - Request appropriate permissions if needed
  // - Enable specific accessibility features
}

bool AccessibilityManager::IsEnabled() {
  // On Windows, you can check various accessibility settings
  // This is a basic implementation that always returns true
  // In a real implementation, you might check:
  // - SystemParametersInfo with accessibility parameters
  // - Registry settings for accessibility features
  // - UI Automation availability
  return true;
}

bool AccessibilityManager::IsDisplayPreferencesSupported() {
  return true;
}

AccessibilityDisplayPreferences AccessibilityManager::GetDisplayPreferences() const {
  return ReadWindowsDisplayPreferences();
}

void AccessibilityManager::StartEventListening() {
  pimpl_->Start();
}

void AccessibilityManager::StopEventListening() {
  pimpl_->Stop();
}

bool AccessibilityManager::IsAnnouncementSupported() {
  const auto& api = GetUiaNotificationApi();
  return api.host_provider_from_hwnd != nullptr &&
         api.raise_notification_event != nullptr;
}

bool AccessibilityManager::Announce(const std::string& message,
                                    AccessibilityAnnouncementPriority priority) {
  if (message.empty()) {
    return false;
  }
  const auto& api = GetUiaNotificationApi();
  if (!api.host_provider_from_hwnd || !api.raise_notification_event) {
    return false;
  }

  HWND hwnd = FindAnnouncementWindow();
  if (!hwnd) {
    return false;
  }

  std::wstring wide_message = Utf8ToWide(message);
  if (wide_message.empty()) {
    return false;
  }

  IRawElementProviderSimple* provider = nullptr;
  HRESULT hr = api.host_provider_from_hwnd(hwnd, &provider);
  if (FAILED(hr) || !provider) {
    return false;
  }

  BSTR display_string =
      SysAllocStringLen(wide_message.data(), static_cast<UINT>(wide_message.size()));
  BSTR activity_id = SysAllocString(L"nativeapi.accessibility.announcement");
  if (!display_string || !activity_id) {
    if (display_string) {
      SysFreeString(display_string);
    }
    if (activity_id) {
      SysFreeString(activity_id);
    }
    provider->Release();
    return false;
  }

  // NotificationKind_Other = 4.
  // NotificationProcessing_All = 2, NotificationProcessing_ImportantMostRecent = 1.
  constexpr int kNotificationKindOther = 4;
  const int processing = priority == AccessibilityAnnouncementPriority::High ? 1 : 2;
  hr = api.raise_notification_event(provider, kNotificationKindOther, processing,
                                    display_string, activity_id);

  SysFreeString(display_string);
  SysFreeString(activity_id);
  provider->Release();
  return SUCCEEDED(hr);
}

}  // namespace nativeapi
