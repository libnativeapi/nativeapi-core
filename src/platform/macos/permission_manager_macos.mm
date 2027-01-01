#import <Cocoa/Cocoa.h>
#import <Foundation/Foundation.h>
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

#include <dispatch/dispatch.h>

#include <memory>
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

#if !__has_feature(objc_arc)
template <typename T>
void ObjcRelease(T obj) {
  [obj release];
}
#else
template <typename T>
void ObjcRelease(T) {}
#endif

bool HasMacAppBundle() {
  NSBundle* bundle = [NSBundle mainBundle];
  return bundle.bundleIdentifier.length > 0 &&
         [bundle.bundleURL.pathExtension isEqualToString:@"app"];
}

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
      nativeapi::detail::RequiredAppleUsageDescriptionKeys(permission, /*is_ios=*/false);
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
                          "macOS TCC guard blocked request: " << missing_message);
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
#if defined(__MAC_11_0) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 110000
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
CLAuthorizationStatus CurrentMacLocationAuthStatus(CLLocationManager* manager) {
  if (@available(macOS 11.0, *)) {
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

PermissionStatus MapMacCLStatus(CLAuthorizationStatus status) {
  switch (status) {
    case kCLAuthorizationStatusNotDetermined:
      return PermissionStatus::NotDetermined;
    case kCLAuthorizationStatusRestricted:
      return PermissionStatus::Restricted;
    case kCLAuthorizationStatusDenied:
      return PermissionStatus::PermanentlyDenied;
    case kCLAuthorizationStatusAuthorizedAlways:
      return PermissionStatus::Granted;
    default:
      return PermissionStatus::NotDetermined;
  }
}
#endif

#if NATIVEAPI_APPLE_PERMISSION_BLUETOOTH
PermissionStatus MapMacCBAuthorization() {
  if (@available(macOS 10.15, *)) {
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
PermissionStatus MapMacCNStatus(CNAuthorizationStatus status) {
  switch (status) {
    case CNAuthorizationStatusNotDetermined:
      return PermissionStatus::NotDetermined;
    case CNAuthorizationStatusAuthorized:
      return PermissionStatus::Granted;
    case CNAuthorizationStatusDenied:
      return PermissionStatus::PermanentlyDenied;
    case CNAuthorizationStatusRestricted:
      return PermissionStatus::Restricted;
  }
  return PermissionStatus::NotDetermined;
}
#endif

#if NATIVEAPI_APPLE_PERMISSION_CALENDAR || NATIVEAPI_APPLE_PERMISSION_REMINDERS
PermissionStatus MapMacEKStatus(EKAuthorizationStatus status) {
  switch (status) {
    case EKAuthorizationStatusNotDetermined:
      return PermissionStatus::NotDetermined;
#if defined(__MAC_14_0) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 140000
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

PermissionStatus MapMacUNStatus(UNAuthorizationStatus status) {
  switch (status) {
    case UNAuthorizationStatusNotDetermined:
      return PermissionStatus::NotDetermined;
    case UNAuthorizationStatusAuthorized:
      return PermissionStatus::Granted;
    case UNAuthorizationStatusProvisional:
      return PermissionStatus::Limited;
    case UNAuthorizationStatusDenied:
      return PermissionStatus::PermanentlyDenied;
  }
  return PermissionStatus::NotDetermined;
}

#if NATIVEAPI_APPLE_PERMISSION_LOCATION || NATIVEAPI_APPLE_PERMISSION_BLUETOOTH
NSMutableSet* ActiveMacRequesters() {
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
@interface NativeApiMacLocationRequester : NSObject <CLLocationManagerDelegate> {
 @public
  Permission permission;
  OncePermissionCallback<PermissionResult> callback;
}
@property(nonatomic, retain) CLLocationManager* manager;
@property(nonatomic, assign) BOOL finished;
- (void)start;
@end

@implementation NativeApiMacLocationRequester
#if !__has_feature(objc_arc)
- (void)dealloc {
  _manager.delegate = nil;
  [_manager release];
  [super dealloc];
}
#endif

- (void)finishWithStatus:(CLAuthorizationStatus)status {
  if (self.finished) {
    return;
  }
  self.finished = YES;
  self.manager.delegate = nil;
  PermissionResult res;
  res.permission = permission;
  res.status = MapMacCLStatus(status);
  callback.Complete(std::move(res));
  [ActiveMacRequesters() removeObject:self];
}

- (void)start {
  [ActiveMacRequesters() addObject:self];
  CLLocationManager* mgr = [[CLLocationManager alloc] init];
  self.manager = mgr;
  ObjcRelease(mgr);
  self.manager.delegate = self;
  if (permission == Permission::LocationAlways) {
    [self.manager requestAlwaysAuthorization];
  } else {
    [self.manager requestWhenInUseAuthorization];
  }
}

- (void)locationManagerDidChangeAuthorization:(CLLocationManager*)manager {
  CLAuthorizationStatus status = CurrentMacLocationAuthStatus(manager);
  if (status != kCLAuthorizationStatusNotDetermined) {
    [self finishWithStatus:status];
  }
}

- (void)locationManager:(CLLocationManager*)manager
    didChangeAuthorizationStatus:(CLAuthorizationStatus)status {
  (void)manager;
  if (status != kCLAuthorizationStatusNotDetermined) {
    [self finishWithStatus:status];
  }
}
@end
#endif

#if NATIVEAPI_APPLE_PERMISSION_BLUETOOTH
@interface NativeApiMacBluetoothRequester : NSObject <CBCentralManagerDelegate> {
 @public
  OncePermissionCallback<PermissionResult> callback;
}
@property(nonatomic, retain) CBCentralManager* central;
@property(nonatomic, assign) BOOL finished;
- (void)start;
@end

@implementation NativeApiMacBluetoothRequester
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
  res.status = MapMacCBAuthorization();
  callback.Complete(std::move(res));
  [ActiveMacRequesters() removeObject:self];
}

- (void)start {
  [ActiveMacRequesters() addObject:self];
  NSDictionary* opts = @{CBCentralManagerOptionShowPowerAlertKey : @NO};
  CBCentralManager* mgr = [[CBCentralManager alloc] initWithDelegate:self
                                                               queue:dispatch_get_main_queue()
                                                             options:opts];
  self.central = mgr;
  ObjcRelease(mgr);
}

- (void)centralManagerDidUpdateState:(CBCentralManager*)central {
  if (self.finished) {
    return;
  }
  if (MapMacCBAuthorization() != PermissionStatus::NotDetermined ||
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
    if (permission == Permission::Notifications && !HasMacAppBundle()) {
      return PermissionStatus::Restricted;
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
          if (@available(macOS 11.0, *)) {
            return MapPHStatus(
                [PHPhotoLibrary authorizationStatusForAccessLevel:PHAccessLevelReadWrite]);
          }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
          return MapPHStatus([PHPhotoLibrary authorizationStatus]);
#pragma clang diagnostic pop
        case Permission::PhotosAdd:
          if (@available(macOS 11.0, *)) {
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
          return MapMacCLStatus(CurrentMacLocationAuthStatus(nil));
#endif
        case Permission::Notifications: {
          auto status = std::make_shared<std::atomic<int>>(
              static_cast<int>(PermissionStatus::NotDetermined));
          @try {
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
                    status->store(static_cast<int>(MapMacUNStatus(settings.authorizationStatus)),
                                  std::memory_order_release);
                  }
                  dispatch_semaphore_signal(sem);
#if !__has_feature(objc_arc)
                  (void)sem_guard;
#endif
                }];
            dispatch_semaphore_wait(
                sem, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(500 * NSEC_PER_MSEC)));
          } @catch (NSException* ex) {
            NATIVEAPI_LOG_ERROR("PermissionManager",
                                "UNUserNotificationCenter threw: " << NSStringToStd(ex.reason));
            return PermissionStatus::Restricted;
          }
          return static_cast<PermissionStatus>(status->load(std::memory_order_acquire));
        }
#if NATIVEAPI_APPLE_PERMISSION_BLUETOOTH
        case Permission::Bluetooth:
          return MapMacCBAuthorization();
#endif
#if NATIVEAPI_APPLE_PERMISSION_CONTACTS
        case Permission::Contacts:
          return MapMacCNStatus(
              [CNContactStore authorizationStatusForEntityType:CNEntityTypeContacts]);
#endif
#if NATIVEAPI_APPLE_PERMISSION_CALENDAR
        case Permission::Calendar:
          return MapMacEKStatus([EKEventStore authorizationStatusForEntityType:EKEntityTypeEvent]);
#endif
#if NATIVEAPI_APPLE_PERMISSION_REMINDERS
        case Permission::Reminders:
          return MapMacEKStatus(
              [EKEventStore authorizationStatusForEntityType:EKEntityTypeReminder]);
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
                           "Permission is not supported on macOS or disabled at compile time"});
      return;
    }

    if (permission == Permission::Notifications && !HasMacAppBundle()) {
      once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                     "Notifications permission requires a macOS .app bundle"});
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
          if (@available(macOS 11.0, *)) {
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
            NativeApiMacLocationRequester* requester =
                [[NativeApiMacLocationRequester alloc] init];
            requester->permission = permission;
            requester->callback = once;
            [requester start];
            ObjcRelease(requester);
          });
          return;
        }
#endif
        case Permission::Notifications: {
          @try {
            UNAuthorizationOptions options =
                UNAuthorizationOptionAlert | UNAuthorizationOptionSound |
                UNAuthorizationOptionBadge;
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
          } @catch (NSException* ex) {
            once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                           NSStringToStd(ex.reason)});
          }
          return;
        }
#if NATIVEAPI_APPLE_PERMISSION_BLUETOOTH
        case Permission::Bluetooth: {
          dispatch_async(dispatch_get_main_queue(), ^{
            NativeApiMacBluetoothRequester* requester =
                [[NativeApiMacBluetoothRequester alloc] init];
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
#if defined(__MAC_14_0) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 140000
          if (@available(macOS 14.0, *)) {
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
#if defined(__MAC_14_0) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 140000
          if (@available(macOS 14.0, *)) {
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
        default:
          once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                         "Permission is not supported on macOS"});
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
    case Permission::AudioMediaRead:
    case Permission::Sensors:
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
  detail::DeliverPermissionCallbackOnMainThread([once]() {
    @autoreleasepool {
      NSURL* url =
          [NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy"];
      BOOL opened = url && [[NSWorkspace sharedWorkspace] openURL:url];
      once.Complete(opened == YES);
    }
  });
}

}  // namespace nativeapi
