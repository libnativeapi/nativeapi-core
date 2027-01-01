#import <Foundation/Foundation.h>
#import <StoreKit/StoreKit.h>
#import <UIKit/UIKit.h>

#include <memory>
#include <utility>

#include "../../foundation/log.h"
#include "../../in_app_review.h"
#include "../in_app_review_utils.h"
#include "ios_runtime.h"

asm(".linker_option \"-framework\", \"StoreKit\"");

namespace nativeapi {
namespace {

void RunOnIosMainThread(std::function<void()> work) {
  if ([NSThread isMainThread]) {
    work();
    return;
  }
  ios::DispatchToMain(std::move(work));
}

API_AVAILABLE(ios(13.0))
UIWindowScene* ResolveActiveWindowScene() {
  UIWindow* key_window = ios::GetActiveKeyWindow();
  if (key_window && key_window.windowScene) {
    return key_window.windowScene;
  }

  UIApplication* app = [UIApplication sharedApplication];
  if (!app) {
    return nil;
  }
  UIWindowScene* fallback_inactive = nil;
  for (UIScene* scene in app.connectedScenes) {
    if (![scene isKindOfClass:[UIWindowScene class]]) {
      continue;
    }
    UIWindowScene* window_scene = (UIWindowScene*)scene;
    if (window_scene.activationState == UISceneActivationStateForegroundActive) {
      return window_scene;
    }
    if (!fallback_inactive &&
        window_scene.activationState == UISceneActivationStateForegroundInactive) {
      fallback_inactive = window_scene;
    }
  }
  return fallback_inactive;
}

}  // namespace

class InAppReview::Impl {
 public:
  void RequestReview(std::function<void(bool)> callback) {
    auto once = std::make_shared<detail::in_app_review::OnceCallback>(std::move(callback));
    RunOnIosMainThread([once]() {
      @autoreleasepool {
        @try {
          if (@available(iOS 14.0, *)) {
            UIWindowScene* scene = ResolveActiveWindowScene();
            if (!scene) {
              NATIVEAPI_LOG_WARN("InAppReview",
                                 "No active UIWindowScene available for SKStoreReviewController");
              once->Resolve(false);
              return;
            }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            [SKStoreReviewController requestReviewInScene:scene];
#pragma clang diagnostic pop
            once->Resolve(true);
            return;
          }
          if (@available(iOS 10.3, *)) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            [SKStoreReviewController requestReview];
#pragma clang diagnostic pop
            once->Resolve(true);
            return;
          }
          once->Resolve(false);
        } @catch (NSException* exception) {
          NATIVEAPI_LOG_WARN(
              "InAppReview",
              "SKStoreReviewController threw: "
                  << (exception.reason ? [exception.reason UTF8String] : "unknown"));
          once->Resolve(false);
        }
      }
    });
  }

  void OpenStoreListing(const std::string& app_id, std::function<void(bool)> callback) {
    const std::string url = detail::in_app_review::BuildAppleStoreListingUrl(app_id);
    if (url.empty()) {
      NATIVEAPI_LOG_WARN("InAppReview", "Invalid iOS App Store ID");
      detail::in_app_review::InvokeCallback(std::move(callback), false);
      return;
    }

    auto once = std::make_shared<detail::in_app_review::OnceCallback>(std::move(callback));
    RunOnIosMainThread([url, once]() {
      @autoreleasepool {
        UIApplication* app = [UIApplication sharedApplication];
        NSString* ns_url = [NSString stringWithUTF8String:url.c_str()];
        NSURL* target = ns_url ? [NSURL URLWithString:ns_url] : nil;
        if (!app || !target) {
          NATIVEAPI_LOG_WARN("InAppReview", "Failed to prepare iOS App Store listing URL");
          once->Resolve(false);
          return;
        }
        if (@available(iOS 10.0, *)) {
          [app openURL:target
                         options:@{}
               completionHandler:^(BOOL success) {
                 if (!success) {
                   NATIVEAPI_LOG_WARN("InAppReview",
                                      "UIApplication openURL failed for App Store listing");
                 }
                 once->Resolve(success == YES);
               }];
          return;
        }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        const BOOL opened = [app openURL:target];
#pragma clang diagnostic pop
        once->Resolve(opened == YES);
      }
    });
  }
};

InAppReview::InAppReview() : pimpl_(std::make_unique<Impl>()) {}

InAppReview::~InAppReview() = default;

bool InAppReview::IsSupported() {
  if (@available(iOS 10.3, *)) {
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
