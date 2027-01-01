#pragma once

// Private iOS platform runtime seam. Never included in API_HEADERS or C ABI.
#include <cstdint>
#include <functional>
#include <memory>

#ifdef __OBJC__
#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <UserNotifications/UserNotifications.h>
#endif

namespace nativeapi {
class Window;
}  // namespace nativeapi

namespace nativeapi::ios {

#ifdef __OBJC__
// Resolves the best visible key UIWindow across connected UIWindowScenes
// (preferring ForegroundActive > ForegroundInactive > Background and normal
// window level). If `preferred_window` wraps a visible UIWindow with a root
// view controller in an attached scene, it is returned directly.
// Must be called on the main thread.
UIWindow* GetActiveKeyWindow(std::shared_ptr<Window> preferred_window = nullptr);

// Resolves the top-most visible UIViewController suitable as a modal
// presentation anchor for `preferred_window` (or the active key window).
// Follows presentedViewController chains and unwraps UITabBarController,
// UINavigationController, and UISplitViewController while skipping view
// controllers that are currently being dismissed or detached from the window
// hierarchy. Must be called on the main thread.
UIViewController* GetTopPresentingViewController(
    std::shared_ptr<Window> preferred_window = nullptr);

// Routes an inbound custom-scheme or web URL from AppDelegate/SceneDelegate
// (launch options / connection options with is_launch=true; openURL /
// openURLContexts with is_launch=false). Registered UrlHandlers run first; if
// none claims the URL, it is forwarded to ProtocolHandlerDispatch.
bool HandleOpenUrl(NSURL* url, bool is_launch);

// Routes an inbound NSUserActivity from AppDelegate/SceneDelegate
// (application:continueUserActivity:restorationHandler: or
// scene:continueUserActivity:). Registered UserActivityHandlers run first;
// NSUserActivityTypeBrowsingWeb activities with an http/https webpageURL are
// routed through HandleOpenUrl() as Universal Links.
bool HandleContinueUserActivity(NSUserActivity* user_activity, bool is_launch);

// Installs a singleton UNUserNotificationCenterDelegate proxy that weakly
// retains any existing host delegate and chains unhandled callbacks to it.
// Safe to call multiple times (idempotent).
void InstallNotificationCenterDelegateProxy();

// Restores the previously installed host delegate if it is still alive and the
// proxy is currently active. Primarily used for teardown and tests.
void UninstallNotificationCenterDelegateProxy();

// Optional URL / NSUserActivity interception hooks (e.g. WebAuthSession or
// host plugins). Handlers run in registration order; returning true claims the
// event and prevents fallback routing.
using UrlHandler = std::function<bool(NSURL* url, bool is_launch)>;
uint64_t AddUrlHandler(UrlHandler handler);
void RemoveUrlHandler(uint64_t token);

using UserActivityHandler =
    std::function<bool(NSUserActivity* user_activity, bool is_launch)>;
uint64_t AddUserActivityHandler(UserActivityHandler handler);
void RemoveUserActivityHandler(uint64_t token);

// Notification center observer hooks invoked by the installed delegate proxy
// before forwarding to the host's previous delegate.
// A will_present handler returns true iff it handled the notification and
// invoked `completion`.
using NotificationWillPresentHandler = std::function<bool(
    UNUserNotificationCenter* center,
    UNNotification* notification,
    void (^completion)(UNNotificationPresentationOptions))>;

// A did_receive_response handler returns true iff it handled the response and
// invoked `completion`.
using NotificationResponseHandler = std::function<bool(
    UNUserNotificationCenter* center,
    UNNotificationResponse* response,
    void (^completion)(void))>;

// An open_settings handler returns true iff it handled the request.
using NotificationOpenSettingsHandler =
    std::function<bool(UNUserNotificationCenter* center, UNNotification* notification)>;

struct NotificationCenterObserver {
  NotificationWillPresentHandler will_present;
  NotificationResponseHandler did_receive_response;
  NotificationOpenSettingsHandler open_settings;
};

uint64_t AddNotificationCenterObserver(NotificationCenterObserver observer);
void RemoveNotificationCenterObserver(uint64_t token);
#endif  // __OBJC__

// Posts `work` asynchronously onto the iOS main queue.
bool DispatchToMain(std::function<void()> work);

}  // namespace nativeapi::ios
