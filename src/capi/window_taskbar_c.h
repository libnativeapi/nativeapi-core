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

typedef unsigned int native_taskbar_thumbnail_button_id_t;

typedef enum {
  NATIVE_TASKBAR_PROGRESS_STATE_NONE = 0,
  NATIVE_TASKBAR_PROGRESS_STATE_INDETERMINATE = 1,
  NATIVE_TASKBAR_PROGRESS_STATE_NORMAL = 2,
  NATIVE_TASKBAR_PROGRESS_STATE_PAUSED = 3,
  NATIVE_TASKBAR_PROGRESS_STATE_ERROR = 4,
} native_taskbar_progress_state_t;

typedef enum {
  NATIVE_TASKBAR_FLASH_TARGET_ALL = 0,
  NATIVE_TASKBAR_FLASH_TARGET_CAPTION = 1,
  NATIVE_TASKBAR_FLASH_TARGET_TASKBAR = 2,
} native_taskbar_flash_target_t;

typedef struct {
  native_taskbar_flash_target_t target;
  int count;
  int timeout_ms;
  bool stop_on_foreground;
} native_taskbar_flash_options_t;

/// Opaque TaskbarThumbnailButton handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_TASKBAR_THUMBNAIL_BUTTON rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_taskbar_thumbnail_button_t;

/// Never refers to a live TaskbarThumbnailButton.
#define NATIVE_INVALID_TASKBAR_THUMBNAIL_BUTTON ((native_taskbar_thumbnail_button_t)0)

/// Owning list of TaskbarThumbnailButton handles.
typedef struct {
  native_taskbar_thumbnail_button_t* taskbar_thumbnail_buttons;
  long count;
} native_taskbar_thumbnail_button_list_t;

/// Opaque WindowTaskbar handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_WINDOW_TASKBAR rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_window_taskbar_t;

/// Never refers to a live WindowTaskbar.
#define NATIVE_INVALID_WINDOW_TASKBAR ((native_window_taskbar_t)0)

/// Which concrete TaskbarEvent arrived.
typedef enum {
  NATIVE_TASKBAR_EVENT_TYPE_THUMBNAIL_BUTTON_CLICKED = 0,
} native_taskbar_event_type_t;

/// One TaskbarEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_taskbar_event_type_t type;
  union {
    struct {
      native_taskbar_thumbnail_button_id_t button_id;
    } thumbnail_button_clicked;
  } data;
} native_taskbar_event_t;

typedef void (*native_taskbar_event_callback_t)(const native_taskbar_event_t* event, void* user_data);
typedef void (*native_taskbar_event_callback_t_async)(const native_taskbar_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_taskbar_flash_options_free(native_taskbar_flash_options_t* value);

/// Creates a TaskbarThumbnailButton instance; release it with native_taskbar_thumbnail_button_free().
FFI_PLUGIN_EXPORT
native_taskbar_thumbnail_button_t native_taskbar_thumbnail_button_create(native_image_t icon, const char* tooltip);

FFI_PLUGIN_EXPORT
native_taskbar_thumbnail_button_id_t native_taskbar_thumbnail_button_get_id(native_taskbar_thumbnail_button_t taskbar_thumbnail_button);

FFI_PLUGIN_EXPORT
void native_taskbar_thumbnail_button_set_icon(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, native_image_t icon);

/// Caller owns the returned handle; release it with native_image_free().
FFI_PLUGIN_EXPORT
native_image_t native_taskbar_thumbnail_button_get_icon(native_taskbar_thumbnail_button_t taskbar_thumbnail_button);

FFI_PLUGIN_EXPORT
void native_taskbar_thumbnail_button_set_tooltip(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, const char* tooltip);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_taskbar_thumbnail_button_get_tooltip(native_taskbar_thumbnail_button_t taskbar_thumbnail_button);

FFI_PLUGIN_EXPORT
void native_taskbar_thumbnail_button_set_enabled(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, bool is_enabled);

FFI_PLUGIN_EXPORT
bool native_taskbar_thumbnail_button_is_enabled(native_taskbar_thumbnail_button_t taskbar_thumbnail_button);

FFI_PLUGIN_EXPORT
void native_taskbar_thumbnail_button_set_visible(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, bool is_visible);

FFI_PLUGIN_EXPORT
bool native_taskbar_thumbnail_button_is_visible(native_taskbar_thumbnail_button_t taskbar_thumbnail_button);

FFI_PLUGIN_EXPORT
void native_taskbar_thumbnail_button_set_interactive(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, bool is_interactive);

FFI_PLUGIN_EXPORT
bool native_taskbar_thumbnail_button_is_interactive(native_taskbar_thumbnail_button_t taskbar_thumbnail_button);

FFI_PLUGIN_EXPORT
void native_taskbar_thumbnail_button_set_has_background(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, bool has_background);

FFI_PLUGIN_EXPORT
bool native_taskbar_thumbnail_button_has_background(native_taskbar_thumbnail_button_t taskbar_thumbnail_button);

FFI_PLUGIN_EXPORT
void native_taskbar_thumbnail_button_set_dismiss_on_click(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, bool is_dismiss_on_click);

FFI_PLUGIN_EXPORT
bool native_taskbar_thumbnail_button_is_dismiss_on_click(native_taskbar_thumbnail_button_t taskbar_thumbnail_button);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_taskbar_thumbnail_button_free(native_taskbar_thumbnail_button_t taskbar_thumbnail_button);

/// Frees the array and releases every handle it contains.
FFI_PLUGIN_EXPORT
void native_taskbar_thumbnail_button_list_free(native_taskbar_thumbnail_button_list_t* list);

/// Frees only the array; the caller takes over the handles.
FFI_PLUGIN_EXPORT
void native_taskbar_thumbnail_button_list_release(native_taskbar_thumbnail_button_list_t* list);

/// Registers @p callback for every TaskbarEvent this TaskbarThumbnailButton emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_taskbar_thumbnail_button_add_listener(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, native_taskbar_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_taskbar_thumbnail_button_add_listener_async(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, native_taskbar_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_taskbar_thumbnail_button_remove_listener(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, native_listener_id_t listener_id);

FFI_PLUGIN_EXPORT
bool native_window_taskbar_is_supported(void);

FFI_PLUGIN_EXPORT
unsigned long native_window_taskbar_get_max_thumbnail_button_count(void);

FFI_PLUGIN_EXPORT
bool native_window_taskbar_set_progress_state(native_window_taskbar_t window_taskbar, native_taskbar_progress_state_t state);

FFI_PLUGIN_EXPORT
native_taskbar_progress_state_t native_window_taskbar_get_progress_state(native_window_taskbar_t window_taskbar);

FFI_PLUGIN_EXPORT
bool native_window_taskbar_set_progress_value(native_window_taskbar_t window_taskbar, double progress);

FFI_PLUGIN_EXPORT
double native_window_taskbar_get_progress_value(native_window_taskbar_t window_taskbar);

FFI_PLUGIN_EXPORT
bool native_window_taskbar_set_overlay_icon(native_window_taskbar_t window_taskbar, native_image_t icon, const char* description);

/// Caller owns the returned handle; release it with native_image_free().
FFI_PLUGIN_EXPORT
native_image_t native_window_taskbar_get_overlay_icon(native_window_taskbar_t window_taskbar);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_window_taskbar_get_overlay_icon_description(native_window_taskbar_t window_taskbar);

FFI_PLUGIN_EXPORT
bool native_window_taskbar_set_thumbnail(native_window_taskbar_t window_taskbar, native_image_t thumbnail);

/// Caller owns the returned handle; release it with native_image_free().
FFI_PLUGIN_EXPORT
native_image_t native_window_taskbar_get_thumbnail(native_window_taskbar_t window_taskbar);

FFI_PLUGIN_EXPORT
bool native_window_taskbar_reset_thumbnail(native_window_taskbar_t window_taskbar);

FFI_PLUGIN_EXPORT
bool native_window_taskbar_add_thumbnail_button(native_window_taskbar_t window_taskbar, native_taskbar_thumbnail_button_t button);

FFI_PLUGIN_EXPORT
bool native_window_taskbar_insert_thumbnail_button(native_window_taskbar_t window_taskbar, unsigned long index, native_taskbar_thumbnail_button_t button);

FFI_PLUGIN_EXPORT
bool native_window_taskbar_remove_thumbnail_button(native_window_taskbar_t window_taskbar, native_taskbar_thumbnail_button_t button);

FFI_PLUGIN_EXPORT
bool native_window_taskbar_remove_thumbnail_button_by_id(native_window_taskbar_t window_taskbar, native_taskbar_thumbnail_button_id_t button_id);

FFI_PLUGIN_EXPORT
bool native_window_taskbar_remove_thumbnail_button_at(native_window_taskbar_t window_taskbar, unsigned long index);

FFI_PLUGIN_EXPORT
void native_window_taskbar_clear_thumbnail_buttons(native_window_taskbar_t window_taskbar);

FFI_PLUGIN_EXPORT
unsigned long native_window_taskbar_get_thumbnail_button_count(native_window_taskbar_t window_taskbar);

/// Caller owns the returned handle; release it with native_taskbar_thumbnail_button_free().
FFI_PLUGIN_EXPORT
native_taskbar_thumbnail_button_t native_window_taskbar_get_thumbnail_button_at(native_window_taskbar_t window_taskbar, unsigned long index);

/// Caller owns the returned handle; release it with native_taskbar_thumbnail_button_free().
FFI_PLUGIN_EXPORT
native_taskbar_thumbnail_button_t native_window_taskbar_get_thumbnail_button_by_id(native_window_taskbar_t window_taskbar, native_taskbar_thumbnail_button_id_t button_id);

FFI_PLUGIN_EXPORT
native_taskbar_thumbnail_button_list_t native_window_taskbar_get_all_thumbnail_buttons(native_window_taskbar_t window_taskbar);

FFI_PLUGIN_EXPORT
bool native_window_taskbar_start_flashing(native_window_taskbar_t window_taskbar, native_taskbar_flash_options_t options);

FFI_PLUGIN_EXPORT
bool native_window_taskbar_stop_flashing(native_window_taskbar_t window_taskbar);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_window_taskbar_free(native_window_taskbar_t window_taskbar);

/// Registers @p callback for every TaskbarEvent this WindowTaskbar emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_window_taskbar_add_listener(native_window_taskbar_t window_taskbar, native_taskbar_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_window_taskbar_add_listener_async(native_window_taskbar_t window_taskbar, native_taskbar_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_window_taskbar_remove_listener(native_window_taskbar_t window_taskbar, native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class TaskbarEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_taskbar_event(const nativeapi::TaskbarEvent& event, native_taskbar_event_t* out);
/// Releases everything to_c_taskbar_event() allocated.
void free_c_taskbar_event(native_taskbar_event_t* value);

#endif

#ifdef __cplusplus
#include "../window_taskbar.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_taskbar_progress_state_t to_c_taskbar_progress_state(nativeapi::TaskbarProgressState value);
inline nativeapi::TaskbarProgressState to_cpp_taskbar_progress_state(native_taskbar_progress_state_t value);
inline native_taskbar_flash_target_t to_c_taskbar_flash_target(nativeapi::TaskbarFlashTarget value);
inline nativeapi::TaskbarFlashTarget to_cpp_taskbar_flash_target(native_taskbar_flash_target_t value);
inline native_taskbar_flash_options_t to_c_taskbar_flash_options(const nativeapi::TaskbarFlashOptions& value);
inline nativeapi::TaskbarFlashOptions to_cpp_taskbar_flash_options(const native_taskbar_flash_options_t& value);

inline native_taskbar_progress_state_t to_c_taskbar_progress_state(nativeapi::TaskbarProgressState value) {
  switch (value) {
    case nativeapi::TaskbarProgressState::None:
      return NATIVE_TASKBAR_PROGRESS_STATE_NONE;
    case nativeapi::TaskbarProgressState::Indeterminate:
      return NATIVE_TASKBAR_PROGRESS_STATE_INDETERMINATE;
    case nativeapi::TaskbarProgressState::Normal:
      return NATIVE_TASKBAR_PROGRESS_STATE_NORMAL;
    case nativeapi::TaskbarProgressState::Paused:
      return NATIVE_TASKBAR_PROGRESS_STATE_PAUSED;
    case nativeapi::TaskbarProgressState::Error:
      return NATIVE_TASKBAR_PROGRESS_STATE_ERROR;
    default:
      return NATIVE_TASKBAR_PROGRESS_STATE_NONE;
  }
}

inline nativeapi::TaskbarProgressState to_cpp_taskbar_progress_state(native_taskbar_progress_state_t value) {
  switch (value) {
    case NATIVE_TASKBAR_PROGRESS_STATE_NONE:
      return nativeapi::TaskbarProgressState::None;
    case NATIVE_TASKBAR_PROGRESS_STATE_INDETERMINATE:
      return nativeapi::TaskbarProgressState::Indeterminate;
    case NATIVE_TASKBAR_PROGRESS_STATE_NORMAL:
      return nativeapi::TaskbarProgressState::Normal;
    case NATIVE_TASKBAR_PROGRESS_STATE_PAUSED:
      return nativeapi::TaskbarProgressState::Paused;
    case NATIVE_TASKBAR_PROGRESS_STATE_ERROR:
      return nativeapi::TaskbarProgressState::Error;
    default:
      return static_cast<nativeapi::TaskbarProgressState>(value);
  }
}

inline native_taskbar_flash_target_t to_c_taskbar_flash_target(nativeapi::TaskbarFlashTarget value) {
  switch (value) {
    case nativeapi::TaskbarFlashTarget::All:
      return NATIVE_TASKBAR_FLASH_TARGET_ALL;
    case nativeapi::TaskbarFlashTarget::Caption:
      return NATIVE_TASKBAR_FLASH_TARGET_CAPTION;
    case nativeapi::TaskbarFlashTarget::Taskbar:
      return NATIVE_TASKBAR_FLASH_TARGET_TASKBAR;
    default:
      return NATIVE_TASKBAR_FLASH_TARGET_ALL;
  }
}

inline nativeapi::TaskbarFlashTarget to_cpp_taskbar_flash_target(native_taskbar_flash_target_t value) {
  switch (value) {
    case NATIVE_TASKBAR_FLASH_TARGET_ALL:
      return nativeapi::TaskbarFlashTarget::All;
    case NATIVE_TASKBAR_FLASH_TARGET_CAPTION:
      return nativeapi::TaskbarFlashTarget::Caption;
    case NATIVE_TASKBAR_FLASH_TARGET_TASKBAR:
      return nativeapi::TaskbarFlashTarget::Taskbar;
    default:
      return static_cast<nativeapi::TaskbarFlashTarget>(value);
  }
}

inline native_taskbar_flash_options_t to_c_taskbar_flash_options(const nativeapi::TaskbarFlashOptions& value) {
  native_taskbar_flash_options_t result = {};
  result.target = to_c_taskbar_flash_target(value.target);
  result.count = value.count;
  result.timeout_ms = value.timeout_ms;
  result.stop_on_foreground = value.stop_on_foreground;
  return result;
}

inline bool try_to_cpp_taskbar_flash_options(const native_taskbar_flash_options_t& value, nativeapi::TaskbarFlashOptions& result) {
  result = {};
  result.target = to_cpp_taskbar_flash_target(value.target);
  result.count = value.count;
  result.timeout_ms = value.timeout_ms;
  result.stop_on_foreground = value.stop_on_foreground;
  return true;
}

inline nativeapi::TaskbarFlashOptions to_cpp_taskbar_flash_options(const native_taskbar_flash_options_t& value) {
  nativeapi::TaskbarFlashOptions result = {};
  (void)try_to_cpp_taskbar_flash_options(value, result);
  return result;
}

#endif  // __cplusplus
