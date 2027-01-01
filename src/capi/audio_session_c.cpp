// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "audio_session_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../audio_session.h"

bool native_audio_session_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_audio_session_is_supported", false, [&]() -> bool { return nativeapi::AudioSession::GetInstance().IsSupported(); });
}

bool native_audio_session_configure(native_audio_session_category_t category, bool duck_others) {
  return nativeapi::capi::Call<bool>("native_audio_session_configure", false, [&]() -> bool { return nativeapi::AudioSession::GetInstance().Configure(to_cpp_audio_session_category(category), duck_others); });
}

native_audio_session_category_t native_audio_session_get_category(void) {
  return nativeapi::capi::Call<native_audio_session_category_t>("native_audio_session_get_category", static_cast<native_audio_session_category_t>(NATIVE_AUDIO_SESSION_CATEGORY_AMBIENT), [&]() -> native_audio_session_category_t { return to_c_audio_session_category(nativeapi::AudioSession::GetInstance().GetCategory()); });
}

bool native_audio_session_set_active(bool is_active) {
  return nativeapi::capi::Call<bool>("native_audio_session_set_active", false, [&]() -> bool { return nativeapi::AudioSession::GetInstance().SetActive(is_active); });
}

bool native_audio_session_is_active(void) {
  return nativeapi::capi::Call<bool>("native_audio_session_is_active", false, [&]() -> bool { return nativeapi::AudioSession::GetInstance().IsActive(); });
}

bool native_audio_session_set_speakerphone_on(bool is_speakerphone_on) {
  return nativeapi::capi::Call<bool>("native_audio_session_set_speakerphone_on", false, [&]() -> bool { return nativeapi::AudioSession::GetInstance().SetSpeakerphoneOn(is_speakerphone_on); });
}

bool native_audio_session_is_speakerphone_on(void) {
  return nativeapi::capi::Call<bool>("native_audio_session_is_speakerphone_on", false, [&]() -> bool { return nativeapi::AudioSession::GetInstance().IsSpeakerphoneOn(); });
}

native_audio_route_t native_audio_session_get_current_route(void) {
  return nativeapi::capi::Call<native_audio_route_t>("native_audio_session_get_current_route", static_cast<native_audio_route_t>(NATIVE_AUDIO_ROUTE_UNKNOWN), [&]() -> native_audio_route_t { return to_c_audio_route(nativeapi::AudioSession::GetInstance().GetCurrentRoute()); });
}

native_listener_id_t native_audio_session_add_listener(native_audio_session_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::AudioSessionEvent, native_audio_session_event_t, to_c_audio_session_event, free_c_audio_session_event>(nativeapi::AudioSession::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_audio_session_add_listener_async(native_audio_session_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::AudioSessionEvent, native_audio_session_event_t, to_c_audio_session_event, free_c_audio_session_event>(nativeapi::AudioSession::GetInstance(), callback, std::move(holder), [](const nativeapi::AudioSessionEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_audio_session_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::AudioSession::GetInstance(), listener_id);
}

bool to_c_audio_session_event(const nativeapi::AudioSessionEvent& event, native_audio_session_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_audio_session_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::AudioSessionInterruptedEvent*>(&event)) {
    out->type = NATIVE_AUDIO_SESSION_EVENT_TYPE_INTERRUPTED;
    out->data.interrupted.interruption_type = to_c_audio_interruption_type(typed->GetInterruptionType());
    out->data.interrupted.should_resume = typed->GetShouldResume();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::AudioSessionRouteChangedEvent*>(&event)) {
    out->type = NATIVE_AUDIO_SESSION_EVENT_TYPE_ROUTE_CHANGED;
    out->data.route_changed.reason = to_c_audio_route_change_reason(typed->GetReason());
    out->data.route_changed.current_route = to_c_audio_route(typed->GetCurrentRoute());
    return true;
  }
  return false;
}

void free_c_audio_session_event(native_audio_session_event_t* value) {
  if (!value) {
    return;
  }
}

