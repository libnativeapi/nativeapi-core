#include "ios_runtime.h"

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <UserNotifications/UserNotifications.h>
#include <dispatch/dispatch.h>

#include <exception>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../protocol_handler.h"
#include "../../protocol_handler_dispatch.h"
#include "../../window.h"
#include "ios_runtime_detail.h"

asm(".linker_option \"-framework\", \"UserNotifications\"");

namespace {

using namespace nativeapi::ios;
using namespace nativeapi::ios::detail;

struct NotificationObserverEntry {
  uint64_t token = 0;
  std::shared_ptr<NotificationCenterObserver> observer;
};

struct IosRuntimeHub {
  HandlerChain<NSURL*, bool> url_handlers;
  HandlerChain<NSUserActivity*, bool> user_activity_handlers;

  std::mutex notification_mutex;
  uint64_t next_notification_token = 0;
  std::vector<NotificationObserverEntry> notification_observers;
};

IosRuntimeHub& Hub() {
  static auto* hub = new IosRuntimeHub;
  return *hub;
}

std::vector<std::shared_ptr<NotificationCenterObserver>> SnapshotNotificationObservers() {
  auto& hub = Hub();
  std::lock_guard<std::mutex> lock(hub.notification_mutex);
  std::vector<std::shared_ptr<NotificationCenterObserver>> snapshot;
  snapshot.reserve(hub.notification_observers.size());
  for (const auto& entry : hub.notification_observers)
    snapshot.push_back(entry.observer);
  return snapshot;
}

SceneActivationState ToSceneActivationState(UIWindow* window) {
  if (!window)
    return SceneActivationState::Unattached;
  if (@available(iOS 13.0, *)) {
    UIWindowScene* scene = window.windowScene;
    if (scene) {
      switch (scene.activationState) {
        case UISceneActivationStateForegroundActive:
          return SceneActivationState::ForegroundActive;
        case UISceneActivationStateForegroundInactive:
          return SceneActivationState::ForegroundInactive;
        case UISceneActivationStateBackground:
          return SceneActivationState::Background;
        case UISceneActivationStateUnattached:
        default:
          return SceneActivationState::Unattached;
      }
    }
  }
  // Pre-scene or non-scene UIWindow attached directly to UIApplication.
  UIApplication* app = [UIApplication sharedApplication];
  if (!app)
    return SceneActivationState::ForegroundActive;
  switch (app.applicationState) {
    case UIApplicationStateActive:
      return SceneActivationState::ForegroundActive;
    case UIApplicationStateInactive:
      return SceneActivationState::ForegroundInactive;
    case UIApplicationStateBackground:
    default:
      return SceneActivationState::Background;
  }
}

WindowCandidate MakeWindowCandidate(UIWindow* window, SceneActivationState scene_state) {
  WindowCandidate candidate;
  if (!window)
    return candidate;
  candidate.handle = (__bridge void*)window;
  candidate.scene_state = scene_state;
  candidate.is_key = window.isKeyWindow ? true : false;
  candidate.is_visible = (!window.hidden && window.alpha > 0.0) ? true : false;
  candidate.has_root_vc = (window.rootViewController != nil);
  candidate.is_normal_level = (window.windowLevel == UIWindowLevelNormal);
  return candidate;
}

void AppendSceneWindows(UIWindowScene* scene, std::vector<WindowCandidate>& out) API_AVAILABLE(ios(13.0)) {
  if (!scene)
    return;
  SceneActivationState state = SceneActivationState::Unattached;
  switch (scene.activationState) {
    case UISceneActivationStateForegroundActive:
      state = SceneActivationState::ForegroundActive;
      break;
    case UISceneActivationStateForegroundInactive:
      state = SceneActivationState::ForegroundInactive;
      break;
    case UISceneActivationStateBackground:
      state = SceneActivationState::Background;
      break;
    case UISceneActivationStateUnattached:
    default:
      state = SceneActivationState::Unattached;
      break;
  }
  if (state == SceneActivationState::Unattached)
    return;

  if (@available(iOS 15.0, *)) {
    UIWindow* key_window = scene.keyWindow;
    if (key_window)
      out.push_back(MakeWindowCandidate(key_window, state));
  }
  for (UIWindow* window in scene.windows) {
    out.push_back(MakeWindowCandidate(window, state));
  }
}

UIViewController* SelectSplitViewChild(UISplitViewController* split) {
  NSArray<UIViewController*>* children = split.viewControllers;
  if (children.count == 0)
    return nil;
  // Prefer a child that already has an active modal presentation.
  for (UIViewController* child in [children reverseObjectEnumerator]) {
    if (child.presentedViewController && !child.presentedViewController.isBeingDismissed)
      return child;
  }
  // Otherwise prefer the detail (last) child whose view is in the window hierarchy.
  for (UIViewController* child in [children reverseObjectEnumerator]) {
    if (!child.isBeingDismissed && child.viewIfLoaded.window != nil)
      return child;
  }
  return nil;
}

}  // namespace

// Weak-chaining UNUserNotificationCenterDelegate proxy.
// Uses NSHashTable weakObjectsHashTable instead of __weak properties so this
// file compiles identically under both ARC (-fobjc-arc) and MRC (-fno-objc-arc).
@interface NativeApiNotificationCenterDelegateProxy : NSObject <UNUserNotificationCenterDelegate>
@property(nonatomic, strong) NSHashTable* previousDelegateTable;
- (id<UNUserNotificationCenterDelegate>)previousDelegate;
- (void)setPreviousDelegate:(id<UNUserNotificationCenterDelegate>)delegate;
@end

@implementation NativeApiNotificationCenterDelegateProxy

- (instancetype)init {
  self = [super init];
  if (self) {
    self.previousDelegateTable = [NSHashTable weakObjectsHashTable];
  }
  return self;
}

#if !__has_feature(objc_arc)
- (void)dealloc {
  [_previousDelegateTable release];
  [super dealloc];
}
#endif

- (id<UNUserNotificationCenterDelegate>)previousDelegate {
  @synchronized(self) {
    id<UNUserNotificationCenterDelegate> delegate =
        (id<UNUserNotificationCenterDelegate>)self.previousDelegateTable.anyObject;
#if !__has_feature(objc_arc)
    return [[delegate retain] autorelease];
#else
    return delegate;
#endif
  }
}

- (void)setPreviousDelegate:(id<UNUserNotificationCenterDelegate>)delegate {
  @synchronized(self) {
    [self.previousDelegateTable removeAllObjects];
    if (delegate && delegate != self) {
      [self.previousDelegateTable addObject:delegate];
    }
  }
}

- (void)userNotificationCenter:(UNUserNotificationCenter*)center
       willPresentNotification:(UNNotification*)notification
         withCompletionHandler:(void (^)(UNNotificationPresentationOptions))completionHandler {
  auto observers = SnapshotNotificationObservers();
  for (const auto& observer : observers) {
    if (!observer || !observer->will_present)
      continue;
    try {
      if (observer->will_present(center, notification, completionHandler))
        return;
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_ERROR("iOS", "Notification will_present observer threw: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_ERROR("iOS", "Notification will_present observer threw an unknown exception");
    }
  }

  id<UNUserNotificationCenterDelegate> previous = [self previousDelegate];
  if (previous && [previous respondsToSelector:_cmd]) {
    [previous userNotificationCenter:center
             willPresentNotification:notification
               withCompletionHandler:completionHandler];
    return;
  }

  if (completionHandler)
    completionHandler(UNNotificationPresentationOptionNone);
}

- (void)userNotificationCenter:(UNUserNotificationCenter*)center
    didReceiveNotificationResponse:(UNNotificationResponse*)response
             withCompletionHandler:(void (^)(void))completionHandler {
  auto observers = SnapshotNotificationObservers();
  for (const auto& observer : observers) {
    if (!observer || !observer->did_receive_response)
      continue;
    try {
      if (observer->did_receive_response(center, response, completionHandler))
        return;
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_ERROR("iOS", "Notification did_receive_response observer threw: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_ERROR("iOS",
                          "Notification did_receive_response observer threw an unknown exception");
    }
  }

  id<UNUserNotificationCenterDelegate> previous = [self previousDelegate];
  if (previous && [previous respondsToSelector:_cmd]) {
    [previous userNotificationCenter:center
        didReceiveNotificationResponse:response
                 withCompletionHandler:completionHandler];
    return;
  }

  if (completionHandler)
    completionHandler();
}

- (void)userNotificationCenter:(UNUserNotificationCenter*)center
    openSettingsForNotification:(UNNotification*)notification API_AVAILABLE(ios(12.0)) {
  auto observers = SnapshotNotificationObservers();
  for (const auto& observer : observers) {
    if (!observer || !observer->open_settings)
      continue;
    try {
      if (observer->open_settings(center, notification))
        return;
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_ERROR("iOS", "Notification open_settings observer threw: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_ERROR("iOS", "Notification open_settings observer threw an unknown exception");
    }
  }

  id<UNUserNotificationCenterDelegate> previous = [self previousDelegate];
  if (previous && [previous respondsToSelector:_cmd]) {
    [previous userNotificationCenter:center openSettingsForNotification:notification];
  }
}

@end

namespace {

std::mutex& ProxyMutex() {
  static auto* m = new std::mutex;
  return *m;
}

NativeApiNotificationCenterDelegateProxy* SharedNotificationProxy() {
  static NativeApiNotificationCenterDelegateProxy* proxy = nil;
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    proxy = [[NativeApiNotificationCenterDelegateProxy alloc] init];
  });
  return proxy;
}

}  // namespace

namespace nativeapi::ios {

UIWindow* GetActiveKeyWindow(std::shared_ptr<Window> preferred_window) {
  if (![NSThread isMainThread]) {
    NATIVEAPI_LOG_WARN("iOS", "GetActiveKeyWindow must be called on the main thread");
    return nil;
  }

  WindowCandidate preferred_candidate;
  const WindowCandidate* preferred_ptr = nullptr;
  if (preferred_window) {
    void* raw = preferred_window->GetNativeObject();
    UIWindow* window = (__bridge UIWindow*)raw;
    if (window && [window isKindOfClass:[UIWindow class]]) {
      preferred_candidate = MakeWindowCandidate(window, ToSceneActivationState(window));
      preferred_ptr = &preferred_candidate;
    }
  }

  std::vector<WindowCandidate> candidates;
  UIApplication* app = [UIApplication sharedApplication];
  if (app) {
    if (@available(iOS 13.0, *)) {
      for (UIScene* scene in app.connectedScenes) {
        if ([scene isKindOfClass:[UIWindowScene class]]) {
          AppendSceneWindows(static_cast<UIWindowScene*>(scene), candidates);
        }
      }
    }

    if (candidates.empty()) {
      id<UIApplicationDelegate> delegate = app.delegate;
      if (delegate && [delegate respondsToSelector:@selector(window)]) {
        UIWindow* delegate_window = delegate.window;
        if (delegate_window) {
          candidates.push_back(
              MakeWindowCandidate(delegate_window, ToSceneActivationState(delegate_window)));
        }
      }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      for (UIWindow* window in app.windows) {
        candidates.push_back(MakeWindowCandidate(window, ToSceneActivationState(window)));
      }
#pragma clang diagnostic pop
    }
  }

  void* selected = SelectActiveKeyWindow(preferred_ptr, candidates);
  return (__bridge UIWindow*)selected;
}

UIViewController* GetTopPresentingViewController(std::shared_ptr<Window> preferred_window) {
  if (![NSThread isMainThread]) {
    NATIVEAPI_LOG_WARN("iOS", "GetTopPresentingViewController must be called on the main thread");
    return nil;
  }

  UIWindow* window = GetActiveKeyWindow(std::move(preferred_window));
  if (!window || !window.rootViewController)
    return nil;

  ViewControllerResolverOps ops;
  ops.presented = [](void* node) -> void* {
    UIViewController* vc = (__bridge UIViewController*)node;
    return (__bridge void*)vc.presentedViewController;
  };
  ops.container_child = [](void* node) -> void* {
    UIViewController* vc = (__bridge UIViewController*)node;
    if ([vc isKindOfClass:[UITabBarController class]]) {
      UITabBarController* tab = static_cast<UITabBarController*>(vc);
      return (__bridge void*)tab.selectedViewController;
    }
    if ([vc isKindOfClass:[UINavigationController class]]) {
      UINavigationController* nav = static_cast<UINavigationController*>(vc);
      return (__bridge void*)nav.topViewController;
    }
    if ([vc isKindOfClass:[UISplitViewController class]]) {
      UISplitViewController* split = static_cast<UISplitViewController*>(vc);
      return (__bridge void*)SelectSplitViewChild(split);
    }
    return nullptr;
  };
  ops.fallback_ancestor = [](void* node) -> void* {
    UIViewController* vc = (__bridge UIViewController*)node;
    if (vc.presentingViewController)
      return (__bridge void*)vc.presentingViewController;
    return (__bridge void*)vc.parentViewController;
  };
  ops.is_being_dismissed = [](void* node) -> bool {
    UIViewController* vc = (__bridge UIViewController*)node;
    return vc.isBeingDismissed ? true : false;
  };
  ops.is_in_window_hierarchy = [](void* node) -> bool {
    UIViewController* vc = (__bridge UIViewController*)node;
    return vc.viewIfLoaded.window != nil;
  };

  void* resolved = ResolveTopPresentingViewController(
      (__bridge void*)window.rootViewController, ops);
  return (__bridge UIViewController*)resolved;
}

bool HandleOpenUrl(NSURL* url, bool is_launch) {
  if (!url)
    return false;
  @autoreleasepool {
    NSString* absolute = url.absoluteString;
    if (!absolute || absolute.length == 0)
      return false;

    nativeapi::detail::ProtocolHandlerDispatch::MarkHostAttached();

    if (Hub().url_handlers.Dispatch(url, is_launch))
      return true;

    const char* utf8 = [absolute UTF8String];
    if (!utf8 || utf8[0] == '\0')
      return false;

    nativeapi::detail::ProtocolHandlerDispatch::DeliverFromRuntime(std::string(utf8), is_launch);
    return true;
  }
}

bool HandleContinueUserActivity(NSUserActivity* user_activity, bool is_launch) {
  if (!user_activity)
    return false;
  @autoreleasepool {
    if (Hub().user_activity_handlers.Dispatch(user_activity, is_launch))
      return true;

    if (![user_activity.activityType isEqualToString:NSUserActivityTypeBrowsingWeb])
      return false;

    NSURL* webpage_url = user_activity.webpageURL;
    if (!webpage_url)
      return false;

    NSString* scheme = webpage_url.scheme;
    NSString* absolute = webpage_url.absoluteString;
    if (!scheme || !absolute)
      return false;

    const char* scheme_utf8 = [scheme UTF8String];
    const char* absolute_utf8 = [absolute UTF8String];
    if (!scheme_utf8 || !absolute_utf8 ||
        !IsUniversalLinkUrl(std::string(scheme_utf8), std::string(absolute_utf8))) {
      return false;
    }

    return HandleOpenUrl(webpage_url, is_launch);
  }
}

void InstallNotificationCenterDelegateProxy() {
  @autoreleasepool {
    std::lock_guard<std::mutex> lock(ProxyMutex());
    UNUserNotificationCenter* center = [UNUserNotificationCenter currentNotificationCenter];
    if (!center)
      return;

    NativeApiNotificationCenterDelegateProxy* proxy = SharedNotificationProxy();
    id<UNUserNotificationCenterDelegate> current = center.delegate;
    if (current == proxy)
      return;

    // Preserve the host's existing delegate via a weak reference (no retain
    // cycle) and install our chaining proxy.
    [proxy setPreviousDelegate:current];
    center.delegate = proxy;
  }
}

void UninstallNotificationCenterDelegateProxy() {
  @autoreleasepool {
    std::lock_guard<std::mutex> lock(ProxyMutex());
    UNUserNotificationCenter* center = [UNUserNotificationCenter currentNotificationCenter];
    if (!center)
      return;

    NativeApiNotificationCenterDelegateProxy* proxy = SharedNotificationProxy();
    if (center.delegate == proxy) {
      center.delegate = [proxy previousDelegate];
    }
    [proxy setPreviousDelegate:nil];
  }
}

uint64_t AddUrlHandler(UrlHandler handler) {
  return Hub().url_handlers.Add(std::move(handler));
}

void RemoveUrlHandler(uint64_t token) {
  Hub().url_handlers.Remove(token);
}

uint64_t AddUserActivityHandler(UserActivityHandler handler) {
  return Hub().user_activity_handlers.Add(std::move(handler));
}

void RemoveUserActivityHandler(uint64_t token) {
  Hub().user_activity_handlers.Remove(token);
}

uint64_t AddNotificationCenterObserver(NotificationCenterObserver observer) {
  if (!observer.will_present && !observer.did_receive_response && !observer.open_settings)
    return 0;
  auto& hub = Hub();
  std::lock_guard<std::mutex> lock(hub.notification_mutex);
  const uint64_t token = ++hub.next_notification_token;
  hub.notification_observers.push_back(NotificationObserverEntry{
      token, std::make_shared<NotificationCenterObserver>(std::move(observer))});
  return token;
}

void RemoveNotificationCenterObserver(uint64_t token) {
  if (token == 0)
    return;
  std::shared_ptr<NotificationCenterObserver> removed;
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.notification_mutex);
    for (auto it = hub.notification_observers.begin(); it != hub.notification_observers.end(); ++it) {
      if (it->token == token) {
        removed = std::move(it->observer);
        hub.notification_observers.erase(it);
        break;
      }
    }
  }
}

bool DispatchToMain(std::function<void()> work) {
  return nativeapi::RunOnMainThread(std::move(work));
}

}  // namespace nativeapi::ios
