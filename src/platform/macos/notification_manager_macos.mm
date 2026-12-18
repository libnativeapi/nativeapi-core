#import <Foundation/Foundation.h>
#import <UserNotifications/UserNotifications.h>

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
}  // namespace

// The center holds a weak delegate. Forward other clients' requests and restore
// their delegate on shutdown. All changes to pending requests run on main.
@interface NativeApiNotificationDelegate : NSObject <UNUserNotificationCenterDelegate> {
 @public
  std::function<void(std::unique_ptr<NotificationEvent>)> deliver;
}
@property(strong) NSHashTable* previous;
@property(strong) NSMutableDictionary<NSString*, UNNotificationRequest*>* requests;
@property(strong) NSMutableDictionary<NSString*, UNNotificationCategory*>* categories;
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
    if (self.requests && [self.requests[tag].content.userInfo isEqual:request.content.userInfo]) {
      [self.requests removeObjectForKey:tag];
      [self.categories removeObjectForKey:tag];
      NSString* action = response.actionIdentifier;
      if ([action isEqual:UNNotificationDismissActionIdentifier]) {
        self->deliver(std::make_unique<NotificationClosedEvent>(
            tag.UTF8String, NotificationCloseReason::UserCanceled));
      } else {
        int index = [action isEqual:UNNotificationDefaultActionIdentifier] ? -1 : action.intValue;
        self->deliver(std::make_unique<NotificationActivatedEvent>(
            detail::NotificationArgument(tag.UTF8String, index)));
      }
    }
    completion();
  });
}

- (void)fail:(UNNotificationRequest*)request message:(NSString*)message {
  NSString* tag = Tag(request);
  if (self.requests[tag] != request)
    return;
  [self.requests removeObjectForKey:tag];
  [self.categories removeObjectForKey:tag];
  self->deliver(std::make_unique<NotificationFailedEvent>(tag.UTF8String, message.UTF8String));
}

- (void)post:(UNNotificationRequest*)request preserving:(NSSet<UNNotificationCategory*>*)current {
  NSString* tag = Tag(request);
  // Removal or replacement while waiting for permission cancels submission.
  if (self.requests[tag] != request)
    return;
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
                 self->deliver(std::make_unique<NotificationShownEvent>(tag.UTF8String));
               }
             });
           }];
}

- (void)submit:(UNNotificationRequest*)request category:(UNNotificationCategory*)category {
  NSString* tag = Tag(request);
  self.requests[tag] = request;
  self.categories[tag] = category;
  auto* center = UNUserNotificationCenter.currentNotificationCenter;
  auto options = UNAuthorizationOptionAlert | UNAuthorizationOptionSound;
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
  if (!pimpl_->delegate || !NSThread.isMainThread || tag.empty() || !Text(tag) ||
      actions.size() > 4) {
    pimpl_->error = "Initialize on main and supply a nonempty tag and up to four actions";
    return false;
  }
  NSMutableArray* buttons = [NSMutableArray array];
  for (size_t i = 0; i < actions.size(); ++i) {
    NSString* label = Text(actions[i]);
    if (!label.length) {
      pimpl_->error = "Notification actions require labels";
      return false;
    }
    [buttons
        addObject:[UNNotificationAction actionWithIdentifier:Text(std::to_string(i))
                                                       title:label
                                                     options:UNNotificationActionOptionForeground]];
  }
  NSString* key = [prefix stringByAppendingString:Text(tag)];
  auto* category = [UNNotificationCategory
      categoryWithIdentifier:key
                     actions:buttons
           intentIdentifiers:@[]
                     options:UNNotificationCategoryOptionCustomDismissAction];
  auto* content = [[UNMutableNotificationContent alloc] init];
  content.title = Text(title);
  content.subtitle = Text(subtitle);
  content.body = Text(message);
  if (!is_silent)
    content.sound = UNNotificationSound.defaultSound;
  content.categoryIdentifier = key;
  content.userInfo = @{@"nativeapi.tag" : Text(tag), @"nonce" : NSUUID.UUID.UUIDString};
  auto* request = [UNNotificationRequest requestWithIdentifier:key content:content trigger:nil];
  [pimpl_->delegate submit:request category:category];
#if !__has_feature(objc_arc)
  [content release];
#endif
  pimpl_->error.clear();
  return true;
}
bool NotificationManager::Remove(const std::string& tag) {
  if (!pimpl_->delegate || !NSThread.isMainThread || tag.empty() || !Text(tag)) {
    pimpl_->error = "Initialize on main and supply a tag";
    return false;
  }
  pimpl_->error.clear();
  auto* delegate = pimpl_->delegate;
  auto* center = UNUserNotificationCenter.currentNotificationCenter;
  NSArray* keys = @[ [prefix stringByAppendingString:Text(tag)] ];
  [center removePendingNotificationRequestsWithIdentifiers:keys];
  [center removeDeliveredNotificationsWithIdentifiers:keys];
  if (delegate.requests[Text(tag)]) {
    [delegate.requests removeObjectForKey:Text(tag)];
    [delegate.categories removeObjectForKey:Text(tag)];
    EmitAsync<NotificationClosedEvent>(tag, NotificationCloseReason::Unknown);
  }
  return true;
}
std::string NotificationManager::GetLastError() const {
  return pimpl_->error;
}
}  // namespace nativeapi
