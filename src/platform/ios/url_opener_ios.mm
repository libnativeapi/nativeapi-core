#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#include <dispatch/dispatch.h>

#include "../../foundation/log.h"
#include "../../url_opener.h"

namespace nativeapi {
namespace {

NSURL* ParseIosUrl(const std::string& url) {
  NSString* ns_url = [NSString stringWithUTF8String:url.c_str()];
  if (!ns_url) {
    return nil;
  }

  NSURL* target = [NSURL URLWithString:ns_url];
  if (target) {
    return target;
  }

  NSMutableCharacterSet* allowed =
      [[NSCharacterSet URLFragmentAllowedCharacterSet] mutableCopy];
  [allowed addCharactersInString:@"%#[]"];
  NSString* encoded = [ns_url stringByAddingPercentEncodingWithAllowedCharacters:allowed];
#if !__has_feature(objc_arc)
  [allowed release];
#endif
  if (!encoded) {
    return nil;
  }
  return [NSURL URLWithString:encoded];
}

UrlOpenResult LaunchUrlOnMainThread(const std::string& url) {
  @autoreleasepool {
    UIApplication* app = [UIApplication sharedApplication];
    if (!app) {
      UrlOpenResult result;
      result.success = false;
      result.error_code = UrlOpenErrorCode::kInvocationFailed;
      result.error_message = "UIApplication is unavailable.";
      return result;
    }

    NSURL* target = ParseIosUrl(url);
    if (!target) {
      UrlOpenResult result;
      result.success = false;
      result.error_code = UrlOpenErrorCode::kInvocationFailed;
      result.error_message = "Failed to parse URL.";
      return result;
    }

    if (![app canOpenURL:target]) {
      UrlOpenResult result;
      result.success = false;
      result.error_code = UrlOpenErrorCode::kInvocationFailed;
      result.error_message = "No handler available for URL.";
      return result;
    }

    if (@available(iOS 10.0, *)) {
      // UIKit delivers completion on the main queue. Waiting here would block
      // that queue, even when Open was called from a worker via dispatch_sync.
      [app openURL:target
                    options:@{}
          completionHandler:^(BOOL success) {
            if (!success) {
              NATIVEAPI_LOG_WARN("UrlOpener", "UIApplication openURL failed after submission");
            }
          }];
      UrlOpenResult result;
      result.success = true;
      result.error_code = UrlOpenErrorCode::kNone;
      return result;
    }

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const BOOL opened = [app openURL:target];
#pragma clang diagnostic pop
    if (!opened) {
      NATIVEAPI_LOG_WARN("UrlOpener", "UIApplication openURL failed");
      UrlOpenResult result;
      result.success = false;
      result.error_code = UrlOpenErrorCode::kInvocationFailed;
      result.error_message = "UIApplication failed to open URL.";
      return result;
    }
    UrlOpenResult result;
    result.success = true;
    result.error_code = UrlOpenErrorCode::kNone;
    return result;
  }
}

UrlOpenResult LaunchUrl(const std::string& url) {
  if ([NSThread isMainThread]) {
    return LaunchUrlOnMainThread(url);
  }

  __block UrlOpenResult outcome;
  dispatch_sync(dispatch_get_main_queue(), ^{
    outcome = LaunchUrlOnMainThread(url);
  });
  return outcome;
}

class IosUrlOpenerImpl final : public UrlOpener::Impl {
 public:
  bool IsSupported() const override { return true; }

  bool CanOpen(const std::string& url) const override {
    auto probe = ^bool {
      @autoreleasepool {
        NSURL* target = ParseIosUrl(url);
        return target && [[UIApplication sharedApplication] canOpenURL:target];
      }
    };
    if ([NSThread isMainThread]) {
      return probe();
    }
    __block bool available = false;
    dispatch_sync(dispatch_get_main_queue(), ^{
      available = probe();
    });
    return available;
  }

  UrlOpenResult Open(const std::string& url) const override {
    return LaunchUrl(url);
  }
};

}  // namespace

UrlOpener::UrlOpener() : pimpl_(std::make_unique<IosUrlOpenerImpl>()) {}

UrlOpener::~UrlOpener() = default;

}  // namespace nativeapi
