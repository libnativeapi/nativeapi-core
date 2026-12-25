// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
typedef uint64_t native_image_t;

#include "image_c.h"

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
  NATIVE_MEDIA_SAVE_STATUS_OK = 0,
  NATIVE_MEDIA_SAVE_STATUS_CANCELLED = 1,
  NATIVE_MEDIA_SAVE_STATUS_PERMISSION_DENIED = 2,
  NATIVE_MEDIA_SAVE_STATUS_IO_ERROR = 3,
  NATIVE_MEDIA_SAVE_STATUS_UNSUPPORTED = 4,
} native_media_save_status_t;

typedef struct native_media_save_result_t native_media_save_result_t;
/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_media_library_save_image_callback_t)(const native_media_save_result_t* arg0, native_event_delivery_t delivery, void* user_data);

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_media_library_save_image_file_callback_t)(const native_media_save_result_t* arg0, native_event_delivery_t delivery, void* user_data);

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_media_library_save_video_file_callback_t)(const native_media_save_result_t* arg0, native_event_delivery_t delivery, void* user_data);

struct native_media_save_result_t {
  native_media_save_status_t status;
  char* asset_uri;
  char* error_message;
};

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_media_save_result_free(native_media_save_result_t* value);

FFI_PLUGIN_EXPORT
bool native_media_library_is_supported(void);

FFI_PLUGIN_EXPORT
void native_media_library_save_image(native_image_t image, const char* album_name, native_media_library_save_image_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_media_library_save_image_file(const char* file_path, const char* album_name, native_media_library_save_image_file_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_media_library_save_video_file(const char* file_path, const char* album_name, native_media_library_save_video_file_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../media_library.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_media_save_status_t to_c_media_save_status(nativeapi::MediaSaveStatus value);
inline nativeapi::MediaSaveStatus to_cpp_media_save_status(native_media_save_status_t value);
inline native_media_save_result_t to_c_media_save_result(const nativeapi::MediaSaveResult& value);
inline nativeapi::MediaSaveResult to_cpp_media_save_result(const native_media_save_result_t& value);

inline native_media_save_status_t to_c_media_save_status(nativeapi::MediaSaveStatus value) {
  switch (value) {
    case nativeapi::MediaSaveStatus::Ok:
      return NATIVE_MEDIA_SAVE_STATUS_OK;
    case nativeapi::MediaSaveStatus::Cancelled:
      return NATIVE_MEDIA_SAVE_STATUS_CANCELLED;
    case nativeapi::MediaSaveStatus::PermissionDenied:
      return NATIVE_MEDIA_SAVE_STATUS_PERMISSION_DENIED;
    case nativeapi::MediaSaveStatus::IoError:
      return NATIVE_MEDIA_SAVE_STATUS_IO_ERROR;
    case nativeapi::MediaSaveStatus::Unsupported:
      return NATIVE_MEDIA_SAVE_STATUS_UNSUPPORTED;
    default:
      return NATIVE_MEDIA_SAVE_STATUS_OK;
  }
}

inline nativeapi::MediaSaveStatus to_cpp_media_save_status(native_media_save_status_t value) {
  switch (value) {
    case NATIVE_MEDIA_SAVE_STATUS_OK:
      return nativeapi::MediaSaveStatus::Ok;
    case NATIVE_MEDIA_SAVE_STATUS_CANCELLED:
      return nativeapi::MediaSaveStatus::Cancelled;
    case NATIVE_MEDIA_SAVE_STATUS_PERMISSION_DENIED:
      return nativeapi::MediaSaveStatus::PermissionDenied;
    case NATIVE_MEDIA_SAVE_STATUS_IO_ERROR:
      return nativeapi::MediaSaveStatus::IoError;
    case NATIVE_MEDIA_SAVE_STATUS_UNSUPPORTED:
      return nativeapi::MediaSaveStatus::Unsupported;
    default:
      return static_cast<nativeapi::MediaSaveStatus>(value);
  }
}

inline native_media_save_result_t to_c_media_save_result(const nativeapi::MediaSaveResult& value) {
  native_media_save_result_t result = {};
  result.status = to_c_media_save_status(value.status);
  result.asset_uri = to_c_str(value.asset_uri);
  result.error_message = to_c_str(value.error_message);
  return result;
}

inline bool try_to_cpp_media_save_result(const native_media_save_result_t& value, nativeapi::MediaSaveResult& result) {
  result = {};
  result.status = to_cpp_media_save_status(value.status);
  result.asset_uri = value.asset_uri ? value.asset_uri : "";
  result.error_message = value.error_message ? value.error_message : "";
  return true;
}

inline nativeapi::MediaSaveResult to_cpp_media_save_result(const native_media_save_result_t& value) {
  nativeapi::MediaSaveResult result = {};
  (void)try_to_cpp_media_save_result(value, result);
  return result;
}

#endif  // __cplusplus
