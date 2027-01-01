// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "audio_recorder_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../audio_recorder.h"

void native_audio_file_record_options_free(native_audio_file_record_options_t* value) {
  if (!value) return;
  free_c_str(value->output_path);
  value->output_path = nullptr;
}

void native_audio_stream_record_options_free(native_audio_stream_record_options_t* value) { (void)value; }

native_audio_recorder_t native_audio_recorder_create(void) {
  return nativeapi::capi::Call<native_audio_recorder_t>("native_audio_recorder_create", 0, [&]() -> native_audio_recorder_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::AudioRecorder>()); });
}

bool native_audio_recorder_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_audio_recorder_is_supported", false, [&]() -> bool { return nativeapi::AudioRecorder::IsSupported(); });
}

bool native_audio_recorder_is_format_supported(native_audio_record_format_t format) {
  return nativeapi::capi::Call<bool>("native_audio_recorder_is_format_supported", false, [&]() -> bool { return nativeapi::AudioRecorder::IsFormatSupported(to_cpp_audio_record_format(format)); });
}

bool native_audio_recorder_start_to_file(native_audio_recorder_t audio_recorder, native_audio_file_record_options_t options) {
  return nativeapi::capi::WithHandle<nativeapi::AudioRecorder, bool>(audio_recorder, "native_audio_recorder_start_to_file", false, [&](const auto& self) -> bool {
    nativeapi::AudioFileRecordOptions options_cpp = {};
    if (!try_to_cpp_audio_file_record_options(options, options_cpp)) {
        return false;
    }
    return self->StartToFile(options_cpp);
  });
}

bool native_audio_recorder_start_stream(native_audio_recorder_t audio_recorder, native_audio_stream_record_options_t options) {
  return nativeapi::capi::WithHandle<nativeapi::AudioRecorder, bool>(audio_recorder, "native_audio_recorder_start_stream", false, [&](const auto& self) -> bool {
    nativeapi::AudioStreamRecordOptions options_cpp = {};
    if (!try_to_cpp_audio_stream_record_options(options, options_cpp)) {
        return false;
    }
    return self->StartStream(options_cpp);
  });
}

bool native_audio_recorder_pause(native_audio_recorder_t audio_recorder) {
  return nativeapi::capi::WithHandle<nativeapi::AudioRecorder, bool>(audio_recorder, "native_audio_recorder_pause", false, [&](const auto& self) -> bool { return self->Pause(); });
}

bool native_audio_recorder_resume(native_audio_recorder_t audio_recorder) {
  return nativeapi::capi::WithHandle<nativeapi::AudioRecorder, bool>(audio_recorder, "native_audio_recorder_resume", false, [&](const auto& self) -> bool { return self->Resume(); });
}

bool native_audio_recorder_stop(native_audio_recorder_t audio_recorder) {
  return nativeapi::capi::WithHandle<nativeapi::AudioRecorder, bool>(audio_recorder, "native_audio_recorder_stop", false, [&](const auto& self) -> bool { return self->Stop(); });
}

bool native_audio_recorder_cancel(native_audio_recorder_t audio_recorder) {
  return nativeapi::capi::WithHandle<nativeapi::AudioRecorder, bool>(audio_recorder, "native_audio_recorder_cancel", false, [&](const auto& self) -> bool { return self->Cancel(); });
}

native_audio_recorder_state_t native_audio_recorder_get_state(native_audio_recorder_t audio_recorder) {
  return nativeapi::capi::WithHandle<nativeapi::AudioRecorder, native_audio_recorder_state_t>(audio_recorder, "native_audio_recorder_get_state", static_cast<native_audio_recorder_state_t>(NATIVE_AUDIO_RECORDER_STATE_IDLE), [&](const auto& self) -> native_audio_recorder_state_t { return to_c_audio_recorder_state(self->GetState()); });
}

bool native_audio_recorder_is_active(native_audio_recorder_t audio_recorder) {
  return nativeapi::capi::WithHandle<nativeapi::AudioRecorder, bool>(audio_recorder, "native_audio_recorder_is_active", false, [&](const auto& self) -> bool { return self->IsActive(); });
}

double native_audio_recorder_get_duration(native_audio_recorder_t audio_recorder) {
  return nativeapi::capi::WithHandle<nativeapi::AudioRecorder, double>(audio_recorder, "native_audio_recorder_get_duration", 0, [&](const auto& self) -> double { return self->GetDuration(); });
}

void native_audio_recorder_free(native_audio_recorder_t audio_recorder) { nativeapi::capi::Release(audio_recorder); }

native_listener_id_t native_audio_recorder_add_listener(native_audio_recorder_t audio_recorder, native_audio_recorder_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioRecorder>(audio_recorder);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::AudioRecorderEvent, native_audio_recorder_event_t, to_c_audio_recorder_event, free_c_audio_recorder_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_audio_recorder_add_listener_async(native_audio_recorder_t audio_recorder, native_audio_recorder_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioRecorder>(audio_recorder);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::AudioRecorderEvent, native_audio_recorder_event_t, to_c_audio_recorder_event, free_c_audio_recorder_event>(*self, callback, std::move(holder), [](const nativeapi::AudioRecorderEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_audio_recorder_remove_listener(native_audio_recorder_t audio_recorder, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioRecorder>(audio_recorder);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool to_c_audio_recorder_event(const nativeapi::AudioRecorderEvent& event, native_audio_recorder_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_audio_recorder_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::AudioRecorderStartedEvent*>(&event)) {
    out->type = NATIVE_AUDIO_RECORDER_EVENT_TYPE_STARTED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::AudioRecorderSamplesEvent*>(&event)) {
    out->type = NATIVE_AUDIO_RECORDER_EVENT_TYPE_SAMPLES;
    out->data.samples.pcm_base64 = to_c_str(typed->GetPcmBase64());
    out->data.samples.sample_rate = typed->GetSampleRate();
    out->data.samples.channels = typed->GetChannels();
    out->data.samples.frame_count = typed->GetFrameCount();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::AudioRecorderMeterEvent*>(&event)) {
    out->type = NATIVE_AUDIO_RECORDER_EVENT_TYPE_METER;
    out->data.meter.peak_decibels = typed->GetPeakDecibels();
    out->data.meter.rms_decibels = typed->GetRmsDecibels();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::AudioRecorderCompletedEvent*>(&event)) {
    out->type = NATIVE_AUDIO_RECORDER_EVENT_TYPE_COMPLETED;
    out->data.completed.file_path = to_c_str(typed->GetFilePath());
    out->data.completed.duration = typed->GetDuration();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::AudioRecorderCancelledEvent*>(&event)) {
    out->type = NATIVE_AUDIO_RECORDER_EVENT_TYPE_CANCELLED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::AudioRecorderFailedEvent*>(&event)) {
    out->type = NATIVE_AUDIO_RECORDER_EVENT_TYPE_FAILED;
    out->data.failed.message = to_c_str(typed->GetMessage());
    return true;
  }
  return false;
}

void free_c_audio_recorder_event(native_audio_recorder_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_AUDIO_RECORDER_EVENT_TYPE_SAMPLES) {
    free_c_str(value->data.samples.pcm_base64);
    value->data.samples.pcm_base64 = nullptr;
  }
  if (value->type == NATIVE_AUDIO_RECORDER_EVENT_TYPE_COMPLETED) {
    free_c_str(value->data.completed.file_path);
    value->data.completed.file_path = nullptr;
  }
  if (value->type == NATIVE_AUDIO_RECORDER_EVENT_TYPE_FAILED) {
    free_c_str(value->data.failed.message);
    value->data.failed.message = nullptr;
  }
}

