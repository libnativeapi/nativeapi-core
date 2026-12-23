// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "keyboard_monitor_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/keyboard.h"
#include "keyboard_c.h"
#include "../keyboard_monitor.h"

native_keyboard_monitor_t native_keyboard_monitor_create(void) {
  return nativeapi::capi::Call<native_keyboard_monitor_t>("native_keyboard_monitor_create", 0, [&]() -> native_keyboard_monitor_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::KeyboardMonitor>()); });
}

void native_keyboard_monitor_start(native_keyboard_monitor_t keyboard_monitor) {
  nativeapi::capi::WithHandleVoid<nativeapi::KeyboardMonitor>(keyboard_monitor, "native_keyboard_monitor_start", [&](const auto& self) { self->Start(); });
}

void native_keyboard_monitor_stop(native_keyboard_monitor_t keyboard_monitor) {
  nativeapi::capi::WithHandleVoid<nativeapi::KeyboardMonitor>(keyboard_monitor, "native_keyboard_monitor_stop", [&](const auto& self) { self->Stop(); });
}

bool native_keyboard_monitor_is_monitoring(native_keyboard_monitor_t keyboard_monitor) {
  return nativeapi::capi::WithHandle<nativeapi::KeyboardMonitor, bool>(keyboard_monitor, "native_keyboard_monitor_is_monitoring", false, [&](const auto& self) -> bool { return self->IsMonitoring(); });
}

void native_keyboard_monitor_free(native_keyboard_monitor_t keyboard_monitor) { nativeapi::capi::Release(keyboard_monitor); }

native_listener_id_t native_keyboard_monitor_add_listener(native_keyboard_monitor_t keyboard_monitor, native_keyboard_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::KeyboardMonitor>(keyboard_monitor);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::KeyboardEvent, native_keyboard_event_t, to_c_keyboard_event, free_c_keyboard_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_keyboard_monitor_add_listener_async(native_keyboard_monitor_t keyboard_monitor, native_keyboard_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::KeyboardMonitor>(keyboard_monitor);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::KeyboardEvent, native_keyboard_event_t, to_c_keyboard_event, free_c_keyboard_event>(*self, callback, std::move(holder), [](const nativeapi::KeyboardEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_keyboard_monitor_remove_listener(native_keyboard_monitor_t keyboard_monitor, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::KeyboardMonitor>(keyboard_monitor);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

