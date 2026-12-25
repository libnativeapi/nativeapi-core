// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "bluetooth_le_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../bluetooth_le.h"

char* native_ble_peripheral_get_identifier(native_ble_peripheral_t ble_peripheral) {
  return nativeapi::capi::WithHandle<nativeapi::BlePeripheral, char*>(ble_peripheral, "native_ble_peripheral_get_identifier", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetIdentifier()); });
}

char* native_ble_peripheral_get_name(native_ble_peripheral_t ble_peripheral) {
  return nativeapi::capi::WithHandle<nativeapi::BlePeripheral, char*>(ble_peripheral, "native_ble_peripheral_get_name", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetName()); });
}

int native_ble_peripheral_get_rssi(native_ble_peripheral_t ble_peripheral) {
  return nativeapi::capi::WithHandle<nativeapi::BlePeripheral, int>(ble_peripheral, "native_ble_peripheral_get_rssi", 0, [&](const auto& self) -> int { return self->GetRssi(); });
}

native_ble_connection_state_t native_ble_peripheral_get_connection_state(native_ble_peripheral_t ble_peripheral) {
  return nativeapi::capi::WithHandle<nativeapi::BlePeripheral, native_ble_connection_state_t>(ble_peripheral, "native_ble_peripheral_get_connection_state", static_cast<native_ble_connection_state_t>(NATIVE_BLE_CONNECTION_STATE_DISCONNECTED), [&](const auto& self) -> native_ble_connection_state_t { return to_c_ble_connection_state(self->GetConnectionState()); });
}

int native_ble_peripheral_get_mtu(native_ble_peripheral_t ble_peripheral) {
  return nativeapi::capi::WithHandle<nativeapi::BlePeripheral, int>(ble_peripheral, "native_ble_peripheral_get_mtu", 0, [&](const auto& self) -> int { return self->GetMtu(); });
}

void native_ble_peripheral_connect(native_ble_peripheral_t ble_peripheral, native_ble_peripheral_connect_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::BlePeripheral>(ble_peripheral, "native_ble_peripheral_connect", [&](const auto& self) {
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    self->Connect(callback_cpp);
  });
}

void native_ble_peripheral_disconnect(native_ble_peripheral_t ble_peripheral) {
  nativeapi::capi::WithHandleVoid<nativeapi::BlePeripheral>(ble_peripheral, "native_ble_peripheral_disconnect", [&](const auto& self) { self->Disconnect(); });
}

void native_ble_peripheral_discover_services(native_ble_peripheral_t ble_peripheral, native_ble_peripheral_discover_services_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::BlePeripheral>(ble_peripheral, "native_ble_peripheral_discover_services", [&](const auto& self) {
    std::function<void(bool, std::vector<std::string>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::vector<std::string> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            native_string_list_t arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_string_list_free(&value->arg1);
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = to_c_string_list(arg1);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, &payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    self->DiscoverServices(callback_cpp);
  });
}

void native_ble_peripheral_discover_characteristics(native_ble_peripheral_t ble_peripheral, const char* service_uuid, native_ble_peripheral_discover_characteristics_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::BlePeripheral>(ble_peripheral, "native_ble_peripheral_discover_characteristics", [&](const auto& self) {
    std::function<void(bool, std::vector<std::string>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::vector<std::string> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            native_string_list_t arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_string_list_free(&value->arg1);
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = to_c_string_list(arg1);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, &payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    self->DiscoverCharacteristics(std::string(service_uuid ? service_uuid : ""), callback_cpp);
  });
}

void native_ble_peripheral_read_characteristic_base64(native_ble_peripheral_t ble_peripheral, const char* service_uuid, const char* characteristic_uuid, native_ble_peripheral_read_characteristic_base64_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::BlePeripheral>(ble_peripheral, "native_ble_peripheral_read_characteristic_base64", [&](const auto& self) {
    std::function<void(bool, std::string)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::string arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            char* arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            free_c_str(value->arg1);
            value->arg1 = nullptr;
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = to_c_str(arg1);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    self->ReadCharacteristicBase64(std::string(service_uuid ? service_uuid : ""), std::string(characteristic_uuid ? characteristic_uuid : ""), callback_cpp);
  });
}

void native_ble_peripheral_write_characteristic_base64(native_ble_peripheral_t ble_peripheral, const char* service_uuid, const char* characteristic_uuid, const char* value_base64, bool with_response, native_ble_peripheral_write_characteristic_base64_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::BlePeripheral>(ble_peripheral, "native_ble_peripheral_write_characteristic_base64", [&](const auto& self) {
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    self->WriteCharacteristicBase64(std::string(service_uuid ? service_uuid : ""), std::string(characteristic_uuid ? characteristic_uuid : ""), std::string(value_base64 ? value_base64 : ""), with_response, callback_cpp);
  });
}

void native_ble_peripheral_set_characteristic_notification(native_ble_peripheral_t ble_peripheral, const char* service_uuid, const char* characteristic_uuid, bool enabled, native_ble_peripheral_set_characteristic_notification_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::BlePeripheral>(ble_peripheral, "native_ble_peripheral_set_characteristic_notification", [&](const auto& self) {
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    self->SetCharacteristicNotification(std::string(service_uuid ? service_uuid : ""), std::string(characteristic_uuid ? characteristic_uuid : ""), enabled, callback_cpp);
  });
}

void native_ble_peripheral_free(native_ble_peripheral_t ble_peripheral) { nativeapi::capi::Release(ble_peripheral); }
void native_ble_peripheral_list_free(native_ble_peripheral_list_t* list) { nativeapi::capi::FreeHandleList<native_ble_peripheral_list_t, native_ble_peripheral_t, &native_ble_peripheral_list_t::ble_peripherals>(list); }
void native_ble_peripheral_list_release(native_ble_peripheral_list_t* list) { nativeapi::capi::ReleaseHandleList<native_ble_peripheral_list_t, native_ble_peripheral_t, &native_ble_peripheral_list_t::ble_peripherals>(list); }

native_listener_id_t native_ble_peripheral_add_listener(native_ble_peripheral_t ble_peripheral, native_ble_peripheral_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::BlePeripheral>(ble_peripheral);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::BlePeripheralEvent, native_ble_peripheral_event_t, to_c_ble_peripheral_event, free_c_ble_peripheral_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_ble_peripheral_add_listener_async(native_ble_peripheral_t ble_peripheral, native_ble_peripheral_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::BlePeripheral>(ble_peripheral);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::BlePeripheralEvent, native_ble_peripheral_event_t, to_c_ble_peripheral_event, free_c_ble_peripheral_event>(*self, callback, std::move(holder), [](const nativeapi::BlePeripheralEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_ble_peripheral_remove_listener(native_ble_peripheral_t ble_peripheral, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::BlePeripheral>(ble_peripheral);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool native_ble_central_manager_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_ble_central_manager_is_supported", false, [&]() -> bool { return nativeapi::BleCentralManager::GetInstance().IsSupported(); });
}

native_ble_adapter_state_t native_ble_central_manager_get_state(void) {
  return nativeapi::capi::Call<native_ble_adapter_state_t>("native_ble_central_manager_get_state", static_cast<native_ble_adapter_state_t>(NATIVE_BLE_ADAPTER_STATE_UNKNOWN), [&]() -> native_ble_adapter_state_t { return to_c_ble_adapter_state(nativeapi::BleCentralManager::GetInstance().GetState()); });
}

bool native_ble_central_manager_start_scan(native_string_list_t service_uuids) {
  return nativeapi::capi::Call<bool>("native_ble_central_manager_start_scan", false, [&]() -> bool {
    std::vector<std::string> service_uuids_cpp;
    for (long i = 0; i < service_uuids.count; ++i) {
      service_uuids_cpp.emplace_back(service_uuids.items[i] ? service_uuids.items[i] : "");
    }
    return nativeapi::BleCentralManager::GetInstance().StartScan(service_uuids_cpp);
  });
}

void native_ble_central_manager_stop_scan(void) {
  nativeapi::capi::CallVoid("native_ble_central_manager_stop_scan", [&]() { nativeapi::BleCentralManager::GetInstance().StopScan(); });
}

bool native_ble_central_manager_is_scanning(void) {
  return nativeapi::capi::Call<bool>("native_ble_central_manager_is_scanning", false, [&]() -> bool { return nativeapi::BleCentralManager::GetInstance().IsScanning(); });
}

native_ble_peripheral_t native_ble_central_manager_get_peripheral(const char* identifier) {
  return nativeapi::capi::Call<native_ble_peripheral_t>("native_ble_central_manager_get_peripheral", 0, [&]() -> native_ble_peripheral_t { return nativeapi::capi::Insert(nativeapi::BleCentralManager::GetInstance().GetPeripheral(std::string(identifier ? identifier : ""))); });
}

native_ble_peripheral_list_t native_ble_central_manager_get_connected_peripherals(void) {
  return nativeapi::capi::Call<native_ble_peripheral_list_t>("native_ble_central_manager_get_connected_peripherals", native_ble_peripheral_list_t{}, [&]() -> native_ble_peripheral_list_t { return nativeapi::capi::MakeSharedHandleList<native_ble_peripheral_list_t, native_ble_peripheral_t, &native_ble_peripheral_list_t::ble_peripherals>(nativeapi::BleCentralManager::GetInstance().GetConnectedPeripherals()); });
}

native_listener_id_t native_ble_central_manager_add_listener(native_ble_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::BleEvent, native_ble_event_t, to_c_ble_event, free_c_ble_event>(nativeapi::BleCentralManager::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_ble_central_manager_add_listener_async(native_ble_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::BleEvent, native_ble_event_t, to_c_ble_event, free_c_ble_event>(nativeapi::BleCentralManager::GetInstance(), callback, std::move(holder), [](const nativeapi::BleEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_ble_central_manager_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::BleCentralManager::GetInstance(), listener_id);
}

bool to_c_ble_peripheral_event(const nativeapi::BlePeripheralEvent& event, native_ble_peripheral_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_ble_peripheral_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::BleConnectionStateChangedEvent*>(&event)) {
    out->type = NATIVE_BLE_PERIPHERAL_EVENT_TYPE_BLE_CONNECTION_STATE_CHANGED;
    out->data.ble_connection_state_changed.state = to_c_ble_connection_state(typed->GetState());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::BleCharacteristicChangedEvent*>(&event)) {
    out->type = NATIVE_BLE_PERIPHERAL_EVENT_TYPE_BLE_CHARACTERISTIC_CHANGED;
    out->data.ble_characteristic_changed.service_uuid = to_c_str(typed->GetServiceUuid());
    out->data.ble_characteristic_changed.characteristic_uuid = to_c_str(typed->GetCharacteristicUuid());
    out->data.ble_characteristic_changed.value_base64 = to_c_str(typed->GetValueBase64());
    return true;
  }
  return false;
}

void free_c_ble_peripheral_event(native_ble_peripheral_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_BLE_PERIPHERAL_EVENT_TYPE_BLE_CHARACTERISTIC_CHANGED) {
    free_c_str(value->data.ble_characteristic_changed.service_uuid);
    value->data.ble_characteristic_changed.service_uuid = nullptr;
    free_c_str(value->data.ble_characteristic_changed.characteristic_uuid);
    value->data.ble_characteristic_changed.characteristic_uuid = nullptr;
    free_c_str(value->data.ble_characteristic_changed.value_base64);
    value->data.ble_characteristic_changed.value_base64 = nullptr;
  }
}

bool to_c_ble_event(const nativeapi::BleEvent& event, native_ble_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_ble_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::BleStateChangedEvent*>(&event)) {
    out->type = NATIVE_BLE_EVENT_TYPE_STATE_CHANGED;
    out->data.state_changed.state = to_c_ble_adapter_state(typed->GetState());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::BlePeripheralDiscoveredEvent*>(&event)) {
    out->type = NATIVE_BLE_EVENT_TYPE_PERIPHERAL_DISCOVERED;
    out->data.peripheral_discovered.peripheral = nativeapi::HandleTable::GetInstance().Insert(typed->GetPeripheral());
    out->data.peripheral_discovered.rssi = typed->GetRssi();
    out->data.peripheral_discovered.service_uuids = to_c_string_list(typed->GetServiceUuids());
    return true;
  }
  return false;
}

void free_c_ble_event(native_ble_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_BLE_EVENT_TYPE_PERIPHERAL_DISCOVERED) {
    nativeapi::HandleTable::GetInstance().Release(value->data.peripheral_discovered.peripheral);
    value->data.peripheral_discovered.peripheral = 0;
    native_string_list_free(&value->data.peripheral_discovered.service_uuids);
  }
}

