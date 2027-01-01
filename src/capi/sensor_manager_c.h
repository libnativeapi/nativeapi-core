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
  NATIVE_SENSOR_TYPE_UNKNOWN = 0,
  NATIVE_SENSOR_TYPE_ACCELEROMETER = 1,
  NATIVE_SENSOR_TYPE_USER_ACCELEROMETER = 2,
  NATIVE_SENSOR_TYPE_GYROSCOPE = 3,
  NATIVE_SENSOR_TYPE_MAGNETOMETER = 4,
  NATIVE_SENSOR_TYPE_PROXIMITY = 5,
  NATIVE_SENSOR_TYPE_AMBIENT_LIGHT = 6,
  NATIVE_SENSOR_TYPE_BAROMETER = 7,
  NATIVE_SENSOR_TYPE_STEP_COUNTER = 8,
} native_sensor_type_t;

typedef enum {
  NATIVE_SENSOR_SAMPLING_RATE_NORMAL = 0,
  NATIVE_SENSOR_SAMPLING_RATE_UI = 1,
  NATIVE_SENSOR_SAMPLING_RATE_GAME = 2,
  NATIVE_SENSOR_SAMPLING_RATE_FASTEST = 3,
} native_sensor_sampling_rate_t;

/// Which concrete SensorEvent arrived.
typedef enum {
  NATIVE_SENSOR_EVENT_TYPE_VECTOR = 0,
  NATIVE_SENSOR_EVENT_TYPE_PROXIMITY = 1,
  NATIVE_SENSOR_EVENT_TYPE_SCALAR = 2,
} native_sensor_event_type_t;

/// One SensorEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_sensor_event_type_t type;
  native_sensor_type_t sensor_type;
  long long sensor_timestamp_ns;
  union {
    struct {
      double x;
      double y;
      double z;
    } vector;
    struct {
      bool is_near;
      double distance_cm;
    } proximity;
    struct {
      double value;
    } scalar;
  } data;
} native_sensor_event_t;

typedef void (*native_sensor_event_callback_t)(const native_sensor_event_t* event, void* user_data);
typedef void (*native_sensor_event_callback_t_async)(const native_sensor_event_t* event, native_event_delivery_t delivery, void* user_data);

FFI_PLUGIN_EXPORT
bool native_sensor_manager_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_sensor_manager_is_sensor_available(native_sensor_type_t type);

FFI_PLUGIN_EXPORT
bool native_sensor_manager_start_sensor(native_sensor_type_t type, native_sensor_sampling_rate_t rate);

FFI_PLUGIN_EXPORT
bool native_sensor_manager_stop_sensor(native_sensor_type_t type);

FFI_PLUGIN_EXPORT
void native_sensor_manager_stop_all_sensors(void);

FFI_PLUGIN_EXPORT
bool native_sensor_manager_is_sensor_active(native_sensor_type_t type);

FFI_PLUGIN_EXPORT
bool native_sensor_manager_set_proximity_screen_off_enabled(bool is_enabled);

FFI_PLUGIN_EXPORT
bool native_sensor_manager_is_proximity_screen_off_enabled(void);

/// Registers @p callback for every SensorEvent this SensorManager emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_sensor_manager_add_listener(native_sensor_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_sensor_manager_add_listener_async(native_sensor_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_sensor_manager_remove_listener(native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class SensorEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_sensor_event(const nativeapi::SensorEvent& event, native_sensor_event_t* out);
/// Releases everything to_c_sensor_event() allocated.
void free_c_sensor_event(native_sensor_event_t* value);

#endif

#ifdef __cplusplus
#include "../sensor_manager.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_sensor_type_t to_c_sensor_type(nativeapi::SensorType value);
inline nativeapi::SensorType to_cpp_sensor_type(native_sensor_type_t value);
inline native_sensor_sampling_rate_t to_c_sensor_sampling_rate(nativeapi::SensorSamplingRate value);
inline nativeapi::SensorSamplingRate to_cpp_sensor_sampling_rate(native_sensor_sampling_rate_t value);

inline native_sensor_type_t to_c_sensor_type(nativeapi::SensorType value) {
  switch (value) {
    case nativeapi::SensorType::Unknown:
      return NATIVE_SENSOR_TYPE_UNKNOWN;
    case nativeapi::SensorType::Accelerometer:
      return NATIVE_SENSOR_TYPE_ACCELEROMETER;
    case nativeapi::SensorType::UserAccelerometer:
      return NATIVE_SENSOR_TYPE_USER_ACCELEROMETER;
    case nativeapi::SensorType::Gyroscope:
      return NATIVE_SENSOR_TYPE_GYROSCOPE;
    case nativeapi::SensorType::Magnetometer:
      return NATIVE_SENSOR_TYPE_MAGNETOMETER;
    case nativeapi::SensorType::Proximity:
      return NATIVE_SENSOR_TYPE_PROXIMITY;
    case nativeapi::SensorType::AmbientLight:
      return NATIVE_SENSOR_TYPE_AMBIENT_LIGHT;
    case nativeapi::SensorType::Barometer:
      return NATIVE_SENSOR_TYPE_BAROMETER;
    case nativeapi::SensorType::StepCounter:
      return NATIVE_SENSOR_TYPE_STEP_COUNTER;
    default:
      return NATIVE_SENSOR_TYPE_UNKNOWN;
  }
}

inline nativeapi::SensorType to_cpp_sensor_type(native_sensor_type_t value) {
  switch (value) {
    case NATIVE_SENSOR_TYPE_UNKNOWN:
      return nativeapi::SensorType::Unknown;
    case NATIVE_SENSOR_TYPE_ACCELEROMETER:
      return nativeapi::SensorType::Accelerometer;
    case NATIVE_SENSOR_TYPE_USER_ACCELEROMETER:
      return nativeapi::SensorType::UserAccelerometer;
    case NATIVE_SENSOR_TYPE_GYROSCOPE:
      return nativeapi::SensorType::Gyroscope;
    case NATIVE_SENSOR_TYPE_MAGNETOMETER:
      return nativeapi::SensorType::Magnetometer;
    case NATIVE_SENSOR_TYPE_PROXIMITY:
      return nativeapi::SensorType::Proximity;
    case NATIVE_SENSOR_TYPE_AMBIENT_LIGHT:
      return nativeapi::SensorType::AmbientLight;
    case NATIVE_SENSOR_TYPE_BAROMETER:
      return nativeapi::SensorType::Barometer;
    case NATIVE_SENSOR_TYPE_STEP_COUNTER:
      return nativeapi::SensorType::StepCounter;
    default:
      return static_cast<nativeapi::SensorType>(value);
  }
}

inline native_sensor_sampling_rate_t to_c_sensor_sampling_rate(nativeapi::SensorSamplingRate value) {
  switch (value) {
    case nativeapi::SensorSamplingRate::Normal:
      return NATIVE_SENSOR_SAMPLING_RATE_NORMAL;
    case nativeapi::SensorSamplingRate::Ui:
      return NATIVE_SENSOR_SAMPLING_RATE_UI;
    case nativeapi::SensorSamplingRate::Game:
      return NATIVE_SENSOR_SAMPLING_RATE_GAME;
    case nativeapi::SensorSamplingRate::Fastest:
      return NATIVE_SENSOR_SAMPLING_RATE_FASTEST;
    default:
      return NATIVE_SENSOR_SAMPLING_RATE_NORMAL;
  }
}

inline nativeapi::SensorSamplingRate to_cpp_sensor_sampling_rate(native_sensor_sampling_rate_t value) {
  switch (value) {
    case NATIVE_SENSOR_SAMPLING_RATE_NORMAL:
      return nativeapi::SensorSamplingRate::Normal;
    case NATIVE_SENSOR_SAMPLING_RATE_UI:
      return nativeapi::SensorSamplingRate::Ui;
    case NATIVE_SENSOR_SAMPLING_RATE_GAME:
      return nativeapi::SensorSamplingRate::Game;
    case NATIVE_SENSOR_SAMPLING_RATE_FASTEST:
      return nativeapi::SensorSamplingRate::Fastest;
    default:
      return static_cast<nativeapi::SensorSamplingRate>(value);
  }
}

#endif  // __cplusplus
