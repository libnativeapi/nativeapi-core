// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
typedef uint64_t native_window_t;

#include "window_c.h"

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
  NATIVE_WEB_AUTH_STATUS_COMPLETED = 0,
  NATIVE_WEB_AUTH_STATUS_USER_CANCELED = 1,
  NATIVE_WEB_AUTH_STATUS_INVALID_URL = 2,
  NATIVE_WEB_AUTH_STATUS_PRESENTATION_CONTEXT_MISSING = 3,
  NATIVE_WEB_AUTH_STATUS_SESSION_ALREADY_ACTIVE = 4,
  NATIVE_WEB_AUTH_STATUS_BROWSER_UNAVAILABLE = 5,
  NATIVE_WEB_AUTH_STATUS_FAILED = 6,
} native_web_auth_status_t;

typedef struct native_web_auth_result_t native_web_auth_result_t;
/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_web_auth_session_start_callback_t)(const native_web_auth_result_t* arg0, native_event_delivery_t delivery, void* user_data);

struct native_web_auth_result_t {
  native_web_auth_status_t status;
  char* callback_url;
  char* error_message;
};

/// Opaque WebAuthSession handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_WEB_AUTH_SESSION rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_web_auth_session_t;

/// Never refers to a live WebAuthSession.
#define NATIVE_INVALID_WEB_AUTH_SESSION ((native_web_auth_session_t)0)

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_web_auth_result_free(native_web_auth_result_t* value);

/// Creates a WebAuthSession instance; release it with native_web_auth_session_free().
FFI_PLUGIN_EXPORT
native_web_auth_session_t native_web_auth_session_create(const char* auth_url, const char* callback_scheme);

FFI_PLUGIN_EXPORT
bool native_web_auth_session_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_web_auth_session_is_ephemeral_supported(void);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_web_auth_session_get_auth_url(native_web_auth_session_t web_auth_session);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_web_auth_session_get_callback_scheme(native_web_auth_session_t web_auth_session);

FFI_PLUGIN_EXPORT
void native_web_auth_session_set_callback_https_target(native_web_auth_session_t web_auth_session, const char* host, const char* path);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_web_auth_session_get_callback_https_host(native_web_auth_session_t web_auth_session);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_web_auth_session_get_callback_https_path(native_web_auth_session_t web_auth_session);

FFI_PLUGIN_EXPORT
void native_web_auth_session_set_prefers_ephemeral(native_web_auth_session_t web_auth_session, bool is_ephemeral);

FFI_PLUGIN_EXPORT
bool native_web_auth_session_is_prefers_ephemeral(native_web_auth_session_t web_auth_session);

FFI_PLUGIN_EXPORT
void native_web_auth_session_set_parent_window(native_web_auth_session_t web_auth_session, native_window_t window);

/// Caller owns the returned handle; release it with native_window_free().
FFI_PLUGIN_EXPORT
native_window_t native_web_auth_session_get_parent_window(native_web_auth_session_t web_auth_session);

FFI_PLUGIN_EXPORT
bool native_web_auth_session_is_active(native_web_auth_session_t web_auth_session);

FFI_PLUGIN_EXPORT
bool native_web_auth_session_start(native_web_auth_session_t web_auth_session, native_web_auth_session_start_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_web_auth_session_cancel(native_web_auth_session_t web_auth_session);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_web_auth_session_free(native_web_auth_session_t web_auth_session);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../web_auth_session.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_web_auth_status_t to_c_web_auth_status(nativeapi::WebAuthStatus value);
inline nativeapi::WebAuthStatus to_cpp_web_auth_status(native_web_auth_status_t value);
inline native_web_auth_result_t to_c_web_auth_result(const nativeapi::WebAuthResult& value);
inline nativeapi::WebAuthResult to_cpp_web_auth_result(const native_web_auth_result_t& value);

inline native_web_auth_status_t to_c_web_auth_status(nativeapi::WebAuthStatus value) {
  switch (value) {
    case nativeapi::WebAuthStatus::Completed:
      return NATIVE_WEB_AUTH_STATUS_COMPLETED;
    case nativeapi::WebAuthStatus::UserCanceled:
      return NATIVE_WEB_AUTH_STATUS_USER_CANCELED;
    case nativeapi::WebAuthStatus::InvalidUrl:
      return NATIVE_WEB_AUTH_STATUS_INVALID_URL;
    case nativeapi::WebAuthStatus::PresentationContextMissing:
      return NATIVE_WEB_AUTH_STATUS_PRESENTATION_CONTEXT_MISSING;
    case nativeapi::WebAuthStatus::SessionAlreadyActive:
      return NATIVE_WEB_AUTH_STATUS_SESSION_ALREADY_ACTIVE;
    case nativeapi::WebAuthStatus::BrowserUnavailable:
      return NATIVE_WEB_AUTH_STATUS_BROWSER_UNAVAILABLE;
    case nativeapi::WebAuthStatus::Failed:
      return NATIVE_WEB_AUTH_STATUS_FAILED;
    default:
      return NATIVE_WEB_AUTH_STATUS_COMPLETED;
  }
}

inline nativeapi::WebAuthStatus to_cpp_web_auth_status(native_web_auth_status_t value) {
  switch (value) {
    case NATIVE_WEB_AUTH_STATUS_COMPLETED:
      return nativeapi::WebAuthStatus::Completed;
    case NATIVE_WEB_AUTH_STATUS_USER_CANCELED:
      return nativeapi::WebAuthStatus::UserCanceled;
    case NATIVE_WEB_AUTH_STATUS_INVALID_URL:
      return nativeapi::WebAuthStatus::InvalidUrl;
    case NATIVE_WEB_AUTH_STATUS_PRESENTATION_CONTEXT_MISSING:
      return nativeapi::WebAuthStatus::PresentationContextMissing;
    case NATIVE_WEB_AUTH_STATUS_SESSION_ALREADY_ACTIVE:
      return nativeapi::WebAuthStatus::SessionAlreadyActive;
    case NATIVE_WEB_AUTH_STATUS_BROWSER_UNAVAILABLE:
      return nativeapi::WebAuthStatus::BrowserUnavailable;
    case NATIVE_WEB_AUTH_STATUS_FAILED:
      return nativeapi::WebAuthStatus::Failed;
    default:
      return static_cast<nativeapi::WebAuthStatus>(value);
  }
}

inline native_web_auth_result_t to_c_web_auth_result(const nativeapi::WebAuthResult& value) {
  native_web_auth_result_t result = {};
  result.status = to_c_web_auth_status(value.status);
  result.callback_url = to_c_str(value.callback_url);
  result.error_message = to_c_str(value.error_message);
  return result;
}

inline bool try_to_cpp_web_auth_result(const native_web_auth_result_t& value, nativeapi::WebAuthResult& result) {
  result = {};
  result.status = to_cpp_web_auth_status(value.status);
  result.callback_url = value.callback_url ? value.callback_url : "";
  result.error_message = value.error_message ? value.error_message : "";
  return true;
}

inline nativeapi::WebAuthResult to_cpp_web_auth_result(const native_web_auth_result_t& value) {
  nativeapi::WebAuthResult result = {};
  (void)try_to_cpp_web_auth_result(value, result);
  return result;
}

#endif  // __cplusplus
