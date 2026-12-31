// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "audio_capturer_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../application.h"
#include "application_c.h"
#include "../audio_capturer.h"

native_audio_capturer_t native_audio_capturer_create(void) {
  return nativeapi::capi::Call<native_audio_capturer_t>("native_audio_capturer_create", 0, [&]() -> native_audio_capturer_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::AudioCapturer>()); });
}

bool native_audio_capturer_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_audio_capturer_is_supported", false, [&]() -> bool { return nativeapi::AudioCapturer::IsSupported(); });
}

bool native_audio_capturer_is_application_capture_supported(void) {
  return nativeapi::capi::Call<bool>("native_audio_capturer_is_application_capture_supported", false, [&]() -> bool { return nativeapi::AudioCapturer::IsApplicationCaptureSupported(); });
}

bool native_audio_capturer_is_own_audio_exclusion_supported(void) {
  return nativeapi::capi::Call<bool>("native_audio_capturer_is_own_audio_exclusion_supported", false, [&]() -> bool { return nativeapi::AudioCapturer::IsOwnAudioExclusionSupported(); });
}

native_running_application_list_t native_audio_capturer_get_running_applications(void) {
  return nativeapi::capi::Call<native_running_application_list_t>("native_audio_capturer_get_running_applications", native_running_application_list_t{}, [&]() -> native_running_application_list_t { return nativeapi::capi::MakeSharedHandleList<native_running_application_list_t, native_running_application_t, &native_running_application_list_t::running_applications>(nativeapi::AudioCapturer::GetRunningApplications()); });
}

bool native_audio_capturer_start(native_audio_capturer_t audio_capturer, unsigned long process_id, bool exclude_own_audio) {
  return nativeapi::capi::WithHandle<nativeapi::AudioCapturer, bool>(audio_capturer, "native_audio_capturer_start", false, [&](const auto& self) -> bool { return self->Start(process_id, exclude_own_audio); });
}

bool native_audio_capturer_pause(native_audio_capturer_t audio_capturer) {
  return nativeapi::capi::WithHandle<nativeapi::AudioCapturer, bool>(audio_capturer, "native_audio_capturer_pause", false, [&](const auto& self) -> bool { return self->Pause(); });
}

bool native_audio_capturer_resume(native_audio_capturer_t audio_capturer) {
  return nativeapi::capi::WithHandle<nativeapi::AudioCapturer, bool>(audio_capturer, "native_audio_capturer_resume", false, [&](const auto& self) -> bool { return self->Resume(); });
}

bool native_audio_capturer_stop(native_audio_capturer_t audio_capturer) {
  return nativeapi::capi::WithHandle<nativeapi::AudioCapturer, bool>(audio_capturer, "native_audio_capturer_stop", false, [&](const auto& self) -> bool { return self->Stop(); });
}

bool native_audio_capturer_is_active(native_audio_capturer_t audio_capturer) {
  return nativeapi::capi::WithHandle<nativeapi::AudioCapturer, bool>(audio_capturer, "native_audio_capturer_is_active", false, [&](const auto& self) -> bool { return self->IsActive(); });
}

bool native_audio_capturer_is_paused(native_audio_capturer_t audio_capturer) {
  return nativeapi::capi::WithHandle<nativeapi::AudioCapturer, bool>(audio_capturer, "native_audio_capturer_is_paused", false, [&](const auto& self) -> bool { return self->IsPaused(); });
}

void native_audio_capturer_free(native_audio_capturer_t audio_capturer) { nativeapi::capi::Release(audio_capturer); }

native_listener_id_t native_audio_capturer_add_listener(native_audio_capturer_t audio_capturer, native_audio_capture_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioCapturer>(audio_capturer);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::AudioCaptureEvent, native_audio_capture_event_t, to_c_audio_capture_event, free_c_audio_capture_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_audio_capturer_add_listener_async(native_audio_capturer_t audio_capturer, native_audio_capture_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioCapturer>(audio_capturer);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::AudioCaptureEvent, native_audio_capture_event_t, to_c_audio_capture_event, free_c_audio_capture_event>(*self, callback, std::move(holder), [](const nativeapi::AudioCaptureEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_audio_capturer_remove_listener(native_audio_capturer_t audio_capturer, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioCapturer>(audio_capturer);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool to_c_audio_capture_event(const nativeapi::AudioCaptureEvent& event, native_audio_capture_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_audio_capture_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::AudioCaptureSamplesEvent*>(&event)) {
    out->type = NATIVE_AUDIO_CAPTURE_EVENT_TYPE_SAMPLES;
    out->data.samples.pcm_base64 = to_c_str(typed->GetPcmBase64());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::AudioCaptureStoppedEvent*>(&event)) {
    out->type = NATIVE_AUDIO_CAPTURE_EVENT_TYPE_STOPPED;
    out->data.stopped.message = to_c_str(typed->GetMessage());
    return true;
  }
  return false;
}

void free_c_audio_capture_event(native_audio_capture_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_AUDIO_CAPTURE_EVENT_TYPE_SAMPLES) {
    free_c_str(value->data.samples.pcm_base64);
    value->data.samples.pcm_base64 = nullptr;
  }
  if (value->type == NATIVE_AUDIO_CAPTURE_EVENT_TYPE_STOPPED) {
    free_c_str(value->data.stopped.message);
    value->data.stopped.message = nullptr;
  }
}

