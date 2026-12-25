// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common_c.h"

#if _WIN32
#define FFI_PLUGIN_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#define FFI_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define FFI_PLUGIN_EXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  NATIVE_PERMISSION_UNKNOWN = 0,
  NATIVE_PERMISSION_CAMERA = 1,
  NATIVE_PERMISSION_MICROPHONE = 2,
  NATIVE_PERMISSION_PHOTOS_READ = 3,
  NATIVE_PERMISSION_PHOTOS_ADD = 4,
  NATIVE_PERMISSION_AUDIO_MEDIA_READ = 5,
  NATIVE_PERMISSION_LOCATION_WHEN_IN_USE = 6,
  NATIVE_PERMISSION_LOCATION_ALWAYS = 7,
  NATIVE_PERMISSION_LOCATION_COARSE = 8,
  NATIVE_PERMISSION_NOTIFICATIONS = 9,
  NATIVE_PERMISSION_BLUETOOTH = 10,
  NATIVE_PERMISSION_CONTACTS = 11,
  NATIVE_PERMISSION_CALENDAR = 12,
  NATIVE_PERMISSION_REMINDERS = 13,
  NATIVE_PERMISSION_SENSORS = 14,
  NATIVE_PERMISSION_PASTEBOARD_READ = 15,
} native_permission_t;

typedef struct { native_permission_t* values; long count; } native_permission_list_t;
typedef enum {
  NATIVE_PERMISSION_STATUS_NOT_DETERMINED = 0,
  NATIVE_PERMISSION_STATUS_GRANTED = 1,
  NATIVE_PERMISSION_STATUS_LIMITED = 2,
  NATIVE_PERMISSION_STATUS_DENIED = 3,
  NATIVE_PERMISSION_STATUS_PERMANENTLY_DENIED = 4,
  NATIVE_PERMISSION_STATUS_RESTRICTED = 5,
} native_permission_status_t;

typedef struct { native_permission_status_t* values; long count; } native_permission_status_list_t;
typedef struct native_permission_result_t native_permission_result_t;
/// Opaque PermissionBatchResult handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_PERMISSION_BATCH_RESULT rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_permission_batch_result_t;

/// Never refers to a live PermissionBatchResult.
#define NATIVE_INVALID_PERMISSION_BATCH_RESULT ((native_permission_batch_result_t)0)

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_permission_manager_request_callback_t)(const native_permission_result_t* arg0, native_event_delivery_t delivery, void* user_data);

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_permission_manager_request_multiple_callback_t)(native_permission_batch_result_t arg0, native_event_delivery_t delivery, void* user_data);

typedef void (*native_permission_manager_open_app_settings_async_callback_t)(bool arg0, void* user_data);

typedef struct {
  native_permission_t permission;
} native_permission_request_item_t;

struct native_permission_result_t {
  native_permission_t permission;
  native_permission_status_t status;
  char* error_message;
};

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_permission_request_item_free(native_permission_request_item_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_permission_result_free(native_permission_result_t* value);

/// Frees the array owned by @p list.
FFI_PLUGIN_EXPORT
void native_permission_list_free(native_permission_list_t* list);

/// Frees the array owned by @p list.
FFI_PLUGIN_EXPORT
void native_permission_status_list_free(native_permission_status_list_t* list);

FFI_PLUGIN_EXPORT
native_permission_list_t native_permission_batch_result_get_permissions(native_permission_batch_result_t permission_batch_result);

FFI_PLUGIN_EXPORT
native_permission_status_list_t native_permission_batch_result_get_statuses(native_permission_batch_result_t permission_batch_result);

FFI_PLUGIN_EXPORT
native_permission_status_t native_permission_batch_result_get_status_for(native_permission_batch_result_t permission_batch_result, native_permission_t permission);

FFI_PLUGIN_EXPORT
bool native_permission_batch_result_is_all_granted(native_permission_batch_result_t permission_batch_result);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_permission_batch_result_get_error_message(native_permission_batch_result_t permission_batch_result);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_permission_batch_result_free(native_permission_batch_result_t permission_batch_result);

FFI_PLUGIN_EXPORT
bool native_permission_manager_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_permission_manager_is_permission_supported(native_permission_t permission);

FFI_PLUGIN_EXPORT
native_permission_status_t native_permission_manager_get_status(native_permission_t permission);

FFI_PLUGIN_EXPORT
bool native_permission_manager_is_rationale_recommended(native_permission_t permission);

FFI_PLUGIN_EXPORT
void native_permission_manager_request(native_permission_t permission, native_permission_manager_request_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_permission_manager_request_multiple(const native_permission_request_item_t* items, size_t items_count, native_permission_manager_request_multiple_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_permission_manager_open_app_settings_async(native_permission_manager_open_app_settings_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../permission_manager.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

#include <cstdlib>
#include <stdexcept>
#include "../foundation/handle_table.h"
inline native_permission_t to_c_permission(nativeapi::Permission value);
inline nativeapi::Permission to_cpp_permission(native_permission_t value);
inline native_permission_status_t to_c_permission_status(nativeapi::PermissionStatus value);
inline nativeapi::PermissionStatus to_cpp_permission_status(native_permission_status_t value);
inline native_permission_request_item_t to_c_permission_request_item(const nativeapi::PermissionRequestItem& value);
inline nativeapi::PermissionRequestItem to_cpp_permission_request_item(const native_permission_request_item_t& value);
inline native_permission_result_t to_c_permission_result(const nativeapi::PermissionResult& value);
inline nativeapi::PermissionResult to_cpp_permission_result(const native_permission_result_t& value);

inline native_permission_t to_c_permission(nativeapi::Permission value) {
  switch (value) {
    case nativeapi::Permission::Unknown:
      return NATIVE_PERMISSION_UNKNOWN;
    case nativeapi::Permission::Camera:
      return NATIVE_PERMISSION_CAMERA;
    case nativeapi::Permission::Microphone:
      return NATIVE_PERMISSION_MICROPHONE;
    case nativeapi::Permission::PhotosRead:
      return NATIVE_PERMISSION_PHOTOS_READ;
    case nativeapi::Permission::PhotosAdd:
      return NATIVE_PERMISSION_PHOTOS_ADD;
    case nativeapi::Permission::AudioMediaRead:
      return NATIVE_PERMISSION_AUDIO_MEDIA_READ;
    case nativeapi::Permission::LocationWhenInUse:
      return NATIVE_PERMISSION_LOCATION_WHEN_IN_USE;
    case nativeapi::Permission::LocationAlways:
      return NATIVE_PERMISSION_LOCATION_ALWAYS;
    case nativeapi::Permission::LocationCoarse:
      return NATIVE_PERMISSION_LOCATION_COARSE;
    case nativeapi::Permission::Notifications:
      return NATIVE_PERMISSION_NOTIFICATIONS;
    case nativeapi::Permission::Bluetooth:
      return NATIVE_PERMISSION_BLUETOOTH;
    case nativeapi::Permission::Contacts:
      return NATIVE_PERMISSION_CONTACTS;
    case nativeapi::Permission::Calendar:
      return NATIVE_PERMISSION_CALENDAR;
    case nativeapi::Permission::Reminders:
      return NATIVE_PERMISSION_REMINDERS;
    case nativeapi::Permission::Sensors:
      return NATIVE_PERMISSION_SENSORS;
    case nativeapi::Permission::PasteboardRead:
      return NATIVE_PERMISSION_PASTEBOARD_READ;
    default:
      return NATIVE_PERMISSION_UNKNOWN;
  }
}

inline nativeapi::Permission to_cpp_permission(native_permission_t value) {
  switch (value) {
    case NATIVE_PERMISSION_UNKNOWN:
      return nativeapi::Permission::Unknown;
    case NATIVE_PERMISSION_CAMERA:
      return nativeapi::Permission::Camera;
    case NATIVE_PERMISSION_MICROPHONE:
      return nativeapi::Permission::Microphone;
    case NATIVE_PERMISSION_PHOTOS_READ:
      return nativeapi::Permission::PhotosRead;
    case NATIVE_PERMISSION_PHOTOS_ADD:
      return nativeapi::Permission::PhotosAdd;
    case NATIVE_PERMISSION_AUDIO_MEDIA_READ:
      return nativeapi::Permission::AudioMediaRead;
    case NATIVE_PERMISSION_LOCATION_WHEN_IN_USE:
      return nativeapi::Permission::LocationWhenInUse;
    case NATIVE_PERMISSION_LOCATION_ALWAYS:
      return nativeapi::Permission::LocationAlways;
    case NATIVE_PERMISSION_LOCATION_COARSE:
      return nativeapi::Permission::LocationCoarse;
    case NATIVE_PERMISSION_NOTIFICATIONS:
      return nativeapi::Permission::Notifications;
    case NATIVE_PERMISSION_BLUETOOTH:
      return nativeapi::Permission::Bluetooth;
    case NATIVE_PERMISSION_CONTACTS:
      return nativeapi::Permission::Contacts;
    case NATIVE_PERMISSION_CALENDAR:
      return nativeapi::Permission::Calendar;
    case NATIVE_PERMISSION_REMINDERS:
      return nativeapi::Permission::Reminders;
    case NATIVE_PERMISSION_SENSORS:
      return nativeapi::Permission::Sensors;
    case NATIVE_PERMISSION_PASTEBOARD_READ:
      return nativeapi::Permission::PasteboardRead;
    default:
      return static_cast<nativeapi::Permission>(value);
  }
}

inline native_permission_status_t to_c_permission_status(nativeapi::PermissionStatus value) {
  switch (value) {
    case nativeapi::PermissionStatus::NotDetermined:
      return NATIVE_PERMISSION_STATUS_NOT_DETERMINED;
    case nativeapi::PermissionStatus::Granted:
      return NATIVE_PERMISSION_STATUS_GRANTED;
    case nativeapi::PermissionStatus::Limited:
      return NATIVE_PERMISSION_STATUS_LIMITED;
    case nativeapi::PermissionStatus::Denied:
      return NATIVE_PERMISSION_STATUS_DENIED;
    case nativeapi::PermissionStatus::PermanentlyDenied:
      return NATIVE_PERMISSION_STATUS_PERMANENTLY_DENIED;
    case nativeapi::PermissionStatus::Restricted:
      return NATIVE_PERMISSION_STATUS_RESTRICTED;
    default:
      return NATIVE_PERMISSION_STATUS_NOT_DETERMINED;
  }
}

inline nativeapi::PermissionStatus to_cpp_permission_status(native_permission_status_t value) {
  switch (value) {
    case NATIVE_PERMISSION_STATUS_NOT_DETERMINED:
      return nativeapi::PermissionStatus::NotDetermined;
    case NATIVE_PERMISSION_STATUS_GRANTED:
      return nativeapi::PermissionStatus::Granted;
    case NATIVE_PERMISSION_STATUS_LIMITED:
      return nativeapi::PermissionStatus::Limited;
    case NATIVE_PERMISSION_STATUS_DENIED:
      return nativeapi::PermissionStatus::Denied;
    case NATIVE_PERMISSION_STATUS_PERMANENTLY_DENIED:
      return nativeapi::PermissionStatus::PermanentlyDenied;
    case NATIVE_PERMISSION_STATUS_RESTRICTED:
      return nativeapi::PermissionStatus::Restricted;
    default:
      return static_cast<nativeapi::PermissionStatus>(value);
  }
}

inline native_permission_list_t to_c_Permission_list(const std::vector<nativeapi::Permission>& value) {
  native_permission_list_t result{};
  if (!value.empty()) {
    result.values = static_cast<native_permission_t*>(std::calloc(value.size(), sizeof(native_permission_t)));
    if (!result.values) return result;
    result.count = static_cast<long>(value.size());
    for (size_t i = 0; i < value.size(); ++i) result.values[i] = to_c_permission(value[i]);
  }
  return result;
}
inline native_permission_status_list_t to_c_PermissionStatus_list(const std::vector<nativeapi::PermissionStatus>& value) {
  native_permission_status_list_t result{};
  if (!value.empty()) {
    result.values = static_cast<native_permission_status_t*>(std::calloc(value.size(), sizeof(native_permission_status_t)));
    if (!result.values) return result;
    result.count = static_cast<long>(value.size());
    for (size_t i = 0; i < value.size(); ++i) result.values[i] = to_c_permission_status(value[i]);
  }
  return result;
}
inline native_permission_request_item_t to_c_permission_request_item(const nativeapi::PermissionRequestItem& value) {
  native_permission_request_item_t result = {};
  result.permission = to_c_permission(value.permission);
  return result;
}

inline bool try_to_cpp_permission_request_item(const native_permission_request_item_t& value, nativeapi::PermissionRequestItem& result) {
  result = {};
  result.permission = to_cpp_permission(value.permission);
  return true;
}

inline nativeapi::PermissionRequestItem to_cpp_permission_request_item(const native_permission_request_item_t& value) {
  nativeapi::PermissionRequestItem result = {};
  (void)try_to_cpp_permission_request_item(value, result);
  return result;
}

inline native_permission_result_t to_c_permission_result(const nativeapi::PermissionResult& value) {
  native_permission_result_t result = {};
  result.permission = to_c_permission(value.permission);
  result.status = to_c_permission_status(value.status);
  result.error_message = to_c_str(value.error_message);
  return result;
}

inline bool try_to_cpp_permission_result(const native_permission_result_t& value, nativeapi::PermissionResult& result) {
  result = {};
  result.permission = to_cpp_permission(value.permission);
  result.status = to_cpp_permission_status(value.status);
  result.error_message = value.error_message ? value.error_message : "";
  return true;
}

inline nativeapi::PermissionResult to_cpp_permission_result(const native_permission_result_t& value) {
  nativeapi::PermissionResult result = {};
  (void)try_to_cpp_permission_result(value, result);
  return result;
}

#endif  // __cplusplus
