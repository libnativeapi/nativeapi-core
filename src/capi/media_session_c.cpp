// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "media_session_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../image.h"
#include "image_c.h"
#include "../media_session.h"

void native_now_playing_metadata_free(native_now_playing_metadata_t* value) {
  if (!value) return;
  free_c_str(value->title);
  value->title = nullptr;
  free_c_str(value->artist);
  value->artist = nullptr;
  free_c_str(value->album);
  value->album = nullptr;
  nativeapi::HandleTable::GetInstance().Release(value->artwork); value->artwork = 0;
}

bool native_media_session_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_media_session_is_supported", false, [&]() -> bool { return nativeapi::MediaSession::GetInstance().IsSupported(); });
}

void native_media_session_set_metadata(native_now_playing_metadata_t metadata) {
  nativeapi::capi::CallVoid("native_media_session_set_metadata", [&]() {
    nativeapi::NowPlayingMetadata metadata_cpp = {};
    if (!try_to_cpp_now_playing_metadata(metadata, metadata_cpp)) {
        return;
    }
    nativeapi::MediaSession::GetInstance().SetMetadata(metadata_cpp);
  });
}

void native_media_session_set_playback_state(native_media_playback_state_t state) {
  nativeapi::capi::CallVoid("native_media_session_set_playback_state", [&]() { nativeapi::MediaSession::GetInstance().SetPlaybackState(to_cpp_media_playback_state(state)); });
}

native_media_playback_state_t native_media_session_get_playback_state(void) {
  return nativeapi::capi::Call<native_media_playback_state_t>("native_media_session_get_playback_state", static_cast<native_media_playback_state_t>(NATIVE_MEDIA_PLAYBACK_STATE_NONE), [&]() -> native_media_playback_state_t { return to_c_media_playback_state(nativeapi::MediaSession::GetInstance().GetPlaybackState()); });
}

void native_media_session_set_command_enabled(native_media_remote_command_t command, bool is_enabled) {
  nativeapi::capi::CallVoid("native_media_session_set_command_enabled", [&]() { nativeapi::MediaSession::GetInstance().SetCommandEnabled(to_cpp_media_remote_command(command), is_enabled); });
}

bool native_media_session_is_command_enabled(native_media_remote_command_t command) {
  return nativeapi::capi::Call<bool>("native_media_session_is_command_enabled", false, [&]() -> bool { return nativeapi::MediaSession::GetInstance().IsCommandEnabled(to_cpp_media_remote_command(command)); });
}

bool native_media_session_set_active(bool is_active) {
  return nativeapi::capi::Call<bool>("native_media_session_set_active", false, [&]() -> bool { return nativeapi::MediaSession::GetInstance().SetActive(is_active); });
}

bool native_media_session_is_active(void) {
  return nativeapi::capi::Call<bool>("native_media_session_is_active", false, [&]() -> bool { return nativeapi::MediaSession::GetInstance().IsActive(); });
}

void native_media_session_clear(void) {
  nativeapi::capi::CallVoid("native_media_session_clear", [&]() { nativeapi::MediaSession::GetInstance().Clear(); });
}

native_listener_id_t native_media_session_add_listener(native_media_session_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::MediaSessionEvent, native_media_session_event_t, to_c_media_session_event, free_c_media_session_event>(nativeapi::MediaSession::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_media_session_add_listener_async(native_media_session_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::MediaSessionEvent, native_media_session_event_t, to_c_media_session_event, free_c_media_session_event>(nativeapi::MediaSession::GetInstance(), callback, std::move(holder), [](const nativeapi::MediaSessionEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_media_session_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::MediaSession::GetInstance(), listener_id);
}

bool to_c_media_session_event(const nativeapi::MediaSessionEvent& event, native_media_session_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_media_session_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::MediaRemoteCommandEvent*>(&event)) {
    out->type = NATIVE_MEDIA_SESSION_EVENT_TYPE_MEDIA_REMOTE_COMMAND;
    out->data.media_remote_command.command = to_c_media_remote_command(typed->GetCommand());
    out->data.media_remote_command.seek_position_seconds = typed->GetSeekPositionSeconds();
    return true;
  }
  return false;
}

void free_c_media_session_event(native_media_session_event_t* value) {
  if (!value) {
    return;
  }
}

