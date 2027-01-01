// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "speech_synthesizer_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../speech_synthesizer.h"

void native_speech_synthesis_options_free(native_speech_synthesis_options_t* value) {
  if (!value) return;
  free_c_str(value->language);
  value->language = nullptr;
  free_c_str(value->voice_id);
  value->voice_id = nullptr;
}

char* native_speech_voice_get_id(native_speech_voice_t speech_voice) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechVoice, char*>(speech_voice, "native_speech_voice_get_id", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetId()); });
}

char* native_speech_voice_get_name(native_speech_voice_t speech_voice) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechVoice, char*>(speech_voice, "native_speech_voice_get_name", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetName()); });
}

char* native_speech_voice_get_language(native_speech_voice_t speech_voice) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechVoice, char*>(speech_voice, "native_speech_voice_get_language", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetLanguage()); });
}

void native_speech_voice_free(native_speech_voice_t speech_voice) { nativeapi::capi::Release(speech_voice); }
void native_speech_voice_list_free(native_speech_voice_list_t* list) { nativeapi::capi::FreeHandleList<native_speech_voice_list_t, native_speech_voice_t, &native_speech_voice_list_t::speech_voices>(list); }
void native_speech_voice_list_release(native_speech_voice_list_t* list) { nativeapi::capi::ReleaseHandleList<native_speech_voice_list_t, native_speech_voice_t, &native_speech_voice_list_t::speech_voices>(list); }

native_speech_synthesizer_t native_speech_synthesizer_create(void) {
  return nativeapi::capi::Call<native_speech_synthesizer_t>("native_speech_synthesizer_create", 0, [&]() -> native_speech_synthesizer_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::SpeechSynthesizer>()); });
}

bool native_speech_synthesizer_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_speech_synthesizer_is_supported", false, [&]() -> bool { return nativeapi::SpeechSynthesizer::IsSupported(); });
}

bool native_speech_synthesizer_speak(native_speech_synthesizer_t speech_synthesizer, const char* text, native_speech_synthesis_options_t options) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechSynthesizer, bool>(speech_synthesizer, "native_speech_synthesizer_speak", false, [&](const auto& self) -> bool {
    nativeapi::SpeechSynthesisOptions options_cpp = {};
    if (!try_to_cpp_speech_synthesis_options(options, options_cpp)) {
        return false;
    }
    return self->Speak(std::string(text ? text : ""), options_cpp);
  });
}

bool native_speech_synthesizer_stop(native_speech_synthesizer_t speech_synthesizer) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechSynthesizer, bool>(speech_synthesizer, "native_speech_synthesizer_stop", false, [&](const auto& self) -> bool { return self->Stop(); });
}

bool native_speech_synthesizer_pause(native_speech_synthesizer_t speech_synthesizer) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechSynthesizer, bool>(speech_synthesizer, "native_speech_synthesizer_pause", false, [&](const auto& self) -> bool { return self->Pause(); });
}

bool native_speech_synthesizer_resume(native_speech_synthesizer_t speech_synthesizer) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechSynthesizer, bool>(speech_synthesizer, "native_speech_synthesizer_resume", false, [&](const auto& self) -> bool { return self->Resume(); });
}

bool native_speech_synthesizer_is_speaking(native_speech_synthesizer_t speech_synthesizer) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechSynthesizer, bool>(speech_synthesizer, "native_speech_synthesizer_is_speaking", false, [&](const auto& self) -> bool { return self->IsSpeaking(); });
}

bool native_speech_synthesizer_is_paused(native_speech_synthesizer_t speech_synthesizer) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechSynthesizer, bool>(speech_synthesizer, "native_speech_synthesizer_is_paused", false, [&](const auto& self) -> bool { return self->IsPaused(); });
}

native_speech_synthesizer_state_t native_speech_synthesizer_get_state(native_speech_synthesizer_t speech_synthesizer) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechSynthesizer, native_speech_synthesizer_state_t>(speech_synthesizer, "native_speech_synthesizer_get_state", static_cast<native_speech_synthesizer_state_t>(NATIVE_SPEECH_SYNTHESIZER_STATE_IDLE), [&](const auto& self) -> native_speech_synthesizer_state_t { return to_c_speech_synthesizer_state(self->GetState()); });
}

native_speech_voice_list_t native_speech_synthesizer_get_available_voices(native_speech_synthesizer_t speech_synthesizer) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechSynthesizer, native_speech_voice_list_t>(speech_synthesizer, "native_speech_synthesizer_get_available_voices", native_speech_voice_list_t{}, [&](const auto& self) -> native_speech_voice_list_t { return nativeapi::capi::MakeSharedHandleList<native_speech_voice_list_t, native_speech_voice_t, &native_speech_voice_list_t::speech_voices>(self->GetAvailableVoices()); });
}

void native_speech_synthesizer_free(native_speech_synthesizer_t speech_synthesizer) { nativeapi::capi::Release(speech_synthesizer); }

native_listener_id_t native_speech_synthesizer_add_listener(native_speech_synthesizer_t speech_synthesizer, native_speech_synthesizer_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::SpeechSynthesizer>(speech_synthesizer);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::SpeechSynthesizerEvent, native_speech_synthesizer_event_t, to_c_speech_synthesizer_event, free_c_speech_synthesizer_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_speech_synthesizer_add_listener_async(native_speech_synthesizer_t speech_synthesizer, native_speech_synthesizer_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::SpeechSynthesizer>(speech_synthesizer);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::SpeechSynthesizerEvent, native_speech_synthesizer_event_t, to_c_speech_synthesizer_event, free_c_speech_synthesizer_event>(*self, callback, std::move(holder), [](const nativeapi::SpeechSynthesizerEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_speech_synthesizer_remove_listener(native_speech_synthesizer_t speech_synthesizer, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::SpeechSynthesizer>(speech_synthesizer);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool to_c_speech_synthesizer_event(const nativeapi::SpeechSynthesizerEvent& event, native_speech_synthesizer_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_speech_synthesizer_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::SpeechSynthesizerStateChangedEvent*>(&event)) {
    out->type = NATIVE_SPEECH_SYNTHESIZER_EVENT_TYPE_STATE_CHANGED;
    out->data.state_changed.state = to_c_speech_synthesizer_state(typed->GetState());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::SpeechSynthesizerCompletedEvent*>(&event)) {
    out->type = NATIVE_SPEECH_SYNTHESIZER_EVENT_TYPE_COMPLETED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::SpeechSynthesizerCancelledEvent*>(&event)) {
    out->type = NATIVE_SPEECH_SYNTHESIZER_EVENT_TYPE_CANCELLED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::SpeechSynthesizerFailedEvent*>(&event)) {
    out->type = NATIVE_SPEECH_SYNTHESIZER_EVENT_TYPE_FAILED;
    out->data.failed.message = to_c_str(typed->GetMessage());
    return true;
  }
  return false;
}

void free_c_speech_synthesizer_event(native_speech_synthesizer_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_SPEECH_SYNTHESIZER_EVENT_TYPE_FAILED) {
    free_c_str(value->data.failed.message);
    value->data.failed.message = nullptr;
  }
}

