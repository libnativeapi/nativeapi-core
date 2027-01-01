// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common_c.h"
#include "string_utils_c.h"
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
  NATIVE_TEXT_VERTICAL_ALIGNMENT_TOP = 0,
  NATIVE_TEXT_VERTICAL_ALIGNMENT_CENTER = 1,
  NATIVE_TEXT_VERTICAL_ALIGNMENT_BOTTOM = 2,
} native_text_vertical_alignment_t;

typedef enum {
  NATIVE_TEXT_TRUNCATION_MODE_TAIL = 0,
  NATIVE_TEXT_TRUNCATION_MODE_HEAD = 1,
  NATIVE_TEXT_TRUNCATION_MODE_MIDDLE = 2,
  NATIVE_TEXT_TRUNCATION_MODE_NONE = 3,
} native_text_truncation_mode_t;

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
  NATIVE_TEXT_INK_METRICS_SOURCE_UNAVAILABLE = 0,
  NATIVE_TEXT_INK_METRICS_SOURCE_NATIVE_GLYPH_BOUNDS = 1,
  NATIVE_TEXT_INK_METRICS_SOURCE_NATIVE_OVERHANG = 2,
} native_text_ink_metrics_source_t;

typedef enum {
  NATIVE_VIEW_FEATURE_FIXED_LINE_HEIGHT = 0,
  NATIVE_VIEW_FEATURE_TEXT_TRUNCATION = 1,
  NATIVE_VIEW_FEATURE_FONT_WEIGHT_RESOLUTION = 2,
  NATIVE_VIEW_FEATURE_ROUNDED_CORNER_CLIPPING = 3,
  NATIVE_VIEW_FEATURE_ANTIALIASING = 4,
  NATIVE_VIEW_FEATURE_PARTIAL_CAPTURE = 5,
  NATIVE_VIEW_FEATURE_FRAME_NOTIFICATION = 6,
} native_view_feature_t;

typedef enum {
  NATIVE_VIEW_FEATURE_SUPPORT_UNKNOWN = 0,
  NATIVE_VIEW_FEATURE_SUPPORT_NATIVE = 1,
  NATIVE_VIEW_FEATURE_SUPPORT_APPROXIMATE = 2,
  NATIVE_VIEW_FEATURE_SUPPORT_STORED_ONLY = 3,
  NATIVE_VIEW_FEATURE_SUPPORT_UNAVAILABLE = 4,
} native_view_feature_support_t;

typedef enum {
  NATIVE_CONTROL_KIND_BUTTON = 0,
  NATIVE_CONTROL_KIND_CHECKBOX = 1,
  NATIVE_CONTROL_KIND_PICKER = 2,
} native_control_kind_t;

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
  NATIVE_VIEW_STATE_VALUE_UNSUPPORTED = 0,
  NATIVE_VIEW_STATE_VALUE_NOT_APPLICABLE = 1,
  NATIVE_VIEW_STATE_VALUE_INACTIVE = 2,
  NATIVE_VIEW_STATE_VALUE_ACTIVE = 3,
} native_view_state_value_t;

typedef enum {
  NATIVE_TEXT_VIEW_SUBMIT_MODE_NEWLINE = 0,
  NATIVE_TEXT_VIEW_SUBMIT_MODE_RETURN = 1,
  NATIVE_TEXT_VIEW_SUBMIT_MODE_COMMAND_RETURN = 2,
} native_text_view_submit_mode_t;

typedef enum {
  NATIVE_VIEW_FRAME_STAGE_NONE = 0,
  NATIVE_VIEW_FRAME_STAGE_LAYOUT_COMMITTED = 1,
  NATIVE_VIEW_FRAME_STAGE_PAINTED = 2,
  NATIVE_VIEW_FRAME_STAGE_PRESENTED = 3,
  NATIVE_VIEW_FRAME_STAGE_CAPTURABLE = 4,
} native_view_frame_stage_t;

typedef enum {
  NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_NONE = 0,
  NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_COMPLETED = 1,
  NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_COALESCED = 2,
  NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_WINDOW_HIDDEN = 3,
  NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_WINDOW_MINIMIZED = 4,
  NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_WINDOW_CLOSED = 5,
  NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_VIEW_DETACHED = 6,
  NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_UNSUPPORTED = 7,
  NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_UNAVAILABLE = 8,
} native_view_frame_notification_status_t;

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
  native_text_truncation_mode_t truncation_mode;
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

typedef struct {
  char* font_family;
  double font_size;
  int font_weight;
  bool italic;
  double max_width;
  int line_limit;
  double line_height;
  double line_spacing;
  double tracking;
  double scale_factor;
  native_text_alignment_t text_alignment;
} native_text_layout_options_t;

typedef struct {
  bool valid;
  native_view_backend_t backend;
  double scale_factor;
  native_size_t size;
  int line_count;
  double first_baseline;
  double last_baseline;
  native_rectangle_t logical_bounds;
  native_rectangle_t ink_bounds;
  native_edge_insets_t content_insets;
  native_edge_insets_t clip_margins;
} native_text_layout_metrics_t;

typedef struct {
  bool valid;
  native_view_backend_t backend;
  native_text_ink_metrics_source_t ink_source;
  bool has_ink;
  bool is_truncated;
  int line_count;
  double first_baseline;
  double last_baseline;
  native_rectangle_t layout_bounds;
  native_rectangle_t ink_bounds;
  native_rectangle_t clipped_ink_bounds;
  native_edge_insets_t ink_overhang;
  native_edge_insets_t safety_margin;
  native_size_t measured_size;
} native_text_metrics_t;

typedef struct {
  bool is_text_control;
  bool available;
  bool is_secure;
  char* requested_font_family;
  bool has_actual_font_family;
  char* actual_font_family;
  bool has_font_fallback;
  bool is_font_fallback;
  bool has_actual_font_weight;
  int actual_font_weight;
  bool has_actual_font_size;
  double actual_font_size;
  bool has_line_count;
  int line_count;
  bool has_baselines;
  double first_baseline;
  double last_baseline;
  bool has_ink_bounds;
  native_rectangle_t ink_bounds;
  bool has_layout_bounds;
  native_rectangle_t layout_bounds;
  bool has_truncation;
  bool is_truncated;
} native_view_text_diagnostics_t;

typedef struct {
  bool valid;
  bool mounted;
  bool is_visible;
  native_view_id_t view_id;
  native_view_backend_t requested_backend;
  native_view_backend_t actual_backend;
  bool backend_fell_back;
  char* backend_name;
  bool has_window_scale_factor;
  double window_scale_factor;
  bool has_requested_frame;
  native_rectangle_t requested_frame;
  bool has_actual_frame;
  native_rectangle_t actual_frame;
  bool has_bounds_in_root;
  native_rectangle_t bounds_in_root;
  bool has_visible_bounds;
  native_rectangle_t visible_bounds_in_root;
  bool has_screen_bounds;
  native_rectangle_t screen_bounds;
  bool has_visible_screen_bounds;
  native_rectangle_t visible_screen_bounds;
  bool clipped_by_parent;
  bool has_parent_clip_bounds;
  native_rectangle_t parent_clip_bounds_in_root;
  bool inside_scroll_viewport;
  int scroll_viewport_depth;
  bool clipped_by_scroll_viewport;
  bool has_scroll_viewport_bounds;
  native_rectangle_t scroll_viewport_bounds_in_root;
  bool has_content_overflow;
  bool clipped_by_self_overflow;
  bool overflows_horizontally;
  bool overflows_vertically;
  native_view_text_diagnostics_t text;
} native_view_diagnostics_t;

typedef struct {
  native_control_kind_t kind;
  char* text;
  char* font_family;
  double font_size;
  int font_weight;
  bool italic;
  bool checked;
  int selected_index;
} native_control_measure_options_t;

typedef struct {
  bool valid;
  native_view_backend_t backend;
  native_size_t natural_size;
  bool has_minimum_size;
  native_size_t minimum_size;
  bool has_content_insets;
  native_edge_insets_t content_insets;
  bool has_baseline;
  double baseline_from_top;
  double scale_factor;
} native_control_measure_result_t;

typedef struct {
  native_view_state_value_t hovered;
  native_view_state_value_t pressed;
  native_view_state_value_t disabled;
  native_view_state_value_t focused;
  native_view_state_value_t window_focused;
  native_view_state_value_t checked;
  native_view_state_value_t selected;
} native_view_interaction_state_t;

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
  NATIVE_VIEW_EVENT_TYPE_INTERACTION_STATE_CHANGED = 2,
  NATIVE_VIEW_EVENT_TYPE_BUTTON_CLICKED = 3,
  NATIVE_VIEW_EVENT_TYPE_TEXT_FIELD_CHANGED = 4,
  NATIVE_VIEW_EVENT_TYPE_TEXT_FIELD_SUBMITTED = 5,
  NATIVE_VIEW_EVENT_TYPE_UPDATING = 6,
  NATIVE_VIEW_EVENT_TYPE_RESIZED = 7,
  NATIVE_VIEW_EVENT_TYPE_POINTER = 8,
  NATIVE_VIEW_EVENT_TYPE_SCROLL = 9,
  NATIVE_VIEW_EVENT_TYPE_KEY = 10,
  NATIVE_VIEW_EVENT_TYPE_TEXT_VIEW_CHANGED = 11,
  NATIVE_VIEW_EVENT_TYPE_TEXT_VIEW_SUBMITTED = 12,
  NATIVE_VIEW_EVENT_TYPE_TEXT_VIEW_CONTENT_HEIGHT_CHANGED = 13,
  NATIVE_VIEW_EVENT_TYPE_TEXT_VIEW_PASTE_REQUESTED = 14,
  NATIVE_VIEW_EVENT_TYPE_FRAME_NOTIFICATION = 15,
  NATIVE_VIEW_EVENT_TYPE_MOUSE_ENTERED = 16,
  NATIVE_VIEW_EVENT_TYPE_MOUSE_EXITED = 17,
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
      native_view_interaction_state_t state;
    } interaction_state_changed;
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
    struct {
      unsigned long long update_id;
      unsigned long long presented_update_id;
      native_view_backend_t backend;
      native_view_frame_stage_t requested_stage;
      native_view_frame_stage_t reached_stage;
      native_view_frame_notification_status_t status;
    } frame_notification;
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

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_text_layout_options_free(native_text_layout_options_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_text_layout_metrics_free(native_text_layout_metrics_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_text_metrics_free(native_text_metrics_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_view_text_diagnostics_free(native_view_text_diagnostics_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_view_diagnostics_free(native_view_diagnostics_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_control_measure_options_free(native_control_measure_options_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_control_measure_result_free(native_control_measure_result_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_view_interaction_state_free(native_view_interaction_state_t* value);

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
native_view_feature_support_t native_view_get_backend_feature_support(native_view_backend_t backend, native_view_feature_t feature);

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
native_text_metrics_t native_view_measure_text_metrics(const char* text, native_text_measure_options_t options);

FFI_PLUGIN_EXPORT
native_font_metrics_t native_view_measure_font_metrics(native_font_metrics_options_t options);

FFI_PLUGIN_EXPORT
native_text_layout_metrics_t native_view_measure_text_layout(const char* text, native_text_layout_options_t options);

FFI_PLUGIN_EXPORT
native_text_layout_metrics_t native_view_measure_text_runs_layout(const native_text_run_t* runs, size_t runs_count, native_text_layout_options_t options);

FFI_PLUGIN_EXPORT
native_control_measure_result_t native_view_measure_control(native_control_measure_options_t options, native_string_list_t items, native_window_t window);

FFI_PLUGIN_EXPORT
void native_view_release_control_measure_resources(void);

FFI_PLUGIN_EXPORT
bool native_view_request_update(native_view_t view);

FFI_PLUGIN_EXPORT
void native_view_cancel_update(native_view_t view);

FFI_PLUGIN_EXPORT
bool native_view_is_update_pending(native_view_t view);

FFI_PLUGIN_EXPORT
native_view_frame_stage_t native_view_get_guaranteed_frame_stage(native_view_t view);

FFI_PLUGIN_EXPORT
unsigned long long native_view_request_frame_notification(native_view_t view, native_view_frame_stage_t required_stage);

FFI_PLUGIN_EXPORT
bool native_view_cancel_frame_notification(native_view_t view, unsigned long long update_id);

FFI_PLUGIN_EXPORT
void native_view_cancel_all_frame_notifications(native_view_t view);

FFI_PLUGIN_EXPORT
bool native_view_has_pending_frame_notifications(native_view_t view);

FFI_PLUGIN_EXPORT
native_view_id_t native_view_get_id(native_view_t view);

FFI_PLUGIN_EXPORT
native_view_backend_t native_view_get_backend(native_view_t view);

FFI_PLUGIN_EXPORT
native_view_feature_support_t native_view_get_feature_support(native_view_t view, native_view_feature_t feature);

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
native_view_diagnostics_t native_view_get_diagnostics(native_view_t view);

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

FFI_PLUGIN_EXPORT
native_view_interaction_state_t native_view_get_interaction_state(native_view_t view);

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
void native_label_set_text_vertical_alignment(native_label_t label, native_text_vertical_alignment_t alignment);

FFI_PLUGIN_EXPORT
native_text_vertical_alignment_t native_label_get_text_vertical_alignment(native_label_t label);

FFI_PLUGIN_EXPORT
native_text_layout_metrics_t native_label_get_text_layout_metrics(native_label_t label);

FFI_PLUGIN_EXPORT
void native_label_set_line_limit(native_label_t label, int limit);

FFI_PLUGIN_EXPORT
int native_label_get_line_limit(native_label_t label);

FFI_PLUGIN_EXPORT
void native_label_set_truncation_mode(native_label_t label, native_text_truncation_mode_t mode);

FFI_PLUGIN_EXPORT
native_text_truncation_mode_t native_label_get_truncation_mode(native_label_t label);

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
inline native_text_vertical_alignment_t to_c_text_vertical_alignment(nativeapi::TextVerticalAlignment value);
inline nativeapi::TextVerticalAlignment to_cpp_text_vertical_alignment(native_text_vertical_alignment_t value);
inline native_text_truncation_mode_t to_c_text_truncation_mode(nativeapi::TextTruncationMode value);
inline nativeapi::TextTruncationMode to_cpp_text_truncation_mode(native_text_truncation_mode_t value);
inline native_view_cursor_t to_c_view_cursor(nativeapi::ViewCursor value);
inline nativeapi::ViewCursor to_cpp_view_cursor(native_view_cursor_t value);
inline native_view_backend_t to_c_view_backend(nativeapi::ViewBackend value);
inline nativeapi::ViewBackend to_cpp_view_backend(native_view_backend_t value);
inline native_text_ink_metrics_source_t to_c_text_ink_metrics_source(nativeapi::TextInkMetricsSource value);
inline nativeapi::TextInkMetricsSource to_cpp_text_ink_metrics_source(native_text_ink_metrics_source_t value);
inline native_view_feature_t to_c_view_feature(nativeapi::ViewFeature value);
inline nativeapi::ViewFeature to_cpp_view_feature(native_view_feature_t value);
inline native_view_feature_support_t to_c_view_feature_support(nativeapi::ViewFeatureSupport value);
inline nativeapi::ViewFeatureSupport to_cpp_view_feature_support(native_view_feature_support_t value);
inline native_control_kind_t to_c_control_kind(nativeapi::ControlKind value);
inline nativeapi::ControlKind to_cpp_control_kind(native_control_kind_t value);
inline native_view_pointer_event_kind_t to_c_view_pointer_event_kind(nativeapi::ViewPointerEventKind value);
inline nativeapi::ViewPointerEventKind to_cpp_view_pointer_event_kind(native_view_pointer_event_kind_t value);
inline native_view_state_value_t to_c_view_state_value(nativeapi::ViewStateValue value);
inline nativeapi::ViewStateValue to_cpp_view_state_value(native_view_state_value_t value);
inline native_text_view_submit_mode_t to_c_text_view_submit_mode(nativeapi::TextViewSubmitMode value);
inline nativeapi::TextViewSubmitMode to_cpp_text_view_submit_mode(native_text_view_submit_mode_t value);
inline native_view_frame_stage_t to_c_view_frame_stage(nativeapi::ViewFrameStage value);
inline nativeapi::ViewFrameStage to_cpp_view_frame_stage(native_view_frame_stage_t value);
inline native_view_frame_notification_status_t to_c_view_frame_notification_status(nativeapi::ViewFrameNotificationStatus value);
inline nativeapi::ViewFrameNotificationStatus to_cpp_view_frame_notification_status(native_view_frame_notification_status_t value);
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
inline native_text_layout_options_t to_c_text_layout_options(const nativeapi::TextLayoutOptions& value);
inline nativeapi::TextLayoutOptions to_cpp_text_layout_options(const native_text_layout_options_t& value);
inline native_text_layout_metrics_t to_c_text_layout_metrics(const nativeapi::TextLayoutMetrics& value);
inline nativeapi::TextLayoutMetrics to_cpp_text_layout_metrics(const native_text_layout_metrics_t& value);
inline native_text_metrics_t to_c_text_metrics(const nativeapi::TextMetrics& value);
inline nativeapi::TextMetrics to_cpp_text_metrics(const native_text_metrics_t& value);
inline native_view_text_diagnostics_t to_c_view_text_diagnostics(const nativeapi::ViewTextDiagnostics& value);
inline nativeapi::ViewTextDiagnostics to_cpp_view_text_diagnostics(const native_view_text_diagnostics_t& value);
inline native_view_diagnostics_t to_c_view_diagnostics(const nativeapi::ViewDiagnostics& value);
inline nativeapi::ViewDiagnostics to_cpp_view_diagnostics(const native_view_diagnostics_t& value);
inline native_control_measure_options_t to_c_control_measure_options(const nativeapi::ControlMeasureOptions& value);
inline nativeapi::ControlMeasureOptions to_cpp_control_measure_options(const native_control_measure_options_t& value);
inline native_control_measure_result_t to_c_control_measure_result(const nativeapi::ControlMeasureResult& value);
inline nativeapi::ControlMeasureResult to_cpp_control_measure_result(const native_control_measure_result_t& value);
inline native_view_interaction_state_t to_c_view_interaction_state(const nativeapi::ViewInteractionState& value);
inline nativeapi::ViewInteractionState to_cpp_view_interaction_state(const native_view_interaction_state_t& value);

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

inline native_text_vertical_alignment_t to_c_text_vertical_alignment(nativeapi::TextVerticalAlignment value) {
  switch (value) {
    case nativeapi::TextVerticalAlignment::Top:
      return NATIVE_TEXT_VERTICAL_ALIGNMENT_TOP;
    case nativeapi::TextVerticalAlignment::Center:
      return NATIVE_TEXT_VERTICAL_ALIGNMENT_CENTER;
    case nativeapi::TextVerticalAlignment::Bottom:
      return NATIVE_TEXT_VERTICAL_ALIGNMENT_BOTTOM;
    default:
      return NATIVE_TEXT_VERTICAL_ALIGNMENT_TOP;
  }
}

inline nativeapi::TextVerticalAlignment to_cpp_text_vertical_alignment(native_text_vertical_alignment_t value) {
  switch (value) {
    case NATIVE_TEXT_VERTICAL_ALIGNMENT_TOP:
      return nativeapi::TextVerticalAlignment::Top;
    case NATIVE_TEXT_VERTICAL_ALIGNMENT_CENTER:
      return nativeapi::TextVerticalAlignment::Center;
    case NATIVE_TEXT_VERTICAL_ALIGNMENT_BOTTOM:
      return nativeapi::TextVerticalAlignment::Bottom;
    default:
      return static_cast<nativeapi::TextVerticalAlignment>(value);
  }
}

inline native_text_truncation_mode_t to_c_text_truncation_mode(nativeapi::TextTruncationMode value) {
  switch (value) {
    case nativeapi::TextTruncationMode::Tail:
      return NATIVE_TEXT_TRUNCATION_MODE_TAIL;
    case nativeapi::TextTruncationMode::Head:
      return NATIVE_TEXT_TRUNCATION_MODE_HEAD;
    case nativeapi::TextTruncationMode::Middle:
      return NATIVE_TEXT_TRUNCATION_MODE_MIDDLE;
    case nativeapi::TextTruncationMode::None:
      return NATIVE_TEXT_TRUNCATION_MODE_NONE;
    default:
      return NATIVE_TEXT_TRUNCATION_MODE_TAIL;
  }
}

inline nativeapi::TextTruncationMode to_cpp_text_truncation_mode(native_text_truncation_mode_t value) {
  switch (value) {
    case NATIVE_TEXT_TRUNCATION_MODE_TAIL:
      return nativeapi::TextTruncationMode::Tail;
    case NATIVE_TEXT_TRUNCATION_MODE_HEAD:
      return nativeapi::TextTruncationMode::Head;
    case NATIVE_TEXT_TRUNCATION_MODE_MIDDLE:
      return nativeapi::TextTruncationMode::Middle;
    case NATIVE_TEXT_TRUNCATION_MODE_NONE:
      return nativeapi::TextTruncationMode::None;
    default:
      return static_cast<nativeapi::TextTruncationMode>(value);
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

inline native_text_ink_metrics_source_t to_c_text_ink_metrics_source(nativeapi::TextInkMetricsSource value) {
  switch (value) {
    case nativeapi::TextInkMetricsSource::Unavailable:
      return NATIVE_TEXT_INK_METRICS_SOURCE_UNAVAILABLE;
    case nativeapi::TextInkMetricsSource::NativeGlyphBounds:
      return NATIVE_TEXT_INK_METRICS_SOURCE_NATIVE_GLYPH_BOUNDS;
    case nativeapi::TextInkMetricsSource::NativeOverhang:
      return NATIVE_TEXT_INK_METRICS_SOURCE_NATIVE_OVERHANG;
    default:
      return NATIVE_TEXT_INK_METRICS_SOURCE_UNAVAILABLE;
  }
}

inline nativeapi::TextInkMetricsSource to_cpp_text_ink_metrics_source(native_text_ink_metrics_source_t value) {
  switch (value) {
    case NATIVE_TEXT_INK_METRICS_SOURCE_UNAVAILABLE:
      return nativeapi::TextInkMetricsSource::Unavailable;
    case NATIVE_TEXT_INK_METRICS_SOURCE_NATIVE_GLYPH_BOUNDS:
      return nativeapi::TextInkMetricsSource::NativeGlyphBounds;
    case NATIVE_TEXT_INK_METRICS_SOURCE_NATIVE_OVERHANG:
      return nativeapi::TextInkMetricsSource::NativeOverhang;
    default:
      return static_cast<nativeapi::TextInkMetricsSource>(value);
  }
}

inline native_view_feature_t to_c_view_feature(nativeapi::ViewFeature value) {
  switch (value) {
    case nativeapi::ViewFeature::FixedLineHeight:
      return NATIVE_VIEW_FEATURE_FIXED_LINE_HEIGHT;
    case nativeapi::ViewFeature::TextTruncation:
      return NATIVE_VIEW_FEATURE_TEXT_TRUNCATION;
    case nativeapi::ViewFeature::FontWeightResolution:
      return NATIVE_VIEW_FEATURE_FONT_WEIGHT_RESOLUTION;
    case nativeapi::ViewFeature::RoundedCornerClipping:
      return NATIVE_VIEW_FEATURE_ROUNDED_CORNER_CLIPPING;
    case nativeapi::ViewFeature::Antialiasing:
      return NATIVE_VIEW_FEATURE_ANTIALIASING;
    case nativeapi::ViewFeature::PartialCapture:
      return NATIVE_VIEW_FEATURE_PARTIAL_CAPTURE;
    case nativeapi::ViewFeature::FrameNotification:
      return NATIVE_VIEW_FEATURE_FRAME_NOTIFICATION;
    default:
      return NATIVE_VIEW_FEATURE_FIXED_LINE_HEIGHT;
  }
}

inline nativeapi::ViewFeature to_cpp_view_feature(native_view_feature_t value) {
  switch (value) {
    case NATIVE_VIEW_FEATURE_FIXED_LINE_HEIGHT:
      return nativeapi::ViewFeature::FixedLineHeight;
    case NATIVE_VIEW_FEATURE_TEXT_TRUNCATION:
      return nativeapi::ViewFeature::TextTruncation;
    case NATIVE_VIEW_FEATURE_FONT_WEIGHT_RESOLUTION:
      return nativeapi::ViewFeature::FontWeightResolution;
    case NATIVE_VIEW_FEATURE_ROUNDED_CORNER_CLIPPING:
      return nativeapi::ViewFeature::RoundedCornerClipping;
    case NATIVE_VIEW_FEATURE_ANTIALIASING:
      return nativeapi::ViewFeature::Antialiasing;
    case NATIVE_VIEW_FEATURE_PARTIAL_CAPTURE:
      return nativeapi::ViewFeature::PartialCapture;
    case NATIVE_VIEW_FEATURE_FRAME_NOTIFICATION:
      return nativeapi::ViewFeature::FrameNotification;
    default:
      return static_cast<nativeapi::ViewFeature>(value);
  }
}

inline native_view_feature_support_t to_c_view_feature_support(nativeapi::ViewFeatureSupport value) {
  switch (value) {
    case nativeapi::ViewFeatureSupport::Unknown:
      return NATIVE_VIEW_FEATURE_SUPPORT_UNKNOWN;
    case nativeapi::ViewFeatureSupport::Native:
      return NATIVE_VIEW_FEATURE_SUPPORT_NATIVE;
    case nativeapi::ViewFeatureSupport::Approximate:
      return NATIVE_VIEW_FEATURE_SUPPORT_APPROXIMATE;
    case nativeapi::ViewFeatureSupport::StoredOnly:
      return NATIVE_VIEW_FEATURE_SUPPORT_STORED_ONLY;
    case nativeapi::ViewFeatureSupport::Unavailable:
      return NATIVE_VIEW_FEATURE_SUPPORT_UNAVAILABLE;
    default:
      return NATIVE_VIEW_FEATURE_SUPPORT_UNKNOWN;
  }
}

inline nativeapi::ViewFeatureSupport to_cpp_view_feature_support(native_view_feature_support_t value) {
  switch (value) {
    case NATIVE_VIEW_FEATURE_SUPPORT_UNKNOWN:
      return nativeapi::ViewFeatureSupport::Unknown;
    case NATIVE_VIEW_FEATURE_SUPPORT_NATIVE:
      return nativeapi::ViewFeatureSupport::Native;
    case NATIVE_VIEW_FEATURE_SUPPORT_APPROXIMATE:
      return nativeapi::ViewFeatureSupport::Approximate;
    case NATIVE_VIEW_FEATURE_SUPPORT_STORED_ONLY:
      return nativeapi::ViewFeatureSupport::StoredOnly;
    case NATIVE_VIEW_FEATURE_SUPPORT_UNAVAILABLE:
      return nativeapi::ViewFeatureSupport::Unavailable;
    default:
      return static_cast<nativeapi::ViewFeatureSupport>(value);
  }
}

inline native_control_kind_t to_c_control_kind(nativeapi::ControlKind value) {
  switch (value) {
    case nativeapi::ControlKind::Button:
      return NATIVE_CONTROL_KIND_BUTTON;
    case nativeapi::ControlKind::Checkbox:
      return NATIVE_CONTROL_KIND_CHECKBOX;
    case nativeapi::ControlKind::Picker:
      return NATIVE_CONTROL_KIND_PICKER;
    default:
      return NATIVE_CONTROL_KIND_BUTTON;
  }
}

inline nativeapi::ControlKind to_cpp_control_kind(native_control_kind_t value) {
  switch (value) {
    case NATIVE_CONTROL_KIND_BUTTON:
      return nativeapi::ControlKind::Button;
    case NATIVE_CONTROL_KIND_CHECKBOX:
      return nativeapi::ControlKind::Checkbox;
    case NATIVE_CONTROL_KIND_PICKER:
      return nativeapi::ControlKind::Picker;
    default:
      return static_cast<nativeapi::ControlKind>(value);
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

inline native_view_state_value_t to_c_view_state_value(nativeapi::ViewStateValue value) {
  switch (value) {
    case nativeapi::ViewStateValue::Unsupported:
      return NATIVE_VIEW_STATE_VALUE_UNSUPPORTED;
    case nativeapi::ViewStateValue::NotApplicable:
      return NATIVE_VIEW_STATE_VALUE_NOT_APPLICABLE;
    case nativeapi::ViewStateValue::Inactive:
      return NATIVE_VIEW_STATE_VALUE_INACTIVE;
    case nativeapi::ViewStateValue::Active:
      return NATIVE_VIEW_STATE_VALUE_ACTIVE;
    default:
      return NATIVE_VIEW_STATE_VALUE_UNSUPPORTED;
  }
}

inline nativeapi::ViewStateValue to_cpp_view_state_value(native_view_state_value_t value) {
  switch (value) {
    case NATIVE_VIEW_STATE_VALUE_UNSUPPORTED:
      return nativeapi::ViewStateValue::Unsupported;
    case NATIVE_VIEW_STATE_VALUE_NOT_APPLICABLE:
      return nativeapi::ViewStateValue::NotApplicable;
    case NATIVE_VIEW_STATE_VALUE_INACTIVE:
      return nativeapi::ViewStateValue::Inactive;
    case NATIVE_VIEW_STATE_VALUE_ACTIVE:
      return nativeapi::ViewStateValue::Active;
    default:
      return static_cast<nativeapi::ViewStateValue>(value);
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

inline native_view_frame_stage_t to_c_view_frame_stage(nativeapi::ViewFrameStage value) {
  switch (value) {
    case nativeapi::ViewFrameStage::None:
      return NATIVE_VIEW_FRAME_STAGE_NONE;
    case nativeapi::ViewFrameStage::LayoutCommitted:
      return NATIVE_VIEW_FRAME_STAGE_LAYOUT_COMMITTED;
    case nativeapi::ViewFrameStage::Painted:
      return NATIVE_VIEW_FRAME_STAGE_PAINTED;
    case nativeapi::ViewFrameStage::Presented:
      return NATIVE_VIEW_FRAME_STAGE_PRESENTED;
    case nativeapi::ViewFrameStage::Capturable:
      return NATIVE_VIEW_FRAME_STAGE_CAPTURABLE;
    default:
      return NATIVE_VIEW_FRAME_STAGE_NONE;
  }
}

inline nativeapi::ViewFrameStage to_cpp_view_frame_stage(native_view_frame_stage_t value) {
  switch (value) {
    case NATIVE_VIEW_FRAME_STAGE_NONE:
      return nativeapi::ViewFrameStage::None;
    case NATIVE_VIEW_FRAME_STAGE_LAYOUT_COMMITTED:
      return nativeapi::ViewFrameStage::LayoutCommitted;
    case NATIVE_VIEW_FRAME_STAGE_PAINTED:
      return nativeapi::ViewFrameStage::Painted;
    case NATIVE_VIEW_FRAME_STAGE_PRESENTED:
      return nativeapi::ViewFrameStage::Presented;
    case NATIVE_VIEW_FRAME_STAGE_CAPTURABLE:
      return nativeapi::ViewFrameStage::Capturable;
    default:
      return static_cast<nativeapi::ViewFrameStage>(value);
  }
}

inline native_view_frame_notification_status_t to_c_view_frame_notification_status(nativeapi::ViewFrameNotificationStatus value) {
  switch (value) {
    case nativeapi::ViewFrameNotificationStatus::None:
      return NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_NONE;
    case nativeapi::ViewFrameNotificationStatus::Completed:
      return NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_COMPLETED;
    case nativeapi::ViewFrameNotificationStatus::Coalesced:
      return NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_COALESCED;
    case nativeapi::ViewFrameNotificationStatus::WindowHidden:
      return NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_WINDOW_HIDDEN;
    case nativeapi::ViewFrameNotificationStatus::WindowMinimized:
      return NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_WINDOW_MINIMIZED;
    case nativeapi::ViewFrameNotificationStatus::WindowClosed:
      return NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_WINDOW_CLOSED;
    case nativeapi::ViewFrameNotificationStatus::ViewDetached:
      return NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_VIEW_DETACHED;
    case nativeapi::ViewFrameNotificationStatus::Unsupported:
      return NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_UNSUPPORTED;
    case nativeapi::ViewFrameNotificationStatus::Unavailable:
      return NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_UNAVAILABLE;
    default:
      return NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_NONE;
  }
}

inline nativeapi::ViewFrameNotificationStatus to_cpp_view_frame_notification_status(native_view_frame_notification_status_t value) {
  switch (value) {
    case NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_NONE:
      return nativeapi::ViewFrameNotificationStatus::None;
    case NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_COMPLETED:
      return nativeapi::ViewFrameNotificationStatus::Completed;
    case NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_COALESCED:
      return nativeapi::ViewFrameNotificationStatus::Coalesced;
    case NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_WINDOW_HIDDEN:
      return nativeapi::ViewFrameNotificationStatus::WindowHidden;
    case NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_WINDOW_MINIMIZED:
      return nativeapi::ViewFrameNotificationStatus::WindowMinimized;
    case NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_WINDOW_CLOSED:
      return nativeapi::ViewFrameNotificationStatus::WindowClosed;
    case NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_VIEW_DETACHED:
      return nativeapi::ViewFrameNotificationStatus::ViewDetached;
    case NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_UNSUPPORTED:
      return nativeapi::ViewFrameNotificationStatus::Unsupported;
    case NATIVE_VIEW_FRAME_NOTIFICATION_STATUS_UNAVAILABLE:
      return nativeapi::ViewFrameNotificationStatus::Unavailable;
    default:
      return static_cast<nativeapi::ViewFrameNotificationStatus>(value);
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
  result.truncation_mode = to_c_text_truncation_mode(value.truncation_mode);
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
  result.truncation_mode = to_cpp_text_truncation_mode(value.truncation_mode);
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

inline native_text_layout_options_t to_c_text_layout_options(const nativeapi::TextLayoutOptions& value) {
  native_text_layout_options_t result = {};
  result.font_family = to_c_str(value.font_family);
  result.font_size = value.font_size;
  result.font_weight = value.font_weight;
  result.italic = value.italic;
  result.max_width = value.max_width;
  result.line_limit = value.line_limit;
  result.line_height = value.line_height;
  result.line_spacing = value.line_spacing;
  result.tracking = value.tracking;
  result.scale_factor = value.scale_factor;
  result.text_alignment = to_c_text_alignment(value.text_alignment);
  return result;
}

inline bool try_to_cpp_text_layout_options(const native_text_layout_options_t& value, nativeapi::TextLayoutOptions& result) {
  result = {};
  result.font_family = value.font_family ? value.font_family : "";
  result.font_size = value.font_size;
  result.font_weight = value.font_weight;
  result.italic = value.italic;
  result.max_width = value.max_width;
  result.line_limit = value.line_limit;
  result.line_height = value.line_height;
  result.line_spacing = value.line_spacing;
  result.tracking = value.tracking;
  result.scale_factor = value.scale_factor;
  result.text_alignment = to_cpp_text_alignment(value.text_alignment);
  return true;
}

inline nativeapi::TextLayoutOptions to_cpp_text_layout_options(const native_text_layout_options_t& value) {
  nativeapi::TextLayoutOptions result = {};
  (void)try_to_cpp_text_layout_options(value, result);
  return result;
}

inline native_text_layout_metrics_t to_c_text_layout_metrics(const nativeapi::TextLayoutMetrics& value) {
  native_text_layout_metrics_t result = {};
  result.valid = value.valid;
  result.backend = to_c_view_backend(value.backend);
  result.scale_factor = value.scale_factor;
  result.size = to_c_size(value.size);
  result.line_count = value.line_count;
  result.first_baseline = value.first_baseline;
  result.last_baseline = value.last_baseline;
  result.logical_bounds = to_c_rectangle(value.logical_bounds);
  result.ink_bounds = to_c_rectangle(value.ink_bounds);
  result.content_insets = to_c_edge_insets(value.content_insets);
  result.clip_margins = to_c_edge_insets(value.clip_margins);
  return result;
}

inline bool try_to_cpp_text_layout_metrics(const native_text_layout_metrics_t& value, nativeapi::TextLayoutMetrics& result) {
  result = {};
  result.valid = value.valid;
  result.backend = to_cpp_view_backend(value.backend);
  result.scale_factor = value.scale_factor;
  if (!try_to_cpp_size(value.size, result.size)) return false;
  result.line_count = value.line_count;
  result.first_baseline = value.first_baseline;
  result.last_baseline = value.last_baseline;
  if (!try_to_cpp_rectangle(value.logical_bounds, result.logical_bounds)) return false;
  if (!try_to_cpp_rectangle(value.ink_bounds, result.ink_bounds)) return false;
  if (!try_to_cpp_edge_insets(value.content_insets, result.content_insets)) return false;
  if (!try_to_cpp_edge_insets(value.clip_margins, result.clip_margins)) return false;
  return true;
}

inline nativeapi::TextLayoutMetrics to_cpp_text_layout_metrics(const native_text_layout_metrics_t& value) {
  nativeapi::TextLayoutMetrics result = {};
  (void)try_to_cpp_text_layout_metrics(value, result);
  return result;
}

inline native_text_metrics_t to_c_text_metrics(const nativeapi::TextMetrics& value) {
  native_text_metrics_t result = {};
  result.valid = value.valid;
  result.backend = to_c_view_backend(value.backend);
  result.ink_source = to_c_text_ink_metrics_source(value.ink_source);
  result.has_ink = value.has_ink;
  result.is_truncated = value.is_truncated;
  result.line_count = value.line_count;
  result.first_baseline = value.first_baseline;
  result.last_baseline = value.last_baseline;
  result.layout_bounds = to_c_rectangle(value.layout_bounds);
  result.ink_bounds = to_c_rectangle(value.ink_bounds);
  result.clipped_ink_bounds = to_c_rectangle(value.clipped_ink_bounds);
  result.ink_overhang = to_c_edge_insets(value.ink_overhang);
  result.safety_margin = to_c_edge_insets(value.safety_margin);
  result.measured_size = to_c_size(value.measured_size);
  return result;
}

inline bool try_to_cpp_text_metrics(const native_text_metrics_t& value, nativeapi::TextMetrics& result) {
  result = {};
  result.valid = value.valid;
  result.backend = to_cpp_view_backend(value.backend);
  result.ink_source = to_cpp_text_ink_metrics_source(value.ink_source);
  result.has_ink = value.has_ink;
  result.is_truncated = value.is_truncated;
  result.line_count = value.line_count;
  result.first_baseline = value.first_baseline;
  result.last_baseline = value.last_baseline;
  if (!try_to_cpp_rectangle(value.layout_bounds, result.layout_bounds)) return false;
  if (!try_to_cpp_rectangle(value.ink_bounds, result.ink_bounds)) return false;
  if (!try_to_cpp_rectangle(value.clipped_ink_bounds, result.clipped_ink_bounds)) return false;
  if (!try_to_cpp_edge_insets(value.ink_overhang, result.ink_overhang)) return false;
  if (!try_to_cpp_edge_insets(value.safety_margin, result.safety_margin)) return false;
  if (!try_to_cpp_size(value.measured_size, result.measured_size)) return false;
  return true;
}

inline nativeapi::TextMetrics to_cpp_text_metrics(const native_text_metrics_t& value) {
  nativeapi::TextMetrics result = {};
  (void)try_to_cpp_text_metrics(value, result);
  return result;
}

inline native_view_text_diagnostics_t to_c_view_text_diagnostics(const nativeapi::ViewTextDiagnostics& value) {
  native_view_text_diagnostics_t result = {};
  result.is_text_control = value.is_text_control;
  result.available = value.available;
  result.is_secure = value.is_secure;
  result.requested_font_family = to_c_str(value.requested_font_family);
  result.has_actual_font_family = value.has_actual_font_family;
  result.actual_font_family = to_c_str(value.actual_font_family);
  result.has_font_fallback = value.has_font_fallback;
  result.is_font_fallback = value.is_font_fallback;
  result.has_actual_font_weight = value.has_actual_font_weight;
  result.actual_font_weight = value.actual_font_weight;
  result.has_actual_font_size = value.has_actual_font_size;
  result.actual_font_size = value.actual_font_size;
  result.has_line_count = value.has_line_count;
  result.line_count = value.line_count;
  result.has_baselines = value.has_baselines;
  result.first_baseline = value.first_baseline;
  result.last_baseline = value.last_baseline;
  result.has_ink_bounds = value.has_ink_bounds;
  result.ink_bounds = to_c_rectangle(value.ink_bounds);
  result.has_layout_bounds = value.has_layout_bounds;
  result.layout_bounds = to_c_rectangle(value.layout_bounds);
  result.has_truncation = value.has_truncation;
  result.is_truncated = value.is_truncated;
  return result;
}

inline bool try_to_cpp_view_text_diagnostics(const native_view_text_diagnostics_t& value, nativeapi::ViewTextDiagnostics& result) {
  result = {};
  result.is_text_control = value.is_text_control;
  result.available = value.available;
  result.is_secure = value.is_secure;
  result.requested_font_family = value.requested_font_family ? value.requested_font_family : "";
  result.has_actual_font_family = value.has_actual_font_family;
  result.actual_font_family = value.actual_font_family ? value.actual_font_family : "";
  result.has_font_fallback = value.has_font_fallback;
  result.is_font_fallback = value.is_font_fallback;
  result.has_actual_font_weight = value.has_actual_font_weight;
  result.actual_font_weight = value.actual_font_weight;
  result.has_actual_font_size = value.has_actual_font_size;
  result.actual_font_size = value.actual_font_size;
  result.has_line_count = value.has_line_count;
  result.line_count = value.line_count;
  result.has_baselines = value.has_baselines;
  result.first_baseline = value.first_baseline;
  result.last_baseline = value.last_baseline;
  result.has_ink_bounds = value.has_ink_bounds;
  if (!try_to_cpp_rectangle(value.ink_bounds, result.ink_bounds)) return false;
  result.has_layout_bounds = value.has_layout_bounds;
  if (!try_to_cpp_rectangle(value.layout_bounds, result.layout_bounds)) return false;
  result.has_truncation = value.has_truncation;
  result.is_truncated = value.is_truncated;
  return true;
}

inline nativeapi::ViewTextDiagnostics to_cpp_view_text_diagnostics(const native_view_text_diagnostics_t& value) {
  nativeapi::ViewTextDiagnostics result = {};
  (void)try_to_cpp_view_text_diagnostics(value, result);
  return result;
}

inline native_view_diagnostics_t to_c_view_diagnostics(const nativeapi::ViewDiagnostics& value) {
  native_view_diagnostics_t result = {};
  result.valid = value.valid;
  result.mounted = value.mounted;
  result.is_visible = value.is_visible;
  result.view_id = value.view_id;
  result.requested_backend = to_c_view_backend(value.requested_backend);
  result.actual_backend = to_c_view_backend(value.actual_backend);
  result.backend_fell_back = value.backend_fell_back;
  result.backend_name = to_c_str(value.backend_name);
  result.has_window_scale_factor = value.has_window_scale_factor;
  result.window_scale_factor = value.window_scale_factor;
  result.has_requested_frame = value.has_requested_frame;
  result.requested_frame = to_c_rectangle(value.requested_frame);
  result.has_actual_frame = value.has_actual_frame;
  result.actual_frame = to_c_rectangle(value.actual_frame);
  result.has_bounds_in_root = value.has_bounds_in_root;
  result.bounds_in_root = to_c_rectangle(value.bounds_in_root);
  result.has_visible_bounds = value.has_visible_bounds;
  result.visible_bounds_in_root = to_c_rectangle(value.visible_bounds_in_root);
  result.has_screen_bounds = value.has_screen_bounds;
  result.screen_bounds = to_c_rectangle(value.screen_bounds);
  result.has_visible_screen_bounds = value.has_visible_screen_bounds;
  result.visible_screen_bounds = to_c_rectangle(value.visible_screen_bounds);
  result.clipped_by_parent = value.clipped_by_parent;
  result.has_parent_clip_bounds = value.has_parent_clip_bounds;
  result.parent_clip_bounds_in_root = to_c_rectangle(value.parent_clip_bounds_in_root);
  result.inside_scroll_viewport = value.inside_scroll_viewport;
  result.scroll_viewport_depth = value.scroll_viewport_depth;
  result.clipped_by_scroll_viewport = value.clipped_by_scroll_viewport;
  result.has_scroll_viewport_bounds = value.has_scroll_viewport_bounds;
  result.scroll_viewport_bounds_in_root = to_c_rectangle(value.scroll_viewport_bounds_in_root);
  result.has_content_overflow = value.has_content_overflow;
  result.clipped_by_self_overflow = value.clipped_by_self_overflow;
  result.overflows_horizontally = value.overflows_horizontally;
  result.overflows_vertically = value.overflows_vertically;
  result.text = to_c_view_text_diagnostics(value.text);
  return result;
}

inline bool try_to_cpp_view_diagnostics(const native_view_diagnostics_t& value, nativeapi::ViewDiagnostics& result) {
  result = {};
  result.valid = value.valid;
  result.mounted = value.mounted;
  result.is_visible = value.is_visible;
  result.view_id = value.view_id;
  result.requested_backend = to_cpp_view_backend(value.requested_backend);
  result.actual_backend = to_cpp_view_backend(value.actual_backend);
  result.backend_fell_back = value.backend_fell_back;
  result.backend_name = value.backend_name ? value.backend_name : "";
  result.has_window_scale_factor = value.has_window_scale_factor;
  result.window_scale_factor = value.window_scale_factor;
  result.has_requested_frame = value.has_requested_frame;
  if (!try_to_cpp_rectangle(value.requested_frame, result.requested_frame)) return false;
  result.has_actual_frame = value.has_actual_frame;
  if (!try_to_cpp_rectangle(value.actual_frame, result.actual_frame)) return false;
  result.has_bounds_in_root = value.has_bounds_in_root;
  if (!try_to_cpp_rectangle(value.bounds_in_root, result.bounds_in_root)) return false;
  result.has_visible_bounds = value.has_visible_bounds;
  if (!try_to_cpp_rectangle(value.visible_bounds_in_root, result.visible_bounds_in_root)) return false;
  result.has_screen_bounds = value.has_screen_bounds;
  if (!try_to_cpp_rectangle(value.screen_bounds, result.screen_bounds)) return false;
  result.has_visible_screen_bounds = value.has_visible_screen_bounds;
  if (!try_to_cpp_rectangle(value.visible_screen_bounds, result.visible_screen_bounds)) return false;
  result.clipped_by_parent = value.clipped_by_parent;
  result.has_parent_clip_bounds = value.has_parent_clip_bounds;
  if (!try_to_cpp_rectangle(value.parent_clip_bounds_in_root, result.parent_clip_bounds_in_root)) return false;
  result.inside_scroll_viewport = value.inside_scroll_viewport;
  result.scroll_viewport_depth = value.scroll_viewport_depth;
  result.clipped_by_scroll_viewport = value.clipped_by_scroll_viewport;
  result.has_scroll_viewport_bounds = value.has_scroll_viewport_bounds;
  if (!try_to_cpp_rectangle(value.scroll_viewport_bounds_in_root, result.scroll_viewport_bounds_in_root)) return false;
  result.has_content_overflow = value.has_content_overflow;
  result.clipped_by_self_overflow = value.clipped_by_self_overflow;
  result.overflows_horizontally = value.overflows_horizontally;
  result.overflows_vertically = value.overflows_vertically;
  if (!try_to_cpp_view_text_diagnostics(value.text, result.text)) return false;
  return true;
}

inline nativeapi::ViewDiagnostics to_cpp_view_diagnostics(const native_view_diagnostics_t& value) {
  nativeapi::ViewDiagnostics result = {};
  (void)try_to_cpp_view_diagnostics(value, result);
  return result;
}

inline native_control_measure_options_t to_c_control_measure_options(const nativeapi::ControlMeasureOptions& value) {
  native_control_measure_options_t result = {};
  result.kind = to_c_control_kind(value.kind);
  result.text = to_c_str(value.text);
  result.font_family = to_c_str(value.font_family);
  result.font_size = value.font_size;
  result.font_weight = value.font_weight;
  result.italic = value.italic;
  result.checked = value.checked;
  result.selected_index = value.selected_index;
  return result;
}

inline bool try_to_cpp_control_measure_options(const native_control_measure_options_t& value, nativeapi::ControlMeasureOptions& result) {
  result = {};
  result.kind = to_cpp_control_kind(value.kind);
  result.text = value.text ? value.text : "";
  result.font_family = value.font_family ? value.font_family : "";
  result.font_size = value.font_size;
  result.font_weight = value.font_weight;
  result.italic = value.italic;
  result.checked = value.checked;
  result.selected_index = value.selected_index;
  return true;
}

inline nativeapi::ControlMeasureOptions to_cpp_control_measure_options(const native_control_measure_options_t& value) {
  nativeapi::ControlMeasureOptions result = {};
  (void)try_to_cpp_control_measure_options(value, result);
  return result;
}

inline native_control_measure_result_t to_c_control_measure_result(const nativeapi::ControlMeasureResult& value) {
  native_control_measure_result_t result = {};
  result.valid = value.valid;
  result.backend = to_c_view_backend(value.backend);
  result.natural_size = to_c_size(value.natural_size);
  result.has_minimum_size = value.has_minimum_size;
  result.minimum_size = to_c_size(value.minimum_size);
  result.has_content_insets = value.has_content_insets;
  result.content_insets = to_c_edge_insets(value.content_insets);
  result.has_baseline = value.has_baseline;
  result.baseline_from_top = value.baseline_from_top;
  result.scale_factor = value.scale_factor;
  return result;
}

inline bool try_to_cpp_control_measure_result(const native_control_measure_result_t& value, nativeapi::ControlMeasureResult& result) {
  result = {};
  result.valid = value.valid;
  result.backend = to_cpp_view_backend(value.backend);
  if (!try_to_cpp_size(value.natural_size, result.natural_size)) return false;
  result.has_minimum_size = value.has_minimum_size;
  if (!try_to_cpp_size(value.minimum_size, result.minimum_size)) return false;
  result.has_content_insets = value.has_content_insets;
  if (!try_to_cpp_edge_insets(value.content_insets, result.content_insets)) return false;
  result.has_baseline = value.has_baseline;
  result.baseline_from_top = value.baseline_from_top;
  result.scale_factor = value.scale_factor;
  return true;
}

inline nativeapi::ControlMeasureResult to_cpp_control_measure_result(const native_control_measure_result_t& value) {
  nativeapi::ControlMeasureResult result = {};
  (void)try_to_cpp_control_measure_result(value, result);
  return result;
}

inline native_view_interaction_state_t to_c_view_interaction_state(const nativeapi::ViewInteractionState& value) {
  native_view_interaction_state_t result = {};
  result.hovered = to_c_view_state_value(value.hovered);
  result.pressed = to_c_view_state_value(value.pressed);
  result.disabled = to_c_view_state_value(value.disabled);
  result.focused = to_c_view_state_value(value.focused);
  result.window_focused = to_c_view_state_value(value.window_focused);
  result.checked = to_c_view_state_value(value.checked);
  result.selected = to_c_view_state_value(value.selected);
  return result;
}

inline bool try_to_cpp_view_interaction_state(const native_view_interaction_state_t& value, nativeapi::ViewInteractionState& result) {
  result = {};
  result.hovered = to_cpp_view_state_value(value.hovered);
  result.pressed = to_cpp_view_state_value(value.pressed);
  result.disabled = to_cpp_view_state_value(value.disabled);
  result.focused = to_cpp_view_state_value(value.focused);
  result.window_focused = to_cpp_view_state_value(value.window_focused);
  result.checked = to_cpp_view_state_value(value.checked);
  result.selected = to_cpp_view_state_value(value.selected);
  return true;
}

inline nativeapi::ViewInteractionState to_cpp_view_interaction_state(const native_view_interaction_state_t& value) {
  nativeapi::ViewInteractionState result = {};
  (void)try_to_cpp_view_interaction_state(value, result);
  return result;
}

#endif  // __cplusplus
