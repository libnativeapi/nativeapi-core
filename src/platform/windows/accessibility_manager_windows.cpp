#include <windows.h>
#include <oleauto.h>
#include <uiautomationcore.h>

#include <string>

#include "../../accessibility_manager.h"

namespace nativeapi {

namespace {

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
