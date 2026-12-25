#include <napi/native_api.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "../../foundation/log.h"
#include "../../location_manager.h"
#include "../../location_manager_internal.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace nativeapi {
namespace {

constexpr int32_t kBundleFlagGetWithApplication = 0x00000001;
constexpr int32_t kOhosPermissionGranted = 0;

// @ohos.geoLocationManager LocationRequestPriority & LocationRequestScenario constants.
constexpr int32_t kPriorityAccuracy = 0x200;
constexpr int32_t kPriorityLowPower = 0x201;
constexpr int32_t kPriorityFirstFix = 0x202;
constexpr int32_t kScenarioUnset = 0x300;
constexpr int32_t kScenarioNavigation = 0x301;
constexpr int32_t kLocatingPriorityAccuracy = 0x501;
constexpr int32_t kLocatingPrioritySpeed = 0x502;

bool SetInt32Prop(napi_env env, napi_value obj, const char* key, int32_t value) {
  napi_value val = nullptr;
  if (napi_create_int32(env, value, &val) != napi_ok || !val ||
      napi_set_named_property(env, obj, key, val) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  return true;
}

bool SetDoubleProp(napi_env env, napi_value obj, const char* key, double value) {
  napi_value val = ohos::js::Number(env, value);
  if (!val || napi_set_named_property(env, obj, key, val) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  return true;
}

bool SetStringProp(napi_env env, napi_value obj, const char* key, const std::string& value) {
  napi_value val = ohos::js::CreateString(env, value);
  if (!val || napi_set_named_property(env, obj, key, val) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  return true;
}

bool QueryAccessTokenId(napi_env env, uint32_t& out_token_id) {
  napi_value bundle_mgr = nullptr;
  napi_value bundle_info = nullptr;
  napi_value app_info = nullptr;
  napi_value token_val = nullptr;
  if (!ohos::js::Module(env, "@ohos.bundle.bundleManager", bundle_mgr) ||
      !ohos::js::Call(env, bundle_mgr, "getBundleInfoForSelfSync",
                      {ohos::js::Number(env, kBundleFlagGetWithApplication)}, bundle_info) ||
      !ohos::js::Property(env, bundle_info, "appInfo", app_info) ||
      !ohos::js::Property(env, app_info, "accessTokenId", token_val)) {
    return false;
  }
  uint32_t token = 0;
  if (napi_get_value_uint32(env, token_val, &token) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  out_token_id = token;
  return true;
}

bool CheckOhosPermission(napi_env env, const std::string& permission_name) {
  uint32_t token_id = 0;
  if (!QueryAccessTokenId(env, token_id)) {
    return false;
  }
  napi_value module = nullptr;
  napi_value at_manager = nullptr;
  if (!ohos::js::Module(env, "@ohos.abilityAccessCtrl", module) || !module ||
      !ohos::js::Call(env, module, "createAtManager", {}, at_manager) || !at_manager) {
    return false;
  }
  napi_value token_arg = nullptr;
  if (napi_create_uint32(env, token_id, &token_arg) != napi_ok || !token_arg) {
    ohos::js::ClearException(env);
    return false;
  }
  napi_value perm_arg = ohos::js::CreateString(env, permission_name);
  if (!perm_arg) {
    return false;
  }
  napi_value res = nullptr;
  if (!ohos::js::Call(env, at_manager, "checkAccessTokenSync", {token_arg, perm_arg}, res) ||
      !res) {
    return false;
  }
  int32_t grant = -1;
  if (napi_get_value_int32(env, res, &grant) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  return grant == kOhosPermissionGranted;
}

// HarmonyOS NEXT dual-permission check:
// - Approximate location requires ohos.permission.APPROXIMATELY_LOCATION.
// - Precise location requires BOTH APPROXIMATELY_LOCATION and LOCATION (requesting
//   precise mode with only LOCATION or without APPROXIMATELY_LOCATION throws error 201).
// When only APPROXIMATELY_LOCATION is granted, automatically downgrade to coarse mode.
struct OhosLocationPermissions {
  bool has_approximate = false;
  bool has_precise = false;
};

OhosLocationPermissions CheckLocationPermissions(napi_env env) {
  OhosLocationPermissions perms;
  perms.has_approximate = CheckOhosPermission(env, "ohos.permission.APPROXIMATELY_LOCATION");
  perms.has_precise =
      perms.has_approximate && CheckOhosPermission(env, "ohos.permission.LOCATION");
  return perms;
}

LocationStatus MapOhosLocationError(napi_env env, napi_value error, std::string& message_out) {
  message_out = ohos::js::ErrorMessage(env, error);
  int32_t code = 0;
  if (ohos::js::ErrorCode(env, error, code)) {
    if (message_out.empty()) {
      message_out = "OpenHarmony geoLocationManager error " + std::to_string(code);
    }
    switch (code) {
      case 201:
        return LocationStatus::PermissionDenied;
      case 801:
        return LocationStatus::Unsupported;
      case 3301000:
      case 3301100:
        return LocationStatus::ServiceDisabled;
      case 3301200:
        if (message_out.find("timeout") != std::string::npos ||
            message_out.find("Timeout") != std::string::npos) {
          return LocationStatus::Timeout;
        }
        return LocationStatus::Failed;
      case 3301300:
        return LocationStatus::NetworkError;
      default:
        return LocationStatus::Failed;
    }
  }
  return LocationStatus::Failed;
}

Location ParseOhosLocation(napi_env env, napi_value obj) {
  Location loc;
  if (!env || !obj) {
    return loc;
  }
  double val = 0.0;
  if (ohos::js::DoubleProperty(env, obj, "latitude", val)) {
    loc.latitude = val;
  }
  if (ohos::js::DoubleProperty(env, obj, "longitude", val)) {
    loc.longitude = val;
  }
  if (ohos::js::DoubleProperty(env, obj, "altitude", val)) {
    loc.altitude = val;
  }
  if (ohos::js::DoubleProperty(env, obj, "accuracy", val)) {
    loc.horizontal_accuracy = val;
  }
  if (ohos::js::DoubleProperty(env, obj, "altitudeAccuracy", val)) {
    loc.vertical_accuracy = val;
  }
  if (ohos::js::DoubleProperty(env, obj, "speed", val)) {
    loc.speed_mps = val;
  }
  if (ohos::js::DoubleProperty(env, obj, "direction", val)) {
    loc.course_degrees = val;
  }
  if (ohos::js::DoubleProperty(env, obj, "timeStamp", val)) {
    loc.timestamp_ms = static_cast<int64_t>(val);
  }
  loc.is_mock = false;
  return detail::SanitizeLocation(loc);
}

napi_value BuildCurrentLocationRequest(napi_env env,
                                       const LocationOptions& options,
                                       bool has_precise) {
  napi_value req = nullptr;
  if (napi_create_object(env, &req) != napi_ok || !req) {
    ohos::js::ClearException(env);
    return nullptr;
  }

  const LocationAccuracy effective_accuracy =
      has_precise ? options.accuracy : LocationAccuracy::Reduced;

  int32_t priority = kPriorityFirstFix;
  int32_t locating_priority = kLocatingPrioritySpeed;
  int32_t scenario = kScenarioUnset;
  double max_accuracy = 100.0;

  switch (effective_accuracy) {
    case LocationAccuracy::Reduced:
      priority = kPriorityLowPower;
      locating_priority = kLocatingPrioritySpeed;
      scenario = kScenarioUnset;
      max_accuracy = 5000.0;
      break;
    case LocationAccuracy::HundredMeters:
      priority = kPriorityFirstFix;
      locating_priority = kLocatingPrioritySpeed;
      scenario = kScenarioUnset;
      max_accuracy = 100.0;
      break;
    case LocationAccuracy::TenMeters:
      priority = kPriorityAccuracy;
      locating_priority = kLocatingPriorityAccuracy;
      scenario = kScenarioUnset;
      max_accuracy = 10.0;
      break;
    case LocationAccuracy::Best:
      priority = kPriorityAccuracy;
      locating_priority = kLocatingPriorityAccuracy;
      scenario = kScenarioUnset;
      max_accuracy = 0.0;
      break;
    case LocationAccuracy::BestForNavigation:
      priority = kPriorityAccuracy;
      locating_priority = kLocatingPriorityAccuracy;
      scenario = kScenarioNavigation;
      max_accuracy = 0.0;
      break;
  }

  SetInt32Prop(env, req, "priority", priority);
  SetInt32Prop(env, req, "locatingPriority", locating_priority);
  SetInt32Prop(env, req, "scenario", scenario);
  SetDoubleProp(env, req, "maxAccuracy", max_accuracy);
  SetInt32Prop(env, req, "timeoutMs",
               static_cast<int32_t>(std::min<int64_t>(options.timeout_ms, 300000)));
  return req;
}

napi_value BuildContinuousLocationRequest(napi_env env,
                                          const LocationOptions& options,
                                          bool has_precise) {
  napi_value req = nullptr;
  if (napi_create_object(env, &req) != napi_ok || !req) {
    ohos::js::ClearException(env);
    return nullptr;
  }

  const LocationAccuracy effective_accuracy =
      has_precise ? options.accuracy : LocationAccuracy::Reduced;

  int32_t priority = kPriorityFirstFix;
  int32_t scenario = kScenarioUnset;
  double max_accuracy = 100.0;

  switch (effective_accuracy) {
    case LocationAccuracy::Reduced:
      priority = kPriorityLowPower;
      max_accuracy = 5000.0;
      break;
    case LocationAccuracy::HundredMeters:
      priority = kPriorityFirstFix;
      max_accuracy = 100.0;
      break;
    case LocationAccuracy::TenMeters:
      priority = kPriorityAccuracy;
      max_accuracy = 10.0;
      break;
    case LocationAccuracy::Best:
      priority = kPriorityAccuracy;
      max_accuracy = 0.0;
      break;
    case LocationAccuracy::BestForNavigation:
      priority = kPriorityAccuracy;
      scenario = kScenarioNavigation;
      max_accuracy = 0.0;
      break;
  }

  const int32_t time_interval_sec =
      static_cast<int32_t>(std::max<int64_t>(1, options.interval_ms / 1000));
  SetInt32Prop(env, req, "priority", priority);
  SetInt32Prop(env, req, "scenario", scenario);
  SetInt32Prop(env, req, "timeInterval", time_interval_sec);
  SetDoubleProp(env, req, "distanceInterval", std::max(0.0, options.distance_filter_meters));
  SetDoubleProp(env, req, "maxAccuracy", max_accuracy);
  return req;
}

std::vector<std::shared_ptr<GeoPlace>> ParseOhosGeoAddressArray(napi_env env, napi_value arr) {
  std::vector<std::shared_ptr<GeoPlace>> places;
  if (!env || !arr) {
    return places;
  }
  bool is_array = false;
  if (napi_is_array(env, arr, &is_array) != napi_ok || !is_array) {
    ohos::js::ClearException(env);
    return places;
  }
  uint32_t len = 0;
  if (napi_get_array_length(env, arr, &len) != napi_ok) {
    ohos::js::ClearException(env);
    return places;
  }
  places.reserve(len);
  for (uint32_t i = 0; i < len; ++i) {
    napi_value item = nullptr;
    if (napi_get_element(env, arr, i, &item) != napi_ok || !item) {
      ohos::js::ClearException(env);
      continue;
    }
    detail::GeoPlaceData data;
    data.name = ohos::js::StringProperty(env, item, "placeName");
    data.country = ohos::js::StringProperty(env, item, "countryName");
    data.country_code = ohos::js::StringProperty(env, item, "countryCode");
    data.administrative_area = ohos::js::StringProperty(env, item, "administrativeArea");
    data.locality = ohos::js::StringProperty(env, item, "locality");
    data.sub_locality = ohos::js::StringProperty(env, item, "subLocality");
    std::string road = ohos::js::StringProperty(env, item, "roadName");
    std::string sub_road = ohos::js::StringProperty(env, item, "subRoadName");
    if (!road.empty() && !sub_road.empty()) {
      data.thoroughfare = road + " " + sub_road;
    } else if (!road.empty()) {
      data.thoroughfare = road;
    } else {
      data.thoroughfare = sub_road;
    }
    data.postal_code = ohos::js::StringProperty(env, item, "postalCode");
    ohos::js::DoubleProperty(env, item, "latitude", data.latitude);
    ohos::js::DoubleProperty(env, item, "longitude", data.longitude);

    napi_value descs = nullptr;
    if (ohos::js::Property(env, item, "descriptions", descs) && descs) {
      bool descs_is_arr = false;
      if (napi_is_array(env, descs, &descs_is_arr) == napi_ok && descs_is_arr) {
        uint32_t dlen = 0;
        if (napi_get_array_length(env, descs, &dlen) == napi_ok) {
          for (uint32_t j = 0; j < dlen; ++j) {
            napi_value dval = nullptr;
            if (napi_get_element(env, descs, j, &dval) == napi_ok && dval) {
              std::string part = ohos::js::String(env, dval);
              if (!part.empty()) {
                if (!data.formatted_address.empty()) {
                  data.formatted_address += ", ";
                }
                data.formatted_address += part;
              }
            }
          }
        }
      }
      ohos::js::ClearException(env);
    }

    places.push_back(detail::LocationInternalAccess::CreateGeoPlace(std::move(data)));
  }
  return places;
}

bool QueryLocationEnabledInEnv(napi_env env) {
  napi_value module = nullptr;
  napi_value res = nullptr;
  if (!ohos::js::Module(env, "@ohos.geoLocationManager", module) || !module ||
      !ohos::js::Call(env, module, "isLocationEnabled", {}, res) || !res) {
    return false;
  }
  bool enabled = false;
  if (napi_get_value_bool(env, res, &enabled) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  return enabled;
}

bool QueryGeocoderAvailableInEnv(napi_env env) {
  napi_value module = nullptr;
  napi_value res = nullptr;
  if (!ohos::js::Module(env, "@ohos.geoLocationManager", module) || !module ||
      !ohos::js::Call(env, module, "isGeocoderAvailable", {}, res) || !res) {
    return false;
  }
  bool available = false;
  if (napi_get_value_bool(env, res, &available) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  return available;
}

struct ContinuousCallbackBox {
  std::mutex mutex;
  std::atomic<bool> active{true};
  std::function<void(const Location&)> on_update;

  void Deactivate() {
    active.store(false, std::memory_order_release);
    std::lock_guard<std::mutex> lock(mutex);
    on_update = nullptr;
  }
};

struct ContinuousCallbackHolder {
  std::shared_ptr<ContinuousCallbackBox> box;
};

void FinalizeContinuousCallbackHolder(napi_env /*env*/,
                                      void* finalize_data,
                                      void* /*finalize_hint*/) {
  delete static_cast<ContinuousCallbackHolder*>(finalize_data);
}

napi_value OnOhosLocationChange(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value argv[1] = {nullptr};
  void* data = nullptr;
  if (napi_get_cb_info(env, info, &argc, argv, nullptr, &data) != napi_ok || !data || argc < 1) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  auto* holder = static_cast<ContinuousCallbackHolder*>(data);
  if (!holder || !holder->box || !holder->box->active.load(std::memory_order_acquire) || !argv[0]) {
    return nullptr;
  }
  std::function<void(const Location&)> cb;
  {
    std::lock_guard<std::mutex> lock(holder->box->mutex);
    cb = holder->box->on_update;
  }
  if (cb) {
    cb(ParseOhosLocation(env, argv[0]));
  }
  return nullptr;
}

}  // namespace

class LocationManager::Impl {
 public:
  Impl() : tracker(std::make_shared<detail::SingleLocationRequestTracker>()) {}

  ~Impl() {
    tracker->CancelAll(LocationStatus::Cancelled, "LocationManager destroyed");
    uint64_t token = 0;
    std::shared_ptr<ContinuousCallbackBox> box;
    {
      std::lock_guard<std::mutex> lock(continuous_mutex);
      token = cleanup_token;
      cleanup_token = 0;
      box = std::move(active_box);
      listener_ref = nullptr;
      listener_generation = 0;
    }
    if (box) {
      box->Deactivate();
    }
    if (token != 0) {
      ohos::RemoveEnvironmentCleanup(token);
    }
  }

  std::shared_ptr<detail::SingleLocationRequestTracker> tracker;
  std::atomic<bool> updating{false};
  std::mutex continuous_mutex;
  napi_ref listener_ref = nullptr;
  uint64_t listener_generation = 0;
  uint64_t cleanup_token = 0;
  std::shared_ptr<ContinuousCallbackBox> active_box;
};

LocationManager::LocationManager() : pimpl_(std::make_unique<Impl>()) {}

LocationManager::~LocationManager() {
  ShutdownEmitter();
  StopUpdating();
}

LocationManager& LocationManager::GetInstance() {
  static LocationManager instance;
  return instance;
}

bool LocationManager::IsSupported() {
  return true;
}

bool LocationManager::IsGeocodingSupported() {
  if (!ohos::IsInitialized()) {
    return false;
  }
  bool available = false;
  ohos::WithEnvironment([&available](napi_env env) {
    available = QueryGeocoderAvailableInEnv(env);
  });
  return available;
}

bool LocationManager::IsLocationServiceEnabled() const {
  if (!ohos::IsInitialized()) {
    return false;
  }
  bool enabled = false;
  ohos::WithEnvironment([&enabled](napi_env env) {
    enabled = QueryLocationEnabledInEnv(env);
  });
  return enabled;
}

LocationRequestId LocationManager::RequestSingleLocation(
    const LocationOptions& options,
    std::function<void(const LocationQueryResult&)> callback) {
  const LocationOptions sanitized = detail::SanitizeLocationOptions(options);
  auto tracker = pimpl_->tracker;
  LocationRequestId req_id = tracker->Register(std::move(callback));

  if (!ohos::IsInitialized()) {
    LocationQueryResult res;
    res.status = LocationStatus::Failed;
    res.error_message = "OpenHarmony runtime is not initialized";
    tracker->Complete(req_id, std::move(res));
    return req_id;
  }

  const bool posted = ohos::Post([req_id, sanitized, tracker]() {
    if (!tracker->IsPending(req_id)) {
      return;
    }
    const bool ran = ohos::WithEnvironment([req_id, sanitized, tracker](napi_env env) {
      if (!tracker->IsPending(req_id)) {
        return;
      }
      if (!QueryLocationEnabledInEnv(env)) {
        LocationQueryResult res;
        res.status = LocationStatus::ServiceDisabled;
        res.error_message = "Location services are disabled";
        tracker->Complete(req_id, std::move(res));
        return;
      }

      const OhosLocationPermissions perms = CheckLocationPermissions(env);
      if (!perms.has_approximate) {
        LocationQueryResult res;
        res.status = LocationStatus::PermissionDenied;
        res.error_message =
            "Missing ohos.permission.APPROXIMATELY_LOCATION (required for both coarse and precise location)";
        tracker->Complete(req_id, std::move(res));
        return;
      }

      napi_value module = nullptr;
      if (!ohos::js::Module(env, "@ohos.geoLocationManager", module) || !module) {
        LocationQueryResult res;
        res.status = LocationStatus::Unsupported;
        res.error_message = "Failed to load @ohos.geoLocationManager";
        tracker->Complete(req_id, std::move(res));
        return;
      }

      napi_value req = BuildCurrentLocationRequest(env, sanitized, perms.has_precise);
      if (!req) {
        LocationQueryResult res;
        res.status = LocationStatus::Failed;
        res.error_message = "Failed to construct CurrentLocationRequest";
        tracker->Complete(req_id, std::move(res));
        return;
      }

      napi_value promise = nullptr;
      if (!ohos::js::Call(env, module, "getCurrentLocation", {req}, promise) || !promise) {
        LocationQueryResult res;
        res.status = LocationStatus::Failed;
        res.error_message = "geoLocationManager.getCurrentLocation() call failed";
        tracker->Complete(req_id, std::move(res));
        return;
      }

      if (ohos::js::IsPromise(env, promise)) {
        const bool attached = ohos::AttachPromiseCallbacks(
            env, promise,
            [req_id, tracker](napi_env res_env, napi_value val) {
              LocationQueryResult res;
              res.status = LocationStatus::Ok;
              res.location = ParseOhosLocation(res_env, val);
              tracker->Complete(req_id, std::move(res));
            },
            [req_id, tracker](napi_env err_env, napi_value err) {
              LocationQueryResult res;
              res.status = MapOhosLocationError(err_env, err, res.error_message);
              tracker->Complete(req_id, std::move(res));
            },
            [req_id, tracker]() {
              tracker->Cancel(req_id, "OpenHarmony environment detached");
            });
        if (!attached) {
          LocationQueryResult res;
          res.status = LocationStatus::Failed;
          res.error_message = "Failed to attach promise callbacks for getCurrentLocation";
          tracker->Complete(req_id, std::move(res));
        }
      } else {
        LocationQueryResult res;
        res.status = LocationStatus::Ok;
        res.location = ParseOhosLocation(env, promise);
        tracker->Complete(req_id, std::move(res));
      }
    });
    if (!ran) {
      LocationQueryResult res;
      res.status = LocationStatus::Failed;
      res.error_message = "OpenHarmony N-API environment unavailable";
      tracker->Complete(req_id, std::move(res));
    }
  });

  if (!posted) {
    LocationQueryResult res;
    res.status = LocationStatus::Failed;
    res.error_message = "Failed to post single location request to OpenHarmony UI thread";
    tracker->Complete(req_id, std::move(res));
  }
  return req_id;
}

bool LocationManager::CancelSingleLocation(LocationRequestId request_id) {
  return pimpl_->tracker->Cancel(request_id, "Single location request cancelled");
}

bool LocationManager::IsSingleLocationPending(LocationRequestId request_id) const {
  return pimpl_->tracker->IsPending(request_id);
}

bool LocationManager::StartUpdating(const LocationOptions& options) {
  if (!ohos::IsInitialized()) {
    EmitAsync<LocationFailedEvent>(LocationStatus::Failed,
                                   "OpenHarmony runtime is not initialized");
    return false;
  }

  StopUpdating();
  const LocationOptions sanitized = detail::SanitizeLocationOptions(options);
  bool started = false;

  auto guarded_update =
      CreateGuardedCallback(std::function<void(const Location&)>([this](const Location& loc) {
        if (pimpl_->updating.load(std::memory_order_acquire)) {
          EmitAsync<LocationUpdatedEvent>(loc);
        }
      }));

  ohos::WithEnvironment([this, sanitized, guarded_update, &started](napi_env env) {
    if (!QueryLocationEnabledInEnv(env)) {
      EmitAsync<LocationFailedEvent>(LocationStatus::ServiceDisabled,
                                     "Location services are disabled");
      return;
    }

    const OhosLocationPermissions perms = CheckLocationPermissions(env);
    if (!perms.has_approximate) {
      EmitAsync<LocationFailedEvent>(
          LocationStatus::PermissionDenied,
          "Missing ohos.permission.APPROXIMATELY_LOCATION");
      return;
    }

    napi_value module = nullptr;
    if (!ohos::js::Module(env, "@ohos.geoLocationManager", module) || !module) {
      EmitAsync<LocationFailedEvent>(LocationStatus::Unsupported,
                                     "Failed to load @ohos.geoLocationManager");
      return;
    }

    napi_value req = BuildContinuousLocationRequest(env, sanitized, perms.has_precise);
    napi_value event_name = ohos::js::CreateString(env, "locationChange");
    if (!req || !event_name) {
      EmitAsync<LocationFailedEvent>(LocationStatus::Failed,
                                     "Failed to create locationChange arguments");
      return;
    }

    auto box = std::make_shared<ContinuousCallbackBox>();
    box->on_update = guarded_update;
    auto* holder = new ContinuousCallbackHolder{box};
    napi_value fn = nullptr;
    if (napi_create_function(env, "nativeapiOnLocationChange", NAPI_AUTO_LENGTH,
                             &OnOhosLocationChange, holder, &fn) != napi_ok ||
        !fn) {
      ohos::js::ClearException(env);
      delete holder;
      EmitAsync<LocationFailedEvent>(LocationStatus::Failed,
                                     "Failed to create locationChange N-API callback");
      return;
    }

    if (napi_add_finalizer(env, fn, holder, &FinalizeContinuousCallbackHolder, nullptr, nullptr) !=
        napi_ok) {
      ohos::js::ClearException(env);
      delete holder;
      EmitAsync<LocationFailedEvent>(LocationStatus::Failed,
                                     "Failed to attach finalizer to locationChange callback");
      return;
    }

    napi_ref ref = nullptr;
    if (napi_create_reference(env, fn, 1, &ref) != napi_ok || !ref) {
      ohos::js::ClearException(env);
      box->Deactivate();
      EmitAsync<LocationFailedEvent>(LocationStatus::Failed,
                                     "Failed to pin locationChange N-API callback");
      return;
    }

    napi_value unused = nullptr;
    if (!ohos::js::Call(env, module, "on", {event_name, req, fn}, unused)) {
      napi_delete_reference(env, ref);
      box->Deactivate();
      EmitAsync<LocationFailedEvent>(LocationStatus::Failed,
                                     "geoLocationManager.on('locationChange') failed");
      return;
    }

    const uint64_t gen = ohos::EnvironmentGeneration();
    uint64_t old_cleanup_token = 0;
    std::shared_ptr<ContinuousCallbackBox> old_box;
    {
      std::lock_guard<std::mutex> lock(pimpl_->continuous_mutex);
      old_box = std::move(pimpl_->active_box);
      old_cleanup_token = pimpl_->cleanup_token;
      pimpl_->cleanup_token = 0;
      pimpl_->active_box = box;
      pimpl_->listener_ref = ref;
      pimpl_->listener_generation = gen;
      pimpl_->updating.store(true, std::memory_order_release);
    }
    if (old_box) {
      old_box->Deactivate();
    }
    if (old_cleanup_token != 0) {
      ohos::RemoveEnvironmentCleanup(old_cleanup_token);
    }

    const uint64_t new_token = ohos::AddEnvironmentCleanup(gen, [this, box, gen]() {
      box->Deactivate();
      std::lock_guard<std::mutex> clean_lock(pimpl_->continuous_mutex);
      if (pimpl_->active_box == box && pimpl_->listener_generation == gen) {
        pimpl_->updating.store(false, std::memory_order_release);
        pimpl_->active_box.reset();
        pimpl_->listener_ref = nullptr;
        pimpl_->listener_generation = 0;
        pimpl_->cleanup_token = 0;
      }
    });

    bool stale_token = false;
    {
      std::lock_guard<std::mutex> lock(pimpl_->continuous_mutex);
      if (pimpl_->active_box == box && pimpl_->listener_generation == gen) {
        pimpl_->cleanup_token = new_token;
      } else {
        stale_token = (new_token != 0);
      }
    }
    if (stale_token) {
      ohos::RemoveEnvironmentCleanup(new_token);
    }

    started = true;
  });

  return started;
}

void LocationManager::StopUpdating() {
  if (!pimpl_->updating.exchange(false, std::memory_order_acq_rel)) {
    return;
  }

  napi_ref ref_to_release = nullptr;
  uint64_t ref_gen = 0;
  std::shared_ptr<ContinuousCallbackBox> box_to_stop;
  uint64_t token_to_remove = 0;

  {
    std::lock_guard<std::mutex> lock(pimpl_->continuous_mutex);
    ref_to_release = pimpl_->listener_ref;
    ref_gen = pimpl_->listener_generation;
    box_to_stop = std::move(pimpl_->active_box);
    token_to_remove = pimpl_->cleanup_token;
    pimpl_->listener_ref = nullptr;
    pimpl_->listener_generation = 0;
    pimpl_->cleanup_token = 0;
  }

  if (box_to_stop) {
    box_to_stop->Deactivate();
  }

  if (token_to_remove != 0) {
    ohos::RemoveEnvironmentCleanup(token_to_remove);
  }

  if (ref_to_release && ref_gen != 0 && ohos::EnvironmentGeneration() == ref_gen) {
    ohos::WithEnvironment([ref_to_release, ref_gen](napi_env env) {
      if (ohos::EnvironmentGeneration() != ref_gen) {
        return;
      }
      napi_value fn = nullptr;
      if (napi_get_reference_value(env, ref_to_release, &fn) == napi_ok && fn) {
        napi_value module = nullptr;
        napi_value event_name = ohos::js::CreateString(env, "locationChange");
        napi_value unused = nullptr;
        if (event_name && ohos::js::Module(env, "@ohos.geoLocationManager", module) && module) {
          ohos::js::Call(env, module, "off", {event_name, fn}, unused);
        }
      }
      ohos::js::ClearException(env);
      napi_delete_reference(env, ref_to_release);
    });
  }
}

bool LocationManager::IsUpdating() const {
  return pimpl_->updating.load(std::memory_order_acquire);
}

void LocationManager::ReverseGeocode(
    double latitude,
    double longitude,
    const std::string& locale,
    std::function<void(std::shared_ptr<GeocodeSession>)> callback) {
  detail::OnceLocationCallback<std::shared_ptr<GeocodeSession>> once(std::move(callback));
  if (!detail::IsValidCoordinate(latitude, longitude)) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        LocationStatus::Failed, "Invalid latitude or longitude"));
    return;
  }
  if (!ohos::IsInitialized()) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        LocationStatus::Failed, "OpenHarmony runtime is not initialized"));
    return;
  }

  const bool posted = ohos::Post([latitude, longitude, locale, once]() {
    const bool ran = ohos::WithEnvironment([latitude, longitude, locale, once](napi_env env) {
      if (!QueryGeocoderAvailableInEnv(env)) {
        once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
            LocationStatus::Unsupported, "OpenHarmony geocoder service is unavailable"));
        return;
      }
      napi_value module = nullptr;
      if (!ohos::js::Module(env, "@ohos.geoLocationManager", module) || !module) {
        once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
            LocationStatus::Unsupported, "Failed to load @ohos.geoLocationManager"));
        return;
      }
      napi_value req = nullptr;
      if (napi_create_object(env, &req) != napi_ok || !req) {
        ohos::js::ClearException(env);
        once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
            LocationStatus::Failed, "Failed to create ReverseGeoCodeRequest"));
        return;
      }
      SetDoubleProp(env, req, "latitude", latitude);
      SetDoubleProp(env, req, "longitude", longitude);
      SetInt32Prop(env, req, "maxItems", 5);
      if (!locale.empty()) {
        SetStringProp(env, req, "locale", locale);
      }

      napi_value promise = nullptr;
      if (!ohos::js::Call(env, module, "getAddressesFromLocation", {req}, promise) || !promise) {
        once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
            LocationStatus::Failed, "geoLocationManager.getAddressesFromLocation failed"));
        return;
      }

      if (ohos::js::IsPromise(env, promise)) {
        const bool attached = ohos::AttachPromiseCallbacks(
            env, promise,
            [once](napi_env res_env, napi_value val) {
              auto places = ParseOhosGeoAddressArray(res_env, val);
              once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
                  LocationStatus::Ok, {}, std::move(places)));
            },
            [once](napi_env err_env, napi_value err) {
              std::string msg;
              LocationStatus st = MapOhosLocationError(err_env, err, msg);
              once.Complete(
                  detail::LocationInternalAccess::CreateGeocodeSession(st, std::move(msg)));
            },
            [once]() {
              once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
                  LocationStatus::Cancelled, "OpenHarmony environment detached"));
            });
        if (!attached) {
          once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
              LocationStatus::Failed, "Failed to attach promise callbacks"));
        }
      } else {
        auto places = ParseOhosGeoAddressArray(env, promise);
        once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
            LocationStatus::Ok, {}, std::move(places)));
      }
    });
    if (!ran) {
      once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
          LocationStatus::Failed, "OpenHarmony N-API environment unavailable"));
    }
  });
  if (!posted) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        LocationStatus::Failed, "Failed to post ReverseGeocode to OpenHarmony UI thread"));
  }
}

void LocationManager::GeocodeAddress(
    const std::string& address,
    const std::string& locale,
    std::function<void(std::shared_ptr<GeocodeSession>)> callback) {
  detail::OnceLocationCallback<std::shared_ptr<GeocodeSession>> once(std::move(callback));
  if (address.empty()) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        LocationStatus::Failed, "Address must not be empty"));
    return;
  }
  if (!ohos::IsInitialized()) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        LocationStatus::Failed, "OpenHarmony runtime is not initialized"));
    return;
  }

  const bool posted = ohos::Post([address, locale, once]() {
    const bool ran = ohos::WithEnvironment([address, locale, once](napi_env env) {
      if (!QueryGeocoderAvailableInEnv(env)) {
        once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
            LocationStatus::Unsupported, "OpenHarmony geocoder service is unavailable"));
        return;
      }
      napi_value module = nullptr;
      if (!ohos::js::Module(env, "@ohos.geoLocationManager", module) || !module) {
        once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
            LocationStatus::Unsupported, "Failed to load @ohos.geoLocationManager"));
        return;
      }
      napi_value req = nullptr;
      if (napi_create_object(env, &req) != napi_ok || !req) {
        ohos::js::ClearException(env);
        once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
            LocationStatus::Failed, "Failed to create GeoCodeRequest"));
        return;
      }
      SetStringProp(env, req, "description", address);
      SetInt32Prop(env, req, "maxItems", 5);
      if (!locale.empty()) {
        SetStringProp(env, req, "locale", locale);
      }

      napi_value promise = nullptr;
      if (!ohos::js::Call(env, module, "getAddressesFromLocationName", {req}, promise) ||
          !promise) {
        once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
            LocationStatus::Failed, "geoLocationManager.getAddressesFromLocationName failed"));
        return;
      }

      if (ohos::js::IsPromise(env, promise)) {
        const bool attached = ohos::AttachPromiseCallbacks(
            env, promise,
            [once](napi_env res_env, napi_value val) {
              auto places = ParseOhosGeoAddressArray(res_env, val);
              once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
                  LocationStatus::Ok, {}, std::move(places)));
            },
            [once](napi_env err_env, napi_value err) {
              std::string msg;
              LocationStatus st = MapOhosLocationError(err_env, err, msg);
              once.Complete(
                  detail::LocationInternalAccess::CreateGeocodeSession(st, std::move(msg)));
            },
            [once]() {
              once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
                  LocationStatus::Cancelled, "OpenHarmony environment detached"));
            });
        if (!attached) {
          once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
              LocationStatus::Failed, "Failed to attach promise callbacks"));
        }
      } else {
        auto places = ParseOhosGeoAddressArray(env, promise);
        once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
            LocationStatus::Ok, {}, std::move(places)));
      }
    });
    if (!ran) {
      once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
          LocationStatus::Failed, "OpenHarmony N-API environment unavailable"));
    }
  });
  if (!posted) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        LocationStatus::Failed, "Failed to post GeocodeAddress to OpenHarmony UI thread"));
  }
}

void LocationManager::StartEventListening() {}

void LocationManager::StopEventListening() {}

}  // namespace nativeapi
