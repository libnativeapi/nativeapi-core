// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"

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
  NATIVE_NETWORK_CONNECTIVITY_UNKNOWN = 0,
  NATIVE_NETWORK_CONNECTIVITY_NONE = 1,
  NATIVE_NETWORK_CONNECTIVITY_LOCAL = 2,
  NATIVE_NETWORK_CONNECTIVITY_VALIDATED = 3,
} native_network_connectivity_t;

typedef enum {
  NATIVE_NETWORK_TRANSPORT_NONE = 0,
  NATIVE_NETWORK_TRANSPORT_WIFI = 1,
  NATIVE_NETWORK_TRANSPORT_CELLULAR = 2,
  NATIVE_NETWORK_TRANSPORT_ETHERNET = 3,
  NATIVE_NETWORK_TRANSPORT_VPN = 4,
  NATIVE_NETWORK_TRANSPORT_BLUETOOTH = 5,
  NATIVE_NETWORK_TRANSPORT_LOOPBACK = 6,
  NATIVE_NETWORK_TRANSPORT_OTHER = 7,
} native_network_transport_t;

typedef struct { native_network_transport_t* values; long count; } native_network_transport_list_t;
typedef enum {
  NATIVE_CELLULAR_GENERATION_UNKNOWN = 0,
  NATIVE_CELLULAR_GENERATION_GEN2_G = 1,
  NATIVE_CELLULAR_GENERATION_GEN3_G = 2,
  NATIVE_CELLULAR_GENERATION_GEN4_G = 3,
  NATIVE_CELLULAR_GENERATION_GEN5_G = 4,
} native_cellular_generation_t;

typedef struct {
  native_network_connectivity_t connectivity;
  native_network_transport_t primary_transport;
  native_cellular_generation_t cellular_generation;
  bool is_online;
  bool is_metered;
  bool is_constrained;
  bool is_vpn_active;
} native_network_state_t;

/// Which concrete NetworkEvent arrived.
typedef enum {
  NATIVE_NETWORK_EVENT_TYPE_CHANGED = 0,
} native_network_event_type_t;

/// One NetworkEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_network_event_type_t type;
  union {
    struct {
      native_network_state_t state;
    } changed;
  } data;
} native_network_event_t;

typedef void (*native_network_event_callback_t)(const native_network_event_t* event, void* user_data);
typedef void (*native_network_event_callback_t_async)(const native_network_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_network_state_free(native_network_state_t* value);

/// Frees the array owned by @p list.
FFI_PLUGIN_EXPORT
void native_network_transport_list_free(native_network_transport_list_t* list);

FFI_PLUGIN_EXPORT
bool native_network_monitor_is_supported(void);

FFI_PLUGIN_EXPORT
native_network_state_t native_network_monitor_get_state(void);

FFI_PLUGIN_EXPORT
native_network_transport_list_t native_network_monitor_get_active_transports(void);

FFI_PLUGIN_EXPORT
bool native_network_monitor_is_online(void);

FFI_PLUGIN_EXPORT
bool native_network_monitor_is_metered(void);

FFI_PLUGIN_EXPORT
bool native_network_monitor_is_constrained(void);

/// Registers @p callback for every NetworkEvent this NetworkMonitor emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_network_monitor_add_listener(native_network_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_network_monitor_add_listener_async(native_network_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_network_monitor_remove_listener(native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class NetworkEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_network_event(const nativeapi::NetworkEvent& event, native_network_event_t* out);
/// Releases everything to_c_network_event() allocated.
void free_c_network_event(native_network_event_t* value);

#endif

#ifdef __cplusplus
#include "../network_monitor.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

#include <cstdlib>
#include <stdexcept>
#include "../foundation/handle_table.h"
inline native_network_connectivity_t to_c_network_connectivity(nativeapi::NetworkConnectivity value);
inline nativeapi::NetworkConnectivity to_cpp_network_connectivity(native_network_connectivity_t value);
inline native_network_transport_t to_c_network_transport(nativeapi::NetworkTransport value);
inline nativeapi::NetworkTransport to_cpp_network_transport(native_network_transport_t value);
inline native_cellular_generation_t to_c_cellular_generation(nativeapi::CellularGeneration value);
inline nativeapi::CellularGeneration to_cpp_cellular_generation(native_cellular_generation_t value);
inline native_network_state_t to_c_network_state(const nativeapi::NetworkState& value);
inline nativeapi::NetworkState to_cpp_network_state(const native_network_state_t& value);

inline native_network_connectivity_t to_c_network_connectivity(nativeapi::NetworkConnectivity value) {
  switch (value) {
    case nativeapi::NetworkConnectivity::Unknown:
      return NATIVE_NETWORK_CONNECTIVITY_UNKNOWN;
    case nativeapi::NetworkConnectivity::None:
      return NATIVE_NETWORK_CONNECTIVITY_NONE;
    case nativeapi::NetworkConnectivity::Local:
      return NATIVE_NETWORK_CONNECTIVITY_LOCAL;
    case nativeapi::NetworkConnectivity::Validated:
      return NATIVE_NETWORK_CONNECTIVITY_VALIDATED;
    default:
      return NATIVE_NETWORK_CONNECTIVITY_UNKNOWN;
  }
}

inline nativeapi::NetworkConnectivity to_cpp_network_connectivity(native_network_connectivity_t value) {
  switch (value) {
    case NATIVE_NETWORK_CONNECTIVITY_UNKNOWN:
      return nativeapi::NetworkConnectivity::Unknown;
    case NATIVE_NETWORK_CONNECTIVITY_NONE:
      return nativeapi::NetworkConnectivity::None;
    case NATIVE_NETWORK_CONNECTIVITY_LOCAL:
      return nativeapi::NetworkConnectivity::Local;
    case NATIVE_NETWORK_CONNECTIVITY_VALIDATED:
      return nativeapi::NetworkConnectivity::Validated;
    default:
      return static_cast<nativeapi::NetworkConnectivity>(value);
  }
}

inline native_network_transport_t to_c_network_transport(nativeapi::NetworkTransport value) {
  switch (value) {
    case nativeapi::NetworkTransport::None:
      return NATIVE_NETWORK_TRANSPORT_NONE;
    case nativeapi::NetworkTransport::Wifi:
      return NATIVE_NETWORK_TRANSPORT_WIFI;
    case nativeapi::NetworkTransport::Cellular:
      return NATIVE_NETWORK_TRANSPORT_CELLULAR;
    case nativeapi::NetworkTransport::Ethernet:
      return NATIVE_NETWORK_TRANSPORT_ETHERNET;
    case nativeapi::NetworkTransport::Vpn:
      return NATIVE_NETWORK_TRANSPORT_VPN;
    case nativeapi::NetworkTransport::Bluetooth:
      return NATIVE_NETWORK_TRANSPORT_BLUETOOTH;
    case nativeapi::NetworkTransport::Loopback:
      return NATIVE_NETWORK_TRANSPORT_LOOPBACK;
    case nativeapi::NetworkTransport::Other:
      return NATIVE_NETWORK_TRANSPORT_OTHER;
    default:
      return NATIVE_NETWORK_TRANSPORT_NONE;
  }
}

inline nativeapi::NetworkTransport to_cpp_network_transport(native_network_transport_t value) {
  switch (value) {
    case NATIVE_NETWORK_TRANSPORT_NONE:
      return nativeapi::NetworkTransport::None;
    case NATIVE_NETWORK_TRANSPORT_WIFI:
      return nativeapi::NetworkTransport::Wifi;
    case NATIVE_NETWORK_TRANSPORT_CELLULAR:
      return nativeapi::NetworkTransport::Cellular;
    case NATIVE_NETWORK_TRANSPORT_ETHERNET:
      return nativeapi::NetworkTransport::Ethernet;
    case NATIVE_NETWORK_TRANSPORT_VPN:
      return nativeapi::NetworkTransport::Vpn;
    case NATIVE_NETWORK_TRANSPORT_BLUETOOTH:
      return nativeapi::NetworkTransport::Bluetooth;
    case NATIVE_NETWORK_TRANSPORT_LOOPBACK:
      return nativeapi::NetworkTransport::Loopback;
    case NATIVE_NETWORK_TRANSPORT_OTHER:
      return nativeapi::NetworkTransport::Other;
    default:
      return static_cast<nativeapi::NetworkTransport>(value);
  }
}

inline native_cellular_generation_t to_c_cellular_generation(nativeapi::CellularGeneration value) {
  switch (value) {
    case nativeapi::CellularGeneration::Unknown:
      return NATIVE_CELLULAR_GENERATION_UNKNOWN;
    case nativeapi::CellularGeneration::Gen2G:
      return NATIVE_CELLULAR_GENERATION_GEN2_G;
    case nativeapi::CellularGeneration::Gen3G:
      return NATIVE_CELLULAR_GENERATION_GEN3_G;
    case nativeapi::CellularGeneration::Gen4G:
      return NATIVE_CELLULAR_GENERATION_GEN4_G;
    case nativeapi::CellularGeneration::Gen5G:
      return NATIVE_CELLULAR_GENERATION_GEN5_G;
    default:
      return NATIVE_CELLULAR_GENERATION_UNKNOWN;
  }
}

inline nativeapi::CellularGeneration to_cpp_cellular_generation(native_cellular_generation_t value) {
  switch (value) {
    case NATIVE_CELLULAR_GENERATION_UNKNOWN:
      return nativeapi::CellularGeneration::Unknown;
    case NATIVE_CELLULAR_GENERATION_GEN2_G:
      return nativeapi::CellularGeneration::Gen2G;
    case NATIVE_CELLULAR_GENERATION_GEN3_G:
      return nativeapi::CellularGeneration::Gen3G;
    case NATIVE_CELLULAR_GENERATION_GEN4_G:
      return nativeapi::CellularGeneration::Gen4G;
    case NATIVE_CELLULAR_GENERATION_GEN5_G:
      return nativeapi::CellularGeneration::Gen5G;
    default:
      return static_cast<nativeapi::CellularGeneration>(value);
  }
}

inline native_network_transport_list_t to_c_NetworkTransport_list(const std::vector<nativeapi::NetworkTransport>& value) {
  native_network_transport_list_t result{};
  if (!value.empty()) {
    result.values = static_cast<native_network_transport_t*>(std::calloc(value.size(), sizeof(native_network_transport_t)));
    if (!result.values) return result;
    result.count = static_cast<long>(value.size());
    for (size_t i = 0; i < value.size(); ++i) result.values[i] = to_c_network_transport(value[i]);
  }
  return result;
}
inline native_network_state_t to_c_network_state(const nativeapi::NetworkState& value) {
  native_network_state_t result = {};
  result.connectivity = to_c_network_connectivity(value.connectivity);
  result.primary_transport = to_c_network_transport(value.primary_transport);
  result.cellular_generation = to_c_cellular_generation(value.cellular_generation);
  result.is_online = value.is_online;
  result.is_metered = value.is_metered;
  result.is_constrained = value.is_constrained;
  result.is_vpn_active = value.is_vpn_active;
  return result;
}

inline bool try_to_cpp_network_state(const native_network_state_t& value, nativeapi::NetworkState& result) {
  result = {};
  result.connectivity = to_cpp_network_connectivity(value.connectivity);
  result.primary_transport = to_cpp_network_transport(value.primary_transport);
  result.cellular_generation = to_cpp_cellular_generation(value.cellular_generation);
  result.is_online = value.is_online;
  result.is_metered = value.is_metered;
  result.is_constrained = value.is_constrained;
  result.is_vpn_active = value.is_vpn_active;
  return true;
}

inline nativeapi::NetworkState to_cpp_network_state(const native_network_state_t& value) {
  nativeapi::NetworkState result = {};
  (void)try_to_cpp_network_state(value, result);
  return result;
}

#endif  // __cplusplus
