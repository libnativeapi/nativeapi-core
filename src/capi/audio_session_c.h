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
  NATIVE_AUDIO_SESSION_CATEGORY_AMBIENT = 0,
  NATIVE_AUDIO_SESSION_CATEGORY_PLAYBACK = 1,
  NATIVE_AUDIO_SESSION_CATEGORY_RECORD = 2,
  NATIVE_AUDIO_SESSION_CATEGORY_PLAY_AND_RECORD = 3,
  NATIVE_AUDIO_SESSION_CATEGORY_VOICE_PROMPT = 4,
} native_audio_session_category_t;

typedef enum {
  NATIVE_AUDIO_ROUTE_UNKNOWN = 0,
  NATIVE_AUDIO_ROUTE_BUILT_IN_EARPIECE = 1,
  NATIVE_AUDIO_ROUTE_BUILT_IN_SPEAKER = 2,
  NATIVE_AUDIO_ROUTE_WIRED_HEADSET = 3,
  NATIVE_AUDIO_ROUTE_BLUETOOTH = 4,
  NATIVE_AUDIO_ROUTE_USB = 5,
  NATIVE_AUDIO_ROUTE_EXTERNAL = 6,
} native_audio_route_t;

typedef enum {
  NATIVE_AUDIO_INTERRUPTION_TYPE_ENDED = 0,
  NATIVE_AUDIO_INTERRUPTION_TYPE_BEGAN = 1,
} native_audio_interruption_type_t;

typedef enum {
  NATIVE_AUDIO_ROUTE_CHANGE_REASON_UNKNOWN = 0,
  NATIVE_AUDIO_ROUTE_CHANGE_REASON_NEW_DEVICE_AVAILABLE = 1,
  NATIVE_AUDIO_ROUTE_CHANGE_REASON_OLD_DEVICE_UNAVAILABLE = 2,
  NATIVE_AUDIO_ROUTE_CHANGE_REASON_CATEGORY_CHANGE = 3,
  NATIVE_AUDIO_ROUTE_CHANGE_REASON_OVERRIDE = 4,
} native_audio_route_change_reason_t;

/// Which concrete AudioSessionEvent arrived.
typedef enum {
  NATIVE_AUDIO_SESSION_EVENT_TYPE_INTERRUPTED = 0,
  NATIVE_AUDIO_SESSION_EVENT_TYPE_ROUTE_CHANGED = 1,
} native_audio_session_event_type_t;

/// One AudioSessionEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_audio_session_event_type_t type;
  union {
    struct {
      native_audio_interruption_type_t interruption_type;
      bool should_resume;
    } interrupted;
    struct {
      native_audio_route_change_reason_t reason;
      native_audio_route_t current_route;
    } route_changed;
  } data;
} native_audio_session_event_t;

typedef void (*native_audio_session_event_callback_t)(const native_audio_session_event_t* event, void* user_data);
typedef void (*native_audio_session_event_callback_t_async)(const native_audio_session_event_t* event, native_event_delivery_t delivery, void* user_data);

FFI_PLUGIN_EXPORT
bool native_audio_session_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_audio_session_configure(native_audio_session_category_t category, bool duck_others);

FFI_PLUGIN_EXPORT
native_audio_session_category_t native_audio_session_get_category(void);

FFI_PLUGIN_EXPORT
bool native_audio_session_set_active(bool is_active);

FFI_PLUGIN_EXPORT
bool native_audio_session_is_active(void);

FFI_PLUGIN_EXPORT
bool native_audio_session_set_speakerphone_on(bool is_speakerphone_on);

FFI_PLUGIN_EXPORT
bool native_audio_session_is_speakerphone_on(void);

FFI_PLUGIN_EXPORT
native_audio_route_t native_audio_session_get_current_route(void);

/// Registers @p callback for every AudioSessionEvent this AudioSession emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_audio_session_add_listener(native_audio_session_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_audio_session_add_listener_async(native_audio_session_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_audio_session_remove_listener(native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class AudioSessionEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_audio_session_event(const nativeapi::AudioSessionEvent& event, native_audio_session_event_t* out);
/// Releases everything to_c_audio_session_event() allocated.
void free_c_audio_session_event(native_audio_session_event_t* value);

#endif

#ifdef __cplusplus
#include "../audio_session.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_audio_session_category_t to_c_audio_session_category(nativeapi::AudioSessionCategory value);
inline nativeapi::AudioSessionCategory to_cpp_audio_session_category(native_audio_session_category_t value);
inline native_audio_route_t to_c_audio_route(nativeapi::AudioRoute value);
inline nativeapi::AudioRoute to_cpp_audio_route(native_audio_route_t value);
inline native_audio_interruption_type_t to_c_audio_interruption_type(nativeapi::AudioInterruptionType value);
inline nativeapi::AudioInterruptionType to_cpp_audio_interruption_type(native_audio_interruption_type_t value);
inline native_audio_route_change_reason_t to_c_audio_route_change_reason(nativeapi::AudioRouteChangeReason value);
inline nativeapi::AudioRouteChangeReason to_cpp_audio_route_change_reason(native_audio_route_change_reason_t value);

inline native_audio_session_category_t to_c_audio_session_category(nativeapi::AudioSessionCategory value) {
  switch (value) {
    case nativeapi::AudioSessionCategory::Ambient:
      return NATIVE_AUDIO_SESSION_CATEGORY_AMBIENT;
    case nativeapi::AudioSessionCategory::Playback:
      return NATIVE_AUDIO_SESSION_CATEGORY_PLAYBACK;
    case nativeapi::AudioSessionCategory::Record:
      return NATIVE_AUDIO_SESSION_CATEGORY_RECORD;
    case nativeapi::AudioSessionCategory::PlayAndRecord:
      return NATIVE_AUDIO_SESSION_CATEGORY_PLAY_AND_RECORD;
    case nativeapi::AudioSessionCategory::VoicePrompt:
      return NATIVE_AUDIO_SESSION_CATEGORY_VOICE_PROMPT;
    default:
      return NATIVE_AUDIO_SESSION_CATEGORY_AMBIENT;
  }
}

inline nativeapi::AudioSessionCategory to_cpp_audio_session_category(native_audio_session_category_t value) {
  switch (value) {
    case NATIVE_AUDIO_SESSION_CATEGORY_AMBIENT:
      return nativeapi::AudioSessionCategory::Ambient;
    case NATIVE_AUDIO_SESSION_CATEGORY_PLAYBACK:
      return nativeapi::AudioSessionCategory::Playback;
    case NATIVE_AUDIO_SESSION_CATEGORY_RECORD:
      return nativeapi::AudioSessionCategory::Record;
    case NATIVE_AUDIO_SESSION_CATEGORY_PLAY_AND_RECORD:
      return nativeapi::AudioSessionCategory::PlayAndRecord;
    case NATIVE_AUDIO_SESSION_CATEGORY_VOICE_PROMPT:
      return nativeapi::AudioSessionCategory::VoicePrompt;
    default:
      return static_cast<nativeapi::AudioSessionCategory>(value);
  }
}

inline native_audio_route_t to_c_audio_route(nativeapi::AudioRoute value) {
  switch (value) {
    case nativeapi::AudioRoute::Unknown:
      return NATIVE_AUDIO_ROUTE_UNKNOWN;
    case nativeapi::AudioRoute::BuiltInEarpiece:
      return NATIVE_AUDIO_ROUTE_BUILT_IN_EARPIECE;
    case nativeapi::AudioRoute::BuiltInSpeaker:
      return NATIVE_AUDIO_ROUTE_BUILT_IN_SPEAKER;
    case nativeapi::AudioRoute::WiredHeadset:
      return NATIVE_AUDIO_ROUTE_WIRED_HEADSET;
    case nativeapi::AudioRoute::Bluetooth:
      return NATIVE_AUDIO_ROUTE_BLUETOOTH;
    case nativeapi::AudioRoute::Usb:
      return NATIVE_AUDIO_ROUTE_USB;
    case nativeapi::AudioRoute::External:
      return NATIVE_AUDIO_ROUTE_EXTERNAL;
    default:
      return NATIVE_AUDIO_ROUTE_UNKNOWN;
  }
}

inline nativeapi::AudioRoute to_cpp_audio_route(native_audio_route_t value) {
  switch (value) {
    case NATIVE_AUDIO_ROUTE_UNKNOWN:
      return nativeapi::AudioRoute::Unknown;
    case NATIVE_AUDIO_ROUTE_BUILT_IN_EARPIECE:
      return nativeapi::AudioRoute::BuiltInEarpiece;
    case NATIVE_AUDIO_ROUTE_BUILT_IN_SPEAKER:
      return nativeapi::AudioRoute::BuiltInSpeaker;
    case NATIVE_AUDIO_ROUTE_WIRED_HEADSET:
      return nativeapi::AudioRoute::WiredHeadset;
    case NATIVE_AUDIO_ROUTE_BLUETOOTH:
      return nativeapi::AudioRoute::Bluetooth;
    case NATIVE_AUDIO_ROUTE_USB:
      return nativeapi::AudioRoute::Usb;
    case NATIVE_AUDIO_ROUTE_EXTERNAL:
      return nativeapi::AudioRoute::External;
    default:
      return static_cast<nativeapi::AudioRoute>(value);
  }
}

inline native_audio_interruption_type_t to_c_audio_interruption_type(nativeapi::AudioInterruptionType value) {
  switch (value) {
    case nativeapi::AudioInterruptionType::Ended:
      return NATIVE_AUDIO_INTERRUPTION_TYPE_ENDED;
    case nativeapi::AudioInterruptionType::Began:
      return NATIVE_AUDIO_INTERRUPTION_TYPE_BEGAN;
    default:
      return NATIVE_AUDIO_INTERRUPTION_TYPE_ENDED;
  }
}

inline nativeapi::AudioInterruptionType to_cpp_audio_interruption_type(native_audio_interruption_type_t value) {
  switch (value) {
    case NATIVE_AUDIO_INTERRUPTION_TYPE_ENDED:
      return nativeapi::AudioInterruptionType::Ended;
    case NATIVE_AUDIO_INTERRUPTION_TYPE_BEGAN:
      return nativeapi::AudioInterruptionType::Began;
    default:
      return static_cast<nativeapi::AudioInterruptionType>(value);
  }
}

inline native_audio_route_change_reason_t to_c_audio_route_change_reason(nativeapi::AudioRouteChangeReason value) {
  switch (value) {
    case nativeapi::AudioRouteChangeReason::Unknown:
      return NATIVE_AUDIO_ROUTE_CHANGE_REASON_UNKNOWN;
    case nativeapi::AudioRouteChangeReason::NewDeviceAvailable:
      return NATIVE_AUDIO_ROUTE_CHANGE_REASON_NEW_DEVICE_AVAILABLE;
    case nativeapi::AudioRouteChangeReason::OldDeviceUnavailable:
      return NATIVE_AUDIO_ROUTE_CHANGE_REASON_OLD_DEVICE_UNAVAILABLE;
    case nativeapi::AudioRouteChangeReason::CategoryChange:
      return NATIVE_AUDIO_ROUTE_CHANGE_REASON_CATEGORY_CHANGE;
    case nativeapi::AudioRouteChangeReason::Override:
      return NATIVE_AUDIO_ROUTE_CHANGE_REASON_OVERRIDE;
    default:
      return NATIVE_AUDIO_ROUTE_CHANGE_REASON_UNKNOWN;
  }
}

inline nativeapi::AudioRouteChangeReason to_cpp_audio_route_change_reason(native_audio_route_change_reason_t value) {
  switch (value) {
    case NATIVE_AUDIO_ROUTE_CHANGE_REASON_UNKNOWN:
      return nativeapi::AudioRouteChangeReason::Unknown;
    case NATIVE_AUDIO_ROUTE_CHANGE_REASON_NEW_DEVICE_AVAILABLE:
      return nativeapi::AudioRouteChangeReason::NewDeviceAvailable;
    case NATIVE_AUDIO_ROUTE_CHANGE_REASON_OLD_DEVICE_UNAVAILABLE:
      return nativeapi::AudioRouteChangeReason::OldDeviceUnavailable;
    case NATIVE_AUDIO_ROUTE_CHANGE_REASON_CATEGORY_CHANGE:
      return nativeapi::AudioRouteChangeReason::CategoryChange;
    case NATIVE_AUDIO_ROUTE_CHANGE_REASON_OVERRIDE:
      return nativeapi::AudioRouteChangeReason::Override;
    default:
      return static_cast<nativeapi::AudioRouteChangeReason>(value);
  }
}

#endif  // __cplusplus
