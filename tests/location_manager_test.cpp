#include "../src/capi/location_manager_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/foundation/handle_table.h"
#include "../src/foundation/id_allocator.h"
#include "../src/location_manager.h"
#include "../src/location_manager_internal.h"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace nativeapi;

int g_checks = 0;

void Check(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << std::endl;
    std::exit(1);
  }
  ++g_checks;
}

bool ApproxEqual(double a, double b, double eps) {
  return std::fabs(a - b) <= eps;
}

class FakeMainThread {
 public:
  FakeMainThread() : main_id_(std::this_thread::get_id()) {
    SetMainThreadDispatcher(
        [this](std::function<void()> fn) {
          std::lock_guard<std::mutex> lock(mutex_);
          queue_.push_back(std::move(fn));
          return true;
        },
        [this]() { return std::this_thread::get_id() == main_id_; });
  }

  ~FakeMainThread() { SetMainThreadDispatcher(nullptr, nullptr); }

  size_t Drain() {
    size_t ran = 0;
    while (true) {
      std::deque<std::function<void()>> batch;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty()) {
          break;
        }
        batch.swap(queue_);
      }
      for (auto& fn : batch) {
        if (fn) {
          fn();
          ++ran;
        }
      }
    }
    return ran;
  }

  size_t Pending() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return queue_.size();
  }

 private:
  std::thread::id main_id_;
  mutable std::mutex mutex_;
  std::deque<std::function<void()>> queue_;
};

void TestIdTypeTags53And54() {
  static_assert(IdTypeTag<GeoPlace>::value == 53, "GeoPlace IdTypeTag must be slot 53");
  static_assert(IdTypeTag<GeocodeSession>::value == 54, "GeocodeSession IdTypeTag must be slot 54");
  Check(IdTypeTag<GeoPlace>::value == 53u, "IdTypeTag<GeoPlace> equals 53");
  Check(IdTypeTag<GeocodeSession>::value == 54u, "IdTypeTag<GeocodeSession> equals 54");

  detail::GeoPlaceData pdata;
  pdata.name = "Zhongguancun";
  pdata.country = "China";
  pdata.country_code = "CN";
  pdata.administrative_area = "Beijing";
  pdata.locality = "Beijing";
  pdata.sub_locality = "Haidian District";
  pdata.thoroughfare = "Zhongguancun St 1";
  pdata.postal_code = "100080";
  pdata.latitude = 39.983424;
  pdata.longitude = 116.322987;

  auto place = detail::LocationInternalAccess::CreateGeoPlace(pdata);
  auto session = detail::LocationInternalAccess::CreateGeocodeSession(LocationStatus::Ok, {}, {place});

  const HandleValue place_h = HandleTable::GetInstance().Insert(place);
  const HandleValue session_h = HandleTable::GetInstance().Insert(session);

  Check(place_h != kInvalidHandle, "GeoPlace inserts into HandleTable");
  Check(session_h != kInvalidHandle, "GeocodeSession inserts into HandleTable");
  Check(HandleTable::GetInstance().GetTypeTag(place_h) == 53u, "GeoPlace HandleTable tag is 53");
  Check(HandleTable::GetInstance().GetTypeTag(session_h) == 54u,
        "GeocodeSession HandleTable tag is 54");

  // Type confusion guard: resolving GeoPlace handle as GeocodeSession must fail.
  Check(HandleTable::GetInstance().Resolve<GeocodeSession>(place_h) == nullptr,
        "GeoPlace handle rejected as GeocodeSession");
  Check(HandleTable::GetInstance().Resolve<GeoPlace>(session_h) == nullptr,
        "GeocodeSession handle rejected as GeoPlace");

  // Exercise C ABI getters on both handles.
  char* name = native_geo_place_get_name(place_h);
  Check(name && std::strcmp(name, "Zhongguancun") == 0, "C ABI GeoPlace name");
  free_c_str(name);

  char* formatted = native_geo_place_get_formatted_address(place_h);
  Check(formatted && std::strstr(formatted, "Haidian District") != nullptr,
        "C ABI GeoPlace fallback formatted address includes sub_locality");
  free_c_str(formatted);

  char* country = native_geo_place_get_country(place_h);
  Check(country && std::strcmp(country, "China") == 0, "C ABI GeoPlace country");
  free_c_str(country);

  char* cc = native_geo_place_get_country_code(place_h);
  Check(cc && std::strcmp(cc, "CN") == 0, "C ABI GeoPlace country_code");
  free_c_str(cc);

  char* admin = native_geo_place_get_administrative_area(place_h);
  Check(admin && std::strcmp(admin, "Beijing") == 0, "C ABI GeoPlace administrative_area");
  free_c_str(admin);

  char* locality = native_geo_place_get_locality(place_h);
  Check(locality && std::strcmp(locality, "Beijing") == 0, "C ABI GeoPlace locality");
  free_c_str(locality);

  char* sub_loc = native_geo_place_get_sub_locality(place_h);
  Check(sub_loc && std::strcmp(sub_loc, "Haidian District") == 0, "C ABI GeoPlace sub_locality");
  free_c_str(sub_loc);

  char* street = native_geo_place_get_thoroughfare(place_h);
  Check(street && std::strcmp(street, "Zhongguancun St 1") == 0, "C ABI GeoPlace thoroughfare");
  free_c_str(street);

  char* postal = native_geo_place_get_postal_code(place_h);
  Check(postal && std::strcmp(postal, "100080") == 0, "C ABI GeoPlace postal_code");
  free_c_str(postal);

  Check(ApproxEqual(native_geo_place_get_latitude(place_h), 39.983424, 1e-6),
        "C ABI GeoPlace latitude");
  Check(ApproxEqual(native_geo_place_get_longitude(place_h), 116.322987, 1e-6),
        "C ABI GeoPlace longitude");

  Check(native_geocode_session_get_status(session_h) == NATIVE_LOCATION_STATUS_OK,
        "C ABI GeocodeSession status Ok");
  char* err_msg = native_geocode_session_get_error_message(session_h);
  Check(err_msg == nullptr, "C ABI GeocodeSession empty error message returns nullptr");
  free_c_str(err_msg);

  auto err_session = detail::LocationInternalAccess::CreateGeocodeSession(
      LocationStatus::NetworkError, "network unreachable");
  const HandleValue err_session_h = HandleTable::GetInstance().Insert(err_session);
  Check(native_geocode_session_get_status(err_session_h) == NATIVE_LOCATION_STATUS_NETWORK_ERROR,
        "C ABI GeocodeSession error status");
  char* non_empty_err = native_geocode_session_get_error_message(err_session_h);
  Check(non_empty_err && std::strcmp(non_empty_err, "network unreachable") == 0,
        "C ABI GeocodeSession non-empty error message");
  free_c_str(non_empty_err);
  native_geocode_session_free(err_session_h);

  native_geo_place_list_t list = native_geocode_session_get_places(session_h);
  Check(list.count == 1 && list.geo_places != nullptr, "C ABI GeocodeSession returns 1 place");
  char* list_name = native_geo_place_get_name(list.geo_places[0]);
  Check(list_name && std::strcmp(list_name, "Zhongguancun") == 0,
        "C ABI GeocodeSession list place name");
  free_c_str(list_name);
  native_geo_place_list_free(&list);
  Check(list.count == 0 && list.geo_places == nullptr, "native_geo_place_list_free resets list");

  native_geo_place_free(place_h);
  native_geocode_session_free(session_h);
  Check(HandleTable::GetInstance().Resolve<GeoPlace>(place_h) == nullptr,
        "released GeoPlace handle invalid");
  Check(HandleTable::GetInstance().Resolve<GeocodeSession>(session_h) == nullptr,
        "released GeocodeSession handle invalid");
}

void TestWgs84MathAndCoordinateClamping() {
  const double nan_val = std::numeric_limits<double>::quiet_NaN();
  const double inf_val = std::numeric_limits<double>::infinity();

  Check(detail::IsValidCoordinate(39.9042, 116.4074), "Beijing coordinate valid");
  Check(detail::IsValidCoordinate(-90.0, -180.0), "South pole / -180 valid");
  Check(detail::IsValidCoordinate(90.0, 180.0), "North pole / +180 valid");
  Check(!detail::IsValidCoordinate(90.1, 0.0), "latitude > 90 invalid");
  Check(!detail::IsValidCoordinate(-90.1, 0.0), "latitude < -90 invalid");
  Check(!detail::IsValidCoordinate(0.0, 180.1), "longitude > 180 invalid");
  Check(!detail::IsValidCoordinate(0.0, -180.1), "longitude < -180 invalid");
  Check(!detail::IsValidCoordinate(nan_val, 0.0), "NaN latitude invalid");
  Check(!detail::IsValidCoordinate(0.0, inf_val), "Inf longitude invalid");

  Check(ApproxEqual(detail::ClampLatitude(123.4), 90.0, 1e-9), "ClampLatitude > 90");
  Check(ApproxEqual(detail::ClampLatitude(-95.0), -90.0, 1e-9), "ClampLatitude < -90");
  Check(ApproxEqual(detail::ClampLatitude(nan_val), 0.0, 1e-9), "ClampLatitude NaN -> 0");

  Check(ApproxEqual(detail::NormalizeLongitude(190.0), -170.0, 1e-9),
        "NormalizeLongitude 190 -> -170");
  Check(ApproxEqual(detail::NormalizeLongitude(-190.0), 170.0, 1e-9),
        "NormalizeLongitude -190 -> 170");
  Check(ApproxEqual(detail::NormalizeLongitude(540.0), 180.0, 1e-9),
        "NormalizeLongitude 540 -> 180");
  Check(ApproxEqual(detail::NormalizeLongitude(nan_val), 0.0, 1e-9),
        "NormalizeLongitude NaN -> 0");

  Check(ApproxEqual(detail::NormalizeCourseDegrees(-5.0), -1.0, 1e-9),
        "Negative course -> -1 sentinel");
  Check(ApproxEqual(detail::NormalizeCourseDegrees(360.0), 0.0, 1e-9), "Course 360 -> 0");
  Check(ApproxEqual(detail::NormalizeCourseDegrees(450.5), 90.5, 1e-9), "Course 450.5 -> 90.5");

  Location raw;
  raw.latitude = 99.0;
  raw.longitude = 200.0;
  raw.altitude = -1e200;
  raw.horizontal_accuracy = -10.0;
  raw.vertical_accuracy = nan_val;
  raw.speed_mps = -2.0;
  raw.course_degrees = 370.0;
  raw.timestamp_ms = -50;
  raw.is_mock = true;
  Location clean = detail::SanitizeLocation(raw);
  Check(ApproxEqual(clean.latitude, 90.0, 1e-9), "SanitizeLocation clamps latitude");
  Check(ApproxEqual(clean.longitude, -160.0, 1e-9), "SanitizeLocation wraps longitude");
  Check(ApproxEqual(clean.altitude, 0.0, 1e-9), "SanitizeLocation resets sentinel altitude");
  Check(ApproxEqual(clean.horizontal_accuracy, -1.0, 1e-9), "SanitizeLocation negative h_acc -> -1");
  Check(ApproxEqual(clean.vertical_accuracy, -1.0, 1e-9), "SanitizeLocation NaN v_acc -> -1");
  Check(ApproxEqual(clean.speed_mps, -1.0, 1e-9), "SanitizeLocation negative speed -> -1");
  Check(ApproxEqual(clean.course_degrees, 10.0, 1e-9), "SanitizeLocation wraps course");
  Check(clean.timestamp_ms == 0, "SanitizeLocation clamps negative timestamp");
  Check(clean.is_mock, "SanitizeLocation preserves is_mock");

  // Options sanitization
  LocationOptions bad_opts;
  bad_opts.distance_filter_meters = -5.0;
  bad_opts.interval_ms = 0;
  bad_opts.timeout_ms = -100;
  LocationOptions good_opts = detail::SanitizeLocationOptions(bad_opts);
  Check(ApproxEqual(good_opts.distance_filter_meters, 0.0, 1e-9),
        "SanitizeLocationOptions clamps negative distance filter");
  Check(good_opts.interval_ms == 5000, "SanitizeLocationOptions restores default interval");
  Check(good_opts.timeout_ms == 15000, "SanitizeLocationOptions restores default timeout");

  // Haversine WGS-84 distance checks:
  Check(ApproxEqual(detail::HaversineDistanceMeters(39.9042, 116.4074, 39.9042, 116.4074), 0.0,
                    1e-6),
        "Zero Haversine distance");
  // Beijing (39.9042, 116.4074) to Shanghai (31.2304, 121.4737) is ~1067.5 km.
  const double bj_sh = detail::HaversineDistanceMeters(39.9042, 116.4074, 31.2304, 121.4737);
  Check(bj_sh > 1060000.0 && bj_sh < 1075000.0, "Beijing-Shanghai WGS-84 Haversine ~1068 km");
  // 1 degree of latitude on equator is ~111.195 km.
  const double one_deg = detail::HaversineDistanceMeters(0.0, 0.0, 1.0, 0.0);
  Check(ApproxEqual(one_deg, 111195.0, 50.0), "1 degree latitude Haversine ~111.195 km");

  // Cardinal bearings along equator / prime meridian:
  Check(ApproxEqual(detail::InitialBearingDegrees(0.0, 0.0, 1.0, 0.0), 0.0, 1e-3),
        "Due North bearing is 0 deg");
  Check(ApproxEqual(detail::InitialBearingDegrees(0.0, 0.0, 0.0, 1.0), 90.0, 1e-3),
        "Due East bearing is 90 deg");
  Check(ApproxEqual(detail::InitialBearingDegrees(1.0, 0.0, 0.0, 0.0), 180.0, 1e-3),
        "Due South bearing is 180 deg");
  Check(ApproxEqual(detail::InitialBearingDegrees(0.0, 1.0, 0.0, 0.0), 270.0, 1e-3),
        "Due West bearing is 270 deg");
}

void TestRequestTrackerCancelTimeoutAndAtMostOnce() {
  FakeMainThread fake_main;
  detail::SingleLocationRequestTracker tracker;

  // 1. Cancel lifecycle invokes native cancel hook and delivers Cancelled exactly once.
  std::atomic<int> cancel_hook_calls{0};
  std::atomic<int> cb_calls{0};
  LocationStatus delivered_status = LocationStatus::Ok;
  std::thread::id delivered_tid;

  LocationRequestId req1 = tracker.Register(
      [&](const LocationQueryResult& res) {
        ++cb_calls;
        delivered_status = res.status;
        delivered_tid = std::this_thread::get_id();
      },
      [&]() { ++cancel_hook_calls; });

  Check(req1 != 0, "Register allocates non-zero LocationRequestId");
  Check(tracker.IsPending(req1), "req1 is pending");
  Check(tracker.PendingCount() == 1, "pending count is 1");

  // Cancel from background thread; verify main-thread delivery.
  std::thread cancel_thread([&]() {
    Check(tracker.Cancel(req1, "user cancelled"), "Cancel returns true for pending req1");
    Check(!tracker.Cancel(req1), "second Cancel returns false");
    LocationQueryResult late_ok;
    late_ok.status = LocationStatus::Ok;
    Check(!tracker.Complete(req1, late_ok), "late Complete after Cancel returns false");
  });
  cancel_thread.join();

  Check(cancel_hook_calls.load() == 1, "cancel hook called exactly once");
  Check(!tracker.IsPending(req1), "req1 no longer pending after Cancel");
  Check(cb_calls.load() == 0, "callback deferred to main thread");
  Check(fake_main.Drain() == 1, "drained 1 main-thread callback");
  Check(cb_calls.load() == 1, "callback invoked exactly once");
  Check(delivered_status == LocationStatus::Cancelled, "status is Cancelled");
  Check(delivered_tid == std::this_thread::get_id(), "delivered on main thread");

  // 2. Timeout lifecycle invokes native cancel hook and delivers Timeout.
  std::atomic<int> timeout_hook_calls{0};
  LocationStatus timeout_status = LocationStatus::Ok;
  LocationRequestId req2 = tracker.Register(
      [&](const LocationQueryResult& res) { timeout_status = res.status; });
  tracker.SetCancelHook(req2, [&]() { ++timeout_hook_calls; });

  Check(tracker.Timeout(req2, "timed out"), "Timeout returns true for pending req2");
  Check(!tracker.Timeout(req2), "second Timeout returns false");
  Check(timeout_hook_calls.load() == 1, "timeout invokes cancel hook once");
  fake_main.Drain();
  Check(timeout_status == LocationStatus::Timeout, "status is Timeout");

  // 3. Orphaned SetCancelHook after cancel fires immediately so native resources don't leak.
  std::atomic<int> orphan_hook_calls{0};
  LocationRequestId req3 = tracker.Register([](const LocationQueryResult&) {});
  Check(tracker.Cancel(req3), "Cancel req3");
  tracker.SetCancelHook(req3, [&]() { ++orphan_hook_calls; });
  Check(orphan_hook_calls.load() == 1, "orphaned cancel hook fires immediately");
  fake_main.Drain();

  // 4. CancelAll settles all remaining requests cleanly.
  std::atomic<int> all_settled{0};
  LocationRequestId r_a = tracker.Register([&](const LocationQueryResult&) { ++all_settled; });
  LocationRequestId r_b = tracker.Register([&](const LocationQueryResult&) { ++all_settled; });
  Check(r_a != r_b && tracker.PendingCount() == 2, "two distinct pending requests");
  tracker.CancelAll(LocationStatus::Cancelled, "shutdown");
  Check(!tracker.HasPending(), "no pending requests after CancelAll");
  fake_main.Drain();
  Check(all_settled.load() == 2, "both requests settled by CancelAll");
}

void TestCAbiEventsAndCallbackUserDataCleanup() {
  FakeMainThread fake_main;

  // Verify C event conversion + free for both LocationUpdatedEvent and LocationFailedEvent.
  Location loc;
  loc.latitude = 37.3349;
  loc.longitude = -122.0090;
  loc.horizontal_accuracy = 5.0;
  loc.is_mock = true;

  LocationUpdatedEvent updated_ev(loc);
  native_location_event_t c_ev{};
  Check(to_c_location_event(updated_ev, &c_ev), "to_c_location_event succeeds for Updated");
  Check(c_ev.type == NATIVE_LOCATION_EVENT_TYPE_UPDATED, "C event type is UPDATED");
  Check(ApproxEqual(c_ev.data.updated.location.latitude, 37.3349, 1e-6), "C event latitude");
  Check(c_ev.data.updated.location.is_mock, "C event is_mock");
  free_c_location_event(&c_ev);

  LocationFailedEvent failed_ev(LocationStatus::PermissionDenied, "denied by policy");
  native_location_event_t c_fail{};
  Check(to_c_location_event(failed_ev, &c_fail), "to_c_location_event succeeds for Failed");
  Check(c_fail.type == NATIVE_LOCATION_EVENT_TYPE_FAILED, "C event type is FAILED");
  Check(c_fail.data.failed.status == NATIVE_LOCATION_STATUS_PERMISSION_DENIED,
        "C event failed status");
  Check(c_fail.data.failed.message &&
            std::strcmp(c_fail.data.failed.message, "denied by policy") == 0,
        "C event failed message");
  free_c_location_event(&c_fail);
  Check(c_fail.data.failed.message == nullptr, "free_c_location_event nulls failed message");

  // Verify C ABI listener registration, event emission, and user_data release.
  struct ListenerCtx {
    std::atomic<int> events{0};
    std::atomic<int> released{0};
  };
  ListenerCtx lctx;
  auto listener_id = native_location_manager_add_listener(
      [](const native_location_event_t* ev, void* ud) {
        auto* ctx = static_cast<ListenerCtx*>(ud);
        if (ctx && ev && ev->type == NATIVE_LOCATION_EVENT_TYPE_UPDATED) {
          ++ctx->events;
        }
      },
      &lctx,
      [](void* ud) {
        auto* ctx = static_cast<ListenerCtx*>(ud);
        if (ctx) {
          ++ctx->released;
        }
      });
  Check(listener_id != NATIVE_INVALID_LISTENER_ID, "C ABI add_listener succeeded");
  LocationManager::GetInstance().Emit(updated_ev);
  Check(lctx.events.load() == 1, "C ABI listener received emitted LocationUpdatedEvent");
  Check(native_location_manager_remove_listener(listener_id), "C ABI remove_listener succeeded");
  fake_main.Drain();
  Check(lctx.released.load() == 1, "C ABI listener user_data released once on main thread");

  // Verify C ABI geocoding validation path & callback user_data cleanup.
  struct GeoCbCtx {
    std::atomic<int> calls{0};
    std::atomic<int> released{0};
    native_location_status_t status = NATIVE_LOCATION_STATUS_OK;
  };
  GeoCbCtx gctx;
  native_location_manager_reverse_geocode(
      999.0, 0.0, "",
      [](native_geocode_session_t session, native_event_delivery_t delivery, void* ud) {
        auto* ctx = static_cast<GeoCbCtx*>(ud);
        if (ctx) {
          ++ctx->calls;
          ctx->status = native_geocode_session_get_status(session);
        }
        native_event_delivery_complete(delivery, true);
      },
      &gctx,
      [](void* ud) {
        auto* ctx = static_cast<GeoCbCtx*>(ud);
        if (ctx) {
          ++ctx->released;
        }
      });
  fake_main.Drain();
  Check(gctx.calls.load() == 1, "C ABI invalid ReverseGeocode callback invoked once");
  Check(gctx.status == NATIVE_LOCATION_STATUS_FAILED ||
            gctx.status == NATIVE_LOCATION_STATUS_UNSUPPORTED,
        "C ABI invalid ReverseGeocode returns Failed or Unsupported");
  Check(gctx.released.load() == 1, "C ABI ReverseGeocode user_data released once");

  GeoCbCtx fwd_ctx;
  native_location_manager_geocode_address(
      "", "",
      [](native_geocode_session_t session, native_event_delivery_t delivery, void* ud) {
        auto* ctx = static_cast<GeoCbCtx*>(ud);
        if (ctx) {
          ++ctx->calls;
          ctx->status = native_geocode_session_get_status(session);
        }
        native_event_delivery_complete(delivery, true);
      },
      &fwd_ctx,
      [](void* ud) {
        auto* ctx = static_cast<GeoCbCtx*>(ud);
        if (ctx) {
          ++ctx->released;
        }
      });
  fake_main.Drain();
  Check(fwd_ctx.calls.load() == 1, "C ABI empty GeocodeAddress callback invoked once");
  Check(fwd_ctx.status == NATIVE_LOCATION_STATUS_FAILED ||
            fwd_ctx.status == NATIVE_LOCATION_STATUS_UNSUPPORTED,
        "C ABI empty GeocodeAddress returns Failed or Unsupported");
  Check(fwd_ctx.released.load() == 1, "C ABI GeocodeAddress user_data released once");

  // Verify C ABI single-location cancel & user_data cleanup.
  Check(!native_location_manager_cancel_single_location(0), "cancel(0) returns false");
  Check(!native_location_manager_is_single_location_pending(0), "is_pending(0) returns false");
  Check(!native_location_manager_is_updating(), "is_updating initially false");
}

void TestLiveManagerSingleCancelLifecycle() {
  FakeMainThread fake_main;
  auto& mgr = LocationManager::GetInstance();
  LocationOptions opts;
  opts.accuracy = LocationAccuracy::HundredMeters;
  opts.timeout_ms = 5000;

  std::atomic<int> calls{0};
  LocationStatus status = LocationStatus::Ok;
  LocationRequestId req_id = mgr.RequestSingleLocation(opts, [&](const LocationQueryResult& res) {
    ++calls;
    status = res.status;
  });

  if (req_id != 0 && mgr.IsSingleLocationPending(req_id)) {
    Check(mgr.CancelSingleLocation(req_id), "CancelSingleLocation cancels live pending request");
    Check(!mgr.IsSingleLocationPending(req_id), "request no longer pending after cancel");
  }
  fake_main.Drain();
  if (req_id != 0) {
    Check(calls.load() == 1, "live single-location callback settled once");
    Check(status == LocationStatus::Cancelled || status == LocationStatus::PermissionDenied ||
              status == LocationStatus::ServiceDisabled || status == LocationStatus::Failed ||
              status == LocationStatus::Unsupported,
          "live single-location settled with expected non-crash status");
  }
}

}  // namespace

int main() {
  TestIdTypeTags53And54();
  TestWgs84MathAndCoordinateClamping();
  TestRequestTrackerCancelTimeoutAndAtMostOnce();
  TestCAbiEventsAndCallbackUserDataCleanup();
  TestLiveManagerSingleCancelLifecycle();
  std::cout << "PASS: location_manager_test (" << g_checks << " checks)" << std::endl;
  return 0;
}
