#include "location_manager.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "location_manager_internal.h"

namespace nativeapi {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kRadToDeg = 180.0 / kPi;
constexpr double kWgs84MeanEarthRadiusMeters = 6371008.8;
constexpr int64_t kDefaultIntervalMs = 5000;
constexpr int64_t kDefaultTimeoutMs = 15000;

}  // namespace

class GeoPlace::Impl {
 public:
  explicit Impl(detail::GeoPlaceData d) : data(std::move(d)) {
    data.latitude = detail::ClampLatitude(data.latitude);
    data.longitude = detail::NormalizeLongitude(data.longitude);
    if (data.formatted_address.empty()) {
      data.formatted_address = detail::FormatAddressFromComponents(data);
    }
  }

  detail::GeoPlaceData data;
};

GeoPlace::GeoPlace(std::unique_ptr<Impl> impl) : pimpl_(std::move(impl)) {}

GeoPlace::~GeoPlace() = default;

std::string GeoPlace::GetName() const {
  return pimpl_ ? pimpl_->data.name : std::string();
}

std::string GeoPlace::GetFormattedAddress() const {
  return pimpl_ ? pimpl_->data.formatted_address : std::string();
}

std::string GeoPlace::GetCountry() const {
  return pimpl_ ? pimpl_->data.country : std::string();
}

std::string GeoPlace::GetCountryCode() const {
  return pimpl_ ? pimpl_->data.country_code : std::string();
}

std::string GeoPlace::GetAdministrativeArea() const {
  return pimpl_ ? pimpl_->data.administrative_area : std::string();
}

std::string GeoPlace::GetLocality() const {
  return pimpl_ ? pimpl_->data.locality : std::string();
}

std::string GeoPlace::GetSubLocality() const {
  return pimpl_ ? pimpl_->data.sub_locality : std::string();
}

std::string GeoPlace::GetThoroughfare() const {
  return pimpl_ ? pimpl_->data.thoroughfare : std::string();
}

std::string GeoPlace::GetPostalCode() const {
  return pimpl_ ? pimpl_->data.postal_code : std::string();
}

double GeoPlace::GetLatitude() const {
  return pimpl_ ? pimpl_->data.latitude : 0.0;
}

double GeoPlace::GetLongitude() const {
  return pimpl_ ? pimpl_->data.longitude : 0.0;
}

class GeocodeSession::Impl {
 public:
  LocationStatus status = LocationStatus::Ok;
  std::string error_message;
  std::vector<std::shared_ptr<GeoPlace>> places;
};

GeocodeSession::GeocodeSession(std::unique_ptr<Impl> impl) : pimpl_(std::move(impl)) {}

GeocodeSession::~GeocodeSession() = default;

LocationStatus GeocodeSession::GetStatus() const {
  return pimpl_ ? pimpl_->status : LocationStatus::Failed;
}

std::string GeocodeSession::GetErrorMessage() const {
  return pimpl_ ? pimpl_->error_message : std::string();
}

std::vector<std::shared_ptr<GeoPlace>> GeocodeSession::GetPlaces() const {
  return pimpl_ ? pimpl_->places : std::vector<std::shared_ptr<GeoPlace>>{};
}

namespace detail {

std::shared_ptr<GeoPlace> LocationInternalAccess::CreateGeoPlace(GeoPlaceData data) {
  auto impl = std::make_unique<GeoPlace::Impl>(std::move(data));
  return std::shared_ptr<GeoPlace>(new GeoPlace(std::move(impl)));
}

std::shared_ptr<GeocodeSession> LocationInternalAccess::CreateGeocodeSession(
    LocationStatus status,
    std::string error_message,
    std::vector<std::shared_ptr<GeoPlace>> places) {
  auto impl = std::make_unique<GeocodeSession::Impl>();
  impl->status = status;
  impl->error_message = std::move(error_message);
  impl->places = std::move(places);
  return std::shared_ptr<GeocodeSession>(new GeocodeSession(std::move(impl)));
}

bool IsValidCoordinate(double latitude, double longitude) {
  return std::isfinite(latitude) && std::isfinite(longitude) && latitude >= -90.0 &&
         latitude <= 90.0 && longitude >= -180.0 && longitude <= 180.0;
}

double ClampLatitude(double latitude) {
  if (!std::isfinite(latitude)) {
    return 0.0;
  }
  return std::max(-90.0, std::min(90.0, latitude));
}

double NormalizeLongitude(double longitude) {
  if (!std::isfinite(longitude)) {
    return 0.0;
  }
  if (longitude >= -180.0 && longitude <= 180.0) {
    return longitude;
  }
  double wrapped = std::fmod(longitude + 180.0, 360.0);
  if (wrapped < 0.0) {
    wrapped += 360.0;
  }
  wrapped -= 180.0;
  if (wrapped == -180.0 && longitude > 0.0) {
    return 180.0;
  }
  return wrapped;
}

double NormalizeCourseDegrees(double course_degrees) {
  if (!std::isfinite(course_degrees) || course_degrees < 0.0) {
    return -1.0;
  }
  double wrapped = std::fmod(course_degrees, 360.0);
  if (wrapped < 0.0) {
    wrapped += 360.0;
  }
  if (wrapped >= 360.0) {
    wrapped = 0.0;
  }
  return wrapped;
}

Location SanitizeLocation(const Location& location) {
  Location out = location;
  out.latitude = ClampLatitude(out.latitude);
  out.longitude = NormalizeLongitude(out.longitude);
  if (!std::isfinite(out.altitude) || out.altitude <= -1e100) {
    out.altitude = 0.0;
  }
  if (!std::isfinite(out.horizontal_accuracy) || out.horizontal_accuracy < 0.0) {
    out.horizontal_accuracy = -1.0;
  }
  if (!std::isfinite(out.vertical_accuracy) || out.vertical_accuracy < 0.0) {
    out.vertical_accuracy = -1.0;
  }
  if (!std::isfinite(out.speed_mps) || out.speed_mps < 0.0) {
    out.speed_mps = -1.0;
  }
  out.course_degrees = NormalizeCourseDegrees(out.course_degrees);
  if (out.timestamp_ms < 0) {
    out.timestamp_ms = 0;
  }
  return out;
}

LocationOptions SanitizeLocationOptions(const LocationOptions& options) {
  LocationOptions out = options;
  if (!std::isfinite(out.distance_filter_meters) || out.distance_filter_meters < 0.0) {
    out.distance_filter_meters = 0.0;
  }
  if (out.interval_ms <= 0) {
    out.interval_ms = kDefaultIntervalMs;
  }
  if (out.timeout_ms <= 0) {
    out.timeout_ms = kDefaultTimeoutMs;
  }
  return out;
}

double HaversineDistanceMeters(double lat1, double lon1, double lat2, double lon2) {
  if (!IsValidCoordinate(lat1, lon1) || !IsValidCoordinate(lat2, lon2)) {
    return 0.0;
  }
  const double phi1 = lat1 * kDegToRad;
  const double phi2 = lat2 * kDegToRad;
  const double dphi = (lat2 - lat1) * kDegToRad;
  const double dlambda = (lon2 - lon1) * kDegToRad;

  const double sin_dphi = std::sin(dphi * 0.5);
  const double sin_dlambda = std::sin(dlambda * 0.5);
  const double a =
      sin_dphi * sin_dphi + std::cos(phi1) * std::cos(phi2) * sin_dlambda * sin_dlambda;
  const double clamped_a = std::max(0.0, std::min(1.0, a));
  const double c = 2.0 * std::atan2(std::sqrt(clamped_a), std::sqrt(1.0 - clamped_a));
  return kWgs84MeanEarthRadiusMeters * c;
}

double InitialBearingDegrees(double lat1, double lon1, double lat2, double lon2) {
  if (!IsValidCoordinate(lat1, lon1) || !IsValidCoordinate(lat2, lon2)) {
    return 0.0;
  }
  const double phi1 = lat1 * kDegToRad;
  const double phi2 = lat2 * kDegToRad;
  const double dlambda = (lon2 - lon1) * kDegToRad;

  const double y = std::sin(dlambda) * std::cos(phi2);
  const double x =
      std::cos(phi1) * std::sin(phi2) - std::sin(phi1) * std::cos(phi2) * std::cos(dlambda);
  const double theta = std::atan2(y, x);
  double deg = std::fmod(theta * kRadToDeg + 360.0, 360.0);
  if (deg >= 360.0 || deg < 0.0) {
    deg = 0.0;
  }
  return deg;
}

std::string FormatAddressFromComponents(const GeoPlaceData& data) {
  std::vector<std::string> parts;
  auto push_unique = [&parts](const std::string& part) {
    if (part.empty()) {
      return;
    }
    if (!parts.empty() && parts.back() == part) {
      return;
    }
    parts.push_back(part);
  };
  push_unique(data.thoroughfare);
  push_unique(data.sub_locality);
  push_unique(data.locality);
  push_unique(data.administrative_area);
  push_unique(data.postal_code);
  push_unique(data.country);

  if (parts.empty()) {
    return data.name;
  }
  std::string result;
  for (size_t i = 0; i < parts.size(); ++i) {
    if (i > 0) {
      result += ", ";
    }
    result += parts[i];
  }
  return result;
}

LocationRequestId SingleLocationRequestTracker::Register(
    std::function<void(const LocationQueryResult&)> callback,
    std::function<void()> on_cancel) {
  LocationRequestId id = next_id_.fetch_add(1, std::memory_order_relaxed);
  if (id == 0) {
    id = next_id_.fetch_add(1, std::memory_order_relaxed);
  }
  Entry entry;
  entry.callback = OnceLocationCallback<LocationQueryResult>(std::move(callback));
  entry.on_cancel = std::move(on_cancel);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    pending_.emplace(id, std::move(entry));
  }
  return id;
}

void SingleLocationRequestTracker::SetCancelHook(LocationRequestId request_id,
                                                 std::function<void()> on_cancel) {
  std::function<void()> orphaned_hook;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = pending_.find(request_id);
    if (it != pending_.end()) {
      it->second.on_cancel = std::move(on_cancel);
      return;
    }
    orphaned_hook = std::move(on_cancel);
  }
  // Request was already cancelled or settled before the hook was attached:
  // invoke the cancel hook immediately outside the lock so native resources stop.
  if (orphaned_hook) {
    orphaned_hook();
  }
}

bool SingleLocationRequestTracker::Complete(LocationRequestId request_id,
                                            LocationQueryResult result) {
  if (result.status == LocationStatus::Ok) {
    result.location = SanitizeLocation(result.location);
  }
  return Settle(request_id, std::move(result), /*invoke_cancel_hook=*/false);
}

bool SingleLocationRequestTracker::Cancel(LocationRequestId request_id,
                                          const std::string& message) {
  LocationQueryResult res;
  res.status = LocationStatus::Cancelled;
  res.error_message = message;
  return Settle(request_id, std::move(res), /*invoke_cancel_hook=*/true);
}

bool SingleLocationRequestTracker::Timeout(LocationRequestId request_id,
                                           const std::string& message) {
  LocationQueryResult res;
  res.status = LocationStatus::Timeout;
  res.error_message = message;
  return Settle(request_id, std::move(res), /*invoke_cancel_hook=*/true);
}

void SingleLocationRequestTracker::CancelAll(LocationStatus status, const std::string& message) {
  std::unordered_map<LocationRequestId, Entry> drained;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    drained.swap(pending_);
  }
  for (auto& kv : drained) {
    if (kv.second.on_cancel) {
      kv.second.on_cancel();
    }
    LocationQueryResult res;
    res.status = status;
    res.error_message = message;
    kv.second.callback.Complete(std::move(res));
  }
}

bool SingleLocationRequestTracker::IsPending(LocationRequestId request_id) const {
  if (request_id == 0) {
    return false;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  return pending_.find(request_id) != pending_.end();
}

bool SingleLocationRequestTracker::HasPending() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return !pending_.empty();
}

size_t SingleLocationRequestTracker::PendingCount() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return pending_.size();
}

bool SingleLocationRequestTracker::Settle(LocationRequestId request_id,
                                          LocationQueryResult result,
                                          bool invoke_cancel_hook) {
  if (request_id == 0) {
    return false;
  }
  Entry entry;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = pending_.find(request_id);
    if (it == pending_.end()) {
      return false;
    }
    entry = std::move(it->second);
    pending_.erase(it);
  }
  if (invoke_cancel_hook && entry.on_cancel) {
    entry.on_cancel();
  }
  entry.callback.Complete(std::move(result));
  return true;
}

}  // namespace detail

}  // namespace nativeapi
