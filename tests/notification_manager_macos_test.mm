// Replace only this test process's notification center. No permission prompt,
// system settings changes or real banners are involved.
#import <UserNotifications/UserNotifications.h>
#import <objc/runtime.h>

#include <iostream>
#include "../src/foundation/dispatcher.h"
#include "../src/notification_manager.h"

using namespace nativeapi;

@interface TestCenter : NSObject
@property(weak) id<UNUserNotificationCenterDelegate> delegate;
@property BOOL granted;
@property(strong) UNNotificationRequest* delivered;
@property(strong) NSSet<UNNotificationCategory*>* categories;
@end

@implementation TestCenter
- (void)requestAuthorizationWithOptions:(UNAuthorizationOptions)options
                      completionHandler:(void (^)(BOOL, NSError*))handler {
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
    auto method =
        class_getClassMethod(UNUserNotificationCenter.class, @selector(currentNotificationCenter));
    auto replacement = imp_implementationWithBlock(^id(id) {
      return center;
    });
    auto original = method_setImplementation(method, replacement);
    auto& manager = NotificationManager::GetInstance();
    CHECK(manager.InitializeForApp("test", NotificationShortcutPolicy::Ignore));
    int shown = 0, failed = 0, closed = 0;
    std::string activation;
    auto listener = manager.AddListener<NotificationEvent>([&](const NotificationEvent& event) {
      if (dynamic_cast<const NotificationShownEvent*>(&event))
        ++shown;
      if (dynamic_cast<const NotificationFailedEvent*>(&event))
        ++failed;
      if (dynamic_cast<const NotificationClosedEvent*>(&event))
        ++closed;
      if (auto* click = dynamic_cast<const NotificationActivatedEvent*>(&event))
        activation = click->GetArgument();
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
    CHECK(manager.Remove("a") && !center.delivered);
    manager.RemoveListener(listener);
    manager.Shutdown();
    CHECK(!center.delegate);
    method_setImplementation(method, original);
    imp_removeBlock(replacement);
  }
  return 0;
}
