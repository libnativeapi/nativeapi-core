#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

namespace detail {
struct LocationInternalAccess;
}  // namespace detail

/**
 * @brief Opaque identifier for a single-shot location request.
 *
 * A value of 0 indicates that no pending request was scheduled (for example,
 * when the platform does not support location services).
 */
using LocationRequestId = uint64_t;

/**
 * @brief Desired horizontal accuracy tier for location fixes.
 */
enum class LocationAccuracy {
  /** Coarse / approximate city-level accuracy (~3-5 km), lowest power usage. */
  Reduced,
  /** Approximate accuracy within roughly 100 meters. */
  HundredMeters,
  /** High accuracy within roughly 10 meters. */
  TenMeters,
  /** Highest general-purpose accuracy available from platform providers. */
  Best,
  /** Highest accuracy tuned for turn-by-turn navigation, highest power usage. */
  BestForNavigation
};

/**
 * @brief Normalized cross-platform status code for location and geocoding operations.
 */
enum class LocationStatus {
  /** Operation succeeded. */
  Ok,
  /** Operation was explicitly cancelled by the caller. */
  Cancelled,
  /** Location permission was denied or restricted by the user or OS policy. */
  PermissionDenied,
  /** System-wide location services are disabled or unavailable. */
  ServiceDisabled,
  /** Request timed out before a valid fix could be obtained. */
  Timeout,
  /** A network error prevented obtaining a fix or completing geocoding. */
  NetworkError,
  /** Operation failed due to a platform or invalid-input error. */
  Failed,
  /** Location or geocoding is not supported on the current platform or device. */
  Unsupported
};

/**
 * @brief Configuration options for single-shot and continuous location requests.
 */
struct LocationOptions {
  /** Desired accuracy tier. */
  LocationAccuracy accuracy = LocationAccuracy::HundredMeters;
  /** Minimum horizontal displacement in meters between continuous updates. */
  double distance_filter_meters = 10.0;
  /** Desired update interval in milliseconds for continuous updates. */
  int64_t interval_ms = 5000;
  /** Maximum time in milliseconds to wait for a single-shot location fix. */
  int64_t timeout_ms = 15000;
  /**
   * Whether continuous updates should continue in the background when permitted
   * by host configuration (e.g. iOS UIBackgroundModes=location, Android
   * foreground service, OpenHarmony LOCATION continuous task).
   */
  bool allow_background = false;
};

/**
 * @brief Pure POD WGS-84 coordinate fix safe to embed inside Event subclasses.
 *
 * Coordinates are always passed through in raw WGS-84 as returned by the OS
 * without applying regional datum offsets. Unavailable optional measurements
 * use -1.0 sentinel values.
 */
struct Location {
  /** WGS-84 latitude in degrees, in the range [-90.0, 90.0]. */
  double latitude = 0.0;
  /** WGS-84 longitude in degrees, in the range [-180.0, 180.0]. */
  double longitude = 0.0;
  /** Altitude in meters above sea level (WGS-84 ellipsoid/geoid per platform). */
  double altitude = 0.0;
  /** Horizontal accuracy radius in meters, or -1.0 if unavailable. */
  double horizontal_accuracy = -1.0;
  /** Vertical accuracy radius in meters, or -1.0 if unavailable. */
  double vertical_accuracy = -1.0;
  /** Instantaneous ground speed in meters per second, or -1.0 if unavailable. */
  double speed_mps = -1.0;
  /** Direction of travel in degrees clockwise from true north [0, 360), or -1.0 if unavailable. */
  double course_degrees = -1.0;
  /** Fix acquisition timestamp in milliseconds since Unix epoch (UTC). */
  int64_t timestamp_ms = 0;
  /** True when the OS reports the fix was simulated or produced by a mock provider. */
  bool is_mock = false;
};

/**
 * @brief Result payload delivered to RequestSingleLocation() callbacks.
 */
struct LocationQueryResult {
  /** Settlement status for the single-shot location request. */
  LocationStatus status = LocationStatus::Ok;
  /** Obtained WGS-84 location fix when status is LocationStatus::Ok. */
  Location location;
  /** Optional diagnostic error message; empty when status is LocationStatus::Ok. */
  std::string error_message;
};

/**
 * @brief Geocoded structured address (IdTypeTag = 53).
 *
 * Immutable handle object returned inside a GeocodeSession. Represents a single
 * placemark resolved from either ReverseGeocode() or GeocodeAddress().
 */
class GeoPlace {
 public:
  ~GeoPlace();
  GeoPlace(const GeoPlace&) = delete;
  GeoPlace& operator=(const GeoPlace&) = delete;
  GeoPlace(GeoPlace&&) = delete;
  GeoPlace& operator=(GeoPlace&&) = delete;

  /** @brief Returns the human-readable placemark name, or empty string if unavailable. */
  std::string GetName() const;
  /** @brief Returns the full formatted address string, or empty string if unavailable. */
  std::string GetFormattedAddress() const;
  /** @brief Returns the country or region name, or empty string if unavailable. */
  std::string GetCountry() const;
  /** @brief Returns the ISO country code (e.g. "CN", "US"), or empty string if unavailable. */
  std::string GetCountryCode() const;
  /** @brief Returns the province, state, or administrative area, or empty string if unavailable. */
  std::string GetAdministrativeArea() const;
  /** @brief Returns the city or locality name, or empty string if unavailable. */
  std::string GetLocality() const;
  /** @brief Returns the district or sub-locality name, or empty string if unavailable. */
  std::string GetSubLocality() const;
  /** @brief Returns the street or thoroughfare name, or empty string if unavailable. */
  std::string GetThoroughfare() const;
  /** @brief Returns the postal or ZIP code, or empty string if unavailable. */
  std::string GetPostalCode() const;
  /** @brief Returns the WGS-84 latitude of this place in degrees. */
  double GetLatitude() const;
  /** @brief Returns the WGS-84 longitude of this place in degrees. */
  double GetLongitude() const;

 private:
  class Impl;
  explicit GeoPlace(std::unique_ptr<Impl> impl);
  friend class LocationManager;
  friend struct detail::LocationInternalAccess;
  std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief Immutable snapshot of a forward or reverse geocode query (IdTypeTag = 54).
 *
 * Delivered asynchronously to ReverseGeocode() and GeocodeAddress() callbacks.
 */
class GeocodeSession {
 public:
  ~GeocodeSession();
  GeocodeSession(const GeocodeSession&) = delete;
  GeocodeSession& operator=(const GeocodeSession&) = delete;
  GeocodeSession(GeocodeSession&&) = delete;
  GeocodeSession& operator=(GeocodeSession&&) = delete;

  /** @brief Returns the outcome status of the geocode query. */
  LocationStatus GetStatus() const;
  /** @brief Returns the diagnostic error message, or empty string on success. */
  std::string GetErrorMessage() const;
  /** @brief Returns the list of matched GeoPlace objects (empty when no match or failed). */
  std::vector<std::shared_ptr<GeoPlace>> GetPlaces() const;

 private:
  class Impl;
  explicit GeocodeSession(std::unique_ptr<Impl> impl);
  friend class LocationManager;
  friend struct detail::LocationInternalAccess;
  std::unique_ptr<Impl> pimpl_;
};

/** @brief Base event for continuous location updates and errors. */
class LocationEvent : public Event {
 public:
  std::string GetTypeName() const override { return "LocationEvent"; }
};

/** @brief Emitted when a new WGS-84 coordinate fix arrives during continuous updates. */
class LocationUpdatedEvent : public LocationEvent {
 public:
  explicit LocationUpdatedEvent(const Location& location) : location_(location) {}
  /** @brief Returns the newly acquired WGS-84 Location fix. */
  Location GetLocation() const { return location_; }
  std::string GetTypeName() const override { return "LocationUpdatedEvent"; }

 private:
  Location location_;
};

/** @brief Emitted when continuous location monitoring encounters a non-transient error. */
class LocationFailedEvent : public LocationEvent {
 public:
  LocationFailedEvent(LocationStatus status, std::string message)
      : status_(status), message_(std::move(message)) {}
  /** @brief Returns the normalized failure status. */
  LocationStatus GetStatus() const { return status_; }
  /** @brief Returns the diagnostic failure message. */
  std::string GetMessage() const { return message_; }
  std::string GetTypeName() const override { return "LocationFailedEvent"; }

 private:
  LocationStatus status_;
  std::string message_;
};

/**
 * @brief Unified cross-platform single-shot/continuous location and geocoding manager.
 *
 * Wraps native OS location providers without requiring Google Play Services:
 * CoreLocation + CLGeocoder on iOS/macOS, AOSP android.location.LocationManager
 * + android.location.Geocoder on Android, @ohos.geoLocationManager on
 * OpenHarmony, WinRT Geolocator + MapLocationFinder on Windows, and GeoClue2
 * D-Bus on Linux.
 *
 * All returned coordinates are raw WGS-84. Asynchronous callbacks and emitted
 * events are delivered on the platform main thread via RunOnMainThread().
 *
 * @code
 * auto& loc = nativeapi::LocationManager::GetInstance();
 * if (nativeapi::LocationManager::IsSupported() && loc.IsLocationServiceEnabled()) {
 *   nativeapi::LocationOptions opts;
 *   opts.accuracy = nativeapi::LocationAccuracy::HundredMeters;
 *   opts.timeout_ms = 10000;
 *   auto req_id = loc.RequestSingleLocation(opts, [](const nativeapi::LocationQueryResult& res) {
 *     if (res.status == nativeapi::LocationStatus::Ok) {
 *       nativeapi::LocationManager::GetInstance().ReverseGeocode(
 *           res.location.latitude, res.location.longitude, "",
 *           [](std::shared_ptr<nativeapi::GeocodeSession> session) {
 *             if (session && session->GetStatus() == nativeapi::LocationStatus::Ok) {
 *               auto places = session->GetPlaces();
 *             }
 *           });
 *     }
 *   });
 *   (void)req_id;
 * }
 * @endcode
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - CoreLocation CLLocationManager and CLGeocoder
 * - Windows: ✅ Fully supported - WinRT Geolocator and MapLocationFinder (when available)
 * - Linux: ⚠️ Partial - GeoClue2 D-Bus for location when service is running; geocoding returns Unsupported
 * - Android: ✅ Fully supported - Zero-GMS AOSP LocationManager (FUSED_PROVIDER API 31+ / GPS+NETWORK fallback) and Geocoder
 * - iOS: ✅ Fully supported - CoreLocation CLLocationManager (including reduced accuracy and mock detection) and CLGeocoder
 * - OpenHarmony: ✅ Fully supported - @ohos.geoLocationManager with automatic coarse-permission downgrade and geocoding
 */
class LocationManager : public EventEmitter<LocationEvent> {
 public:
  /** @brief Returns the process-wide LocationManager singleton. */
  static LocationManager& GetInstance();

  /**
   * @brief Checks whether native location services are supported on this platform.
   * @return true when a native location backend is available; false on WASI or
   *         Linux systems without GeoClue2.
   */
  static bool IsSupported();

  /**
   * @brief Checks whether forward and reverse geocoding are available on this device.
   * @return true when native geocoding is present; false on Linux, WASI, or
   *         Android devices where Geocoder.isPresent() is false.
   */
  static bool IsGeocodingSupported();

  ~LocationManager() override;
  LocationManager(const LocationManager&) = delete;
  LocationManager& operator=(const LocationManager&) = delete;
  LocationManager(LocationManager&&) = delete;
  LocationManager& operator=(LocationManager&&) = delete;

  /**
   * @brief Checks whether system-wide location services are currently enabled.
   * @return true if OS location services are turned on; false if disabled or unsupported.
   */
  bool IsLocationServiceEnabled() const;

  /**
   * @brief Requests a single WGS-84 location fix asynchronously.
   *
   * The @p callback is invoked at most once on the main thread via
   * RunOnMainThread(). If @p options.timeout_ms elapses before a fix arrives,
   * the request settles with LocationStatus::Timeout.
   *
   * @param options Accuracy, timeout, and provider options.
   * @param callback Completion callback receiving the LocationQueryResult.
   * @return Non-zero LocationRequestId for tracking or cancellation, or 0 if no
   *         pending request could be scheduled (e.g. unsupported platform).
   */
  LocationRequestId RequestSingleLocation(
      const LocationOptions& options,
      std::function<void(const LocationQueryResult&)> callback);

  /**
   * @brief Cancels an in-flight single-shot location request.
   *
   * If @p request_id is still pending, stops native acquisition immediately and
   * invokes its callback once with LocationStatus::Cancelled.
   *
   * @param request_id Identifier returned by RequestSingleLocation().
   * @return true if the request was pending and cancelled; false if unknown or already settled.
   */
  bool CancelSingleLocation(LocationRequestId request_id);

  /**
   * @brief Checks whether a single-shot location request is still pending.
   * @param request_id Identifier returned by RequestSingleLocation().
   * @return true while the request has neither settled nor been cancelled; false otherwise.
   */
  bool IsSingleLocationPending(LocationRequestId request_id) const;

  /**
   * @brief Starts continuous location updates, emitting LocationUpdatedEvent and LocationFailedEvent.
   *
   * Calling StartUpdating() while already updating reconfigures updates with
   * the new @p options.
   *
   * @param options Accuracy, distance filter, interval, and background options.
   * @return true if continuous monitoring started; false if unsupported, disabled, or denied.
   */
  bool StartUpdating(const LocationOptions& options);

  /**
   * @brief Stops continuous location updates and releases active native location listeners.
   */
  void StopUpdating();

  /**
   * @brief Checks whether continuous location updates are currently active.
   * @return true if StartUpdating() is active and StopUpdating() has not been called; false otherwise.
   */
  bool IsUpdating() const;

  /**
   * @brief Converts a WGS-84 coordinate pair into structured GeoPlace addresses asynchronously.
   *
   * The @p callback is invoked once on the main thread with a non-null GeocodeSession.
   *
   * @param latitude WGS-84 latitude in degrees [-90.0, 90.0].
   * @param longitude WGS-84 longitude in degrees [-180.0, 180.0].
   * @param locale Optional BCP-47 locale tag (e.g. "zh-CN", "en-US"); empty uses system locale.
   * @param callback Completion callback receiving the immutable GeocodeSession.
   */
  void ReverseGeocode(double latitude,
                      double longitude,
                      const std::string& locale,
                      std::function<void(std::shared_ptr<GeocodeSession>)> callback);

  /**
   * @brief Converts a free-form address string into WGS-84 GeoPlace matches asynchronously.
   *
   * The @p callback is invoked once on the main thread with a non-null GeocodeSession.
   *
   * @param address Non-empty address or place query string.
   * @param locale Optional BCP-47 locale tag (e.g. "zh-CN", "en-US"); empty uses system locale.
   * @param callback Completion callback receiving the immutable GeocodeSession.
   */
  void GeocodeAddress(const std::string& address,
                      const std::string& locale,
                      std::function<void(std::shared_ptr<GeocodeSession>)> callback);

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  LocationManager();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
