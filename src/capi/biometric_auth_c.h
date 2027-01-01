// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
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

typedef unsigned long long native_biometric_auth_request_id_t;

typedef enum {
  NATIVE_BIOMETRIC_TYPE_NONE = 0,
  NATIVE_BIOMETRIC_TYPE_FINGERPRINT = 1,
  NATIVE_BIOMETRIC_TYPE_FACE = 2,
  NATIVE_BIOMETRIC_TYPE_IRIS = 3,
  NATIVE_BIOMETRIC_TYPE_OPTIC = 4,
} native_biometric_type_t;

typedef struct { native_biometric_type_t* values; long count; } native_biometric_type_list_t;
typedef enum {
  NATIVE_BIOMETRIC_AVAILABILITY_UNKNOWN = 0,
  NATIVE_BIOMETRIC_AVAILABILITY_AVAILABLE = 1,
  NATIVE_BIOMETRIC_AVAILABILITY_NO_HARDWARE = 2,
  NATIVE_BIOMETRIC_AVAILABILITY_HARDWARE_UNAVAILABLE = 3,
  NATIVE_BIOMETRIC_AVAILABILITY_NOT_ENROLLED = 4,
  NATIVE_BIOMETRIC_AVAILABILITY_PASSCODE_NOT_SET = 5,
  NATIVE_BIOMETRIC_AVAILABILITY_SECURITY_UPDATE_REQUIRED = 6,
} native_biometric_availability_t;

typedef enum {
  NATIVE_BIOMETRIC_AUTH_STATUS_AUTHENTICATED = 0,
  NATIVE_BIOMETRIC_AUTH_STATUS_USER_CANCELED = 1,
  NATIVE_BIOMETRIC_AUTH_STATUS_SYSTEM_CANCELED = 2,
  NATIVE_BIOMETRIC_AUTH_STATUS_FALLBACK_REQUESTED = 3,
  NATIVE_BIOMETRIC_AUTH_STATUS_NOT_AVAILABLE = 4,
  NATIVE_BIOMETRIC_AUTH_STATUS_NOT_ENROLLED = 5,
  NATIVE_BIOMETRIC_AUTH_STATUS_PASSCODE_NOT_SET = 6,
  NATIVE_BIOMETRIC_AUTH_STATUS_LOCKOUT = 7,
  NATIVE_BIOMETRIC_AUTH_STATUS_LOCKOUT_PERMANENT = 8,
  NATIVE_BIOMETRIC_AUTH_STATUS_FAILED = 9,
} native_biometric_auth_status_t;

typedef struct native_biometric_auth_result_t native_biometric_auth_result_t;
/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_biometric_auth_authenticate_callback_t)(const native_biometric_auth_result_t* arg0, native_event_delivery_t delivery, void* user_data);

typedef struct {
  char* title;
  char* subtitle;
  char* fallback_button_title;
  bool allow_device_credential;
  bool is_confirmation_required;
} native_biometric_auth_options_t;

struct native_biometric_auth_result_t {
  native_biometric_auth_status_t status;
  bool is_authenticated;
  char* error_message;
};

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_biometric_auth_options_free(native_biometric_auth_options_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_biometric_auth_result_free(native_biometric_auth_result_t* value);

/// Frees the array owned by @p list.
FFI_PLUGIN_EXPORT
void native_biometric_type_list_free(native_biometric_type_list_t* list);

FFI_PLUGIN_EXPORT
bool native_biometric_auth_is_supported(void);

FFI_PLUGIN_EXPORT
native_biometric_availability_t native_biometric_auth_get_availability(void);

FFI_PLUGIN_EXPORT
bool native_biometric_auth_is_device_credential_available(void);

FFI_PLUGIN_EXPORT
native_biometric_type_list_t native_biometric_auth_get_available_types(void);

FFI_PLUGIN_EXPORT
native_biometric_auth_request_id_t native_biometric_auth_authenticate(const char* reason, native_biometric_auth_options_t options, native_biometric_auth_authenticate_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
bool native_biometric_auth_cancel_authentication(native_biometric_auth_request_id_t request_id);

FFI_PLUGIN_EXPORT
bool native_biometric_auth_is_authentication_pending(native_biometric_auth_request_id_t request_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../biometric_auth.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

#include <cstdlib>
#include <stdexcept>
#include "../foundation/handle_table.h"
inline native_biometric_type_t to_c_biometric_type(nativeapi::BiometricType value);
inline nativeapi::BiometricType to_cpp_biometric_type(native_biometric_type_t value);
inline native_biometric_availability_t to_c_biometric_availability(nativeapi::BiometricAvailability value);
inline nativeapi::BiometricAvailability to_cpp_biometric_availability(native_biometric_availability_t value);
inline native_biometric_auth_status_t to_c_biometric_auth_status(nativeapi::BiometricAuthStatus value);
inline nativeapi::BiometricAuthStatus to_cpp_biometric_auth_status(native_biometric_auth_status_t value);
inline native_biometric_auth_options_t to_c_biometric_auth_options(const nativeapi::BiometricAuthOptions& value);
inline nativeapi::BiometricAuthOptions to_cpp_biometric_auth_options(const native_biometric_auth_options_t& value);
inline native_biometric_auth_result_t to_c_biometric_auth_result(const nativeapi::BiometricAuthResult& value);
inline nativeapi::BiometricAuthResult to_cpp_biometric_auth_result(const native_biometric_auth_result_t& value);

inline native_biometric_type_t to_c_biometric_type(nativeapi::BiometricType value) {
  switch (value) {
    case nativeapi::BiometricType::None:
      return NATIVE_BIOMETRIC_TYPE_NONE;
    case nativeapi::BiometricType::Fingerprint:
      return NATIVE_BIOMETRIC_TYPE_FINGERPRINT;
    case nativeapi::BiometricType::Face:
      return NATIVE_BIOMETRIC_TYPE_FACE;
    case nativeapi::BiometricType::Iris:
      return NATIVE_BIOMETRIC_TYPE_IRIS;
    case nativeapi::BiometricType::Optic:
      return NATIVE_BIOMETRIC_TYPE_OPTIC;
    default:
      return NATIVE_BIOMETRIC_TYPE_NONE;
  }
}

inline nativeapi::BiometricType to_cpp_biometric_type(native_biometric_type_t value) {
  switch (value) {
    case NATIVE_BIOMETRIC_TYPE_NONE:
      return nativeapi::BiometricType::None;
    case NATIVE_BIOMETRIC_TYPE_FINGERPRINT:
      return nativeapi::BiometricType::Fingerprint;
    case NATIVE_BIOMETRIC_TYPE_FACE:
      return nativeapi::BiometricType::Face;
    case NATIVE_BIOMETRIC_TYPE_IRIS:
      return nativeapi::BiometricType::Iris;
    case NATIVE_BIOMETRIC_TYPE_OPTIC:
      return nativeapi::BiometricType::Optic;
    default:
      return static_cast<nativeapi::BiometricType>(value);
  }
}

inline native_biometric_availability_t to_c_biometric_availability(nativeapi::BiometricAvailability value) {
  switch (value) {
    case nativeapi::BiometricAvailability::Unknown:
      return NATIVE_BIOMETRIC_AVAILABILITY_UNKNOWN;
    case nativeapi::BiometricAvailability::Available:
      return NATIVE_BIOMETRIC_AVAILABILITY_AVAILABLE;
    case nativeapi::BiometricAvailability::NoHardware:
      return NATIVE_BIOMETRIC_AVAILABILITY_NO_HARDWARE;
    case nativeapi::BiometricAvailability::HardwareUnavailable:
      return NATIVE_BIOMETRIC_AVAILABILITY_HARDWARE_UNAVAILABLE;
    case nativeapi::BiometricAvailability::NotEnrolled:
      return NATIVE_BIOMETRIC_AVAILABILITY_NOT_ENROLLED;
    case nativeapi::BiometricAvailability::PasscodeNotSet:
      return NATIVE_BIOMETRIC_AVAILABILITY_PASSCODE_NOT_SET;
    case nativeapi::BiometricAvailability::SecurityUpdateRequired:
      return NATIVE_BIOMETRIC_AVAILABILITY_SECURITY_UPDATE_REQUIRED;
    default:
      return NATIVE_BIOMETRIC_AVAILABILITY_UNKNOWN;
  }
}

inline nativeapi::BiometricAvailability to_cpp_biometric_availability(native_biometric_availability_t value) {
  switch (value) {
    case NATIVE_BIOMETRIC_AVAILABILITY_UNKNOWN:
      return nativeapi::BiometricAvailability::Unknown;
    case NATIVE_BIOMETRIC_AVAILABILITY_AVAILABLE:
      return nativeapi::BiometricAvailability::Available;
    case NATIVE_BIOMETRIC_AVAILABILITY_NO_HARDWARE:
      return nativeapi::BiometricAvailability::NoHardware;
    case NATIVE_BIOMETRIC_AVAILABILITY_HARDWARE_UNAVAILABLE:
      return nativeapi::BiometricAvailability::HardwareUnavailable;
    case NATIVE_BIOMETRIC_AVAILABILITY_NOT_ENROLLED:
      return nativeapi::BiometricAvailability::NotEnrolled;
    case NATIVE_BIOMETRIC_AVAILABILITY_PASSCODE_NOT_SET:
      return nativeapi::BiometricAvailability::PasscodeNotSet;
    case NATIVE_BIOMETRIC_AVAILABILITY_SECURITY_UPDATE_REQUIRED:
      return nativeapi::BiometricAvailability::SecurityUpdateRequired;
    default:
      return static_cast<nativeapi::BiometricAvailability>(value);
  }
}

inline native_biometric_auth_status_t to_c_biometric_auth_status(nativeapi::BiometricAuthStatus value) {
  switch (value) {
    case nativeapi::BiometricAuthStatus::Authenticated:
      return NATIVE_BIOMETRIC_AUTH_STATUS_AUTHENTICATED;
    case nativeapi::BiometricAuthStatus::UserCanceled:
      return NATIVE_BIOMETRIC_AUTH_STATUS_USER_CANCELED;
    case nativeapi::BiometricAuthStatus::SystemCanceled:
      return NATIVE_BIOMETRIC_AUTH_STATUS_SYSTEM_CANCELED;
    case nativeapi::BiometricAuthStatus::FallbackRequested:
      return NATIVE_BIOMETRIC_AUTH_STATUS_FALLBACK_REQUESTED;
    case nativeapi::BiometricAuthStatus::NotAvailable:
      return NATIVE_BIOMETRIC_AUTH_STATUS_NOT_AVAILABLE;
    case nativeapi::BiometricAuthStatus::NotEnrolled:
      return NATIVE_BIOMETRIC_AUTH_STATUS_NOT_ENROLLED;
    case nativeapi::BiometricAuthStatus::PasscodeNotSet:
      return NATIVE_BIOMETRIC_AUTH_STATUS_PASSCODE_NOT_SET;
    case nativeapi::BiometricAuthStatus::Lockout:
      return NATIVE_BIOMETRIC_AUTH_STATUS_LOCKOUT;
    case nativeapi::BiometricAuthStatus::LockoutPermanent:
      return NATIVE_BIOMETRIC_AUTH_STATUS_LOCKOUT_PERMANENT;
    case nativeapi::BiometricAuthStatus::Failed:
      return NATIVE_BIOMETRIC_AUTH_STATUS_FAILED;
    default:
      return NATIVE_BIOMETRIC_AUTH_STATUS_AUTHENTICATED;
  }
}

inline nativeapi::BiometricAuthStatus to_cpp_biometric_auth_status(native_biometric_auth_status_t value) {
  switch (value) {
    case NATIVE_BIOMETRIC_AUTH_STATUS_AUTHENTICATED:
      return nativeapi::BiometricAuthStatus::Authenticated;
    case NATIVE_BIOMETRIC_AUTH_STATUS_USER_CANCELED:
      return nativeapi::BiometricAuthStatus::UserCanceled;
    case NATIVE_BIOMETRIC_AUTH_STATUS_SYSTEM_CANCELED:
      return nativeapi::BiometricAuthStatus::SystemCanceled;
    case NATIVE_BIOMETRIC_AUTH_STATUS_FALLBACK_REQUESTED:
      return nativeapi::BiometricAuthStatus::FallbackRequested;
    case NATIVE_BIOMETRIC_AUTH_STATUS_NOT_AVAILABLE:
      return nativeapi::BiometricAuthStatus::NotAvailable;
    case NATIVE_BIOMETRIC_AUTH_STATUS_NOT_ENROLLED:
      return nativeapi::BiometricAuthStatus::NotEnrolled;
    case NATIVE_BIOMETRIC_AUTH_STATUS_PASSCODE_NOT_SET:
      return nativeapi::BiometricAuthStatus::PasscodeNotSet;
    case NATIVE_BIOMETRIC_AUTH_STATUS_LOCKOUT:
      return nativeapi::BiometricAuthStatus::Lockout;
    case NATIVE_BIOMETRIC_AUTH_STATUS_LOCKOUT_PERMANENT:
      return nativeapi::BiometricAuthStatus::LockoutPermanent;
    case NATIVE_BIOMETRIC_AUTH_STATUS_FAILED:
      return nativeapi::BiometricAuthStatus::Failed;
    default:
      return static_cast<nativeapi::BiometricAuthStatus>(value);
  }
}

inline native_biometric_type_list_t to_c_BiometricType_list(const std::vector<nativeapi::BiometricType>& value) {
  native_biometric_type_list_t result{};
  if (!value.empty()) {
    result.values = static_cast<native_biometric_type_t*>(std::calloc(value.size(), sizeof(native_biometric_type_t)));
    if (!result.values) return result;
    result.count = static_cast<long>(value.size());
    for (size_t i = 0; i < value.size(); ++i) result.values[i] = to_c_biometric_type(value[i]);
  }
  return result;
}
inline native_biometric_auth_options_t to_c_biometric_auth_options(const nativeapi::BiometricAuthOptions& value) {
  native_biometric_auth_options_t result = {};
  result.title = value.title ? (value.title->empty() ? new char[1]{0} : to_c_str(*value.title)) : nullptr;
  result.subtitle = value.subtitle ? (value.subtitle->empty() ? new char[1]{0} : to_c_str(*value.subtitle)) : nullptr;
  result.fallback_button_title = value.fallback_button_title ? (value.fallback_button_title->empty() ? new char[1]{0} : to_c_str(*value.fallback_button_title)) : nullptr;
  result.allow_device_credential = value.allow_device_credential;
  result.is_confirmation_required = value.is_confirmation_required;
  return result;
}

inline bool try_to_cpp_biometric_auth_options(const native_biometric_auth_options_t& value, nativeapi::BiometricAuthOptions& result) {
  result = {};
  if (value.title) result.title = std::string(value.title);
  if (value.subtitle) result.subtitle = std::string(value.subtitle);
  if (value.fallback_button_title) result.fallback_button_title = std::string(value.fallback_button_title);
  result.allow_device_credential = value.allow_device_credential;
  result.is_confirmation_required = value.is_confirmation_required;
  return true;
}

inline nativeapi::BiometricAuthOptions to_cpp_biometric_auth_options(const native_biometric_auth_options_t& value) {
  nativeapi::BiometricAuthOptions result = {};
  (void)try_to_cpp_biometric_auth_options(value, result);
  return result;
}

inline native_biometric_auth_result_t to_c_biometric_auth_result(const nativeapi::BiometricAuthResult& value) {
  native_biometric_auth_result_t result = {};
  result.status = to_c_biometric_auth_status(value.status);
  result.is_authenticated = value.is_authenticated;
  result.error_message = to_c_str(value.error_message);
  return result;
}

inline bool try_to_cpp_biometric_auth_result(const native_biometric_auth_result_t& value, nativeapi::BiometricAuthResult& result) {
  result = {};
  result.status = to_cpp_biometric_auth_status(value.status);
  result.is_authenticated = value.is_authenticated;
  result.error_message = value.error_message ? value.error_message : "";
  return true;
}

inline nativeapi::BiometricAuthResult to_cpp_biometric_auth_result(const native_biometric_auth_result_t& value) {
  nativeapi::BiometricAuthResult result = {};
  (void)try_to_cpp_biometric_auth_result(value, result);
  return result;
}

#endif  // __cplusplus
