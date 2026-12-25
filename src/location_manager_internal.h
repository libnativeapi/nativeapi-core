#pragma once

// Internal helpers shared by LocationManager platform implementations and
// portable host unit tests. Never added to API_HEADERS or the public C ABI.

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "foundation/dispatcher.h"
#include "location_manager.h"

namespace nativeapi::detail {

struct GeoPlaceData {
  std::string name;
  std::string formatted_address;
  std::string country;
  std::string country_code;
  std::string administrative_area;
  std::string locality;
  std::string sub_locality;
  std::string thoroughfare;
  std::string postal_code;
  double latitude = 0.0;
  double longitude = 0.0;
};

struct LocationInternalAccess {
  static std::shared_ptr<GeoPlace> CreateGeoPlace(GeoPlaceData data);
  static std::shared_ptr<GeocodeSession> CreateGeocodeSession(
      LocationStatus status,
      std::string error_message,
      std::vector<std::shared_ptr<GeoPlace>> places = {});
};

// Schedules `fn` on the platform main thread via RunOnMainThread(). If the
// platform has no active main-thread dispatch mechanism, runs `fn` inline so
// completion callbacks still fire exactly once.
inline void DeliverLocationCallbackOnMainThread(std::function<void()> fn) {
  if (!fn) {
    return;
  }
  auto shared_fn = std::make_shared<std::function<void()>>(std::move(fn));
  auto fired = std::make_shared<std::atomic<bool>>(false);
  auto run_once = [shared_fn, fired]() {
    if (fired->exchange(true, std::memory_order_acq_rel)) {
      return;
    }
    auto local = std::move(*shared_fn);
    if (local) {
      local();
    }
  };
  if (!RunOnMainThread(run_once)) {
    run_once();
  }
}

// Thread-safe at-most-once callback wrapper that always delivers on the main
// thread and releases captured state immediately after firing.
template <typename... Args>
class OnceLocationCallback {
 public:
  OnceLocationCallback() = default;
  explicit OnceLocationCallback(std::function<void(Args...)> cb)
      : state_(std::make_shared<State>(std::move(cb))) {}

  void Complete(Args... args) const {
    if (!state_) {
      return;
    }
    if (state_->fired.exchange(true, std::memory_order_acq_rel)) {
      return;
    }
    auto cb = std::move(state_->callback);
    if (!cb) {
      return;
    }
    DeliverLocationCallbackOnMainThread(
        [cb = std::move(cb), tup = std::make_tuple(std::move(args)...)]() mutable {
          std::apply(cb, std::move(tup));
        });
  }

  bool HasFired() const {
    return !state_ || state_->fired.load(std::memory_order_acquire);
  }

 private:
  struct State {
    explicit State(std::function<void(Args...)> cb) : callback(std::move(cb)) {}
    std::atomic<bool> fired{false};
    std::function<void(Args...)> callback;
  };

  std::shared_ptr<State> state_;
};

// WGS-84 validation, clamping, and geospatial math helpers (raw WGS-84 only;
// no regional datum offsets are ever applied).
bool IsValidCoordinate(double latitude, double longitude);
double ClampLatitude(double latitude);
double NormalizeLongitude(double longitude);
double NormalizeCourseDegrees(double course_degrees);
Location SanitizeLocation(const Location& location);
LocationOptions SanitizeLocationOptions(const LocationOptions& options);

// Great-circle distance in meters using the WGS-84 mean Earth radius (6371008.8 m).
double HaversineDistanceMeters(double lat1, double lon1, double lat2, double lon2);

// Initial forward azimuth in degrees clockwise from true north [0.0, 360.0).
double InitialBearingDegrees(double lat1, double lon1, double lat2, double lon2);

// Joins non-empty structured address components into a fallback formatted address.
std::string FormatAddressFromComponents(const GeoPlaceData& data);

// Portable thread-safe single-shot request lifecycle tracker.
// Guarantees at-most-once settlement across normal completion, cancellation,
// timeout, and manager shutdown, while invoking native cancel hooks outside locks.
class SingleLocationRequestTracker {
 public:
  SingleLocationRequestTracker() = default;

  LocationRequestId Register(std::function<void(const LocationQueryResult&)> callback,
                             std::function<void()> on_cancel = nullptr);

  void SetCancelHook(LocationRequestId request_id, std::function<void()> on_cancel);

  bool Complete(LocationRequestId request_id, LocationQueryResult result);
  bool Cancel(LocationRequestId request_id,
              const std::string& message = "Location request cancelled");
  bool Timeout(LocationRequestId request_id,
               const std::string& message = "Location request timed out");
  void CancelAll(LocationStatus status = LocationStatus::Cancelled,
                 const std::string& message = "Location request cancelled");

  bool IsPending(LocationRequestId request_id) const;
  bool HasPending() const;
  size_t PendingCount() const;

 private:
  struct Entry {
    OnceLocationCallback<LocationQueryResult> callback;
    std::function<void()> on_cancel;
  };

  bool Settle(LocationRequestId request_id, LocationQueryResult result, bool invoke_cancel_hook);

  mutable std::mutex mutex_;
  std::atomic<LocationRequestId> next_id_{1};
  std::unordered_map<LocationRequestId, Entry> pending_;
};

}  // namespace nativeapi::detail
