#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <UserNotifications/UserNotifications.h>

#ifndef NATIVEAPI_APPLE_PERMISSION_CAMERA
#define NATIVEAPI_APPLE_PERMISSION_CAMERA 1
#endif
#ifndef NATIVEAPI_APPLE_PERMISSION_MICROPHONE
#define NATIVEAPI_APPLE_PERMISSION_MICROPHONE 1
#endif
#ifndef NATIVEAPI_APPLE_PERMISSION_PHOTOS
#define NATIVEAPI_APPLE_PERMISSION_PHOTOS 1
#endif
#ifndef NATIVEAPI_APPLE_PERMISSION_LOCATION
#define NATIVEAPI_APPLE_PERMISSION_LOCATION 1
#endif
#ifndef NATIVEAPI_APPLE_PERMISSION_BLUETOOTH
#define NATIVEAPI_APPLE_PERMISSION_BLUETOOTH 1
#endif
#ifndef NATIVEAPI_APPLE_PERMISSION_CONTACTS
#define NATIVEAPI_APPLE_PERMISSION_CONTACTS 1
#endif
#ifndef NATIVEAPI_APPLE_PERMISSION_CALENDAR
#define NATIVEAPI_APPLE_PERMISSION_CALENDAR 1
#endif
#ifndef NATIVEAPI_APPLE_PERMISSION_REMINDERS
#define NATIVEAPI_APPLE_PERMISSION_REMINDERS 1
#endif
#ifndef NATIVEAPI_APPLE_PERMISSION_SENSORS
#define NATIVEAPI_APPLE_PERMISSION_SENSORS 1
#endif

asm(".linker_option \"-framework\", \"UserNotifications\"");

#if NATIVEAPI_APPLE_PERMISSION_CAMERA || NATIVEAPI_APPLE_PERMISSION_MICROPHONE
#import <AVFoundation/AVFoundation.h>
asm(".linker_option \"-framework\", \"AVFoundation\"");
#endif

#if NATIVEAPI_APPLE_PERMISSION_PHOTOS
#import <Photos/Photos.h>
asm(".linker_option \"-framework\", \"Photos\"");
#endif

#if NATIVEAPI_APPLE_PERMISSION_LOCATION
#import <CoreLocation/CoreLocation.h>
asm(".linker_option \"-framework\", \"CoreLocation\"");
#endif

#if NATIVEAPI_APPLE_PERMISSION_BLUETOOTH
#import <CoreBluetooth/CoreBluetooth.h>
asm(".linker_option \"-framework\", \"CoreBluetooth\"");
#endif

#if NATIVEAPI_APPLE_PERMISSION_CONTACTS
#import <Contacts/Contacts.h>
asm(".linker_option \"-framework\", \"Contacts\"");
#endif

#if NATIVEAPI_APPLE_PERMISSION_CALENDAR || NATIVEAPI_APPLE_PERMISSION_REMINDERS
#import <EventKit/EventKit.h>
asm(".linker_option \"-framework\", \"EventKit\"");
#endif

#if NATIVEAPI_APPLE_PERMISSION_SENSORS
#import <CoreMotion/CoreMotion.h>
asm(".linker_option \"-framework\", \"CoreMotion\"");
#endif

#include <dispatch/dispatch.h>

#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../foundation/log.h"
#include "../../permission_manager.h"
#include "../../permission_manager_internal.h"

namespace {

using nativeapi::Permission;
using nativeapi::PermissionResult;
using nativeapi::PermissionStatus;
using nativeapi::detail::OncePermissionCallback;

#if NATIVEAPI_APPLE_PERMISSION_LOCATION
NSString* const kLocationAlwaysRequestedDefaultsKey =
    @"nativeapi.permissions.ios.location_always_requested";
#endif

#if !__has_feature(objc_arc)
template <typename T>
void ObjcRelease(T obj) {
  [obj release];
}
#else
template <typename T>
void ObjcRelease(T) {}
#endif

bool HasInfoPlistUsageKey(const std::string& key) {
  NSString* ns_key = [NSString stringWithUTF8String:key.c_str()];
  if (!ns_key) {
    return false;
  }
  id value = [[NSBundle mainBundle] objectForInfoDictionaryKey:ns_key];
  return [value isKindOfClass:[NSString class]] && [(NSString*)value length] > 0;
}

bool ValidateInfoPlistForPermission(Permission permission, std::string& missing_message) {
  const auto key_groups =
      nativeapi::detail::RequiredAppleUsageDescriptionKeys(permission, /*is_ios=*/true);
  for (const auto& group : key_groups) {
    bool satisfied = false;
    for (const auto& key : group) {
      if (HasInfoPlistUsageKey(key)) {
        satisfied = true;
        break;
      }
    }
    if (!satisfied && !group.empty()) {
      missing_message = "Missing required Info.plist key: " + group.front();
      NATIVEAPI_LOG_ERROR("PermissionManager",
                          "iOS TCC guard blocked request: " << missing_message);
      return false;
    }
  }
  return true;
}

std::string NSStringToStd(NSString* str) {
  if (!str) {
    return {};
  }
  const char* utf8 = [str UTF8String];
  return utf8 ? std::string(utf8) : std::string();
}

#if NATIVEAPI_APPLE_PERMISSION_CAMERA || NATIVEAPI_APPLE_PERMISSION_MICROPHONE
PermissionStatus MapAVStatus(AVAuthorizationStatus status) {
  switch (status) {
    case AVAuthorizationStatusNotDetermined:
      return PermissionStatus::NotDetermined;
    case AVAuthorizationStatusAuthorized:
      return PermissionStatus::Granted;
    case AVAuthorizationStatusDenied:
      return PermissionStatus::PermanentlyDenied;
    case AVAuthorizationStatusRestricted:
      return PermissionStatus::Restricted;
  }
  return PermissionStatus::NotDetermined;
}
#endif

#if NATIVEAPI_APPLE_PERMISSION_PHOTOS
PermissionStatus MapPHStatus(PHAuthorizationStatus status) {
  switch (status) {
    case PHAuthorizationStatusNotDetermined:
      return PermissionStatus::NotDetermined;
    case PHAuthorizationStatusAuthorized:
      return PermissionStatus::Granted;
#if defined(__IPHONE_14_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= 140000
    case PHAuthorizationStatusLimited:
      return PermissionStatus::Limited;
#endif
    case PHAuthorizationStatusDenied:
      return PermissionStatus::PermanentlyDenied;
    case PHAuthorizationStatusRestricted:
      return PermissionStatus::Restricted;
  }
  return PermissionStatus::NotDetermined;
}
#endif

#if NATIVEAPI_APPLE_PERMISSION_LOCATION
CLAuthorizationStatus CurrentLocationAuthStatus(CLLocationManager* manager) {
  if (@available(iOS 14.0, *)) {
    if (manager) {
      return manager.authorizationStatus;
    }
    CLLocationManager* temp = [[CLLocationManager alloc] init];
    CLAuthorizationStatus status = temp.authorizationStatus;
    ObjcRelease(temp);
    return status;
  }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  return [CLLocationManager authorizationStatus];
#pragma clang diagnostic pop
}

PermissionStatus MapCLStatus(CLAuthorizationStatus status, Permission permission) {
  switch (status) {
    case kCLAuthorizationStatusNotDetermined:
      return PermissionStatus::NotDetermined;
    case kCLAuthorizationStatusRestricted:
      return PermissionStatus::Restricted;
    case kCLAuthorizationStatusDenied:
      return PermissionStatus::PermanentlyDenied;
    case kCLAuthorizationStatusAuthorizedAlways:
      return PermissionStatus::Granted;
    case kCLAuthorizationStatusAuthorizedWhenInUse:
      if (permission == Permission::LocationAlways) {
        BOOL previously_requested =
            [[NSUserDefaults standardUserDefaults] boolForKey:kLocationAlwaysRequestedDefaultsKey];
        return previously_requested ? PermissionStatus::PermanentlyDenied
                                    : PermissionStatus::NotDetermined;
      }
      return PermissionStatus::Granted;
    default:
      return PermissionStatus::NotDetermined;
  }
}
#endif

#if NATIVEAPI_APPLE_PERMISSION_BLUETOOTH
PermissionStatus MapCBAuthorization() {
  if (@available(iOS 13.1, *)) {
    switch (CBManager.authorization) {
      case CBManagerAuthorizationNotDetermined:
        return PermissionStatus::NotDetermined;
      case CBManagerAuthorizationAllowedAlways:
        return PermissionStatus::Granted;
      case CBManagerAuthorizationDenied:
        return PermissionStatus::PermanentlyDenied;
      case CBManagerAuthorizationRestricted:
        return PermissionStatus::Restricted;
    }
  }
  return PermissionStatus::Granted;
}
#endif

#if NATIVEAPI_APPLE_PERMISSION_CONTACTS
PermissionStatus MapCNStatus(CNAuthorizationStatus status) {
  switch (status) {
    case CNAuthorizationStatusNotDetermined:
      return PermissionStatus::NotDetermined;
    case CNAuthorizationStatusAuthorized:
      return PermissionStatus::Granted;
#if defined(__IPHONE_18_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= 180000
    case CNAuthorizationStatusLimited:
      return PermissionStatus::Limited;
#endif
    case CNAuthorizationStatusDenied:
      return PermissionStatus::PermanentlyDenied;
    case CNAuthorizationStatusRestricted:
      return PermissionStatus::Restricted;
  }
  return PermissionStatus::NotDetermined;
}
#endif

#if NATIVEAPI_APPLE_PERMISSION_CALENDAR || NATIVEAPI_APPLE_PERMISSION_REMINDERS
PermissionStatus MapEKStatus(EKAuthorizationStatus status) {
  switch (status) {
    case EKAuthorizationStatusNotDetermined:
      return PermissionStatus::NotDetermined;
#if defined(__IPHONE_17_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= 170000
    case EKAuthorizationStatusFullAccess:
      return PermissionStatus::Granted;
    case EKAuthorizationStatusWriteOnly:
      return PermissionStatus::Limited;
#else
    case EKAuthorizationStatusAuthorized:
      return PermissionStatus::Granted;
#endif
    case EKAuthorizationStatusDenied:
      return PermissionStatus::PermanentlyDenied;
    case EKAuthorizationStatusRestricted:
      return PermissionStatus::Restricted;
  }
  return PermissionStatus::NotDetermined;
}
#endif

#if NATIVEAPI_APPLE_PERMISSION_SENSORS
PermissionStatus MapCMStatus(CMAuthorizationStatus status) {
  switch (status) {
    case CMAuthorizationStatusNotDetermined:
      return PermissionStatus::NotDetermined;
    case CMAuthorizationStatusAuthorized:
      return PermissionStatus::Granted;
    case CMAuthorizationStatusDenied:
      return PermissionStatus::PermanentlyDenied;
    case CMAuthorizationStatusRestricted:
      return PermissionStatus::Restricted;
  }
  return PermissionStatus::NotDetermined;
}
#endif

PermissionStatus MapUNStatus(UNAuthorizationStatus status) {
  switch (status) {
    case UNAuthorizationStatusNotDetermined:
      return PermissionStatus::NotDetermined;
    case UNAuthorizationStatusAuthorized:
      return PermissionStatus::Granted;
    case UNAuthorizationStatusProvisional:
      return PermissionStatus::Limited;
#if defined(__IPHONE_14_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= 140000
    case UNAuthorizationStatusEphemeral:
      return PermissionStatus::Limited;
#endif
    case UNAuthorizationStatusDenied:
      return PermissionStatus::PermanentlyDenied;
  }
  return PermissionStatus::NotDetermined;
}

#if NATIVEAPI_APPLE_PERMISSION_LOCATION || NATIVEAPI_APPLE_PERMISSION_BLUETOOTH
NSMutableSet* ActiveRequesters() {
  static NSMutableSet* set = nil;
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    set = [[NSMutableSet alloc] init];
  });
  return set;
}
#endif

}  // namespace

#if NATIVEAPI_APPLE_PERMISSION_LOCATION
@interface NativeApiIosLocationRequester : NSObject <CLLocationManagerDelegate> {
 @public
  Permission permission;
  OncePermissionCallback<PermissionResult> callback;
  CLAuthorizationStatus initialStatus;
  std::shared_ptr<NativeApiIosLocationRequester*> selfBox;
}
@property(nonatomic, retain) CLLocationManager* manager;
@property(nonatomic, retain) id activeObserver;
@property(nonatomic, assign) BOOL finished;
- (void)start;
@end

@implementation NativeApiIosLocationRequester
- (void)dealloc {
  if (selfBox) {
    *selfBox = nil;
  }
  if (_activeObserver) {
    [[NSNotificationCenter defaultCenter] removeObserver:_activeObserver];
#if !__has_feature(objc_arc)
    [_activeObserver release];
#endif
    _activeObserver = nil;
  }
  _manager.delegate = nil;
#if !__has_feature(objc_arc)
  [_manager release];
  [super dealloc];
#endif
}

- (void)finishWithStatus:(CLAuthorizationStatus)status {
  if (self.finished) {
    return;
  }
  self.finished = YES;
  if (selfBox) {
    *selfBox = nil;
  }
  if (self.activeObserver) {
    [[NSNotificationCenter defaultCenter] removeObserver:self.activeObserver];
    self.activeObserver = nil;
  }
  self.manager.delegate = nil;
  PermissionResult res;
  res.permission = permission;
  res.status = MapCLStatus(status, permission);
  callback.Complete(std::move(res));
  [ActiveRequesters() removeObject:self];
}

- (void)handleStatusChange:(CLAuthorizationStatus)status {
  if (self.finished) {
    return;
  }
  if (status == kCLAuthorizationStatusNotDetermined) {
    return;
  }
  if (permission == Permission::LocationAlways &&
      initialStatus == kCLAuthorizationStatusAuthorizedWhenInUse &&
      status == kCLAuthorizationStatusAuthorizedWhenInUse) {
    return;
  }
  [self finishWithStatus:status];
}

- (void)start {
  [ActiveRequesters() addObject:self];
  selfBox = std::make_shared<NativeApiIosLocationRequester*>(self);
  CLLocationManager* mgr = [[CLLocationManager alloc] init];
  self.manager = mgr;
  ObjcRelease(mgr);
  self.manager.delegate = self;
  initialStatus = CurrentLocationAuthStatus(self.manager);

  if (permission == Permission::LocationAlways) {
    [[NSUserDefaults standardUserDefaults] setBool:YES
                                            forKey:kLocationAlwaysRequestedDefaultsKey];
    [self.manager requestAlwaysAuthorization];
    // On iOS 13+, upgrading from WhenInUse to Always may not trigger a delegate
    // callback if the user already declined previously; settle cleanly if no
    // status transition occurs after returning to active state or timeout.
    // Both blocks run on the main queue and read through `box`, which is zeroed
    // in `finishWithStatus:` and `-dealloc` before `self` can be freed (ARC & MRC safe).
    if (initialStatus == kCLAuthorizationStatusAuthorizedWhenInUse) {
      std::shared_ptr<NativeApiIosLocationRequester*> box = selfBox;
      self.activeObserver = [[NSNotificationCenter defaultCenter]
          addObserverForName:UIApplicationDidBecomeActiveNotification
                      object:nil
                       queue:[NSOperationQueue mainQueue]
                  usingBlock:^(NSNotification* /*note*/) {
                    NativeApiIosLocationRequester* strongSelf = box ? *box : nil;
                    if (strongSelf && !strongSelf.finished) {
                      [strongSelf finishWithStatus:CurrentLocationAuthStatus(strongSelf.manager)];
                    }
                  }];
      dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.5 * NSEC_PER_SEC)),
                     dispatch_get_main_queue(), ^{
                       NativeApiIosLocationRequester* strongSelf = box ? *box : nil;
                       if (strongSelf && !strongSelf.finished &&
                           [UIApplication sharedApplication].applicationState ==
                               UIApplicationStateActive) {
                         [strongSelf
                             finishWithStatus:CurrentLocationAuthStatus(strongSelf.manager)];
                       }
                     });
    }
  } else {
    [self.manager requestWhenInUseAuthorization];
  }
}

- (void)locationManagerDidChangeAuthorization:(CLLocationManager*)manager {
  [self handleStatusChange:CurrentLocationAuthStatus(manager)];
}

- (void)locationManager:(CLLocationManager*)manager
    didChangeAuthorizationStatus:(CLAuthorizationStatus)status {
  [self handleStatusChange:status];
}
@end
#endif

#if NATIVEAPI_APPLE_PERMISSION_BLUETOOTH
@interface NativeApiIosBluetoothRequester : NSObject <CBCentralManagerDelegate> {
 @public
  OncePermissionCallback<PermissionResult> callback;
}
@property(nonatomic, retain) CBCentralManager* central;
@property(nonatomic, assign) BOOL finished;
- (void)start;
@end

@implementation NativeApiIosBluetoothRequester
#if !__has_feature(objc_arc)
- (void)dealloc {
  _central.delegate = nil;
  [_central release];
  [super dealloc];
}
#endif

- (void)finish {
  if (self.finished) {
    return;
  }
  self.finished = YES;
  self.central.delegate = nil;
  PermissionResult res;
  res.permission = Permission::Bluetooth;
  res.status = MapCBAuthorization();
  callback.Complete(std::move(res));
  [ActiveRequesters() removeObject:self];
}

- (void)start {
  [ActiveRequesters() addObject:self];
  NSDictionary* opts = @{CBCentralManagerOptionShowPowerAlertKey : @NO};
  CBCentralManager* mgr = [[CBCentralManager alloc] initWithDelegate:self
                                                               queue:dispatch_get_main_queue()
                                                             options:opts];
  self.central = mgr;
  ObjcRelease(mgr);
}

- (void)centralManagerDidUpdateState:(CBCentralManager*)central {
  (void)central;
  if (self.finished) {
    return;
  }
  if (MapCBAuthorization() != PermissionStatus::NotDetermined ||
      central.state != CBManagerStateUnknown) {
    [self finish];
  }
}
@end
#endif

namespace nativeapi {

class PermissionManager::Impl {
 public:
  PermissionStatus QueryStatus(Permission permission) const {
    if (!PermissionManager::IsPermissionSupported(permission)) {
      return PermissionStatus::NotDetermined;
    }
    std::string missing;
    if (!ValidateInfoPlistForPermission(permission, missing)) {
      return PermissionStatus::Restricted;
    }
    @autoreleasepool {
      switch (permission) {
#if NATIVEAPI_APPLE_PERMISSION_CAMERA
        case Permission::Camera:
          return MapAVStatus([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo]);
#endif
#if NATIVEAPI_APPLE_PERMISSION_MICROPHONE
        case Permission::Microphone:
          return MapAVStatus([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio]);
#endif
#if NATIVEAPI_APPLE_PERMISSION_PHOTOS
        case Permission::PhotosRead:
          if (@available(iOS 14.0, *)) {
            return MapPHStatus(
                [PHPhotoLibrary authorizationStatusForAccessLevel:PHAccessLevelReadWrite]);
          }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
          return MapPHStatus([PHPhotoLibrary authorizationStatus]);
#pragma clang diagnostic pop
        case Permission::PhotosAdd:
          if (@available(iOS 14.0, *)) {
            return MapPHStatus(
                [PHPhotoLibrary authorizationStatusForAccessLevel:PHAccessLevelAddOnly]);
          }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
          return MapPHStatus([PHPhotoLibrary authorizationStatus]);
#pragma clang diagnostic pop
#endif
#if NATIVEAPI_APPLE_PERMISSION_LOCATION
        case Permission::LocationWhenInUse:
        case Permission::LocationAlways:
        case Permission::LocationCoarse:
          return MapCLStatus(CurrentLocationAuthStatus(nil), permission);
#endif
        case Permission::Notifications: {
          auto status = std::make_shared<std::atomic<int>>(
              static_cast<int>(PermissionStatus::NotDetermined));
          dispatch_semaphore_t sem = dispatch_semaphore_create(0);
#if !__has_feature(objc_arc)
          auto sem_guard = std::shared_ptr<void>(sem, [](void* p) {
            if (p) {
              dispatch_release(static_cast<dispatch_semaphore_t>(p));
            }
          });
#endif
          [[UNUserNotificationCenter currentNotificationCenter]
              getNotificationSettingsWithCompletionHandler:^(UNNotificationSettings* settings) {
                if (settings) {
                  status->store(static_cast<int>(MapUNStatus(settings.authorizationStatus)),
                                std::memory_order_release);
                }
                dispatch_semaphore_signal(sem);
#if !__has_feature(objc_arc)
                (void)sem_guard;
#endif
              }];
          dispatch_semaphore_wait(
              sem, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(500 * NSEC_PER_MSEC)));
          return static_cast<PermissionStatus>(status->load(std::memory_order_acquire));
        }
#if NATIVEAPI_APPLE_PERMISSION_BLUETOOTH
        case Permission::Bluetooth:
          return MapCBAuthorization();
#endif
#if NATIVEAPI_APPLE_PERMISSION_CONTACTS
        case Permission::Contacts:
          return MapCNStatus([CNContactStore authorizationStatusForEntityType:CNEntityTypeContacts]);
#endif
#if NATIVEAPI_APPLE_PERMISSION_CALENDAR
        case Permission::Calendar:
          return MapEKStatus([EKEventStore authorizationStatusForEntityType:EKEntityTypeEvent]);
#endif
#if NATIVEAPI_APPLE_PERMISSION_REMINDERS
        case Permission::Reminders:
          return MapEKStatus([EKEventStore authorizationStatusForEntityType:EKEntityTypeReminder]);
#endif
#if NATIVEAPI_APPLE_PERMISSION_SENSORS
        case Permission::Sensors:
          return MapCMStatus([CMMotionActivityManager authorizationStatus]);
#endif
        default:
          return PermissionStatus::NotDetermined;
      }
    }
  }

  void RequestSingle(Permission permission,
                     std::function<void(const PermissionResult&)> callback) {
    OncePermissionCallback<PermissionResult> once(std::move(callback));

    if (!PermissionManager::IsPermissionSupported(permission)) {
      once.Complete(
          PermissionResult{permission, PermissionStatus::Restricted,
                           "Permission is not supported on iOS or disabled at compile time"});
      return;
    }

    std::string missing_plist;
    if (!ValidateInfoPlistForPermission(permission, missing_plist)) {
      once.Complete(PermissionResult{permission, PermissionStatus::Restricted, missing_plist});
      return;
    }

    const PermissionStatus current = QueryStatus(permission);
    if (current != PermissionStatus::NotDetermined) {
      once.Complete(PermissionResult{permission, current, {}});
      return;
    }

    @autoreleasepool {
      switch (permission) {
#if NATIVEAPI_APPLE_PERMISSION_CAMERA
        case Permission::Camera: {
          [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo
                                   completionHandler:^(BOOL /*granted*/) {
                                     once.Complete(
                                         PermissionResult{permission, QueryStatus(permission), {}});
                                   }];
          return;
        }
#endif
#if NATIVEAPI_APPLE_PERMISSION_MICROPHONE
        case Permission::Microphone: {
          [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
                                   completionHandler:^(BOOL /*granted*/) {
                                     once.Complete(
                                         PermissionResult{permission, QueryStatus(permission), {}});
                                   }];
          return;
        }
#endif
#if NATIVEAPI_APPLE_PERMISSION_PHOTOS
        case Permission::PhotosRead:
        case Permission::PhotosAdd: {
          if (@available(iOS 14.0, *)) {
            PHAccessLevel level = (permission == Permission::PhotosAdd) ? PHAccessLevelAddOnly
                                                                        : PHAccessLevelReadWrite;
            [PHPhotoLibrary
                requestAuthorizationForAccessLevel:level
                                           handler:^(PHAuthorizationStatus status) {
                                             once.Complete(
                                                 PermissionResult{permission, MapPHStatus(status), {}});
                                           }];
          } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            [PHPhotoLibrary requestAuthorization:^(PHAuthorizationStatus status) {
              once.Complete(PermissionResult{permission, MapPHStatus(status), {}});
            }];
#pragma clang diagnostic pop
          }
          return;
        }
#endif
#if NATIVEAPI_APPLE_PERMISSION_LOCATION
        case Permission::LocationWhenInUse:
        case Permission::LocationAlways:
        case Permission::LocationCoarse: {
          dispatch_async(dispatch_get_main_queue(), ^{
            NativeApiIosLocationRequester* requester =
                [[NativeApiIosLocationRequester alloc] init];
            requester->permission = permission;
            requester->callback = once;
            [requester start];
            ObjcRelease(requester);
          });
          return;
        }
#endif
        case Permission::Notifications: {
          UNAuthorizationOptions options =
              UNAuthorizationOptionAlert | UNAuthorizationOptionSound | UNAuthorizationOptionBadge;
          [[UNUserNotificationCenter currentNotificationCenter]
              requestAuthorizationWithOptions:options
                            completionHandler:^(BOOL granted, NSError* error) {
                              PermissionResult res;
                              res.permission = permission;
                              res.status = granted ? PermissionStatus::Granted
                                                   : PermissionStatus::PermanentlyDenied;
                              if (error) {
                                res.error_message = NSStringToStd(error.localizedDescription);
                              }
                              once.Complete(std::move(res));
                            }];
          return;
        }
#if NATIVEAPI_APPLE_PERMISSION_BLUETOOTH
        case Permission::Bluetooth: {
          dispatch_async(dispatch_get_main_queue(), ^{
            NativeApiIosBluetoothRequester* requester =
                [[NativeApiIosBluetoothRequester alloc] init];
            requester->callback = once;
            [requester start];
            ObjcRelease(requester);
          });
          return;
        }
#endif
#if NATIVEAPI_APPLE_PERMISSION_CONTACTS
        case Permission::Contacts: {
          CNContactStore* store = [[CNContactStore alloc] init];
          [store requestAccessForEntityType:CNEntityTypeContacts
                          completionHandler:^(BOOL /*granted*/, NSError* error) {
                            (void)store;
                            PermissionResult res;
                            res.permission = permission;
                            res.status = QueryStatus(permission);
                            if (error) {
                              res.error_message = NSStringToStd(error.localizedDescription);
                            }
                            once.Complete(std::move(res));
                          }];
          ObjcRelease(store);
          return;
        }
#endif
#if NATIVEAPI_APPLE_PERMISSION_CALENDAR
        case Permission::Calendar: {
          EKEventStore* store = [[EKEventStore alloc] init];
          auto completion = ^(BOOL /*granted*/, NSError* error) {
            (void)store;
            PermissionResult res;
            res.permission = permission;
            res.status = QueryStatus(permission);
            if (error) {
              res.error_message = NSStringToStd(error.localizedDescription);
            }
            once.Complete(std::move(res));
          };
#if defined(__IPHONE_17_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= 170000
          if (@available(iOS 17.0, *)) {
            [store requestFullAccessToEventsWithCompletion:completion];
          } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            [store requestAccessToEntityType:EKEntityTypeEvent completion:completion];
#pragma clang diagnostic pop
          }
#else
          [store requestAccessToEntityType:EKEntityTypeEvent completion:completion];
#endif
          ObjcRelease(store);
          return;
        }
#endif
#if NATIVEAPI_APPLE_PERMISSION_REMINDERS
        case Permission::Reminders: {
          EKEventStore* store = [[EKEventStore alloc] init];
          auto completion = ^(BOOL /*granted*/, NSError* error) {
            (void)store;
            PermissionResult res;
            res.permission = permission;
            res.status = QueryStatus(permission);
            if (error) {
              res.error_message = NSStringToStd(error.localizedDescription);
            }
            once.Complete(std::move(res));
          };
#if defined(__IPHONE_17_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= 170000
          if (@available(iOS 17.0, *)) {
            [store requestFullAccessToRemindersWithCompletion:completion];
          } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            [store requestAccessToEntityType:EKEntityTypeReminder completion:completion];
#pragma clang diagnostic pop
          }
#else
          [store requestAccessToEntityType:EKEntityTypeReminder completion:completion];
#endif
          ObjcRelease(store);
          return;
        }
#endif
#if NATIVEAPI_APPLE_PERMISSION_SENSORS
        case Permission::Sensors: {
          if (![CMMotionActivityManager isActivityAvailable]) {
            once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                           "Motion activity hardware is unavailable"});
            return;
          }
          CMMotionActivityManager* manager = [[CMMotionActivityManager alloc] init];
          NSDate* now = [NSDate date];
          [manager queryActivityStartingFromDate:now
                                          toDate:now
                                         toQueue:[NSOperationQueue mainQueue]
                                     withHandler:^(NSArray<CMMotionActivity*>* /*activities*/,
                                                   NSError* error) {
                                       (void)manager;
                                       PermissionResult res;
                                       res.permission = permission;
                                       res.status = QueryStatus(permission);
                                       if (error && res.status != PermissionStatus::Granted) {
                                         res.error_message =
                                             NSStringToStd(error.localizedDescription);
                                       }
                                       once.Complete(std::move(res));
                                     }];
          ObjcRelease(manager);
          return;
        }
#endif
        default:
          once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                         "Permission is not supported on iOS"});
          return;
      }
    }
  }
};

PermissionManager::PermissionManager() : pimpl_(std::make_unique<Impl>()) {}

PermissionManager::~PermissionManager() = default;

PermissionManager& PermissionManager::GetInstance() {
  static PermissionManager instance;
  return instance;
}

bool PermissionManager::IsSupported() {
  return true;
}

bool PermissionManager::IsPermissionSupported(Permission permission) {
  switch (permission) {
    case Permission::Camera:
      return NATIVEAPI_APPLE_PERMISSION_CAMERA != 0;
    case Permission::Microphone:
      return NATIVEAPI_APPLE_PERMISSION_MICROPHONE != 0;
    case Permission::PhotosRead:
    case Permission::PhotosAdd:
      return NATIVEAPI_APPLE_PERMISSION_PHOTOS != 0;
    case Permission::LocationWhenInUse:
    case Permission::LocationAlways:
    case Permission::LocationCoarse:
      return NATIVEAPI_APPLE_PERMISSION_LOCATION != 0;
    case Permission::Notifications:
      return true;
    case Permission::Bluetooth:
      return NATIVEAPI_APPLE_PERMISSION_BLUETOOTH != 0;
    case Permission::Contacts:
      return NATIVEAPI_APPLE_PERMISSION_CONTACTS != 0;
    case Permission::Calendar:
      return NATIVEAPI_APPLE_PERMISSION_CALENDAR != 0;
    case Permission::Reminders:
      return NATIVEAPI_APPLE_PERMISSION_REMINDERS != 0;
    case Permission::Sensors:
      return NATIVEAPI_APPLE_PERMISSION_SENSORS != 0;
    case Permission::AudioMediaRead:
    case Permission::PasteboardRead:
    case Permission::Unknown:
      return false;
  }
  return false;
}

PermissionStatus PermissionManager::GetStatus(Permission permission) const {
  return pimpl_->QueryStatus(permission);
}

bool PermissionManager::IsRationaleRecommended(Permission /*permission*/) const {
  return false;
}

void PermissionManager::Request(Permission permission,
                                std::function<void(const PermissionResult&)> callback) {
  pimpl_->RequestSingle(permission, std::move(callback));
}

void PermissionManager::RequestMultiple(
    const std::vector<PermissionRequestItem>& items,
    std::function<void(std::shared_ptr<PermissionBatchResult>)> callback) {
  OncePermissionCallback<std::shared_ptr<PermissionBatchResult>> once(std::move(callback));
  if (items.empty()) {
    once.Complete(detail::PermissionBatchAccess::Create({}, {}, {}));
    return;
  }

  struct BatchState {
    std::vector<PermissionRequestItem> items;
    std::vector<Permission> unique_order;
    std::unordered_map<int, PermissionStatus> resolved;
    std::string first_error;
    OncePermissionCallback<std::shared_ptr<PermissionBatchResult>> done;
  };

  auto state = std::make_shared<BatchState>(BatchState{items, {}, {}, {}, once});
  for (const auto& item : items) {
    const int key = static_cast<int>(item.permission);
    if (state->resolved.find(key) == state->resolved.end()) {
      state->resolved[key] = PermissionStatus::NotDetermined;
      state->unique_order.push_back(item.permission);
    }
  }

  auto step = std::make_shared<std::function<void(size_t)>>();
  *step = [this, state, step](size_t index) {
    if (index >= state->unique_order.size()) {
      auto batch = detail::BuildBatchResultFromItems(
          state->items,
          [state](Permission p) {
            auto it = state->resolved.find(static_cast<int>(p));
            return it != state->resolved.end() ? it->second : PermissionStatus::NotDetermined;
          },
          state->first_error);
      state->done.Complete(std::move(batch));
      *step = nullptr;
      return;
    }

    Permission current_perm = state->unique_order[index];
    Request(current_perm, [state, step, index](const PermissionResult& res) {
      state->resolved[static_cast<int>(res.permission)] = res.status;
      if (state->first_error.empty() && !res.error_message.empty()) {
        state->first_error = res.error_message;
      }
      (*step)(index + 1);
    });
  };
  (*step)(0);
}

void PermissionManager::OpenAppSettingsAsync(std::function<void(bool)> callback) {
  OncePermissionCallback<bool> once(std::move(callback));
  dispatch_async(dispatch_get_main_queue(), ^{
    @autoreleasepool {
      NSURL* url = [NSURL URLWithString:UIApplicationOpenSettingsURLString];
      UIApplication* app = [UIApplication sharedApplication];
      if (!url || !app || ![app canOpenURL:url]) {
        once.Complete(false);
        return;
      }
      [app openURL:url
          options:@{}
          completionHandler:^(BOOL success) {
            once.Complete(success == YES);
          }];
    }
  });
}

}  // namespace nativeapi
