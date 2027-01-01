// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "timer_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../timer.h"

native_timer_t native_timer_create(void) {
  return nativeapi::capi::Call<native_timer_t>("native_timer_create", 0, [&]() -> native_timer_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::Timer>()); });
}

bool native_timer_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_timer_is_supported", false, [&]() -> bool { return nativeapi::Timer::IsSupported(); });
}

native_timer_id_t native_timer_get_id(native_timer_t timer) {
  return nativeapi::capi::WithHandle<nativeapi::Timer, native_timer_id_t>(timer, "native_timer_get_id", 0, [&](const auto& self) -> native_timer_id_t { return self->GetId(); });
}

void native_timer_set_interval(native_timer_t timer, double interval_ms) {
  nativeapi::capi::WithHandleVoid<nativeapi::Timer>(timer, "native_timer_set_interval", [&](const auto& self) { self->SetInterval(interval_ms); });
}

double native_timer_get_interval(native_timer_t timer) {
  return nativeapi::capi::WithHandle<nativeapi::Timer, double>(timer, "native_timer_get_interval", 0, [&](const auto& self) -> double { return self->GetInterval(); });
}

bool native_timer_set_repeating(native_timer_t timer, bool is_repeating) {
  return nativeapi::capi::WithHandle<nativeapi::Timer, bool>(timer, "native_timer_set_repeating", false, [&](const auto& self) -> bool { return self->SetRepeating(is_repeating); });
}

bool native_timer_is_repeating(native_timer_t timer) {
  return nativeapi::capi::WithHandle<nativeapi::Timer, bool>(timer, "native_timer_is_repeating", false, [&](const auto& self) -> bool { return self->IsRepeating(); });
}

bool native_timer_start(native_timer_t timer) {
  return nativeapi::capi::WithHandle<nativeapi::Timer, bool>(timer, "native_timer_start", false, [&](const auto& self) -> bool { return self->Start(); });
}

bool native_timer_stop(native_timer_t timer) {
  return nativeapi::capi::WithHandle<nativeapi::Timer, bool>(timer, "native_timer_stop", false, [&](const auto& self) -> bool { return self->Stop(); });
}

bool native_timer_is_active(native_timer_t timer) {
  return nativeapi::capi::WithHandle<nativeapi::Timer, bool>(timer, "native_timer_is_active", false, [&](const auto& self) -> bool { return self->IsActive(); });
}

void native_timer_free(native_timer_t timer) { nativeapi::capi::Release(timer); }

native_listener_id_t native_timer_add_listener(native_timer_t timer, native_timer_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Timer>(timer);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::TimerEvent, native_timer_event_t, to_c_timer_event, free_c_timer_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_timer_add_listener_async(native_timer_t timer, native_timer_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Timer>(timer);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::TimerEvent, native_timer_event_t, to_c_timer_event, free_c_timer_event>(*self, callback, std::move(holder), [](const nativeapi::TimerEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_timer_remove_listener(native_timer_t timer, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Timer>(timer);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

native_frame_clock_t native_frame_clock_create(void) {
  return nativeapi::capi::Call<native_frame_clock_t>("native_frame_clock_create", 0, [&]() -> native_frame_clock_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::FrameClock>()); });
}

bool native_frame_clock_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_frame_clock_is_supported", false, [&]() -> bool { return nativeapi::FrameClock::IsSupported(); });
}

native_frame_clock_id_t native_frame_clock_get_id(native_frame_clock_t frame_clock) {
  return nativeapi::capi::WithHandle<nativeapi::FrameClock, native_frame_clock_id_t>(frame_clock, "native_frame_clock_get_id", 0, [&](const auto& self) -> native_frame_clock_id_t { return self->GetId(); });
}

bool native_frame_clock_set_frame_rate(native_frame_clock_t frame_clock, double frame_rate) {
  return nativeapi::capi::WithHandle<nativeapi::FrameClock, bool>(frame_clock, "native_frame_clock_set_frame_rate", false, [&](const auto& self) -> bool { return self->SetFrameRate(frame_rate); });
}

double native_frame_clock_get_frame_rate(native_frame_clock_t frame_clock) {
  return nativeapi::capi::WithHandle<nativeapi::FrameClock, double>(frame_clock, "native_frame_clock_get_frame_rate", 0, [&](const auto& self) -> double { return self->GetFrameRate(); });
}

double native_frame_clock_get_interval(native_frame_clock_t frame_clock) {
  return nativeapi::capi::WithHandle<nativeapi::FrameClock, double>(frame_clock, "native_frame_clock_get_interval", 0, [&](const auto& self) -> double { return self->GetInterval(); });
}

bool native_frame_clock_start(native_frame_clock_t frame_clock) {
  return nativeapi::capi::WithHandle<nativeapi::FrameClock, bool>(frame_clock, "native_frame_clock_start", false, [&](const auto& self) -> bool { return self->Start(); });
}

bool native_frame_clock_stop(native_frame_clock_t frame_clock) {
  return nativeapi::capi::WithHandle<nativeapi::FrameClock, bool>(frame_clock, "native_frame_clock_stop", false, [&](const auto& self) -> bool { return self->Stop(); });
}

bool native_frame_clock_is_active(native_frame_clock_t frame_clock) {
  return nativeapi::capi::WithHandle<nativeapi::FrameClock, bool>(frame_clock, "native_frame_clock_is_active", false, [&](const auto& self) -> bool { return self->IsActive(); });
}

void native_frame_clock_free(native_frame_clock_t frame_clock) { nativeapi::capi::Release(frame_clock); }

native_listener_id_t native_frame_clock_add_listener(native_frame_clock_t frame_clock, native_frame_clock_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FrameClock>(frame_clock);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::FrameClockEvent, native_frame_clock_event_t, to_c_frame_clock_event, free_c_frame_clock_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_frame_clock_add_listener_async(native_frame_clock_t frame_clock, native_frame_clock_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FrameClock>(frame_clock);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::FrameClockEvent, native_frame_clock_event_t, to_c_frame_clock_event, free_c_frame_clock_event>(*self, callback, std::move(holder), [](const nativeapi::FrameClockEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_frame_clock_remove_listener(native_frame_clock_t frame_clock, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FrameClock>(frame_clock);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool to_c_timer_event(const nativeapi::TimerEvent& event, native_timer_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_timer_event_t{};
  out->timer_id = event.GetTimerId();
  if (const auto* typed = dynamic_cast<const nativeapi::TimerTickEvent*>(&event)) {
    out->type = NATIVE_TIMER_EVENT_TYPE_TICK;
    (void)typed;
    return true;
  }
  return false;
}

void free_c_timer_event(native_timer_event_t* value) {
  if (!value) {
    return;
  }
}

bool to_c_frame_clock_event(const nativeapi::FrameClockEvent& event, native_frame_clock_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_frame_clock_event_t{};
  out->frame_clock_id = event.GetFrameClockId();
  out->frame_count = event.GetFrameCount();
  out->delta_seconds = event.GetDeltaSeconds();
  if (const auto* typed = dynamic_cast<const nativeapi::FrameClockTickEvent*>(&event)) {
    out->type = NATIVE_FRAME_CLOCK_EVENT_TYPE_TICK;
    (void)typed;
    return true;
  }
  return false;
}

void free_c_frame_clock_event(native_frame_clock_event_t* value) {
  if (!value) {
    return;
  }
}

