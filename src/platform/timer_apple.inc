// Shared Apple timer source (macOS and iOS). Included from timer_<platform>.mm,
// which supplies the framework imports and NATIVEAPI_APPLE_DISPLAY_REFRESH_RATE.
#import <Foundation/Foundation.h>

#include <algorithm>
#include <cmath>
#include <functional>

#include "../timer_internal.h"

namespace nativeapi::detail {
namespace {

#if __has_feature(objc_arc)
#define NATIVEAPI_TIMER_RETAIN(value) (value)
#define NATIVEAPI_TIMER_RELEASE(value) \
  do {                                \
  } while (0)
#else
#define NATIVEAPI_TIMER_RETAIN(value) [(value) retain]
#define NATIVEAPI_TIMER_RELEASE(value) [(value) release]
#endif

// One NSTimer on the main run loop, scheduled in the common modes so frames keep
// arriving while the user resizes a window or scrolls.
class AppleTimerSource : public TimerSource {
 public:
  ~AppleTimerSource() override { Stop(); }

  bool Start(double interval_ms, bool repeating, std::function<void()> fire) override {
    if (timer_ != nil || !fire)
      return false;
    fire_ = std::move(fire);
    repeating_ = repeating;
    auto* self = this;
    NSTimeInterval interval = std::max(0.001, interval_ms / 1000.0);
    @autoreleasepool {
      NSTimer* timer = [NSTimer timerWithTimeInterval:interval
                                              repeats:repeating_
                                                block:^(NSTimer*) {
                                                  self->Fired();
                                                }];
      if (timer == nil) {
        fire_ = nullptr;
        return false;
      }
      NSRunLoop* main_loop = [NSRunLoop mainRunLoop];
      [main_loop addTimer:timer forMode:NSRunLoopCommonModes];
      // Use Foundation string literals to avoid pulling in AppKit/UIKit.
      [main_loop addTimer:timer forMode:@"NSEventTrackingRunLoopMode"];
      [main_loop addTimer:timer forMode:@"UITrackingRunLoopMode"];
      timer_ = NATIVEAPI_TIMER_RETAIN(timer);
    }
    return true;
  }

  void Stop() override {
    fire_ = nullptr;
    if (timer_ == nil)
      return;
    @autoreleasepool {
      [timer_ invalidate];
      NATIVEAPI_TIMER_RELEASE(timer_);
    }
    timer_ = nil;
  }

 private:
  void Fired() {
    std::function<void()> fire = fire_;
    // A one-shot releases itself before firing so Stop() inside the callback
    // and a restart from the callback both see an idle source.
    if (!repeating_)
      Stop();
    if (fire)
      fire();
  }

#if __has_feature(objc_arc)
  NSTimer* __strong timer_ = nil;
#else
  NSTimer* timer_ = nil;
#endif
  bool repeating_ = true;
  std::function<void()> fire_;
};

}  // namespace

bool TimerSourceSupported() {
  return true;
}

std::unique_ptr<TimerSource> CreateTimerSource() {
  return std::make_unique<AppleTimerSource>();
}

double DisplayRefreshRate() {
  return NATIVEAPI_APPLE_DISPLAY_REFRESH_RATE();
}

}  // namespace nativeapi::detail
