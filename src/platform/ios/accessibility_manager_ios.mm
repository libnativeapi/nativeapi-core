#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#include <cmath>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../../accessibility_manager.h"

#if __has_feature(objc_arc)
#define NATIVEAPI_IOS_RETAIN(obj) (obj)
#define NATIVEAPI_IOS_RELEASE(obj) ((void)(obj))
#else
#define NATIVEAPI_IOS_RETAIN(obj) [(obj) retain]
#define NATIVEAPI_IOS_RELEASE(obj) [(obj) release]
#endif

namespace nativeapi {
namespace {

bool PreferencesEqual(const AccessibilityDisplayPreferences& a,
                      const AccessibilityDisplayPreferences& b) {
  return a.increase_contrast == b.increase_contrast &&
         a.reduce_transparency == b.reduce_transparency &&
         a.reduce_motion == b.reduce_motion &&
         a.has_text_scale == b.has_text_scale &&
         std::fabs(a.text_scale - b.text_scale) < 1e-6;
}

AccessibilityDisplayPreferences ReadIosDisplayPreferences() {
  AccessibilityDisplayPreferences prefs;
  @autoreleasepool {
    prefs.increase_contrast = UIAccessibilityDarkerSystemColorsEnabled()
                                  ? AccessibilityPreferenceState::Enabled
                                  : AccessibilityPreferenceState::Disabled;
    prefs.reduce_transparency = UIAccessibilityIsReduceTransparencyEnabled()
                                    ? AccessibilityPreferenceState::Enabled
                                    : AccessibilityPreferenceState::Disabled;
    prefs.reduce_motion = UIAccessibilityIsReduceMotionEnabled()
                              ? AccessibilityPreferenceState::Enabled
                              : AccessibilityPreferenceState::Disabled;

    double scale = 1.0;
    if (@available(iOS 11.0, *)) {
      const CGFloat scaled = [[UIFontMetrics defaultMetrics] scaledValueForValue:17.0];
      if (scaled > 0.0) {
        scale = static_cast<double>(scaled) / 17.0;
      }
    } else {
      UIFont* body = [UIFont preferredFontForTextStyle:UIFontTextStyleBody];
      if (body && body.pointSize > 0.0) {
        scale = static_cast<double>(body.pointSize) / 17.0;
      }
    }
    prefs.has_text_scale = true;
    prefs.text_scale = scale;
  }
  return prefs;
}

struct IosA11yState {
  AccessibilityManager* owner = nullptr;
  std::mutex mutex;
  bool alive = true;
  bool listening = false;
  AccessibilityDisplayPreferences last_snapshot;
};

}  // namespace

class AccessibilityManager::Impl {
 public:
  explicit Impl(AccessibilityManager* owner) : state_(std::make_shared<IosA11yState>()) {
    state_->owner = owner;
  }

  ~Impl() {
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      state_->alive = false;
      state_->owner = nullptr;
    }
    Stop();
  }

  void Start() {
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      if (state_->listening) {
        return;
      }
      state_->listening = true;
      state_->last_snapshot = ReadIosDisplayPreferences();
    }

    @autoreleasepool {
      NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
      NSOperationQueue* main_queue = [NSOperationQueue mainQueue];
      std::weak_ptr<IosA11yState> weak = state_;

      NSArray<NSNotificationName>* names = @[
        UIAccessibilityDarkerSystemColorsStatusDidChangeNotification,
        UIAccessibilityReduceTransparencyStatusDidChangeNotification,
        UIAccessibilityReduceMotionStatusDidChangeNotification,
        UIContentSizeCategoryDidChangeNotification,
        UIApplicationDidBecomeActiveNotification,
      ];

      std::lock_guard<std::mutex> obs_lock(observers_mutex_);
      for (NSNotificationName name in names) {
        id token = [center
            addObserverForName:name
                        object:nil
                         queue:main_queue
                    usingBlock:^(NSNotification* /*note*/) {
                      auto s = weak.lock();
                      if (!s) {
                        return;
                      }
                      AccessibilityDisplayPreferences current = ReadIosDisplayPreferences();
                      AccessibilityManager* target = nullptr;
                      {
                        std::lock_guard<std::mutex> g(s->mutex);
                        if (!s->alive || !s->listening ||
                            PreferencesEqual(current, s->last_snapshot)) {
                          return;
                        }
                        s->last_snapshot = current;
                        target = s->owner;
                      }
                      if (target) {
                        target->Emit<AccessibilityDisplayPreferencesChangedEvent>(current);
                      }
                    }];
        if (token) {
          observers_.push_back(NATIVEAPI_IOS_RETAIN(token));
        }
      }
    }
  }

  void Stop() {
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      if (!state_->listening) {
        return;
      }
      state_->listening = false;
    }

    std::vector<id> to_remove;
    {
      std::lock_guard<std::mutex> obs_lock(observers_mutex_);
      to_remove.swap(observers_);
    }
    if (to_remove.empty()) {
      return;
    }
    @autoreleasepool {
      NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
      for (id token : to_remove) {
        [center removeObserver:token];
        NATIVEAPI_IOS_RELEASE(token);
      }
    }
  }

 private:
  std::shared_ptr<IosA11yState> state_;
  std::mutex observers_mutex_;
  std::vector<id> observers_;
};

AccessibilityManager::AccessibilityManager()
    : pimpl_(std::make_unique<Impl>(this)), enabled_(false) {}

AccessibilityManager::~AccessibilityManager() {
  ShutdownEmitter();
}

void AccessibilityManager::Enable() {
  // iOS applications cannot programmatically enable VoiceOver.
}

bool AccessibilityManager::IsEnabled() {
  return UIAccessibilityIsVoiceOverRunning() ? true : false;
}

bool AccessibilityManager::IsDisplayPreferencesSupported() {
  return true;
}

AccessibilityDisplayPreferences AccessibilityManager::GetDisplayPreferences() const {
  return ReadIosDisplayPreferences();
}

void AccessibilityManager::StartEventListening() {
  pimpl_->Start();
}

void AccessibilityManager::StopEventListening() {
  pimpl_->Stop();
}

bool AccessibilityManager::IsAnnouncementSupported() {
  return true;
}

bool AccessibilityManager::OpenPermissionSettings() {
  return false;
}

bool AccessibilityManager::Announce(const std::string& message,
                                    AccessibilityAnnouncementPriority priority) {
  if (message.empty()) {
    return false;
  }

  std::string copy = message;
  auto post_announcement = [copy = std::move(copy), priority] {
    @autoreleasepool {
      NSString* ns_message = [[NSString alloc] initWithBytes:copy.data()
                                                      length:copy.size()
                                                    encoding:NSUTF8StringEncoding];
      if (!ns_message) {
        return;
      }
      id payload = ns_message;
      NSAttributedString* attributed = nil;
      if (@available(iOS 11.0, *)) {
        NSDictionary<NSAttributedStringKey, id>* attrs = @{
          UIAccessibilitySpeechAttributeQueueAnnouncement :
              (priority == AccessibilityAnnouncementPriority::High ? @NO : @YES),
        };
        attributed = [[NSAttributedString alloc] initWithString:ns_message attributes:attrs];
        if (attributed) {
          payload = attributed;
        }
      }
      UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, payload);
      NATIVEAPI_IOS_RELEASE(attributed);
      NATIVEAPI_IOS_RELEASE(ns_message);
    }
  };

  if ([NSThread isMainThread]) {
    post_announcement();
  } else {
    auto shared_fn = std::make_shared<std::function<void()>>(std::move(post_announcement));
    dispatch_async(dispatch_get_main_queue(), ^{
      (*shared_fn)();
    });
  }
  return true;
}

}  // namespace nativeapi
