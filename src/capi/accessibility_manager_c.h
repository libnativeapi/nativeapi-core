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
  NATIVE_ACCESSIBILITY_PREFERENCE_STATE_UNAVAILABLE = 0,
  NATIVE_ACCESSIBILITY_PREFERENCE_STATE_DISABLED = 1,
  NATIVE_ACCESSIBILITY_PREFERENCE_STATE_ENABLED = 2,
} native_accessibility_preference_state_t;

typedef enum {
  NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_NORMAL = 0,
  NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_HIGH = 1,
} native_accessibility_announcement_priority_t;

typedef struct {
  native_accessibility_preference_state_t increase_contrast;
  native_accessibility_preference_state_t reduce_transparency;
  native_accessibility_preference_state_t reduce_motion;
  bool has_text_scale;
  double text_scale;
} native_accessibility_display_preferences_t;

/// Which concrete AccessibilityEvent arrived.
typedef enum {
  NATIVE_ACCESSIBILITY_EVENT_TYPE_DISPLAY_PREFERENCES_CHANGED = 0,
} native_accessibility_event_type_t;

/// One AccessibilityEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_accessibility_event_type_t type;
  union {
    struct {
      native_accessibility_display_preferences_t preferences;
    } display_preferences_changed;
  } data;
} native_accessibility_event_t;

typedef void (*native_accessibility_event_callback_t)(const native_accessibility_event_t* event, void* user_data);
typedef void (*native_accessibility_event_callback_t_async)(const native_accessibility_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_accessibility_display_preferences_free(native_accessibility_display_preferences_t* value);

FFI_PLUGIN_EXPORT
void native_accessibility_manager_enable(void);

FFI_PLUGIN_EXPORT
bool native_accessibility_manager_is_enabled(void);

FFI_PLUGIN_EXPORT
bool native_accessibility_manager_open_permission_settings(void);

FFI_PLUGIN_EXPORT
bool native_accessibility_manager_is_display_preferences_supported(void);

FFI_PLUGIN_EXPORT
native_accessibility_display_preferences_t native_accessibility_manager_get_display_preferences(void);

FFI_PLUGIN_EXPORT
bool native_accessibility_manager_is_announcement_supported(void);

FFI_PLUGIN_EXPORT
bool native_accessibility_manager_announce(const char* message, native_accessibility_announcement_priority_t priority);

/// Registers @p callback for every AccessibilityEvent this AccessibilityManager emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_accessibility_manager_add_listener(native_accessibility_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_accessibility_manager_add_listener_async(native_accessibility_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_accessibility_manager_remove_listener(native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class AccessibilityEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_accessibility_event(const nativeapi::AccessibilityEvent& event, native_accessibility_event_t* out);
/// Releases everything to_c_accessibility_event() allocated.
void free_c_accessibility_event(native_accessibility_event_t* value);

#endif

#ifdef __cplusplus
#include "../accessibility_manager.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_accessibility_preference_state_t to_c_accessibility_preference_state(nativeapi::AccessibilityPreferenceState value);
inline nativeapi::AccessibilityPreferenceState to_cpp_accessibility_preference_state(native_accessibility_preference_state_t value);
inline native_accessibility_announcement_priority_t to_c_accessibility_announcement_priority(nativeapi::AccessibilityAnnouncementPriority value);
inline nativeapi::AccessibilityAnnouncementPriority to_cpp_accessibility_announcement_priority(native_accessibility_announcement_priority_t value);
inline native_accessibility_display_preferences_t to_c_accessibility_display_preferences(const nativeapi::AccessibilityDisplayPreferences& value);
inline nativeapi::AccessibilityDisplayPreferences to_cpp_accessibility_display_preferences(const native_accessibility_display_preferences_t& value);

inline native_accessibility_preference_state_t to_c_accessibility_preference_state(nativeapi::AccessibilityPreferenceState value) {
  switch (value) {
    case nativeapi::AccessibilityPreferenceState::Unavailable:
      return NATIVE_ACCESSIBILITY_PREFERENCE_STATE_UNAVAILABLE;
    case nativeapi::AccessibilityPreferenceState::Disabled:
      return NATIVE_ACCESSIBILITY_PREFERENCE_STATE_DISABLED;
    case nativeapi::AccessibilityPreferenceState::Enabled:
      return NATIVE_ACCESSIBILITY_PREFERENCE_STATE_ENABLED;
    default:
      return NATIVE_ACCESSIBILITY_PREFERENCE_STATE_UNAVAILABLE;
  }
}

inline nativeapi::AccessibilityPreferenceState to_cpp_accessibility_preference_state(native_accessibility_preference_state_t value) {
  switch (value) {
    case NATIVE_ACCESSIBILITY_PREFERENCE_STATE_UNAVAILABLE:
      return nativeapi::AccessibilityPreferenceState::Unavailable;
    case NATIVE_ACCESSIBILITY_PREFERENCE_STATE_DISABLED:
      return nativeapi::AccessibilityPreferenceState::Disabled;
    case NATIVE_ACCESSIBILITY_PREFERENCE_STATE_ENABLED:
      return nativeapi::AccessibilityPreferenceState::Enabled;
    default:
      return static_cast<nativeapi::AccessibilityPreferenceState>(value);
  }
}

inline native_accessibility_announcement_priority_t to_c_accessibility_announcement_priority(nativeapi::AccessibilityAnnouncementPriority value) {
  switch (value) {
    case nativeapi::AccessibilityAnnouncementPriority::Normal:
      return NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_NORMAL;
    case nativeapi::AccessibilityAnnouncementPriority::High:
      return NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_HIGH;
    default:
      return NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_NORMAL;
  }
}

inline nativeapi::AccessibilityAnnouncementPriority to_cpp_accessibility_announcement_priority(native_accessibility_announcement_priority_t value) {
  switch (value) {
    case NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_NORMAL:
      return nativeapi::AccessibilityAnnouncementPriority::Normal;
    case NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_HIGH:
      return nativeapi::AccessibilityAnnouncementPriority::High;
    default:
      return static_cast<nativeapi::AccessibilityAnnouncementPriority>(value);
  }
}

inline native_accessibility_display_preferences_t to_c_accessibility_display_preferences(const nativeapi::AccessibilityDisplayPreferences& value) {
  native_accessibility_display_preferences_t result = {};
  result.increase_contrast = to_c_accessibility_preference_state(value.increase_contrast);
  result.reduce_transparency = to_c_accessibility_preference_state(value.reduce_transparency);
  result.reduce_motion = to_c_accessibility_preference_state(value.reduce_motion);
  result.has_text_scale = value.has_text_scale;
  result.text_scale = value.text_scale;
  return result;
}

inline bool try_to_cpp_accessibility_display_preferences(const native_accessibility_display_preferences_t& value, nativeapi::AccessibilityDisplayPreferences& result) {
  result = {};
  result.increase_contrast = to_cpp_accessibility_preference_state(value.increase_contrast);
  result.reduce_transparency = to_cpp_accessibility_preference_state(value.reduce_transparency);
  result.reduce_motion = to_cpp_accessibility_preference_state(value.reduce_motion);
  result.has_text_scale = value.has_text_scale;
  result.text_scale = value.text_scale;
  return true;
}

inline nativeapi::AccessibilityDisplayPreferences to_cpp_accessibility_display_preferences(const native_accessibility_display_preferences_t& value) {
  nativeapi::AccessibilityDisplayPreferences result = {};
  (void)try_to_cpp_accessibility_display_preferences(value, result);
  return result;
}

#endif  // __cplusplus
