#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#define _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#endif

// clang-format off
#include <windows.h>
#include <shellapi.h>
#include <combaseapi.h>
#include <roapi.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Security.Authorization.AppCapabilityAccess.h>
// clang-format on

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "../../foundation/log.h"
#include "../../permission_manager.h"
#include "../../permission_manager_internal.h"

namespace nativeapi {
namespace {

using winrt::Windows::Foundation::Metadata::ApiInformation;
using winrt::Windows::Security::Authorization::AppCapabilityAccess::AppCapability;
using winrt::Windows::Security::Authorization::AppCapabilityAccess::AppCapabilityAccessStatus;

struct WinRtApartment {
  HRESULT result;
  explicit WinRtApartment(RO_INIT_TYPE type = RO_INIT_MULTITHREADED) : result(E_FAIL) {
    static std::once_flag mta_once;
    static CO_MTA_USAGE_COOKIE mta_cookie = nullptr;
    std::call_once(mta_once, [] { (void)CoIncrementMTAUsage(&mta_cookie); });
    result = RoInitialize(type);
  }
  ~WinRtApartment() {
    if (SUCCEEDED(result)) {
      RoUninitialize();
    }
  }
};

const wchar_t* WinRtCapabilityName(Permission permission) {
  switch (permission) {
    case Permission::Camera:
      return L"webcam";
    case Permission::Microphone:
      return L"microphone";
    case Permission::LocationWhenInUse:
    case Permission::LocationAlways:
    case Permission::LocationCoarse:
      return L"location";
    default:
      return nullptr;
  }
}

bool IsDesktopUnrestrictedPermission(Permission permission) {
  switch (permission) {
    case Permission::PhotosRead:
    case Permission::PhotosAdd:
    case Permission::AudioMediaRead:
    case Permission::Notifications:
    case Permission::Bluetooth:
    case Permission::Contacts:
    case Permission::Calendar:
    case Permission::PasteboardRead:
      return true;
    default:
      return false;
  }
}

PermissionStatus MapWinRtCapabilityStatus(AppCapabilityAccessStatus status) {
  switch (status) {
    case AppCapabilityAccessStatus::Allowed:
      return PermissionStatus::Granted;
    case AppCapabilityAccessStatus::UserPromptRequired:
      return PermissionStatus::NotDetermined;
    case AppCapabilityAccessStatus::DeniedByUser:
      return PermissionStatus::PermanentlyDenied;
    case AppCapabilityAccessStatus::DeniedBySystem:
    case AppCapabilityAccessStatus::NotDeclaredByApp:
      return PermissionStatus::Restricted;
  }
  return PermissionStatus::NotDetermined;
}

PermissionStatus CheckWindowsCapability(const wchar_t* capability_name) {
  try {
    WinRtApartment apartment;
    if (!ApiInformation::IsTypePresent(
            L"Windows.Security.Authorization.AppCapabilityAccess.AppCapability")) {
      return PermissionStatus::Granted;
    }
    auto capability = AppCapability::Create(capability_name);
    if (!capability) {
      return PermissionStatus::NotDetermined;
    }
    return MapWinRtCapabilityStatus(capability.CheckAccess());
  } catch (const winrt::hresult_error& e) {
    NATIVEAPI_LOG_WARN("PermissionManager",
                       "Windows AppCapability::CheckAccess failed: " << winrt::to_string(e.message()));
    return PermissionStatus::NotDetermined;
  } catch (...) {
    return PermissionStatus::NotDetermined;
  }
}

PermissionResult RequestWindowsCapabilitySync(Permission permission, const wchar_t* capability_name) {
  PermissionResult res;
  res.permission = permission;
  try {
    WinRtApartment apartment;
    if (!ApiInformation::IsTypePresent(
            L"Windows.Security.Authorization.AppCapabilityAccess.AppCapability")) {
      res.status = PermissionStatus::Granted;
      return res;
    }
    auto capability = AppCapability::Create(capability_name);
    if (!capability) {
      res.status = PermissionStatus::Restricted;
      res.error_message = "Failed to create Windows AppCapability";
      return res;
    }
    const auto status = capability.RequestAccessAsync().get();
    res.status = MapWinRtCapabilityStatus(status);
    return res;
  } catch (const winrt::hresult_error& e) {
    res.status = CheckWindowsCapability(capability_name);
    res.error_message = winrt::to_string(e.message());
    return res;
  } catch (...) {
    res.status = PermissionStatus::Restricted;
    res.error_message = "Unexpected error requesting Windows capability";
    return res;
  }
}

}  // namespace

class PermissionManager::Impl {};

PermissionManager::PermissionManager() : pimpl_(std::make_unique<Impl>()) {}

PermissionManager::~PermissionManager() = default;

PermissionManager& PermissionManager::GetInstance() {
  static PermissionManager instance;
  return instance;
}

bool PermissionManager::IsSupported() {
  return true;
}

bool PermissionManager::IsPermissionSupported(Permission permission) {
  return WinRtCapabilityName(permission) != nullptr;
}

PermissionStatus PermissionManager::GetStatus(Permission permission) const {
  if (const wchar_t* capability_name = WinRtCapabilityName(permission)) {
    return CheckWindowsCapability(capability_name);
  }
  if (IsDesktopUnrestrictedPermission(permission)) {
    return PermissionStatus::Granted;
  }
  return PermissionStatus::NotDetermined;
}

bool PermissionManager::IsRationaleRecommended(Permission /*permission*/) const {
  return false;
}

void PermissionManager::Request(Permission permission,
                                std::function<void(const PermissionResult&)> callback) {
  detail::OncePermissionCallback<PermissionResult> once(std::move(callback));

  if (const wchar_t* capability_name = WinRtCapabilityName(permission)) {
    std::thread([permission, capability_name, once]() {
      once.Complete(RequestWindowsCapabilitySync(permission, capability_name));
    }).detach();
    return;
  }

  if (IsDesktopUnrestrictedPermission(permission)) {
    once.Complete(PermissionResult{permission, PermissionStatus::Granted, {}});
    return;
  }

  once.Complete(PermissionResult{permission, PermissionStatus::NotDetermined,
                                 "Permission is not gated on Windows"});
}

void PermissionManager::RequestMultiple(
    const std::vector<PermissionRequestItem>& items,
    std::function<void(std::shared_ptr<PermissionBatchResult>)> callback) {
  detail::OncePermissionCallback<std::shared_ptr<PermissionBatchResult>> once(std::move(callback));
  if (items.empty()) {
    once.Complete(detail::PermissionBatchAccess::Create({}, {}, {}));
    return;
  }

  std::thread([items, once]() {
    std::unordered_map<int, PermissionStatus> resolved;
    std::string first_error;
    for (const auto& item : items) {
      const int key = static_cast<int>(item.permission);
      if (resolved.find(key) != resolved.end()) {
        continue;
      }
      if (const wchar_t* capability_name = WinRtCapabilityName(item.permission)) {
        auto res = RequestWindowsCapabilitySync(item.permission, capability_name);
        resolved[key] = res.status;
        if (first_error.empty() && !res.error_message.empty()) {
          first_error = std::move(res.error_message);
        }
      } else if (IsDesktopUnrestrictedPermission(item.permission)) {
        resolved[key] = PermissionStatus::Granted;
      } else {
        resolved[key] = PermissionStatus::NotDetermined;
      }
    }

    auto batch = detail::BuildBatchResultFromItems(
        items,
        [&resolved](Permission p) {
          auto it = resolved.find(static_cast<int>(p));
          return it != resolved.end() ? it->second : PermissionStatus::NotDetermined;
        },
        std::move(first_error));
    once.Complete(std::move(batch));
  }).detach();
}

void PermissionManager::OpenAppSettingsAsync(std::function<void(bool)> callback) {
  detail::OncePermissionCallback<bool> once(std::move(callback));
  std::thread([once]() {
    HINSTANCE result =
        ShellExecuteW(nullptr, L"open", L"ms-settings:privacy", nullptr, nullptr, SW_SHOWNORMAL);
    const bool opened = reinterpret_cast<intptr_t>(result) > 32;
    once.Complete(opened);
  }).detach();
}

}  // namespace nativeapi
