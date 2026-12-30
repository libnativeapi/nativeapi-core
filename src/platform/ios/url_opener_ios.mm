#import <CoreFoundation/CoreFoundation.h>
#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#include <dispatch/dispatch.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../url_opener.h"
#include "../shared/protocol_link_utils.h"

namespace nativeapi {
namespace {

UrlOpenResult Failure(const std::string& message) {
  UrlOpenResult result;
  result.success = false;
  result.error_code = UrlOpenErrorCode::kInvocationFailed;
  result.error_message = message;
  return result;
}

UrlOpenResult Success() {
  UrlOpenResult result;
  result.success = true;
  result.error_code = UrlOpenErrorCode::kNone;
  return result;
}

NSURL* ParseUrl(const std::string& raw_url, UrlOpenResult& error_out) {
  const std::string trimmed = detail::TrimUri(raw_url);
  NSString* ns_url = [NSString stringWithUTF8String:trimmed.c_str()];
  if (!ns_url) {
    error_out = Failure("Failed to build NSURL from UTF-8 input.");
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
  if (encoded) {
    target = [NSURL URLWithString:encoded];
  }
  if (!target) {
    error_out = Failure("Failed to parse URL.");
    return nil;
  }
  return target;
}

struct AsyncOpenState {
  std::atomic<bool> completed{false};
  std::function<void(const UrlOpenResult&)> callback;

  void Complete(UrlOpenResult result) {
    if (completed.exchange(true, std::memory_order_acq_rel))
      return;
    auto cb = std::move(callback);
    callback = {};
    if (!cb)
      return;
    try {
      cb(result);
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_ERROR("UrlOpener", "OpenAsync callback threw: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_ERROR("UrlOpener", "OpenAsync callback threw an unknown exception");
    }
  }
};

// Must be called on the UIKit main thread. Invokes state->Complete() exactly
// once on the main queue without blocking or pumping a nested CFRunLoop.
void StartOpenOnMainThread(const std::string& url, const std::shared_ptr<AsyncOpenState>& state) {
  @autoreleasepool {
    @try {
      UIApplication* app = [UIApplication sharedApplication];
      if (!app) {
        state->Complete(Failure("UIApplication is unavailable."));
        return;
      }

      UrlOpenResult parse_error;
      NSURL* target = ParseUrl(url, parse_error);
      if (!target) {
        state->Complete(std::move(parse_error));
        return;
      }

      if (@available(iOS 10.0, *)) {
        [app openURL:target
                      options:@{}
            completionHandler:^(BOOL opened) {
              UrlOpenResult outcome =
                  opened ? Success() : Failure("UIApplication failed to open URL.");
              if (!opened) {
                NATIVEAPI_LOG_WARN("UrlOpener", "UIApplication openURL failed");
              }
              if ([NSThread isMainThread]) {
                state->Complete(std::move(outcome));
              } else {
                dispatch_async(dispatch_get_main_queue(), ^{
                  state->Complete(outcome);
                });
              }
            }];
        return;
      }

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      const BOOL opened = [app openURL:target];
#pragma clang diagnostic pop
      if (!opened) {
        NATIVEAPI_LOG_WARN("UrlOpener", "UIApplication openURL failed");
        state->Complete(Failure("UIApplication failed to open URL."));
        return;
      }
      state->Complete(Success());
    } @catch (NSException* exception) {
      const char* reason = exception.reason ? [exception.reason UTF8String] : "unknown";
      NATIVEAPI_LOG_ERROR("UrlOpener", "Exception opening URL: " << reason);
      state->Complete(Failure(std::string("UIApplication openURL threw: ") + reason));
    }
  }
}

struct SyncWaitState {
  std::mutex mutex;
  std::condition_variable cv;
  bool done = false;
  UrlOpenResult result = Failure("Timed out waiting for openURL completion.");
};

UrlOpenResult LaunchUrlSync(const std::string& url) {
  auto wait_state = std::make_shared<SyncWaitState>();
  auto async_state = std::make_shared<AsyncOpenState>();
  async_state->callback = [wait_state](const UrlOpenResult& result) {
    {
      std::lock_guard<std::mutex> lock(wait_state->mutex);
      wait_state->result = result;
      wait_state->done = true;
    }
    wait_state->cv.notify_all();
  };

  if ([NSThread isMainThread]) {
    StartOpenOnMainThread(url, async_state);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (std::chrono::steady_clock::now() < deadline) {
      {
        std::lock_guard<std::mutex> lock(wait_state->mutex);
        if (wait_state->done)
          return wait_state->result;
      }
      CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
    }
    std::lock_guard<std::mutex> lock(wait_state->mutex);
    if (wait_state->done)
      return wait_state->result;
    NATIVEAPI_LOG_WARN("UrlOpener", "Timed out waiting for UIApplication openURL completion");
    return Failure("Timed out waiting for openURL completion.");
  }

  dispatch_async(dispatch_get_main_queue(), ^{
    StartOpenOnMainThread(url, async_state);
  });

  std::unique_lock<std::mutex> lock(wait_state->mutex);
  if (!wait_state->cv.wait_for(lock, std::chrono::seconds(3), [&] { return wait_state->done; })) {
    NATIVEAPI_LOG_WARN("UrlOpener", "Timed out waiting for UIApplication openURL completion");
    return Failure("Timed out waiting for openURL completion.");
  }
  return wait_state->result;
}

class IosUrlOpenerImpl final : public UrlOpener::Impl {
 public:
  bool IsSupported() const override { return true; }

  bool CanOpen(const std::string& url) const override {
    auto probe = [&url]() -> bool {
      @autoreleasepool {
        UrlOpenResult ignored;
        NSURL* target = ParseUrl(url, ignored);
        if (!target)
          return false;
        UIApplication* app = [UIApplication sharedApplication];
        if (!app)
          return false;
        return [app canOpenURL:target] == YES;
      }
    };

    if ([NSThread isMainThread]) {
      return probe();
    }
    __block bool result = false;
    dispatch_sync(dispatch_get_main_queue(), ^{
      result = probe();
    });
    return result;
  }

  UrlOpenResult Open(const std::string& url) const override { return LaunchUrlSync(url); }

  void OpenAsync(const std::string& url,
                 std::function<void(const UrlOpenResult&)> callback) const override {
    auto state = std::make_shared<AsyncOpenState>();
    state->callback = std::move(callback);

    if (!RunOnMainThread([url, state] { StartOpenOnMainThread(url, state); })) {
      dispatch_async(dispatch_get_main_queue(), ^{
        StartOpenOnMainThread(url, state);
      });
    }
  }
};

}  // namespace

UrlOpener::UrlOpener() : pimpl_(std::make_unique<IosUrlOpenerImpl>()) {}

UrlOpener::~UrlOpener() = default;

}  // namespace nativeapi
