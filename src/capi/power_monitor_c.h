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
  NATIVE_BATTERY_STATE_UNKNOWN = 0,
  NATIVE_BATTERY_STATE_UNPLUGGED = 1,
  NATIVE_BATTERY_STATE_CHARGING = 2,
  NATIVE_BATTERY_STATE_FULL = 3,
  NATIVE_BATTERY_STATE_NO_BATTERY = 4,
} native_battery_state_t;

typedef enum {
  NATIVE_THERMAL_STATE_UNKNOWN = 0,
  NATIVE_THERMAL_STATE_NOMINAL = 1,
  NATIVE_THERMAL_STATE_FAIR = 2,
  NATIVE_THERMAL_STATE_SERIOUS = 3,
  NATIVE_THERMAL_STATE_CRITICAL = 4,
} native_thermal_state_t;

/// Which concrete PowerEvent arrived.
typedef enum {
  NATIVE_POWER_EVENT_TYPE_BATTERY_CHANGED = 0,
  NATIVE_POWER_EVENT_TYPE_SAVE_MODE_CHANGED = 1,
  NATIVE_POWER_EVENT_TYPE_THERMAL_STATE_CHANGED = 2,
  NATIVE_POWER_EVENT_TYPE_SYSTEM_SUSPENDED = 3,
  NATIVE_POWER_EVENT_TYPE_SYSTEM_RESUMED = 4,
} native_power_event_type_t;

/// One PowerEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_power_event_type_t type;
  union {
    struct {
      int battery_level;
      native_battery_state_t battery_state;
    } battery_changed;
    struct {
      bool is_power_save_mode;
    } save_mode_changed;
    struct {
      native_thermal_state_t thermal_state;
    } thermal_state_changed;
  } data;
} native_power_event_t;

typedef void (*native_power_event_callback_t)(const native_power_event_t* event, void* user_data);
typedef void (*native_power_event_callback_t_async)(const native_power_event_t* event, native_event_delivery_t delivery, void* user_data);

FFI_PLUGIN_EXPORT
bool native_power_monitor_is_supported(void);

FFI_PLUGIN_EXPORT
int native_power_monitor_get_battery_level(void);

FFI_PLUGIN_EXPORT
native_battery_state_t native_power_monitor_get_battery_state(void);

FFI_PLUGIN_EXPORT
bool native_power_monitor_is_power_save_mode(void);

FFI_PLUGIN_EXPORT
native_thermal_state_t native_power_monitor_get_thermal_state(void);

/// Registers @p callback for every PowerEvent this PowerMonitor emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_power_monitor_add_listener(native_power_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_power_monitor_add_listener_async(native_power_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_power_monitor_remove_listener(native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class PowerEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_power_event(const nativeapi::PowerEvent& event, native_power_event_t* out);
/// Releases everything to_c_power_event() allocated.
void free_c_power_event(native_power_event_t* value);

#endif

#ifdef __cplusplus
#include "../power_monitor.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_battery_state_t to_c_battery_state(nativeapi::BatteryState value);
inline nativeapi::BatteryState to_cpp_battery_state(native_battery_state_t value);
inline native_thermal_state_t to_c_thermal_state(nativeapi::ThermalState value);
inline nativeapi::ThermalState to_cpp_thermal_state(native_thermal_state_t value);

inline native_battery_state_t to_c_battery_state(nativeapi::BatteryState value) {
  switch (value) {
    case nativeapi::BatteryState::Unknown:
      return NATIVE_BATTERY_STATE_UNKNOWN;
    case nativeapi::BatteryState::Unplugged:
      return NATIVE_BATTERY_STATE_UNPLUGGED;
    case nativeapi::BatteryState::Charging:
      return NATIVE_BATTERY_STATE_CHARGING;
    case nativeapi::BatteryState::Full:
      return NATIVE_BATTERY_STATE_FULL;
    case nativeapi::BatteryState::NoBattery:
      return NATIVE_BATTERY_STATE_NO_BATTERY;
    default:
      return NATIVE_BATTERY_STATE_UNKNOWN;
  }
}

inline nativeapi::BatteryState to_cpp_battery_state(native_battery_state_t value) {
  switch (value) {
    case NATIVE_BATTERY_STATE_UNKNOWN:
      return nativeapi::BatteryState::Unknown;
    case NATIVE_BATTERY_STATE_UNPLUGGED:
      return nativeapi::BatteryState::Unplugged;
    case NATIVE_BATTERY_STATE_CHARGING:
      return nativeapi::BatteryState::Charging;
    case NATIVE_BATTERY_STATE_FULL:
      return nativeapi::BatteryState::Full;
    case NATIVE_BATTERY_STATE_NO_BATTERY:
      return nativeapi::BatteryState::NoBattery;
    default:
      return static_cast<nativeapi::BatteryState>(value);
  }
}

inline native_thermal_state_t to_c_thermal_state(nativeapi::ThermalState value) {
  switch (value) {
    case nativeapi::ThermalState::Unknown:
      return NATIVE_THERMAL_STATE_UNKNOWN;
    case nativeapi::ThermalState::Nominal:
      return NATIVE_THERMAL_STATE_NOMINAL;
    case nativeapi::ThermalState::Fair:
      return NATIVE_THERMAL_STATE_FAIR;
    case nativeapi::ThermalState::Serious:
      return NATIVE_THERMAL_STATE_SERIOUS;
    case nativeapi::ThermalState::Critical:
      return NATIVE_THERMAL_STATE_CRITICAL;
    default:
      return NATIVE_THERMAL_STATE_UNKNOWN;
  }
}

inline nativeapi::ThermalState to_cpp_thermal_state(native_thermal_state_t value) {
  switch (value) {
    case NATIVE_THERMAL_STATE_UNKNOWN:
      return nativeapi::ThermalState::Unknown;
    case NATIVE_THERMAL_STATE_NOMINAL:
      return nativeapi::ThermalState::Nominal;
    case NATIVE_THERMAL_STATE_FAIR:
      return nativeapi::ThermalState::Fair;
    case NATIVE_THERMAL_STATE_SERIOUS:
      return nativeapi::ThermalState::Serious;
    case NATIVE_THERMAL_STATE_CRITICAL:
      return nativeapi::ThermalState::Critical;
    default:
      return static_cast<nativeapi::ThermalState>(value);
  }
}

#endif  // __cplusplus
