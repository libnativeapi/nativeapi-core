#include "../../location_manager.h"
#include "../../location_manager_internal.h"

namespace nativeapi {

class LocationManager::Impl {};

LocationManager::LocationManager() : pimpl_(std::make_unique<Impl>()) {}

LocationManager::~LocationManager() {
  ShutdownEmitter();
}

LocationManager& LocationManager::GetInstance() {
  static LocationManager instance;
  return instance;
}

bool LocationManager::IsSupported() {
  return false;
}

bool LocationManager::IsGeocodingSupported() {
  return false;
}

bool LocationManager::IsLocationServiceEnabled() const {
  return false;
}

LocationRequestId LocationManager::RequestSingleLocation(
    const LocationOptions& /*options*/,
    std::function<void(const LocationQueryResult&)> callback) {
  detail::OnceLocationCallback<LocationQueryResult> once(std::move(callback));
  LocationQueryResult res;
  res.status = LocationStatus::Unsupported;
  res.error_message = "LocationManager is not supported on WASI";
  once.Complete(std::move(res));
  return 0;
}

bool LocationManager::CancelSingleLocation(LocationRequestId /*request_id*/) {
  return false;
}

bool LocationManager::IsSingleLocationPending(LocationRequestId /*request_id*/) const {
  return false;
}

bool LocationManager::StartUpdating(const LocationOptions& /*options*/) {
  EmitAsync<LocationFailedEvent>(LocationStatus::Unsupported,
                                 "LocationManager is not supported on WASI");
  return false;
}

void LocationManager::StopUpdating() {}

bool LocationManager::IsUpdating() const {
  return false;
}

void LocationManager::ReverseGeocode(
    double /*latitude*/,
    double /*longitude*/,
    const std::string& /*locale*/,
    std::function<void(std::shared_ptr<GeocodeSession>)> callback) {
  detail::OnceLocationCallback<std::shared_ptr<GeocodeSession>> once(std::move(callback));
  once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
      LocationStatus::Unsupported, "Geocoding is not supported on WASI"));
}

void LocationManager::GeocodeAddress(
    const std::string& /*address*/,
    const std::string& /*locale*/,
    std::function<void(std::shared_ptr<GeocodeSession>)> callback) {
  detail::OnceLocationCallback<std::shared_ptr<GeocodeSession>> once(std::move(callback));
  once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
      LocationStatus::Unsupported, "Geocoding is not supported on WASI"));
}

void LocationManager::StartEventListening() {}

void LocationManager::StopEventListening() {}

}  // namespace nativeapi
