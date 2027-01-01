// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "speech_recognizer_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../speech_recognizer.h"

void native_speech_authorization_result_free(native_speech_authorization_result_t* value) { (void)value; }

void native_speech_recognition_options_free(native_speech_recognition_options_t* value) {
  if (!value) return;
  free_c_str(value->language);
  value->language = nullptr;
}

native_speech_recognizer_t native_speech_recognizer_create(void) {
  return nativeapi::capi::Call<native_speech_recognizer_t>("native_speech_recognizer_create", 0, [&]() -> native_speech_recognizer_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::SpeechRecognizer>()); });
}

bool native_speech_recognizer_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_speech_recognizer_is_supported", false, [&]() -> bool { return nativeapi::SpeechRecognizer::IsSupported(); });
}

native_speech_authorization_status_t native_speech_recognizer_get_authorization_status(native_speech_recognizer_t speech_recognizer) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechRecognizer, native_speech_authorization_status_t>(speech_recognizer, "native_speech_recognizer_get_authorization_status", static_cast<native_speech_authorization_status_t>(NATIVE_SPEECH_AUTHORIZATION_STATUS_NOT_DETERMINED), [&](const auto& self) -> native_speech_authorization_status_t { return to_c_speech_authorization_status(self->GetAuthorizationStatus()); });
}

void native_speech_recognizer_request_authorization(native_speech_recognizer_t speech_recognizer, native_speech_recognizer_request_authorization_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::SpeechRecognizer>(speech_recognizer, "native_speech_recognizer_request_authorization", [&](const auto& self) {
    std::function<void(nativeapi::SpeechAuthorizationResult)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](nativeapi::SpeechAuthorizationResult arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_speech_authorization_result_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_speech_authorization_result_free(&value->arg0);
            delete value;
          });
          payload->arg0 = to_c_speech_authorization_result(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(&payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    self->RequestAuthorization(callback_cpp);
  });
}

bool native_speech_recognizer_start(native_speech_recognizer_t speech_recognizer, native_speech_recognition_options_t options) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechRecognizer, bool>(speech_recognizer, "native_speech_recognizer_start", false, [&](const auto& self) -> bool {
    nativeapi::SpeechRecognitionOptions options_cpp = {};
    if (!try_to_cpp_speech_recognition_options(options, options_cpp)) {
        return false;
    }
    return self->Start(options_cpp);
  });
}

void native_speech_recognizer_stop(native_speech_recognizer_t speech_recognizer) {
  nativeapi::capi::WithHandleVoid<nativeapi::SpeechRecognizer>(speech_recognizer, "native_speech_recognizer_stop", [&](const auto& self) { self->Stop(); });
}

void native_speech_recognizer_cancel(native_speech_recognizer_t speech_recognizer) {
  nativeapi::capi::WithHandleVoid<nativeapi::SpeechRecognizer>(speech_recognizer, "native_speech_recognizer_cancel", [&](const auto& self) { self->Cancel(); });
}

bool native_speech_recognizer_is_listening(native_speech_recognizer_t speech_recognizer) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechRecognizer, bool>(speech_recognizer, "native_speech_recognizer_is_listening", false, [&](const auto& self) -> bool { return self->IsListening(); });
}

char* native_speech_recognizer_get_transcript(native_speech_recognizer_t speech_recognizer) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechRecognizer, char*>(speech_recognizer, "native_speech_recognizer_get_transcript", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetTranscript()); });
}

double native_speech_recognizer_get_audio_level(native_speech_recognizer_t speech_recognizer) {
  return nativeapi::capi::WithHandle<nativeapi::SpeechRecognizer, double>(speech_recognizer, "native_speech_recognizer_get_audio_level", 0, [&](const auto& self) -> double { return self->GetAudioLevel(); });
}

void native_speech_recognizer_free(native_speech_recognizer_t speech_recognizer) { nativeapi::capi::Release(speech_recognizer); }

native_listener_id_t native_speech_recognizer_add_listener(native_speech_recognizer_t speech_recognizer, native_speech_recognizer_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::SpeechRecognizer>(speech_recognizer);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::SpeechRecognizerEvent, native_speech_recognizer_event_t, to_c_speech_recognizer_event, free_c_speech_recognizer_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_speech_recognizer_add_listener_async(native_speech_recognizer_t speech_recognizer, native_speech_recognizer_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::SpeechRecognizer>(speech_recognizer);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::SpeechRecognizerEvent, native_speech_recognizer_event_t, to_c_speech_recognizer_event, free_c_speech_recognizer_event>(*self, callback, std::move(holder), [](const nativeapi::SpeechRecognizerEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_speech_recognizer_remove_listener(native_speech_recognizer_t speech_recognizer, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::SpeechRecognizer>(speech_recognizer);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool to_c_speech_recognizer_event(const nativeapi::SpeechRecognizerEvent& event, native_speech_recognizer_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_speech_recognizer_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::SpeechRecognitionPartialEvent*>(&event)) {
    out->type = NATIVE_SPEECH_RECOGNIZER_EVENT_TYPE_SPEECH_RECOGNITION_PARTIAL;
    out->data.speech_recognition_partial.transcript = to_c_str(typed->GetTranscript());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::SpeechRecognitionFinalEvent*>(&event)) {
    out->type = NATIVE_SPEECH_RECOGNIZER_EVENT_TYPE_SPEECH_RECOGNITION_FINAL;
    out->data.speech_recognition_final.transcript = to_c_str(typed->GetTranscript());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::SpeechRecognitionAudioLevelEvent*>(&event)) {
    out->type = NATIVE_SPEECH_RECOGNIZER_EVENT_TYPE_SPEECH_RECOGNITION_AUDIO_LEVEL;
    out->data.speech_recognition_audio_level.level = typed->GetLevel();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::SpeechRecognitionInterruptedEvent*>(&event)) {
    out->type = NATIVE_SPEECH_RECOGNIZER_EVENT_TYPE_SPEECH_RECOGNITION_INTERRUPTED;
    out->data.speech_recognition_interrupted.partial_transcript = to_c_str(typed->GetPartialTranscript());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::SpeechRecognitionFailedEvent*>(&event)) {
    out->type = NATIVE_SPEECH_RECOGNIZER_EVENT_TYPE_SPEECH_RECOGNITION_FAILED;
    out->data.speech_recognition_failed.error_code = to_c_speech_recognizer_error_code(typed->GetErrorCode());
    out->data.speech_recognition_failed.error_message = to_c_str(typed->GetErrorMessage());
    out->data.speech_recognition_failed.partial_transcript = to_c_str(typed->GetPartialTranscript());
    return true;
  }
  return false;
}

void free_c_speech_recognizer_event(native_speech_recognizer_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_SPEECH_RECOGNIZER_EVENT_TYPE_SPEECH_RECOGNITION_PARTIAL) {
    free_c_str(value->data.speech_recognition_partial.transcript);
    value->data.speech_recognition_partial.transcript = nullptr;
  }
  if (value->type == NATIVE_SPEECH_RECOGNIZER_EVENT_TYPE_SPEECH_RECOGNITION_FINAL) {
    free_c_str(value->data.speech_recognition_final.transcript);
    value->data.speech_recognition_final.transcript = nullptr;
  }
  if (value->type == NATIVE_SPEECH_RECOGNIZER_EVENT_TYPE_SPEECH_RECOGNITION_INTERRUPTED) {
    free_c_str(value->data.speech_recognition_interrupted.partial_transcript);
    value->data.speech_recognition_interrupted.partial_transcript = nullptr;
  }
  if (value->type == NATIVE_SPEECH_RECOGNIZER_EVENT_TYPE_SPEECH_RECOGNITION_FAILED) {
    free_c_str(value->data.speech_recognition_failed.error_message);
    value->data.speech_recognition_failed.error_message = nullptr;
    free_c_str(value->data.speech_recognition_failed.partial_transcript);
    value->data.speech_recognition_failed.partial_transcript = nullptr;
  }
}

