#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#define _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#endif

// clang-format off
#include <windows.h>
#include <combaseapi.h>
#include <roapi.h>
#undef GetCurrentTime
#include <winrt/Windows.Devices.Geolocation.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Metadata.h>
#if __has_include(<winrt/Windows.Services.Maps.h>)
#define NATIVEAPI_WINDOWS_HAS_MAPS 1
#include <winrt/Windows.Services.Maps.h>
#else
#define NATIVEAPI_WINDOWS_HAS_MAPS 0
#endif
// clang-format on

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "../../foundation/log.h"
#include "../../location_manager.h"
#include "../../location_manager_internal.h"

namespace nativeapi {
namespace {

using winrt::Windows::Devices::Geolocation::BasicGeoposition;
using winrt::Windows::Devices::Geolocation::Geolocator;
using winrt::Windows::Devices::Geolocation::Geopoint;
using winrt::Windows::Devices::Geolocation::Geoposition;
using winrt::Windows::Devices::Geolocation::PositionAccuracy;
using winrt::Windows::Devices::Geolocation::PositionChangedEventArgs;
using winrt::Windows::Devices::Geolocation::PositionStatus;
using winrt::Windows::Devices::Geolocation::StatusChangedEventArgs;
using winrt::Windows::Foundation::AsyncStatus;
using winrt::Windows::Foundation::IAsyncOperation;
using winrt::Windows::Foundation::TimeSpan;
using winrt::Windows::Foundation::Metadata::ApiInformation;

void EnsureWinRtMtaUsage() {
  static std::once_flag mta_once;
  static CO_MTA_USAGE_COOKIE mta_cookie = nullptr;
  std::call_once(mta_once, [] { (void)CoIncrementMTAUsage(&mta_cookie); });
}

void ConfigureGeolocatorAccuracy(const Geolocator& geolocator, LocationAccuracy accuracy) {
  switch (accuracy) {
    case LocationAccuracy::Reduced:
      geolocator.DesiredAccuracy(PositionAccuracy::Default);
      geolocator.DesiredAccuracyInMeters(5000u);
      break;
    case LocationAccuracy::HundredMeters:
      geolocator.DesiredAccuracy(PositionAccuracy::Default);
      geolocator.DesiredAccuracyInMeters(100u);
      break;
    case LocationAccuracy::TenMeters:
      geolocator.DesiredAccuracy(PositionAccuracy::High);
      geolocator.DesiredAccuracyInMeters(10u);
      break;
    case LocationAccuracy::Best:
    case LocationAccuracy::BestForNavigation:
      geolocator.DesiredAccuracy(PositionAccuracy::High);
      geolocator.DesiredAccuracyInMeters(1u);
      break;
  }
}

int64_t WinRtDateTimeToUnixMs(winrt::Windows::Foundation::DateTime dt) {
  // Windows FILETIME epoch (1601-01-01) to Unix epoch (1970-01-01) in 100ns ticks.
  constexpr int64_t kEpochDiffTicks = 116444736000000000LL;
  const int64_t ticks = dt.time_since_epoch().count();
  if (ticks <= kEpochDiffTicks) {
    return 0;
  }
  return (ticks - kEpochDiffTicks) / 10000LL;
}

Location ConvertGeoposition(const Geoposition& pos) {
  Location out;
  if (!pos) {
    return out;
  }
  auto coord = pos.Coordinate();
  if (!coord) {
    return out;
  }
  auto point = coord.Point();
  if (point) {
    const BasicGeoposition bgp = point.Position();
    out.latitude = bgp.Latitude;
    out.longitude = bgp.Longitude;
    out.altitude = bgp.Altitude;
  }
  out.horizontal_accuracy = coord.Accuracy();
  if (auto alt_acc = coord.AltitudeAccuracy()) {
    out.vertical_accuracy = alt_acc.Value();
  }
  if (auto speed = coord.Speed()) {
    out.speed_mps = speed.Value();
  }
  if (auto heading = coord.Heading()) {
    out.course_degrees = heading.Value();
  }
  out.timestamp_ms = WinRtDateTimeToUnixMs(coord.Timestamp());
  out.is_mock = false;
  return detail::SanitizeLocation(out);
}

LocationStatus MapWinRtHresult(winrt::hresult hr) {
  if (hr == E_ACCESSDENIED || hr == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED)) {
    return LocationStatus::PermissionDenied;
  }
  if (hr == HRESULT_FROM_WIN32(ERROR_TIMEOUT) || hr == HRESULT_FROM_WIN32(WAIT_TIMEOUT)) {
    return LocationStatus::Timeout;
  }
  if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED) || hr == E_ABORT) {
    return LocationStatus::Cancelled;
  }
  return LocationStatus::Failed;
}

#if NATIVEAPI_WINDOWS_HAS_MAPS
std::vector<std::shared_ptr<GeoPlace>> ConvertMapLocations(
    const winrt::Windows::Services::Maps::MapLocationFinderResult& finder_res) {
  std::vector<std::shared_ptr<GeoPlace>> places;
  if (!finder_res) {
    return places;
  }
  auto locs = finder_res.Locations();
  if (!locs) {
    return places;
  }
  places.reserve(locs.Size());
  for (uint32_t i = 0; i < locs.Size(); ++i) {
    auto ml = locs.GetAt(i);
    if (!ml) {
      continue;
    }
    detail::GeoPlaceData data;
    data.name = winrt::to_string(ml.DisplayName());
    if (auto addr = ml.Address()) {
      data.formatted_address = winrt::to_string(addr.FormattedAddress());
      data.country = winrt::to_string(addr.Country());
      data.country_code = winrt::to_string(addr.CountryCode());
      data.administrative_area = winrt::to_string(addr.Region());
      data.locality = winrt::to_string(addr.Town());
      data.sub_locality = winrt::to_string(addr.District());
      std::string street = winrt::to_string(addr.Street());
      std::string street_num = winrt::to_string(addr.StreetNumber());
      if (!street.empty() && !street_num.empty()) {
        data.thoroughfare = street + " " + street_num;
      } else if (!street.empty()) {
        data.thoroughfare = street;
      } else {
        data.thoroughfare = street_num;
      }
      data.postal_code = winrt::to_string(addr.PostCode());
    }
    if (auto pt = ml.Point()) {
      const BasicGeoposition bgp = pt.Position();
      data.latitude = bgp.Latitude;
      data.longitude = bgp.Longitude;
    }
    places.push_back(detail::LocationInternalAccess::CreateGeoPlace(std::move(data)));
  }
  return places;
}

LocationStatus MapFinderStatus(winrt::Windows::Services::Maps::MapLocationFinderStatus status) {
  using winrt::Windows::Services::Maps::MapLocationFinderStatus;
  switch (status) {
    case MapLocationFinderStatus::Success:
      return LocationStatus::Ok;
    case MapLocationFinderStatus::NetworkFailure:
      return LocationStatus::NetworkError;
    case MapLocationFinderStatus::NotSupported:
      return LocationStatus::Unsupported;
    default:
      return LocationStatus::Failed;
  }
}
#endif  // NATIVEAPI_WINDOWS_HAS_MAPS

}  // namespace

class LocationManager::Impl {
 public:
  Impl() : tracker(std::make_shared<detail::SingleLocationRequestTracker>()) {}

  ~Impl() {
    tracker->CancelAll(LocationStatus::Cancelled, "LocationManager destroyed");
    StopContinuous();
  }

  void StopContinuous() {
    updating.store(false, std::memory_order_release);
    std::lock_guard<std::mutex> lock(continuous_mutex);
    if (continuous_geolocator) {
      try {
        if (pos_token.value != 0) {
          continuous_geolocator.PositionChanged(pos_token);
          pos_token = {};
        }
        if (status_token.value != 0) {
          continuous_geolocator.StatusChanged(status_token);
          status_token = {};
        }
      } catch (...) {
      }
      continuous_geolocator = nullptr;
    }
  }

  std::shared_ptr<detail::SingleLocationRequestTracker> tracker;
  std::atomic<bool> updating{false};
  std::mutex continuous_mutex;
  Geolocator continuous_geolocator{nullptr};
  winrt::event_token pos_token{};
  winrt::event_token status_token{};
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
  try {
    EnsureWinRtMtaUsage();
    return ApiInformation::IsTypePresent(L"Windows.Devices.Geolocation.Geolocator");
  } catch (...) {
    return false;
  }
}

bool LocationManager::IsGeocodingSupported() {
#if NATIVEAPI_WINDOWS_HAS_MAPS
  try {
    EnsureWinRtMtaUsage();
    return ApiInformation::IsTypePresent(L"Windows.Services.Maps.MapLocationFinder");
  } catch (...) {
    return false;
  }
#else
  return false;
#endif
}

bool LocationManager::IsLocationServiceEnabled() const {
  try {
    EnsureWinRtMtaUsage();
    if (!ApiInformation::IsTypePresent(L"Windows.Devices.Geolocation.Geolocator")) {
      return false;
    }
    Geolocator geolocator;
    const PositionStatus st = geolocator.LocationStatus();
    return st != PositionStatus::Disabled && st != PositionStatus::NotAvailable;
  } catch (...) {
    return false;
  }
}

LocationRequestId LocationManager::RequestSingleLocation(
    const LocationOptions& options,
    std::function<void(const LocationQueryResult&)> callback) {
  const LocationOptions sanitized = detail::SanitizeLocationOptions(options);
  auto tracker = pimpl_->tracker;
  LocationRequestId req_id = tracker->Register(std::move(callback));

  try {
    EnsureWinRtMtaUsage();
    if (!ApiInformation::IsTypePresent(L"Windows.Devices.Geolocation.Geolocator")) {
      LocationQueryResult res;
      res.status = LocationStatus::Unsupported;
      res.error_message = "WinRT Geolocator is not available on this Windows version";
      tracker->Complete(req_id, std::move(res));
      return req_id;
    }

    Geolocator geolocator;
    const PositionStatus initial_status = geolocator.LocationStatus();
    if (initial_status == PositionStatus::Disabled) {
      LocationQueryResult res;
      res.status = LocationStatus::PermissionDenied;
      res.error_message = "Windows location access is disabled or denied";
      tracker->Complete(req_id, std::move(res));
      return req_id;
    }
    if (initial_status == PositionStatus::NotAvailable) {
      LocationQueryResult res;
      res.status = LocationStatus::ServiceDisabled;
      res.error_message = "Windows location service is not available";
      tracker->Complete(req_id, std::move(res));
      return req_id;
    }

    ConfigureGeolocatorAccuracy(geolocator, sanitized.accuracy);

    const TimeSpan max_age = std::chrono::seconds(0);
    const TimeSpan timeout = std::chrono::milliseconds(sanitized.timeout_ms);
    IAsyncOperation<Geoposition> op = geolocator.GetGeopositionAsync(max_age, timeout);

    tracker->SetCancelHook(req_id, [op]() {
      try {
        op.Cancel();
      } catch (...) {
      }
    });

    // Non-blocking WinRT async completion handler — never blocks the calling STA thread.
    op.Completed([req_id, tracker](const IAsyncOperation<Geoposition>& async_op,
                                   AsyncStatus async_status) {
      LocationQueryResult res;
      if (async_status == AsyncStatus::Completed) {
        try {
          res.status = LocationStatus::Ok;
          res.location = ConvertGeoposition(async_op.GetResults());
        } catch (const winrt::hresult_error& e) {
          res.status = MapWinRtHresult(e.code());
          res.error_message = winrt::to_string(e.message());
        } catch (...) {
          res.status = LocationStatus::Failed;
          res.error_message = "Failed to read Windows Geoposition";
        }
      } else if (async_status == AsyncStatus::Canceled) {
        res.status = LocationStatus::Cancelled;
        res.error_message = "Single location request cancelled";
      } else {
        const winrt::hresult hr = async_op.ErrorCode();
        res.status = MapWinRtHresult(hr);
        res.error_message = winrt::to_string(winrt::hresult_error(hr).message());
      }
      tracker->Complete(req_id, std::move(res));
    });
  } catch (const winrt::hresult_error& e) {
    LocationQueryResult res;
    res.status = MapWinRtHresult(e.code());
    res.error_message = winrt::to_string(e.message());
    tracker->Complete(req_id, std::move(res));
  } catch (...) {
    LocationQueryResult res;
    res.status = LocationStatus::Failed;
    res.error_message = "Unexpected error starting Windows Geolocator request";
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
  try {
    EnsureWinRtMtaUsage();
    if (!ApiInformation::IsTypePresent(L"Windows.Devices.Geolocation.Geolocator")) {
      EmitAsync<LocationFailedEvent>(LocationStatus::Unsupported,
                                     "WinRT Geolocator is not available on this Windows version");
      return false;
    }

    pimpl_->StopContinuous();
    const LocationOptions sanitized = detail::SanitizeLocationOptions(options);

    Geolocator geolocator;
    const PositionStatus initial_status = geolocator.LocationStatus();
    if (initial_status == PositionStatus::Disabled) {
      EmitAsync<LocationFailedEvent>(LocationStatus::PermissionDenied,
                                     "Windows location access is disabled or denied");
      return false;
    }
    if (initial_status == PositionStatus::NotAvailable) {
      EmitAsync<LocationFailedEvent>(LocationStatus::ServiceDisabled,
                                     "Windows location service is not available");
      return false;
    }

    ConfigureGeolocatorAccuracy(geolocator, sanitized.accuracy);
    geolocator.MovementThreshold(sanitized.distance_filter_meters);
    geolocator.ReportInterval(
        static_cast<uint32_t>(std::min<int64_t>(sanitized.interval_ms, 3600000)));

    auto guarded_update =
        CreateGuardedCallback(std::function<void(const Location&)>([this](const Location& loc) {
          if (pimpl_->updating.load(std::memory_order_acquire)) {
            EmitAsync<LocationUpdatedEvent>(loc);
          }
        }));
    auto guarded_failure = CreateGuardedCallback(
        std::function<void(LocationStatus, const std::string&)>(
            [this](LocationStatus status, const std::string& msg) {
              if (pimpl_->updating.load(std::memory_order_acquire)) {
                EmitAsync<LocationFailedEvent>(status, msg);
              }
            }));

    {
      std::lock_guard<std::mutex> lock(pimpl_->continuous_mutex);
      pimpl_->continuous_geolocator = geolocator;
      pimpl_->pos_token = geolocator.PositionChanged(
          [guarded_update](const Geolocator&, const PositionChangedEventArgs& args) {
            if (args) {
              guarded_update(ConvertGeoposition(args.Position()));
            }
          });
      pimpl_->status_token = geolocator.StatusChanged(
          [guarded_failure](const Geolocator&, const StatusChangedEventArgs& args) {
            if (!args) {
              return;
            }
            const PositionStatus st = args.Status();
            if (st == PositionStatus::Disabled) {
              guarded_failure(LocationStatus::PermissionDenied,
                              "Windows location access disabled");
            } else if (st == PositionStatus::NotAvailable) {
              guarded_failure(LocationStatus::ServiceDisabled,
                              "Windows location service unavailable");
            }
          });
    }

    pimpl_->updating.store(true, std::memory_order_release);
    return true;
  } catch (const winrt::hresult_error& e) {
    EmitAsync<LocationFailedEvent>(MapWinRtHresult(e.code()), winrt::to_string(e.message()));
    return false;
  } catch (...) {
    EmitAsync<LocationFailedEvent>(LocationStatus::Failed,
                                   "Failed to start Windows continuous location updates");
    return false;
  }
}

void LocationManager::StopUpdating() {
  pimpl_->StopContinuous();
}

bool LocationManager::IsUpdating() const {
  return pimpl_->updating.load(std::memory_order_acquire);
}

void LocationManager::ReverseGeocode(
    double latitude,
    double longitude,
    const std::string& /*locale*/,
    std::function<void(std::shared_ptr<GeocodeSession>)> callback) {
  detail::OnceLocationCallback<std::shared_ptr<GeocodeSession>> once(std::move(callback));
  if (!detail::IsValidCoordinate(latitude, longitude)) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        LocationStatus::Failed, "Invalid latitude or longitude"));
    return;
  }
#if NATIVEAPI_WINDOWS_HAS_MAPS
  try {
    EnsureWinRtMtaUsage();
    if (!ApiInformation::IsTypePresent(L"Windows.Services.Maps.MapLocationFinder")) {
      once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
          LocationStatus::Unsupported, "Windows MapLocationFinder is not available"));
      return;
    }
    BasicGeoposition bgp{};
    bgp.Latitude = latitude;
    bgp.Longitude = longitude;
    bgp.Altitude = 0.0;
    Geopoint point(bgp);

    auto op = winrt::Windows::Services::Maps::MapLocationFinder::FindLocationsAtAsync(point);
    op.Completed([once](const auto& async_op, AsyncStatus async_status) {
      if (async_status == AsyncStatus::Completed) {
        try {
          auto res = async_op.GetResults();
          const LocationStatus st = MapFinderStatus(res.Status());
          if (st == LocationStatus::Ok) {
            once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
                LocationStatus::Ok, {}, ConvertMapLocations(res)));
          } else {
            once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
                st, "Windows MapLocationFinder reverse geocode failed"));
          }
        } catch (const winrt::hresult_error& e) {
          once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
              MapWinRtHresult(e.code()), winrt::to_string(e.message())));
        } catch (...) {
          once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
              LocationStatus::Failed, "Unexpected reverse geocode error"));
        }
      } else if (async_status == AsyncStatus::Canceled) {
        once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
            LocationStatus::Cancelled, "Reverse geocode cancelled"));
      } else {
        const winrt::hresult hr = async_op.ErrorCode();
        once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
            MapWinRtHresult(hr), winrt::to_string(winrt::hresult_error(hr).message())));
      }
    });
  } catch (const winrt::hresult_error& e) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        MapWinRtHresult(e.code()), winrt::to_string(e.message())));
  } catch (...) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        LocationStatus::Failed, "Failed to invoke Windows reverse geocoder"));
  }
#else
  once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
      LocationStatus::Unsupported, "Windows Maps SDK headers not available in this build"));
#endif
}

void LocationManager::GeocodeAddress(
    const std::string& address,
    const std::string& /*locale*/,
    std::function<void(std::shared_ptr<GeocodeSession>)> callback) {
  detail::OnceLocationCallback<std::shared_ptr<GeocodeSession>> once(std::move(callback));
  if (address.empty()) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        LocationStatus::Failed, "Address must not be empty"));
    return;
  }
#if NATIVEAPI_WINDOWS_HAS_MAPS
  try {
    EnsureWinRtMtaUsage();
    if (!ApiInformation::IsTypePresent(L"Windows.Services.Maps.MapLocationFinder")) {
      once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
          LocationStatus::Unsupported, "Windows MapLocationFinder is not available"));
      return;
    }
    auto op = winrt::Windows::Services::Maps::MapLocationFinder::FindLocationsAsync(
        winrt::to_hstring(address), nullptr, 5u);
    op.Completed([once](const auto& async_op, AsyncStatus async_status) {
      if (async_status == AsyncStatus::Completed) {
        try {
          auto res = async_op.GetResults();
          const LocationStatus st = MapFinderStatus(res.Status());
          if (st == LocationStatus::Ok) {
            once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
                LocationStatus::Ok, {}, ConvertMapLocations(res)));
          } else {
            once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
                st, "Windows MapLocationFinder forward geocode failed"));
          }
        } catch (const winrt::hresult_error& e) {
          once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
              MapWinRtHresult(e.code()), winrt::to_string(e.message())));
        } catch (...) {
          once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
              LocationStatus::Failed, "Unexpected forward geocode error"));
        }
      } else if (async_status == AsyncStatus::Canceled) {
        once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
            LocationStatus::Cancelled, "Forward geocode cancelled"));
      } else {
        const winrt::hresult hr = async_op.ErrorCode();
        once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
            MapWinRtHresult(hr), winrt::to_string(winrt::hresult_error(hr).message())));
      }
    });
  } catch (const winrt::hresult_error& e) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        MapWinRtHresult(e.code()), winrt::to_string(e.message())));
  } catch (...) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        LocationStatus::Failed, "Failed to invoke Windows forward geocoder"));
  }
#else
  once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
      LocationStatus::Unsupported, "Windows Maps SDK headers not available in this build"));
#endif
}

void LocationManager::StartEventListening() {}

void LocationManager::StopEventListening() {}

}  // namespace nativeapi
