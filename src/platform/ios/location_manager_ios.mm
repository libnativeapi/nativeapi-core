#import <CoreLocation/CoreLocation.h>
#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

asm(".linker_option \"-framework\", \"CoreLocation\"");

#include <dispatch/dispatch.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../foundation/log.h"
#include "../../location_manager.h"
#include "../../location_manager_internal.h"

namespace {

using nativeapi::GeoPlace;
using nativeapi::GeocodeSession;
using nativeapi::Location;
using nativeapi::LocationAccuracy;
using nativeapi::LocationFailedEvent;
using nativeapi::LocationManager;
using nativeapi::LocationOptions;
using nativeapi::LocationQueryResult;
using nativeapi::LocationRequestId;
using nativeapi::LocationStatus;
using nativeapi::LocationUpdatedEvent;
using nativeapi::detail::GeoPlaceData;
using nativeapi::detail::LocationInternalAccess;
using nativeapi::detail::OnceLocationCallback;
using nativeapi::detail::SingleLocationRequestTracker;

#if !__has_feature(objc_arc)
template <typename T>
void ObjcRelease(T obj) {
  [obj release];
}
inline void DispatchRelease(dispatch_source_t src) {
  if (src) {
    dispatch_release(src);
  }
}
#else
template <typename T>
void ObjcRelease(T) {}
inline void DispatchRelease(dispatch_source_t) {}
#endif

std::string NSStringToStd(NSString* str) {
  if (!str) {
    return {};
  }
  const char* utf8 = [str UTF8String];
  return utf8 ? std::string(utf8) : std::string();
}

void RunOnMainQueueAsync(std::function<void()> work) {
  if (!work) {
    return;
  }
  auto fn = std::make_shared<std::function<void()>>(std::move(work));
  dispatch_async(dispatch_get_main_queue(), ^{
    if (fn && *fn) {
      (*fn)();
    }
  });
}

CLLocationAccuracy MapAccuracy(LocationAccuracy accuracy) {
  switch (accuracy) {
    case LocationAccuracy::Reduced:
#if defined(__IPHONE_14_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= 140000
      if (@available(iOS 14.0, *)) {
        return kCLLocationAccuracyReduced;
      }
#endif
      return kCLLocationAccuracyThreeKilometers;
    case LocationAccuracy::HundredMeters:
      return kCLLocationAccuracyHundredMeters;
    case LocationAccuracy::TenMeters:
      return kCLLocationAccuracyNearestTenMeters;
    case LocationAccuracy::Best:
      return kCLLocationAccuracyBest;
    case LocationAccuracy::BestForNavigation:
      return kCLLocationAccuracyBestForNavigation;
  }
  return kCLLocationAccuracyHundredMeters;
}

CLAuthorizationStatus CurrentAuthStatus(CLLocationManager* manager) {
#if defined(__IPHONE_14_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= 140000
  if (@available(iOS 14.0, *)) {
    if (manager) {
      return manager.authorizationStatus;
    }
    CLLocationManager* temp = [[CLLocationManager alloc] init];
    CLAuthorizationStatus status = temp.authorizationStatus;
    ObjcRelease(temp);
    return status;
  }
#endif
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  return [CLLocationManager authorizationStatus];
#pragma clang diagnostic pop
}

bool HasBackgroundLocationModeInPlist() {
  id modes = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"UIBackgroundModes"];
  if (![modes isKindOfClass:[NSArray class]]) {
    return false;
  }
  for (id item in (NSArray*)modes) {
    if ([item isKindOfClass:[NSString class]] && [(NSString*)item isEqualToString:@"location"]) {
      return true;
    }
  }
  return false;
}

Location ConvertCLLocation(CLLocation* cl_loc) {
  Location out;
  if (!cl_loc) {
    return out;
  }
  out.latitude = cl_loc.coordinate.latitude;
  out.longitude = cl_loc.coordinate.longitude;
  out.altitude = cl_loc.altitude;
  out.horizontal_accuracy = (cl_loc.horizontalAccuracy >= 0.0) ? cl_loc.horizontalAccuracy : -1.0;
  out.vertical_accuracy = (cl_loc.verticalAccuracy >= 0.0) ? cl_loc.verticalAccuracy : -1.0;
  out.speed_mps = (cl_loc.speed >= 0.0) ? cl_loc.speed : -1.0;
  out.course_degrees = (cl_loc.course >= 0.0) ? cl_loc.course : -1.0;
  if (cl_loc.timestamp) {
    out.timestamp_ms = static_cast<int64_t>([cl_loc.timestamp timeIntervalSince1970] * 1000.0);
  }
#if defined(__IPHONE_15_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= 150000
  if (@available(iOS 15.0, *)) {
    CLLocationSourceInformation* source_info = cl_loc.sourceInformation;
    if (source_info) {
      out.is_mock = (source_info.isSimulatedBySoftware == YES);
    }
  }
#endif
  return nativeapi::detail::SanitizeLocation(out);
}

LocationStatus MapCLError(NSError* error) {
  if (!error) {
    return LocationStatus::Failed;
  }
  if ([error.domain isEqualToString:kCLErrorDomain]) {
    switch (error.code) {
      case kCLErrorDenied:
        return LocationStatus::PermissionDenied;
      case kCLErrorNetwork:
        return LocationStatus::NetworkError;
      case kCLErrorGeocodeCanceled:
        return LocationStatus::Cancelled;
      default:
        return LocationStatus::Failed;
    }
  }
  return LocationStatus::Failed;
}

std::shared_ptr<GeoPlace> ConvertPlacemark(CLPlacemark* placemark) {
  GeoPlaceData data;
  if (!placemark) {
    return LocationInternalAccess::CreateGeoPlace(std::move(data));
  }
  data.name = NSStringToStd(placemark.name);
  data.country = NSStringToStd(placemark.country);
  data.country_code = NSStringToStd(placemark.ISOcountryCode);
  data.administrative_area = NSStringToStd(placemark.administrativeArea);
  data.locality = NSStringToStd(placemark.locality);
  data.sub_locality = NSStringToStd(placemark.subLocality);
  std::string street = NSStringToStd(placemark.thoroughfare);
  std::string sub_street = NSStringToStd(placemark.subThoroughfare);
  if (!street.empty() && !sub_street.empty()) {
    data.thoroughfare = street + " " + sub_street;
  } else if (!street.empty()) {
    data.thoroughfare = street;
  } else {
    data.thoroughfare = sub_street;
  }
  data.postal_code = NSStringToStd(placemark.postalCode);
  if (placemark.location) {
    data.latitude = placemark.location.coordinate.latitude;
    data.longitude = placemark.location.coordinate.longitude;
  }
  data.formatted_address = nativeapi::detail::FormatAddressFromComponents(data);
  return LocationInternalAccess::CreateGeoPlace(std::move(data));
}

NSMutableDictionary* ActiveSingleTasks() {
  static NSMutableDictionary* dict = nil;
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    dict = [[NSMutableDictionary alloc] init];
  });
  return dict;
}

}  // namespace

@interface NativeApiIosSingleLocationTask : NSObject <CLLocationManagerDelegate> {
 @public
  LocationRequestId requestId;
  std::shared_ptr<SingleLocationRequestTracker> tracker;
  std::shared_ptr<NativeApiIosSingleLocationTask*> selfBox;
  dispatch_source_t timeoutTimer;
}
@property(nonatomic, retain) CLLocationManager* manager;
@property(nonatomic, assign) BOOL finished;
- (void)startWithOptions:(const LocationOptions&)options;
- (void)cancelResources;
@end

@implementation NativeApiIosSingleLocationTask

- (void)dealloc {
  if (selfBox) {
    *selfBox = nil;
  }
  if (timeoutTimer) {
    dispatch_source_cancel(timeoutTimer);
    DispatchRelease(timeoutTimer);
    timeoutTimer = nil;
  }
  _manager.delegate = nil;
  [_manager stopUpdatingLocation];
#if !__has_feature(objc_arc)
  [_manager release];
  [super dealloc];
#endif
}

- (void)cancelResources {
  if (self.finished) {
    return;
  }
#if !__has_feature(objc_arc)
  [[self retain] autorelease];
#endif
  self.finished = YES;
  if (selfBox) {
    *selfBox = nil;
  }
  if (timeoutTimer) {
    dispatch_source_cancel(timeoutTimer);
    DispatchRelease(timeoutTimer);
    timeoutTimer = nil;
  }
  if (self.manager) {
    self.manager.delegate = nil;
    [self.manager stopUpdatingLocation];
    self.manager = nil;
  }
  [ActiveSingleTasks() removeObjectForKey:@(requestId)];
}

- (void)startWithOptions:(const LocationOptions&)options {
  if (self.finished) {
    return;
  }
  [ActiveSingleTasks() setObject:self forKey:@(requestId)];
  selfBox = std::make_shared<NativeApiIosSingleLocationTask*>(self);

  if (![CLLocationManager locationServicesEnabled]) {
    [self cancelResources];
    if (tracker) {
      LocationQueryResult res;
      res.status = LocationStatus::ServiceDisabled;
      res.error_message = "Location services are disabled";
      tracker->Complete(requestId, std::move(res));
    }
    return;
  }

  CLLocationManager* mgr = [[CLLocationManager alloc] init];
  self.manager = mgr;
  ObjcRelease(mgr);
  self.manager.delegate = self;

  CLAuthorizationStatus auth = CurrentAuthStatus(self.manager);
  if (auth == kCLAuthorizationStatusDenied || auth == kCLAuthorizationStatusRestricted) {
    [self cancelResources];
    if (tracker) {
      LocationQueryResult res;
      res.status = LocationStatus::PermissionDenied;
      res.error_message = "Location permission denied or restricted";
      tracker->Complete(requestId, std::move(res));
    }
    return;
  }

  self.manager.desiredAccuracy = MapAccuracy(options.accuracy);
  self.manager.distanceFilter = kCLDistanceFilterNone;

  // Arm timeout timer on the main queue using selfBox so there is no retain cycle
  // under ARC and no dangling pointer under MRC.
  std::shared_ptr<NativeApiIosSingleLocationTask*> box = selfBox;
  std::shared_ptr<SingleLocationRequestTracker> weak_tracker = tracker;
  LocationRequestId req_id = requestId;
  int64_t timeout_ms = options.timeout_ms;

  timeoutTimer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0,
                                        dispatch_get_main_queue());
  if (timeoutTimer) {
    dispatch_source_set_timer(
        timeoutTimer,
        dispatch_time(DISPATCH_TIME_NOW, timeout_ms * static_cast<int64_t>(NSEC_PER_MSEC)),
        DISPATCH_TIME_FOREVER, 50 * NSEC_PER_MSEC);
    dispatch_source_set_event_handler(timeoutTimer, ^{
      NativeApiIosSingleLocationTask* strongSelf = box ? *box : nil;
      if (strongSelf && !strongSelf.finished) {
        [strongSelf cancelResources];
      }
      if (weak_tracker) {
        weak_tracker->Timeout(req_id, "Single location request timed out");
      }
    });
    dispatch_resume(timeoutTimer);
  }

  if ([self.manager respondsToSelector:@selector(requestLocation)]) {
    [self.manager requestLocation];
  } else {
    [self.manager startUpdatingLocation];
  }
}

- (void)locationManager:(CLLocationManager*)manager
     didUpdateLocations:(NSArray<CLLocation*>*)locations {
  (void)manager;
  if (self.finished) {
    return;
  }
  CLLocation* latest = [locations lastObject];
  if (!latest) {
    return;
  }
  LocationQueryResult res;
  res.status = LocationStatus::Ok;
  res.location = ConvertCLLocation(latest);
  auto t = tracker;
  LocationRequestId req_id = requestId;
  [self cancelResources];
  if (t) {
    t->Complete(req_id, std::move(res));
  }
}

- (void)locationManager:(CLLocationManager*)manager didFailWithError:(NSError*)error {
  (void)manager;
  if (self.finished) {
    return;
  }
  LocationQueryResult res;
  res.status = MapCLError(error);
  res.error_message = NSStringToStd(error.localizedDescription);
  auto t = tracker;
  LocationRequestId req_id = requestId;
  [self cancelResources];
  if (t) {
    t->Complete(req_id, std::move(res));
  }
}

@end

@interface NativeApiIosContinuousLocationDelegate : NSObject <CLLocationManagerDelegate> {
 @public
  std::function<void(const Location&)> onUpdate;
  std::function<void(LocationStatus, const std::string&)> onFailure;
}
@end

@implementation NativeApiIosContinuousLocationDelegate

- (void)locationManager:(CLLocationManager*)manager
     didUpdateLocations:(NSArray<CLLocation*>*)locations {
  (void)manager;
  if (!onUpdate || !locations) {
    return;
  }
  for (CLLocation* cl_loc in locations) {
    if (cl_loc) {
      onUpdate(ConvertCLLocation(cl_loc));
    }
  }
}

- (void)locationManager:(CLLocationManager*)manager didFailWithError:(NSError*)error {
  (void)manager;
  if (!onFailure || !error) {
    return;
  }
  if ([error.domain isEqualToString:kCLErrorDomain] && error.code == kCLErrorLocationUnknown) {
    // Transient CoreLocation condition during continuous monitoring.
    return;
  }
  onFailure(MapCLError(error), NSStringToStd(error.localizedDescription));
}

@end

namespace nativeapi {

struct IosContinuousState {
  std::atomic<bool> updating{false};
  CLLocationManager* manager = nil;
  NativeApiIosContinuousLocationDelegate* delegate = nil;

  void StopAndReleaseOnMain() {
    if (manager) {
      manager.delegate = nil;
      [manager stopUpdatingLocation];
      ObjcRelease(manager);
      manager = nil;
    }
    if (delegate) {
      delegate->onUpdate = nullptr;
      delegate->onFailure = nullptr;
      ObjcRelease(delegate);
      delegate = nil;
    }
  }

  ~IosContinuousState() {
    if (manager || delegate) {
      CLLocationManager* mgr = manager;
      NativeApiIosContinuousLocationDelegate* del = delegate;
      manager = nil;
      delegate = nil;
      RunOnMainQueueAsync([mgr, del]() {
        @autoreleasepool {
          if (mgr) {
            mgr.delegate = nil;
            [mgr stopUpdatingLocation];
            ObjcRelease(mgr);
          }
          if (del) {
            del->onUpdate = nullptr;
            del->onFailure = nullptr;
            ObjcRelease(del);
          }
        }
      });
    }
  }
};

class LocationManager::Impl {
 public:
  Impl()
      : tracker(std::make_shared<SingleLocationRequestTracker>()),
        continuous(std::make_shared<IosContinuousState>()) {}

  ~Impl() {
    tracker->CancelAll(LocationStatus::Cancelled, "LocationManager destroyed");
    auto state = continuous;
    state->updating.store(false, std::memory_order_release);
    RunOnMainQueueAsync([state]() {
      @autoreleasepool {
        state->StopAndReleaseOnMain();
      }
    });
  }

  std::shared_ptr<SingleLocationRequestTracker> tracker;
  std::shared_ptr<IosContinuousState> continuous;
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
  return true;
}

bool LocationManager::IsLocationServiceEnabled() const {
  @autoreleasepool {
    return [CLLocationManager locationServicesEnabled] == YES;
  }
}

LocationRequestId LocationManager::RequestSingleLocation(
    const LocationOptions& options,
    std::function<void(const LocationQueryResult&)> callback) {
  const LocationOptions sanitized = detail::SanitizeLocationOptions(options);
  auto tracker = pimpl_->tracker;
  LocationRequestId req_id = tracker->Register(std::move(callback));

  tracker->SetCancelHook(req_id, [req_id]() {
    RunOnMainQueueAsync([req_id]() {
      @autoreleasepool {
        NativeApiIosSingleLocationTask* task = [ActiveSingleTasks() objectForKey:@(req_id)];
        if (task) {
          [task cancelResources];
        }
      }
    });
  });

  RunOnMainQueueAsync([req_id, sanitized, tracker]() {
    @autoreleasepool {
      if (!tracker->IsPending(req_id)) {
        return;
      }
      NativeApiIosSingleLocationTask* task = [[NativeApiIosSingleLocationTask alloc] init];
      task->requestId = req_id;
      task->tracker = tracker;
      [task startWithOptions:sanitized];
      ObjcRelease(task);
    }
  });

  return req_id;
}

bool LocationManager::CancelSingleLocation(LocationRequestId request_id) {
  return pimpl_->tracker->Cancel(request_id, "Single location request cancelled");
}

bool LocationManager::IsSingleLocationPending(LocationRequestId request_id) const {
  return pimpl_->tracker->IsPending(request_id);
}

bool LocationManager::StartUpdating(const LocationOptions& options) {
  @autoreleasepool {
    if (![CLLocationManager locationServicesEnabled]) {
      EmitAsync<LocationFailedEvent>(LocationStatus::ServiceDisabled,
                                     "Location services are disabled");
      return false;
    }
    CLAuthorizationStatus auth = CurrentAuthStatus(nil);
    if (auth == kCLAuthorizationStatusDenied || auth == kCLAuthorizationStatusRestricted) {
      EmitAsync<LocationFailedEvent>(LocationStatus::PermissionDenied,
                                     "Location permission denied or restricted");
      return false;
    }

    const LocationOptions sanitized = detail::SanitizeLocationOptions(options);
    auto state = pimpl_->continuous;
    state->updating.store(true, std::memory_order_release);

    auto guarded_update = CreateGuardedCallback(
        std::function<void(const Location&)>([this, state](const Location& loc) {
          if (state->updating.load(std::memory_order_acquire)) {
            EmitAsync<LocationUpdatedEvent>(loc);
          }
        }));
    auto guarded_failure = CreateGuardedCallback(
        std::function<void(LocationStatus, const std::string&)>(
            [this, state](LocationStatus status, const std::string& msg) {
              if (state->updating.load(std::memory_order_acquire)) {
                EmitAsync<LocationFailedEvent>(status, msg);
              }
            }));

    RunOnMainQueueAsync([state, sanitized, guarded_update, guarded_failure]() {
      @autoreleasepool {
        if (!state->updating.load(std::memory_order_acquire)) {
          return;
        }
        if (!state->delegate) {
          state->delegate = [[NativeApiIosContinuousLocationDelegate alloc] init];
        }
        state->delegate->onUpdate = guarded_update;
        state->delegate->onFailure = guarded_failure;

        if (!state->manager) {
          state->manager = [[CLLocationManager alloc] init];
          state->manager.delegate = state->delegate;
        }

        state->manager.desiredAccuracy = MapAccuracy(sanitized.accuracy);
        state->manager.distanceFilter =
            (sanitized.distance_filter_meters > 0.0) ? sanitized.distance_filter_meters
                                                     : kCLDistanceFilterNone;
        if (sanitized.allow_background && HasBackgroundLocationModeInPlist()) {
          state->manager.allowsBackgroundLocationUpdates = YES;
        } else {
          state->manager.allowsBackgroundLocationUpdates = NO;
        }
        [state->manager startUpdatingLocation];
      }
    });
    return true;
  }
}

void LocationManager::StopUpdating() {
  auto state = pimpl_->continuous;
  if (!state->updating.exchange(false, std::memory_order_acq_rel)) {
    return;
  }
  RunOnMainQueueAsync([state]() {
    @autoreleasepool {
      if (!state->updating.load(std::memory_order_acquire) && state->manager) {
        [state->manager stopUpdatingLocation];
      }
    }
  });
}

bool LocationManager::IsUpdating() const {
  return pimpl_->continuous->updating.load(std::memory_order_acquire);
}

void LocationManager::ReverseGeocode(
    double latitude,
    double longitude,
    const std::string& locale,
    std::function<void(std::shared_ptr<GeocodeSession>)> callback) {
  OnceLocationCallback<std::shared_ptr<GeocodeSession>> once(std::move(callback));
  if (!detail::IsValidCoordinate(latitude, longitude)) {
    once.Complete(LocationInternalAccess::CreateGeocodeSession(
        LocationStatus::Failed, "Invalid latitude or longitude"));
    return;
  }

  @autoreleasepool {
    CLLocation* cl_loc = [[CLLocation alloc] initWithLatitude:latitude longitude:longitude];
    NSLocale* ns_locale = nil;
    if (!locale.empty()) {
      NSString* loc_str = [NSString stringWithUTF8String:locale.c_str()];
      if (loc_str) {
        ns_locale = [NSLocale localeWithLocaleIdentifier:loc_str];
      }
    }

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    CLGeocoder* geocoder = [[CLGeocoder alloc] init];
    void (^handler)(NSArray<CLPlacemark*>*, NSError*) =
        ^(NSArray<CLPlacemark*>* placemarks, NSError* error) {
          (void)geocoder;
          if (error) {
            if ([error.domain isEqualToString:kCLErrorDomain] &&
                error.code == kCLErrorGeocodeFoundNoResult) {
              once.Complete(LocationInternalAccess::CreateGeocodeSession(LocationStatus::Ok, {}));
              return;
            }
            once.Complete(LocationInternalAccess::CreateGeocodeSession(
                MapCLError(error), NSStringToStd(error.localizedDescription)));
            return;
          }
          std::vector<std::shared_ptr<GeoPlace>> places;
          if (placemarks) {
            places.reserve(placemarks.count);
            for (CLPlacemark* pm in placemarks) {
              places.push_back(ConvertPlacemark(pm));
            }
          }
          once.Complete(
              LocationInternalAccess::CreateGeocodeSession(LocationStatus::Ok, {}, std::move(places)));
        };

    if (ns_locale) {
      [geocoder reverseGeocodeLocation:cl_loc preferredLocale:ns_locale completionHandler:handler];
    } else {
      [geocoder reverseGeocodeLocation:cl_loc completionHandler:handler];
    }

    ObjcRelease(geocoder);
#pragma clang diagnostic pop
    ObjcRelease(cl_loc);
  }
}

void LocationManager::GeocodeAddress(
    const std::string& address,
    const std::string& locale,
    std::function<void(std::shared_ptr<GeocodeSession>)> callback) {
  OnceLocationCallback<std::shared_ptr<GeocodeSession>> once(std::move(callback));
  if (address.empty()) {
    once.Complete(LocationInternalAccess::CreateGeocodeSession(LocationStatus::Failed,
                                                               "Address must not be empty"));
    return;
  }

  @autoreleasepool {
    NSString* ns_addr = [NSString stringWithUTF8String:address.c_str()];
    if (!ns_addr) {
      once.Complete(LocationInternalAccess::CreateGeocodeSession(LocationStatus::Failed,
                                                                 "Invalid UTF-8 address string"));
      return;
    }
    NSLocale* ns_locale = nil;
    if (!locale.empty()) {
      NSString* loc_str = [NSString stringWithUTF8String:locale.c_str()];
      if (loc_str) {
        ns_locale = [NSLocale localeWithLocaleIdentifier:loc_str];
      }
    }

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    CLGeocoder* geocoder = [[CLGeocoder alloc] init];
    void (^handler)(NSArray<CLPlacemark*>*, NSError*) =
        ^(NSArray<CLPlacemark*>* placemarks, NSError* error) {
          (void)geocoder;
          if (error) {
            if ([error.domain isEqualToString:kCLErrorDomain] &&
                error.code == kCLErrorGeocodeFoundNoResult) {
              once.Complete(LocationInternalAccess::CreateGeocodeSession(LocationStatus::Ok, {}));
              return;
            }
            once.Complete(LocationInternalAccess::CreateGeocodeSession(
                MapCLError(error), NSStringToStd(error.localizedDescription)));
            return;
          }
          std::vector<std::shared_ptr<GeoPlace>> places;
          if (placemarks) {
            places.reserve(placemarks.count);
            for (CLPlacemark* pm in placemarks) {
              places.push_back(ConvertPlacemark(pm));
            }
          }
          once.Complete(
              LocationInternalAccess::CreateGeocodeSession(LocationStatus::Ok, {}, std::move(places)));
        };

    if (ns_locale) {
      [geocoder geocodeAddressString:ns_addr
                            inRegion:nil
                     preferredLocale:ns_locale
                   completionHandler:handler];
    } else {
      [geocoder geocodeAddressString:ns_addr completionHandler:handler];
    }

    ObjcRelease(geocoder);
#pragma clang diagnostic pop
  }
}

void LocationManager::StartEventListening() {}

void LocationManager::StopEventListening() {}

}  // namespace nativeapi
