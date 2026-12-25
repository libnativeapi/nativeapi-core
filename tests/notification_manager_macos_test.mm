// Replace only this test process's notification center. No permission prompt,
// system settings changes or real banners are involved.
#import <UserNotifications/UserNotifications.h>
#import <objc/runtime.h>

#include <cmath>
#include <iostream>
#include "../src/capi/notification_manager_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/notification_manager.h"

using namespace nativeapi;

@interface TestSettings : NSObject
@property UNAuthorizationStatus authorizationStatus;
@end
@implementation TestSettings
@end

@interface TestCenter : NSObject
@property(weak) id<UNUserNotificationCenterDelegate> delegate;
@property BOOL granted;
@property UNAuthorizationStatus authorizationStatus;
@property UNAuthorizationOptions lastRequestedOptions;
@property(strong) UNNotificationRequest* delivered;
@property(strong) NSSet<UNNotificationCategory*>* categories;
@property int removeAllPendingCalls;
@property int removeAllDeliveredCalls;
@end

@implementation TestCenter
- (void)getNotificationSettingsWithCompletionHandler:(void (^)(UNNotificationSettings*))handler {
  TestSettings* settings = [TestSettings new];
  settings.authorizationStatus = self.authorizationStatus;
  handler((UNNotificationSettings*)settings);
}
- (void)requestAuthorizationWithOptions:(UNAuthorizationOptions)options
                      completionHandler:(void (^)(BOOL, NSError*))handler {
  self.lastRequestedOptions = options;
  if (self.granted) {
    if ((options & UNAuthorizationOptionProvisional) &&
        !(options & (UNAuthorizationOptionAlert | UNAuthorizationOptionSound |
                     UNAuthorizationOptionBadge))) {
      self.authorizationStatus = UNAuthorizationStatusProvisional;
    } else {
      self.authorizationStatus = UNAuthorizationStatusAuthorized;
    }
  } else {
    self.authorizationStatus = UNAuthorizationStatusDenied;
  }
  handler(self.granted, nil);
}
- (void)getNotificationCategoriesWithCompletionHandler:(void (^)(NSSet*))handler {
  handler(self.categories);
}
- (void)setNotificationCategories:(NSSet*)categories {
  self.categories = categories;
}
- (void)addNotificationRequest:(UNNotificationRequest*)request
         withCompletionHandler:(void (^)(NSError*))handler {
  self.delivered = request;
  handler(nil);
}
- (void)removePendingNotificationRequestsWithIdentifiers:(NSArray*)keys {
}
- (void)removeDeliveredNotificationsWithIdentifiers:(NSArray*)keys {
  if ([keys containsObject:self.delivered.identifier])
    self.delivered = nil;
}
- (void)removeAllPendingNotificationRequests {
  self.removeAllPendingCalls += 1;
}
- (void)removeAllDeliveredNotifications {
  self.removeAllDeliveredCalls += 1;
  self.delivered = nil;
}
@end

@interface TestResponse : NSObject
@property(strong) NSString* actionIdentifier;
@property(strong) TestResponse* notification;
@property(strong) UNNotificationRequest* request;
@end
@implementation TestResponse
@end

#define CHECK(condition)                                                \
  do {                                                                  \
    if (!(condition)) {                                                 \
      std::cerr << "Failed: " #condition << " at " << __LINE__ << '\n'; \
      return 1;                                                         \
    }                                                                   \
  } while (false)

// Each run-loop turn can return after just one event. Permission, submission
// and event dispatch deliberately span separate main queue tasks.
static void DrainEvents() {
  for (int i = 0; i < 8; ++i)
    RunMainThreadLoopFor(10);
}

int main() {
  @autoreleasepool {
    TestCenter* center = [TestCenter new];
    center.authorizationStatus = UNAuthorizationStatusNotDetermined;
    auto method =
        class_getClassMethod(UNUserNotificationCenter.class, @selector(currentNotificationCenter));
    auto replacement = imp_implementationWithBlock(^id(id) {
      return center;
    });
    auto original = method_setImplementation(method, replacement);
    auto& manager = NotificationManager::GetInstance();

    // 1. Permission status query before Initialize.
    NotificationPermissionStatus queried_status = NotificationPermissionStatus::Unsupported;
    bool queried = false;
    manager.GetPermissionStatusAsync([&](const NotificationPermissionResult& res) {
      queried = true;
      queried_status = res.status;
    });
    DrainEvents();
    CHECK(queried && queried_status == NotificationPermissionStatus::NotDetermined);

    // 2. Provisional permission request options & result.
    center.granted = YES;
    NotificationPermissionOptions prov_opts;
    prov_opts.allow_alert = false;
    prov_opts.allow_sound = false;
    prov_opts.allow_badge = false;
    prov_opts.allow_provisional = true;
    NotificationPermissionStatus requested_status = NotificationPermissionStatus::NotDetermined;
    bool requested = false;
    manager.RequestPermissionAsync(prov_opts, [&](const NotificationPermissionResult& res) {
      requested = true;
      requested_status = res.status;
    });
    DrainEvents();
    CHECK(requested && requested_status == NotificationPermissionStatus::Provisional);
    CHECK(center.lastRequestedOptions == UNAuthorizationOptionProvisional);

    // 3. C ABI permission status callback with delivery completion lease.
    struct CPermCapture {
      bool called = false;
      native_notification_permission_status_t status =
          NATIVE_NOTIFICATION_PERMISSION_STATUS_NOT_DETERMINED;
    } c_perm;
    native_notification_manager_get_permission_status_async(
        [](const native_notification_permission_result_t* arg0,
           native_event_delivery_t delivery,
           void* user_data) {
          auto* cap = static_cast<CPermCapture*>(user_data);
          cap->called = true;
          cap->status = arg0 ? arg0->status : NATIVE_NOTIFICATION_PERMISSION_STATUS_UNSUPPORTED;
          native_event_delivery_complete(delivery, true);
        },
        &c_perm, nullptr);
    DrainEvents();
    CHECK(c_perm.called && c_perm.status == NATIVE_NOTIFICATION_PERMISSION_STATUS_PROVISIONAL);

    // 4. Channel registration validation.
    NotificationChannel bad_ch;
    CHECK(!manager.RegisterChannel(bad_ch));
    NotificationChannel good_ch;
    good_ch.id = "alerts";
    good_ch.name = "Alerts";
    good_ch.importance = NotificationImportance::High;
    CHECK(manager.RegisterChannel(good_ch));

    // 5. Legacy Show / ShowLocal / Remove + denied flow.
    center.granted = NO;
    CHECK(manager.InitializeForApp("test", NotificationShortcutPolicy::Ignore));
    int shown = 0, failed = 0, closed = 0;
    std::string activation;
    std::string activated_tag;
    int activated_index = -99;
    std::string activated_payload;
    auto listener = manager.AddListener<NotificationEvent>([&](const NotificationEvent& event) {
      if (dynamic_cast<const NotificationShownEvent*>(&event))
        ++shown;
      if (dynamic_cast<const NotificationFailedEvent*>(&event))
        ++failed;
      if (dynamic_cast<const NotificationClosedEvent*>(&event))
        ++closed;
      if (auto* click = dynamic_cast<const NotificationActivatedEvent*>(&event)) {
        activation = click->GetArgument();
        activated_tag = click->GetTag();
        activated_index = click->GetActionIndex();
        activated_payload = click->GetPayload();
      }
    });
    CHECK(manager.Show("title", "", "a", ""));
    DrainEvents();
    CHECK(failed == 1 && !center.delivered);
    center.granted = YES;
    CHECK(manager.Show("stale", "", "a", ""));
    CHECK(manager.Remove("a"));
    DrainEvents();
    CHECK(closed == 1 && shown == 0 && !center.delivered);
    CHECK(manager.Show("stale", "", "a", ""));
    CHECK(manager.ShowLocal("a", "title", "sub", "body", true, {"Yes", "No"}));
    DrainEvents();
    CHECK(shown == 1 && [center.delivered.content.subtitle isEqual:@"sub"]);
    CHECK(!center.delivered.content.sound);
    CHECK([center.categories.anyObject.actions.lastObject.title isEqual:@"No"]);
    TestResponse* response = [TestResponse new];
    response.notification = [TestResponse new];
    response.notification.request = center.delivered;
    response.actionIdentifier = @"1";
    [center.delegate userNotificationCenter:(id)center
             didReceiveNotificationResponse:(id)response
                      withCompletionHandler:^{
                      }];
    DrainEvents();
    CHECK(activation == "tag=a&action=button&index=1");
    CHECK(activated_tag == "a" && activated_index == 1 && activated_payload.empty());
    CHECK(manager.Remove("a") && !center.delivered);

    // 6. PostAsync with delay_ms, badge_number, channel_id, 2 actions, and JSON payload.
    NotificationRequest req;
    req.tag = "delayed_order";
    req.title = "Order ready";
    req.subtitle = "Pickup";
    req.body = "Tap to open";
    req.channel_id = "alerts";
    req.payload = R"({"orderId":77,"screen":"detail"})";
    req.actions = {"Open", "Snooze"};
    req.is_silent = false;
    req.badge_number = 5;
    req.delay_ms = 3000;

    bool post_called = false;
    bool post_ok = false;
    manager.PostAsync(req, [&](bool ok) {
      post_called = true;
      post_ok = ok;
    });
    DrainEvents();
    CHECK(post_called && post_ok);
    CHECK(center.delivered != nil);
    CHECK([center.delivered.content.badge isEqual:@5]);
    CHECK([center.delivered.content.threadIdentifier isEqual:@"alerts"]);
    CHECK([center.delivered.trigger isKindOfClass:[UNTimeIntervalNotificationTrigger class]]);
    auto* interval_trigger = (UNTimeIntervalNotificationTrigger*)center.delivered.trigger;
    CHECK(std::fabs(interval_trigger.timeInterval - 3.0) < 0.01);

    // Simulate body click -> action_index == -1 + exact JSON payload.
    TestResponse* body_resp = [TestResponse new];
    body_resp.notification = [TestResponse new];
    body_resp.notification.request = center.delivered;
    body_resp.actionIdentifier = UNNotificationDefaultActionIdentifier;
    [center.delegate userNotificationCenter:(id)center
             didReceiveNotificationResponse:(id)body_resp
                      withCompletionHandler:^{
                      }];
    DrainEvents();
    CHECK(activated_tag == "delayed_order" && activated_index == -1);
    CHECK(activated_payload == req.payload);

    // 7. Post again and verify RemoveAll().
    post_called = false;
    post_ok = false;
    manager.PostAsync(req, [&](bool ok) {
      post_called = true;
      post_ok = ok;
    });
    DrainEvents();
    CHECK(post_called && post_ok && center.delivered != nil);
    int closed_before = closed;
    CHECK(manager.RemoveAll());
    DrainEvents();
    CHECK(center.removeAllPendingCalls == 1 && center.removeAllDeliveredCalls == 1);
    CHECK(!center.delivered && closed == closed_before + 1);

    manager.RemoveListener(listener);
    manager.Shutdown();
    CHECK(!center.delegate);
    method_setImplementation(method, original);
    imp_removeBlock(replacement);
  }
  return 0;
}
