#import <AudioToolbox/AudioToolbox.h>
#if __has_include(<CoreHaptics/CoreHaptics.h>)
#import <CoreHaptics/CoreHaptics.h>
#define NATIVEAPI_HAS_CORE_HAPTICS 1
#else
#define NATIVEAPI_HAS_CORE_HAPTICS 0
#endif
#import <UIKit/UIKit.h>
#include <dispatch/dispatch.h>

#include <atomic>
#include <functional>
#include <memory>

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

template <typename T>
T Retain(T value) {
#if !__has_feature(objc_arc)
  [value retain];
#endif
  return value;
}

template <typename T>
void Release(T value) {
#if !__has_feature(objc_arc)
  [value release];
#else
  (void)value;
#endif
}

size_t ImpactIndex(HapticImpactStyle style) {
  switch (style) {
    case HapticImpactStyle::Medium:
      return 0;
    case HapticImpactStyle::Light:
      return 1;
    case HapticImpactStyle::Heavy:
      return 2;
    case HapticImpactStyle::Soft:
      return 3;
    case HapticImpactStyle::Rigid:
      return 4;
  }
  return 0;
}

}  // namespace

struct Haptics::Impl::Platform {
  UIImpactFeedbackGenerator* impact_generators[5] = {nil, nil, nil, nil, nil};
  UINotificationFeedbackGenerator* notification_generator = nil;
  UISelectionFeedbackGenerator* selection_generator = nil;
  bool generators_initialized = false;

  id haptic_engine = nil;
  id active_player = nil;
  std::shared_ptr<std::atomic<bool>> engine_running = std::make_shared<std::atomic<bool>>(false);

  void EnsureGeneratorsLockedOnMain() {
    if (generators_initialized) {
      return;
    }
    impact_generators[0] =
        [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleMedium];
    impact_generators[1] =
        [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
    impact_generators[2] =
        [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleHeavy];
    if (@available(iOS 13.0, *)) {
      impact_generators[3] =
          [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleSoft];
      impact_generators[4] =
          [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleRigid];
    } else {
      impact_generators[3] =
          [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
      impact_generators[4] =
          [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleHeavy];
    }
    notification_generator = [[UINotificationFeedbackGenerator alloc] init];
    selection_generator = [[UISelectionFeedbackGenerator alloc] init];
    generators_initialized = true;
  }

#if NATIVEAPI_HAS_CORE_HAPTICS
  bool EnsureCoreHapticsEngineOnMain() API_AVAILABLE(ios(13.0)) {
    if (!CHHapticEngine.capabilitiesForHardware.supportsHaptics) {
      return false;
    }
    NSError* error = nil;
    CHHapticEngine* engine = static_cast<CHHapticEngine*>(haptic_engine);
    if (!engine) {
      engine = [[CHHapticEngine alloc] initAndReturnError:&error];
      if (error || !engine) {
        NATIVEAPI_LOG_WARN("Haptics",
                           "Failed to create CHHapticEngine: "
                               << (error && error.localizedDescription
                                       ? [error.localizedDescription UTF8String]
                                       : "unknown"));
        Release(engine);
        return false;
      }
      auto running_flag = engine_running;
      engine.stoppedHandler = ^(CHHapticEngineStoppedReason) {
        running_flag->store(false, std::memory_order_release);
      };
      engine.resetHandler = ^{
        running_flag->store(false, std::memory_order_release);
      };
      haptic_engine = engine;
    }

    if (!engine_running->load(std::memory_order_acquire)) {
      if (![engine startAndReturnError:&error]) {
        NATIVEAPI_LOG_WARN("Haptics",
                           "Failed to start CHHapticEngine: "
                               << (error && error.localizedDescription
                                       ? [error.localizedDescription UTF8String]
                                       : "unknown"));
        return false;
      }
      engine_running->store(true, std::memory_order_release);
    }
    return true;
  }
#endif

  void StopActivePlayerOnMain() {
#if NATIVEAPI_HAS_CORE_HAPTICS
    if (@available(iOS 13.0, *)) {
      if (active_player) {
        id<CHHapticPatternPlayer> player = static_cast<id<CHHapticPatternPlayer>>(active_player);
        [player stopAtTime:CHHapticTimeImmediate error:nil];
        Release(active_player);
        active_player = nil;
      }
    }
#endif
  }

  ~Platform() {
    // Haptics is a process-lifetime Meyer's singleton; during static teardown
    // from a non-main thread, avoid synchronously dispatching to the main queue
    // which could deadlock if the main run loop is no longer pumping.
    if (![NSThread isMainThread]) {
      return;
    }
    @autoreleasepool {
      StopActivePlayerOnMain();
#if NATIVEAPI_HAS_CORE_HAPTICS
      if (@available(iOS 13.0, *)) {
        if (haptic_engine) {
          CHHapticEngine* engine = static_cast<CHHapticEngine*>(haptic_engine);
          [engine stopWithCompletionHandler:nil];
          Release(haptic_engine);
          haptic_engine = nil;
        }
      }
#endif
      for (size_t i = 0; i < 5; ++i) {
        Release(impact_generators[i]);
        impact_generators[i] = nil;
      }
      Release(notification_generator);
      notification_generator = nil;
      Release(selection_generator);
      selection_generator = nil;
      generators_initialized = false;
    }
  }
};

Haptics::Impl::Impl() : platform_(std::make_unique<Platform>()) {}

Haptics::Impl::~Impl() = default;

bool Haptics::IsSupported() {
  return true;
}

bool Haptics::IsCustomVibrationSupported() {
  return true;
}

void Haptics::Impl::Prepare() {
  OnMainSync([this] {
    @autoreleasepool {
      @try {
        platform_->EnsureGeneratorsLockedOnMain();
        for (size_t i = 0; i < 5; ++i) {
          [platform_->impact_generators[i] prepare];
        }
        [platform_->notification_generator prepare];
        [platform_->selection_generator prepare];
#if NATIVEAPI_HAS_CORE_HAPTICS
        if (@available(iOS 13.0, *)) {
          platform_->EnsureCoreHapticsEngineOnMain();
        }
#endif
      } @catch (NSException* exception) {
        NATIVEAPI_LOG_WARN("Haptics",
                           "Exception preparing iOS haptics: "
                               << (exception.reason ? [exception.reason UTF8String] : "unknown"));
      }
    }
  });
}

bool Haptics::Impl::Impact(HapticImpactStyle style) {
  bool performed = false;
  OnMainSync([&] {
    @autoreleasepool {
      @try {
        platform_->EnsureGeneratorsLockedOnMain();
        UIImpactFeedbackGenerator* generator = platform_->impact_generators[ImpactIndex(style)];
        if (!generator) {
          return;
        }
        [generator impactOccurred];
        performed = true;
      } @catch (NSException* exception) {
        NATIVEAPI_LOG_ERROR("Haptics",
                            "Exception triggering iOS impact haptic: "
                                << (exception.reason ? [exception.reason UTF8String] : "unknown"));
        performed = false;
      }
    }
  });
  return performed;
}

bool Haptics::Impl::Notify(HapticNotificationType type) {
  bool performed = false;
  OnMainSync([&] {
    @autoreleasepool {
      @try {
        platform_->EnsureGeneratorsLockedOnMain();
        if (!platform_->notification_generator) {
          return;
        }
        UINotificationFeedbackType feedback_type = UINotificationFeedbackTypeSuccess;
        switch (type) {
          case HapticNotificationType::Success:
            feedback_type = UINotificationFeedbackTypeSuccess;
            break;
          case HapticNotificationType::Warning:
            feedback_type = UINotificationFeedbackTypeWarning;
            break;
          case HapticNotificationType::Error:
            feedback_type = UINotificationFeedbackTypeError;
            break;
        }
        [platform_->notification_generator notificationOccurred:feedback_type];
        performed = true;
      } @catch (NSException* exception) {
        NATIVEAPI_LOG_ERROR("Haptics",
                            "Exception triggering iOS notification haptic: "
                                << (exception.reason ? [exception.reason UTF8String] : "unknown"));
        performed = false;
      }
    }
  });
  return performed;
}

bool Haptics::Impl::SelectionChanged() {
  bool performed = false;
  OnMainSync([&] {
    @autoreleasepool {
      @try {
        platform_->EnsureGeneratorsLockedOnMain();
        if (!platform_->selection_generator) {
          return;
        }
        [platform_->selection_generator selectionChanged];
        performed = true;
      } @catch (NSException* exception) {
        NATIVEAPI_LOG_ERROR("Haptics",
                            "Exception triggering iOS selection haptic: "
                                << (exception.reason ? [exception.reason UTF8String] : "unknown"));
        performed = false;
      }
    }
  });
  return performed;
}

bool Haptics::Impl::Vibrate(int64_t duration_ms, double intensity) {
  bool performed = false;
  OnMainSync([&] {
    @autoreleasepool {
      @try {
#if NATIVEAPI_HAS_CORE_HAPTICS
        if (@available(iOS 13.0, *)) {
          if (platform_->EnsureCoreHapticsEngineOnMain()) {
            CHHapticEngine* engine = static_cast<CHHapticEngine*>(platform_->haptic_engine);
            platform_->StopActivePlayerOnMain();

            CHHapticEventParameter* intensity_param = [[CHHapticEventParameter alloc]
                initWithParameterID:CHHapticEventParameterIDHapticIntensity
                              value:static_cast<float>(intensity)];
            CHHapticEventParameter* sharpness_param = [[CHHapticEventParameter alloc]
                initWithParameterID:CHHapticEventParameterIDHapticSharpness
                              value:0.5f];
            const NSTimeInterval duration_sec = static_cast<NSTimeInterval>(duration_ms) / 1000.0;
            CHHapticEvent* event = [[CHHapticEvent alloc]
                initWithEventType:CHHapticEventTypeHapticContinuous
                       parameters:@[ intensity_param, sharpness_param ]
                     relativeTime:0.0
                         duration:duration_sec];

            NSError* error = nil;
            CHHapticPattern* pattern = [[CHHapticPattern alloc] initWithEvents:@[ event ]
                                                                    parameters:@[]
                                                                         error:&error];
            Release(intensity_param);
            Release(sharpness_param);
            Release(event);

            if (!error && pattern) {
              id<CHHapticPatternPlayer> player = [engine createPlayerWithPattern:pattern
                                                                           error:&error];
              Release(pattern);
              if (!error && player) {
                if ([player startAtTime:CHHapticTimeImmediate error:&error]) {
                  platform_->active_player = Retain(player);
                  performed = true;
                  return;
                }
              }
            } else {
              Release(pattern);
            }
            if (error) {
              NATIVEAPI_LOG_WARN("Haptics",
                                 "CoreHaptics playback failed, falling back to AudioToolbox: "
                                     << (error.localizedDescription
                                             ? [error.localizedDescription UTF8String]
                                             : "unknown"));
            }
          }
        }
#endif
        AudioServicesPlaySystemSound(kSystemSoundID_Vibrate);
        performed = true;
      } @catch (NSException* exception) {
        NATIVEAPI_LOG_ERROR("Haptics",
                            "Exception during iOS vibration: "
                                << (exception.reason ? [exception.reason UTF8String] : "unknown"));
        performed = false;
      }
    }
  });
  return performed;
}

void Haptics::Impl::Cancel() {
  OnMainSync([this] {
    @autoreleasepool {
      @try {
        platform_->StopActivePlayerOnMain();
      } @catch (NSException* exception) {
        NATIVEAPI_LOG_WARN("Haptics",
                           "Exception cancelling iOS haptics: "
                               << (exception.reason ? [exception.reason UTF8String] : "unknown"));
      }
    }
  });
}

}  // namespace nativeapi
