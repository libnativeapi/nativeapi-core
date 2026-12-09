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

typedef struct {
  double x;
  double y;
} native_point_t;

typedef struct {
  double width;
  double height;
} native_size_t;

typedef struct {
  double x;
  double y;
  double width;
  double height;
} native_rectangle_t;

typedef struct {
  double top;
  double right;
  double bottom;
  double left;
} native_edge_insets_t;

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_point_free(native_point_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_size_free(native_size_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_rectangle_free(native_rectangle_t* value);

FFI_PLUGIN_EXPORT
native_edge_insets_t native_edge_insets_all(double value);

FFI_PLUGIN_EXPORT
native_edge_insets_t native_edge_insets_symmetric(double vertical, double horizontal);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_edge_insets_free(native_edge_insets_t* value);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../foundation/geometry.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_point_t to_c_point(const nativeapi::Point& value);
inline nativeapi::Point to_cpp_point(const native_point_t& value);
inline native_size_t to_c_size(const nativeapi::Size& value);
inline nativeapi::Size to_cpp_size(const native_size_t& value);
inline native_rectangle_t to_c_rectangle(const nativeapi::Rectangle& value);
inline nativeapi::Rectangle to_cpp_rectangle(const native_rectangle_t& value);
inline native_edge_insets_t to_c_edge_insets(const nativeapi::EdgeInsets& value);
inline nativeapi::EdgeInsets to_cpp_edge_insets(const native_edge_insets_t& value);

inline native_point_t to_c_point(const nativeapi::Point& value) {
  native_point_t result = {};
  result.x = value.x;
  result.y = value.y;
  return result;
}

inline bool try_to_cpp_point(const native_point_t& value, nativeapi::Point& result) {
  result = {};
  result.x = value.x;
  result.y = value.y;
  return true;
}

inline nativeapi::Point to_cpp_point(const native_point_t& value) {
  nativeapi::Point result = {};
  (void)try_to_cpp_point(value, result);
  return result;
}

inline native_size_t to_c_size(const nativeapi::Size& value) {
  native_size_t result = {};
  result.width = value.width;
  result.height = value.height;
  return result;
}

inline bool try_to_cpp_size(const native_size_t& value, nativeapi::Size& result) {
  result = {};
  result.width = value.width;
  result.height = value.height;
  return true;
}

inline nativeapi::Size to_cpp_size(const native_size_t& value) {
  nativeapi::Size result = {};
  (void)try_to_cpp_size(value, result);
  return result;
}

inline native_rectangle_t to_c_rectangle(const nativeapi::Rectangle& value) {
  native_rectangle_t result = {};
  result.x = value.x;
  result.y = value.y;
  result.width = value.width;
  result.height = value.height;
  return result;
}

inline bool try_to_cpp_rectangle(const native_rectangle_t& value, nativeapi::Rectangle& result) {
  result = {};
  result.x = value.x;
  result.y = value.y;
  result.width = value.width;
  result.height = value.height;
  return true;
}

inline nativeapi::Rectangle to_cpp_rectangle(const native_rectangle_t& value) {
  nativeapi::Rectangle result = {};
  (void)try_to_cpp_rectangle(value, result);
  return result;
}

inline native_edge_insets_t to_c_edge_insets(const nativeapi::EdgeInsets& value) {
  native_edge_insets_t result = {};
  result.top = value.top;
  result.right = value.right;
  result.bottom = value.bottom;
  result.left = value.left;
  return result;
}

inline bool try_to_cpp_edge_insets(const native_edge_insets_t& value, nativeapi::EdgeInsets& result) {
  result = {};
  result.top = value.top;
  result.right = value.right;
  result.bottom = value.bottom;
  result.left = value.left;
  return true;
}

inline nativeapi::EdgeInsets to_cpp_edge_insets(const native_edge_insets_t& value) {
  nativeapi::EdgeInsets result = {};
  (void)try_to_cpp_edge_insets(value, result);
  return result;
}

#endif  // __cplusplus
