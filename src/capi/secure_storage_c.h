// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
#include "string_utils_c.h"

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
  NATIVE_SECURE_STORAGE_ACCESSIBILITY_AFTER_FIRST_UNLOCK = 0,
  NATIVE_SECURE_STORAGE_ACCESSIBILITY_WHEN_UNLOCKED = 1,
  NATIVE_SECURE_STORAGE_ACCESSIBILITY_AFTER_FIRST_UNLOCK_THIS_DEVICE_ONLY = 2,
  NATIVE_SECURE_STORAGE_ACCESSIBILITY_WHEN_UNLOCKED_THIS_DEVICE_ONLY = 3,
} native_secure_storage_accessibility_t;

typedef enum {
  NATIVE_SECURE_STORAGE_STATUS_OK = 0,
  NATIVE_SECURE_STORAGE_STATUS_NOT_FOUND = 1,
  NATIVE_SECURE_STORAGE_STATUS_ACCESS_DENIED = 2,
  NATIVE_SECURE_STORAGE_STATUS_DEVICE_LOCKED = 3,
  NATIVE_SECURE_STORAGE_STATUS_INVALID_ARGUMENT = 4,
  NATIVE_SECURE_STORAGE_STATUS_TOO_LARGE = 5,
  NATIVE_SECURE_STORAGE_STATUS_IO_ERROR = 6,
  NATIVE_SECURE_STORAGE_STATUS_UNSUPPORTED = 7,
} native_secure_storage_status_t;

typedef struct {
  native_secure_storage_status_t status;
  char* value;
} native_secure_read_result_t;

/// Opaque SecureStorage handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_SECURE_STORAGE rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_secure_storage_t;

/// Never refers to a live SecureStorage.
#define NATIVE_INVALID_SECURE_STORAGE ((native_secure_storage_t)0)

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_secure_read_result_free(native_secure_read_result_t* value);

/// Creates a SecureStorage instance; release it with native_secure_storage_free().
FFI_PLUGIN_EXPORT
native_secure_storage_t native_secure_storage_create(void);

/// Creates a SecureStorage instance; release it with native_secure_storage_free().
FFI_PLUGIN_EXPORT
native_secure_storage_t native_secure_storage_create_with_scope(const char* scope);

FFI_PLUGIN_EXPORT
bool native_secure_storage_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_secure_storage_is_available(void);

FFI_PLUGIN_EXPORT
void native_secure_storage_set_accessibility(native_secure_storage_t secure_storage, native_secure_storage_accessibility_t accessibility);

FFI_PLUGIN_EXPORT
native_secure_storage_accessibility_t native_secure_storage_get_accessibility(native_secure_storage_t secure_storage);

FFI_PLUGIN_EXPORT
void native_secure_storage_set_interaction_allowed(native_secure_storage_t secure_storage, bool is_interaction_allowed);

FFI_PLUGIN_EXPORT
bool native_secure_storage_is_interaction_allowed(native_secure_storage_t secure_storage);

FFI_PLUGIN_EXPORT
bool native_secure_storage_set(native_secure_storage_t secure_storage, const char* key, const char* value);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_secure_storage_get(native_secure_storage_t secure_storage, const char* key, const char* default_value);

FFI_PLUGIN_EXPORT
bool native_secure_storage_remove(native_secure_storage_t secure_storage, const char* key);

FFI_PLUGIN_EXPORT
bool native_secure_storage_clear(native_secure_storage_t secure_storage);

FFI_PLUGIN_EXPORT
bool native_secure_storage_contains(native_secure_storage_t secure_storage, const char* key);

FFI_PLUGIN_EXPORT
native_string_list_t native_secure_storage_get_keys(native_secure_storage_t secure_storage);

FFI_PLUGIN_EXPORT
unsigned long native_secure_storage_get_size(native_secure_storage_t secure_storage);

FFI_PLUGIN_EXPORT
native_string_map_t native_secure_storage_get_all(native_secure_storage_t secure_storage);

FFI_PLUGIN_EXPORT
native_secure_read_result_t native_secure_storage_read(native_secure_storage_t secure_storage, const char* key);

FFI_PLUGIN_EXPORT
bool native_secure_storage_write_base64(native_secure_storage_t secure_storage, const char* key, const char* base64_data);

FFI_PLUGIN_EXPORT
native_secure_read_result_t native_secure_storage_read_base64(native_secure_storage_t secure_storage, const char* key);

FFI_PLUGIN_EXPORT
native_string_list_t native_secure_storage_get_keys_with_prefix(native_secure_storage_t secure_storage, const char* prefix);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_secure_storage_get_scope(native_secure_storage_t secure_storage);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_secure_storage_free(native_secure_storage_t secure_storage);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../secure_storage.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_secure_storage_accessibility_t to_c_secure_storage_accessibility(nativeapi::SecureStorageAccessibility value);
inline nativeapi::SecureStorageAccessibility to_cpp_secure_storage_accessibility(native_secure_storage_accessibility_t value);
inline native_secure_storage_status_t to_c_secure_storage_status(nativeapi::SecureStorageStatus value);
inline nativeapi::SecureStorageStatus to_cpp_secure_storage_status(native_secure_storage_status_t value);
inline native_secure_read_result_t to_c_secure_read_result(const nativeapi::SecureReadResult& value);
inline nativeapi::SecureReadResult to_cpp_secure_read_result(const native_secure_read_result_t& value);

inline native_secure_storage_accessibility_t to_c_secure_storage_accessibility(nativeapi::SecureStorageAccessibility value) {
  switch (value) {
    case nativeapi::SecureStorageAccessibility::AfterFirstUnlock:
      return NATIVE_SECURE_STORAGE_ACCESSIBILITY_AFTER_FIRST_UNLOCK;
    case nativeapi::SecureStorageAccessibility::WhenUnlocked:
      return NATIVE_SECURE_STORAGE_ACCESSIBILITY_WHEN_UNLOCKED;
    case nativeapi::SecureStorageAccessibility::AfterFirstUnlockThisDeviceOnly:
      return NATIVE_SECURE_STORAGE_ACCESSIBILITY_AFTER_FIRST_UNLOCK_THIS_DEVICE_ONLY;
    case nativeapi::SecureStorageAccessibility::WhenUnlockedThisDeviceOnly:
      return NATIVE_SECURE_STORAGE_ACCESSIBILITY_WHEN_UNLOCKED_THIS_DEVICE_ONLY;
    default:
      return NATIVE_SECURE_STORAGE_ACCESSIBILITY_AFTER_FIRST_UNLOCK;
  }
}

inline nativeapi::SecureStorageAccessibility to_cpp_secure_storage_accessibility(native_secure_storage_accessibility_t value) {
  switch (value) {
    case NATIVE_SECURE_STORAGE_ACCESSIBILITY_AFTER_FIRST_UNLOCK:
      return nativeapi::SecureStorageAccessibility::AfterFirstUnlock;
    case NATIVE_SECURE_STORAGE_ACCESSIBILITY_WHEN_UNLOCKED:
      return nativeapi::SecureStorageAccessibility::WhenUnlocked;
    case NATIVE_SECURE_STORAGE_ACCESSIBILITY_AFTER_FIRST_UNLOCK_THIS_DEVICE_ONLY:
      return nativeapi::SecureStorageAccessibility::AfterFirstUnlockThisDeviceOnly;
    case NATIVE_SECURE_STORAGE_ACCESSIBILITY_WHEN_UNLOCKED_THIS_DEVICE_ONLY:
      return nativeapi::SecureStorageAccessibility::WhenUnlockedThisDeviceOnly;
    default:
      return static_cast<nativeapi::SecureStorageAccessibility>(value);
  }
}

inline native_secure_storage_status_t to_c_secure_storage_status(nativeapi::SecureStorageStatus value) {
  switch (value) {
    case nativeapi::SecureStorageStatus::Ok:
      return NATIVE_SECURE_STORAGE_STATUS_OK;
    case nativeapi::SecureStorageStatus::NotFound:
      return NATIVE_SECURE_STORAGE_STATUS_NOT_FOUND;
    case nativeapi::SecureStorageStatus::AccessDenied:
      return NATIVE_SECURE_STORAGE_STATUS_ACCESS_DENIED;
    case nativeapi::SecureStorageStatus::DeviceLocked:
      return NATIVE_SECURE_STORAGE_STATUS_DEVICE_LOCKED;
    case nativeapi::SecureStorageStatus::InvalidArgument:
      return NATIVE_SECURE_STORAGE_STATUS_INVALID_ARGUMENT;
    case nativeapi::SecureStorageStatus::TooLarge:
      return NATIVE_SECURE_STORAGE_STATUS_TOO_LARGE;
    case nativeapi::SecureStorageStatus::IoError:
      return NATIVE_SECURE_STORAGE_STATUS_IO_ERROR;
    case nativeapi::SecureStorageStatus::Unsupported:
      return NATIVE_SECURE_STORAGE_STATUS_UNSUPPORTED;
    default:
      return NATIVE_SECURE_STORAGE_STATUS_OK;
  }
}

inline nativeapi::SecureStorageStatus to_cpp_secure_storage_status(native_secure_storage_status_t value) {
  switch (value) {
    case NATIVE_SECURE_STORAGE_STATUS_OK:
      return nativeapi::SecureStorageStatus::Ok;
    case NATIVE_SECURE_STORAGE_STATUS_NOT_FOUND:
      return nativeapi::SecureStorageStatus::NotFound;
    case NATIVE_SECURE_STORAGE_STATUS_ACCESS_DENIED:
      return nativeapi::SecureStorageStatus::AccessDenied;
    case NATIVE_SECURE_STORAGE_STATUS_DEVICE_LOCKED:
      return nativeapi::SecureStorageStatus::DeviceLocked;
    case NATIVE_SECURE_STORAGE_STATUS_INVALID_ARGUMENT:
      return nativeapi::SecureStorageStatus::InvalidArgument;
    case NATIVE_SECURE_STORAGE_STATUS_TOO_LARGE:
      return nativeapi::SecureStorageStatus::TooLarge;
    case NATIVE_SECURE_STORAGE_STATUS_IO_ERROR:
      return nativeapi::SecureStorageStatus::IoError;
    case NATIVE_SECURE_STORAGE_STATUS_UNSUPPORTED:
      return nativeapi::SecureStorageStatus::Unsupported;
    default:
      return static_cast<nativeapi::SecureStorageStatus>(value);
  }
}

inline native_secure_read_result_t to_c_secure_read_result(const nativeapi::SecureReadResult& value) {
  native_secure_read_result_t result = {};
  result.status = to_c_secure_storage_status(value.status);
  result.value = to_c_str(value.value);
  return result;
}

inline bool try_to_cpp_secure_read_result(const native_secure_read_result_t& value, nativeapi::SecureReadResult& result) {
  result = {};
  result.status = to_cpp_secure_storage_status(value.status);
  result.value = value.value ? value.value : "";
  return true;
}

inline nativeapi::SecureReadResult to_cpp_secure_read_result(const native_secure_read_result_t& value) {
  nativeapi::SecureReadResult result = {};
  (void)try_to_cpp_secure_read_result(value, result);
  return result;
}

#endif  // __cplusplus
