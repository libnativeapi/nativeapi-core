#import <Foundation/Foundation.h>

#include <memory>
#include <utility>

#include "../../background_task.h"
#include "../shared/background_task_registry.h"

namespace nativeapi {
namespace {

void* RetainActivityToken(id<NSObject> token) {
  if (token == nil) {
    return nullptr;
  }
#if __has_feature(objc_arc)
  return (__bridge_retained void*)token;
#else
  return [token retain];
#endif
}

void ReleaseActivityToken(void* raw_token) {
  if (!raw_token) {
    return;
  }
  @autoreleasepool {
#if __has_feature(objc_arc)
    id<NSObject> token = (__bridge_transfer id<NSObject>)raw_token;
    [[NSProcessInfo processInfo] endActivity:token];
#else
    id<NSObject> token = (id<NSObject>)raw_token;
    [[NSProcessInfo processInfo] endActivity:token];
    [token release];
#endif
  }
}

}  // namespace

class BackgroundTaskManager::Impl {
 public:
  Impl() = default;

  ~Impl() {
    registry_.ClearAll([](void* raw_token) { ReleaseActivityToken(raw_token); });
  }

  static bool IsSupported() { return true; }

  BackgroundTaskId BeginTask(const std::string& reason, std::function<void()> on_expiration) {
    @autoreleasepool {
      NSString* ns_reason = nil;
      if (!reason.empty()) {
        ns_reason = [NSString stringWithUTF8String:reason.c_str()];
      }
      if (ns_reason == nil || ns_reason.length == 0) {
        ns_reason = @"nativeapi.background_task";
      }

      const NSActivityOptions options =
          NSActivityBackground | NSActivitySuddenTerminationDisabled |
          NSActivityAutomaticTerminationDisabled;

      id<NSObject> activity = [[NSProcessInfo processInfo] beginActivityWithOptions:options
                                                                             reason:ns_reason];
      if (activity == nil) {
        return 0;
      }

      void* retained = RetainActivityToken(activity);
      return registry_.Insert(retained, std::move(on_expiration));
    }
  }

  bool EndTask(BackgroundTaskId task_id) {
    return registry_.End(task_id, [](void* raw_token) { ReleaseActivityToken(raw_token); });
  }

  int64_t GetRemainingTimeMs(BackgroundTaskId task_id) const {
    return registry_.Contains(task_id) ? -1 : 0;
  }

 private:
  detail::BackgroundTaskRegistry<void*> registry_;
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
