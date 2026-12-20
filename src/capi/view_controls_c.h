// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
#include "string_utils_c.h"
typedef uint64_t native_view_t;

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
  NATIVE_SEPARATOR_ORIENTATION_HORIZONTAL = 0,
  NATIVE_SEPARATOR_ORIENTATION_VERTICAL = 1,
} native_separator_orientation_t;

typedef void (*native_toggle_set_changed_handler_callback_t)(bool arg0, void* user_data);

typedef void (*native_checkbox_set_changed_handler_callback_t)(bool arg0, void* user_data);

typedef void (*native_slider_set_value_changed_handler_callback_t)(double arg0, void* user_data);

typedef void (*native_picker_set_selection_changed_handler_callback_t)(int arg0, void* user_data);

/// Opaque Toggle handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_TOGGLE rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
///
/// A Toggle is a View: this handle is accepted wherever a native_view_t is,
/// including its listener registration.
typedef uint64_t native_toggle_t;

/// Never refers to a live Toggle.
#define NATIVE_INVALID_TOGGLE ((native_toggle_t)0)

/// Opaque Checkbox handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_CHECKBOX rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
///
/// A Checkbox is a View: this handle is accepted wherever a native_view_t is,
/// including its listener registration.
typedef uint64_t native_checkbox_t;

/// Never refers to a live Checkbox.
#define NATIVE_INVALID_CHECKBOX ((native_checkbox_t)0)

/// Opaque Slider handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_SLIDER rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
///
/// A Slider is a View: this handle is accepted wherever a native_view_t is,
/// including its listener registration.
typedef uint64_t native_slider_t;

/// Never refers to a live Slider.
#define NATIVE_INVALID_SLIDER ((native_slider_t)0)

/// Opaque Picker handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_PICKER rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
///
/// A Picker is a View: this handle is accepted wherever a native_view_t is,
/// including its listener registration.
typedef uint64_t native_picker_t;

/// Never refers to a live Picker.
#define NATIVE_INVALID_PICKER ((native_picker_t)0)

/// Opaque ProgressBar handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_PROGRESS_BAR rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
///
/// A ProgressBar is a View: this handle is accepted wherever a native_view_t is,
/// including its listener registration.
typedef uint64_t native_progress_bar_t;

/// Never refers to a live ProgressBar.
#define NATIVE_INVALID_PROGRESS_BAR ((native_progress_bar_t)0)

/// Opaque Separator handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_SEPARATOR rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
///
/// A Separator is a View: this handle is accepted wherever a native_view_t is,
/// including its listener registration.
typedef uint64_t native_separator_t;

/// Never refers to a live Separator.
#define NATIVE_INVALID_SEPARATOR ((native_separator_t)0)

/// Creates a Toggle instance; release it with native_toggle_free().
FFI_PLUGIN_EXPORT
native_toggle_t native_toggle_create(bool is_checked);

FFI_PLUGIN_EXPORT
void native_toggle_set_checked(native_toggle_t toggle, bool is_checked);

FFI_PLUGIN_EXPORT
bool native_toggle_is_checked(native_toggle_t toggle);

FFI_PLUGIN_EXPORT
void native_toggle_set_changed_handler(native_toggle_t toggle, native_toggle_set_changed_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_toggle_free(native_toggle_t toggle);

/// Creates a Checkbox instance; release it with native_checkbox_free().
FFI_PLUGIN_EXPORT
native_checkbox_t native_checkbox_create(const char* text, bool is_checked);

FFI_PLUGIN_EXPORT
void native_checkbox_set_text(native_checkbox_t checkbox, const char* text);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_checkbox_get_text(native_checkbox_t checkbox);

FFI_PLUGIN_EXPORT
void native_checkbox_set_checked(native_checkbox_t checkbox, bool is_checked);

FFI_PLUGIN_EXPORT
bool native_checkbox_is_checked(native_checkbox_t checkbox);

FFI_PLUGIN_EXPORT
void native_checkbox_set_changed_handler(native_checkbox_t checkbox, native_checkbox_set_changed_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_checkbox_free(native_checkbox_t checkbox);

/// Creates a Slider instance; release it with native_slider_free().
FFI_PLUGIN_EXPORT
native_slider_t native_slider_create(double min_value, double max_value, double value);

FFI_PLUGIN_EXPORT
void native_slider_set_value(native_slider_t slider, double value);

FFI_PLUGIN_EXPORT
double native_slider_get_value(native_slider_t slider);

FFI_PLUGIN_EXPORT
void native_slider_set_range(native_slider_t slider, double min_value, double max_value);

FFI_PLUGIN_EXPORT
double native_slider_get_minimum_value(native_slider_t slider);

FFI_PLUGIN_EXPORT
double native_slider_get_maximum_value(native_slider_t slider);

FFI_PLUGIN_EXPORT
void native_slider_set_step(native_slider_t slider, double step);

FFI_PLUGIN_EXPORT
double native_slider_get_step(native_slider_t slider);

FFI_PLUGIN_EXPORT
void native_slider_set_value_changed_handler(native_slider_t slider, native_slider_set_value_changed_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_slider_free(native_slider_t slider);

/// Creates a Picker instance; release it with native_picker_free().
FFI_PLUGIN_EXPORT
native_picker_t native_picker_create(void);

FFI_PLUGIN_EXPORT
void native_picker_set_items(native_picker_t picker, native_string_list_t items);

FFI_PLUGIN_EXPORT
native_string_list_t native_picker_get_items(native_picker_t picker);

FFI_PLUGIN_EXPORT
void native_picker_set_selected_index(native_picker_t picker, int index);

FFI_PLUGIN_EXPORT
int native_picker_get_selected_index(native_picker_t picker);

FFI_PLUGIN_EXPORT
void native_picker_set_selection_changed_handler(native_picker_t picker, native_picker_set_selection_changed_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_picker_free(native_picker_t picker);

/// Creates a ProgressBar instance; release it with native_progress_bar_free().
FFI_PLUGIN_EXPORT
native_progress_bar_t native_progress_bar_create(double value);

FFI_PLUGIN_EXPORT
void native_progress_bar_set_value(native_progress_bar_t progress_bar, double value);

FFI_PLUGIN_EXPORT
double native_progress_bar_get_value(native_progress_bar_t progress_bar);

FFI_PLUGIN_EXPORT
void native_progress_bar_set_indeterminate(native_progress_bar_t progress_bar, bool is_indeterminate);

FFI_PLUGIN_EXPORT
bool native_progress_bar_is_indeterminate(native_progress_bar_t progress_bar);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_progress_bar_free(native_progress_bar_t progress_bar);

/// Creates a Separator instance; release it with native_separator_free().
FFI_PLUGIN_EXPORT
native_separator_t native_separator_create(native_separator_orientation_t orientation);

FFI_PLUGIN_EXPORT
void native_separator_set_orientation(native_separator_t separator, native_separator_orientation_t orientation);

FFI_PLUGIN_EXPORT
native_separator_orientation_t native_separator_get_orientation(native_separator_t separator);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_separator_free(native_separator_t separator);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../view_controls.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_separator_orientation_t to_c_separator_orientation(nativeapi::SeparatorOrientation value);
inline nativeapi::SeparatorOrientation to_cpp_separator_orientation(native_separator_orientation_t value);

inline native_separator_orientation_t to_c_separator_orientation(nativeapi::SeparatorOrientation value) {
  switch (value) {
    case nativeapi::SeparatorOrientation::Horizontal:
      return NATIVE_SEPARATOR_ORIENTATION_HORIZONTAL;
    case nativeapi::SeparatorOrientation::Vertical:
      return NATIVE_SEPARATOR_ORIENTATION_VERTICAL;
    default:
      return NATIVE_SEPARATOR_ORIENTATION_HORIZONTAL;
  }
}

inline nativeapi::SeparatorOrientation to_cpp_separator_orientation(native_separator_orientation_t value) {
  switch (value) {
    case NATIVE_SEPARATOR_ORIENTATION_HORIZONTAL:
      return nativeapi::SeparatorOrientation::Horizontal;
    case NATIVE_SEPARATOR_ORIENTATION_VERTICAL:
      return nativeapi::SeparatorOrientation::Vertical;
    default:
      return static_cast<nativeapi::SeparatorOrientation>(value);
  }
}

#endif  // __cplusplus
