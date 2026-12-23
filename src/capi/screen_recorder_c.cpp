// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "screen_recorder_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../capture_source.h"
#include "capture_source_c.h"
#include "../screen_capturer.h"
#include "screen_capturer_c.h"
#include "../screen_recorder.h"

void native_screen_recording_options_free(native_screen_recording_options_t* value) {
  if (!value) return;
  native_screen_capture_options_free(&value->capture);
}

native_screen_recorder_t native_screen_recorder_create(void) {
  return nativeapi::capi::Call<native_screen_recorder_t>("native_screen_recorder_create", 0, [&]() -> native_screen_recorder_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::ScreenRecorder>()); });
}

bool native_screen_recorder_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_screen_recorder_is_supported", false, [&]() -> bool { return nativeapi::ScreenRecorder::IsSupported(); });
}

bool native_screen_recorder_start(native_screen_recorder_t screen_recorder, native_capture_source_t source, const char* file_path, native_screen_recording_options_t options) {
  return nativeapi::capi::WithHandle<nativeapi::ScreenRecorder, bool>(screen_recorder, "native_screen_recorder_start", false, [&](const auto& self) -> bool {
    auto source_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::CaptureSource>(source);
    nativeapi::ScreenRecordingOptions options_cpp = {};
    if (!try_to_cpp_screen_recording_options(options, options_cpp)) {
        return false;
    }
    return self->Start(source_cpp, std::string(file_path ? file_path : ""), options_cpp);
  });
}

bool native_screen_recorder_stop(native_screen_recorder_t screen_recorder) {
  return nativeapi::capi::WithHandle<nativeapi::ScreenRecorder, bool>(screen_recorder, "native_screen_recorder_stop", false, [&](const auto& self) -> bool { return self->Stop(); });
}

bool native_screen_recorder_cancel(native_screen_recorder_t screen_recorder) {
  return nativeapi::capi::WithHandle<nativeapi::ScreenRecorder, bool>(screen_recorder, "native_screen_recorder_cancel", false, [&](const auto& self) -> bool { return self->Cancel(); });
}

native_screen_recording_state_t native_screen_recorder_get_state(native_screen_recorder_t screen_recorder) {
  return nativeapi::capi::WithHandle<nativeapi::ScreenRecorder, native_screen_recording_state_t>(screen_recorder, "native_screen_recorder_get_state", static_cast<native_screen_recording_state_t>(NATIVE_SCREEN_RECORDING_STATE_IDLE), [&](const auto& self) -> native_screen_recording_state_t { return to_c_screen_recording_state(self->GetState()); });
}

bool native_screen_recorder_is_active(native_screen_recorder_t screen_recorder) {
  return nativeapi::capi::WithHandle<nativeapi::ScreenRecorder, bool>(screen_recorder, "native_screen_recorder_is_active", false, [&](const auto& self) -> bool { return self->IsActive(); });
}

double native_screen_recorder_get_duration(native_screen_recorder_t screen_recorder) {
  return nativeapi::capi::WithHandle<nativeapi::ScreenRecorder, double>(screen_recorder, "native_screen_recorder_get_duration", 0, [&](const auto& self) -> double { return self->GetDuration(); });
}

char* native_screen_recorder_get_file_path(native_screen_recorder_t screen_recorder) {
  return nativeapi::capi::WithHandle<nativeapi::ScreenRecorder, char*>(screen_recorder, "native_screen_recorder_get_file_path", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetFilePath()); });
}

void native_screen_recorder_free(native_screen_recorder_t screen_recorder) { nativeapi::capi::Release(screen_recorder); }

native_listener_id_t native_screen_recorder_add_listener(native_screen_recorder_t screen_recorder, native_screen_recording_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ScreenRecorder>(screen_recorder);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::ScreenRecordingEvent, native_screen_recording_event_t, to_c_screen_recording_event, free_c_screen_recording_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_screen_recorder_add_listener_async(native_screen_recorder_t screen_recorder, native_screen_recording_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ScreenRecorder>(screen_recorder);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::ScreenRecordingEvent, native_screen_recording_event_t, to_c_screen_recording_event, free_c_screen_recording_event>(*self, callback, std::move(holder), [](const nativeapi::ScreenRecordingEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_screen_recorder_remove_listener(native_screen_recorder_t screen_recorder, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ScreenRecorder>(screen_recorder);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool to_c_screen_recording_event(const nativeapi::ScreenRecordingEvent& event, native_screen_recording_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_screen_recording_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::ScreenRecordingStartedEvent*>(&event)) {
    out->type = NATIVE_SCREEN_RECORDING_EVENT_TYPE_STARTED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ScreenRecordingCompletedEvent*>(&event)) {
    out->type = NATIVE_SCREEN_RECORDING_EVENT_TYPE_COMPLETED;
    out->data.completed.file_path = to_c_str(typed->GetFilePath());
    out->data.completed.duration = typed->GetDuration();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ScreenRecordingCancelledEvent*>(&event)) {
    out->type = NATIVE_SCREEN_RECORDING_EVENT_TYPE_CANCELLED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ScreenRecordingFailedEvent*>(&event)) {
    out->type = NATIVE_SCREEN_RECORDING_EVENT_TYPE_FAILED;
    out->data.failed.message = to_c_str(typed->GetMessage());
    return true;
  }
  return false;
}

void free_c_screen_recording_event(native_screen_recording_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_SCREEN_RECORDING_EVENT_TYPE_COMPLETED) {
    free_c_str(value->data.completed.file_path);
    value->data.completed.file_path = nullptr;
  }
  if (value->type == NATIVE_SCREEN_RECORDING_EVENT_TYPE_FAILED) {
    free_c_str(value->data.failed.message);
    value->data.failed.message = nullptr;
  }
}

