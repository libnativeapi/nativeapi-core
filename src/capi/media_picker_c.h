// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
typedef uint64_t native_image_t;

#include "geometry_c.h"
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
  NATIVE_MEDIA_TYPE_UNKNOWN = 0,
  NATIVE_MEDIA_TYPE_IMAGE = 1,
  NATIVE_MEDIA_TYPE_VIDEO = 2,
  NATIVE_MEDIA_TYPE_LIVE_PHOTO = 3,
} native_media_type_t;

typedef enum {
  NATIVE_MEDIA_FILTER_IMAGES = 0,
  NATIVE_MEDIA_FILTER_VIDEOS = 1,
  NATIVE_MEDIA_FILTER_IMAGES_AND_VIDEOS = 2,
} native_media_filter_t;

typedef enum {
  NATIVE_CAMERA_DEVICE_REAR = 0,
  NATIVE_CAMERA_DEVICE_FRONT = 1,
} native_camera_device_t;

typedef enum {
  NATIVE_MEDIA_PICK_STATUS_OK = 0,
  NATIVE_MEDIA_PICK_STATUS_CANCELLED = 1,
  NATIVE_MEDIA_PICK_STATUS_PERMISSION_DENIED = 2,
  NATIVE_MEDIA_PICK_STATUS_FAILED = 3,
  NATIVE_MEDIA_PICK_STATUS_UNSUPPORTED = 4,
} native_media_pick_status_t;

typedef struct native_camera_capture_result_t native_camera_capture_result_t;
/// Opaque MediaAsset handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_MEDIA_ASSET rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_media_asset_t;

/// Never refers to a live MediaAsset.
#define NATIVE_INVALID_MEDIA_ASSET ((native_media_asset_t)0)

/// Owning list of MediaAsset handles.
typedef struct {
  native_media_asset_t* media_assets;
  long count;
} native_media_asset_list_t;

/// Opaque MediaPickSession handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_MEDIA_PICK_SESSION rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_media_pick_session_t;

/// Never refers to a live MediaPickSession.
#define NATIVE_INVALID_MEDIA_PICK_SESSION ((native_media_pick_session_t)0)

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_media_asset_load_thumbnail_callback_t)(bool arg0, native_image_t arg1, native_event_delivery_t delivery, void* user_data);

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_media_picker_pick_media_callback_t)(native_media_pick_session_t arg0, native_event_delivery_t delivery, void* user_data);

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_media_picker_capture_from_camera_callback_t)(const native_camera_capture_result_t* arg0, native_event_delivery_t delivery, void* user_data);

typedef struct {
  native_media_filter_t filter;
  int max_selection;
  bool include_live_photo;
  int max_dimension_px;
  double image_quality;
} native_media_pick_options_t;

typedef struct {
  native_media_type_t capture_type;
  native_camera_device_t preferred_camera;
  double max_video_duration_seconds;
  double image_quality;
} native_camera_capture_options_t;

struct native_camera_capture_result_t {
  native_media_pick_status_t status;
  native_media_asset_t asset;
  char* error_message;
};

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_media_pick_options_free(native_media_pick_options_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_camera_capture_options_free(native_camera_capture_options_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_camera_capture_result_free(native_camera_capture_result_t* value);

FFI_PLUGIN_EXPORT
native_media_type_t native_media_asset_get_media_type(native_media_asset_t media_asset);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_media_asset_get_source_uri(native_media_asset_t media_asset);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_media_asset_get_local_path(native_media_asset_t media_asset);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_media_asset_get_file_name(native_media_asset_t media_asset);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_media_asset_get_mime_type(native_media_asset_t media_asset);

FFI_PLUGIN_EXPORT
long long native_media_asset_get_byte_size(native_media_asset_t media_asset);

FFI_PLUGIN_EXPORT
native_size_t native_media_asset_get_pixel_size(native_media_asset_t media_asset);

FFI_PLUGIN_EXPORT
double native_media_asset_get_duration(native_media_asset_t media_asset);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_media_asset_get_paired_video_local_path(native_media_asset_t media_asset);

FFI_PLUGIN_EXPORT
void native_media_asset_load_thumbnail(native_media_asset_t media_asset, int max_dimension_px, native_media_asset_load_thumbnail_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
bool native_media_asset_release_local_copy(native_media_asset_t media_asset);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_media_asset_free(native_media_asset_t media_asset);

/// Frees the array and releases every handle it contains.
FFI_PLUGIN_EXPORT
void native_media_asset_list_free(native_media_asset_list_t* list);

/// Frees only the array; the caller takes over the handles.
FFI_PLUGIN_EXPORT
void native_media_asset_list_release(native_media_asset_list_t* list);

FFI_PLUGIN_EXPORT
native_media_pick_status_t native_media_pick_session_get_status(native_media_pick_session_t media_pick_session);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_media_pick_session_get_error_message(native_media_pick_session_t media_pick_session);

FFI_PLUGIN_EXPORT
native_media_asset_list_t native_media_pick_session_get_assets(native_media_pick_session_t media_pick_session);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_media_pick_session_free(native_media_pick_session_t media_pick_session);

FFI_PLUGIN_EXPORT
bool native_media_picker_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_media_picker_is_camera_supported(void);

FFI_PLUGIN_EXPORT
void native_media_picker_pick_media(native_media_pick_options_t options, native_media_picker_pick_media_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_media_picker_capture_from_camera(native_camera_capture_options_t options, native_media_picker_capture_from_camera_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../media_picker.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

#include <cstdlib>
#include <stdexcept>
#include "../foundation/handle_table.h"
inline native_media_type_t to_c_media_type(nativeapi::MediaType value);
inline nativeapi::MediaType to_cpp_media_type(native_media_type_t value);
inline native_media_filter_t to_c_media_filter(nativeapi::MediaFilter value);
inline nativeapi::MediaFilter to_cpp_media_filter(native_media_filter_t value);
inline native_camera_device_t to_c_camera_device(nativeapi::CameraDevice value);
inline nativeapi::CameraDevice to_cpp_camera_device(native_camera_device_t value);
inline native_media_pick_status_t to_c_media_pick_status(nativeapi::MediaPickStatus value);
inline nativeapi::MediaPickStatus to_cpp_media_pick_status(native_media_pick_status_t value);
inline native_media_pick_options_t to_c_media_pick_options(const nativeapi::MediaPickOptions& value);
inline nativeapi::MediaPickOptions to_cpp_media_pick_options(const native_media_pick_options_t& value);
inline native_camera_capture_options_t to_c_camera_capture_options(const nativeapi::CameraCaptureOptions& value);
inline nativeapi::CameraCaptureOptions to_cpp_camera_capture_options(const native_camera_capture_options_t& value);
inline native_camera_capture_result_t to_c_camera_capture_result(const nativeapi::CameraCaptureResult& value);
inline nativeapi::CameraCaptureResult to_cpp_camera_capture_result(const native_camera_capture_result_t& value);

inline native_media_type_t to_c_media_type(nativeapi::MediaType value) {
  switch (value) {
    case nativeapi::MediaType::Unknown:
      return NATIVE_MEDIA_TYPE_UNKNOWN;
    case nativeapi::MediaType::Image:
      return NATIVE_MEDIA_TYPE_IMAGE;
    case nativeapi::MediaType::Video:
      return NATIVE_MEDIA_TYPE_VIDEO;
    case nativeapi::MediaType::LivePhoto:
      return NATIVE_MEDIA_TYPE_LIVE_PHOTO;
    default:
      return NATIVE_MEDIA_TYPE_UNKNOWN;
  }
}

inline nativeapi::MediaType to_cpp_media_type(native_media_type_t value) {
  switch (value) {
    case NATIVE_MEDIA_TYPE_UNKNOWN:
      return nativeapi::MediaType::Unknown;
    case NATIVE_MEDIA_TYPE_IMAGE:
      return nativeapi::MediaType::Image;
    case NATIVE_MEDIA_TYPE_VIDEO:
      return nativeapi::MediaType::Video;
    case NATIVE_MEDIA_TYPE_LIVE_PHOTO:
      return nativeapi::MediaType::LivePhoto;
    default:
      return static_cast<nativeapi::MediaType>(value);
  }
}

inline native_media_filter_t to_c_media_filter(nativeapi::MediaFilter value) {
  switch (value) {
    case nativeapi::MediaFilter::Images:
      return NATIVE_MEDIA_FILTER_IMAGES;
    case nativeapi::MediaFilter::Videos:
      return NATIVE_MEDIA_FILTER_VIDEOS;
    case nativeapi::MediaFilter::ImagesAndVideos:
      return NATIVE_MEDIA_FILTER_IMAGES_AND_VIDEOS;
    default:
      return NATIVE_MEDIA_FILTER_IMAGES;
  }
}

inline nativeapi::MediaFilter to_cpp_media_filter(native_media_filter_t value) {
  switch (value) {
    case NATIVE_MEDIA_FILTER_IMAGES:
      return nativeapi::MediaFilter::Images;
    case NATIVE_MEDIA_FILTER_VIDEOS:
      return nativeapi::MediaFilter::Videos;
    case NATIVE_MEDIA_FILTER_IMAGES_AND_VIDEOS:
      return nativeapi::MediaFilter::ImagesAndVideos;
    default:
      return static_cast<nativeapi::MediaFilter>(value);
  }
}

inline native_camera_device_t to_c_camera_device(nativeapi::CameraDevice value) {
  switch (value) {
    case nativeapi::CameraDevice::Rear:
      return NATIVE_CAMERA_DEVICE_REAR;
    case nativeapi::CameraDevice::Front:
      return NATIVE_CAMERA_DEVICE_FRONT;
    default:
      return NATIVE_CAMERA_DEVICE_REAR;
  }
}

inline nativeapi::CameraDevice to_cpp_camera_device(native_camera_device_t value) {
  switch (value) {
    case NATIVE_CAMERA_DEVICE_REAR:
      return nativeapi::CameraDevice::Rear;
    case NATIVE_CAMERA_DEVICE_FRONT:
      return nativeapi::CameraDevice::Front;
    default:
      return static_cast<nativeapi::CameraDevice>(value);
  }
}

inline native_media_pick_status_t to_c_media_pick_status(nativeapi::MediaPickStatus value) {
  switch (value) {
    case nativeapi::MediaPickStatus::Ok:
      return NATIVE_MEDIA_PICK_STATUS_OK;
    case nativeapi::MediaPickStatus::Cancelled:
      return NATIVE_MEDIA_PICK_STATUS_CANCELLED;
    case nativeapi::MediaPickStatus::PermissionDenied:
      return NATIVE_MEDIA_PICK_STATUS_PERMISSION_DENIED;
    case nativeapi::MediaPickStatus::Failed:
      return NATIVE_MEDIA_PICK_STATUS_FAILED;
    case nativeapi::MediaPickStatus::Unsupported:
      return NATIVE_MEDIA_PICK_STATUS_UNSUPPORTED;
    default:
      return NATIVE_MEDIA_PICK_STATUS_OK;
  }
}

inline nativeapi::MediaPickStatus to_cpp_media_pick_status(native_media_pick_status_t value) {
  switch (value) {
    case NATIVE_MEDIA_PICK_STATUS_OK:
      return nativeapi::MediaPickStatus::Ok;
    case NATIVE_MEDIA_PICK_STATUS_CANCELLED:
      return nativeapi::MediaPickStatus::Cancelled;
    case NATIVE_MEDIA_PICK_STATUS_PERMISSION_DENIED:
      return nativeapi::MediaPickStatus::PermissionDenied;
    case NATIVE_MEDIA_PICK_STATUS_FAILED:
      return nativeapi::MediaPickStatus::Failed;
    case NATIVE_MEDIA_PICK_STATUS_UNSUPPORTED:
      return nativeapi::MediaPickStatus::Unsupported;
    default:
      return static_cast<nativeapi::MediaPickStatus>(value);
  }
}

inline native_media_pick_options_t to_c_media_pick_options(const nativeapi::MediaPickOptions& value) {
  native_media_pick_options_t result = {};
  result.filter = to_c_media_filter(value.filter);
  result.max_selection = value.max_selection;
  result.include_live_photo = value.include_live_photo;
  result.max_dimension_px = value.max_dimension_px;
  result.image_quality = value.image_quality;
  return result;
}

inline bool try_to_cpp_media_pick_options(const native_media_pick_options_t& value, nativeapi::MediaPickOptions& result) {
  result = {};
  result.filter = to_cpp_media_filter(value.filter);
  result.max_selection = value.max_selection;
  result.include_live_photo = value.include_live_photo;
  result.max_dimension_px = value.max_dimension_px;
  result.image_quality = value.image_quality;
  return true;
}

inline nativeapi::MediaPickOptions to_cpp_media_pick_options(const native_media_pick_options_t& value) {
  nativeapi::MediaPickOptions result = {};
  (void)try_to_cpp_media_pick_options(value, result);
  return result;
}

inline native_camera_capture_options_t to_c_camera_capture_options(const nativeapi::CameraCaptureOptions& value) {
  native_camera_capture_options_t result = {};
  result.capture_type = to_c_media_type(value.capture_type);
  result.preferred_camera = to_c_camera_device(value.preferred_camera);
  result.max_video_duration_seconds = value.max_video_duration_seconds;
  result.image_quality = value.image_quality;
  return result;
}

inline bool try_to_cpp_camera_capture_options(const native_camera_capture_options_t& value, nativeapi::CameraCaptureOptions& result) {
  result = {};
  result.capture_type = to_cpp_media_type(value.capture_type);
  result.preferred_camera = to_cpp_camera_device(value.preferred_camera);
  result.max_video_duration_seconds = value.max_video_duration_seconds;
  result.image_quality = value.image_quality;
  return true;
}

inline nativeapi::CameraCaptureOptions to_cpp_camera_capture_options(const native_camera_capture_options_t& value) {
  nativeapi::CameraCaptureOptions result = {};
  (void)try_to_cpp_camera_capture_options(value, result);
  return result;
}

inline native_camera_capture_result_t to_c_camera_capture_result(const nativeapi::CameraCaptureResult& value) {
  native_camera_capture_result_t result = {};
  result.status = to_c_media_pick_status(value.status);
  result.asset = nativeapi::HandleTable::GetInstance().Insert(value.asset);
  result.error_message = to_c_str(value.error_message);
  return result;
}

inline bool try_to_cpp_camera_capture_result(const native_camera_capture_result_t& value, nativeapi::CameraCaptureResult& result) {
  result = {};
  result.status = to_cpp_media_pick_status(value.status);
  result.asset = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::MediaAsset>(value.asset);
  if (value.asset && !result.asset) return false;
  result.error_message = value.error_message ? value.error_message : "";
  return true;
}

inline nativeapi::CameraCaptureResult to_cpp_camera_capture_result(const native_camera_capture_result_t& value) {
  nativeapi::CameraCaptureResult result = {};
  (void)try_to_cpp_camera_capture_result(value, result);
  return result;
}

#endif  // __cplusplus
