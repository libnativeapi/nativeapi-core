#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#include <string>
#include "../../application.h"
#include "../../window_manager.h"

namespace nativeapi {

bool Application::IsRunning() const {
  return [UIApplication sharedApplication] != nil;
}

bool Application::IsSingleInstance() const {
  return true;  // iOS apps are always single instance
}

bool Application::IsActive() const {
  __block bool active = false;
  auto read_active = ^{
    UIApplication* app = [UIApplication sharedApplication];
    active = app != nil && app.applicationState == UIApplicationStateActive;
  };
  if ([NSThread isMainThread]) {
    read_active();
  } else {
    dispatch_sync(dispatch_get_main_queue(), read_active);
  }
  return active;
}

namespace {
struct IosApplicationObservers {
  id became_active = nil;
  id resigned_active = nil;
};

IosApplicationObservers& AppObservers() {
  static auto* observers = new IosApplicationObservers;
  return *observers;
}
}  // namespace

void Application::StartEventListening() {
  auto& obs = AppObservers();
  if (obs.became_active || obs.resigned_active) {
    return;
  }
  NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
  auto on_active = CreateGuardedCallback<>(std::function<void()>([this]() {
    Emit<ApplicationActivatedEvent>();
  }));
  auto on_resign = CreateGuardedCallback<>(std::function<void()>([this]() {
    Emit<ApplicationDeactivatedEvent>();
  }));
  obs.became_active = [center addObserverForName:UIApplicationDidBecomeActiveNotification
                                          object:nil
                                           queue:[NSOperationQueue mainQueue]
                                      usingBlock:^(NSNotification*) {
                                        on_active();
                                      }];
  obs.resigned_active = [center addObserverForName:UIApplicationWillResignActiveNotification
                                            object:nil
                                             queue:[NSOperationQueue mainQueue]
                                        usingBlock:^(NSNotification*) {
                                          on_resign();
                                        }];
#if !__has_feature(objc_arc)
  [obs.became_active retain];
  [obs.resigned_active retain];
#endif
}

void Application::StopEventListening() {
  auto& obs = AppObservers();
  NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
  if (obs.became_active) {
    [center removeObserver:obs.became_active];
#if !__has_feature(objc_arc)
    [obs.became_active release];
#endif
    obs.became_active = nil;
  }
  if (obs.resigned_active) {
    [center removeObserver:obs.resigned_active];
#if !__has_feature(objc_arc)
    [obs.resigned_active release];
#endif
    obs.resigned_active = nil;
  }
}

Brightness Application::GetSystemBrightness() const {
  if (@available(iOS 13.0, *)) {
    UIUserInterfaceStyle style = UIScreen.mainScreen.traitCollection.userInterfaceStyle;
    if (style == UIUserInterfaceStyleDark)
      return Brightness::Dark;
    if (style == UIUserInterfaceStyleLight)
      return Brightness::Light;
  }
  return Brightness::System;
}

#define NATIVEAPI_APPLICATION_CUSTOM_RUNNING
#define NATIVEAPI_APPLICATION_CUSTOM_SINGLE_INSTANCE
#define NATIVEAPI_APPLICATION_CUSTOM_ACTIVE
#define NATIVEAPI_APPLICATION_CUSTOM_EVENTS
#define NATIVEAPI_APPLICATION_CUSTOM_SYSTEM_BRIGHTNESS
#include "../shared/stubs/application_noop.inl"

}  // namespace nativeapi
