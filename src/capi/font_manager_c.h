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

typedef enum {
  NATIVE_FONT_MATCH_STATUS_UNAVAILABLE = 0,
  NATIVE_FONT_MATCH_STATUS_RESOLVED = 1,
} native_font_match_status_t;

typedef enum {
  NATIVE_FONT_FALLBACK_GRANULARITY_UNAVAILABLE = 0,
  NATIVE_FONT_FALLBACK_GRANULARITY_FAMILY = 1,
  NATIVE_FONT_FALLBACK_GRANULARITY_FACE = 2,
  NATIVE_FONT_FALLBACK_GRANULARITY_GLYPH_RUN = 3,
} native_font_fallback_granularity_t;

typedef enum {
  NATIVE_FONT_WEIGHT_MATCHING_MODE_UNAVAILABLE = 0,
  NATIVE_FONT_WEIGHT_MATCHING_MODE_DISCRETE_FACES = 1,
  NATIVE_FONT_WEIGHT_MATCHING_MODE_VARIABLE_AXIS = 2,
} native_font_weight_matching_mode_t;

typedef struct {
  char* name;
  char* display_name;
  bool is_monospace;
  bool is_available;
} native_font_family_info_t;

typedef struct {
  char* font_family;
  double font_size;
  int font_weight;
  bool italic;
  char* sample_text;
} native_font_match_options_t;

typedef struct {
  native_font_match_status_t status;
  bool is_available;
  char* backend;
  char* requested_family;
  char* resolved_family;
  char* resolved_face;
  char* postscript_name;
  double font_size;
  int requested_weight;
  int resolved_weight;
  bool requested_italic;
  bool resolved_italic;
  bool is_variable_font;
  bool is_synthetic_bold;
  bool is_synthetic_italic;
  bool is_family_fallback;
  bool is_weight_approximated;
  bool is_glyph_fallback;
  bool is_fallback;
  native_font_fallback_granularity_t fallback_granularity;
  native_string_list_t glyph_fallback_families;
} native_font_match_result_t;

typedef struct {
  bool is_available;
  char* family_name;
  char* face_name;
  char* postscript_name;
  int weight;
  bool italic;
  bool is_variable;
  int min_weight;
  int max_weight;
} native_font_face_info_t;

typedef struct {
  bool is_available;
  char* backend;
  char* requested_family;
  char* resolved_family;
  native_font_weight_matching_mode_t weight_matching_mode;
  bool is_variable_weight;
  int min_weight;
  int max_weight;
  bool supports_italic;
  native_font_fallback_granularity_t fallback_granularity;
  unsigned long face_count;
  native_string_list_t face_names;
} native_font_family_capabilities_t;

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

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_font_match_options_free(native_font_match_options_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_font_match_result_free(native_font_match_result_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_font_face_info_free(native_font_face_info_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_font_family_capabilities_free(native_font_family_capabilities_t* value);

FFI_PLUGIN_EXPORT
bool native_font_manager_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_font_manager_is_font_matching_supported(void);

FFI_PLUGIN_EXPORT
native_string_list_t native_font_manager_get_families(void);

FFI_PLUGIN_EXPORT
native_string_map_t native_font_manager_get_family_display_names(void);

FFI_PLUGIN_EXPORT
native_font_family_info_t native_font_manager_get_family_info(const char* family_name);

FFI_PLUGIN_EXPORT
bool native_font_manager_has_family(const char* family_name);

FFI_PLUGIN_EXPORT
native_font_match_result_t native_font_manager_resolve_font(native_font_match_options_t options);

FFI_PLUGIN_EXPORT
native_font_family_capabilities_t native_font_manager_get_family_capabilities(const char* family_name);

FFI_PLUGIN_EXPORT
native_font_face_info_t native_font_manager_get_family_face_at(const char* family_name, unsigned long index);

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

#include <cstdlib>
#include <stdexcept>
#include "../foundation/handle_table.h"
inline native_font_match_status_t to_c_font_match_status(nativeapi::FontMatchStatus value);
inline nativeapi::FontMatchStatus to_cpp_font_match_status(native_font_match_status_t value);
inline native_font_fallback_granularity_t to_c_font_fallback_granularity(nativeapi::FontFallbackGranularity value);
inline nativeapi::FontFallbackGranularity to_cpp_font_fallback_granularity(native_font_fallback_granularity_t value);
inline native_font_weight_matching_mode_t to_c_font_weight_matching_mode(nativeapi::FontWeightMatchingMode value);
inline nativeapi::FontWeightMatchingMode to_cpp_font_weight_matching_mode(native_font_weight_matching_mode_t value);
inline native_font_family_info_t to_c_font_family_info(const nativeapi::FontFamilyInfo& value);
inline nativeapi::FontFamilyInfo to_cpp_font_family_info(const native_font_family_info_t& value);
inline native_font_match_options_t to_c_font_match_options(const nativeapi::FontMatchOptions& value);
inline nativeapi::FontMatchOptions to_cpp_font_match_options(const native_font_match_options_t& value);
inline native_font_match_result_t to_c_font_match_result(const nativeapi::FontMatchResult& value);
inline nativeapi::FontMatchResult to_cpp_font_match_result(const native_font_match_result_t& value);
inline native_font_face_info_t to_c_font_face_info(const nativeapi::FontFaceInfo& value);
inline nativeapi::FontFaceInfo to_cpp_font_face_info(const native_font_face_info_t& value);
inline native_font_family_capabilities_t to_c_font_family_capabilities(const nativeapi::FontFamilyCapabilities& value);
inline nativeapi::FontFamilyCapabilities to_cpp_font_family_capabilities(const native_font_family_capabilities_t& value);

inline native_font_match_status_t to_c_font_match_status(nativeapi::FontMatchStatus value) {
  switch (value) {
    case nativeapi::FontMatchStatus::Unavailable:
      return NATIVE_FONT_MATCH_STATUS_UNAVAILABLE;
    case nativeapi::FontMatchStatus::Resolved:
      return NATIVE_FONT_MATCH_STATUS_RESOLVED;
    default:
      return NATIVE_FONT_MATCH_STATUS_UNAVAILABLE;
  }
}

inline nativeapi::FontMatchStatus to_cpp_font_match_status(native_font_match_status_t value) {
  switch (value) {
    case NATIVE_FONT_MATCH_STATUS_UNAVAILABLE:
      return nativeapi::FontMatchStatus::Unavailable;
    case NATIVE_FONT_MATCH_STATUS_RESOLVED:
      return nativeapi::FontMatchStatus::Resolved;
    default:
      return static_cast<nativeapi::FontMatchStatus>(value);
  }
}

inline native_font_fallback_granularity_t to_c_font_fallback_granularity(nativeapi::FontFallbackGranularity value) {
  switch (value) {
    case nativeapi::FontFallbackGranularity::Unavailable:
      return NATIVE_FONT_FALLBACK_GRANULARITY_UNAVAILABLE;
    case nativeapi::FontFallbackGranularity::Family:
      return NATIVE_FONT_FALLBACK_GRANULARITY_FAMILY;
    case nativeapi::FontFallbackGranularity::Face:
      return NATIVE_FONT_FALLBACK_GRANULARITY_FACE;
    case nativeapi::FontFallbackGranularity::GlyphRun:
      return NATIVE_FONT_FALLBACK_GRANULARITY_GLYPH_RUN;
    default:
      return NATIVE_FONT_FALLBACK_GRANULARITY_UNAVAILABLE;
  }
}

inline nativeapi::FontFallbackGranularity to_cpp_font_fallback_granularity(native_font_fallback_granularity_t value) {
  switch (value) {
    case NATIVE_FONT_FALLBACK_GRANULARITY_UNAVAILABLE:
      return nativeapi::FontFallbackGranularity::Unavailable;
    case NATIVE_FONT_FALLBACK_GRANULARITY_FAMILY:
      return nativeapi::FontFallbackGranularity::Family;
    case NATIVE_FONT_FALLBACK_GRANULARITY_FACE:
      return nativeapi::FontFallbackGranularity::Face;
    case NATIVE_FONT_FALLBACK_GRANULARITY_GLYPH_RUN:
      return nativeapi::FontFallbackGranularity::GlyphRun;
    default:
      return static_cast<nativeapi::FontFallbackGranularity>(value);
  }
}

inline native_font_weight_matching_mode_t to_c_font_weight_matching_mode(nativeapi::FontWeightMatchingMode value) {
  switch (value) {
    case nativeapi::FontWeightMatchingMode::Unavailable:
      return NATIVE_FONT_WEIGHT_MATCHING_MODE_UNAVAILABLE;
    case nativeapi::FontWeightMatchingMode::DiscreteFaces:
      return NATIVE_FONT_WEIGHT_MATCHING_MODE_DISCRETE_FACES;
    case nativeapi::FontWeightMatchingMode::VariableAxis:
      return NATIVE_FONT_WEIGHT_MATCHING_MODE_VARIABLE_AXIS;
    default:
      return NATIVE_FONT_WEIGHT_MATCHING_MODE_UNAVAILABLE;
  }
}

inline nativeapi::FontWeightMatchingMode to_cpp_font_weight_matching_mode(native_font_weight_matching_mode_t value) {
  switch (value) {
    case NATIVE_FONT_WEIGHT_MATCHING_MODE_UNAVAILABLE:
      return nativeapi::FontWeightMatchingMode::Unavailable;
    case NATIVE_FONT_WEIGHT_MATCHING_MODE_DISCRETE_FACES:
      return nativeapi::FontWeightMatchingMode::DiscreteFaces;
    case NATIVE_FONT_WEIGHT_MATCHING_MODE_VARIABLE_AXIS:
      return nativeapi::FontWeightMatchingMode::VariableAxis;
    default:
      return static_cast<nativeapi::FontWeightMatchingMode>(value);
  }
}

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

inline native_font_match_options_t to_c_font_match_options(const nativeapi::FontMatchOptions& value) {
  native_font_match_options_t result = {};
  result.font_family = to_c_str(value.font_family);
  result.font_size = value.font_size;
  result.font_weight = value.font_weight;
  result.italic = value.italic;
  result.sample_text = to_c_str(value.sample_text);
  return result;
}

inline bool try_to_cpp_font_match_options(const native_font_match_options_t& value, nativeapi::FontMatchOptions& result) {
  result = {};
  result.font_family = value.font_family ? value.font_family : "";
  result.font_size = value.font_size;
  result.font_weight = value.font_weight;
  result.italic = value.italic;
  result.sample_text = value.sample_text ? value.sample_text : "";
  return true;
}

inline nativeapi::FontMatchOptions to_cpp_font_match_options(const native_font_match_options_t& value) {
  nativeapi::FontMatchOptions result = {};
  (void)try_to_cpp_font_match_options(value, result);
  return result;
}

inline native_font_match_result_t to_c_font_match_result(const nativeapi::FontMatchResult& value) {
  native_font_match_result_t result = {};
  result.status = to_c_font_match_status(value.status);
  result.is_available = value.is_available;
  result.backend = to_c_str(value.backend);
  result.requested_family = to_c_str(value.requested_family);
  result.resolved_family = to_c_str(value.resolved_family);
  result.resolved_face = to_c_str(value.resolved_face);
  result.postscript_name = to_c_str(value.postscript_name);
  result.font_size = value.font_size;
  result.requested_weight = value.requested_weight;
  result.resolved_weight = value.resolved_weight;
  result.requested_italic = value.requested_italic;
  result.resolved_italic = value.resolved_italic;
  result.is_variable_font = value.is_variable_font;
  result.is_synthetic_bold = value.is_synthetic_bold;
  result.is_synthetic_italic = value.is_synthetic_italic;
  result.is_family_fallback = value.is_family_fallback;
  result.is_weight_approximated = value.is_weight_approximated;
  result.is_glyph_fallback = value.is_glyph_fallback;
  result.is_fallback = value.is_fallback;
  result.fallback_granularity = to_c_font_fallback_granularity(value.fallback_granularity);
  result.glyph_fallback_families = to_c_string_list(value.glyph_fallback_families);
  return result;
}

inline bool try_to_cpp_font_match_result(const native_font_match_result_t& value, nativeapi::FontMatchResult& result) {
  result = {};
  result.status = to_cpp_font_match_status(value.status);
  result.is_available = value.is_available;
  result.backend = value.backend ? value.backend : "";
  result.requested_family = value.requested_family ? value.requested_family : "";
  result.resolved_family = value.resolved_family ? value.resolved_family : "";
  result.resolved_face = value.resolved_face ? value.resolved_face : "";
  result.postscript_name = value.postscript_name ? value.postscript_name : "";
  result.font_size = value.font_size;
  result.requested_weight = value.requested_weight;
  result.resolved_weight = value.resolved_weight;
  result.requested_italic = value.requested_italic;
  result.resolved_italic = value.resolved_italic;
  result.is_variable_font = value.is_variable_font;
  result.is_synthetic_bold = value.is_synthetic_bold;
  result.is_synthetic_italic = value.is_synthetic_italic;
  result.is_family_fallback = value.is_family_fallback;
  result.is_weight_approximated = value.is_weight_approximated;
  result.is_glyph_fallback = value.is_glyph_fallback;
  result.is_fallback = value.is_fallback;
  result.fallback_granularity = to_cpp_font_fallback_granularity(value.fallback_granularity);
  if (value.glyph_fallback_families.count < 0 || (value.glyph_fallback_families.count && !value.glyph_fallback_families.items)) return false;
  for (long i = 0; i < value.glyph_fallback_families.count; ++i) {
    if (!value.glyph_fallback_families.items[i]) return false;
    result.glyph_fallback_families.emplace_back(value.glyph_fallback_families.items[i]);
  }
  return true;
}

inline nativeapi::FontMatchResult to_cpp_font_match_result(const native_font_match_result_t& value) {
  nativeapi::FontMatchResult result = {};
  (void)try_to_cpp_font_match_result(value, result);
  return result;
}

inline native_font_face_info_t to_c_font_face_info(const nativeapi::FontFaceInfo& value) {
  native_font_face_info_t result = {};
  result.is_available = value.is_available;
  result.family_name = to_c_str(value.family_name);
  result.face_name = to_c_str(value.face_name);
  result.postscript_name = to_c_str(value.postscript_name);
  result.weight = value.weight;
  result.italic = value.italic;
  result.is_variable = value.is_variable;
  result.min_weight = value.min_weight;
  result.max_weight = value.max_weight;
  return result;
}

inline bool try_to_cpp_font_face_info(const native_font_face_info_t& value, nativeapi::FontFaceInfo& result) {
  result = {};
  result.is_available = value.is_available;
  result.family_name = value.family_name ? value.family_name : "";
  result.face_name = value.face_name ? value.face_name : "";
  result.postscript_name = value.postscript_name ? value.postscript_name : "";
  result.weight = value.weight;
  result.italic = value.italic;
  result.is_variable = value.is_variable;
  result.min_weight = value.min_weight;
  result.max_weight = value.max_weight;
  return true;
}

inline nativeapi::FontFaceInfo to_cpp_font_face_info(const native_font_face_info_t& value) {
  nativeapi::FontFaceInfo result = {};
  (void)try_to_cpp_font_face_info(value, result);
  return result;
}

inline native_font_family_capabilities_t to_c_font_family_capabilities(const nativeapi::FontFamilyCapabilities& value) {
  native_font_family_capabilities_t result = {};
  result.is_available = value.is_available;
  result.backend = to_c_str(value.backend);
  result.requested_family = to_c_str(value.requested_family);
  result.resolved_family = to_c_str(value.resolved_family);
  result.weight_matching_mode = to_c_font_weight_matching_mode(value.weight_matching_mode);
  result.is_variable_weight = value.is_variable_weight;
  result.min_weight = value.min_weight;
  result.max_weight = value.max_weight;
  result.supports_italic = value.supports_italic;
  result.fallback_granularity = to_c_font_fallback_granularity(value.fallback_granularity);
  result.face_count = value.face_count;
  result.face_names = to_c_string_list(value.face_names);
  return result;
}

inline bool try_to_cpp_font_family_capabilities(const native_font_family_capabilities_t& value, nativeapi::FontFamilyCapabilities& result) {
  result = {};
  result.is_available = value.is_available;
  result.backend = value.backend ? value.backend : "";
  result.requested_family = value.requested_family ? value.requested_family : "";
  result.resolved_family = value.resolved_family ? value.resolved_family : "";
  result.weight_matching_mode = to_cpp_font_weight_matching_mode(value.weight_matching_mode);
  result.is_variable_weight = value.is_variable_weight;
  result.min_weight = value.min_weight;
  result.max_weight = value.max_weight;
  result.supports_italic = value.supports_italic;
  result.fallback_granularity = to_cpp_font_fallback_granularity(value.fallback_granularity);
  result.face_count = value.face_count;
  if (value.face_names.count < 0 || (value.face_names.count && !value.face_names.items)) return false;
  for (long i = 0; i < value.face_names.count; ++i) {
    if (!value.face_names.items[i]) return false;
    result.face_names.emplace_back(value.face_names.items[i]);
  }
  return true;
}

inline nativeapi::FontFamilyCapabilities to_cpp_font_family_capabilities(const native_font_family_capabilities_t& value) {
  nativeapi::FontFamilyCapabilities result = {};
  (void)try_to_cpp_font_family_capabilities(value, result);
  return result;
}

#endif  // __cplusplus
