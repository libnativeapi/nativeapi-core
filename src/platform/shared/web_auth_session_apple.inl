// Shared Objective-C++ implementation for iOS and macOS WebAuthSession.
// Included by platform/ios/web_auth_session_ios.mm and
// platform/macos/web_auth_session_macos.mm after defining:
//   ASPresentationAnchor ResolveWebAuthPresentationAnchor(
//       std::shared_ptr<nativeapi::Window> preferred_window);
//
// Compiles cleanly under both ARC (-fobjc-arc) and MRC (-fno-objc-arc).

#import <AuthenticationServices/AuthenticationServices.h>
#import <Foundation/Foundation.h>
#include <dispatch/dispatch.h>

#include <memory>
#include <mutex>
#include <string>
#include <utility>

#include "../../foundation/log.h"
#include "../../web_auth_session_dispatch.h"
#include "../../window.h"

#if __has_feature(objc_arc)
#define NATIVEAPI_WA_RETAIN(obj) (obj)
#define NATIVEAPI_WA_RELEASE(obj) \
  do {                            \
    (void)(obj);                  \
  } while (0)
#else
#define NATIVEAPI_WA_RETAIN(obj) [(obj) retain]
#define NATIVEAPI_WA_RELEASE(obj) [(obj) release]
#endif

API_AVAILABLE(ios(13.0), macos(10.15))
@interface NativeApiWebAuthPresentationProvider
    : NSObject <ASWebAuthenticationPresentationContextProviding>
@property(nonatomic, strong) NSHashTable* anchorTable;
- (instancetype)initWithAnchor:(ASPresentationAnchor)anchor;
@end

@implementation NativeApiWebAuthPresentationProvider

- (instancetype)initWithAnchor:(ASPresentationAnchor)anchor {
  self = [super init];
  if (self) {
    self.anchorTable = [NSHashTable weakObjectsHashTable];
    if (anchor) {
      [self.anchorTable addObject:anchor];
    }
  }
  return self;
}

#if !__has_feature(objc_arc)
- (void)dealloc {
  [_anchorTable release];
  [super dealloc];
}
#endif

- (ASPresentationAnchor)presentationAnchorForWebAuthenticationSession:
    (ASWebAuthenticationSession*)session {
  (void)session;
  @synchronized(self) {
    ASPresentationAnchor anchor = (ASPresentationAnchor)self.anchorTable.anyObject;
    if (anchor) {
      return anchor;
    }
  }
  return ResolveWebAuthPresentationAnchor(nullptr);
}

@end

namespace nativeapi::detail::web_auth_platform {
namespace {

struct AppleSessionHolder {
  std::mutex mutex;
  ASWebAuthenticationSession* session API_AVAILABLE(ios(12.0), macos(10.15)) = nil;
  NativeApiWebAuthPresentationProvider* provider API_AVAILABLE(ios(13.0), macos(10.15)) = nil;

  void ClearOnMainThread(bool should_cancel) {
    ASWebAuthenticationSession* sess = nil;
    NativeApiWebAuthPresentationProvider* prov = nil;
    {
      std::lock_guard<std::mutex> lock(mutex);
      sess = session;
      prov = provider;
      session = nil;
      provider = nil;
    }
    if (!sess && !prov) {
      return;
    }
    auto release_block = ^{
      @autoreleasepool {
        if (should_cancel && sess) {
          [sess cancel];
        }
        NATIVEAPI_WA_RELEASE(sess);
        NATIVEAPI_WA_RELEASE(prov);
      }
    };
    if ([NSThread isMainThread]) {
      release_block();
    } else {
      dispatch_async(dispatch_get_main_queue(), release_block);
    }
  }

  ~AppleSessionHolder() { ClearOnMainThread(false); }
};

void RunSyncOnMainQueue(const std::function<void()>& fn) {
  if ([NSThread isMainThread]) {
    fn();
  } else {
    dispatch_sync(dispatch_get_main_queue(), ^{
      fn();
    });
  }
}

WebAuthResult MapAppleAuthResult(NSURL* callback_url, NSError* error) {
  WebAuthResult result;
  if (callback_url) {
    NSString* abs = callback_url.absoluteString;
    if (abs && abs.length > 0) {
      result.status = WebAuthStatus::Completed;
      result.callback_url = std::string(abs.UTF8String);
      return result;
    }
  }

  if (error) {
    NSString* desc = error.localizedDescription;
    if (desc && desc.length > 0) {
      result.error_message = std::string(desc.UTF8String);
    }
    if ([error.domain isEqualToString:ASWebAuthenticationSessionErrorDomain]) {
      switch (error.code) {
        case ASWebAuthenticationSessionErrorCodeCanceledLogin:
          result.status = WebAuthStatus::UserCanceled;
          if (result.error_message.empty()) {
            result.error_message = "User canceled authentication.";
          }
          return result;
        case ASWebAuthenticationSessionErrorCodePresentationContextNotProvided:
        case ASWebAuthenticationSessionErrorCodePresentationContextInvalid:
          result.status = WebAuthStatus::PresentationContextMissing;
          if (result.error_message.empty()) {
            result.error_message = "Presentation context was missing or invalid.";
          }
          return result;
        default:
          break;
      }
    }
    result.status = WebAuthStatus::Failed;
    if (result.error_message.empty()) {
      result.error_message = "ASWebAuthenticationSession failed.";
    }
    return result;
  }

  result.status = WebAuthStatus::Failed;
  result.error_message = "ASWebAuthenticationSession ended without callback URL or error.";
  return result;
}

}  // namespace

bool IsSupported() {
  if (@available(iOS 12.0, macOS 10.15, *)) {
    return true;
  }
  return false;
}

bool IsEphemeralSupported() {
  if (@available(iOS 13.0, macOS 10.15, *)) {
    return true;
  }
  return false;
}

bool Start(const WebAuthStartRequest& request,
           std::shared_ptr<WebAuthActiveRun> run,
           WebAuthResult& sync_failure_result) {
  if (@available(iOS 12.0, macOS 10.15, *)) {
    bool started = false;
    RunSyncOnMainQueue([&] {
      @autoreleasepool {
        NSString* ns_auth_url = [NSString stringWithUTF8String:request.auth_url.c_str()];
        NSURL* url = ns_auth_url ? [NSURL URLWithString:ns_auth_url] : nil;
        if (!url) {
          sync_failure_result.status = WebAuthStatus::InvalidUrl;
          sync_failure_result.error_message = "Failed to construct NSURL from auth_url.";
          return;
        }

        ASPresentationAnchor anchor = nil;
        if (@available(iOS 13.0, macOS 10.15, *)) {
          anchor = ResolveWebAuthPresentationAnchor(request.parent_window);
          if (!anchor) {
            sync_failure_result.status = WebAuthStatus::PresentationContextMissing;
            sync_failure_result.error_message =
                "No visible presentation window is available for ASWebAuthenticationSession.";
            return;
          }
        }

        auto holder = std::make_shared<AppleSessionHolder>();
        auto completion = ^(NSURL* callback_url, NSError* error) {
          @autoreleasepool {
            WebAuthResult result = MapAppleAuthResult(callback_url, error);
            holder->ClearOnMainThread(false);
            run->Complete(std::move(result), /*invoke_platform_cancel=*/false,
                          /*prefer_async_delivery=*/true);
          }
        };

        ASWebAuthenticationSession* session = nil;
        if (request.callback_target.UseHttpsTarget()) {
          if (@available(iOS 17.4, macOS 14.4, *)) {
            NSString* ns_host =
                [NSString stringWithUTF8String:request.callback_target.https_host.c_str()];
            const std::string effective_path = request.callback_target.https_path.empty()
                                                   ? "/"
                                                   : request.callback_target.https_path;
            NSString* ns_path = [NSString stringWithUTF8String:effective_path.c_str()];
            if (!ns_host || !ns_path) {
              sync_failure_result.status = WebAuthStatus::InvalidUrl;
              sync_failure_result.error_message = "Invalid HTTPS callback host or path.";
              return;
            }
            ASWebAuthenticationSessionCallback* cb =
                [ASWebAuthenticationSessionCallback callbackWithHTTPSHost:ns_host path:ns_path];
            session = [[ASWebAuthenticationSession alloc] initWithURL:url
                                                             callback:cb
                                                    completionHandler:completion];
          } else if (!request.callback_target.custom_scheme.empty()) {
            NSString* ns_scheme =
                [NSString stringWithUTF8String:request.callback_target.custom_scheme.c_str()];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            session = [[ASWebAuthenticationSession alloc] initWithURL:url
                                                    callbackURLScheme:ns_scheme
                                                    completionHandler:completion];
#pragma clang diagnostic pop
          } else {
            sync_failure_result.status = WebAuthStatus::Failed;
            sync_failure_result.error_message =
                "HTTPS callback targets require iOS 17.4+ or macOS 14.4+.";
            return;
          }
        } else {
          NSString* ns_scheme =
              [NSString stringWithUTF8String:request.callback_target.custom_scheme.c_str()];
          if (!ns_scheme || ns_scheme.length == 0) {
            sync_failure_result.status = WebAuthStatus::InvalidUrl;
            sync_failure_result.error_message = "Invalid callback_scheme.";
            return;
          }
          if (@available(iOS 17.4, macOS 14.4, *)) {
            ASWebAuthenticationSessionCallback* cb =
                [ASWebAuthenticationSessionCallback callbackWithCustomScheme:ns_scheme];
            session = [[ASWebAuthenticationSession alloc] initWithURL:url
                                                             callback:cb
                                                    completionHandler:completion];
          } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            session = [[ASWebAuthenticationSession alloc] initWithURL:url
                                                    callbackURLScheme:ns_scheme
                                                    completionHandler:completion];
#pragma clang diagnostic pop
          }
        }

        if (!session) {
          sync_failure_result.status = WebAuthStatus::Failed;
          sync_failure_result.error_message = "Failed to initialize ASWebAuthenticationSession.";
          return;
        }

        NativeApiWebAuthPresentationProvider* provider = nil;
        if (@available(iOS 13.0, macOS 10.15, *)) {
          provider = [[NativeApiWebAuthPresentationProvider alloc] initWithAnchor:anchor];
          session.presentationContextProvider = provider;
          session.prefersEphemeralWebBrowserSession = request.prefers_ephemeral ? YES : NO;
        }

        {
          std::lock_guard<std::mutex> lock(holder->mutex);
          // Ownership of alloc/init objects transfers directly to holder (ARC retains,
          // MRC already has +1 from alloc/init).
          holder->session = session;
          holder->provider = provider;
        }

        run->SetPlatformCancel([holder]() { holder->ClearOnMainThread(true); });

        const BOOL ok = [session start];
        if (!ok) {
          NATIVEAPI_LOG_WARN("WebAuthSession", "-[ASWebAuthenticationSession start] returned NO");
          holder->ClearOnMainThread(false);
          sync_failure_result.status = WebAuthStatus::Failed;
          sync_failure_result.error_message = "ASWebAuthenticationSession failed to start.";
          return;
        }
        started = true;
      }
    });
    return started;
  }

  sync_failure_result.status = WebAuthStatus::BrowserUnavailable;
  sync_failure_result.error_message = "ASWebAuthenticationSession requires iOS 12+ or macOS 10.15+.";
  return false;
}

}  // namespace nativeapi::detail::web_auth_platform

#undef NATIVEAPI_WA_RETAIN
#undef NATIVEAPI_WA_RELEASE
