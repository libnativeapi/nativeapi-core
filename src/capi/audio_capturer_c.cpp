// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "audio_capturer_c.h"

#include <cstdio>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "string_utils_c.h"
#include "user_data.h"
#include "../foundation/log.h"
#include "event_delivery.h"
#include "../foundation/handle_table.h"
#include "../image.h"
#include "image_c.h"
#include "../audio_capturer.h"

unsigned long native_running_application_get_process_id(native_running_application_t running_application) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::RunningApplication>(running_application);
  if (!self) {
    return 0;
  }
  try {
    return self->GetProcessId();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_running_application_get_process_id: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_running_application_get_process_id: unexpected exception");
    return 0;
  }
}

char* native_running_application_get_identifier(native_running_application_t running_application) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::RunningApplication>(running_application);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetIdentifier());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_running_application_get_identifier: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_running_application_get_identifier: unexpected exception");
    return nullptr;
  }
}

char* native_running_application_get_name(native_running_application_t running_application) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::RunningApplication>(running_application);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetName());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_running_application_get_name: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_running_application_get_name: unexpected exception");
    return nullptr;
  }
}

native_image_t native_running_application_get_icon(native_running_application_t running_application) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::RunningApplication>(running_application);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetIcon());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_running_application_get_icon: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_running_application_get_icon: unexpected exception");
    return 0;
  }
}

bool native_running_application_is_frontmost(native_running_application_t running_application) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::RunningApplication>(running_application);
  if (!self) {
    return false;
  }
  try {
    return self->IsFrontmost();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_running_application_is_frontmost: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_running_application_is_frontmost: unexpected exception");
    return false;
  }
}

void native_running_application_free(native_running_application_t running_application) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(running_application);
}

void native_running_application_list_free(native_running_application_list_t* list) {
  if (!list || !list->running_applications) {
    return;
  }
  for (long i = 0; i < list->count; ++i) {
    nativeapi::HandleTable::GetInstance().Release(list->running_applications[i]);
  }
  delete[] list->running_applications;
  list->running_applications = nullptr;
  list->count = 0;
}

void native_running_application_list_release(native_running_application_list_t* list) {
  if (!list) {
    return;
  }
  delete[] list->running_applications;
  list->running_applications = nullptr;
  list->count = 0;
}

native_audio_capturer_t native_audio_capturer_create(void) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::AudioCapturer>());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_create: unexpected exception");
    return 0;
  }
}

bool native_audio_capturer_is_supported(void) {
  try {
    return nativeapi::AudioCapturer::IsSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_is_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_is_supported: unexpected exception");
    return false;
  }
}

bool native_audio_capturer_is_application_capture_supported(void) {
  try {
    return nativeapi::AudioCapturer::IsApplicationCaptureSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_is_application_capture_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_is_application_capture_supported: unexpected exception");
    return false;
  }
}

bool native_audio_capturer_is_own_audio_exclusion_supported(void) {
  try {
    return nativeapi::AudioCapturer::IsOwnAudioExclusionSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_is_own_audio_exclusion_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_is_own_audio_exclusion_supported: unexpected exception");
    return false;
  }
}

native_running_application_list_t native_audio_capturer_get_running_applications(void) {
  try {
    const auto items = nativeapi::AudioCapturer::GetRunningApplications();
    native_running_application_list_t list = {};
    if (items.empty()) {
      return list;
    }
    list.running_applications = new (std::nothrow) native_running_application_t[items.size()]();
    if (!list.running_applications) {
      return list;
    }
    size_t inserted = 0;
    try {
      for (size_t i = 0; i < items.size(); ++i) {
        list.running_applications[i] = nativeapi::HandleTable::GetInstance().Insert(items[i]);
        ++inserted;
      }
    } catch (...) {
      for (size_t i = 0; i < inserted; ++i) {
        nativeapi::HandleTable::GetInstance().Release(list.running_applications[i]);
      }
      delete[] list.running_applications;
      list.running_applications = nullptr;
      list.count = 0;
      throw;
    }
    list.count = static_cast<long>(items.size());
    return list;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_get_running_applications: unexpected exception: " << e.what());
    native_running_application_list_t empty = {};
    return empty;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_get_running_applications: unexpected exception");
    native_running_application_list_t empty = {};
    return empty;
  }
}

bool native_audio_capturer_start(native_audio_capturer_t audio_capturer, unsigned long process_id, bool exclude_own_audio) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioCapturer>(audio_capturer);
  if (!self) {
    return false;
  }
  try {
    return self->Start(process_id, exclude_own_audio);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_start: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_start: unexpected exception");
    return false;
  }
}

bool native_audio_capturer_pause(native_audio_capturer_t audio_capturer) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioCapturer>(audio_capturer);
  if (!self) {
    return false;
  }
  try {
    return self->Pause();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_pause: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_pause: unexpected exception");
    return false;
  }
}

bool native_audio_capturer_resume(native_audio_capturer_t audio_capturer) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioCapturer>(audio_capturer);
  if (!self) {
    return false;
  }
  try {
    return self->Resume();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_resume: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_resume: unexpected exception");
    return false;
  }
}

bool native_audio_capturer_stop(native_audio_capturer_t audio_capturer) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioCapturer>(audio_capturer);
  if (!self) {
    return false;
  }
  try {
    return self->Stop();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_stop: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_stop: unexpected exception");
    return false;
  }
}

bool native_audio_capturer_is_active(native_audio_capturer_t audio_capturer) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioCapturer>(audio_capturer);
  if (!self) {
    return false;
  }
  try {
    return self->IsActive();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_is_active: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_is_active: unexpected exception");
    return false;
  }
}

bool native_audio_capturer_is_paused(native_audio_capturer_t audio_capturer) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioCapturer>(audio_capturer);
  if (!self) {
    return false;
  }
  try {
    return self->IsPaused();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_is_paused: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_audio_capturer_is_paused: unexpected exception");
    return false;
  }
}

void native_audio_capturer_free(native_audio_capturer_t audio_capturer) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(audio_capturer);
}

native_listener_id_t native_audio_capturer_add_listener(native_audio_capturer_t audio_capturer, native_audio_capture_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) {
    return 0;
  }
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioCapturer>(audio_capturer);
  if (!self) {
    return 0;
  }
  try {
    return static_cast<native_listener_id_t>(self->AddListener<nativeapi::AudioCaptureEvent>(
        [callback, holder](const nativeapi::AudioCaptureEvent& event) {
          if (holder->revoked()) return;
          native_audio_capture_event_t c_event = {};
          struct EventGuard {
            native_audio_capture_event_t* value;
            ~EventGuard() { free_c_audio_capture_event(value); }
          } guard{&c_event};
          if (!to_c_audio_capture_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

native_listener_id_t native_audio_capturer_add_listener_async(native_audio_capturer_t audio_capturer, native_audio_capture_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) return 0;
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioCapturer>(audio_capturer);
  if (!self) {
    return 0;
  }
  try {
    auto registration = std::make_shared<nativeapi::capi::EventDeliveryRegistration>(holder);
    return static_cast<native_listener_id_t>(nativeapi::detail::EventListenerDispatch::AddListener<nativeapi::AudioCaptureEvent>(*self,
        [callback, registration](const nativeapi::AudioCaptureEvent& event) {
          if (registration->context->holder->revoked()) return;
          std::shared_ptr<nativeapi::EventRequest> request;
          auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
          native_event_delivery_t delivery = 0;
          try {
            auto payload = std::shared_ptr<native_audio_capture_event_t>(new native_audio_capture_event_t{}, [](native_audio_capture_event_t* value) { free_c_audio_capture_event(value); delete value; });
            if (!to_c_audio_capture_event(event, payload.get())) { if (request) request->Cancel(); return; }
            auto* event_pointer = payload.get();
            auto lease = std::make_shared<nativeapi::capi::EventDelivery>(registration->context, std::move(payload), std::move(vote));
            delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
            callback(event_pointer, delivery, registration->context->holder->get());
          } catch (...) {
            if (request) request->Cancel();
            if (delivery) native_event_delivery_complete(delivery, false);
          }
        }, registration->context->active));
  } catch (...) {
    return 0;
  }
}

bool native_audio_capturer_remove_listener(native_audio_capturer_t audio_capturer, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::AudioCapturer>(audio_capturer);
  if (!self) {
    return false;
  }
  try {
    return self->RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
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

