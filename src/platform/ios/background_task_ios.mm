#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

#include "../../background_task.h"
#include "../../foundation/log.h"
#include "../shared/background_task_registry.h"

namespace nativeapi {
namespace {

constexpr double kUnrestrictedThresholdSeconds = 1e9;

void ReleaseNativeTask(UIBackgroundTaskIdentifier native_id) {
  if (native_id == UIBackgroundTaskInvalid) {
    return;
  }
  @autoreleasepool {
    UIApplication* app = [UIApplication sharedApplication];
    if (app != nil) {
      [app endBackgroundTask:native_id];
    }
  }
}

struct IosSharedState {
  detail::BackgroundTaskRegistry<UIBackgroundTaskIdentifier> registry;
};

}  // namespace

class BackgroundTaskManager::Impl {
 public:
  Impl() : state_(std::make_shared<IosSharedState>()) {}

  ~Impl() {
    state_->registry.ClearAll([](UIBackgroundTaskIdentifier native_id) {
      ReleaseNativeTask(native_id);
    });
  }

  static bool IsSupported() { return true; }

  BackgroundTaskId BeginTask(const std::string& reason, std::function<void()> on_expiration) {
    @autoreleasepool {
      UIApplication* app = [UIApplication sharedApplication];
      if (app == nil) {
        return 0;
      }

      const BackgroundTaskId task_id = state_->registry.Reserve(std::move(on_expiration));
      std::weak_ptr<IosSharedState> weak_state = state_;

      NSString* ns_name = nil;
      if (!reason.empty()) {
        ns_name = [NSString stringWithUTF8String:reason.c_str()];
      }

      UIBackgroundTaskIdentifier native_id = [app
          beginBackgroundTaskWithName:ns_name
                    expirationHandler:^{
                      // UIKit invokes expirationHandler on the main thread.
                      // Expire() runs on_expiration, immediately destroys the
                      // std::function, and unconditionally ends the native
                      // UIBackgroundTaskIdentifier even if on_expiration forgot
                      // to call EndTask(task_id), preventing watchdog 0x8badf00d.
                      auto state = weak_state.lock();
                      if (!state) {
                        return;
                      }
                      state->registry.Expire(task_id, [](UIBackgroundTaskIdentifier id_to_end) {
                        ReleaseNativeTask(id_to_end);
                      });
                    }];

      if (native_id == UIBackgroundTaskInvalid) {
        state_->registry.AbortReservation(task_id);
        NATIVEAPI_LOG_WARN("BackgroundTask",
                           "UIApplication beginBackgroundTaskWithName returned invalid id");
        return 0;
      }

      if (!state_->registry.Commit(task_id, native_id)) {
        // Expiration fired before Commit completed: release the native lease
        // immediately so the system watchdog cannot kill the process.
        ReleaseNativeTask(native_id);
        return 0;
      }

      return task_id;
    }
  }

  bool EndTask(BackgroundTaskId task_id) {
    return state_->registry.End(task_id, [](UIBackgroundTaskIdentifier native_id) {
      ReleaseNativeTask(native_id);
    });
  }

  int64_t GetRemainingTimeMs(BackgroundTaskId task_id) const {
    if (!state_->registry.Contains(task_id)) {
      return 0;
    }

    @autoreleasepool {
      UIApplication* app = [UIApplication sharedApplication];
      if (app == nil) {
        return 0;
      }

      __block NSTimeInterval remaining_seconds = 0.0;
      if ([NSThread isMainThread]) {
        remaining_seconds = [app backgroundTimeRemaining];
      } else {
        dispatch_sync(dispatch_get_main_queue(), ^{
          remaining_seconds = [app backgroundTimeRemaining];
        });
      }

      if (std::isnan(remaining_seconds) || remaining_seconds <= 0.0) {
        return 0;
      }
      if (!std::isfinite(remaining_seconds) || remaining_seconds >= kUnrestrictedThresholdSeconds) {
        return -1;
      }
      return std::max<int64_t>(1, static_cast<int64_t>(remaining_seconds * 1000.0));
    }
  }

 private:
  std::shared_ptr<IosSharedState> state_;
};

BackgroundTaskManager::BackgroundTaskManager() : pimpl_(std::make_unique<Impl>()) {}

BackgroundTaskManager::~BackgroundTaskManager() = default;

bool BackgroundTaskManager::IsSupported() {
  return Impl::IsSupported();
}

BackgroundTaskId BackgroundTaskManager::BeginTask(const std::string& reason,
                                                  std::function<void()> on_expiration) {
  return pimpl_->BeginTask(reason, std::move(on_expiration));
}

bool BackgroundTaskManager::EndTask(BackgroundTaskId task_id) {
  return pimpl_->EndTask(task_id);
}

int64_t BackgroundTaskManager::GetRemainingTimeMs(BackgroundTaskId task_id) const {
  return pimpl_->GetRemainingTimeMs(task_id);
}

}  // namespace nativeapi
