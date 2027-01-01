#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#include <dispatch/dispatch.h>

#include "../../protocol_handler_dispatch.h"
#include "ios_runtime.h"

// UIKit delivers custom-scheme URLs via openURL / scene URL contexts and HTTPS
// Universal Links via NSUserActivity (NSUserActivityTypeBrowsingWeb).
//
// Hosts forward those delegate callbacks into nativeapi::ios::HandleOpenUrl()
// and nativeapi::ios::HandleContinueUserActivity() (or the C bridge symbols
// below, or legacy nativeapi_protocol_handler_host_deliver). In addition,
// StartCapture() observes UIApplicationDidFinishLaunchingNotification so cold
// launch URLs and Universal Links present in launchOptions are captured
// automatically and deduplicated against any host delegate forwarding.

@interface NativeApiIosProtocolLaunchObserver : NSObject
- (void)handleDidFinishLaunching:(NSNotification*)notification;
@end

@implementation NativeApiIosProtocolLaunchObserver

- (void)handleDidFinishLaunching:(NSNotification*)notification {
  @autoreleasepool {
    NSDictionary* user_info = notification.userInfo;
    if (![user_info isKindOfClass:[NSDictionary class]])
      return;

    id launch_url = user_info[UIApplicationLaunchOptionsURLKey];
    if ([launch_url isKindOfClass:[NSURL class]]) {
      nativeapi::ios::HandleOpenUrl((NSURL*)launch_url, true);
    }

    id ua_dict = user_info[UIApplicationLaunchOptionsUserActivityDictionaryKey];
    if ([ua_dict isKindOfClass:[NSDictionary class]]) {
      id activity = ((NSDictionary*)ua_dict)[@"UIApplicationLaunchOptionsUserActivityKey"];
      if ([activity isKindOfClass:[NSUserActivity class]]) {
        nativeapi::ios::HandleContinueUserActivity((NSUserActivity*)activity, true);
      }
    }
  }
}

@end

namespace nativeapi::detail::protocol_platform {

namespace {

NativeApiIosProtocolLaunchObserver* g_launch_observer = nil;

void InstallLaunchObserverOnMainThread() {
  if (g_launch_observer)
    return;
  @autoreleasepool {
    NativeApiIosProtocolLaunchObserver* observer =
        [[NativeApiIosProtocolLaunchObserver alloc] init];
    g_launch_observer = observer;
    [[NSNotificationCenter defaultCenter]
        addObserver:observer
           selector:@selector(handleDidFinishLaunching:)
               name:UIApplicationDidFinishLaunchingNotification
             object:nil];
  }
}

}  // namespace

bool IsSupported() {
  return ProtocolHandlerDispatch::IsHostAttached();
}

void StartCapture() {
  if ([NSThread isMainThread]) {
    InstallLaunchObserverOnMainThread();
  } else {
    dispatch_async(dispatch_get_main_queue(), ^{
      InstallLaunchObserverOnMainThread();
    });
  }
}

bool Register(const std::string& scheme) {
  @autoreleasepool {
    NSArray* types = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"CFBundleURLTypes"];
    if (![types isKindOfClass:[NSArray class]])
      return false;
    NSString* wanted = [NSString stringWithUTF8String:scheme.c_str()];
    if (!wanted)
      return false;
    for (NSDictionary* type in types) {
      if (![type isKindOfClass:[NSDictionary class]])
        continue;
      NSArray* schemes = type[@"CFBundleURLSchemes"];
      if (![schemes isKindOfClass:[NSArray class]])
        continue;
      for (NSString* declared in schemes) {
        if ([declared isKindOfClass:[NSString class]] &&
            [declared caseInsensitiveCompare:wanted] == NSOrderedSame)
          return true;
      }
    }
    return false;
  }
}

std::optional<std::string> ReadLaunchUrl() {
  return std::nullopt;
}

}  // namespace nativeapi::detail::protocol_platform

extern "C" NATIVEAPI_HOST_EXPORT int nativeapi_ios_handle_open_url(void* ns_url, int is_launch) {
  if (!ns_url)
    return 0;
  @autoreleasepool {
    NSURL* url = (__bridge NSURL*)ns_url;
    if (![url isKindOfClass:[NSURL class]])
      return 0;
    return nativeapi::ios::HandleOpenUrl(url, is_launch != 0) ? 1 : 0;
  }
}

extern "C" NATIVEAPI_HOST_EXPORT int nativeapi_ios_handle_continue_user_activity(
    void* ns_user_activity,
    int is_launch) {
  if (!ns_user_activity)
    return 0;
  @autoreleasepool {
    NSUserActivity* activity = (__bridge NSUserActivity*)ns_user_activity;
    if (![activity isKindOfClass:[NSUserActivity class]])
      return 0;
    return nativeapi::ios::HandleContinueUserActivity(activity, is_launch != 0) ? 1 : 0;
  }
}
