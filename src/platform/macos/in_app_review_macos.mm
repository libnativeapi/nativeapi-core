#import <Cocoa/Cocoa.h>
#import <Foundation/Foundation.h>
#import <StoreKit/StoreKit.h>

#include <dispatch/dispatch.h>
#include <memory>
#include <utility>

#include "../../foundation/log.h"
#include "../../in_app_review.h"
#include "../in_app_review_utils.h"

asm(".linker_option \"-framework\", \"StoreKit\"");

namespace nativeapi {
namespace {

void RunOnMainQueue(std::function<void()> work) {
  if ([NSThread isMainThread]) {
    work();
    return;
  }
  auto task = std::make_shared<std::function<void()>>(std::move(work));
  dispatch_async(dispatch_get_main_queue(), ^{
    (*task)();
  });
}

}  // namespace

class InAppReview::Impl {
 public:
  void RequestReview(std::function<void(bool)> callback) {
    auto once = std::make_shared<detail::in_app_review::OnceCallback>(std::move(callback));
    RunOnMainQueue([once]() {
      @autoreleasepool {
        if (@available(macOS 10.14, *)) {
          @try {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            [SKStoreReviewController requestReview];
#pragma clang diagnostic pop
            once->Resolve(true);
            return;
          } @catch (NSException* exception) {
            NATIVEAPI_LOG_WARN(
                "InAppReview",
                "SKStoreReviewController requestReview threw: "
                    << (exception.reason ? [exception.reason UTF8String] : "unknown"));
            once->Resolve(false);
            return;
          }
        }
        once->Resolve(false);
      }
    });
  }

  void OpenStoreListing(const std::string& app_id, std::function<void(bool)> callback) {
    const std::string url = detail::in_app_review::BuildAppleStoreListingUrl(app_id);
    if (url.empty()) {
      NATIVEAPI_LOG_WARN("InAppReview", "Invalid macOS App Store ID");
      detail::in_app_review::InvokeCallback(std::move(callback), false);
      return;
    }

    auto once = std::make_shared<detail::in_app_review::OnceCallback>(std::move(callback));
    RunOnMainQueue([url, once]() {
      @autoreleasepool {
        NSString* ns_url = [NSString stringWithUTF8String:url.c_str()];
        NSURL* target = ns_url ? [NSURL URLWithString:ns_url] : nil;
        if (!target) {
          NATIVEAPI_LOG_WARN("InAppReview", "Failed to construct NSURL for App Store listing");
          once->Resolve(false);
          return;
        }
        const BOOL opened = [[NSWorkspace sharedWorkspace] openURL:target];
        if (!opened) {
          NATIVEAPI_LOG_WARN("InAppReview", "NSWorkspace failed to open App Store listing URL");
        }
        once->Resolve(opened == YES);
      }
    });
  }
};

InAppReview::InAppReview() : pimpl_(std::make_unique<Impl>()) {}

InAppReview::~InAppReview() = default;

bool InAppReview::IsSupported() {
  if (@available(macOS 10.14, *)) {
    return true;
  }
  return false;
}

void InAppReview::RequestReview(std::function<void(bool)> callback) {
  pimpl_->RequestReview(std::move(callback));
}

void InAppReview::OpenStoreListing(const std::string& app_id, std::function<void(bool)> callback) {
  pimpl_->OpenStoreListing(app_id, std::move(callback));
}

}  // namespace nativeapi
