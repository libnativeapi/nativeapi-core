// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "sensor_manager_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../sensor_manager.h"

bool native_sensor_manager_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_sensor_manager_is_supported", false, [&]() -> bool { return nativeapi::SensorManager::GetInstance().IsSupported(); });
}

bool native_sensor_manager_is_sensor_available(native_sensor_type_t type) {
  return nativeapi::capi::Call<bool>("native_sensor_manager_is_sensor_available", false, [&]() -> bool { return nativeapi::SensorManager::GetInstance().IsSensorAvailable(to_cpp_sensor_type(type)); });
}

bool native_sensor_manager_start_sensor(native_sensor_type_t type, native_sensor_sampling_rate_t rate) {
  return nativeapi::capi::Call<bool>("native_sensor_manager_start_sensor", false, [&]() -> bool { return nativeapi::SensorManager::GetInstance().StartSensor(to_cpp_sensor_type(type), to_cpp_sensor_sampling_rate(rate)); });
}

bool native_sensor_manager_stop_sensor(native_sensor_type_t type) {
  return nativeapi::capi::Call<bool>("native_sensor_manager_stop_sensor", false, [&]() -> bool { return nativeapi::SensorManager::GetInstance().StopSensor(to_cpp_sensor_type(type)); });
}

void native_sensor_manager_stop_all_sensors(void) {
  nativeapi::capi::CallVoid("native_sensor_manager_stop_all_sensors", [&]() { nativeapi::SensorManager::GetInstance().StopAllSensors(); });
}

bool native_sensor_manager_is_sensor_active(native_sensor_type_t type) {
  return nativeapi::capi::Call<bool>("native_sensor_manager_is_sensor_active", false, [&]() -> bool { return nativeapi::SensorManager::GetInstance().IsSensorActive(to_cpp_sensor_type(type)); });
}

bool native_sensor_manager_set_proximity_screen_off_enabled(bool is_enabled) {
  return nativeapi::capi::Call<bool>("native_sensor_manager_set_proximity_screen_off_enabled", false, [&]() -> bool { return nativeapi::SensorManager::GetInstance().SetProximityScreenOffEnabled(is_enabled); });
}

bool native_sensor_manager_is_proximity_screen_off_enabled(void) {
  return nativeapi::capi::Call<bool>("native_sensor_manager_is_proximity_screen_off_enabled", false, [&]() -> bool { return nativeapi::SensorManager::GetInstance().IsProximityScreenOffEnabled(); });
}

native_listener_id_t native_sensor_manager_add_listener(native_sensor_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::SensorEvent, native_sensor_event_t, to_c_sensor_event, free_c_sensor_event>(nativeapi::SensorManager::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_sensor_manager_add_listener_async(native_sensor_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::SensorEvent, native_sensor_event_t, to_c_sensor_event, free_c_sensor_event>(nativeapi::SensorManager::GetInstance(), callback, std::move(holder), [](const nativeapi::SensorEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_sensor_manager_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::SensorManager::GetInstance(), listener_id);
}

bool to_c_sensor_event(const nativeapi::SensorEvent& event, native_sensor_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_sensor_event_t{};
  out->sensor_type = to_c_sensor_type(event.GetSensorType());
  out->sensor_timestamp_ns = event.GetSensorTimestampNs();
  if (const auto* typed = dynamic_cast<const nativeapi::SensorVectorEvent*>(&event)) {
    out->type = NATIVE_SENSOR_EVENT_TYPE_VECTOR;
    out->data.vector.x = typed->GetX();
    out->data.vector.y = typed->GetY();
    out->data.vector.z = typed->GetZ();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::SensorProximityEvent*>(&event)) {
    out->type = NATIVE_SENSOR_EVENT_TYPE_PROXIMITY;
    out->data.proximity.is_near = typed->GetIsNear();
    out->data.proximity.distance_cm = typed->GetDistanceCm();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::SensorScalarEvent*>(&event)) {
    out->type = NATIVE_SENSOR_EVENT_TYPE_SCALAR;
    out->data.scalar.value = typed->GetValue();
    return true;
  }
  return false;
}

void free_c_sensor_event(native_sensor_event_t* value) {
  if (!value) {
    return;
  }
}

