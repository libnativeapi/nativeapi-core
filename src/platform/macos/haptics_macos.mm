#import <Cocoa/Cocoa.h>
#include <dispatch/dispatch.h>

#include "../../foundation/log.h"
#include "../../haptics_impl.h"

namespace nativeapi {
namespace {

void OnMainSync(const std::function<void()>& work) {
  if ([NSThread isMainThread]) {
    work();
  } else {
    dispatch_sync(dispatch_get_main_queue(), ^{
      work();
    });
  }
}

bool PerformPattern(NSHapticFeedbackPattern pattern) {
  bool performed = false;
  OnMainSync([&] {
    @autoreleasepool {
      @try {
        id<NSHapticFeedbackPerformer> performer = [NSHapticFeedbackManager defaultPerformer];
        if (!performer) {
          return;
        }
        [performer performFeedbackPattern:pattern
                          performanceTime:NSHapticFeedbackPerformanceTimeNow];
        performed = true;
      } @catch (NSException* exception) {
        NATIVEAPI_LOG_ERROR("Haptics",
                            "Exception performing macOS haptic feedback: "
                                << (exception.reason ? [exception.reason UTF8String] : "unknown"));
        performed = false;
      }
    }
  });
  return performed;
}

}  // namespace

struct Haptics::Impl::Platform {};

Haptics::Impl::Impl() : platform_(std::make_unique<Platform>()) {}

Haptics::Impl::~Impl() = default;

bool Haptics::IsSupported() {
  return true;
}

bool Haptics::IsCustomVibrationSupported() {
  return false;
}

void Haptics::Impl::Prepare() {}

bool Haptics::Impl::Impact(HapticImpactStyle style) {
  NSHapticFeedbackPattern pattern = NSHapticFeedbackPatternGeneric;
  switch (style) {
    case HapticImpactStyle::Light:
    case HapticImpactStyle::Soft:
      pattern = NSHapticFeedbackPatternAlignment;
      break;
    case HapticImpactStyle::Medium:
      pattern = NSHapticFeedbackPatternGeneric;
      break;
    case HapticImpactStyle::Heavy:
    case HapticImpactStyle::Rigid:
      pattern = NSHapticFeedbackPatternLevelChange;
      break;
  }
  return PerformPattern(pattern);
}

bool Haptics::Impl::Notify(HapticNotificationType type) {
  NSHapticFeedbackPattern pattern = NSHapticFeedbackPatternGeneric;
  switch (type) {
    case HapticNotificationType::Success:
      pattern = NSHapticFeedbackPatternAlignment;
      break;
    case HapticNotificationType::Warning:
      pattern = NSHapticFeedbackPatternGeneric;
      break;
    case HapticNotificationType::Error:
      pattern = NSHapticFeedbackPatternLevelChange;
      break;
  }
  return PerformPattern(pattern);
}

bool Haptics::Impl::SelectionChanged() {
  return PerformPattern(NSHapticFeedbackPatternAlignment);
}

bool Haptics::Impl::Vibrate(int64_t, double) {
  return false;
}

void Haptics::Impl::Cancel() {}

}  // namespace nativeapi
