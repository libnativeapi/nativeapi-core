// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
typedef uint64_t native_view_t;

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

typedef void (*native_scroll_view_set_scrolled_handler_callback_t)(double arg0, double arg1, void* user_data);

/// Opaque ScrollView handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_SCROLL_VIEW rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
///
/// A ScrollView is a View: this handle is accepted wherever a native_view_t is,
/// including its listener registration.
typedef uint64_t native_scroll_view_t;

/// Never refers to a live ScrollView.
#define NATIVE_INVALID_SCROLL_VIEW ((native_scroll_view_t)0)

/// Creates a ScrollView instance; release it with native_scroll_view_free().
FFI_PLUGIN_EXPORT
native_scroll_view_t native_scroll_view_create(void);

/// Caller owns the returned handle; release it with native_view_free().
FFI_PLUGIN_EXPORT
native_view_t native_scroll_view_get_content_view(native_scroll_view_t scroll_view);

FFI_PLUGIN_EXPORT
void native_scroll_view_set_content_size(native_scroll_view_t scroll_view, native_size_t size);

FFI_PLUGIN_EXPORT
native_size_t native_scroll_view_get_content_size(native_scroll_view_t scroll_view);

FFI_PLUGIN_EXPORT
void native_scroll_view_set_scroll_axes(native_scroll_view_t scroll_view, bool horizontal, bool vertical);

FFI_PLUGIN_EXPORT
bool native_scroll_view_is_horizontal_scroll_enabled(native_scroll_view_t scroll_view);

FFI_PLUGIN_EXPORT
bool native_scroll_view_is_vertical_scroll_enabled(native_scroll_view_t scroll_view);

FFI_PLUGIN_EXPORT
void native_scroll_view_set_shows_scroll_indicators(native_scroll_view_t scroll_view, bool show);

FFI_PLUGIN_EXPORT
bool native_scroll_view_get_shows_scroll_indicators(native_scroll_view_t scroll_view);

FFI_PLUGIN_EXPORT
void native_scroll_view_set_scroll_offset(native_scroll_view_t scroll_view, native_point_t offset, bool animated);

FFI_PLUGIN_EXPORT
native_point_t native_scroll_view_get_scroll_offset(native_scroll_view_t scroll_view);

FFI_PLUGIN_EXPORT
void native_scroll_view_set_scrolled_handler(native_scroll_view_t scroll_view, native_scroll_view_set_scrolled_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_scroll_view_free(native_scroll_view_t scroll_view);

#ifdef __cplusplus
}
#endif
