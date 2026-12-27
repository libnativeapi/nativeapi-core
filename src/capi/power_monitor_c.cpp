// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "power_monitor_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../power_monitor.h"

bool native_power_monitor_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_power_monitor_is_supported", false, [&]() -> bool { return nativeapi::PowerMonitor::GetInstance().IsSupported(); });
}

int native_power_monitor_get_battery_level(void) {
  return nativeapi::capi::Call<int>("native_power_monitor_get_battery_level", 0, [&]() -> int { return nativeapi::PowerMonitor::GetInstance().GetBatteryLevel(); });
}

native_battery_state_t native_power_monitor_get_battery_state(void) {
  return nativeapi::capi::Call<native_battery_state_t>("native_power_monitor_get_battery_state", static_cast<native_battery_state_t>(NATIVE_BATTERY_STATE_UNKNOWN), [&]() -> native_battery_state_t { return to_c_battery_state(nativeapi::PowerMonitor::GetInstance().GetBatteryState()); });
}

bool native_power_monitor_is_power_save_mode(void) {
  return nativeapi::capi::Call<bool>("native_power_monitor_is_power_save_mode", false, [&]() -> bool { return nativeapi::PowerMonitor::GetInstance().IsPowerSaveMode(); });
}

native_thermal_state_t native_power_monitor_get_thermal_state(void) {
  return nativeapi::capi::Call<native_thermal_state_t>("native_power_monitor_get_thermal_state", static_cast<native_thermal_state_t>(NATIVE_THERMAL_STATE_UNKNOWN), [&]() -> native_thermal_state_t { return to_c_thermal_state(nativeapi::PowerMonitor::GetInstance().GetThermalState()); });
}

native_listener_id_t native_power_monitor_add_listener(native_power_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::PowerEvent, native_power_event_t, to_c_power_event, free_c_power_event>(nativeapi::PowerMonitor::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_power_monitor_add_listener_async(native_power_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::PowerEvent, native_power_event_t, to_c_power_event, free_c_power_event>(nativeapi::PowerMonitor::GetInstance(), callback, std::move(holder), [](const nativeapi::PowerEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_power_monitor_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::PowerMonitor::GetInstance(), listener_id);
}

bool to_c_power_event(const nativeapi::PowerEvent& event, native_power_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_power_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::PowerBatteryChangedEvent*>(&event)) {
    out->type = NATIVE_POWER_EVENT_TYPE_BATTERY_CHANGED;
    out->data.battery_changed.battery_level = typed->GetBatteryLevel();
    out->data.battery_changed.battery_state = to_c_battery_state(typed->GetBatteryState());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::PowerSaveModeChangedEvent*>(&event)) {
    out->type = NATIVE_POWER_EVENT_TYPE_SAVE_MODE_CHANGED;
    out->data.save_mode_changed.is_power_save_mode = typed->GetIsPowerSaveMode();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::PowerThermalStateChangedEvent*>(&event)) {
    out->type = NATIVE_POWER_EVENT_TYPE_THERMAL_STATE_CHANGED;
    out->data.thermal_state_changed.thermal_state = to_c_thermal_state(typed->GetThermalState());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::SystemSuspendedEvent*>(&event)) {
    out->type = NATIVE_POWER_EVENT_TYPE_SYSTEM_SUSPENDED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::SystemResumedEvent*>(&event)) {
    out->type = NATIVE_POWER_EVENT_TYPE_SYSTEM_RESUMED;
    (void)typed;
    return true;
  }
  return false;
}

void free_c_power_event(native_power_event_t* value) {
  if (!value) {
    return;
  }
}

