// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "network_monitor_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../network_monitor.h"

void native_network_state_free(native_network_state_t* value) { (void)value; }

void native_network_transport_list_free(native_network_transport_list_t* list) { nativeapi::capi::FreeEnumList(list); }

bool native_network_monitor_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_network_monitor_is_supported", false, [&]() -> bool { return nativeapi::NetworkMonitor::GetInstance().IsSupported(); });
}

native_network_state_t native_network_monitor_get_state(void) {
  return nativeapi::capi::Call<native_network_state_t>("native_network_monitor_get_state", native_network_state_t{}, [&]() -> native_network_state_t { return to_c_network_state(nativeapi::NetworkMonitor::GetInstance().GetState()); });
}

native_network_transport_list_t native_network_monitor_get_active_transports(void) {
  return nativeapi::capi::Call<native_network_transport_list_t>("native_network_monitor_get_active_transports", native_network_transport_list_t{}, [&]() -> native_network_transport_list_t { return to_c_NetworkTransport_list(nativeapi::NetworkMonitor::GetInstance().GetActiveTransports()); });
}

bool native_network_monitor_is_online(void) {
  return nativeapi::capi::Call<bool>("native_network_monitor_is_online", false, [&]() -> bool { return nativeapi::NetworkMonitor::GetInstance().IsOnline(); });
}

bool native_network_monitor_is_metered(void) {
  return nativeapi::capi::Call<bool>("native_network_monitor_is_metered", false, [&]() -> bool { return nativeapi::NetworkMonitor::GetInstance().IsMetered(); });
}

bool native_network_monitor_is_constrained(void) {
  return nativeapi::capi::Call<bool>("native_network_monitor_is_constrained", false, [&]() -> bool { return nativeapi::NetworkMonitor::GetInstance().IsConstrained(); });
}

native_listener_id_t native_network_monitor_add_listener(native_network_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::NetworkEvent, native_network_event_t, to_c_network_event, free_c_network_event>(nativeapi::NetworkMonitor::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_network_monitor_add_listener_async(native_network_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::NetworkEvent, native_network_event_t, to_c_network_event, free_c_network_event>(nativeapi::NetworkMonitor::GetInstance(), callback, std::move(holder), [](const nativeapi::NetworkEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_network_monitor_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::NetworkMonitor::GetInstance(), listener_id);
}

bool to_c_network_event(const nativeapi::NetworkEvent& event, native_network_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_network_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::NetworkChangedEvent*>(&event)) {
    out->type = NATIVE_NETWORK_EVENT_TYPE_CHANGED;
    out->data.changed.state = to_c_network_state(typed->GetState());
    return true;
  }
  return false;
}

void free_c_network_event(native_network_event_t* value) {
  if (!value) {
    return;
  }
}

