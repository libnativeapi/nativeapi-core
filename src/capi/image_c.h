// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
#include "geometry_c.h"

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

typedef struct {
  int width;
  int height;
  native_bytes_t pixels;
} native_image_rgba_buffer_t;

/// Opaque Image handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_IMAGE rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_image_t;

/// Never refers to a live Image.
#define NATIVE_INVALID_IMAGE ((native_image_t)0)

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_image_rgba_buffer_free(native_image_rgba_buffer_t* value);

/// Caller owns the returned handle; release it with native_image_free().
FFI_PLUGIN_EXPORT
native_image_t native_image_from_file(const char* file_path);

/// Caller owns the returned handle; release it with native_image_free().
FFI_PLUGIN_EXPORT
native_image_t native_image_from_base64(const char* base64_data);

/// Caller owns the returned handle; release it with native_image_free().
FFI_PLUGIN_EXPORT
native_image_t native_image_from_bytes(native_bytes_view_t data);

FFI_PLUGIN_EXPORT
native_size_t native_image_get_size(native_image_t image);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_image_get_format(native_image_t image);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_image_to_base64(native_image_t image);

/// Caller owns the returned bytes; free them with free_native_bytes().
FFI_PLUGIN_EXPORT
native_bytes_t native_image_to_png_data(native_image_t image);

/// Caller owns the returned handle; release it with native_image_free().
FFI_PLUGIN_EXPORT
native_image_t native_image_make_thumbnail(native_image_t image, int max_pixel_size);

FFI_PLUGIN_EXPORT
native_image_rgba_buffer_t native_image_decode_oriented_rgba(native_image_t image, int max_dimension);

FFI_PLUGIN_EXPORT
bool native_image_save_to_file(native_image_t image, const char* file_path);

/// Platform-specific native object (NSScreen*, HMONITOR, ...).
FFI_PLUGIN_EXPORT
void* native_image_get_native_object(native_image_t image);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_image_free(native_image_t image);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../image.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_image_rgba_buffer_t to_c_image_rgba_buffer(const nativeapi::ImageRGBABuffer& value);
inline nativeapi::ImageRGBABuffer to_cpp_image_rgba_buffer(const native_image_rgba_buffer_t& value);

inline native_image_rgba_buffer_t to_c_image_rgba_buffer(const nativeapi::ImageRGBABuffer& value) {
  native_image_rgba_buffer_t result = {};
  result.width = value.width;
  result.height = value.height;
  result.pixels = to_c_bytes(value.pixels);
  return result;
}

inline bool try_to_cpp_image_rgba_buffer(const native_image_rgba_buffer_t& value, nativeapi::ImageRGBABuffer& result) {
  result = {};
  result.width = value.width;
  result.height = value.height;
  if (!try_to_cpp_bytes(value.pixels, result.pixels)) return false;
  return true;
}

inline nativeapi::ImageRGBABuffer to_cpp_image_rgba_buffer(const native_image_rgba_buffer_t& value) {
  nativeapi::ImageRGBABuffer result = {};
  (void)try_to_cpp_image_rgba_buffer(value, result);
  return result;
}

#endif  // __cplusplus
