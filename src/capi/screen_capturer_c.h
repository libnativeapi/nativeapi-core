// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
typedef uint64_t native_capture_source_t;
typedef uint64_t native_image_t;
typedef uint64_t native_view_t;
typedef uint64_t native_window_t;

#include "capture_source_c.h"
#include "geometry_c.h"
#include "image_c.h"
#include "view_c.h"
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

typedef unsigned long long native_view_capture_request_id_t;

typedef enum {
  NATIVE_VIEW_CAPTURE_METHOD_AUTO = 0,
  NATIVE_VIEW_CAPTURE_METHOD_DIRECT_SNAPSHOT = 1,
  NATIVE_VIEW_CAPTURE_METHOD_WINDOW_CROP = 2,
} native_view_capture_method_t;

typedef enum {
  NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_UNKNOWN = 0,
  NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_BGRA8_PREMULTIPLIED = 1,
  NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_BGRA8_STRAIGHT = 2,
  NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_RGBA8_PREMULTIPLIED = 3,
  NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_RGBA8_STRAIGHT = 4,
} native_view_capture_pixel_format_t;

typedef enum {
  NATIVE_VIEW_CAPTURE_COLOR_SPACE_UNKNOWN = 0,
  NATIVE_VIEW_CAPTURE_COLOR_SPACE_SRGB = 1,
} native_view_capture_color_space_t;

typedef enum {
  NATIVE_VIEW_CAPTURE_OCCLUSION_BEHAVIOR_UNKNOWN = 0,
  NATIVE_VIEW_CAPTURE_OCCLUSION_BEHAVIOR_EXCLUDED = 1,
  NATIVE_VIEW_CAPTURE_OCCLUSION_BEHAVIOR_MAY_OCCLUDE = 2,
} native_view_capture_occlusion_behavior_t;

typedef enum {
  NATIVE_VIEW_CAPTURE_STATUS_NONE = 0,
  NATIVE_VIEW_CAPTURE_STATUS_SUCCEEDED = 1,
  NATIVE_VIEW_CAPTURE_STATUS_NOT_MOUNTED = 2,
  NATIVE_VIEW_CAPTURE_STATUS_HIDDEN = 3,
  NATIVE_VIEW_CAPTURE_STATUS_EMPTY_REGION = 4,
  NATIVE_VIEW_CAPTURE_STATUS_INVALID_REGION = 5,
  NATIVE_VIEW_CAPTURE_STATUS_PERMISSION_DENIED = 6,
  NATIVE_VIEW_CAPTURE_STATUS_WINDOW_DESTROYED = 7,
  NATIVE_VIEW_CAPTURE_STATUS_CANCELLED = 8,
  NATIVE_VIEW_CAPTURE_STATUS_UNSUPPORTED = 9,
  NATIVE_VIEW_CAPTURE_STATUS_FAILED = 10,
} native_view_capture_status_t;

typedef struct native_view_capture_result_t native_view_capture_result_t;
/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_screen_capturer_select_source_callback_t)(bool arg0, native_capture_source_t arg1, native_event_delivery_t delivery, void* user_data);

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_screen_capturer_capture_callback_t)(bool arg0, native_image_t arg1, native_event_delivery_t delivery, void* user_data);

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_screen_capturer_capture_view_callback_t)(const native_view_capture_result_t* arg0, native_event_delivery_t delivery, void* user_data);

typedef struct {
  native_view_capture_method_t method;
  native_capture_source_t window_source;
  bool clip_to_ancestors;
  bool preserve_transparency;
  bool include_cursor;
  bool region_enabled;
  native_rectangle_t region;
} native_view_capture_options_t;

struct native_view_capture_result_t {
  native_view_capture_status_t status;
  native_view_capture_method_t method;
  native_view_backend_t view_backend;
  native_image_t image;
  native_size_t pixel_size;
  double scale_factor;
  native_view_capture_pixel_format_t pixel_format;
  native_view_capture_color_space_t color_space;
  native_view_capture_occlusion_behavior_t occlusion_behavior;
  native_rectangle_t logical_bounds;
  native_rectangle_t pixel_bounds;
  bool preserves_transparency;
  char* error_message;
};

typedef struct {
  bool allow_displays;
  bool allow_windows;
  native_window_t parent_window;
} native_capture_source_selection_options_t;

typedef struct {
  bool include_cursor;
  bool exclude_own_windows;
  bool crop_enabled;
  native_rectangle_t crop;
} native_screen_capture_options_t;

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_view_capture_options_free(native_view_capture_options_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_view_capture_result_free(native_view_capture_result_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_capture_source_selection_options_free(native_capture_source_selection_options_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_screen_capture_options_free(native_screen_capture_options_t* value);

FFI_PLUGIN_EXPORT
bool native_screen_capturer_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_screen_capturer_has_permission(void);

FFI_PLUGIN_EXPORT
bool native_screen_capturer_request_permission(void);

FFI_PLUGIN_EXPORT
bool native_screen_capturer_open_permission_settings(void);

FFI_PLUGIN_EXPORT
bool native_screen_capturer_is_source_selection_supported(void);

FFI_PLUGIN_EXPORT
bool native_screen_capturer_is_direct_capture_supported(native_capture_source_type_t type);

FFI_PLUGIN_EXPORT
void native_screen_capturer_select_source(native_capture_source_selection_options_t options, native_screen_capturer_select_source_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_screen_capturer_capture(native_capture_source_t source, native_screen_capture_options_t options, native_screen_capturer_capture_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
bool native_screen_capturer_is_view_capture_supported(native_view_capture_method_t method);

FFI_PLUGIN_EXPORT
bool native_screen_capturer_is_view_capture_supported_for_backend(native_view_backend_t backend, native_view_capture_method_t method);

FFI_PLUGIN_EXPORT
native_view_capture_request_id_t native_screen_capturer_capture_view(native_view_t view, native_view_capture_options_t options, native_screen_capturer_capture_view_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
bool native_screen_capturer_cancel_view_capture(native_view_capture_request_id_t request_id);

FFI_PLUGIN_EXPORT
bool native_screen_capturer_is_view_capture_pending(native_view_capture_request_id_t request_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../screen_capturer.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

#include <cstdlib>
#include <stdexcept>
#include "../foundation/handle_table.h"
inline native_view_capture_method_t to_c_view_capture_method(nativeapi::ViewCaptureMethod value);
inline nativeapi::ViewCaptureMethod to_cpp_view_capture_method(native_view_capture_method_t value);
inline native_view_capture_pixel_format_t to_c_view_capture_pixel_format(nativeapi::ViewCapturePixelFormat value);
inline nativeapi::ViewCapturePixelFormat to_cpp_view_capture_pixel_format(native_view_capture_pixel_format_t value);
inline native_view_capture_color_space_t to_c_view_capture_color_space(nativeapi::ViewCaptureColorSpace value);
inline nativeapi::ViewCaptureColorSpace to_cpp_view_capture_color_space(native_view_capture_color_space_t value);
inline native_view_capture_occlusion_behavior_t to_c_view_capture_occlusion_behavior(nativeapi::ViewCaptureOcclusionBehavior value);
inline nativeapi::ViewCaptureOcclusionBehavior to_cpp_view_capture_occlusion_behavior(native_view_capture_occlusion_behavior_t value);
inline native_view_capture_status_t to_c_view_capture_status(nativeapi::ViewCaptureStatus value);
inline nativeapi::ViewCaptureStatus to_cpp_view_capture_status(native_view_capture_status_t value);
inline native_view_capture_options_t to_c_view_capture_options(const nativeapi::ViewCaptureOptions& value);
inline nativeapi::ViewCaptureOptions to_cpp_view_capture_options(const native_view_capture_options_t& value);
inline native_view_capture_result_t to_c_view_capture_result(const nativeapi::ViewCaptureResult& value);
inline nativeapi::ViewCaptureResult to_cpp_view_capture_result(const native_view_capture_result_t& value);
inline native_capture_source_selection_options_t to_c_capture_source_selection_options(const nativeapi::CaptureSourceSelectionOptions& value);
inline nativeapi::CaptureSourceSelectionOptions to_cpp_capture_source_selection_options(const native_capture_source_selection_options_t& value);
inline native_screen_capture_options_t to_c_screen_capture_options(const nativeapi::ScreenCaptureOptions& value);
inline nativeapi::ScreenCaptureOptions to_cpp_screen_capture_options(const native_screen_capture_options_t& value);

inline native_view_capture_method_t to_c_view_capture_method(nativeapi::ViewCaptureMethod value) {
  switch (value) {
    case nativeapi::ViewCaptureMethod::Auto:
      return NATIVE_VIEW_CAPTURE_METHOD_AUTO;
    case nativeapi::ViewCaptureMethod::DirectSnapshot:
      return NATIVE_VIEW_CAPTURE_METHOD_DIRECT_SNAPSHOT;
    case nativeapi::ViewCaptureMethod::WindowCrop:
      return NATIVE_VIEW_CAPTURE_METHOD_WINDOW_CROP;
    default:
      return NATIVE_VIEW_CAPTURE_METHOD_AUTO;
  }
}

inline nativeapi::ViewCaptureMethod to_cpp_view_capture_method(native_view_capture_method_t value) {
  switch (value) {
    case NATIVE_VIEW_CAPTURE_METHOD_AUTO:
      return nativeapi::ViewCaptureMethod::Auto;
    case NATIVE_VIEW_CAPTURE_METHOD_DIRECT_SNAPSHOT:
      return nativeapi::ViewCaptureMethod::DirectSnapshot;
    case NATIVE_VIEW_CAPTURE_METHOD_WINDOW_CROP:
      return nativeapi::ViewCaptureMethod::WindowCrop;
    default:
      return static_cast<nativeapi::ViewCaptureMethod>(value);
  }
}

inline native_view_capture_pixel_format_t to_c_view_capture_pixel_format(nativeapi::ViewCapturePixelFormat value) {
  switch (value) {
    case nativeapi::ViewCapturePixelFormat::Unknown:
      return NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_UNKNOWN;
    case nativeapi::ViewCapturePixelFormat::Bgra8Premultiplied:
      return NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_BGRA8_PREMULTIPLIED;
    case nativeapi::ViewCapturePixelFormat::Bgra8Straight:
      return NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_BGRA8_STRAIGHT;
    case nativeapi::ViewCapturePixelFormat::Rgba8Premultiplied:
      return NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_RGBA8_PREMULTIPLIED;
    case nativeapi::ViewCapturePixelFormat::Rgba8Straight:
      return NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_RGBA8_STRAIGHT;
    default:
      return NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_UNKNOWN;
  }
}

inline nativeapi::ViewCapturePixelFormat to_cpp_view_capture_pixel_format(native_view_capture_pixel_format_t value) {
  switch (value) {
    case NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_UNKNOWN:
      return nativeapi::ViewCapturePixelFormat::Unknown;
    case NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_BGRA8_PREMULTIPLIED:
      return nativeapi::ViewCapturePixelFormat::Bgra8Premultiplied;
    case NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_BGRA8_STRAIGHT:
      return nativeapi::ViewCapturePixelFormat::Bgra8Straight;
    case NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_RGBA8_PREMULTIPLIED:
      return nativeapi::ViewCapturePixelFormat::Rgba8Premultiplied;
    case NATIVE_VIEW_CAPTURE_PIXEL_FORMAT_RGBA8_STRAIGHT:
      return nativeapi::ViewCapturePixelFormat::Rgba8Straight;
    default:
      return static_cast<nativeapi::ViewCapturePixelFormat>(value);
  }
}

inline native_view_capture_color_space_t to_c_view_capture_color_space(nativeapi::ViewCaptureColorSpace value) {
  switch (value) {
    case nativeapi::ViewCaptureColorSpace::Unknown:
      return NATIVE_VIEW_CAPTURE_COLOR_SPACE_UNKNOWN;
    case nativeapi::ViewCaptureColorSpace::Srgb:
      return NATIVE_VIEW_CAPTURE_COLOR_SPACE_SRGB;
    default:
      return NATIVE_VIEW_CAPTURE_COLOR_SPACE_UNKNOWN;
  }
}

inline nativeapi::ViewCaptureColorSpace to_cpp_view_capture_color_space(native_view_capture_color_space_t value) {
  switch (value) {
    case NATIVE_VIEW_CAPTURE_COLOR_SPACE_UNKNOWN:
      return nativeapi::ViewCaptureColorSpace::Unknown;
    case NATIVE_VIEW_CAPTURE_COLOR_SPACE_SRGB:
      return nativeapi::ViewCaptureColorSpace::Srgb;
    default:
      return static_cast<nativeapi::ViewCaptureColorSpace>(value);
  }
}

inline native_view_capture_occlusion_behavior_t to_c_view_capture_occlusion_behavior(nativeapi::ViewCaptureOcclusionBehavior value) {
  switch (value) {
    case nativeapi::ViewCaptureOcclusionBehavior::Unknown:
      return NATIVE_VIEW_CAPTURE_OCCLUSION_BEHAVIOR_UNKNOWN;
    case nativeapi::ViewCaptureOcclusionBehavior::Excluded:
      return NATIVE_VIEW_CAPTURE_OCCLUSION_BEHAVIOR_EXCLUDED;
    case nativeapi::ViewCaptureOcclusionBehavior::MayOcclude:
      return NATIVE_VIEW_CAPTURE_OCCLUSION_BEHAVIOR_MAY_OCCLUDE;
    default:
      return NATIVE_VIEW_CAPTURE_OCCLUSION_BEHAVIOR_UNKNOWN;
  }
}

inline nativeapi::ViewCaptureOcclusionBehavior to_cpp_view_capture_occlusion_behavior(native_view_capture_occlusion_behavior_t value) {
  switch (value) {
    case NATIVE_VIEW_CAPTURE_OCCLUSION_BEHAVIOR_UNKNOWN:
      return nativeapi::ViewCaptureOcclusionBehavior::Unknown;
    case NATIVE_VIEW_CAPTURE_OCCLUSION_BEHAVIOR_EXCLUDED:
      return nativeapi::ViewCaptureOcclusionBehavior::Excluded;
    case NATIVE_VIEW_CAPTURE_OCCLUSION_BEHAVIOR_MAY_OCCLUDE:
      return nativeapi::ViewCaptureOcclusionBehavior::MayOcclude;
    default:
      return static_cast<nativeapi::ViewCaptureOcclusionBehavior>(value);
  }
}

inline native_view_capture_status_t to_c_view_capture_status(nativeapi::ViewCaptureStatus value) {
  switch (value) {
    case nativeapi::ViewCaptureStatus::None:
      return NATIVE_VIEW_CAPTURE_STATUS_NONE;
    case nativeapi::ViewCaptureStatus::Succeeded:
      return NATIVE_VIEW_CAPTURE_STATUS_SUCCEEDED;
    case nativeapi::ViewCaptureStatus::NotMounted:
      return NATIVE_VIEW_CAPTURE_STATUS_NOT_MOUNTED;
    case nativeapi::ViewCaptureStatus::Hidden:
      return NATIVE_VIEW_CAPTURE_STATUS_HIDDEN;
    case nativeapi::ViewCaptureStatus::EmptyRegion:
      return NATIVE_VIEW_CAPTURE_STATUS_EMPTY_REGION;
    case nativeapi::ViewCaptureStatus::InvalidRegion:
      return NATIVE_VIEW_CAPTURE_STATUS_INVALID_REGION;
    case nativeapi::ViewCaptureStatus::PermissionDenied:
      return NATIVE_VIEW_CAPTURE_STATUS_PERMISSION_DENIED;
    case nativeapi::ViewCaptureStatus::WindowDestroyed:
      return NATIVE_VIEW_CAPTURE_STATUS_WINDOW_DESTROYED;
    case nativeapi::ViewCaptureStatus::Cancelled:
      return NATIVE_VIEW_CAPTURE_STATUS_CANCELLED;
    case nativeapi::ViewCaptureStatus::Unsupported:
      return NATIVE_VIEW_CAPTURE_STATUS_UNSUPPORTED;
    case nativeapi::ViewCaptureStatus::Failed:
      return NATIVE_VIEW_CAPTURE_STATUS_FAILED;
    default:
      return NATIVE_VIEW_CAPTURE_STATUS_NONE;
  }
}

inline nativeapi::ViewCaptureStatus to_cpp_view_capture_status(native_view_capture_status_t value) {
  switch (value) {
    case NATIVE_VIEW_CAPTURE_STATUS_NONE:
      return nativeapi::ViewCaptureStatus::None;
    case NATIVE_VIEW_CAPTURE_STATUS_SUCCEEDED:
      return nativeapi::ViewCaptureStatus::Succeeded;
    case NATIVE_VIEW_CAPTURE_STATUS_NOT_MOUNTED:
      return nativeapi::ViewCaptureStatus::NotMounted;
    case NATIVE_VIEW_CAPTURE_STATUS_HIDDEN:
      return nativeapi::ViewCaptureStatus::Hidden;
    case NATIVE_VIEW_CAPTURE_STATUS_EMPTY_REGION:
      return nativeapi::ViewCaptureStatus::EmptyRegion;
    case NATIVE_VIEW_CAPTURE_STATUS_INVALID_REGION:
      return nativeapi::ViewCaptureStatus::InvalidRegion;
    case NATIVE_VIEW_CAPTURE_STATUS_PERMISSION_DENIED:
      return nativeapi::ViewCaptureStatus::PermissionDenied;
    case NATIVE_VIEW_CAPTURE_STATUS_WINDOW_DESTROYED:
      return nativeapi::ViewCaptureStatus::WindowDestroyed;
    case NATIVE_VIEW_CAPTURE_STATUS_CANCELLED:
      return nativeapi::ViewCaptureStatus::Cancelled;
    case NATIVE_VIEW_CAPTURE_STATUS_UNSUPPORTED:
      return nativeapi::ViewCaptureStatus::Unsupported;
    case NATIVE_VIEW_CAPTURE_STATUS_FAILED:
      return nativeapi::ViewCaptureStatus::Failed;
    default:
      return static_cast<nativeapi::ViewCaptureStatus>(value);
  }
}

inline native_view_capture_options_t to_c_view_capture_options(const nativeapi::ViewCaptureOptions& value) {
  native_view_capture_options_t result = {};
  result.method = to_c_view_capture_method(value.method);
  result.window_source = nativeapi::HandleTable::GetInstance().Insert(value.window_source);
  result.clip_to_ancestors = value.clip_to_ancestors;
  result.preserve_transparency = value.preserve_transparency;
  result.include_cursor = value.include_cursor;
  result.region_enabled = value.region_enabled;
  result.region = to_c_rectangle(value.region);
  return result;
}

inline bool try_to_cpp_view_capture_options(const native_view_capture_options_t& value, nativeapi::ViewCaptureOptions& result) {
  result = {};
  result.method = to_cpp_view_capture_method(value.method);
  result.window_source = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::CaptureSource>(value.window_source);
  if (value.window_source && !result.window_source) return false;
  result.clip_to_ancestors = value.clip_to_ancestors;
  result.preserve_transparency = value.preserve_transparency;
  result.include_cursor = value.include_cursor;
  result.region_enabled = value.region_enabled;
  if (!try_to_cpp_rectangle(value.region, result.region)) return false;
  return true;
}

inline nativeapi::ViewCaptureOptions to_cpp_view_capture_options(const native_view_capture_options_t& value) {
  nativeapi::ViewCaptureOptions result = {};
  (void)try_to_cpp_view_capture_options(value, result);
  return result;
}

inline native_view_capture_result_t to_c_view_capture_result(const nativeapi::ViewCaptureResult& value) {
  native_view_capture_result_t result = {};
  result.status = to_c_view_capture_status(value.status);
  result.method = to_c_view_capture_method(value.method);
  result.view_backend = to_c_view_backend(value.view_backend);
  result.image = nativeapi::HandleTable::GetInstance().Insert(value.image);
  result.pixel_size = to_c_size(value.pixel_size);
  result.scale_factor = value.scale_factor;
  result.pixel_format = to_c_view_capture_pixel_format(value.pixel_format);
  result.color_space = to_c_view_capture_color_space(value.color_space);
  result.occlusion_behavior = to_c_view_capture_occlusion_behavior(value.occlusion_behavior);
  result.logical_bounds = to_c_rectangle(value.logical_bounds);
  result.pixel_bounds = to_c_rectangle(value.pixel_bounds);
  result.preserves_transparency = value.preserves_transparency;
  result.error_message = to_c_str(value.error_message);
  return result;
}

inline bool try_to_cpp_view_capture_result(const native_view_capture_result_t& value, nativeapi::ViewCaptureResult& result) {
  result = {};
  result.status = to_cpp_view_capture_status(value.status);
  result.method = to_cpp_view_capture_method(value.method);
  result.view_backend = to_cpp_view_backend(value.view_backend);
  result.image = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(value.image);
  if (value.image && !result.image) return false;
  if (!try_to_cpp_size(value.pixel_size, result.pixel_size)) return false;
  result.scale_factor = value.scale_factor;
  result.pixel_format = to_cpp_view_capture_pixel_format(value.pixel_format);
  result.color_space = to_cpp_view_capture_color_space(value.color_space);
  result.occlusion_behavior = to_cpp_view_capture_occlusion_behavior(value.occlusion_behavior);
  if (!try_to_cpp_rectangle(value.logical_bounds, result.logical_bounds)) return false;
  if (!try_to_cpp_rectangle(value.pixel_bounds, result.pixel_bounds)) return false;
  result.preserves_transparency = value.preserves_transparency;
  result.error_message = value.error_message ? value.error_message : "";
  return true;
}

inline nativeapi::ViewCaptureResult to_cpp_view_capture_result(const native_view_capture_result_t& value) {
  nativeapi::ViewCaptureResult result = {};
  (void)try_to_cpp_view_capture_result(value, result);
  return result;
}

inline native_capture_source_selection_options_t to_c_capture_source_selection_options(const nativeapi::CaptureSourceSelectionOptions& value) {
  native_capture_source_selection_options_t result = {};
  result.allow_displays = value.allow_displays;
  result.allow_windows = value.allow_windows;
  result.parent_window = nativeapi::HandleTable::GetInstance().Insert(value.parent_window);
  return result;
}

inline bool try_to_cpp_capture_source_selection_options(const native_capture_source_selection_options_t& value, nativeapi::CaptureSourceSelectionOptions& result) {
  result = {};
  result.allow_displays = value.allow_displays;
  result.allow_windows = value.allow_windows;
  result.parent_window = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(value.parent_window);
  if (value.parent_window && !result.parent_window) return false;
  return true;
}

inline nativeapi::CaptureSourceSelectionOptions to_cpp_capture_source_selection_options(const native_capture_source_selection_options_t& value) {
  nativeapi::CaptureSourceSelectionOptions result = {};
  (void)try_to_cpp_capture_source_selection_options(value, result);
  return result;
}

inline native_screen_capture_options_t to_c_screen_capture_options(const nativeapi::ScreenCaptureOptions& value) {
  native_screen_capture_options_t result = {};
  result.include_cursor = value.include_cursor;
  result.exclude_own_windows = value.exclude_own_windows;
  result.crop_enabled = value.crop_enabled;
  result.crop = to_c_rectangle(value.crop);
  return result;
}

inline bool try_to_cpp_screen_capture_options(const native_screen_capture_options_t& value, nativeapi::ScreenCaptureOptions& result) {
  result = {};
  result.include_cursor = value.include_cursor;
  result.exclude_own_windows = value.exclude_own_windows;
  result.crop_enabled = value.crop_enabled;
  if (!try_to_cpp_rectangle(value.crop, result.crop)) return false;
  return true;
}

inline nativeapi::ScreenCaptureOptions to_cpp_screen_capture_options(const native_screen_capture_options_t& value) {
  nativeapi::ScreenCaptureOptions result = {};
  (void)try_to_cpp_screen_capture_options(value, result);
  return result;
}

#endif  // __cplusplus
