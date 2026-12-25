#import <Foundation/Foundation.h>
#import <UserNotifications/UserNotifications.h>

#include <algorithm>
#include <cstdlib>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../notification_manager.h"
#include "../notification_utils.h"
#include "ios_runtime.h"

asm(".linker_option \"-framework\", \"UserNotifications\"");

namespace nativeapi {
namespace {

NSString* const kCategoryPrefix = @"nativeapi.local.";
constexpr size_t kMaxPendingActivations = 64;

NSString* ToNSString(const std::string& value) {
  return [NSString stringWithUTF8String:value.c_str()];
}

std::string FromNSString(id value) {
  if (![value isKindOfClass:[NSString class]])
    return {};
  const char* utf8 = [static_cast<NSString*>(value) UTF8String];
  return utf8 ? std::string(utf8) : std::string();
}

NotificationPermissionStatus MapAuthorizationStatus(UNAuthorizationStatus status) {
  switch (status) {
    case UNAuthorizationStatusNotDetermined:
      return NotificationPermissionStatus::NotDetermined;
    case UNAuthorizationStatusDenied:
      return NotificationPermissionStatus::Denied;
    case UNAuthorizationStatusAuthorized:
      return NotificationPermissionStatus::Granted;
    default:
      break;
  }
  if (@available(iOS 12.0, *)) {
    if (status == UNAuthorizationStatusProvisional)
      return NotificationPermissionStatus::Provisional;
  }
  if (@available(iOS 14.0, *)) {
    if (status == UNAuthorizationStatusEphemeral)
      return NotificationPermissionStatus::Granted;
  }
  return NotificationPermissionStatus::NotDetermined;
}

void DispatchPermissionResult(std::function<void(const NotificationPermissionResult&)> callback,
                              NotificationPermissionStatus status) {
  if (!callback)
    return;
  NotificationPermissionResult result{status};
  if (!ios::DispatchToMain([callback, result] { callback(result); }))
    callback(result);
}

void DispatchBoolResult(std::function<void(bool)> callback, bool ok) {
  if (!callback)
    return;
  if (!ios::DispatchToMain([callback, ok] { callback(ok); }))
    callback(ok);
}

int ParseActionIndex(const std::string& action_id) {
  if (action_id.empty())
    return -1;
  char* end = nullptr;
  long parsed = std::strtol(action_id.c_str(), &end, 10);
  if (!end || *end != '\0' || parsed < 0)
    return -1;
  return static_cast<int>(parsed);
}

struct PendingActivation {
  std::string tag;
  int action_index = -1;
  std::string payload;
};

struct IosNotificationHub {
  std::mutex mutex;
  bool initialized = false;
  bool initialized_once = false;
  uint64_t observer_token = 0;
  std::function<void(std::unique_ptr<NotificationEvent>)> deliver;
  std::deque<PendingActivation> pending;
  std::unordered_set<std::string> active_tags;
  std::unordered_map<std::string, std::vector<std::string>> categories_by_tag;
  std::string error;
};

IosNotificationHub& Hub() {
  static auto* hub = new IosNotificationHub;
  return *hub;
}

ios::NotificationCenterObserver MakeObserver() {
  ios::NotificationCenterObserver observer;
  observer.will_present = [](UNUserNotificationCenter*,
                             UNNotification* notification,
                             void (^completion)(UNNotificationPresentationOptions)) -> bool {
    @autoreleasepool {
      NSDictionary* user_info = notification.request.content.userInfo;
      if (![user_info[@"nativeapi.tag"] isKindOfClass:[NSString class]])
        return false;

      UNNotificationPresentationOptions options = UNNotificationPresentationOptionNone;
      if (notification.request.content.sound != nil)
        options |= UNNotificationPresentationOptionSound;
      if (notification.request.content.badge != nil)
        options |= UNNotificationPresentationOptionBadge;
      if (@available(iOS 14.0, *)) {
        options |= UNNotificationPresentationOptionBanner | UNNotificationPresentationOptionList;
      } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        options |= UNNotificationPresentationOptionAlert;
#pragma clang diagnostic pop
      }
      if (completion)
        completion(options);
      return true;
    }
  };

  observer.did_receive_response = [](UNUserNotificationCenter*,
                                     UNNotificationResponse* response,
                                     void (^completion)(void)) -> bool {
    @autoreleasepool {
      UNNotificationRequest* request = response.notification.request;
      NSDictionary* user_info = request.content.userInfo;
      const std::string tag = FromNSString(user_info[@"nativeapi.tag"]);
      if (tag.empty())
        return false;

      const std::string payload = FromNSString(user_info[@"nativeapi.payload"]);
      NSString* action_ns = response.actionIdentifier;
      const bool dismissed =
          action_ns && [action_ns isEqualToString:UNNotificationDismissActionIdentifier];
      int action_index = -1;
      if (!dismissed && action_ns &&
          ![action_ns isEqualToString:UNNotificationDefaultActionIdentifier]) {
        action_index = ParseActionIndex(FromNSString(action_ns));
      }

      std::function<void(std::unique_ptr<NotificationEvent>)> deliver_copy;
      {
        auto& hub = Hub();
        std::lock_guard<std::mutex> lock(hub.mutex);
        hub.active_tags.erase(tag);
        hub.categories_by_tag.erase(tag);
        if (hub.deliver) {
          deliver_copy = hub.deliver;
        } else if (!dismissed && !hub.initialized_once) {
          if (hub.pending.size() >= kMaxPendingActivations)
            hub.pending.pop_front();
          hub.pending.push_back(PendingActivation{tag, action_index, payload});
        }
      }

      if (deliver_copy) {
        if (dismissed) {
          deliver_copy(std::make_unique<NotificationClosedEvent>(
              tag, NotificationCloseReason::UserCanceled));
        } else {
          deliver_copy(detail::MakeActivatedEvent(tag, action_index, payload));
        }
      }
      if (completion)
        completion();
      return true;
    }
  };
  return observer;
}

void EnsureObserverRegisteredLocked() {
  auto& hub = Hub();
  if (hub.observer_token == 0) {
    hub.observer_token = ios::AddNotificationCenterObserver(MakeObserver());
  }
}

const bool kEarlyObserverRegistered = [] {
  auto& hub = Hub();
  std::lock_guard<std::mutex> lock(hub.mutex);
  EnsureObserverRegisteredLocked();
  return true;
}();

}  // namespace

class NotificationManager::Impl {
 public:
  void SubmitAsync(NotificationManager* owner,
                   const NotificationRequest& request,
                   std::function<void(bool)> callback) {
    std::string validation_error;
    if (!detail::ValidateNotificationRequest(request, 4, validation_error)) {
      {
        auto& hub = Hub();
        std::lock_guard<std::mutex> lock(hub.mutex);
        hub.error = validation_error;
      }
      DispatchBoolResult(std::move(callback), false);
      return;
    }

    std::unordered_map<std::string, std::vector<std::string>> categories_snapshot;
    {
      auto& hub = Hub();
      std::lock_guard<std::mutex> lock(hub.mutex);
      hub.active_tags.insert(request.tag);
      hub.categories_by_tag[request.tag] = request.actions;
      categories_snapshot = hub.categories_by_tag;
      hub.error.clear();
    }

    auto shared_request = std::make_shared<NotificationRequest>(request);
    auto shared_categories =
        std::make_shared<std::unordered_map<std::string, std::vector<std::string>>>(
            std::move(categories_snapshot));
    auto shared_callback = std::make_shared<std::function<void(bool)>>(std::move(callback));
    auto emit_event =
        std::make_shared<std::function<void(std::unique_ptr<NotificationEvent>)>>(
            owner->CreateGuardedCallback(std::function<void(std::unique_ptr<NotificationEvent>)>(
                [owner](auto event) { owner->EmitAsync(std::move(event)); })));

    @autoreleasepool {
      UNUserNotificationCenter* center = [UNUserNotificationCenter currentNotificationCenter];
      if (!center) {
        {
          auto& hub = Hub();
          std::lock_guard<std::mutex> lock(hub.mutex);
          hub.error = "UNUserNotificationCenter is unavailable";
        }
        DispatchBoolResult(*shared_callback, false);
        return;
      }

      [center getNotificationCategoriesWithCompletionHandler:^(
                  NSSet<UNNotificationCategory*>* existing) {
        @autoreleasepool {
          NSMutableSet<UNNotificationCategory*>* merged = [NSMutableSet set];
          for (UNNotificationCategory* cat in existing) {
            if (![cat.identifier hasPrefix:kCategoryPrefix])
              [merged addObject:cat];
          }
          for (const auto& entry : *shared_categories) {
            NSString* entry_tag_ns = ToNSString(entry.first);
            if (!entry_tag_ns)
              continue;
            NSMutableArray<UNNotificationAction*>* actions = [NSMutableArray array];
            for (size_t i = 0; i < entry.second.size(); ++i) {
              NSString* label = ToNSString(entry.second[i]);
              if (!label || label.length == 0)
                continue;
              NSString* action_id = ToNSString(std::to_string(i));
              UNNotificationAction* action =
                  [UNNotificationAction actionWithIdentifier:action_id
                                                       title:label
                                                     options:UNNotificationActionOptionForeground];
              [actions addObject:action];
            }
            NSString* cat_id = [kCategoryPrefix stringByAppendingString:entry_tag_ns];
            UNNotificationCategory* category = [UNNotificationCategory
                categoryWithIdentifier:cat_id
                               actions:actions
                     intentIdentifiers:@[]
                               options:UNNotificationCategoryOptionCustomDismissAction];
            [merged addObject:category];
          }
          [center setNotificationCategories:merged];

          NSString* tag_ns = ToNSString(shared_request->tag);
          if (!tag_ns) {
            {
              auto& hub = Hub();
              std::lock_guard<std::mutex> lock(hub.mutex);
              hub.error = "Notification tag must be valid UTF-8";
            }
            DispatchBoolResult(*shared_callback, false);
            return;
          }
          NSString* key = [kCategoryPrefix stringByAppendingString:tag_ns];
          UNMutableNotificationContent* content = [[UNMutableNotificationContent alloc] init];
          content.title = ToNSString(shared_request->title) ?: @"";
          content.subtitle = ToNSString(shared_request->subtitle) ?: @"";
          content.body = ToNSString(shared_request->body) ?: @"";
          if (!shared_request->is_silent)
            content.sound = [UNNotificationSound defaultSound];
          if (shared_request->badge_number >= 0)
            content.badge = @(shared_request->badge_number);
          if (!shared_request->channel_id.empty()) {
            NSString* thread_ns = ToNSString(shared_request->channel_id);
            if (thread_ns)
              content.threadIdentifier = thread_ns;
          }
          content.categoryIdentifier = key;
          NSString* payload_ns = ToNSString(shared_request->payload) ?: @"";
          content.userInfo = @{
            @"nativeapi.tag" : tag_ns,
            @"nativeapi.payload" : payload_ns,
            @"nonce" : [[NSUUID UUID] UUIDString],
          };

          UNNotificationTrigger* trigger = nil;
          if (shared_request->delay_ms > 0) {
            const NSTimeInterval interval =
                std::max(0.001, static_cast<double>(shared_request->delay_ms) / 1000.0);
            trigger = [UNTimeIntervalNotificationTrigger triggerWithTimeInterval:interval
                                                                         repeats:NO];
          }
          UNNotificationRequest* un_request =
              [UNNotificationRequest requestWithIdentifier:key content:content trigger:trigger];
#if !__has_feature(objc_arc)
          [content release];
#endif
          const std::string tag_copy = shared_request->tag;
          [center addNotificationRequest:un_request
                   withCompletionHandler:^(NSError* error) {
                     std::string error_text;
                     if (error) {
                       error_text = FromNSString(error.localizedDescription);
                       if (error_text.empty())
                         error_text = "Failed to schedule iOS notification";
                     }
                     if (!error_text.empty()) {
                       {
                         auto& hub = Hub();
                         std::lock_guard<std::mutex> lock(hub.mutex);
                         hub.error = error_text;
                         hub.active_tags.erase(tag_copy);
                         hub.categories_by_tag.erase(tag_copy);
                       }
                       (*emit_event)(std::make_unique<NotificationFailedEvent>(tag_copy, error_text));
                       DispatchBoolResult(*shared_callback, false);
                     } else {
                       (*emit_event)(std::make_unique<NotificationShownEvent>(tag_copy));
                       DispatchBoolResult(*shared_callback, true);
                     }
                   }];
        }
      }];
    }
  }
};

NotificationManager::NotificationManager() : pimpl_(std::make_unique<Impl>()) {
  (void)kEarlyObserverRegistered;
}

NotificationManager::~NotificationManager() {
  ShutdownEmitter();
  Shutdown();
}

NotificationManager& NotificationManager::GetInstance() {
  static NotificationManager instance;
  return instance;
}

bool NotificationManager::IsSupported() {
  return true;
}

bool NotificationManager::Initialize() {
  ios::InstallNotificationCenterDelegateProxy();
  std::deque<PendingActivation> to_flush;
  std::function<void(std::unique_ptr<NotificationEvent>)> deliver_copy;
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    EnsureObserverRegisteredLocked();
    hub.error.clear();
    if (hub.initialized)
      return true;
    hub.initialized = true;
    hub.initialized_once = true;
    hub.deliver = CreateGuardedCallback(std::function<void(std::unique_ptr<NotificationEvent>)>(
        [this](auto event) { EmitAsync(std::move(event)); }));
    deliver_copy = hub.deliver;
    to_flush.swap(hub.pending);
  }
  for (const auto& item : to_flush) {
    if (deliver_copy)
      deliver_copy(detail::MakeActivatedEvent(item.tag, item.action_index, item.payload));
  }
  return true;
}

bool NotificationManager::InitializeForApp(const std::string&, NotificationShortcutPolicy) {
  return Initialize();
}

void NotificationManager::Shutdown() {
  uint64_t token_to_remove = 0;
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    hub.initialized = false;
    hub.deliver = {};
    hub.pending.clear();
    hub.active_tags.clear();
    hub.categories_by_tag.clear();
    token_to_remove = hub.observer_token;
    hub.observer_token = 0;
  }
  if (token_to_remove != 0) {
    ios::RemoveNotificationCenterObserver(token_to_remove);
  }
}

void NotificationManager::GetPermissionStatusAsync(
    std::function<void(const NotificationPermissionResult&)> callback) const {
  if (!callback)
    return;
  auto shared_cb =
      std::make_shared<std::function<void(const NotificationPermissionResult&)>>(std::move(callback));
  @autoreleasepool {
    UNUserNotificationCenter* center = [UNUserNotificationCenter currentNotificationCenter];
    if (!center) {
      DispatchPermissionResult(*shared_cb, NotificationPermissionStatus::Unsupported);
      return;
    }
    [center getNotificationSettingsWithCompletionHandler:^(UNNotificationSettings* settings) {
      const NotificationPermissionStatus status =
          settings ? MapAuthorizationStatus(settings.authorizationStatus)
                   : NotificationPermissionStatus::NotDetermined;
      DispatchPermissionResult(*shared_cb, status);
    }];
  }
}

void NotificationManager::RequestPermissionAsync(
    const NotificationPermissionOptions& options,
    std::function<void(const NotificationPermissionResult&)> callback) {
  UNAuthorizationOptions native_options = 0;
  if (options.allow_alert)
    native_options |= UNAuthorizationOptionAlert;
  if (options.allow_sound)
    native_options |= UNAuthorizationOptionSound;
  if (options.allow_badge)
    native_options |= UNAuthorizationOptionBadge;
  if (options.allow_provisional) {
    if (@available(iOS 12.0, *)) {
      native_options |= UNAuthorizationOptionProvisional;
    }
  }
  const bool provisional_only =
      options.allow_provisional && !options.allow_alert && !options.allow_sound &&
      !options.allow_badge;
  auto shared_cb =
      std::make_shared<std::function<void(const NotificationPermissionResult&)>>(std::move(callback));
  @autoreleasepool {
    UNUserNotificationCenter* center = [UNUserNotificationCenter currentNotificationCenter];
    if (!center) {
      DispatchPermissionResult(*shared_cb, NotificationPermissionStatus::Unsupported);
      return;
    }
    [center requestAuthorizationWithOptions:native_options
                          completionHandler:^(BOOL granted, NSError* /*error*/) {
                            [center getNotificationSettingsWithCompletionHandler:^(
                                        UNNotificationSettings* settings) {
                              NotificationPermissionStatus status =
                                  granted ? NotificationPermissionStatus::Granted
                                          : NotificationPermissionStatus::Denied;
                              if (settings &&
                                  settings.authorizationStatus !=
                                      UNAuthorizationStatusNotDetermined) {
                                status = MapAuthorizationStatus(settings.authorizationStatus);
                              } else if (granted && provisional_only) {
                                status = NotificationPermissionStatus::Provisional;
                              }
                              DispatchPermissionResult(*shared_cb, status);
                            }];
                          }];
  }
}

bool NotificationManager::RegisterChannel(const NotificationChannel& channel) {
  auto& hub = Hub();
  std::lock_guard<std::mutex> lock(hub.mutex);
  if (!detail::ValidateNotificationChannel(channel, hub.error))
    return false;
  hub.error.clear();
  return true;
}

void NotificationManager::PostAsync(const NotificationRequest& request,
                                    std::function<void(bool)> callback) {
  pimpl_->SubmitAsync(this, request, std::move(callback));
}

bool NotificationManager::Show(const std::string& title,
                               const std::string& message,
                               const std::string& tag,
                               const std::string& button_label) {
  return ShowLocal(tag, title, "", message, false, detail::NotificationButtons(button_label));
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
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    if (!hub.initialized) {
      hub.error = "Initialize notifications first";
      return false;
    }
    if (!detail::ValidateNotificationRequest(request, 4, hub.error))
      return false;
    hub.error.clear();
  }
  pimpl_->SubmitAsync(this, request, {});
  return true;
}

bool NotificationManager::Remove(const std::string& tag) {
  if (tag.empty() || detail::HasEmbeddedNul(tag)) {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    hub.error = "Notification tag must be non-empty without NUL characters";
    return false;
  }
  bool was_active = false;
  @autoreleasepool {
    NSString* tag_ns = ToNSString(tag);
    if (!tag_ns) {
      auto& hub = Hub();
      std::lock_guard<std::mutex> lock(hub.mutex);
      hub.error = "Notification tag must be valid UTF-8";
      return false;
    }
    NSArray<NSString*>* keys = @[ [kCategoryPrefix stringByAppendingString:tag_ns] ];
    UNUserNotificationCenter* center = [UNUserNotificationCenter currentNotificationCenter];
    [center removePendingNotificationRequestsWithIdentifiers:keys];
    [center removeDeliveredNotificationsWithIdentifiers:keys];
  }
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    was_active = hub.active_tags.erase(tag) > 0;
    hub.categories_by_tag.erase(tag);
    hub.error.clear();
  }
  if (was_active)
    EmitAsync<NotificationClosedEvent>(tag, NotificationCloseReason::Unknown);
  return true;
}

bool NotificationManager::RemoveAll() {
  @autoreleasepool {
    UNUserNotificationCenter* center = [UNUserNotificationCenter currentNotificationCenter];
    [center removeAllPendingNotificationRequests];
    [center removeAllDeliveredNotifications];
  }
  std::unordered_set<std::string> closed_tags;
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    closed_tags.swap(hub.active_tags);
    hub.categories_by_tag.clear();
    hub.error.clear();
  }
  for (const auto& tag : closed_tags)
    EmitAsync<NotificationClosedEvent>(tag, NotificationCloseReason::Unknown);
  return true;
}

std::string NotificationManager::GetLastError() const {
  auto& hub = Hub();
  std::lock_guard<std::mutex> lock(hub.mutex);
  return hub.error;
}

}  // namespace nativeapi
