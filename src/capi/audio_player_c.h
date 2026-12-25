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
  NATIVE_AUDIO_PLAYER_STATE_IDLE = 0,
  NATIVE_AUDIO_PLAYER_STATE_LOADING = 1,
  NATIVE_AUDIO_PLAYER_STATE_READY = 2,
  NATIVE_AUDIO_PLAYER_STATE_PLAYING = 3,
  NATIVE_AUDIO_PLAYER_STATE_PAUSED = 4,
  NATIVE_AUDIO_PLAYER_STATE_COMPLETED = 5,
  NATIVE_AUDIO_PLAYER_STATE_ERROR = 6,
} native_audio_player_state_t;

/// Opaque AudioPlayer handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_AUDIO_PLAYER rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_audio_player_t;

/// Never refers to a live AudioPlayer.
#define NATIVE_INVALID_AUDIO_PLAYER ((native_audio_player_t)0)

/// Which concrete AudioPlayerEvent arrived.
typedef enum {
  NATIVE_AUDIO_PLAYER_EVENT_TYPE_STATE_CHANGED = 0,
  NATIVE_AUDIO_PLAYER_EVENT_TYPE_COMPLETED = 1,
  NATIVE_AUDIO_PLAYER_EVENT_TYPE_FAILED = 2,
} native_audio_player_event_type_t;

/// One AudioPlayerEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_audio_player_event_type_t type;
  union {
    struct {
      native_audio_player_state_t state;
    } state_changed;
    struct {
      char* message;
    } failed;
  } data;
} native_audio_player_event_t;

typedef void (*native_audio_player_event_callback_t)(const native_audio_player_event_t* event, void* user_data);
typedef void (*native_audio_player_event_callback_t_async)(const native_audio_player_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Creates a AudioPlayer instance; release it with native_audio_player_free().
FFI_PLUGIN_EXPORT
native_audio_player_t native_audio_player_create(void);

FFI_PLUGIN_EXPORT
bool native_audio_player_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_audio_player_set_source_file(native_audio_player_t audio_player, const char* file_path);

FFI_PLUGIN_EXPORT
bool native_audio_player_set_source_url(native_audio_player_t audio_player, const char* url);

FFI_PLUGIN_EXPORT
bool native_audio_player_play(native_audio_player_t audio_player);

FFI_PLUGIN_EXPORT
bool native_audio_player_pause(native_audio_player_t audio_player);

FFI_PLUGIN_EXPORT
bool native_audio_player_stop(native_audio_player_t audio_player);

FFI_PLUGIN_EXPORT
bool native_audio_player_seek(native_audio_player_t audio_player, double position_seconds);

FFI_PLUGIN_EXPORT
void native_audio_player_set_volume(native_audio_player_t audio_player, double volume);

FFI_PLUGIN_EXPORT
double native_audio_player_get_volume(native_audio_player_t audio_player);

FFI_PLUGIN_EXPORT
bool native_audio_player_set_playback_rate(native_audio_player_t audio_player, double rate);

FFI_PLUGIN_EXPORT
double native_audio_player_get_playback_rate(native_audio_player_t audio_player);

FFI_PLUGIN_EXPORT
void native_audio_player_set_looping(native_audio_player_t audio_player, bool is_looping);

FFI_PLUGIN_EXPORT
bool native_audio_player_is_looping(native_audio_player_t audio_player);

FFI_PLUGIN_EXPORT
double native_audio_player_get_duration(native_audio_player_t audio_player);

FFI_PLUGIN_EXPORT
double native_audio_player_get_position(native_audio_player_t audio_player);

FFI_PLUGIN_EXPORT
native_audio_player_state_t native_audio_player_get_state(native_audio_player_t audio_player);

FFI_PLUGIN_EXPORT
bool native_audio_player_is_playing(native_audio_player_t audio_player);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_audio_player_free(native_audio_player_t audio_player);

/// Registers @p callback for every AudioPlayerEvent this AudioPlayer emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_audio_player_add_listener(native_audio_player_t audio_player, native_audio_player_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_audio_player_add_listener_async(native_audio_player_t audio_player, native_audio_player_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_audio_player_remove_listener(native_audio_player_t audio_player, native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class AudioPlayerEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_audio_player_event(const nativeapi::AudioPlayerEvent& event, native_audio_player_event_t* out);
/// Releases everything to_c_audio_player_event() allocated.
void free_c_audio_player_event(native_audio_player_event_t* value);

#endif

#ifdef __cplusplus
#include "../audio_player.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_audio_player_state_t to_c_audio_player_state(nativeapi::AudioPlayerState value);
inline nativeapi::AudioPlayerState to_cpp_audio_player_state(native_audio_player_state_t value);

inline native_audio_player_state_t to_c_audio_player_state(nativeapi::AudioPlayerState value) {
  switch (value) {
    case nativeapi::AudioPlayerState::Idle:
      return NATIVE_AUDIO_PLAYER_STATE_IDLE;
    case nativeapi::AudioPlayerState::Loading:
      return NATIVE_AUDIO_PLAYER_STATE_LOADING;
    case nativeapi::AudioPlayerState::Ready:
      return NATIVE_AUDIO_PLAYER_STATE_READY;
    case nativeapi::AudioPlayerState::Playing:
      return NATIVE_AUDIO_PLAYER_STATE_PLAYING;
    case nativeapi::AudioPlayerState::Paused:
      return NATIVE_AUDIO_PLAYER_STATE_PAUSED;
    case nativeapi::AudioPlayerState::Completed:
      return NATIVE_AUDIO_PLAYER_STATE_COMPLETED;
    case nativeapi::AudioPlayerState::Error:
      return NATIVE_AUDIO_PLAYER_STATE_ERROR;
    default:
      return NATIVE_AUDIO_PLAYER_STATE_IDLE;
  }
}

inline nativeapi::AudioPlayerState to_cpp_audio_player_state(native_audio_player_state_t value) {
  switch (value) {
    case NATIVE_AUDIO_PLAYER_STATE_IDLE:
      return nativeapi::AudioPlayerState::Idle;
    case NATIVE_AUDIO_PLAYER_STATE_LOADING:
      return nativeapi::AudioPlayerState::Loading;
    case NATIVE_AUDIO_PLAYER_STATE_READY:
      return nativeapi::AudioPlayerState::Ready;
    case NATIVE_AUDIO_PLAYER_STATE_PLAYING:
      return nativeapi::AudioPlayerState::Playing;
    case NATIVE_AUDIO_PLAYER_STATE_PAUSED:
      return nativeapi::AudioPlayerState::Paused;
    case NATIVE_AUDIO_PLAYER_STATE_COMPLETED:
      return nativeapi::AudioPlayerState::Completed;
    case NATIVE_AUDIO_PLAYER_STATE_ERROR:
      return nativeapi::AudioPlayerState::Error;
    default:
      return static_cast<nativeapi::AudioPlayerState>(value);
  }
}

#endif  // __cplusplus
