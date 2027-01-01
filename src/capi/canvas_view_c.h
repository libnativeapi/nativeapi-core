// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common_c.h"
typedef uint64_t native_view_t;

#include "color_c.h"
#include "geometry_c.h"
#include "view_c.h"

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
  NATIVE_STROKE_LINE_CAP_BUTT = 0,
  NATIVE_STROKE_LINE_CAP_ROUND = 1,
  NATIVE_STROKE_LINE_CAP_SQUARE = 2,
} native_stroke_line_cap_t;

typedef enum {
  NATIVE_STROKE_LINE_JOIN_MITER = 0,
  NATIVE_STROKE_LINE_JOIN_ROUND = 1,
  NATIVE_STROKE_LINE_JOIN_BEVEL = 2,
} native_stroke_line_join_t;

typedef struct {
  int op;
  double x1;
  double y1;
  double x2;
  double y2;
  double x3;
  double y3;
} native_path_command_t;

typedef struct {
  native_color_t color;
  double location;
} native_gradient_stop_t;

typedef struct {
  double length;
} native_stroke_dash_t;

typedef struct {
  double width;
  native_stroke_line_cap_t line_cap;
  native_stroke_line_join_t line_join;
  double miter_limit;
  double dash_phase;
} native_canvas_stroke_style_t;

/// Opaque CanvasView handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_CANVAS_VIEW rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
///
/// A CanvasView is a View: this handle is accepted wherever a native_view_t is,
/// including its listener registration.
typedef uint64_t native_canvas_view_t;

/// Never refers to a live CanvasView.
#define NATIVE_INVALID_CANVAS_VIEW ((native_canvas_view_t)0)

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_path_command_free(native_path_command_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_gradient_stop_free(native_gradient_stop_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_stroke_dash_free(native_stroke_dash_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_canvas_stroke_style_free(native_canvas_stroke_style_t* value);

/// Creates a CanvasView instance; release it with native_canvas_view_free().
FFI_PLUGIN_EXPORT
native_canvas_view_t native_canvas_view_create(void);

FFI_PLUGIN_EXPORT
bool native_canvas_view_is_antialiasing_control_supported(void);

FFI_PLUGIN_EXPORT
void native_canvas_view_set_path(native_canvas_view_t canvas_view, const native_path_command_t* commands, size_t commands_count, bool even_odd);

FFI_PLUGIN_EXPORT
void native_canvas_view_set_fill_color(native_canvas_view_t canvas_view, native_color_t color);

FFI_PLUGIN_EXPORT
void native_canvas_view_clear_fill(native_canvas_view_t canvas_view);

FFI_PLUGIN_EXPORT
void native_canvas_view_set_stroke(native_canvas_view_t canvas_view, native_color_t color, double width);

FFI_PLUGIN_EXPORT
void native_canvas_view_set_stroke_style(native_canvas_view_t canvas_view, native_color_t color, native_canvas_stroke_style_t style, const native_stroke_dash_t* dashes, size_t dashes_count);

FFI_PLUGIN_EXPORT
native_canvas_stroke_style_t native_canvas_view_get_stroke_style(native_canvas_view_t canvas_view);

FFI_PLUGIN_EXPORT
native_color_t native_canvas_view_get_stroke_color(native_canvas_view_t canvas_view);

FFI_PLUGIN_EXPORT
bool native_canvas_view_has_stroke(native_canvas_view_t canvas_view);

FFI_PLUGIN_EXPORT
unsigned long native_canvas_view_get_stroke_dash_count(native_canvas_view_t canvas_view);

FFI_PLUGIN_EXPORT
double native_canvas_view_get_stroke_dash_at(native_canvas_view_t canvas_view, unsigned long index);

FFI_PLUGIN_EXPORT
void native_canvas_view_clear_stroke(native_canvas_view_t canvas_view);

FFI_PLUGIN_EXPORT
void native_canvas_view_set_linear_gradient(native_canvas_view_t canvas_view, native_point_t start, native_point_t end, const native_gradient_stop_t* stops, size_t stops_count);

FFI_PLUGIN_EXPORT
void native_canvas_view_set_radial_gradient(native_canvas_view_t canvas_view, native_point_t center, double start_radius, double end_radius, const native_gradient_stop_t* stops, size_t stops_count);

FFI_PLUGIN_EXPORT
void native_canvas_view_set_angular_gradient(native_canvas_view_t canvas_view, native_point_t center, double start_angle_degrees, double end_angle_degrees, const native_gradient_stop_t* stops, size_t stops_count);

FFI_PLUGIN_EXPORT
bool native_canvas_view_set_antialiased(native_canvas_view_t canvas_view, bool is_antialiased);

FFI_PLUGIN_EXPORT
bool native_canvas_view_is_antialiased(native_canvas_view_t canvas_view);

FFI_PLUGIN_EXPORT
void native_canvas_view_clear_drawing(native_canvas_view_t canvas_view);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_canvas_view_free(native_canvas_view_t canvas_view);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../canvas_view.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_stroke_line_cap_t to_c_stroke_line_cap(nativeapi::StrokeLineCap value);
inline nativeapi::StrokeLineCap to_cpp_stroke_line_cap(native_stroke_line_cap_t value);
inline native_stroke_line_join_t to_c_stroke_line_join(nativeapi::StrokeLineJoin value);
inline nativeapi::StrokeLineJoin to_cpp_stroke_line_join(native_stroke_line_join_t value);
inline native_path_command_t to_c_path_command(const nativeapi::PathCommand& value);
inline nativeapi::PathCommand to_cpp_path_command(const native_path_command_t& value);
inline native_gradient_stop_t to_c_gradient_stop(const nativeapi::GradientStop& value);
inline nativeapi::GradientStop to_cpp_gradient_stop(const native_gradient_stop_t& value);
inline native_stroke_dash_t to_c_stroke_dash(const nativeapi::StrokeDash& value);
inline nativeapi::StrokeDash to_cpp_stroke_dash(const native_stroke_dash_t& value);
inline native_canvas_stroke_style_t to_c_canvas_stroke_style(const nativeapi::CanvasStrokeStyle& value);
inline nativeapi::CanvasStrokeStyle to_cpp_canvas_stroke_style(const native_canvas_stroke_style_t& value);

inline native_stroke_line_cap_t to_c_stroke_line_cap(nativeapi::StrokeLineCap value) {
  switch (value) {
    case nativeapi::StrokeLineCap::Butt:
      return NATIVE_STROKE_LINE_CAP_BUTT;
    case nativeapi::StrokeLineCap::Round:
      return NATIVE_STROKE_LINE_CAP_ROUND;
    case nativeapi::StrokeLineCap::Square:
      return NATIVE_STROKE_LINE_CAP_SQUARE;
    default:
      return NATIVE_STROKE_LINE_CAP_BUTT;
  }
}

inline nativeapi::StrokeLineCap to_cpp_stroke_line_cap(native_stroke_line_cap_t value) {
  switch (value) {
    case NATIVE_STROKE_LINE_CAP_BUTT:
      return nativeapi::StrokeLineCap::Butt;
    case NATIVE_STROKE_LINE_CAP_ROUND:
      return nativeapi::StrokeLineCap::Round;
    case NATIVE_STROKE_LINE_CAP_SQUARE:
      return nativeapi::StrokeLineCap::Square;
    default:
      return static_cast<nativeapi::StrokeLineCap>(value);
  }
}

inline native_stroke_line_join_t to_c_stroke_line_join(nativeapi::StrokeLineJoin value) {
  switch (value) {
    case nativeapi::StrokeLineJoin::Miter:
      return NATIVE_STROKE_LINE_JOIN_MITER;
    case nativeapi::StrokeLineJoin::Round:
      return NATIVE_STROKE_LINE_JOIN_ROUND;
    case nativeapi::StrokeLineJoin::Bevel:
      return NATIVE_STROKE_LINE_JOIN_BEVEL;
    default:
      return NATIVE_STROKE_LINE_JOIN_MITER;
  }
}

inline nativeapi::StrokeLineJoin to_cpp_stroke_line_join(native_stroke_line_join_t value) {
  switch (value) {
    case NATIVE_STROKE_LINE_JOIN_MITER:
      return nativeapi::StrokeLineJoin::Miter;
    case NATIVE_STROKE_LINE_JOIN_ROUND:
      return nativeapi::StrokeLineJoin::Round;
    case NATIVE_STROKE_LINE_JOIN_BEVEL:
      return nativeapi::StrokeLineJoin::Bevel;
    default:
      return static_cast<nativeapi::StrokeLineJoin>(value);
  }
}

inline native_path_command_t to_c_path_command(const nativeapi::PathCommand& value) {
  native_path_command_t result = {};
  result.op = value.op;
  result.x1 = value.x1;
  result.y1 = value.y1;
  result.x2 = value.x2;
  result.y2 = value.y2;
  result.x3 = value.x3;
  result.y3 = value.y3;
  return result;
}

inline bool try_to_cpp_path_command(const native_path_command_t& value, nativeapi::PathCommand& result) {
  result = {};
  result.op = value.op;
  result.x1 = value.x1;
  result.y1 = value.y1;
  result.x2 = value.x2;
  result.y2 = value.y2;
  result.x3 = value.x3;
  result.y3 = value.y3;
  return true;
}

inline nativeapi::PathCommand to_cpp_path_command(const native_path_command_t& value) {
  nativeapi::PathCommand result = {};
  (void)try_to_cpp_path_command(value, result);
  return result;
}

inline native_gradient_stop_t to_c_gradient_stop(const nativeapi::GradientStop& value) {
  native_gradient_stop_t result = {};
  result.color = to_c_color(value.color);
  result.location = value.location;
  return result;
}

inline bool try_to_cpp_gradient_stop(const native_gradient_stop_t& value, nativeapi::GradientStop& result) {
  result = {};
  if (!try_to_cpp_color(value.color, result.color)) return false;
  result.location = value.location;
  return true;
}

inline nativeapi::GradientStop to_cpp_gradient_stop(const native_gradient_stop_t& value) {
  nativeapi::GradientStop result = {};
  (void)try_to_cpp_gradient_stop(value, result);
  return result;
}

inline native_stroke_dash_t to_c_stroke_dash(const nativeapi::StrokeDash& value) {
  native_stroke_dash_t result = {};
  result.length = value.length;
  return result;
}

inline bool try_to_cpp_stroke_dash(const native_stroke_dash_t& value, nativeapi::StrokeDash& result) {
  result = {};
  result.length = value.length;
  return true;
}

inline nativeapi::StrokeDash to_cpp_stroke_dash(const native_stroke_dash_t& value) {
  nativeapi::StrokeDash result = {};
  (void)try_to_cpp_stroke_dash(value, result);
  return result;
}

inline native_canvas_stroke_style_t to_c_canvas_stroke_style(const nativeapi::CanvasStrokeStyle& value) {
  native_canvas_stroke_style_t result = {};
  result.width = value.width;
  result.line_cap = to_c_stroke_line_cap(value.line_cap);
  result.line_join = to_c_stroke_line_join(value.line_join);
  result.miter_limit = value.miter_limit;
  result.dash_phase = value.dash_phase;
  return result;
}

inline bool try_to_cpp_canvas_stroke_style(const native_canvas_stroke_style_t& value, nativeapi::CanvasStrokeStyle& result) {
  result = {};
  result.width = value.width;
  result.line_cap = to_cpp_stroke_line_cap(value.line_cap);
  result.line_join = to_cpp_stroke_line_join(value.line_join);
  result.miter_limit = value.miter_limit;
  result.dash_phase = value.dash_phase;
  return true;
}

inline nativeapi::CanvasStrokeStyle to_cpp_canvas_stroke_style(const native_canvas_stroke_style_t& value) {
  nativeapi::CanvasStrokeStyle result = {};
  (void)try_to_cpp_canvas_stroke_style(value, result);
  return result;
}

#endif  // __cplusplus
