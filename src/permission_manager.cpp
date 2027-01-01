#include "permission_manager.h"

#include <algorithm>
#include <utility>

#include "permission_manager_internal.h"

namespace nativeapi {

class PermissionBatchResult::Impl {
 public:
  std::vector<Permission> permissions;
  std::vector<PermissionStatus> statuses;
  std::string error_message;
};

PermissionBatchResult::PermissionBatchResult() : pimpl_(std::make_unique<Impl>()) {}

PermissionBatchResult::~PermissionBatchResult() = default;

std::vector<Permission> PermissionBatchResult::GetPermissions() const {
  return pimpl_->permissions;
}

std::vector<PermissionStatus> PermissionBatchResult::GetStatuses() const {
  return pimpl_->statuses;
}

PermissionStatus PermissionBatchResult::GetStatusFor(Permission permission) const {
  const size_t count = std::min(pimpl_->permissions.size(), pimpl_->statuses.size());
  for (size_t i = 0; i < count; ++i) {
    if (pimpl_->permissions[i] == permission) {
      return pimpl_->statuses[i];
    }
  }
  return PermissionStatus::NotDetermined;
}

bool PermissionBatchResult::IsAllGranted() const {
  if (!pimpl_->error_message.empty()) {
    return false;
  }
  if (pimpl_->permissions.size() != pimpl_->statuses.size()) {
    return false;
  }
  for (PermissionStatus status : pimpl_->statuses) {
    if (status != PermissionStatus::Granted) {
      return false;
    }
  }
  return true;
}

std::string PermissionBatchResult::GetErrorMessage() const {
  return pimpl_->error_message;
}

namespace detail {

std::shared_ptr<PermissionBatchResult> PermissionBatchAccess::Create(
    std::vector<Permission> permissions,
    std::vector<PermissionStatus> statuses,
    std::string error_message) {
  std::shared_ptr<PermissionBatchResult> batch(new PermissionBatchResult());
  if (statuses.size() < permissions.size()) {
    statuses.resize(permissions.size(), PermissionStatus::NotDetermined);
  } else if (statuses.size() > permissions.size()) {
    statuses.resize(permissions.size());
  }
  batch->pimpl_->permissions = std::move(permissions);
  batch->pimpl_->statuses = std::move(statuses);
  batch->pimpl_->error_message = std::move(error_message);
  return batch;
}

std::shared_ptr<PermissionBatchResult> BuildBatchResultFromItems(
    const std::vector<PermissionRequestItem>& items,
    const std::function<PermissionStatus(Permission)>& lookup,
    std::string error_message) {
  std::vector<Permission> permissions;
  std::vector<PermissionStatus> statuses;
  permissions.reserve(items.size());
  statuses.reserve(items.size());
  for (const auto& item : items) {
    permissions.push_back(item.permission);
    statuses.push_back(lookup ? lookup(item.permission) : PermissionStatus::NotDetermined);
  }
  return PermissionBatchAccess::Create(std::move(permissions), std::move(statuses),
                                       std::move(error_message));
}

AndroidPermissionSpec MapAndroidPermission(Permission permission, int sdk_int) {
  AndroidPermissionSpec spec;
  switch (permission) {
    case Permission::Camera:
      spec.permissions = {"android.permission.CAMERA"};
      break;
    case Permission::Microphone:
      spec.permissions = {"android.permission.RECORD_AUDIO"};
      break;
    case Permission::PhotosRead:
      if (sdk_int >= 33) {
        spec.permissions = {
            "android.permission.READ_MEDIA_IMAGES",
            "android.permission.READ_MEDIA_VIDEO",
        };
        if (sdk_int >= 34) {
          spec.limited_permission = "android.permission.READ_MEDIA_VISUAL_USER_SELECTED";
        }
      } else {
        spec.permissions = {"android.permission.READ_EXTERNAL_STORAGE"};
      }
      break;
    case Permission::PhotosAdd:
      if (sdk_int >= 29) {
        spec.implicitly_granted = true;
      } else {
        spec.permissions = {"android.permission.WRITE_EXTERNAL_STORAGE"};
      }
      break;
    case Permission::AudioMediaRead:
      if (sdk_int >= 33) {
        spec.permissions = {"android.permission.READ_MEDIA_AUDIO"};
      } else {
        spec.permissions = {"android.permission.READ_EXTERNAL_STORAGE"};
      }
      break;
    case Permission::LocationWhenInUse:
      spec.permissions = {
          "android.permission.ACCESS_FINE_LOCATION",
          "android.permission.ACCESS_COARSE_LOCATION",
      };
      spec.limited_permission = "android.permission.ACCESS_COARSE_LOCATION";
      break;
    case Permission::LocationAlways:
      if (sdk_int >= 29) {
        spec.permissions = {"android.permission.ACCESS_BACKGROUND_LOCATION"};
        spec.requires_foreground_location_first = (sdk_int >= 30);
      } else {
        spec.permissions = {
            "android.permission.ACCESS_FINE_LOCATION",
            "android.permission.ACCESS_COARSE_LOCATION",
        };
        spec.limited_permission = "android.permission.ACCESS_COARSE_LOCATION";
      }
      break;
    case Permission::LocationCoarse:
      spec.permissions = {"android.permission.ACCESS_COARSE_LOCATION"};
      break;
    case Permission::Notifications:
      if (sdk_int >= 33) {
        spec.permissions = {"android.permission.POST_NOTIFICATIONS"};
      } else {
        spec.use_notification_manager_check = true;
      }
      break;
    case Permission::Bluetooth:
      if (sdk_int >= 31) {
        spec.permissions = {
            "android.permission.BLUETOOTH_SCAN",
            "android.permission.BLUETOOTH_CONNECT",
        };
      } else {
        spec.permissions = {"android.permission.BLUETOOTH"};
        spec.implicitly_granted = true;
      }
      break;
    case Permission::Contacts:
      spec.permissions = {"android.permission.READ_CONTACTS"};
      break;
    case Permission::Calendar:
      spec.permissions = {
          "android.permission.READ_CALENDAR",
          "android.permission.WRITE_CALENDAR",
      };
      break;
    case Permission::Sensors:
      if (sdk_int >= 29) {
        spec.permissions = {
            "android.permission.BODY_SENSORS",
            "android.permission.ACTIVITY_RECOGNITION",
        };
      } else {
        spec.permissions = {"android.permission.BODY_SENSORS"};
      }
      break;
    case Permission::Reminders:
    case Permission::PasteboardRead:
    case Permission::Unknown:
      break;
  }
  return spec;
}

bool IsAndroidSpecDeclaredInManifest(
    const AndroidPermissionSpec& spec,
    const std::unordered_set<std::string>& declared_permissions,
    bool manifest_available) {
  if (spec.permissions.empty()) {
    return true;
  }
  if (!manifest_available) {
    return true;
  }
  // Treat as declared if at least one of the mapped permissions is declared in
  // AndroidManifest.xml (e.g. an app may declare READ_MEDIA_IMAGES without
  // video, or ACTIVITY_RECOGNITION without BODY_SENSORS).
  for (const auto& p : spec.permissions) {
    if (declared_permissions.find(p) != declared_permissions.end()) {
      return true;
    }
  }
  if (!spec.limited_permission.empty() &&
      declared_permissions.find(spec.limited_permission) != declared_permissions.end()) {
    return true;
  }
  return false;
}

std::vector<std::string> FilterDeclaredAndroidPermissions(
    const std::vector<std::string>& permissions,
    const std::unordered_set<std::string>& declared_permissions,
    bool manifest_available) {
  if (!manifest_available) {
    return permissions;
  }
  std::vector<std::string> filtered;
  filtered.reserve(permissions.size());
  for (const auto& p : permissions) {
    if (declared_permissions.find(p) != declared_permissions.end()) {
      filtered.push_back(p);
    }
  }
  return filtered;
}

PermissionStatus ResolveAndroidPermissionStatus(bool all_granted,
                                                bool limited_granted,
                                                bool any_rationale,
                                                bool any_previously_requested,
                                                bool manifest_declared) {
  if (all_granted) {
    return PermissionStatus::Granted;
  }
  if (limited_granted) {
    return PermissionStatus::Limited;
  }
  if (!manifest_declared) {
    return PermissionStatus::Restricted;
  }
  if (any_rationale) {
    return PermissionStatus::Denied;
  }
  if (any_previously_requested) {
    return PermissionStatus::PermanentlyDenied;
  }
  return PermissionStatus::NotDetermined;
}

OhosPermissionSpec MapOhosPermission(Permission permission) {
  OhosPermissionSpec spec;
  switch (permission) {
    case Permission::Camera:
      spec.permissions = {"ohos.permission.CAMERA"};
      break;
    case Permission::Microphone:
      spec.permissions = {"ohos.permission.MICROPHONE"};
      break;
    case Permission::PhotosRead:
      spec.permissions = {"ohos.permission.READ_IMAGEVIDEO"};
      break;
    case Permission::PhotosAdd:
      spec.permissions = {"ohos.permission.WRITE_IMAGEVIDEO"};
      break;
    case Permission::AudioMediaRead:
      spec.permissions = {"ohos.permission.READ_AUDIO"};
      break;
    case Permission::LocationWhenInUse:
      spec.permissions = {
          "ohos.permission.LOCATION",
          "ohos.permission.APPROXIMATELY_LOCATION",
      };
      break;
    case Permission::LocationAlways:
      spec.permissions = {"ohos.permission.LOCATION_IN_BACKGROUND"};
      break;
    case Permission::LocationCoarse:
      spec.permissions = {"ohos.permission.APPROXIMATELY_LOCATION"};
      break;
    case Permission::Notifications:
      spec.use_notification_kit = true;
      break;
    case Permission::Bluetooth:
      spec.permissions = {"ohos.permission.ACCESS_BLUETOOTH"};
      break;
    case Permission::Contacts:
      spec.permissions = {"ohos.permission.READ_CONTACTS"};
      break;
    case Permission::Calendar:
      spec.permissions = {
          "ohos.permission.READ_CALENDAR",
          "ohos.permission.WRITE_CALENDAR",
      };
      break;
    case Permission::Sensors:
      spec.permissions = {"ohos.permission.ACTIVITY_MOTION"};
      break;
    case Permission::PasteboardRead:
      spec.permissions = {"ohos.permission.READ_PASTEBOARD"};
      break;
    case Permission::Reminders:
    case Permission::Unknown:
      break;
  }
  return spec;
}

PermissionStatus ResolveOhosRequestStatus(const std::vector<int32_t>& auth_results,
                                          const std::vector<bool>& dialog_shown_results,
                                          bool has_dialog_shown) {
  if (auth_results.empty()) {
    return PermissionStatus::Restricted;
  }
  bool all_granted = true;
  bool any_invalid = false;
  bool any_permanently_denied = false;

  for (size_t i = 0; i < auth_results.size(); ++i) {
    const int32_t code = auth_results[i];
    if (code == 0) {
      continue;
    }
    all_granted = false;
    if (code == 2) {
      // OHOS PERMISSION_INVALID (undeclared in module.json5 or restricted ACL).
      any_invalid = true;
    } else if (has_dialog_shown && i < dialog_shown_results.size() && !dialog_shown_results[i]) {
      any_permanently_denied = true;
    }
  }

  if (all_granted) {
    return PermissionStatus::Granted;
  }
  if (any_invalid) {
    return PermissionStatus::Restricted;
  }
  if (any_permanently_denied) {
    return PermissionStatus::PermanentlyDenied;
  }
  return PermissionStatus::Denied;
}

std::vector<std::vector<std::string>> RequiredAppleUsageDescriptionKeys(Permission permission,
                                                                        bool is_ios) {
  switch (permission) {
    case Permission::Camera:
      return {{"NSCameraUsageDescription"}};
    case Permission::Microphone:
      return {{"NSMicrophoneUsageDescription"}};
    case Permission::PhotosRead:
      return {{"NSPhotoLibraryUsageDescription"}};
    case Permission::PhotosAdd:
      return {{"NSPhotoLibraryAddUsageDescription", "NSPhotoLibraryUsageDescription"}};
    case Permission::LocationWhenInUse:
    case Permission::LocationCoarse:
      if (is_ios) {
        return {{"NSLocationWhenInUseUsageDescription"}};
      }
      return {{"NSLocationUsageDescription", "NSLocationWhenInUseUsageDescription"}};
    case Permission::LocationAlways:
      if (is_ios) {
        return {
            {"NSLocationWhenInUseUsageDescription"},
            {"NSLocationAlwaysAndWhenInUseUsageDescription"},
        };
      }
      return {{"NSLocationUsageDescription", "NSLocationAlwaysAndWhenInUseUsageDescription"}};
    case Permission::Bluetooth:
      return {{"NSBluetoothAlwaysUsageDescription", "NSBluetoothPeripheralUsageDescription"}};
    case Permission::Contacts:
      return {{"NSContactsUsageDescription"}};
    case Permission::Calendar:
      return {{"NSCalendarsFullAccessUsageDescription", "NSCalendarsUsageDescription"}};
    case Permission::Reminders:
      return {{"NSRemindersFullAccessUsageDescription", "NSRemindersUsageDescription"}};
    case Permission::Sensors:
      if (is_ios) {
        return {{"NSMotionUsageDescription"}};
      }
      return {};
    case Permission::Notifications:
    case Permission::AudioMediaRead:
    case Permission::PasteboardRead:
    case Permission::Unknown:
      return {};
  }
  return {};
}

}  // namespace detail
}  // namespace nativeapi
