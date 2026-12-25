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

typedef unsigned long long native_location_request_id_t;

typedef enum {
  NATIVE_LOCATION_ACCURACY_REDUCED = 0,
  NATIVE_LOCATION_ACCURACY_HUNDRED_METERS = 1,
  NATIVE_LOCATION_ACCURACY_TEN_METERS = 2,
  NATIVE_LOCATION_ACCURACY_BEST = 3,
  NATIVE_LOCATION_ACCURACY_BEST_FOR_NAVIGATION = 4,
} native_location_accuracy_t;

typedef enum {
  NATIVE_LOCATION_STATUS_OK = 0,
  NATIVE_LOCATION_STATUS_CANCELLED = 1,
  NATIVE_LOCATION_STATUS_PERMISSION_DENIED = 2,
  NATIVE_LOCATION_STATUS_SERVICE_DISABLED = 3,
  NATIVE_LOCATION_STATUS_TIMEOUT = 4,
  NATIVE_LOCATION_STATUS_NETWORK_ERROR = 5,
  NATIVE_LOCATION_STATUS_FAILED = 6,
  NATIVE_LOCATION_STATUS_UNSUPPORTED = 7,
} native_location_status_t;

typedef struct native_location_query_result_t native_location_query_result_t;
/// Opaque GeocodeSession handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_GEOCODE_SESSION rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_geocode_session_t;

/// Never refers to a live GeocodeSession.
#define NATIVE_INVALID_GEOCODE_SESSION ((native_geocode_session_t)0)

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_location_manager_request_single_location_callback_t)(const native_location_query_result_t* arg0, native_event_delivery_t delivery, void* user_data);

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_location_manager_reverse_geocode_callback_t)(native_geocode_session_t arg0, native_event_delivery_t delivery, void* user_data);

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_location_manager_geocode_address_callback_t)(native_geocode_session_t arg0, native_event_delivery_t delivery, void* user_data);

typedef struct {
  native_location_accuracy_t accuracy;
  double distance_filter_meters;
  long long interval_ms;
  long long timeout_ms;
  bool allow_background;
} native_location_options_t;

typedef struct {
  double latitude;
  double longitude;
  double altitude;
  double horizontal_accuracy;
  double vertical_accuracy;
  double speed_mps;
  double course_degrees;
  long long timestamp_ms;
  bool is_mock;
} native_location_t;

struct native_location_query_result_t {
  native_location_status_t status;
  native_location_t location;
  char* error_message;
};

/// Opaque GeoPlace handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_GEO_PLACE rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_geo_place_t;

/// Never refers to a live GeoPlace.
#define NATIVE_INVALID_GEO_PLACE ((native_geo_place_t)0)

/// Owning list of GeoPlace handles.
typedef struct {
  native_geo_place_t* geo_places;
  long count;
} native_geo_place_list_t;

/// Which concrete LocationEvent arrived.
typedef enum {
  NATIVE_LOCATION_EVENT_TYPE_UPDATED = 0,
  NATIVE_LOCATION_EVENT_TYPE_FAILED = 1,
} native_location_event_type_t;

/// One LocationEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_location_event_type_t type;
  union {
    struct {
      native_location_t location;
    } updated;
    struct {
      native_location_status_t status;
      char* message;
    } failed;
  } data;
} native_location_event_t;

typedef void (*native_location_event_callback_t)(const native_location_event_t* event, void* user_data);
typedef void (*native_location_event_callback_t_async)(const native_location_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_location_options_free(native_location_options_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_location_free(native_location_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_location_query_result_free(native_location_query_result_t* value);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_geo_place_get_name(native_geo_place_t geo_place);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_geo_place_get_formatted_address(native_geo_place_t geo_place);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_geo_place_get_country(native_geo_place_t geo_place);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_geo_place_get_country_code(native_geo_place_t geo_place);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_geo_place_get_administrative_area(native_geo_place_t geo_place);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_geo_place_get_locality(native_geo_place_t geo_place);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_geo_place_get_sub_locality(native_geo_place_t geo_place);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_geo_place_get_thoroughfare(native_geo_place_t geo_place);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_geo_place_get_postal_code(native_geo_place_t geo_place);

FFI_PLUGIN_EXPORT
double native_geo_place_get_latitude(native_geo_place_t geo_place);

FFI_PLUGIN_EXPORT
double native_geo_place_get_longitude(native_geo_place_t geo_place);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_geo_place_free(native_geo_place_t geo_place);

/// Frees the array and releases every handle it contains.
FFI_PLUGIN_EXPORT
void native_geo_place_list_free(native_geo_place_list_t* list);

/// Frees only the array; the caller takes over the handles.
FFI_PLUGIN_EXPORT
void native_geo_place_list_release(native_geo_place_list_t* list);

FFI_PLUGIN_EXPORT
native_location_status_t native_geocode_session_get_status(native_geocode_session_t geocode_session);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_geocode_session_get_error_message(native_geocode_session_t geocode_session);

FFI_PLUGIN_EXPORT
native_geo_place_list_t native_geocode_session_get_places(native_geocode_session_t geocode_session);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_geocode_session_free(native_geocode_session_t geocode_session);

FFI_PLUGIN_EXPORT
bool native_location_manager_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_location_manager_is_geocoding_supported(void);

FFI_PLUGIN_EXPORT
bool native_location_manager_is_location_service_enabled(void);

FFI_PLUGIN_EXPORT
native_location_request_id_t native_location_manager_request_single_location(native_location_options_t options, native_location_manager_request_single_location_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
bool native_location_manager_cancel_single_location(native_location_request_id_t request_id);

FFI_PLUGIN_EXPORT
bool native_location_manager_is_single_location_pending(native_location_request_id_t request_id);

FFI_PLUGIN_EXPORT
bool native_location_manager_start_updating(native_location_options_t options);

FFI_PLUGIN_EXPORT
void native_location_manager_stop_updating(void);

FFI_PLUGIN_EXPORT
bool native_location_manager_is_updating(void);

FFI_PLUGIN_EXPORT
void native_location_manager_reverse_geocode(double latitude, double longitude, const char* locale, native_location_manager_reverse_geocode_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_location_manager_geocode_address(const char* address, const char* locale, native_location_manager_geocode_address_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

/// Registers @p callback for every LocationEvent this LocationManager emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_location_manager_add_listener(native_location_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_location_manager_add_listener_async(native_location_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_location_manager_remove_listener(native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class LocationEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_location_event(const nativeapi::LocationEvent& event, native_location_event_t* out);
/// Releases everything to_c_location_event() allocated.
void free_c_location_event(native_location_event_t* value);

#endif

#ifdef __cplusplus
#include "../location_manager.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_location_accuracy_t to_c_location_accuracy(nativeapi::LocationAccuracy value);
inline nativeapi::LocationAccuracy to_cpp_location_accuracy(native_location_accuracy_t value);
inline native_location_status_t to_c_location_status(nativeapi::LocationStatus value);
inline nativeapi::LocationStatus to_cpp_location_status(native_location_status_t value);
inline native_location_options_t to_c_location_options(const nativeapi::LocationOptions& value);
inline nativeapi::LocationOptions to_cpp_location_options(const native_location_options_t& value);
inline native_location_t to_c_location(const nativeapi::Location& value);
inline nativeapi::Location to_cpp_location(const native_location_t& value);
inline native_location_query_result_t to_c_location_query_result(const nativeapi::LocationQueryResult& value);
inline nativeapi::LocationQueryResult to_cpp_location_query_result(const native_location_query_result_t& value);

inline native_location_accuracy_t to_c_location_accuracy(nativeapi::LocationAccuracy value) {
  switch (value) {
    case nativeapi::LocationAccuracy::Reduced:
      return NATIVE_LOCATION_ACCURACY_REDUCED;
    case nativeapi::LocationAccuracy::HundredMeters:
      return NATIVE_LOCATION_ACCURACY_HUNDRED_METERS;
    case nativeapi::LocationAccuracy::TenMeters:
      return NATIVE_LOCATION_ACCURACY_TEN_METERS;
    case nativeapi::LocationAccuracy::Best:
      return NATIVE_LOCATION_ACCURACY_BEST;
    case nativeapi::LocationAccuracy::BestForNavigation:
      return NATIVE_LOCATION_ACCURACY_BEST_FOR_NAVIGATION;
    default:
      return NATIVE_LOCATION_ACCURACY_REDUCED;
  }
}

inline nativeapi::LocationAccuracy to_cpp_location_accuracy(native_location_accuracy_t value) {
  switch (value) {
    case NATIVE_LOCATION_ACCURACY_REDUCED:
      return nativeapi::LocationAccuracy::Reduced;
    case NATIVE_LOCATION_ACCURACY_HUNDRED_METERS:
      return nativeapi::LocationAccuracy::HundredMeters;
    case NATIVE_LOCATION_ACCURACY_TEN_METERS:
      return nativeapi::LocationAccuracy::TenMeters;
    case NATIVE_LOCATION_ACCURACY_BEST:
      return nativeapi::LocationAccuracy::Best;
    case NATIVE_LOCATION_ACCURACY_BEST_FOR_NAVIGATION:
      return nativeapi::LocationAccuracy::BestForNavigation;
    default:
      return static_cast<nativeapi::LocationAccuracy>(value);
  }
}

inline native_location_status_t to_c_location_status(nativeapi::LocationStatus value) {
  switch (value) {
    case nativeapi::LocationStatus::Ok:
      return NATIVE_LOCATION_STATUS_OK;
    case nativeapi::LocationStatus::Cancelled:
      return NATIVE_LOCATION_STATUS_CANCELLED;
    case nativeapi::LocationStatus::PermissionDenied:
      return NATIVE_LOCATION_STATUS_PERMISSION_DENIED;
    case nativeapi::LocationStatus::ServiceDisabled:
      return NATIVE_LOCATION_STATUS_SERVICE_DISABLED;
    case nativeapi::LocationStatus::Timeout:
      return NATIVE_LOCATION_STATUS_TIMEOUT;
    case nativeapi::LocationStatus::NetworkError:
      return NATIVE_LOCATION_STATUS_NETWORK_ERROR;
    case nativeapi::LocationStatus::Failed:
      return NATIVE_LOCATION_STATUS_FAILED;
    case nativeapi::LocationStatus::Unsupported:
      return NATIVE_LOCATION_STATUS_UNSUPPORTED;
    default:
      return NATIVE_LOCATION_STATUS_OK;
  }
}

inline nativeapi::LocationStatus to_cpp_location_status(native_location_status_t value) {
  switch (value) {
    case NATIVE_LOCATION_STATUS_OK:
      return nativeapi::LocationStatus::Ok;
    case NATIVE_LOCATION_STATUS_CANCELLED:
      return nativeapi::LocationStatus::Cancelled;
    case NATIVE_LOCATION_STATUS_PERMISSION_DENIED:
      return nativeapi::LocationStatus::PermissionDenied;
    case NATIVE_LOCATION_STATUS_SERVICE_DISABLED:
      return nativeapi::LocationStatus::ServiceDisabled;
    case NATIVE_LOCATION_STATUS_TIMEOUT:
      return nativeapi::LocationStatus::Timeout;
    case NATIVE_LOCATION_STATUS_NETWORK_ERROR:
      return nativeapi::LocationStatus::NetworkError;
    case NATIVE_LOCATION_STATUS_FAILED:
      return nativeapi::LocationStatus::Failed;
    case NATIVE_LOCATION_STATUS_UNSUPPORTED:
      return nativeapi::LocationStatus::Unsupported;
    default:
      return static_cast<nativeapi::LocationStatus>(value);
  }
}

inline native_location_options_t to_c_location_options(const nativeapi::LocationOptions& value) {
  native_location_options_t result = {};
  result.accuracy = to_c_location_accuracy(value.accuracy);
  result.distance_filter_meters = value.distance_filter_meters;
  result.interval_ms = value.interval_ms;
  result.timeout_ms = value.timeout_ms;
  result.allow_background = value.allow_background;
  return result;
}

inline bool try_to_cpp_location_options(const native_location_options_t& value, nativeapi::LocationOptions& result) {
  result = {};
  result.accuracy = to_cpp_location_accuracy(value.accuracy);
  result.distance_filter_meters = value.distance_filter_meters;
  result.interval_ms = value.interval_ms;
  result.timeout_ms = value.timeout_ms;
  result.allow_background = value.allow_background;
  return true;
}

inline nativeapi::LocationOptions to_cpp_location_options(const native_location_options_t& value) {
  nativeapi::LocationOptions result = {};
  (void)try_to_cpp_location_options(value, result);
  return result;
}

inline native_location_t to_c_location(const nativeapi::Location& value) {
  native_location_t result = {};
  result.latitude = value.latitude;
  result.longitude = value.longitude;
  result.altitude = value.altitude;
  result.horizontal_accuracy = value.horizontal_accuracy;
  result.vertical_accuracy = value.vertical_accuracy;
  result.speed_mps = value.speed_mps;
  result.course_degrees = value.course_degrees;
  result.timestamp_ms = value.timestamp_ms;
  result.is_mock = value.is_mock;
  return result;
}

inline bool try_to_cpp_location(const native_location_t& value, nativeapi::Location& result) {
  result = {};
  result.latitude = value.latitude;
  result.longitude = value.longitude;
  result.altitude = value.altitude;
  result.horizontal_accuracy = value.horizontal_accuracy;
  result.vertical_accuracy = value.vertical_accuracy;
  result.speed_mps = value.speed_mps;
  result.course_degrees = value.course_degrees;
  result.timestamp_ms = value.timestamp_ms;
  result.is_mock = value.is_mock;
  return true;
}

inline nativeapi::Location to_cpp_location(const native_location_t& value) {
  nativeapi::Location result = {};
  (void)try_to_cpp_location(value, result);
  return result;
}

inline native_location_query_result_t to_c_location_query_result(const nativeapi::LocationQueryResult& value) {
  native_location_query_result_t result = {};
  result.status = to_c_location_status(value.status);
  result.location = to_c_location(value.location);
  result.error_message = to_c_str(value.error_message);
  return result;
}

inline bool try_to_cpp_location_query_result(const native_location_query_result_t& value, nativeapi::LocationQueryResult& result) {
  result = {};
  result.status = to_cpp_location_status(value.status);
  if (!try_to_cpp_location(value.location, result.location)) return false;
  result.error_message = value.error_message ? value.error_message : "";
  return true;
}

inline nativeapi::LocationQueryResult to_cpp_location_query_result(const native_location_query_result_t& value) {
  nativeapi::LocationQueryResult result = {};
  (void)try_to_cpp_location_query_result(value, result);
  return result;
}

#endif  // __cplusplus
