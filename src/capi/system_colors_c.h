// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
typedef uint64_t native_window_t;

#include "color_c.h"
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

typedef enum {
  NATIVE_SYSTEM_COLOR_ROLE_PRIMARY_TEXT = 0,
  NATIVE_SYSTEM_COLOR_ROLE_SECONDARY_TEXT = 1,
  NATIVE_SYSTEM_COLOR_ROLE_DISABLED_TEXT = 2,
  NATIVE_SYSTEM_COLOR_ROLE_WINDOW_BACKGROUND = 3,
  NATIVE_SYSTEM_COLOR_ROLE_CONTROL_BACKGROUND = 4,
  NATIVE_SYSTEM_COLOR_ROLE_SEPARATOR = 5,
  NATIVE_SYSTEM_COLOR_ROLE_ACCENT = 6,
  NATIVE_SYSTEM_COLOR_ROLE_SELECTED_BACKGROUND = 7,
  NATIVE_SYSTEM_COLOR_ROLE_SELECTED_TEXT = 8,
  NATIVE_SYSTEM_COLOR_ROLE_UNFOCUSED_SELECTED_BACKGROUND = 9,
  NATIVE_SYSTEM_COLOR_ROLE_UNFOCUSED_SELECTED_TEXT = 10,
  NATIVE_SYSTEM_COLOR_ROLE_FOCUS_RING = 11,
} native_system_color_role_t;

typedef enum {
  NATIVE_SYSTEM_COLOR_SPACE_UNKNOWN = 0,
  NATIVE_SYSTEM_COLOR_SPACE_SRGB = 1,
} native_system_color_space_t;

typedef enum {
  NATIVE_SYSTEM_COLOR_SOURCE_MISSING = 0,
  NATIVE_SYSTEM_COLOR_SOURCE_NATIVE = 1,
  NATIVE_SYSTEM_COLOR_SOURCE_HIGH_CONTRAST = 2,
  NATIVE_SYSTEM_COLOR_SOURCE_DERIVED = 3,
  NATIVE_SYSTEM_COLOR_SOURCE_SYSTEM_FALLBACK = 4,
} native_system_color_source_t;

typedef enum {
  NATIVE_SYSTEM_COLOR_BACKEND_AUTO = 0,
  NATIVE_SYSTEM_COLOR_BACKEND_NATIVE = 1,
  NATIVE_SYSTEM_COLOR_BACKEND_WIN_UI3 = 2,
} native_system_color_backend_t;

typedef enum {
  NATIVE_SYSTEM_COLOR_CHANGE_REASON_UNKNOWN = 0,
  NATIVE_SYSTEM_COLOR_CHANGE_REASON_THEME = 1,
  NATIVE_SYSTEM_COLOR_CHANGE_REASON_ACCENT_COLOR = 2,
  NATIVE_SYSTEM_COLOR_CHANGE_REASON_HIGH_CONTRAST = 3,
  NATIVE_SYSTEM_COLOR_CHANGE_REASON_WINDOW_ACTIVATION = 4,
  NATIVE_SYSTEM_COLOR_CHANGE_REASON_WINDOW_APPEARANCE = 5,
} native_system_color_change_reason_t;

typedef struct {
  bool available;
  native_color_t color;
  native_system_color_source_t source;
} native_system_color_entry_t;

typedef struct {
  bool valid;
  native_window_id_t window_id;
  native_system_color_backend_t backend;
  native_system_color_space_t color_space;
  native_brightness_t effective_brightness;
  bool high_contrast;
  bool window_active;
  bool per_window_appearance_supported;
  native_system_color_entry_t primary_text;
  native_system_color_entry_t secondary_text;
  native_system_color_entry_t disabled_text;
  native_system_color_entry_t window_background;
  native_system_color_entry_t control_background;
  native_system_color_entry_t separator;
  native_system_color_entry_t accent;
  native_system_color_entry_t selected_background;
  native_system_color_entry_t selected_text;
  native_system_color_entry_t unfocused_selected_background;
  native_system_color_entry_t unfocused_selected_text;
  native_system_color_entry_t focus_ring;
} native_system_colors_snapshot_t;

/// Which concrete SystemColorsEvent arrived.
typedef enum {
  NATIVE_SYSTEM_COLORS_EVENT_TYPE_CHANGED = 0,
} native_system_colors_event_type_t;

/// One SystemColorsEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_system_colors_event_type_t type;
  union {
    struct {
      native_window_id_t window_id;
      native_system_color_change_reason_t change_reason;
      native_system_colors_snapshot_t snapshot;
    } changed;
  } data;
} native_system_colors_event_t;

typedef void (*native_system_colors_event_callback_t)(const native_system_colors_event_t* event, void* user_data);
typedef void (*native_system_colors_event_callback_t_async)(const native_system_colors_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_system_color_entry_free(native_system_color_entry_t* value);

FFI_PLUGIN_EXPORT
native_system_color_entry_t native_system_colors_snapshot_get_color(native_system_colors_snapshot_t system_colors_snapshot, native_system_color_role_t role);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_system_colors_snapshot_free(native_system_colors_snapshot_t* value);

FFI_PLUGIN_EXPORT
bool native_system_colors_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_system_colors_is_backend_supported(native_system_color_backend_t backend);

FFI_PLUGIN_EXPORT
bool native_system_colors_is_per_window_appearance_supported(native_system_color_backend_t backend);

FFI_PLUGIN_EXPORT
native_system_colors_snapshot_t native_system_colors_get_system_snapshot(native_system_color_backend_t backend);

FFI_PLUGIN_EXPORT
native_system_colors_snapshot_t native_system_colors_get_window_snapshot(native_window_t window, native_system_color_backend_t backend);

FFI_PLUGIN_EXPORT
native_system_color_entry_t native_system_colors_get_system_color(native_system_color_role_t role, native_system_color_backend_t backend);

FFI_PLUGIN_EXPORT
native_system_color_entry_t native_system_colors_get_window_color(native_window_t window, native_system_color_role_t role, native_system_color_backend_t backend);

FFI_PLUGIN_EXPORT
bool native_system_colors_observe_window(native_window_t window, native_system_color_backend_t backend);

FFI_PLUGIN_EXPORT
bool native_system_colors_unobserve_window(native_window_id_t window_id);

FFI_PLUGIN_EXPORT
bool native_system_colors_is_observing_window(native_window_id_t window_id);

FFI_PLUGIN_EXPORT
bool native_system_colors_refresh(void);

FFI_PLUGIN_EXPORT
bool native_system_colors_refresh_window(native_window_t window, native_system_color_backend_t backend);

/// Registers @p callback for every SystemColorsEvent this SystemColors emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_system_colors_add_listener(native_system_colors_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_system_colors_add_listener_async(native_system_colors_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_system_colors_remove_listener(native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class SystemColorsEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_system_colors_event(const nativeapi::SystemColorsEvent& event, native_system_colors_event_t* out);
/// Releases everything to_c_system_colors_event() allocated.
void free_c_system_colors_event(native_system_colors_event_t* value);

#endif

#ifdef __cplusplus
#include "../system_colors.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_system_color_role_t to_c_system_color_role(nativeapi::SystemColorRole value);
inline nativeapi::SystemColorRole to_cpp_system_color_role(native_system_color_role_t value);
inline native_system_color_space_t to_c_system_color_space(nativeapi::SystemColorSpace value);
inline nativeapi::SystemColorSpace to_cpp_system_color_space(native_system_color_space_t value);
inline native_system_color_source_t to_c_system_color_source(nativeapi::SystemColorSource value);
inline nativeapi::SystemColorSource to_cpp_system_color_source(native_system_color_source_t value);
inline native_system_color_backend_t to_c_system_color_backend(nativeapi::SystemColorBackend value);
inline nativeapi::SystemColorBackend to_cpp_system_color_backend(native_system_color_backend_t value);
inline native_system_color_change_reason_t to_c_system_color_change_reason(nativeapi::SystemColorChangeReason value);
inline nativeapi::SystemColorChangeReason to_cpp_system_color_change_reason(native_system_color_change_reason_t value);
inline native_system_color_entry_t to_c_system_color_entry(const nativeapi::SystemColorEntry& value);
inline nativeapi::SystemColorEntry to_cpp_system_color_entry(const native_system_color_entry_t& value);
inline native_system_colors_snapshot_t to_c_system_colors_snapshot(const nativeapi::SystemColorsSnapshot& value);
inline nativeapi::SystemColorsSnapshot to_cpp_system_colors_snapshot(const native_system_colors_snapshot_t& value);

inline native_system_color_role_t to_c_system_color_role(nativeapi::SystemColorRole value) {
  switch (value) {
    case nativeapi::SystemColorRole::PrimaryText:
      return NATIVE_SYSTEM_COLOR_ROLE_PRIMARY_TEXT;
    case nativeapi::SystemColorRole::SecondaryText:
      return NATIVE_SYSTEM_COLOR_ROLE_SECONDARY_TEXT;
    case nativeapi::SystemColorRole::DisabledText:
      return NATIVE_SYSTEM_COLOR_ROLE_DISABLED_TEXT;
    case nativeapi::SystemColorRole::WindowBackground:
      return NATIVE_SYSTEM_COLOR_ROLE_WINDOW_BACKGROUND;
    case nativeapi::SystemColorRole::ControlBackground:
      return NATIVE_SYSTEM_COLOR_ROLE_CONTROL_BACKGROUND;
    case nativeapi::SystemColorRole::Separator:
      return NATIVE_SYSTEM_COLOR_ROLE_SEPARATOR;
    case nativeapi::SystemColorRole::Accent:
      return NATIVE_SYSTEM_COLOR_ROLE_ACCENT;
    case nativeapi::SystemColorRole::SelectedBackground:
      return NATIVE_SYSTEM_COLOR_ROLE_SELECTED_BACKGROUND;
    case nativeapi::SystemColorRole::SelectedText:
      return NATIVE_SYSTEM_COLOR_ROLE_SELECTED_TEXT;
    case nativeapi::SystemColorRole::UnfocusedSelectedBackground:
      return NATIVE_SYSTEM_COLOR_ROLE_UNFOCUSED_SELECTED_BACKGROUND;
    case nativeapi::SystemColorRole::UnfocusedSelectedText:
      return NATIVE_SYSTEM_COLOR_ROLE_UNFOCUSED_SELECTED_TEXT;
    case nativeapi::SystemColorRole::FocusRing:
      return NATIVE_SYSTEM_COLOR_ROLE_FOCUS_RING;
    default:
      return NATIVE_SYSTEM_COLOR_ROLE_PRIMARY_TEXT;
  }
}

inline nativeapi::SystemColorRole to_cpp_system_color_role(native_system_color_role_t value) {
  switch (value) {
    case NATIVE_SYSTEM_COLOR_ROLE_PRIMARY_TEXT:
      return nativeapi::SystemColorRole::PrimaryText;
    case NATIVE_SYSTEM_COLOR_ROLE_SECONDARY_TEXT:
      return nativeapi::SystemColorRole::SecondaryText;
    case NATIVE_SYSTEM_COLOR_ROLE_DISABLED_TEXT:
      return nativeapi::SystemColorRole::DisabledText;
    case NATIVE_SYSTEM_COLOR_ROLE_WINDOW_BACKGROUND:
      return nativeapi::SystemColorRole::WindowBackground;
    case NATIVE_SYSTEM_COLOR_ROLE_CONTROL_BACKGROUND:
      return nativeapi::SystemColorRole::ControlBackground;
    case NATIVE_SYSTEM_COLOR_ROLE_SEPARATOR:
      return nativeapi::SystemColorRole::Separator;
    case NATIVE_SYSTEM_COLOR_ROLE_ACCENT:
      return nativeapi::SystemColorRole::Accent;
    case NATIVE_SYSTEM_COLOR_ROLE_SELECTED_BACKGROUND:
      return nativeapi::SystemColorRole::SelectedBackground;
    case NATIVE_SYSTEM_COLOR_ROLE_SELECTED_TEXT:
      return nativeapi::SystemColorRole::SelectedText;
    case NATIVE_SYSTEM_COLOR_ROLE_UNFOCUSED_SELECTED_BACKGROUND:
      return nativeapi::SystemColorRole::UnfocusedSelectedBackground;
    case NATIVE_SYSTEM_COLOR_ROLE_UNFOCUSED_SELECTED_TEXT:
      return nativeapi::SystemColorRole::UnfocusedSelectedText;
    case NATIVE_SYSTEM_COLOR_ROLE_FOCUS_RING:
      return nativeapi::SystemColorRole::FocusRing;
    default:
      return static_cast<nativeapi::SystemColorRole>(value);
  }
}

inline native_system_color_space_t to_c_system_color_space(nativeapi::SystemColorSpace value) {
  switch (value) {
    case nativeapi::SystemColorSpace::Unknown:
      return NATIVE_SYSTEM_COLOR_SPACE_UNKNOWN;
    case nativeapi::SystemColorSpace::SRGB:
      return NATIVE_SYSTEM_COLOR_SPACE_SRGB;
    default:
      return NATIVE_SYSTEM_COLOR_SPACE_UNKNOWN;
  }
}

inline nativeapi::SystemColorSpace to_cpp_system_color_space(native_system_color_space_t value) {
  switch (value) {
    case NATIVE_SYSTEM_COLOR_SPACE_UNKNOWN:
      return nativeapi::SystemColorSpace::Unknown;
    case NATIVE_SYSTEM_COLOR_SPACE_SRGB:
      return nativeapi::SystemColorSpace::SRGB;
    default:
      return static_cast<nativeapi::SystemColorSpace>(value);
  }
}

inline native_system_color_source_t to_c_system_color_source(nativeapi::SystemColorSource value) {
  switch (value) {
    case nativeapi::SystemColorSource::Missing:
      return NATIVE_SYSTEM_COLOR_SOURCE_MISSING;
    case nativeapi::SystemColorSource::Native:
      return NATIVE_SYSTEM_COLOR_SOURCE_NATIVE;
    case nativeapi::SystemColorSource::HighContrast:
      return NATIVE_SYSTEM_COLOR_SOURCE_HIGH_CONTRAST;
    case nativeapi::SystemColorSource::Derived:
      return NATIVE_SYSTEM_COLOR_SOURCE_DERIVED;
    case nativeapi::SystemColorSource::SystemFallback:
      return NATIVE_SYSTEM_COLOR_SOURCE_SYSTEM_FALLBACK;
    default:
      return NATIVE_SYSTEM_COLOR_SOURCE_MISSING;
  }
}

inline nativeapi::SystemColorSource to_cpp_system_color_source(native_system_color_source_t value) {
  switch (value) {
    case NATIVE_SYSTEM_COLOR_SOURCE_MISSING:
      return nativeapi::SystemColorSource::Missing;
    case NATIVE_SYSTEM_COLOR_SOURCE_NATIVE:
      return nativeapi::SystemColorSource::Native;
    case NATIVE_SYSTEM_COLOR_SOURCE_HIGH_CONTRAST:
      return nativeapi::SystemColorSource::HighContrast;
    case NATIVE_SYSTEM_COLOR_SOURCE_DERIVED:
      return nativeapi::SystemColorSource::Derived;
    case NATIVE_SYSTEM_COLOR_SOURCE_SYSTEM_FALLBACK:
      return nativeapi::SystemColorSource::SystemFallback;
    default:
      return static_cast<nativeapi::SystemColorSource>(value);
  }
}

inline native_system_color_backend_t to_c_system_color_backend(nativeapi::SystemColorBackend value) {
  switch (value) {
    case nativeapi::SystemColorBackend::Auto:
      return NATIVE_SYSTEM_COLOR_BACKEND_AUTO;
    case nativeapi::SystemColorBackend::Native:
      return NATIVE_SYSTEM_COLOR_BACKEND_NATIVE;
    case nativeapi::SystemColorBackend::WinUI3:
      return NATIVE_SYSTEM_COLOR_BACKEND_WIN_UI3;
    default:
      return NATIVE_SYSTEM_COLOR_BACKEND_AUTO;
  }
}

inline nativeapi::SystemColorBackend to_cpp_system_color_backend(native_system_color_backend_t value) {
  switch (value) {
    case NATIVE_SYSTEM_COLOR_BACKEND_AUTO:
      return nativeapi::SystemColorBackend::Auto;
    case NATIVE_SYSTEM_COLOR_BACKEND_NATIVE:
      return nativeapi::SystemColorBackend::Native;
    case NATIVE_SYSTEM_COLOR_BACKEND_WIN_UI3:
      return nativeapi::SystemColorBackend::WinUI3;
    default:
      return static_cast<nativeapi::SystemColorBackend>(value);
  }
}

inline native_system_color_change_reason_t to_c_system_color_change_reason(nativeapi::SystemColorChangeReason value) {
  switch (value) {
    case nativeapi::SystemColorChangeReason::Unknown:
      return NATIVE_SYSTEM_COLOR_CHANGE_REASON_UNKNOWN;
    case nativeapi::SystemColorChangeReason::Theme:
      return NATIVE_SYSTEM_COLOR_CHANGE_REASON_THEME;
    case nativeapi::SystemColorChangeReason::AccentColor:
      return NATIVE_SYSTEM_COLOR_CHANGE_REASON_ACCENT_COLOR;
    case nativeapi::SystemColorChangeReason::HighContrast:
      return NATIVE_SYSTEM_COLOR_CHANGE_REASON_HIGH_CONTRAST;
    case nativeapi::SystemColorChangeReason::WindowActivation:
      return NATIVE_SYSTEM_COLOR_CHANGE_REASON_WINDOW_ACTIVATION;
    case nativeapi::SystemColorChangeReason::WindowAppearance:
      return NATIVE_SYSTEM_COLOR_CHANGE_REASON_WINDOW_APPEARANCE;
    default:
      return NATIVE_SYSTEM_COLOR_CHANGE_REASON_UNKNOWN;
  }
}

inline nativeapi::SystemColorChangeReason to_cpp_system_color_change_reason(native_system_color_change_reason_t value) {
  switch (value) {
    case NATIVE_SYSTEM_COLOR_CHANGE_REASON_UNKNOWN:
      return nativeapi::SystemColorChangeReason::Unknown;
    case NATIVE_SYSTEM_COLOR_CHANGE_REASON_THEME:
      return nativeapi::SystemColorChangeReason::Theme;
    case NATIVE_SYSTEM_COLOR_CHANGE_REASON_ACCENT_COLOR:
      return nativeapi::SystemColorChangeReason::AccentColor;
    case NATIVE_SYSTEM_COLOR_CHANGE_REASON_HIGH_CONTRAST:
      return nativeapi::SystemColorChangeReason::HighContrast;
    case NATIVE_SYSTEM_COLOR_CHANGE_REASON_WINDOW_ACTIVATION:
      return nativeapi::SystemColorChangeReason::WindowActivation;
    case NATIVE_SYSTEM_COLOR_CHANGE_REASON_WINDOW_APPEARANCE:
      return nativeapi::SystemColorChangeReason::WindowAppearance;
    default:
      return static_cast<nativeapi::SystemColorChangeReason>(value);
  }
}

inline native_system_color_entry_t to_c_system_color_entry(const nativeapi::SystemColorEntry& value) {
  native_system_color_entry_t result = {};
  result.available = value.available;
  result.color = to_c_color(value.color);
  result.source = to_c_system_color_source(value.source);
  return result;
}

inline bool try_to_cpp_system_color_entry(const native_system_color_entry_t& value, nativeapi::SystemColorEntry& result) {
  result = {};
  result.available = value.available;
  if (!try_to_cpp_color(value.color, result.color)) return false;
  result.source = to_cpp_system_color_source(value.source);
  return true;
}

inline nativeapi::SystemColorEntry to_cpp_system_color_entry(const native_system_color_entry_t& value) {
  nativeapi::SystemColorEntry result = {};
  (void)try_to_cpp_system_color_entry(value, result);
  return result;
}

inline native_system_colors_snapshot_t to_c_system_colors_snapshot(const nativeapi::SystemColorsSnapshot& value) {
  native_system_colors_snapshot_t result = {};
  result.valid = value.valid;
  result.window_id = value.window_id;
  result.backend = to_c_system_color_backend(value.backend);
  result.color_space = to_c_system_color_space(value.color_space);
  result.effective_brightness = to_c_brightness(value.effective_brightness);
  result.high_contrast = value.high_contrast;
  result.window_active = value.window_active;
  result.per_window_appearance_supported = value.per_window_appearance_supported;
  result.primary_text = to_c_system_color_entry(value.primary_text);
  result.secondary_text = to_c_system_color_entry(value.secondary_text);
  result.disabled_text = to_c_system_color_entry(value.disabled_text);
  result.window_background = to_c_system_color_entry(value.window_background);
  result.control_background = to_c_system_color_entry(value.control_background);
  result.separator = to_c_system_color_entry(value.separator);
  result.accent = to_c_system_color_entry(value.accent);
  result.selected_background = to_c_system_color_entry(value.selected_background);
  result.selected_text = to_c_system_color_entry(value.selected_text);
  result.unfocused_selected_background = to_c_system_color_entry(value.unfocused_selected_background);
  result.unfocused_selected_text = to_c_system_color_entry(value.unfocused_selected_text);
  result.focus_ring = to_c_system_color_entry(value.focus_ring);
  return result;
}

inline bool try_to_cpp_system_colors_snapshot(const native_system_colors_snapshot_t& value, nativeapi::SystemColorsSnapshot& result) {
  result = {};
  result.valid = value.valid;
  result.window_id = value.window_id;
  result.backend = to_cpp_system_color_backend(value.backend);
  result.color_space = to_cpp_system_color_space(value.color_space);
  result.effective_brightness = to_cpp_brightness(value.effective_brightness);
  result.high_contrast = value.high_contrast;
  result.window_active = value.window_active;
  result.per_window_appearance_supported = value.per_window_appearance_supported;
  if (!try_to_cpp_system_color_entry(value.primary_text, result.primary_text)) return false;
  if (!try_to_cpp_system_color_entry(value.secondary_text, result.secondary_text)) return false;
  if (!try_to_cpp_system_color_entry(value.disabled_text, result.disabled_text)) return false;
  if (!try_to_cpp_system_color_entry(value.window_background, result.window_background)) return false;
  if (!try_to_cpp_system_color_entry(value.control_background, result.control_background)) return false;
  if (!try_to_cpp_system_color_entry(value.separator, result.separator)) return false;
  if (!try_to_cpp_system_color_entry(value.accent, result.accent)) return false;
  if (!try_to_cpp_system_color_entry(value.selected_background, result.selected_background)) return false;
  if (!try_to_cpp_system_color_entry(value.selected_text, result.selected_text)) return false;
  if (!try_to_cpp_system_color_entry(value.unfocused_selected_background, result.unfocused_selected_background)) return false;
  if (!try_to_cpp_system_color_entry(value.unfocused_selected_text, result.unfocused_selected_text)) return false;
  if (!try_to_cpp_system_color_entry(value.focus_ring, result.focus_ring)) return false;
  return true;
}

inline nativeapi::SystemColorsSnapshot to_cpp_system_colors_snapshot(const native_system_colors_snapshot_t& value) {
  nativeapi::SystemColorsSnapshot result = {};
  (void)try_to_cpp_system_colors_snapshot(value, result);
  return result;
}

#endif  // __cplusplus
