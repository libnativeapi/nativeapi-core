#import <Foundation/Foundation.h>
#import <UserNotifications/UserNotifications.h>

#include <algorithm>
#include <memory>
#include <unordered_map>
#include <utility>

#include "../../foundation/dispatcher.h"
#include "../../notification_manager.h"
#include "../notification_utils.h"

asm(".linker_option \"-framework\", \"UserNotifications\"");

using namespace nativeapi;

namespace {
NSString* const prefix = @"nativeapi.local.";
NSString* Text(const std::string& value) {
  return [NSString stringWithUTF8String:value.c_str()];
}
NSString* Tag(UNNotificationRequest* request) {
  return request.content.userInfo[@"nativeapi.tag"];
}
std::string Payload(UNNotificationRequest* request) {
  id value = request.content.userInfo[@"nativeapi.payload"];
  if ([value isKindOfClass:[NSString class]]) {
    const char* utf8 = [static_cast<NSString*>(value) UTF8String];
    if (utf8)
      return std::string(utf8);
  }
  return {};
}
NotificationPermissionStatus MapAuthorizationStatus(UNAuthorizationStatus status) {
  switch (status) {
    case UNAuthorizationStatusNotDetermined:
      return NotificationPermissionStatus::NotDetermined;
    case UNAuthorizationStatusDenied:
      return NotificationPermissionStatus::Denied;
    case UNAuthorizationStatusAuthorized:
      return NotificationPermissionStatus::Granted;
    case UNAuthorizationStatusProvisional:
      return NotificationPermissionStatus::Provisional;
    default:
      return NotificationPermissionStatus::NotDetermined;
  }
}
void DispatchPermissionCallback(std::function<void(const NotificationPermissionResult&)> callback,
                                NotificationPermissionStatus status) {
  if (!callback)
    return;
  NotificationPermissionResult result{status};
  if (!RunOnMainThread([callback, result] { callback(result); }))
    callback(result);
}
}  // namespace

// The center holds a weak delegate. Forward other clients' requests and restore
// their delegate on shutdown. All changes to pending requests run on main.
@interface NativeApiNotificationDelegate : NSObject <UNUserNotificationCenterDelegate> {
 @public
  std::function<void(std::unique_ptr<NotificationEvent>)> deliver;
  std::unordered_map<std::string, std::function<void(bool)>> pending_callbacks;
}
@property(strong) NSHashTable* previous;
@property(strong) NSMutableDictionary<NSString*, UNNotificationRequest*>* requests;
@property(strong) NSMutableDictionary<NSString*, UNNotificationCategory*>* categories;
- (void)cancelPendingCallbackForTag:(const std::string&)tag;
- (void)cancelAllPendingCallbacks;
@end

@implementation NativeApiNotificationDelegate
#if !__has_feature(objc_arc)
- (void)dealloc {
  [_previous release];
  [_requests release];
  [_categories release];
  [super dealloc];
}
#endif

- (void)finishCallbackForTag:(const std::string&)tag success:(BOOL)success {
  auto it = self->pending_callbacks.find(tag);
  if (it == self->pending_callbacks.end())
    return;
  auto callback = std::move(it->second);
  self->pending_callbacks.erase(it);
  if (callback)
    callback(success ? true : false);
}

- (void)cancelPendingCallbackForTag:(const std::string&)tag {
  [self finishCallbackForTag:tag success:NO];
}

- (void)cancelAllPendingCallbacks {
  auto callbacks = std::move(self->pending_callbacks);
  self->pending_callbacks.clear();
  for (auto& entry : callbacks) {
    if (entry.second)
      entry.second(false);
  }
}

- (void)userNotificationCenter:(UNUserNotificationCenter*)center
       willPresentNotification:(UNNotification*)notification
         withCompletionHandler:(void (^)(UNNotificationPresentationOptions))completion {
  if (!Tag(notification.request)) {
    id previous = self.previous.anyObject;
    if ([previous respondsToSelector:_cmd])
      [previous userNotificationCenter:center
               willPresentNotification:notification
                 withCompletionHandler:completion];
    else
      completion(0);
    return;
  }
  UNNotificationPresentationOptions options = notification.request.content.sound
                                                  ? UNNotificationPresentationOptionSound
                                                  : UNNotificationPresentationOptionNone;
  if (notification.request.content.badge)
    options |= UNNotificationPresentationOptionBadge;
  if (@available(macOS 11.0, *))
    options |= UNNotificationPresentationOptionBanner | UNNotificationPresentationOptionList;
  else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    options |= UNNotificationPresentationOptionAlert;
#pragma clang diagnostic pop
  }
  completion(options);
}

- (void)userNotificationCenter:(UNUserNotificationCenter*)center
    didReceiveNotificationResponse:(UNNotificationResponse*)response
             withCompletionHandler:(void (^)(void))completion {
  UNNotificationRequest* request = response.notification.request;
  NSString* tag = Tag(request);
  if (!tag) {
    id previous = self.previous.anyObject;
    if ([previous respondsToSelector:_cmd])
      [previous userNotificationCenter:center
          didReceiveNotificationResponse:response
                   withCompletionHandler:completion];
    else
      completion();
    return;
  }
  dispatch_async(dispatch_get_main_queue(), ^{
    if (self.requests) {
      UNNotificationRequest* tracked = self.requests[tag];
      if (!tracked || [tracked.content.userInfo isEqual:request.content.userInfo]) {
        if (tracked) {
          [self.requests removeObjectForKey:tag];
          [self.categories removeObjectForKey:tag];
        }
        NSString* action = response.actionIdentifier;
        std::string tag_str = tag.UTF8String ? std::string(tag.UTF8String) : std::string();
        if ([action isEqual:UNNotificationDismissActionIdentifier]) {
          self->deliver(std::make_unique<NotificationClosedEvent>(
              tag_str, NotificationCloseReason::UserCanceled));
        } else {
          int index = [action isEqual:UNNotificationDefaultActionIdentifier] ? -1 : action.intValue;
          self->deliver(detail::MakeActivatedEvent(tag_str, index, Payload(request)));
        }
      }
    }
    completion();
  });
}

- (void)fail:(UNNotificationRequest*)request message:(NSString*)message {
  NSString* tag = Tag(request);
  if (self.requests[tag] != request)
    return;
  std::string tag_str = tag.UTF8String ? std::string(tag.UTF8String) : std::string();
  std::string msg_str = message.UTF8String ? std::string(message.UTF8String) : "Notification failed";
  [self.requests removeObjectForKey:tag];
  [self.categories removeObjectForKey:tag];
  self->deliver(std::make_unique<NotificationFailedEvent>(tag_str, msg_str));
  [self finishCallbackForTag:tag_str success:NO];
}

- (void)post:(UNNotificationRequest*)request preserving:(NSSet<UNNotificationCategory*>*)current {
  NSString* tag = Tag(request);
  // Removal or replacement while waiting for permission cancels submission.
  if (self.requests[tag] != request)
    return;
  std::string tag_str = tag.UTF8String ? std::string(tag.UTF8String) : std::string();
  NSMutableSet* merged = [NSMutableSet setWithArray:self.categories.allValues];
  for (UNNotificationCategory* existing in current) {
    if (![existing.identifier hasPrefix:prefix])
      [merged addObject:existing];
  }
  auto* center = UNUserNotificationCenter.currentNotificationCenter;
  [center setNotificationCategories:merged];
  [center addNotificationRequest:request
           withCompletionHandler:^(NSError* error) {
             dispatch_async(dispatch_get_main_queue(), ^{
               if (error) {
                 [self fail:request message:error.localizedDescription];
               } else if (self.requests[tag] == request) {
                 self->deliver(std::make_unique<NotificationShownEvent>(tag_str));
                 [self finishCallbackForTag:tag_str success:YES];
               }
             });
           }];
}

- (void)submit:(UNNotificationRequest*)request
      category:(UNNotificationCategory*)category
      callback:(std::function<void(bool)>)callback {
  NSString* tag = Tag(request);
  std::string tag_str = tag.UTF8String ? std::string(tag.UTF8String) : std::string();
  [self cancelPendingCallbackForTag:tag_str];
  self.requests[tag] = request;
  self.categories[tag] = category;
  if (callback)
    self->pending_callbacks[tag_str] = std::move(callback);
  auto* center = UNUserNotificationCenter.currentNotificationCenter;
  auto options = UNAuthorizationOptionAlert | UNAuthorizationOptionSound;
  if (request.content.badge)
    options |= UNAuthorizationOptionBadge;
  [center requestAuthorizationWithOptions:options
                        completionHandler:^(BOOL granted, NSError* failure) {
                          if (!granted) {
                            dispatch_async(dispatch_get_main_queue(), ^{
                              [self fail:request
                                  message:failure.localizedDescription
                                              ?: @"Notification permission denied"];
                            });
                            return;
                          }
                          [center getNotificationCategoriesWithCompletionHandler:^(
                                      NSSet<UNNotificationCategory*>* current) {
                            dispatch_async(dispatch_get_main_queue(), ^{
                              [self post:request preserving:current];
                            });
                          }];
                        }];
}
@end

namespace nativeapi {
class NotificationManager::Impl {
 public:
  NativeApiNotificationDelegate* delegate = nil;
  std::string error;

  bool BuildAndSubmit(const NotificationRequest& request, std::function<void(bool)> callback) {
    if (!delegate || !NSThread.isMainThread) {
      error = "Initialize on main and supply a nonempty tag and up to four actions";
      return false;
    }
    if (!detail::ValidateNotificationRequest(request, 4, error))
      return false;
    NSString* tag_ns = Text(request.tag);
    if (!tag_ns) {
      error = "Notification tag must be valid UTF-8";
      return false;
    }
    NSMutableArray* buttons = [NSMutableArray array];
    for (size_t i = 0; i < request.actions.size(); ++i) {
      NSString* label = Text(request.actions[i]);
      if (!label.length) {
        error = "Notification actions require labels";
        return false;
      }
      [buttons addObject:[UNNotificationAction
                             actionWithIdentifier:Text(std::to_string(i))
                                            title:label
                                          options:UNNotificationActionOptionForeground]];
    }
    NSString* key = [prefix stringByAppendingString:tag_ns];
    auto* category = [UNNotificationCategory
        categoryWithIdentifier:key
                       actions:buttons
             intentIdentifiers:@[]
                       options:UNNotificationCategoryOptionCustomDismissAction];
    auto* content = [[UNMutableNotificationContent alloc] init];
    content.title = Text(request.title) ?: @"";
    content.subtitle = Text(request.subtitle) ?: @"";
    content.body = Text(request.body) ?: @"";
    if (!request.is_silent)
      content.sound = UNNotificationSound.defaultSound;
    if (request.badge_number >= 0)
      content.badge = @(request.badge_number);
    if (!request.channel_id.empty()) {
      NSString* channel_ns = Text(request.channel_id);
      if (channel_ns)
        content.threadIdentifier = channel_ns;
    }
    content.categoryIdentifier = key;
    NSString* payload_ns = Text(request.payload) ?: @"";
    content.userInfo = @{
      @"nativeapi.tag" : tag_ns,
      @"nativeapi.payload" : payload_ns,
      @"nonce" : NSUUID.UUID.UUIDString,
    };
    UNNotificationTrigger* trigger = nil;
    if (request.delay_ms > 0) {
      const NSTimeInterval interval =
          std::max(0.001, static_cast<double>(request.delay_ms) / 1000.0);
      trigger = [UNTimeIntervalNotificationTrigger triggerWithTimeInterval:interval repeats:NO];
    }
    auto* un_request = [UNNotificationRequest requestWithIdentifier:key
                                                            content:content
                                                            trigger:trigger];
    [delegate submit:un_request category:category callback:std::move(callback)];
#if !__has_feature(objc_arc)
    [content release];
#endif
    error.clear();
    return true;
  }
};

NotificationManager::NotificationManager() : pimpl_(std::make_unique<Impl>()) {}
NotificationManager::~NotificationManager() {
  ShutdownEmitter();
  Shutdown();
}
NotificationManager& NotificationManager::GetInstance() {
  static NotificationManager instance;
  return instance;
}
bool NotificationManager::IsSupported() {
  // Calling currentNotificationCenter from an unbundled CLI can raise an exception.
  return NSBundle.mainBundle.bundleIdentifier.length > 0 &&
         [NSBundle.mainBundle.bundleURL.pathExtension isEqualToString:@"app"];
}
bool NotificationManager::InitializeForApp(const std::string&, NotificationShortcutPolicy) {
  return Initialize();
}
bool NotificationManager::Initialize() {
  if (!IsSupported() || !NSThread.isMainThread) {
    pimpl_->error = "Notifications require a macOS app bundle and the main thread";
    return false;
  }
  pimpl_->error.clear();
  if (pimpl_->delegate)
    return true;
  auto* center = UNUserNotificationCenter.currentNotificationCenter;
  auto* delegate = [[NativeApiNotificationDelegate alloc] init];
  delegate.previous = [NSHashTable weakObjectsHashTable];
  if (center.delegate)
    [delegate.previous addObject:center.delegate];
  delegate.requests = [NSMutableDictionary dictionary];
  delegate.categories = [NSMutableDictionary dictionary];
  delegate->deliver = CreateGuardedCallback(std::function<void(std::unique_ptr<NotificationEvent>)>(
      [this](auto event) { EmitAsync(std::move(event)); }));
  pimpl_->delegate = delegate;
  center.delegate = delegate;
  return true;
}
void NotificationManager::Shutdown() {
  auto* delegate = pimpl_->delegate;
  if (!delegate)
    return;
  [delegate cancelAllPendingCallbacks];
  auto* center = UNUserNotificationCenter.currentNotificationCenter;
  if (center.delegate == delegate)
    center.delegate = delegate.previous.anyObject;
  delegate.requests = nil;
  delegate.categories = nil;
#if !__has_feature(objc_arc)
  [delegate release];
#endif
  pimpl_->delegate = nil;
}
void NotificationManager::GetPermissionStatusAsync(
    std::function<void(const NotificationPermissionResult&)> callback) const {
  if (!callback)
    return;
  if (!IsSupported()) {
    DispatchPermissionCallback(std::move(callback), NotificationPermissionStatus::Unsupported);
    return;
  }
  auto shared_cb =
      std::make_shared<std::function<void(const NotificationPermissionResult&)>>(std::move(callback));
  auto* center = UNUserNotificationCenter.currentNotificationCenter;
  [center getNotificationSettingsWithCompletionHandler:^(UNNotificationSettings* settings) {
    const auto status = settings ? MapAuthorizationStatus(settings.authorizationStatus)
                                 : NotificationPermissionStatus::NotDetermined;
    dispatch_async(dispatch_get_main_queue(), ^{
      if (*shared_cb)
        (*shared_cb)(NotificationPermissionResult{status});
    });
  }];
}
void NotificationManager::RequestPermissionAsync(
    const NotificationPermissionOptions& options,
    std::function<void(const NotificationPermissionResult&)> callback) {
  if (!IsSupported()) {
    DispatchPermissionCallback(std::move(callback), NotificationPermissionStatus::Unsupported);
    return;
  }
  UNAuthorizationOptions native_options = 0;
  if (options.allow_alert)
    native_options |= UNAuthorizationOptionAlert;
  if (options.allow_sound)
    native_options |= UNAuthorizationOptionSound;
  if (options.allow_badge)
    native_options |= UNAuthorizationOptionBadge;
  if (options.allow_provisional)
    native_options |= UNAuthorizationOptionProvisional;

  auto shared_cb =
      std::make_shared<std::function<void(const NotificationPermissionResult&)>>(std::move(callback));
  auto* center = UNUserNotificationCenter.currentNotificationCenter;
  [center requestAuthorizationWithOptions:native_options
                        completionHandler:^(BOOL granted, NSError* /*failure*/) {
                          [center getNotificationSettingsWithCompletionHandler:^(
                                      UNNotificationSettings* settings) {
                            NotificationPermissionStatus status =
                                granted ? NotificationPermissionStatus::Granted
                                        : NotificationPermissionStatus::Denied;
                            if (settings &&
                                settings.authorizationStatus != UNAuthorizationStatusNotDetermined) {
                              status = MapAuthorizationStatus(settings.authorizationStatus);
                            } else if (granted && options.allow_provisional &&
                                       !options.allow_alert && !options.allow_sound &&
                                       !options.allow_badge) {
                              status = NotificationPermissionStatus::Provisional;
                            }
                            dispatch_async(dispatch_get_main_queue(), ^{
                              if (*shared_cb)
                                (*shared_cb)(NotificationPermissionResult{status});
                            });
                          }];
                        }];
}
bool NotificationManager::RegisterChannel(const NotificationChannel& channel) {
  if (!detail::ValidateNotificationChannel(channel, pimpl_->error))
    return false;
  pimpl_->error.clear();
  return true;
}
void NotificationManager::PostAsync(const NotificationRequest& request,
                                    std::function<void(bool)> callback) {
  auto deliver_result = [this, request, callback = std::move(callback)]() mutable {
    if (!pimpl_->BuildAndSubmit(request, callback)) {
      if (callback)
        callback(false);
    }
  };
  if (NSThread.isMainThread) {
    deliver_result();
  } else {
    auto work = std::make_shared<std::function<void()>>(std::move(deliver_result));
    dispatch_async(dispatch_get_main_queue(), ^{
      (*work)();
    });
  }
}
bool NotificationManager::Show(const std::string& title,
                               const std::string& message,
                               const std::string& tag,
                               const std::string& button) {
  return ShowLocal(tag, title, "", message, false, detail::NotificationButtons(button));
}
bool NotificationManager::ShowLocal(const std::string& tag,
                                    const std::string& title,
                                    const std::string& subtitle,
                                    const std::string& message,
                                    bool is_silent,
                                    const std::vector<std::string>& actions) {
  NotificationRequest request;
  request.tag = tag;
  request.title = title;
  request.subtitle = subtitle;
  request.body = message;
  request.is_silent = is_silent;
  request.actions = actions;
  return pimpl_->BuildAndSubmit(request, {});
}
bool NotificationManager::Remove(const std::string& tag) {
  if (!pimpl_->delegate || !NSThread.isMainThread || tag.empty() || !Text(tag)) {
    pimpl_->error = "Initialize on main and supply a tag";
    return false;
  }
  pimpl_->error.clear();
  auto* delegate = pimpl_->delegate;
  auto* center = UNUserNotificationCenter.currentNotificationCenter;
  NSString* tag_ns = Text(tag);
  NSArray* keys = @[ [prefix stringByAppendingString:tag_ns] ];
  [center removePendingNotificationRequestsWithIdentifiers:keys];
  [center removeDeliveredNotificationsWithIdentifiers:keys];
  [delegate cancelPendingCallbackForTag:tag];
  if (delegate.requests[tag_ns]) {
    [delegate.requests removeObjectForKey:tag_ns];
    [delegate.categories removeObjectForKey:tag_ns];
    EmitAsync<NotificationClosedEvent>(tag, NotificationCloseReason::Unknown);
  }
  return true;
}
bool NotificationManager::RemoveAll() {
  if (!pimpl_->delegate || !NSThread.isMainThread) {
    pimpl_->error = "Initialize on main first";
    return false;
  }
  pimpl_->error.clear();
  auto* delegate = pimpl_->delegate;
  auto* center = UNUserNotificationCenter.currentNotificationCenter;
  [center removeAllPendingNotificationRequests];
  [center removeAllDeliveredNotifications];
  [delegate cancelAllPendingCallbacks];
  NSArray<NSString*>* tags = delegate.requests.allKeys;
  [delegate.requests removeAllObjects];
  [delegate.categories removeAllObjects];
  for (NSString* tag_ns in tags) {
    if (tag_ns.UTF8String)
      EmitAsync<NotificationClosedEvent>(tag_ns.UTF8String, NotificationCloseReason::Unknown);
  }
  return true;
}
std::string NotificationManager::GetLastError() const {
  return pimpl_->error;
}
}  // namespace nativeapi
