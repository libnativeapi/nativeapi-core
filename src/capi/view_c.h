// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common_c.h"
typedef uint64_t native_event_request_t;
typedef uint64_t native_image_t;
typedef uint64_t native_window_t;

#include "color_c.h"
#include "event_request_c.h"
#include "geometry_c.h"
#include "image_c.h"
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

typedef unsigned int native_view_id_t;

typedef enum {
  NATIVE_VIEW_LAYOUT_ABSOLUTE = 0,
  NATIVE_VIEW_LAYOUT_ROW = 1,
  NATIVE_VIEW_LAYOUT_COLUMN = 2,
} native_view_layout_t;

typedef enum {
  NATIVE_VIEW_ALIGNMENT_STRETCH = 0,
  NATIVE_VIEW_ALIGNMENT_START = 1,
  NATIVE_VIEW_ALIGNMENT_CENTER = 2,
  NATIVE_VIEW_ALIGNMENT_END = 3,
} native_view_alignment_t;

typedef enum {
  NATIVE_TEXT_ALIGNMENT_START = 0,
  NATIVE_TEXT_ALIGNMENT_CENTER = 1,
  NATIVE_TEXT_ALIGNMENT_END = 2,
} native_text_alignment_t;

typedef enum {
  NATIVE_VIEW_CURSOR_INHERIT = 0,
  NATIVE_VIEW_CURSOR_DEFAULT = 1,
  NATIVE_VIEW_CURSOR_POINTER = 2,
  NATIVE_VIEW_CURSOR_TEXT = 3,
  NATIVE_VIEW_CURSOR_CROSSHAIR = 4,
  NATIVE_VIEW_CURSOR_GRAB = 5,
  NATIVE_VIEW_CURSOR_GRABBING = 6,
  NATIVE_VIEW_CURSOR_RESIZE_HORIZONTAL = 7,
  NATIVE_VIEW_CURSOR_RESIZE_VERTICAL = 8,
  NATIVE_VIEW_CURSOR_NOT_ALLOWED = 9,
} native_view_cursor_t;

typedef enum {
  NATIVE_VIEW_BACKEND_NATIVE = 0,
  NATIVE_VIEW_BACKEND_WIN_UI3 = 1,
} native_view_backend_t;

typedef enum {
  NATIVE_VIEW_POINTER_EVENT_KIND_DOWN = 0,
  NATIVE_VIEW_POINTER_EVENT_KIND_MOVE = 1,
  NATIVE_VIEW_POINTER_EVENT_KIND_UP = 2,
  NATIVE_VIEW_POINTER_EVENT_KIND_CANCEL = 3,
  NATIVE_VIEW_POINTER_EVENT_KIND_ENTER = 4,
  NATIVE_VIEW_POINTER_EVENT_KIND_LEAVE = 5,
  NATIVE_VIEW_POINTER_EVENT_KIND_SECONDARY_DOWN = 6,
} native_view_pointer_event_kind_t;

typedef enum {
  NATIVE_TEXT_VIEW_SUBMIT_MODE_NEWLINE = 0,
  NATIVE_TEXT_VIEW_SUBMIT_MODE_RETURN = 1,
  NATIVE_TEXT_VIEW_SUBMIT_MODE_COMMAND_RETURN = 2,
} native_text_view_submit_mode_t;

typedef struct {
  unsigned long start;
  unsigned long length;
} native_text_range_t;

typedef struct {
  char* font_family;
  double font_size;
  int font_weight;
  bool italic;
  double max_width;
  int line_limit;
  double line_spacing;
  double tracking;
} native_text_measure_options_t;

typedef struct {
  char* font_family;
  double font_size;
  int font_weight;
  bool italic;
} native_font_metrics_options_t;

typedef struct {
  bool valid;
  bool is_fallback;
  char* resolved_family;
  double font_size;
  double ascent;
  double descent;
  double leading;
  double line_height;
  double cap_height;
  double x_height;
} native_font_metrics_t;

typedef struct {
  native_view_id_t view_id;
  native_rectangle_t frame;
} native_view_frame_update_t;

typedef struct {
  char* text;
  char* font_family;
  double font_size;
  int font_weight;
  bool italic;
  bool underline;
  bool strikethrough;
  bool has_foreground;
  native_color_t foreground;
  double tracking;
  int link_index;
} native_text_run_t;

/// Opaque View handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_VIEW rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_view_t;

/// Never refers to a live View.
#define NATIVE_INVALID_VIEW ((native_view_t)0)

/// Owning list of View handles.
typedef struct {
  native_view_t* views;
  long count;
} native_view_list_t;

/// Opaque Label handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_LABEL rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
///
/// A Label is a View: this handle is accepted wherever a native_view_t is,
/// including its listener registration.
typedef uint64_t native_label_t;

/// Never refers to a live Label.
#define NATIVE_INVALID_LABEL ((native_label_t)0)

/// Opaque Button handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_BUTTON rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
///
/// A Button is a View: this handle is accepted wherever a native_view_t is,
/// including its listener registration.
typedef uint64_t native_button_t;

/// Never refers to a live Button.
#define NATIVE_INVALID_BUTTON ((native_button_t)0)

/// Opaque TextField handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_TEXT_FIELD rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
///
/// A TextField is a View: this handle is accepted wherever a native_view_t is,
/// including its listener registration.
typedef uint64_t native_text_field_t;

/// Never refers to a live TextField.
#define NATIVE_INVALID_TEXT_FIELD ((native_text_field_t)0)

/// Opaque TextView handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_TEXT_VIEW rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
///
/// A TextView is a View: this handle is accepted wherever a native_view_t is,
/// including its listener registration.
typedef uint64_t native_text_view_t;

/// Never refers to a live TextView.
#define NATIVE_INVALID_TEXT_VIEW ((native_text_view_t)0)

/// Opaque ImageView handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_IMAGE_VIEW rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
///
/// A ImageView is a View: this handle is accepted wherever a native_view_t is,
/// including its listener registration.
typedef uint64_t native_image_view_t;

/// Never refers to a live ImageView.
#define NATIVE_INVALID_IMAGE_VIEW ((native_image_view_t)0)

/// Which concrete ViewEvent arrived.
typedef enum {
  NATIVE_VIEW_EVENT_TYPE_FOCUSED = 0,
  NATIVE_VIEW_EVENT_TYPE_BLURRED = 1,
  NATIVE_VIEW_EVENT_TYPE_BUTTON_CLICKED = 2,
  NATIVE_VIEW_EVENT_TYPE_TEXT_FIELD_CHANGED = 3,
  NATIVE_VIEW_EVENT_TYPE_TEXT_FIELD_SUBMITTED = 4,
  NATIVE_VIEW_EVENT_TYPE_UPDATING = 5,
  NATIVE_VIEW_EVENT_TYPE_RESIZED = 6,
  NATIVE_VIEW_EVENT_TYPE_POINTER = 7,
  NATIVE_VIEW_EVENT_TYPE_SCROLL = 8,
  NATIVE_VIEW_EVENT_TYPE_KEY = 9,
  NATIVE_VIEW_EVENT_TYPE_TEXT_VIEW_CHANGED = 10,
  NATIVE_VIEW_EVENT_TYPE_TEXT_VIEW_SUBMITTED = 11,
  NATIVE_VIEW_EVENT_TYPE_TEXT_VIEW_CONTENT_HEIGHT_CHANGED = 12,
  NATIVE_VIEW_EVENT_TYPE_TEXT_VIEW_PASTE_REQUESTED = 13,
} native_view_event_type_t;

/// One ViewEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_view_event_type_t type;
  native_view_id_t view_id;
  union {
    struct {
      char* text;
    } text_field_changed;
    struct {
      native_size_t new_size;
    } resized;
    struct {
      native_view_pointer_event_kind_t kind;
      double root_x;
      double root_y;
      int modifiers;
      int click_count;
    } pointer;
    struct {
      double root_x;
      double root_y;
      double delta_x;
      double delta_y;
      int modifiers;
    } scroll;
    struct {
      int key_code;
      bool key_down;
      int modifiers;
      char* characters;
      native_event_request_t request;
    } key;
    struct {
      char* text;
    } text_view_changed;
    struct {
      double content_height;
    } text_view_content_height_changed;
    struct {
      native_event_request_t request;
    } text_view_paste_requested;
  } data;
} native_view_event_t;

typedef void (*native_view_event_callback_t)(const native_view_event_t* event, void* user_data);
typedef void (*native_view_event_callback_t_async)(const native_view_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_text_range_free(native_text_range_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_text_measure_options_free(native_text_measure_options_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_font_metrics_options_free(native_font_metrics_options_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_font_metrics_free(native_font_metrics_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_view_frame_update_free(native_view_frame_update_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_text_run_free(native_text_run_t* value);

/// Creates a View instance; release it with native_view_free().
FFI_PLUGIN_EXPORT
native_view_t native_view_create(void);

/// Creates a View instance; release it with native_view_free().
FFI_PLUGIN_EXPORT
native_view_t native_view_create_with_native_view(void* native_view);

FFI_PLUGIN_EXPORT
bool native_view_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_view_is_backend_supported(native_view_backend_t backend);

FFI_PLUGIN_EXPORT
bool native_view_set_default_backend(native_view_backend_t backend);

FFI_PLUGIN_EXPORT
native_view_backend_t native_view_get_default_backend(void);

FFI_PLUGIN_EXPORT
void native_view_begin_updates(void);

FFI_PLUGIN_EXPORT
void native_view_end_updates(bool redraw);

FFI_PLUGIN_EXPORT
bool native_view_is_updating(void);

FFI_PLUGIN_EXPORT
void native_view_set_frames(const native_view_frame_update_t* updates, size_t updates_count);

FFI_PLUGIN_EXPORT
native_size_t native_view_measure_text(const char* text, native_text_measure_options_t options);

FFI_PLUGIN_EXPORT
native_font_metrics_t native_view_measure_font_metrics(native_font_metrics_options_t options);

FFI_PLUGIN_EXPORT
bool native_view_request_update(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_cancel_update(native_view_t view);

FFI_PLUGIN_EXPORT
bool native_view_is_update_pending(native_view_t view);

FFI_PLUGIN_EXPORT
native_view_id_t native_view_get_id(native_view_t view);

FFI_PLUGIN_EXPORT
native_view_backend_t native_view_get_backend(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_add_subview(native_view_t view, native_view_t subview);

FFI_PLUGIN_EXPORT
void native_view_insert_subview(native_view_t view, unsigned long index, native_view_t subview);

FFI_PLUGIN_EXPORT
bool native_view_remove_subview(native_view_t view, native_view_t subview);

FFI_PLUGIN_EXPORT
bool native_view_remove_subview_at(native_view_t view, unsigned long index);

FFI_PLUGIN_EXPORT
void native_view_clear_subviews(native_view_t view);

FFI_PLUGIN_EXPORT
unsigned long native_view_get_subview_count(native_view_t view);

/// Caller owns the returned handle; release it with native_view_free().
FFI_PLUGIN_EXPORT
native_view_t native_view_get_subview_at(native_view_t view, unsigned long index);

FFI_PLUGIN_EXPORT
native_view_list_t native_view_get_subviews(native_view_t view);

/// Caller owns the returned handle; release it with native_view_free().
FFI_PLUGIN_EXPORT
native_view_t native_view_get_parent(native_view_t view);

/// Caller owns the returned handle; release it with native_window_free().
FFI_PLUGIN_EXPORT
native_window_t native_view_get_window(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_frame(native_view_t view, native_rectangle_t frame);

FFI_PLUGIN_EXPORT
native_rectangle_t native_view_get_frame(native_view_t view);

FFI_PLUGIN_EXPORT
native_rectangle_t native_view_get_bounds_in_root(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_preferred_size(native_view_t view, native_size_t size);

FFI_PLUGIN_EXPORT
native_size_t native_view_get_preferred_size(native_view_t view);

FFI_PLUGIN_EXPORT
native_size_t native_view_get_intrinsic_size(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_flex(native_view_t view, double flex);

FFI_PLUGIN_EXPORT
double native_view_get_flex(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_alignment(native_view_t view, native_view_alignment_t alignment);

FFI_PLUGIN_EXPORT
native_view_alignment_t native_view_get_alignment(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_layout(native_view_t view, native_view_layout_t layout);

FFI_PLUGIN_EXPORT
native_view_layout_t native_view_get_layout(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_spacing(native_view_t view, double spacing);

FFI_PLUGIN_EXPORT
double native_view_get_spacing(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_padding(native_view_t view, native_edge_insets_t padding);

FFI_PLUGIN_EXPORT
native_edge_insets_t native_view_get_padding(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_visible(native_view_t view, bool is_visible);

FFI_PLUGIN_EXPORT
bool native_view_is_visible(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_enabled(native_view_t view, bool is_enabled);

FFI_PLUGIN_EXPORT
bool native_view_is_enabled(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_background_color(native_view_t view, native_color_t color);

FFI_PLUGIN_EXPORT
native_color_t native_view_get_background_color(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_border(native_view_t view, native_color_t color, double width);

FFI_PLUGIN_EXPORT
native_color_t native_view_get_border_color(native_view_t view);

FFI_PLUGIN_EXPORT
double native_view_get_border_width(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_corner_radius(native_view_t view, double radius);

FFI_PLUGIN_EXPORT
double native_view_get_corner_radius(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_opacity(native_view_t view, double opacity);

FFI_PLUGIN_EXPORT
double native_view_get_opacity(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_clip_to_bounds(native_view_t view, bool is_clip_to_bounds);

FFI_PLUGIN_EXPORT
bool native_view_is_clip_to_bounds(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_hit_test_visible(native_view_t view, bool is_hit_test_visible);

FFI_PLUGIN_EXPORT
bool native_view_is_hit_test_visible(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_inactive_hover_enabled(native_view_t view, bool is_inactive_hover_enabled);

FFI_PLUGIN_EXPORT
bool native_view_is_inactive_hover_enabled(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_shadow(native_view_t view, native_color_t color, double radius, double offset_x, double offset_y);

FFI_PLUGIN_EXPORT
void native_view_clear_shadow(native_view_t view);

FFI_PLUGIN_EXPORT
bool native_view_has_shadow(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_transform(native_view_t view, double scale_x, double scale_y, double rotation_degrees);

FFI_PLUGIN_EXPORT
void native_view_reset_transform(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_tooltip(native_view_t view, const char* tooltip);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_view_get_tooltip(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_cursor(native_view_t view, native_view_cursor_t cursor);

FFI_PLUGIN_EXPORT
native_view_cursor_t native_view_get_cursor(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_set_accessibility_label(native_view_t view, const char* label);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_view_get_accessibility_label(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_focus(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_blur(native_view_t view);

FFI_PLUGIN_EXPORT
bool native_view_is_focused(native_view_t view);

/// Platform-specific native object (NSScreen*, HMONITOR, ...).
FFI_PLUGIN_EXPORT
void* native_view_get_native_object(native_view_t view);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_view_free(native_view_t view);

/// Frees the array and releases every handle it contains.
FFI_PLUGIN_EXPORT
void native_view_list_free(native_view_list_t* list);

/// Frees only the array; the caller takes over the handles.
FFI_PLUGIN_EXPORT
void native_view_list_release(native_view_list_t* list);

/// Registers @p callback for every ViewEvent this View emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_view_add_listener(native_view_t view, native_view_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_view_add_listener_async(native_view_t view, native_view_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_view_remove_listener(native_view_t view, native_listener_id_t listener_id);

/// Creates a Label instance; release it with native_label_free().
FFI_PLUGIN_EXPORT
native_label_t native_label_create(const char* text);

FFI_PLUGIN_EXPORT
void native_label_set_text(native_label_t label, const char* text);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_label_get_text(native_label_t label);

FFI_PLUGIN_EXPORT
void native_label_set_text_color(native_label_t label, native_color_t color);

FFI_PLUGIN_EXPORT
native_color_t native_label_get_text_color(native_label_t label);

FFI_PLUGIN_EXPORT
void native_label_set_font_size(native_label_t label, double size);

FFI_PLUGIN_EXPORT
double native_label_get_font_size(native_label_t label);

FFI_PLUGIN_EXPORT
void native_label_set_font_family(native_label_t label, const char* family);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_label_get_font_family(native_label_t label);

FFI_PLUGIN_EXPORT
void native_label_set_font_weight(native_label_t label, int weight);

FFI_PLUGIN_EXPORT
int native_label_get_font_weight(native_label_t label);

FFI_PLUGIN_EXPORT
void native_label_set_text_alignment(native_label_t label, native_text_alignment_t alignment);

FFI_PLUGIN_EXPORT
native_text_alignment_t native_label_get_text_alignment(native_label_t label);

FFI_PLUGIN_EXPORT
void native_label_set_line_limit(native_label_t label, int limit);

FFI_PLUGIN_EXPORT
int native_label_get_line_limit(native_label_t label);

FFI_PLUGIN_EXPORT
void native_label_set_line_height(native_label_t label, double height);

FFI_PLUGIN_EXPORT
double native_label_get_line_height(native_label_t label);

FFI_PLUGIN_EXPORT
void native_label_set_line_spacing(native_label_t label, double spacing);

FFI_PLUGIN_EXPORT
double native_label_get_line_spacing(native_label_t label);

FFI_PLUGIN_EXPORT
void native_label_set_tracking(native_label_t label, double tracking);

FFI_PLUGIN_EXPORT
double native_label_get_tracking(native_label_t label);

FFI_PLUGIN_EXPORT
void native_label_set_text_runs(native_label_t label, const native_text_run_t* runs, size_t runs_count);

FFI_PLUGIN_EXPORT
void native_label_clear_text_runs(native_label_t label);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_label_free(native_label_t label);

/// Creates a Button instance; release it with native_button_free().
FFI_PLUGIN_EXPORT
native_button_t native_button_create(const char* text);

FFI_PLUGIN_EXPORT
void native_button_set_text(native_button_t button, const char* text);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_button_get_text(native_button_t button);

FFI_PLUGIN_EXPORT
void native_button_set_font_size(native_button_t button, double size);

FFI_PLUGIN_EXPORT
double native_button_get_font_size(native_button_t button);

FFI_PLUGIN_EXPORT
void native_button_set_font_family(native_button_t button, const char* family);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_button_get_font_family(native_button_t button);

FFI_PLUGIN_EXPORT
void native_button_set_font_weight(native_button_t button, int weight);

FFI_PLUGIN_EXPORT
int native_button_get_font_weight(native_button_t button);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_button_free(native_button_t button);

/// Creates a TextField instance; release it with native_text_field_free().
FFI_PLUGIN_EXPORT
native_text_field_t native_text_field_create(const char* text);

FFI_PLUGIN_EXPORT
void native_text_field_set_text(native_text_field_t text_field, const char* text);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_text_field_get_text(native_text_field_t text_field);

FFI_PLUGIN_EXPORT
void native_text_field_set_text_color(native_text_field_t text_field, native_color_t color);

FFI_PLUGIN_EXPORT
native_color_t native_text_field_get_text_color(native_text_field_t text_field);

FFI_PLUGIN_EXPORT
void native_text_field_set_font_size(native_text_field_t text_field, double size);

FFI_PLUGIN_EXPORT
double native_text_field_get_font_size(native_text_field_t text_field);

FFI_PLUGIN_EXPORT
void native_text_field_set_font_family(native_text_field_t text_field, const char* family);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_text_field_get_font_family(native_text_field_t text_field);

FFI_PLUGIN_EXPORT
void native_text_field_set_font_weight(native_text_field_t text_field, int weight);

FFI_PLUGIN_EXPORT
int native_text_field_get_font_weight(native_text_field_t text_field);

FFI_PLUGIN_EXPORT
void native_text_field_set_text_alignment(native_text_field_t text_field, native_text_alignment_t alignment);

FFI_PLUGIN_EXPORT
native_text_alignment_t native_text_field_get_text_alignment(native_text_field_t text_field);

FFI_PLUGIN_EXPORT
void native_text_field_set_placeholder(native_text_field_t text_field, const char* placeholder);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_text_field_get_placeholder(native_text_field_t text_field);

FFI_PLUGIN_EXPORT
void native_text_field_set_editable(native_text_field_t text_field, bool is_editable);

FFI_PLUGIN_EXPORT
bool native_text_field_is_editable(native_text_field_t text_field);

FFI_PLUGIN_EXPORT
void native_text_field_set_secure(native_text_field_t text_field, bool is_secure);

FFI_PLUGIN_EXPORT
bool native_text_field_is_secure(native_text_field_t text_field);

FFI_PLUGIN_EXPORT
void native_text_field_set_multiline(native_text_field_t text_field, bool is_multiline);

FFI_PLUGIN_EXPORT
bool native_text_field_is_multiline(native_text_field_t text_field);

FFI_PLUGIN_EXPORT
void native_text_field_set_bordered(native_text_field_t text_field, bool is_bordered);

FFI_PLUGIN_EXPORT
bool native_text_field_is_bordered(native_text_field_t text_field);

FFI_PLUGIN_EXPORT
void native_text_field_set_selection(native_text_field_t text_field, native_text_range_t range);

FFI_PLUGIN_EXPORT
native_text_range_t native_text_field_get_selection(native_text_field_t text_field);

FFI_PLUGIN_EXPORT
bool native_text_field_is_composing(native_text_field_t text_field);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_text_field_free(native_text_field_t text_field);

/// Creates a TextView instance; release it with native_text_view_free().
FFI_PLUGIN_EXPORT
native_text_view_t native_text_view_create(const char* text);

FFI_PLUGIN_EXPORT
void native_text_view_set_text(native_text_view_t text_view, const char* text);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_text_view_get_text(native_text_view_t text_view);

FFI_PLUGIN_EXPORT
void native_text_view_set_editable(native_text_view_t text_view, bool is_editable);

FFI_PLUGIN_EXPORT
bool native_text_view_is_editable(native_text_view_t text_view);

FFI_PLUGIN_EXPORT
void native_text_view_set_selectable(native_text_view_t text_view, bool is_selectable);

FFI_PLUGIN_EXPORT
bool native_text_view_is_selectable(native_text_view_t text_view);

FFI_PLUGIN_EXPORT
void native_text_view_set_font_size(native_text_view_t text_view, double font_size);

FFI_PLUGIN_EXPORT
double native_text_view_get_font_size(native_text_view_t text_view);

FFI_PLUGIN_EXPORT
void native_text_view_set_line_height(native_text_view_t text_view, double line_height);

FFI_PLUGIN_EXPORT
double native_text_view_get_line_height(native_text_view_t text_view);

FFI_PLUGIN_EXPORT
void native_text_view_set_selection_color(native_text_view_t text_view, native_color_t selection_color);

FFI_PLUGIN_EXPORT
native_color_t native_text_view_get_selection_color(native_text_view_t text_view);

FFI_PLUGIN_EXPORT
void native_text_view_set_placeholder(native_text_view_t text_view, const char* placeholder);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_text_view_get_placeholder(native_text_view_t text_view);

FFI_PLUGIN_EXPORT
void native_text_view_set_placeholder_color(native_text_view_t text_view, native_color_t placeholder_color);

FFI_PLUGIN_EXPORT
native_color_t native_text_view_get_placeholder_color(native_text_view_t text_view);

FFI_PLUGIN_EXPORT
void native_text_view_set_placeholder_wrapped(native_text_view_t text_view, bool is_placeholder_wrapped);

FFI_PLUGIN_EXPORT
bool native_text_view_is_placeholder_wrapped(native_text_view_t text_view);

FFI_PLUGIN_EXPORT
void native_text_view_set_submit_mode(native_text_view_t text_view, native_text_view_submit_mode_t submit_mode);

FFI_PLUGIN_EXPORT
native_text_view_submit_mode_t native_text_view_get_submit_mode(native_text_view_t text_view);

FFI_PLUGIN_EXPORT
void native_text_view_set_accessibility_identifier(native_text_view_t text_view, const char* accessibility_identifier);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_text_view_get_accessibility_identifier(native_text_view_t text_view);

FFI_PLUGIN_EXPORT
bool native_text_view_is_composing(native_text_view_t text_view);

FFI_PLUGIN_EXPORT
void native_text_view_select_all(native_text_view_t text_view);

FFI_PLUGIN_EXPORT
double native_text_view_get_content_height(native_text_view_t text_view);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_text_view_free(native_text_view_t text_view);

/// Creates a ImageView instance; release it with native_image_view_free().
FFI_PLUGIN_EXPORT
native_image_view_t native_image_view_create(void);

FFI_PLUGIN_EXPORT
void native_image_view_set_image(native_image_view_t image_view, native_image_t image);

/// Caller owns the returned handle; release it with native_image_free().
FFI_PLUGIN_EXPORT
native_image_t native_image_view_get_image(native_image_view_t image_view);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_image_view_free(native_image_view_t image_view);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class ViewEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_view_event(const nativeapi::ViewEvent& event, native_view_event_t* out);
/// Releases everything to_c_view_event() allocated.
void free_c_view_event(native_view_event_t* value);

#endif

#ifdef __cplusplus
#include "../view.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_view_layout_t to_c_view_layout(nativeapi::ViewLayout value);
inline nativeapi::ViewLayout to_cpp_view_layout(native_view_layout_t value);
inline native_view_alignment_t to_c_view_alignment(nativeapi::ViewAlignment value);
inline nativeapi::ViewAlignment to_cpp_view_alignment(native_view_alignment_t value);
inline native_text_alignment_t to_c_text_alignment(nativeapi::TextAlignment value);
inline nativeapi::TextAlignment to_cpp_text_alignment(native_text_alignment_t value);
inline native_view_cursor_t to_c_view_cursor(nativeapi::ViewCursor value);
inline nativeapi::ViewCursor to_cpp_view_cursor(native_view_cursor_t value);
inline native_view_backend_t to_c_view_backend(nativeapi::ViewBackend value);
inline nativeapi::ViewBackend to_cpp_view_backend(native_view_backend_t value);
inline native_view_pointer_event_kind_t to_c_view_pointer_event_kind(nativeapi::ViewPointerEventKind value);
inline nativeapi::ViewPointerEventKind to_cpp_view_pointer_event_kind(native_view_pointer_event_kind_t value);
inline native_text_view_submit_mode_t to_c_text_view_submit_mode(nativeapi::TextViewSubmitMode value);
inline nativeapi::TextViewSubmitMode to_cpp_text_view_submit_mode(native_text_view_submit_mode_t value);
inline native_text_range_t to_c_text_range(const nativeapi::TextRange& value);
inline nativeapi::TextRange to_cpp_text_range(const native_text_range_t& value);
inline native_text_measure_options_t to_c_text_measure_options(const nativeapi::TextMeasureOptions& value);
inline nativeapi::TextMeasureOptions to_cpp_text_measure_options(const native_text_measure_options_t& value);
inline native_font_metrics_options_t to_c_font_metrics_options(const nativeapi::FontMetricsOptions& value);
inline nativeapi::FontMetricsOptions to_cpp_font_metrics_options(const native_font_metrics_options_t& value);
inline native_font_metrics_t to_c_font_metrics(const nativeapi::FontMetrics& value);
inline nativeapi::FontMetrics to_cpp_font_metrics(const native_font_metrics_t& value);
inline native_view_frame_update_t to_c_view_frame_update(const nativeapi::ViewFrameUpdate& value);
inline nativeapi::ViewFrameUpdate to_cpp_view_frame_update(const native_view_frame_update_t& value);
inline native_text_run_t to_c_text_run(const nativeapi::TextRun& value);
inline nativeapi::TextRun to_cpp_text_run(const native_text_run_t& value);

inline native_view_layout_t to_c_view_layout(nativeapi::ViewLayout value) {
  switch (value) {
    case nativeapi::ViewLayout::Absolute:
      return NATIVE_VIEW_LAYOUT_ABSOLUTE;
    case nativeapi::ViewLayout::Row:
      return NATIVE_VIEW_LAYOUT_ROW;
    case nativeapi::ViewLayout::Column:
      return NATIVE_VIEW_LAYOUT_COLUMN;
    default:
      return NATIVE_VIEW_LAYOUT_ABSOLUTE;
  }
}

inline nativeapi::ViewLayout to_cpp_view_layout(native_view_layout_t value) {
  switch (value) {
    case NATIVE_VIEW_LAYOUT_ABSOLUTE:
      return nativeapi::ViewLayout::Absolute;
    case NATIVE_VIEW_LAYOUT_ROW:
      return nativeapi::ViewLayout::Row;
    case NATIVE_VIEW_LAYOUT_COLUMN:
      return nativeapi::ViewLayout::Column;
    default:
      return static_cast<nativeapi::ViewLayout>(value);
  }
}

inline native_view_alignment_t to_c_view_alignment(nativeapi::ViewAlignment value) {
  switch (value) {
    case nativeapi::ViewAlignment::Stretch:
      return NATIVE_VIEW_ALIGNMENT_STRETCH;
    case nativeapi::ViewAlignment::Start:
      return NATIVE_VIEW_ALIGNMENT_START;
    case nativeapi::ViewAlignment::Center:
      return NATIVE_VIEW_ALIGNMENT_CENTER;
    case nativeapi::ViewAlignment::End:
      return NATIVE_VIEW_ALIGNMENT_END;
    default:
      return NATIVE_VIEW_ALIGNMENT_STRETCH;
  }
}

inline nativeapi::ViewAlignment to_cpp_view_alignment(native_view_alignment_t value) {
  switch (value) {
    case NATIVE_VIEW_ALIGNMENT_STRETCH:
      return nativeapi::ViewAlignment::Stretch;
    case NATIVE_VIEW_ALIGNMENT_START:
      return nativeapi::ViewAlignment::Start;
    case NATIVE_VIEW_ALIGNMENT_CENTER:
      return nativeapi::ViewAlignment::Center;
    case NATIVE_VIEW_ALIGNMENT_END:
      return nativeapi::ViewAlignment::End;
    default:
      return static_cast<nativeapi::ViewAlignment>(value);
  }
}

inline native_text_alignment_t to_c_text_alignment(nativeapi::TextAlignment value) {
  switch (value) {
    case nativeapi::TextAlignment::Start:
      return NATIVE_TEXT_ALIGNMENT_START;
    case nativeapi::TextAlignment::Center:
      return NATIVE_TEXT_ALIGNMENT_CENTER;
    case nativeapi::TextAlignment::End:
      return NATIVE_TEXT_ALIGNMENT_END;
    default:
      return NATIVE_TEXT_ALIGNMENT_START;
  }
}

inline nativeapi::TextAlignment to_cpp_text_alignment(native_text_alignment_t value) {
  switch (value) {
    case NATIVE_TEXT_ALIGNMENT_START:
      return nativeapi::TextAlignment::Start;
    case NATIVE_TEXT_ALIGNMENT_CENTER:
      return nativeapi::TextAlignment::Center;
    case NATIVE_TEXT_ALIGNMENT_END:
      return nativeapi::TextAlignment::End;
    default:
      return static_cast<nativeapi::TextAlignment>(value);
  }
}

inline native_view_cursor_t to_c_view_cursor(nativeapi::ViewCursor value) {
  switch (value) {
    case nativeapi::ViewCursor::Inherit:
      return NATIVE_VIEW_CURSOR_INHERIT;
    case nativeapi::ViewCursor::Default:
      return NATIVE_VIEW_CURSOR_DEFAULT;
    case nativeapi::ViewCursor::Pointer:
      return NATIVE_VIEW_CURSOR_POINTER;
    case nativeapi::ViewCursor::Text:
      return NATIVE_VIEW_CURSOR_TEXT;
    case nativeapi::ViewCursor::Crosshair:
      return NATIVE_VIEW_CURSOR_CROSSHAIR;
    case nativeapi::ViewCursor::Grab:
      return NATIVE_VIEW_CURSOR_GRAB;
    case nativeapi::ViewCursor::Grabbing:
      return NATIVE_VIEW_CURSOR_GRABBING;
    case nativeapi::ViewCursor::ResizeHorizontal:
      return NATIVE_VIEW_CURSOR_RESIZE_HORIZONTAL;
    case nativeapi::ViewCursor::ResizeVertical:
      return NATIVE_VIEW_CURSOR_RESIZE_VERTICAL;
    case nativeapi::ViewCursor::NotAllowed:
      return NATIVE_VIEW_CURSOR_NOT_ALLOWED;
    default:
      return NATIVE_VIEW_CURSOR_INHERIT;
  }
}

inline nativeapi::ViewCursor to_cpp_view_cursor(native_view_cursor_t value) {
  switch (value) {
    case NATIVE_VIEW_CURSOR_INHERIT:
      return nativeapi::ViewCursor::Inherit;
    case NATIVE_VIEW_CURSOR_DEFAULT:
      return nativeapi::ViewCursor::Default;
    case NATIVE_VIEW_CURSOR_POINTER:
      return nativeapi::ViewCursor::Pointer;
    case NATIVE_VIEW_CURSOR_TEXT:
      return nativeapi::ViewCursor::Text;
    case NATIVE_VIEW_CURSOR_CROSSHAIR:
      return nativeapi::ViewCursor::Crosshair;
    case NATIVE_VIEW_CURSOR_GRAB:
      return nativeapi::ViewCursor::Grab;
    case NATIVE_VIEW_CURSOR_GRABBING:
      return nativeapi::ViewCursor::Grabbing;
    case NATIVE_VIEW_CURSOR_RESIZE_HORIZONTAL:
      return nativeapi::ViewCursor::ResizeHorizontal;
    case NATIVE_VIEW_CURSOR_RESIZE_VERTICAL:
      return nativeapi::ViewCursor::ResizeVertical;
    case NATIVE_VIEW_CURSOR_NOT_ALLOWED:
      return nativeapi::ViewCursor::NotAllowed;
    default:
      return static_cast<nativeapi::ViewCursor>(value);
  }
}

inline native_view_backend_t to_c_view_backend(nativeapi::ViewBackend value) {
  switch (value) {
    case nativeapi::ViewBackend::Native:
      return NATIVE_VIEW_BACKEND_NATIVE;
    case nativeapi::ViewBackend::WinUI3:
      return NATIVE_VIEW_BACKEND_WIN_UI3;
    default:
      return NATIVE_VIEW_BACKEND_NATIVE;
  }
}

inline nativeapi::ViewBackend to_cpp_view_backend(native_view_backend_t value) {
  switch (value) {
    case NATIVE_VIEW_BACKEND_NATIVE:
      return nativeapi::ViewBackend::Native;
    case NATIVE_VIEW_BACKEND_WIN_UI3:
      return nativeapi::ViewBackend::WinUI3;
    default:
      return static_cast<nativeapi::ViewBackend>(value);
  }
}

inline native_view_pointer_event_kind_t to_c_view_pointer_event_kind(nativeapi::ViewPointerEventKind value) {
  switch (value) {
    case nativeapi::ViewPointerEventKind::Down:
      return NATIVE_VIEW_POINTER_EVENT_KIND_DOWN;
    case nativeapi::ViewPointerEventKind::Move:
      return NATIVE_VIEW_POINTER_EVENT_KIND_MOVE;
    case nativeapi::ViewPointerEventKind::Up:
      return NATIVE_VIEW_POINTER_EVENT_KIND_UP;
    case nativeapi::ViewPointerEventKind::Cancel:
      return NATIVE_VIEW_POINTER_EVENT_KIND_CANCEL;
    case nativeapi::ViewPointerEventKind::Enter:
      return NATIVE_VIEW_POINTER_EVENT_KIND_ENTER;
    case nativeapi::ViewPointerEventKind::Leave:
      return NATIVE_VIEW_POINTER_EVENT_KIND_LEAVE;
    case nativeapi::ViewPointerEventKind::SecondaryDown:
      return NATIVE_VIEW_POINTER_EVENT_KIND_SECONDARY_DOWN;
    default:
      return NATIVE_VIEW_POINTER_EVENT_KIND_DOWN;
  }
}

inline nativeapi::ViewPointerEventKind to_cpp_view_pointer_event_kind(native_view_pointer_event_kind_t value) {
  switch (value) {
    case NATIVE_VIEW_POINTER_EVENT_KIND_DOWN:
      return nativeapi::ViewPointerEventKind::Down;
    case NATIVE_VIEW_POINTER_EVENT_KIND_MOVE:
      return nativeapi::ViewPointerEventKind::Move;
    case NATIVE_VIEW_POINTER_EVENT_KIND_UP:
      return nativeapi::ViewPointerEventKind::Up;
    case NATIVE_VIEW_POINTER_EVENT_KIND_CANCEL:
      return nativeapi::ViewPointerEventKind::Cancel;
    case NATIVE_VIEW_POINTER_EVENT_KIND_ENTER:
      return nativeapi::ViewPointerEventKind::Enter;
    case NATIVE_VIEW_POINTER_EVENT_KIND_LEAVE:
      return nativeapi::ViewPointerEventKind::Leave;
    case NATIVE_VIEW_POINTER_EVENT_KIND_SECONDARY_DOWN:
      return nativeapi::ViewPointerEventKind::SecondaryDown;
    default:
      return static_cast<nativeapi::ViewPointerEventKind>(value);
  }
}

inline native_text_view_submit_mode_t to_c_text_view_submit_mode(nativeapi::TextViewSubmitMode value) {
  switch (value) {
    case nativeapi::TextViewSubmitMode::Newline:
      return NATIVE_TEXT_VIEW_SUBMIT_MODE_NEWLINE;
    case nativeapi::TextViewSubmitMode::Return:
      return NATIVE_TEXT_VIEW_SUBMIT_MODE_RETURN;
    case nativeapi::TextViewSubmitMode::CommandReturn:
      return NATIVE_TEXT_VIEW_SUBMIT_MODE_COMMAND_RETURN;
    default:
      return NATIVE_TEXT_VIEW_SUBMIT_MODE_NEWLINE;
  }
}

inline nativeapi::TextViewSubmitMode to_cpp_text_view_submit_mode(native_text_view_submit_mode_t value) {
  switch (value) {
    case NATIVE_TEXT_VIEW_SUBMIT_MODE_NEWLINE:
      return nativeapi::TextViewSubmitMode::Newline;
    case NATIVE_TEXT_VIEW_SUBMIT_MODE_RETURN:
      return nativeapi::TextViewSubmitMode::Return;
    case NATIVE_TEXT_VIEW_SUBMIT_MODE_COMMAND_RETURN:
      return nativeapi::TextViewSubmitMode::CommandReturn;
    default:
      return static_cast<nativeapi::TextViewSubmitMode>(value);
  }
}

inline native_text_range_t to_c_text_range(const nativeapi::TextRange& value) {
  native_text_range_t result = {};
  result.start = value.start;
  result.length = value.length;
  return result;
}

inline bool try_to_cpp_text_range(const native_text_range_t& value, nativeapi::TextRange& result) {
  result = {};
  result.start = value.start;
  result.length = value.length;
  return true;
}

inline nativeapi::TextRange to_cpp_text_range(const native_text_range_t& value) {
  nativeapi::TextRange result = {};
  (void)try_to_cpp_text_range(value, result);
  return result;
}

inline native_text_measure_options_t to_c_text_measure_options(const nativeapi::TextMeasureOptions& value) {
  native_text_measure_options_t result = {};
  result.font_family = to_c_str(value.font_family);
  result.font_size = value.font_size;
  result.font_weight = value.font_weight;
  result.italic = value.italic;
  result.max_width = value.max_width;
  result.line_limit = value.line_limit;
  result.line_spacing = value.line_spacing;
  result.tracking = value.tracking;
  return result;
}

inline bool try_to_cpp_text_measure_options(const native_text_measure_options_t& value, nativeapi::TextMeasureOptions& result) {
  result = {};
  result.font_family = value.font_family ? value.font_family : "";
  result.font_size = value.font_size;
  result.font_weight = value.font_weight;
  result.italic = value.italic;
  result.max_width = value.max_width;
  result.line_limit = value.line_limit;
  result.line_spacing = value.line_spacing;
  result.tracking = value.tracking;
  return true;
}

inline nativeapi::TextMeasureOptions to_cpp_text_measure_options(const native_text_measure_options_t& value) {
  nativeapi::TextMeasureOptions result = {};
  (void)try_to_cpp_text_measure_options(value, result);
  return result;
}

inline native_font_metrics_options_t to_c_font_metrics_options(const nativeapi::FontMetricsOptions& value) {
  native_font_metrics_options_t result = {};
  result.font_family = to_c_str(value.font_family);
  result.font_size = value.font_size;
  result.font_weight = value.font_weight;
  result.italic = value.italic;
  return result;
}

inline bool try_to_cpp_font_metrics_options(const native_font_metrics_options_t& value, nativeapi::FontMetricsOptions& result) {
  result = {};
  result.font_family = value.font_family ? value.font_family : "";
  result.font_size = value.font_size;
  result.font_weight = value.font_weight;
  result.italic = value.italic;
  return true;
}

inline nativeapi::FontMetricsOptions to_cpp_font_metrics_options(const native_font_metrics_options_t& value) {
  nativeapi::FontMetricsOptions result = {};
  (void)try_to_cpp_font_metrics_options(value, result);
  return result;
}

inline native_font_metrics_t to_c_font_metrics(const nativeapi::FontMetrics& value) {
  native_font_metrics_t result = {};
  result.valid = value.valid;
  result.is_fallback = value.is_fallback;
  result.resolved_family = to_c_str(value.resolved_family);
  result.font_size = value.font_size;
  result.ascent = value.ascent;
  result.descent = value.descent;
  result.leading = value.leading;
  result.line_height = value.line_height;
  result.cap_height = value.cap_height;
  result.x_height = value.x_height;
  return result;
}

inline bool try_to_cpp_font_metrics(const native_font_metrics_t& value, nativeapi::FontMetrics& result) {
  result = {};
  result.valid = value.valid;
  result.is_fallback = value.is_fallback;
  result.resolved_family = value.resolved_family ? value.resolved_family : "";
  result.font_size = value.font_size;
  result.ascent = value.ascent;
  result.descent = value.descent;
  result.leading = value.leading;
  result.line_height = value.line_height;
  result.cap_height = value.cap_height;
  result.x_height = value.x_height;
  return true;
}

inline nativeapi::FontMetrics to_cpp_font_metrics(const native_font_metrics_t& value) {
  nativeapi::FontMetrics result = {};
  (void)try_to_cpp_font_metrics(value, result);
  return result;
}

inline native_view_frame_update_t to_c_view_frame_update(const nativeapi::ViewFrameUpdate& value) {
  native_view_frame_update_t result = {};
  result.view_id = value.view_id;
  result.frame = to_c_rectangle(value.frame);
  return result;
}

inline bool try_to_cpp_view_frame_update(const native_view_frame_update_t& value, nativeapi::ViewFrameUpdate& result) {
  result = {};
  result.view_id = value.view_id;
  if (!try_to_cpp_rectangle(value.frame, result.frame)) return false;
  return true;
}

inline nativeapi::ViewFrameUpdate to_cpp_view_frame_update(const native_view_frame_update_t& value) {
  nativeapi::ViewFrameUpdate result = {};
  (void)try_to_cpp_view_frame_update(value, result);
  return result;
}

inline native_text_run_t to_c_text_run(const nativeapi::TextRun& value) {
  native_text_run_t result = {};
  result.text = to_c_str(value.text);
  result.font_family = to_c_str(value.font_family);
  result.font_size = value.font_size;
  result.font_weight = value.font_weight;
  result.italic = value.italic;
  result.underline = value.underline;
  result.strikethrough = value.strikethrough;
  result.has_foreground = value.has_foreground;
  result.foreground = to_c_color(value.foreground);
  result.tracking = value.tracking;
  result.link_index = value.link_index;
  return result;
}

inline bool try_to_cpp_text_run(const native_text_run_t& value, nativeapi::TextRun& result) {
  result = {};
  result.text = value.text ? value.text : "";
  result.font_family = value.font_family ? value.font_family : "";
  result.font_size = value.font_size;
  result.font_weight = value.font_weight;
  result.italic = value.italic;
  result.underline = value.underline;
  result.strikethrough = value.strikethrough;
  result.has_foreground = value.has_foreground;
  if (!try_to_cpp_color(value.foreground, result.foreground)) return false;
  result.tracking = value.tracking;
  result.link_index = value.link_index;
  return true;
}

inline nativeapi::TextRun to_cpp_text_run(const native_text_run_t& value) {
  nativeapi::TextRun result = {};
  (void)try_to_cpp_text_run(value, result);
  return result;
}

#endif  // __cplusplus
