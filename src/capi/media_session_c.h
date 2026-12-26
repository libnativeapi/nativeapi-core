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

typedef enum {
  NATIVE_MEDIA_PLAYBACK_STATE_NONE = 0,
  NATIVE_MEDIA_PLAYBACK_STATE_STOPPED = 1,
  NATIVE_MEDIA_PLAYBACK_STATE_PAUSED = 2,
  NATIVE_MEDIA_PLAYBACK_STATE_PLAYING = 3,
  NATIVE_MEDIA_PLAYBACK_STATE_BUFFERING = 4,
} native_media_playback_state_t;

typedef enum {
  NATIVE_MEDIA_REMOTE_COMMAND_NONE = 0,
  NATIVE_MEDIA_REMOTE_COMMAND_PLAY = 1,
  NATIVE_MEDIA_REMOTE_COMMAND_PAUSE = 2,
  NATIVE_MEDIA_REMOTE_COMMAND_TOGGLE_PLAY_PAUSE = 3,
  NATIVE_MEDIA_REMOTE_COMMAND_STOP = 4,
  NATIVE_MEDIA_REMOTE_COMMAND_NEXT_TRACK = 5,
  NATIVE_MEDIA_REMOTE_COMMAND_PREVIOUS_TRACK = 6,
  NATIVE_MEDIA_REMOTE_COMMAND_SEEK_FORWARD = 7,
  NATIVE_MEDIA_REMOTE_COMMAND_SEEK_BACKWARD = 8,
  NATIVE_MEDIA_REMOTE_COMMAND_SEEK_TO = 9,
} native_media_remote_command_t;

typedef struct {
  char* title;
  char* artist;
  char* album;
  double duration_seconds;
  double elapsed_seconds;
  double playback_rate;
  native_image_t artwork;
} native_now_playing_metadata_t;

/// Which concrete MediaSessionEvent arrived.
typedef enum {
  NATIVE_MEDIA_SESSION_EVENT_TYPE_MEDIA_REMOTE_COMMAND = 0,
} native_media_session_event_type_t;

/// One MediaSessionEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_media_session_event_type_t type;
  union {
    struct {
      native_media_remote_command_t command;
      double seek_position_seconds;
    } media_remote_command;
  } data;
} native_media_session_event_t;

typedef void (*native_media_session_event_callback_t)(const native_media_session_event_t* event, void* user_data);
typedef void (*native_media_session_event_callback_t_async)(const native_media_session_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_now_playing_metadata_free(native_now_playing_metadata_t* value);

FFI_PLUGIN_EXPORT
bool native_media_session_is_supported(void);

FFI_PLUGIN_EXPORT
void native_media_session_set_metadata(native_now_playing_metadata_t metadata);

FFI_PLUGIN_EXPORT
void native_media_session_set_playback_state(native_media_playback_state_t state);

FFI_PLUGIN_EXPORT
native_media_playback_state_t native_media_session_get_playback_state(void);

FFI_PLUGIN_EXPORT
void native_media_session_set_command_enabled(native_media_remote_command_t command, bool is_enabled);

FFI_PLUGIN_EXPORT
bool native_media_session_is_command_enabled(native_media_remote_command_t command);

FFI_PLUGIN_EXPORT
bool native_media_session_set_active(bool is_active);

FFI_PLUGIN_EXPORT
bool native_media_session_is_active(void);

FFI_PLUGIN_EXPORT
void native_media_session_clear(void);

/// Registers @p callback for every MediaSessionEvent this MediaSession emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_media_session_add_listener(native_media_session_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_media_session_add_listener_async(native_media_session_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_media_session_remove_listener(native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class MediaSessionEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_media_session_event(const nativeapi::MediaSessionEvent& event, native_media_session_event_t* out);
/// Releases everything to_c_media_session_event() allocated.
void free_c_media_session_event(native_media_session_event_t* value);

#endif

#ifdef __cplusplus
#include "../media_session.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

#include <cstdlib>
#include <stdexcept>
#include "../foundation/handle_table.h"
inline native_media_playback_state_t to_c_media_playback_state(nativeapi::MediaPlaybackState value);
inline nativeapi::MediaPlaybackState to_cpp_media_playback_state(native_media_playback_state_t value);
inline native_media_remote_command_t to_c_media_remote_command(nativeapi::MediaRemoteCommand value);
inline nativeapi::MediaRemoteCommand to_cpp_media_remote_command(native_media_remote_command_t value);
inline native_now_playing_metadata_t to_c_now_playing_metadata(const nativeapi::NowPlayingMetadata& value);
inline nativeapi::NowPlayingMetadata to_cpp_now_playing_metadata(const native_now_playing_metadata_t& value);

inline native_media_playback_state_t to_c_media_playback_state(nativeapi::MediaPlaybackState value) {
  switch (value) {
    case nativeapi::MediaPlaybackState::None:
      return NATIVE_MEDIA_PLAYBACK_STATE_NONE;
    case nativeapi::MediaPlaybackState::Stopped:
      return NATIVE_MEDIA_PLAYBACK_STATE_STOPPED;
    case nativeapi::MediaPlaybackState::Paused:
      return NATIVE_MEDIA_PLAYBACK_STATE_PAUSED;
    case nativeapi::MediaPlaybackState::Playing:
      return NATIVE_MEDIA_PLAYBACK_STATE_PLAYING;
    case nativeapi::MediaPlaybackState::Buffering:
      return NATIVE_MEDIA_PLAYBACK_STATE_BUFFERING;
    default:
      return NATIVE_MEDIA_PLAYBACK_STATE_NONE;
  }
}

inline nativeapi::MediaPlaybackState to_cpp_media_playback_state(native_media_playback_state_t value) {
  switch (value) {
    case NATIVE_MEDIA_PLAYBACK_STATE_NONE:
      return nativeapi::MediaPlaybackState::None;
    case NATIVE_MEDIA_PLAYBACK_STATE_STOPPED:
      return nativeapi::MediaPlaybackState::Stopped;
    case NATIVE_MEDIA_PLAYBACK_STATE_PAUSED:
      return nativeapi::MediaPlaybackState::Paused;
    case NATIVE_MEDIA_PLAYBACK_STATE_PLAYING:
      return nativeapi::MediaPlaybackState::Playing;
    case NATIVE_MEDIA_PLAYBACK_STATE_BUFFERING:
      return nativeapi::MediaPlaybackState::Buffering;
    default:
      return static_cast<nativeapi::MediaPlaybackState>(value);
  }
}

inline native_media_remote_command_t to_c_media_remote_command(nativeapi::MediaRemoteCommand value) {
  switch (value) {
    case nativeapi::MediaRemoteCommand::None:
      return NATIVE_MEDIA_REMOTE_COMMAND_NONE;
    case nativeapi::MediaRemoteCommand::Play:
      return NATIVE_MEDIA_REMOTE_COMMAND_PLAY;
    case nativeapi::MediaRemoteCommand::Pause:
      return NATIVE_MEDIA_REMOTE_COMMAND_PAUSE;
    case nativeapi::MediaRemoteCommand::TogglePlayPause:
      return NATIVE_MEDIA_REMOTE_COMMAND_TOGGLE_PLAY_PAUSE;
    case nativeapi::MediaRemoteCommand::Stop:
      return NATIVE_MEDIA_REMOTE_COMMAND_STOP;
    case nativeapi::MediaRemoteCommand::NextTrack:
      return NATIVE_MEDIA_REMOTE_COMMAND_NEXT_TRACK;
    case nativeapi::MediaRemoteCommand::PreviousTrack:
      return NATIVE_MEDIA_REMOTE_COMMAND_PREVIOUS_TRACK;
    case nativeapi::MediaRemoteCommand::SeekForward:
      return NATIVE_MEDIA_REMOTE_COMMAND_SEEK_FORWARD;
    case nativeapi::MediaRemoteCommand::SeekBackward:
      return NATIVE_MEDIA_REMOTE_COMMAND_SEEK_BACKWARD;
    case nativeapi::MediaRemoteCommand::SeekTo:
      return NATIVE_MEDIA_REMOTE_COMMAND_SEEK_TO;
    default:
      return NATIVE_MEDIA_REMOTE_COMMAND_NONE;
  }
}

inline nativeapi::MediaRemoteCommand to_cpp_media_remote_command(native_media_remote_command_t value) {
  switch (value) {
    case NATIVE_MEDIA_REMOTE_COMMAND_NONE:
      return nativeapi::MediaRemoteCommand::None;
    case NATIVE_MEDIA_REMOTE_COMMAND_PLAY:
      return nativeapi::MediaRemoteCommand::Play;
    case NATIVE_MEDIA_REMOTE_COMMAND_PAUSE:
      return nativeapi::MediaRemoteCommand::Pause;
    case NATIVE_MEDIA_REMOTE_COMMAND_TOGGLE_PLAY_PAUSE:
      return nativeapi::MediaRemoteCommand::TogglePlayPause;
    case NATIVE_MEDIA_REMOTE_COMMAND_STOP:
      return nativeapi::MediaRemoteCommand::Stop;
    case NATIVE_MEDIA_REMOTE_COMMAND_NEXT_TRACK:
      return nativeapi::MediaRemoteCommand::NextTrack;
    case NATIVE_MEDIA_REMOTE_COMMAND_PREVIOUS_TRACK:
      return nativeapi::MediaRemoteCommand::PreviousTrack;
    case NATIVE_MEDIA_REMOTE_COMMAND_SEEK_FORWARD:
      return nativeapi::MediaRemoteCommand::SeekForward;
    case NATIVE_MEDIA_REMOTE_COMMAND_SEEK_BACKWARD:
      return nativeapi::MediaRemoteCommand::SeekBackward;
    case NATIVE_MEDIA_REMOTE_COMMAND_SEEK_TO:
      return nativeapi::MediaRemoteCommand::SeekTo;
    default:
      return static_cast<nativeapi::MediaRemoteCommand>(value);
  }
}

inline native_now_playing_metadata_t to_c_now_playing_metadata(const nativeapi::NowPlayingMetadata& value) {
  native_now_playing_metadata_t result = {};
  result.title = to_c_str(value.title);
  result.artist = to_c_str(value.artist);
  result.album = to_c_str(value.album);
  result.duration_seconds = value.duration_seconds;
  result.elapsed_seconds = value.elapsed_seconds;
  result.playback_rate = value.playback_rate;
  result.artwork = nativeapi::HandleTable::GetInstance().Insert(value.artwork);
  return result;
}

inline bool try_to_cpp_now_playing_metadata(const native_now_playing_metadata_t& value, nativeapi::NowPlayingMetadata& result) {
  result = {};
  result.title = value.title ? value.title : "";
  result.artist = value.artist ? value.artist : "";
  result.album = value.album ? value.album : "";
  result.duration_seconds = value.duration_seconds;
  result.elapsed_seconds = value.elapsed_seconds;
  result.playback_rate = value.playback_rate;
  result.artwork = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(value.artwork);
  if (value.artwork && !result.artwork) return false;
  return true;
}

inline nativeapi::NowPlayingMetadata to_cpp_now_playing_metadata(const native_now_playing_metadata_t& value) {
  nativeapi::NowPlayingMetadata result = {};
  (void)try_to_cpp_now_playing_metadata(value, result);
  return result;
}

#endif  // __cplusplus
