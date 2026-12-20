// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
#include "string_utils_c.h"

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
  char* name;
  char* display_name;
  bool is_monospace;
  bool is_available;
} native_font_family_info_t;

/// Which concrete FontManagerEvent arrived.
typedef enum {
  NATIVE_FONT_MANAGER_EVENT_TYPE_FONT_LIST_CHANGED = 0,
} native_font_manager_event_type_t;

/// One FontManagerEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_font_manager_event_type_t type;
  union {
    struct {
      native_string_list_t added_families;
      native_string_list_t removed_families;
    } font_list_changed;
  } data;
} native_font_manager_event_t;

typedef void (*native_font_manager_event_callback_t)(const native_font_manager_event_t* event, void* user_data);
typedef void (*native_font_manager_event_callback_t_async)(const native_font_manager_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_font_family_info_free(native_font_family_info_t* value);

FFI_PLUGIN_EXPORT
bool native_font_manager_is_supported(void);

FFI_PLUGIN_EXPORT
native_string_list_t native_font_manager_get_families(void);

FFI_PLUGIN_EXPORT
native_string_map_t native_font_manager_get_family_display_names(void);

FFI_PLUGIN_EXPORT
native_font_family_info_t native_font_manager_get_family_info(const char* family_name);

FFI_PLUGIN_EXPORT
bool native_font_manager_has_family(const char* family_name);

FFI_PLUGIN_EXPORT
bool native_font_manager_refresh(void);

/// Registers @p callback for every FontManagerEvent this FontManager emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_font_manager_add_listener(native_font_manager_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_font_manager_add_listener_async(native_font_manager_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_font_manager_remove_listener(native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class FontManagerEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_font_manager_event(const nativeapi::FontManagerEvent& event, native_font_manager_event_t* out);
/// Releases everything to_c_font_manager_event() allocated.
void free_c_font_manager_event(native_font_manager_event_t* value);

#endif

#ifdef __cplusplus
#include "../font_manager.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_font_family_info_t to_c_font_family_info(const nativeapi::FontFamilyInfo& value);
inline nativeapi::FontFamilyInfo to_cpp_font_family_info(const native_font_family_info_t& value);

inline native_font_family_info_t to_c_font_family_info(const nativeapi::FontFamilyInfo& value) {
  native_font_family_info_t result = {};
  result.name = to_c_str(value.name);
  result.display_name = to_c_str(value.display_name);
  result.is_monospace = value.is_monospace;
  result.is_available = value.is_available;
  return result;
}

inline bool try_to_cpp_font_family_info(const native_font_family_info_t& value, nativeapi::FontFamilyInfo& result) {
  result = {};
  result.name = value.name ? value.name : "";
  result.display_name = value.display_name ? value.display_name : "";
  result.is_monospace = value.is_monospace;
  result.is_available = value.is_available;
  return true;
}

inline nativeapi::FontFamilyInfo to_cpp_font_family_info(const native_font_family_info_t& value) {
  nativeapi::FontFamilyInfo result = {};
  (void)try_to_cpp_font_family_info(value, result);
  return result;
}

#endif  // __cplusplus
