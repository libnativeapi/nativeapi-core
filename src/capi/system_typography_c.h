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

typedef enum {
  NATIVE_CONTROL_SIZE_REGULAR = 0,
  NATIVE_CONTROL_SIZE_MINI = 1,
  NATIVE_CONTROL_SIZE_SMALL = 2,
  NATIVE_CONTROL_SIZE_LARGE = 3,
  NATIVE_CONTROL_SIZE_EXTRA_LARGE = 4,
} native_control_size_t;

typedef struct { native_control_size_t* values; long count; } native_control_size_list_t;
typedef struct {
  char* family_name;
  double size;
  int weight;
  bool italic;
} native_system_font_info_t;

typedef struct {
  native_control_size_t control_size;
  bool is_native_tier;
  double font_size;
  double standard_height;
  double min_height;
} native_control_sizing_metrics_t;

typedef struct {
  bool valid;
  native_system_font_info_t body_font;
  native_system_font_info_t label_font;
  native_system_font_info_t monospace_font;
  double text_scale_factor;
  double display_scale_factor;
} native_system_typography_snapshot_t;

/// Which concrete SystemTypographyEvent arrived.
typedef enum {
  NATIVE_SYSTEM_TYPOGRAPHY_EVENT_TYPE_CHANGED = 0,
} native_system_typography_event_type_t;

/// One SystemTypographyEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_system_typography_event_type_t type;
  union {
    struct {
      native_system_typography_snapshot_t snapshot;
    } changed;
  } data;
} native_system_typography_event_t;

typedef void (*native_system_typography_event_callback_t)(const native_system_typography_event_t* event, void* user_data);
typedef void (*native_system_typography_event_callback_t_async)(const native_system_typography_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_system_font_info_free(native_system_font_info_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_control_sizing_metrics_free(native_control_sizing_metrics_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_system_typography_snapshot_free(native_system_typography_snapshot_t* value);

/// Frees the array owned by @p list.
FFI_PLUGIN_EXPORT
void native_control_size_list_free(native_control_size_list_t* list);

FFI_PLUGIN_EXPORT
bool native_system_typography_is_supported(void);

FFI_PLUGIN_EXPORT
native_system_typography_snapshot_t native_system_typography_get_snapshot(void);

FFI_PLUGIN_EXPORT
native_system_font_info_t native_system_typography_get_body_font(void);

FFI_PLUGIN_EXPORT
native_control_sizing_metrics_t native_system_typography_get_control_sizing(native_control_size_t size);

FFI_PLUGIN_EXPORT
native_control_size_list_t native_system_typography_get_supported_control_sizes(void);

FFI_PLUGIN_EXPORT
bool native_system_typography_refresh(void);

/// Registers @p callback for every SystemTypographyEvent this SystemTypography emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_system_typography_add_listener(native_system_typography_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_system_typography_add_listener_async(native_system_typography_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_system_typography_remove_listener(native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class SystemTypographyEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_system_typography_event(const nativeapi::SystemTypographyEvent& event, native_system_typography_event_t* out);
/// Releases everything to_c_system_typography_event() allocated.
void free_c_system_typography_event(native_system_typography_event_t* value);

#endif

#ifdef __cplusplus
#include "../system_typography.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

#include <cstdlib>
#include <stdexcept>
#include "../foundation/handle_table.h"
inline native_control_size_t to_c_control_size(nativeapi::ControlSize value);
inline nativeapi::ControlSize to_cpp_control_size(native_control_size_t value);
inline native_system_font_info_t to_c_system_font_info(const nativeapi::SystemFontInfo& value);
inline nativeapi::SystemFontInfo to_cpp_system_font_info(const native_system_font_info_t& value);
inline native_control_sizing_metrics_t to_c_control_sizing_metrics(const nativeapi::ControlSizingMetrics& value);
inline nativeapi::ControlSizingMetrics to_cpp_control_sizing_metrics(const native_control_sizing_metrics_t& value);
inline native_system_typography_snapshot_t to_c_system_typography_snapshot(const nativeapi::SystemTypographySnapshot& value);
inline nativeapi::SystemTypographySnapshot to_cpp_system_typography_snapshot(const native_system_typography_snapshot_t& value);

inline native_control_size_t to_c_control_size(nativeapi::ControlSize value) {
  switch (value) {
    case nativeapi::ControlSize::Regular:
      return NATIVE_CONTROL_SIZE_REGULAR;
    case nativeapi::ControlSize::Mini:
      return NATIVE_CONTROL_SIZE_MINI;
    case nativeapi::ControlSize::Small:
      return NATIVE_CONTROL_SIZE_SMALL;
    case nativeapi::ControlSize::Large:
      return NATIVE_CONTROL_SIZE_LARGE;
    case nativeapi::ControlSize::ExtraLarge:
      return NATIVE_CONTROL_SIZE_EXTRA_LARGE;
    default:
      return NATIVE_CONTROL_SIZE_REGULAR;
  }
}

inline nativeapi::ControlSize to_cpp_control_size(native_control_size_t value) {
  switch (value) {
    case NATIVE_CONTROL_SIZE_REGULAR:
      return nativeapi::ControlSize::Regular;
    case NATIVE_CONTROL_SIZE_MINI:
      return nativeapi::ControlSize::Mini;
    case NATIVE_CONTROL_SIZE_SMALL:
      return nativeapi::ControlSize::Small;
    case NATIVE_CONTROL_SIZE_LARGE:
      return nativeapi::ControlSize::Large;
    case NATIVE_CONTROL_SIZE_EXTRA_LARGE:
      return nativeapi::ControlSize::ExtraLarge;
    default:
      return static_cast<nativeapi::ControlSize>(value);
  }
}

inline native_control_size_list_t to_c_ControlSize_list(const std::vector<nativeapi::ControlSize>& value) {
  native_control_size_list_t result{};
  if (!value.empty()) {
    result.values = static_cast<native_control_size_t*>(std::calloc(value.size(), sizeof(native_control_size_t)));
    if (!result.values) return result;
    result.count = static_cast<long>(value.size());
    for (size_t i = 0; i < value.size(); ++i) result.values[i] = to_c_control_size(value[i]);
  }
  return result;
}
inline native_system_font_info_t to_c_system_font_info(const nativeapi::SystemFontInfo& value) {
  native_system_font_info_t result = {};
  result.family_name = to_c_str(value.family_name);
  result.size = value.size;
  result.weight = value.weight;
  result.italic = value.italic;
  return result;
}

inline bool try_to_cpp_system_font_info(const native_system_font_info_t& value, nativeapi::SystemFontInfo& result) {
  result = {};
  result.family_name = value.family_name ? value.family_name : "";
  result.size = value.size;
  result.weight = value.weight;
  result.italic = value.italic;
  return true;
}

inline nativeapi::SystemFontInfo to_cpp_system_font_info(const native_system_font_info_t& value) {
  nativeapi::SystemFontInfo result = {};
  (void)try_to_cpp_system_font_info(value, result);
  return result;
}

inline native_control_sizing_metrics_t to_c_control_sizing_metrics(const nativeapi::ControlSizingMetrics& value) {
  native_control_sizing_metrics_t result = {};
  result.control_size = to_c_control_size(value.control_size);
  result.is_native_tier = value.is_native_tier;
  result.font_size = value.font_size;
  result.standard_height = value.standard_height;
  result.min_height = value.min_height;
  return result;
}

inline bool try_to_cpp_control_sizing_metrics(const native_control_sizing_metrics_t& value, nativeapi::ControlSizingMetrics& result) {
  result = {};
  result.control_size = to_cpp_control_size(value.control_size);
  result.is_native_tier = value.is_native_tier;
  result.font_size = value.font_size;
  result.standard_height = value.standard_height;
  result.min_height = value.min_height;
  return true;
}

inline nativeapi::ControlSizingMetrics to_cpp_control_sizing_metrics(const native_control_sizing_metrics_t& value) {
  nativeapi::ControlSizingMetrics result = {};
  (void)try_to_cpp_control_sizing_metrics(value, result);
  return result;
}

inline native_system_typography_snapshot_t to_c_system_typography_snapshot(const nativeapi::SystemTypographySnapshot& value) {
  native_system_typography_snapshot_t result = {};
  result.valid = value.valid;
  result.body_font = to_c_system_font_info(value.body_font);
  result.label_font = to_c_system_font_info(value.label_font);
  result.monospace_font = to_c_system_font_info(value.monospace_font);
  result.text_scale_factor = value.text_scale_factor;
  result.display_scale_factor = value.display_scale_factor;
  return result;
}

inline bool try_to_cpp_system_typography_snapshot(const native_system_typography_snapshot_t& value, nativeapi::SystemTypographySnapshot& result) {
  result = {};
  result.valid = value.valid;
  if (!try_to_cpp_system_font_info(value.body_font, result.body_font)) return false;
  if (!try_to_cpp_system_font_info(value.label_font, result.label_font)) return false;
  if (!try_to_cpp_system_font_info(value.monospace_font, result.monospace_font)) return false;
  result.text_scale_factor = value.text_scale_factor;
  result.display_scale_factor = value.display_scale_factor;
  return true;
}

inline nativeapi::SystemTypographySnapshot to_cpp_system_typography_snapshot(const native_system_typography_snapshot_t& value) {
  nativeapi::SystemTypographySnapshot result = {};
  (void)try_to_cpp_system_typography_snapshot(value, result);
  return result;
}

#endif  // __cplusplus
