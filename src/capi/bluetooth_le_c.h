// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
#include "string_utils_c.h"

#if _WIN32
#define FFI_PLUGIN_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#define FFI_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define FFI_PLUGIN_EXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  NATIVE_BLE_ADAPTER_STATE_UNKNOWN = 0,
  NATIVE_BLE_ADAPTER_STATE_UNSUPPORTED = 1,
  NATIVE_BLE_ADAPTER_STATE_UNAUTHORIZED = 2,
  NATIVE_BLE_ADAPTER_STATE_POWERED_OFF = 3,
  NATIVE_BLE_ADAPTER_STATE_POWERED_ON = 4,
} native_ble_adapter_state_t;

typedef enum {
  NATIVE_BLE_CONNECTION_STATE_DISCONNECTED = 0,
  NATIVE_BLE_CONNECTION_STATE_CONNECTING = 1,
  NATIVE_BLE_CONNECTION_STATE_CONNECTED = 2,
  NATIVE_BLE_CONNECTION_STATE_DISCONNECTING = 3,
} native_ble_connection_state_t;

typedef void (*native_ble_peripheral_connect_callback_t)(bool arg0, void* user_data);

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_ble_peripheral_discover_services_callback_t)(bool arg0, const native_string_list_t* arg1, native_event_delivery_t delivery, void* user_data);

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_ble_peripheral_discover_characteristics_callback_t)(bool arg0, const native_string_list_t* arg1, native_event_delivery_t delivery, void* user_data);

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_ble_peripheral_read_characteristic_base64_callback_t)(bool arg0, const char* arg1, native_event_delivery_t delivery, void* user_data);

typedef void (*native_ble_peripheral_write_characteristic_base64_callback_t)(bool arg0, void* user_data);

typedef void (*native_ble_peripheral_set_characteristic_notification_callback_t)(bool arg0, void* user_data);

/// Opaque BlePeripheral handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_BLE_PERIPHERAL rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_ble_peripheral_t;

/// Never refers to a live BlePeripheral.
#define NATIVE_INVALID_BLE_PERIPHERAL ((native_ble_peripheral_t)0)

/// Owning list of BlePeripheral handles.
typedef struct {
  native_ble_peripheral_t* ble_peripherals;
  long count;
} native_ble_peripheral_list_t;

/// Which concrete BlePeripheralEvent arrived.
typedef enum {
  NATIVE_BLE_PERIPHERAL_EVENT_TYPE_BLE_CONNECTION_STATE_CHANGED = 0,
  NATIVE_BLE_PERIPHERAL_EVENT_TYPE_BLE_CHARACTERISTIC_CHANGED = 1,
} native_ble_peripheral_event_type_t;

/// One BlePeripheralEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_ble_peripheral_event_type_t type;
  union {
    struct {
      native_ble_connection_state_t state;
    } ble_connection_state_changed;
    struct {
      char* service_uuid;
      char* characteristic_uuid;
      char* value_base64;
    } ble_characteristic_changed;
  } data;
} native_ble_peripheral_event_t;

typedef void (*native_ble_peripheral_event_callback_t)(const native_ble_peripheral_event_t* event, void* user_data);
typedef void (*native_ble_peripheral_event_callback_t_async)(const native_ble_peripheral_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Which concrete BleEvent arrived.
typedef enum {
  NATIVE_BLE_EVENT_TYPE_STATE_CHANGED = 0,
  NATIVE_BLE_EVENT_TYPE_PERIPHERAL_DISCOVERED = 1,
} native_ble_event_type_t;

/// One BleEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_ble_event_type_t type;
  union {
    struct {
      native_ble_adapter_state_t state;
    } state_changed;
    struct {
      native_ble_peripheral_t peripheral;
      int rssi;
      native_string_list_t service_uuids;
    } peripheral_discovered;
  } data;
} native_ble_event_t;

typedef void (*native_ble_event_callback_t)(const native_ble_event_t* event, void* user_data);
typedef void (*native_ble_event_callback_t_async)(const native_ble_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_ble_peripheral_get_identifier(native_ble_peripheral_t ble_peripheral);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_ble_peripheral_get_name(native_ble_peripheral_t ble_peripheral);

FFI_PLUGIN_EXPORT
int native_ble_peripheral_get_rssi(native_ble_peripheral_t ble_peripheral);

FFI_PLUGIN_EXPORT
native_ble_connection_state_t native_ble_peripheral_get_connection_state(native_ble_peripheral_t ble_peripheral);

FFI_PLUGIN_EXPORT
int native_ble_peripheral_get_mtu(native_ble_peripheral_t ble_peripheral);

FFI_PLUGIN_EXPORT
void native_ble_peripheral_connect(native_ble_peripheral_t ble_peripheral, native_ble_peripheral_connect_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_ble_peripheral_disconnect(native_ble_peripheral_t ble_peripheral);

FFI_PLUGIN_EXPORT
void native_ble_peripheral_discover_services(native_ble_peripheral_t ble_peripheral, native_ble_peripheral_discover_services_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_ble_peripheral_discover_characteristics(native_ble_peripheral_t ble_peripheral, const char* service_uuid, native_ble_peripheral_discover_characteristics_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_ble_peripheral_read_characteristic_base64(native_ble_peripheral_t ble_peripheral, const char* service_uuid, const char* characteristic_uuid, native_ble_peripheral_read_characteristic_base64_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_ble_peripheral_write_characteristic_base64(native_ble_peripheral_t ble_peripheral, const char* service_uuid, const char* characteristic_uuid, const char* value_base64, bool with_response, native_ble_peripheral_write_characteristic_base64_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_ble_peripheral_set_characteristic_notification(native_ble_peripheral_t ble_peripheral, const char* service_uuid, const char* characteristic_uuid, bool enabled, native_ble_peripheral_set_characteristic_notification_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_ble_peripheral_free(native_ble_peripheral_t ble_peripheral);

/// Frees the array and releases every handle it contains.
FFI_PLUGIN_EXPORT
void native_ble_peripheral_list_free(native_ble_peripheral_list_t* list);

/// Frees only the array; the caller takes over the handles.
FFI_PLUGIN_EXPORT
void native_ble_peripheral_list_release(native_ble_peripheral_list_t* list);

/// Registers @p callback for every BlePeripheralEvent this BlePeripheral emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_ble_peripheral_add_listener(native_ble_peripheral_t ble_peripheral, native_ble_peripheral_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_ble_peripheral_add_listener_async(native_ble_peripheral_t ble_peripheral, native_ble_peripheral_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_ble_peripheral_remove_listener(native_ble_peripheral_t ble_peripheral, native_listener_id_t listener_id);

FFI_PLUGIN_EXPORT
bool native_ble_central_manager_is_supported(void);

FFI_PLUGIN_EXPORT
native_ble_adapter_state_t native_ble_central_manager_get_state(void);

FFI_PLUGIN_EXPORT
bool native_ble_central_manager_start_scan(native_string_list_t service_uuids);

FFI_PLUGIN_EXPORT
void native_ble_central_manager_stop_scan(void);

FFI_PLUGIN_EXPORT
bool native_ble_central_manager_is_scanning(void);

/// Caller owns the returned handle; release it with native_ble_peripheral_free().
FFI_PLUGIN_EXPORT
native_ble_peripheral_t native_ble_central_manager_get_peripheral(const char* identifier);

FFI_PLUGIN_EXPORT
native_ble_peripheral_list_t native_ble_central_manager_get_connected_peripherals(void);

/// Registers @p callback for every BleEvent this BleCentralManager emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_ble_central_manager_add_listener(native_ble_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_ble_central_manager_add_listener_async(native_ble_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_ble_central_manager_remove_listener(native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class BlePeripheralEvent;
class BleEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_ble_peripheral_event(const nativeapi::BlePeripheralEvent& event, native_ble_peripheral_event_t* out);
/// Releases everything to_c_ble_peripheral_event() allocated.
void free_c_ble_peripheral_event(native_ble_peripheral_event_t* value);

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_ble_event(const nativeapi::BleEvent& event, native_ble_event_t* out);
/// Releases everything to_c_ble_event() allocated.
void free_c_ble_event(native_ble_event_t* value);

#endif

#ifdef __cplusplus
#include "../bluetooth_le.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_ble_adapter_state_t to_c_ble_adapter_state(nativeapi::BleAdapterState value);
inline nativeapi::BleAdapterState to_cpp_ble_adapter_state(native_ble_adapter_state_t value);
inline native_ble_connection_state_t to_c_ble_connection_state(nativeapi::BleConnectionState value);
inline nativeapi::BleConnectionState to_cpp_ble_connection_state(native_ble_connection_state_t value);

inline native_ble_adapter_state_t to_c_ble_adapter_state(nativeapi::BleAdapterState value) {
  switch (value) {
    case nativeapi::BleAdapterState::Unknown:
      return NATIVE_BLE_ADAPTER_STATE_UNKNOWN;
    case nativeapi::BleAdapterState::Unsupported:
      return NATIVE_BLE_ADAPTER_STATE_UNSUPPORTED;
    case nativeapi::BleAdapterState::Unauthorized:
      return NATIVE_BLE_ADAPTER_STATE_UNAUTHORIZED;
    case nativeapi::BleAdapterState::PoweredOff:
      return NATIVE_BLE_ADAPTER_STATE_POWERED_OFF;
    case nativeapi::BleAdapterState::PoweredOn:
      return NATIVE_BLE_ADAPTER_STATE_POWERED_ON;
    default:
      return NATIVE_BLE_ADAPTER_STATE_UNKNOWN;
  }
}

inline nativeapi::BleAdapterState to_cpp_ble_adapter_state(native_ble_adapter_state_t value) {
  switch (value) {
    case NATIVE_BLE_ADAPTER_STATE_UNKNOWN:
      return nativeapi::BleAdapterState::Unknown;
    case NATIVE_BLE_ADAPTER_STATE_UNSUPPORTED:
      return nativeapi::BleAdapterState::Unsupported;
    case NATIVE_BLE_ADAPTER_STATE_UNAUTHORIZED:
      return nativeapi::BleAdapterState::Unauthorized;
    case NATIVE_BLE_ADAPTER_STATE_POWERED_OFF:
      return nativeapi::BleAdapterState::PoweredOff;
    case NATIVE_BLE_ADAPTER_STATE_POWERED_ON:
      return nativeapi::BleAdapterState::PoweredOn;
    default:
      return static_cast<nativeapi::BleAdapterState>(value);
  }
}

inline native_ble_connection_state_t to_c_ble_connection_state(nativeapi::BleConnectionState value) {
  switch (value) {
    case nativeapi::BleConnectionState::Disconnected:
      return NATIVE_BLE_CONNECTION_STATE_DISCONNECTED;
    case nativeapi::BleConnectionState::Connecting:
      return NATIVE_BLE_CONNECTION_STATE_CONNECTING;
    case nativeapi::BleConnectionState::Connected:
      return NATIVE_BLE_CONNECTION_STATE_CONNECTED;
    case nativeapi::BleConnectionState::Disconnecting:
      return NATIVE_BLE_CONNECTION_STATE_DISCONNECTING;
    default:
      return NATIVE_BLE_CONNECTION_STATE_DISCONNECTED;
  }
}

inline nativeapi::BleConnectionState to_cpp_ble_connection_state(native_ble_connection_state_t value) {
  switch (value) {
    case NATIVE_BLE_CONNECTION_STATE_DISCONNECTED:
      return nativeapi::BleConnectionState::Disconnected;
    case NATIVE_BLE_CONNECTION_STATE_CONNECTING:
      return nativeapi::BleConnectionState::Connecting;
    case NATIVE_BLE_CONNECTION_STATE_CONNECTED:
      return nativeapi::BleConnectionState::Connected;
    case NATIVE_BLE_CONNECTION_STATE_DISCONNECTING:
      return nativeapi::BleConnectionState::Disconnecting;
    default:
      return static_cast<nativeapi::BleConnectionState>(value);
  }
}

#endif  // __cplusplus
