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

typedef unsigned int native_http_client_id_t;

typedef enum {
  NATIVE_HTTP_METHOD_GET = 0,
  NATIVE_HTTP_METHOD_HEAD = 1,
} native_http_method_t;

typedef enum {
  NATIVE_HTTP_ERROR_CODE_NONE = 0,
  NATIVE_HTTP_ERROR_CODE_CANCELLED = 1,
  NATIVE_HTTP_ERROR_CODE_TIMEOUT = 2,
  NATIVE_HTTP_ERROR_CODE_CONNECTION_FAILED = 3,
  NATIVE_HTTP_ERROR_CODE_INVALID_URL = 4,
  NATIVE_HTTP_ERROR_CODE_RESPONSE_TOO_LARGE = 5,
  NATIVE_HTTP_ERROR_CODE_IO_ERROR = 6,
  NATIVE_HTTP_ERROR_CODE_UNSUPPORTED = 7,
} native_http_error_code_t;

typedef struct {
  native_http_method_t method;
  native_string_map_t headers;
  long long range_start;
  long long range_end;
  long long timeout_ms;
  long long max_response_bytes;
} native_http_request_options_t;

typedef struct {
  long long status_code;
  native_string_map_t headers;
  native_bytes_t body;
  long long content_length;
  long long bytes_received;
  native_http_error_code_t error;
  char* error_message;
} native_http_response_t;

/// Opaque HttpClient handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_HTTP_CLIENT rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_http_client_t;

/// Never refers to a live HttpClient.
#define NATIVE_INVALID_HTTP_CLIENT ((native_http_client_t)0)

/// Which concrete HttpClientEvent arrived.
typedef enum {
  NATIVE_HTTP_CLIENT_EVENT_TYPE_PROGRESS = 0,
  NATIVE_HTTP_CLIENT_EVENT_TYPE_RESPONSE = 1,
} native_http_client_event_type_t;

/// One HttpClientEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_http_client_event_type_t type;
  native_http_client_id_t client_id;
  union {
    struct {
      long long bytes_received;
      long long content_length;
    } progress;
    struct {
      long long status_code;
      native_string_map_t headers;
      native_bytes_t body;
      long long content_length;
      long long bytes_received;
      native_http_error_code_t error;
      char* error_message;
      native_http_response_t response;
    } response;
  } data;
} native_http_client_event_t;

typedef void (*native_http_client_event_callback_t)(const native_http_client_event_t* event, void* user_data);
typedef void (*native_http_client_event_callback_t_async)(const native_http_client_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_http_request_options_free(native_http_request_options_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_http_response_free(native_http_response_t* value);

/// Creates a HttpClient instance; release it with native_http_client_free().
FFI_PLUGIN_EXPORT
native_http_client_t native_http_client_create(void);

FFI_PLUGIN_EXPORT
bool native_http_client_is_supported(void);

FFI_PLUGIN_EXPORT
native_http_client_id_t native_http_client_get_id(native_http_client_t http_client);

FFI_PLUGIN_EXPORT
bool native_http_client_start(native_http_client_t http_client, const char* url, native_http_request_options_t options);

FFI_PLUGIN_EXPORT
void native_http_client_cancel(native_http_client_t http_client);

FFI_PLUGIN_EXPORT
bool native_http_client_is_active(native_http_client_t http_client);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_http_client_get_url(native_http_client_t http_client);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_http_client_free(native_http_client_t http_client);

/// Registers @p callback for every HttpClientEvent this HttpClient emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_http_client_add_listener(native_http_client_t http_client, native_http_client_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_http_client_add_listener_async(native_http_client_t http_client, native_http_client_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_http_client_remove_listener(native_http_client_t http_client, native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class HttpClientEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_http_client_event(const nativeapi::HttpClientEvent& event, native_http_client_event_t* out);
/// Releases everything to_c_http_client_event() allocated.
void free_c_http_client_event(native_http_client_event_t* value);

#endif

#ifdef __cplusplus
#include "../http_client.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_http_method_t to_c_http_method(nativeapi::HttpMethod value);
inline nativeapi::HttpMethod to_cpp_http_method(native_http_method_t value);
inline native_http_error_code_t to_c_http_error_code(nativeapi::HttpErrorCode value);
inline nativeapi::HttpErrorCode to_cpp_http_error_code(native_http_error_code_t value);
inline native_http_request_options_t to_c_http_request_options(const nativeapi::HttpRequestOptions& value);
inline nativeapi::HttpRequestOptions to_cpp_http_request_options(const native_http_request_options_t& value);
inline native_http_response_t to_c_http_response(const nativeapi::HttpResponse& value);
inline nativeapi::HttpResponse to_cpp_http_response(const native_http_response_t& value);

inline native_http_method_t to_c_http_method(nativeapi::HttpMethod value) {
  switch (value) {
    case nativeapi::HttpMethod::Get:
      return NATIVE_HTTP_METHOD_GET;
    case nativeapi::HttpMethod::Head:
      return NATIVE_HTTP_METHOD_HEAD;
    default:
      return NATIVE_HTTP_METHOD_GET;
  }
}

inline nativeapi::HttpMethod to_cpp_http_method(native_http_method_t value) {
  switch (value) {
    case NATIVE_HTTP_METHOD_GET:
      return nativeapi::HttpMethod::Get;
    case NATIVE_HTTP_METHOD_HEAD:
      return nativeapi::HttpMethod::Head;
    default:
      return static_cast<nativeapi::HttpMethod>(value);
  }
}

inline native_http_error_code_t to_c_http_error_code(nativeapi::HttpErrorCode value) {
  switch (value) {
    case nativeapi::HttpErrorCode::None:
      return NATIVE_HTTP_ERROR_CODE_NONE;
    case nativeapi::HttpErrorCode::Cancelled:
      return NATIVE_HTTP_ERROR_CODE_CANCELLED;
    case nativeapi::HttpErrorCode::Timeout:
      return NATIVE_HTTP_ERROR_CODE_TIMEOUT;
    case nativeapi::HttpErrorCode::ConnectionFailed:
      return NATIVE_HTTP_ERROR_CODE_CONNECTION_FAILED;
    case nativeapi::HttpErrorCode::InvalidUrl:
      return NATIVE_HTTP_ERROR_CODE_INVALID_URL;
    case nativeapi::HttpErrorCode::ResponseTooLarge:
      return NATIVE_HTTP_ERROR_CODE_RESPONSE_TOO_LARGE;
    case nativeapi::HttpErrorCode::IoError:
      return NATIVE_HTTP_ERROR_CODE_IO_ERROR;
    case nativeapi::HttpErrorCode::Unsupported:
      return NATIVE_HTTP_ERROR_CODE_UNSUPPORTED;
    default:
      return NATIVE_HTTP_ERROR_CODE_NONE;
  }
}

inline nativeapi::HttpErrorCode to_cpp_http_error_code(native_http_error_code_t value) {
  switch (value) {
    case NATIVE_HTTP_ERROR_CODE_NONE:
      return nativeapi::HttpErrorCode::None;
    case NATIVE_HTTP_ERROR_CODE_CANCELLED:
      return nativeapi::HttpErrorCode::Cancelled;
    case NATIVE_HTTP_ERROR_CODE_TIMEOUT:
      return nativeapi::HttpErrorCode::Timeout;
    case NATIVE_HTTP_ERROR_CODE_CONNECTION_FAILED:
      return nativeapi::HttpErrorCode::ConnectionFailed;
    case NATIVE_HTTP_ERROR_CODE_INVALID_URL:
      return nativeapi::HttpErrorCode::InvalidUrl;
    case NATIVE_HTTP_ERROR_CODE_RESPONSE_TOO_LARGE:
      return nativeapi::HttpErrorCode::ResponseTooLarge;
    case NATIVE_HTTP_ERROR_CODE_IO_ERROR:
      return nativeapi::HttpErrorCode::IoError;
    case NATIVE_HTTP_ERROR_CODE_UNSUPPORTED:
      return nativeapi::HttpErrorCode::Unsupported;
    default:
      return static_cast<nativeapi::HttpErrorCode>(value);
  }
}

inline native_http_request_options_t to_c_http_request_options(const nativeapi::HttpRequestOptions& value) {
  native_http_request_options_t result = {};
  result.method = to_c_http_method(value.method);
  result.headers = to_c_string_map(value.headers);
  result.range_start = value.range_start;
  result.range_end = value.range_end;
  result.timeout_ms = value.timeout_ms;
  result.max_response_bytes = value.max_response_bytes;
  return result;
}

inline bool try_to_cpp_http_request_options(const native_http_request_options_t& value, nativeapi::HttpRequestOptions& result) {
  result = {};
  result.method = to_cpp_http_method(value.method);
  if (value.headers.count < 0 || (value.headers.count && (!value.headers.keys || !value.headers.values))) return false;
  for (long i = 0; i < value.headers.count; ++i) {
    if (!value.headers.keys[i] || !value.headers.values[i]) return false;
    result.headers[value.headers.keys[i]] = value.headers.values[i];
  }
  result.range_start = value.range_start;
  result.range_end = value.range_end;
  result.timeout_ms = value.timeout_ms;
  result.max_response_bytes = value.max_response_bytes;
  return true;
}

inline nativeapi::HttpRequestOptions to_cpp_http_request_options(const native_http_request_options_t& value) {
  nativeapi::HttpRequestOptions result = {};
  (void)try_to_cpp_http_request_options(value, result);
  return result;
}

inline native_http_response_t to_c_http_response(const nativeapi::HttpResponse& value) {
  native_http_response_t result = {};
  result.status_code = value.status_code;
  result.headers = to_c_string_map(value.headers);
  result.body = to_c_bytes(value.body);
  result.content_length = value.content_length;
  result.bytes_received = value.bytes_received;
  result.error = to_c_http_error_code(value.error);
  result.error_message = to_c_str(value.error_message);
  return result;
}

inline bool try_to_cpp_http_response(const native_http_response_t& value, nativeapi::HttpResponse& result) {
  result = {};
  result.status_code = value.status_code;
  if (value.headers.count < 0 || (value.headers.count && (!value.headers.keys || !value.headers.values))) return false;
  for (long i = 0; i < value.headers.count; ++i) {
    if (!value.headers.keys[i] || !value.headers.values[i]) return false;
    result.headers[value.headers.keys[i]] = value.headers.values[i];
  }
  if (!try_to_cpp_bytes(value.body, result.body)) return false;
  result.content_length = value.content_length;
  result.bytes_received = value.bytes_received;
  result.error = to_cpp_http_error_code(value.error);
  result.error_message = value.error_message ? value.error_message : "";
  return true;
}

inline nativeapi::HttpResponse to_cpp_http_response(const native_http_response_t& value) {
  nativeapi::HttpResponse result = {};
  (void)try_to_cpp_http_response(value, result);
  return result;
}

#endif  // __cplusplus
