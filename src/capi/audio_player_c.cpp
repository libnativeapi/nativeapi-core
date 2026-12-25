// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "audio_player_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../audio_player.h"

native_audio_player_t native_audio_player_create(void) {
  return nativeapi::capi::Call<native_audio_player_t>("native_audio_player_create", 0, [&]() -> native_audio_player_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::AudioPlayer>()); });
}

bool native_audio_player_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_audio_player_is_supported", false, [&]() -> bool { return nativeapi::AudioPlayer::IsSupported(); });
}

bool native_audio_player_set_source_file(native_audio_player_t audio_player, const char* file_path) {
  return nativeapi::capi::WithHandle<nativeapi::AudioPlayer, bool>(audio_player, "native_audio_player_set_source_file", false, [&](const auto& self) -> bool { return self->SetSourceFile(std::string(file_path ? file_path : "")); });
}

bool native_audio_player_set_source_url(native_audio_player_t audio_player, const char* url) {
  return nativeapi::capi::WithHandle<nativeapi::AudioPlayer, bool>(audio_player, "native_audio_player_set_source_url", false, [&](const auto& self) -> bool { return self->SetSourceUrl(std::string(url ? url : "")); });
}

bool native_audio_player_play(native_audio_player_t audio_player) {
  return nativeapi::capi::WithHandle<nativeapi::AudioPlayer, bool>(audio_player, "native_audio_player_play", false, [&](const auto& self) -> bool { return self->Play(); });
}

bool native_audio_player_pause(native_audio_player_t audio_player) {
  return nativeapi::capi::WithHandle<nativeapi::AudioPlayer, bool>(audio_player, "native_audio_player_pause", false, [&](const auto& self) -> bool { return self->Pause(); });
}

bool native_audio_player_stop(native_audio_player_t audio_player) {
  return nativeapi::capi::WithHandle<nativeapi::AudioPlayer, bool>(audio_player, "native_audio_player_stop", false, [&](const auto& self) -> bool { return self->Stop(); });
}

bool native_audio_player_seek(native_audio_player_t audio_player, double position_seconds) {
  return nativeapi::capi::WithHandle<nativeapi::AudioPlayer, bool>(audio_player, "native_audio_player_seek", false, [&](const auto& self) -> bool { return self->Seek(position_seconds); });
}

void native_audio_player_set_volume(native_audio_player_t audio_player, double volume) {
  nativeapi::capi::WithHandleVoid<nativeapi::AudioPlayer>(audio_player, "native_audio_player_set_volume", [&](const auto& self) { self->SetVolume(volume); });
}

double native_audio_player_get_volume(native_audio_player_t audio_player) {
  return nativeapi::capi::WithHandle<nativeapi::AudioPlayer, double>(audio_player, "native_audio_player_get_volume", 0, [&](const auto& self) -> double { return self->GetVolume(); });
}

bool native_audio_player_set_playback_rate(native_audio_player_t audio_player, double rate) {
  return nativeapi::capi::WithHandle<nativeapi::AudioPlayer, bool>(audio_player, "native_audio_player_set_playback_rate", false, [&](const auto& self) -> bool { return self->SetPlaybackRate(rate); });
}

double native_audio_player_get_playback_rate(native_audio_player_t audio_player) {
  return nativeapi::capi::WithHandle<nativeapi::AudioPlayer, double>(audio_player, "native_audio_player_get_playback_rate", 0, [&](const auto& self) -> double { return self->GetPlaybackRate(); });
}

void native_audio_player_set_looping(native_audio_player_t audio_player, bool is_looping) {
  nativeapi::capi::WithHandleVoid<nativeapi::AudioPlayer>(audio_player, "native_audio_player_set_looping", [&](const auto& self) { self->SetLooping(is_looping); });
}

bool native_audio_player_is_looping(native_audio_player_t audio_player) {
  return nativeapi::capi::WithHandle<nativeapi::AudioPlayer, bool>(audio_player, "native_audio_player_is_looping", false, [&](const auto& self) -> bool { return self->IsLooping(); });
}

double native_audio_player_get_duration(native_audio_player_t audio_player) {
  return nativeapi::capi::WithHandle<nativeapi::AudioPlayer, double>(audio_player, "native_audio_player_get_duration", 0, [&](const auto& self) -> double { return self->GetDuration(); });
}

double native_audio_player_get_position(native_audio_player_t audio_player) {
  return nativeapi::capi::WithHandle<nativeapi::AudioPlayer, double>(audio_player, "native_audio_player_get_position", 0, [&](const auto& self) -> double { return self->GetPosition(); });
}

native_audio_player_state_t native_audio_player_get_state(native_audio_player_t audio_player) {
  return nativeapi::capi::WithHandle<nativeapi::AudioPlayer, native_audio_player_state_t>(audio_player, "native_audio_player_get_state", static_cast<native_audio_player_state_t>(NATIVE_AUDIO_PLAYER_STATE_IDLE), [&](const auto& self) -> native_audio_player_state_t { return to_c_audio_player_state(self->GetState()); });
}

bool native_audio_player_is_playing(native_audio_player_t audio_player) {
  return nativeapi::capi::WithHandle<nativeapi::AudioPlayer, bool>(audio_player, "native_audio_player_is_playing", false, [&](const auto& self) -> bool { return self->IsPlaying(); });
}

void native_audio_player_free(native_audio_player_t audio_player) { nativeapi::capi::Release(audio_player); }

native_listener_id_t native_audio_player_add_listener(native_audio_player_t audio_player, native_audio_player_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioPlayer>(audio_player);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::AudioPlayerEvent, native_audio_player_event_t, to_c_audio_player_event, free_c_audio_player_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_audio_player_add_listener_async(native_audio_player_t audio_player, native_audio_player_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioPlayer>(audio_player);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::AudioPlayerEvent, native_audio_player_event_t, to_c_audio_player_event, free_c_audio_player_event>(*self, callback, std::move(holder), [](const nativeapi::AudioPlayerEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_audio_player_remove_listener(native_audio_player_t audio_player, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioPlayer>(audio_player);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool to_c_audio_player_event(const nativeapi::AudioPlayerEvent& event, native_audio_player_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_audio_player_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::AudioPlayerStateChangedEvent*>(&event)) {
    out->type = NATIVE_AUDIO_PLAYER_EVENT_TYPE_STATE_CHANGED;
    out->data.state_changed.state = to_c_audio_player_state(typed->GetState());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::AudioPlayerCompletedEvent*>(&event)) {
    out->type = NATIVE_AUDIO_PLAYER_EVENT_TYPE_COMPLETED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::AudioPlayerFailedEvent*>(&event)) {
    out->type = NATIVE_AUDIO_PLAYER_EVENT_TYPE_FAILED;
    out->data.failed.message = to_c_str(typed->GetMessage());
    return true;
  }
  return false;
}

void free_c_audio_player_event(native_audio_player_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_AUDIO_PLAYER_EVENT_TYPE_FAILED) {
    free_c_str(value->data.failed.message);
    value->data.failed.message = nullptr;
  }
}

