#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <UserNotifications/UserNotifications.h>

#include <atomic>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "../../application.h"
#include "../shared/application_environment_posix.inl"
#include "../../foundation/dispatcher.h"
#include "../../window_manager.h"
#include "../shared/application_mobile_utils.h"
#include "ios_runtime.h"

#if __has_feature(objc_arc)
#define NATIVEAPI_IOS_RETAIN(obj) (obj)
#define NATIVEAPI_IOS_RELEASE(obj) ((void)(obj))
#else
#define NATIVEAPI_IOS_RETAIN(obj) [(obj) retain]
#define NATIVEAPI_IOS_RELEASE(obj) [(obj) release]
#endif

@interface NativeApiTraitObserverView : UIView
@property(nonatomic, copy) void (^onTraitChange)(void);
@end

@implementation NativeApiTraitObserverView

- (instancetype)initWithFrame:(CGRect)frame {
  self = [super initWithFrame:frame];
  if (self) {
    self.hidden = YES;
    self.userInteractionEnabled = NO;
    if (@available(iOS 13.0, *)) {
      self.overrideUserInterfaceStyle = UIUserInterfaceStyleUnspecified;
    }
#if defined(__IPHONE_17_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= __IPHONE_17_0
    if (@available(iOS 17.0, *)) {
#if __has_feature(objc_arc)
      __weak NativeApiTraitObserverView* weakSelf = self;
#else
      __block NativeApiTraitObserverView* weakSelf = self;
#endif
      [self registerForTraitChanges:@[[UITraitUserInterfaceStyle class]]
                        withHandler:^(__kindof id<UITraitEnvironment> /*traitEnvironment*/,
                                      UITraitCollection* /*previousCollection*/) {
                          NativeApiTraitObserverView* strongSelf = weakSelf;
                          if (strongSelf && strongSelf.onTraitChange) {
                            strongSelf.onTraitChange();
                          }
                        }];
    }
#endif
  }
  return self;
}

- (void)traitCollectionDidChange:(UITraitCollection*)previousTraitCollection {
  [super traitCollectionDidChange:previousTraitCollection];
  if (@available(iOS 17.0, *)) {
    return;
  }
  if (@available(iOS 13.0, *)) {
    if (!previousTraitCollection ||
        previousTraitCollection.userInterfaceStyle != self.traitCollection.userInterfaceStyle) {
      if (self.onTraitChange) {
        self.onTraitChange();
      }
    }
  }
}

#if !__has_feature(objc_arc)
- (void)dealloc {
  [_onTraitChange release];
  [super dealloc];
}
#endif

@end

namespace nativeapi {
namespace {

Brightness ReadIosSystemBrightness() {
  if (@available(iOS 13.0, *)) {
    UIUserInterfaceStyle style = UIScreen.mainScreen.traitCollection.userInterfaceStyle;
    if (style == UIUserInterfaceStyleDark) {
      return Brightness::Dark;
    }
    if (style == UIUserInterfaceStyleLight) {
      return Brightness::Light;
    }
  }
  return Brightness::System;
}

std::string ReadIosSystemLocale() {
  @autoreleasepool {
    NSArray<NSString*>* preferred = [NSLocale preferredLanguages];
    if (preferred.count > 0) {
      const char* utf8 = [preferred[0] UTF8String];
      if (utf8) {
        std::string normalized = detail::NormalizeBcp47Locale(utf8);
        if (!normalized.empty()) {
          return normalized;
        }
      }
    }
    NSString* identifier = [[NSLocale autoupdatingCurrentLocale] localeIdentifier];
    if (identifier) {
      const char* utf8 = [identifier UTF8String];
      if (utf8) {
        return detail::NormalizeBcp47Locale(utf8);
      }
    }
  }
  return "";
}

std::vector<std::string> ReadIosPreferredLanguages() {
  std::vector<std::string> raw;
  @autoreleasepool {
    NSArray<NSString*>* preferred = [NSLocale preferredLanguages];
    raw.reserve(preferred.count);
    for (NSString* lang in preferred) {
      const char* utf8 = [lang UTF8String];
      if (utf8) {
        raw.emplace_back(utf8);
      }
    }
  }
  auto languages = detail::NormalizePreferredLanguages(raw);
  if (!languages.empty()) {
    return languages;
  }
  return detail::NormalizePreferredLanguages({}, ReadIosSystemLocale());
}

ApplicationLifecyclePhase ApplicationStateToPhase(UIApplicationState state) {
  switch (state) {
    case UIApplicationStateActive:
      return ApplicationLifecyclePhase::Active;
    case UIApplicationStateBackground:
      return ApplicationLifecyclePhase::Background;
    case UIApplicationStateInactive:
    default:
      return ApplicationLifecyclePhase::Inactive;
  }
}

bool ParseBadgeCount(const std::string& label, NSInteger& out_count) {
  out_count = 0;
  if (label.empty()) {
    return true;
  }
  if (label == "99+") {
    out_count = 100;
    return true;
  }
  long long acc = 0;
  for (char ch : label) {
    if (ch < '0' || ch > '9') {
      return false;
    }
    if (acc > (std::numeric_limits<int32_t>::max() - (ch - '0')) / 10) {
      return false;
    }
    acc = acc * 10 + (ch - '0');
  }
  out_count = static_cast<NSInteger>(acc);
  return true;
}

struct IosAppState {
  Application* app = nullptr;
  mutable std::mutex mutex;
  bool alive = true;
  ApplicationLifecyclePhase phase = ApplicationLifecyclePhase::Inactive;
  Brightness last_brightness = Brightness::System;
  std::string last_locale;
  std::string badge_label;
  bool has_custom_badge = false;
  NativeApiTraitObserverView* trait_view = nil;
};

void AttachTraitObserverView(const std::shared_ptr<IosAppState>& state) {
  if (!state || ![NSThread isMainThread]) {
    return;
  }
  @autoreleasepool {
    UIWindow* key_window = ios::GetActiveKeyWindow(nullptr);
    if (!key_window) {
      return;
    }
    NativeApiTraitObserverView* existing = nil;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      if (!state->alive) {
        return;
      }
      existing = state->trait_view;
    }
    if (existing && existing.superview == key_window) {
      return;
    }
    if (existing) {
      [existing removeFromSuperview];
      [key_window addSubview:existing];
      return;
    }
    NativeApiTraitObserverView* view =
        [[NativeApiTraitObserverView alloc] initWithFrame:CGRectZero];
    std::weak_ptr<IosAppState> weak_state = state;
    view.onTraitChange = ^{
      auto s = weak_state.lock();
      if (!s) {
        return;
      }
      Brightness current = ReadIosSystemBrightness();
      Application* target = nullptr;
      {
        std::lock_guard<std::mutex> lock(s->mutex);
        if (!s->alive || current == Brightness::System || current == s->last_brightness) {
          return;
        }
        s->last_brightness = current;
        target = s->app;
      }
      if (target) {
        target->Emit(ApplicationSystemBrightnessChangedEvent(current));
      }
    };
    [key_window addSubview:view];
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      if (!state->alive) {
        view.onTraitChange = nil;
        [view removeFromSuperview];
        NATIVEAPI_IOS_RELEASE(view);
        return;
      }
      state->trait_view = view;  // Owns the +1 from alloc/init under MRC, strong under ARC.
    }
  }
}

void CheckBrightnessAndLocale(const std::shared_ptr<IosAppState>& state) {
  if (!state) {
    return;
  }
  const Brightness current_brightness = ReadIosSystemBrightness();
  std::string current_locale = ReadIosSystemLocale();
  bool emit_brightness = false;
  bool emit_locale = false;
  Application* target = nullptr;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive) {
      return;
    }
    target = state->app;
    if (current_brightness != Brightness::System && current_brightness != state->last_brightness) {
      state->last_brightness = current_brightness;
      emit_brightness = true;
    }
    if (!current_locale.empty() && current_locale != state->last_locale) {
      state->last_locale = current_locale;
      emit_locale = true;
    }
  }
  if (!target) {
    return;
  }
  if (emit_brightness) {
    target->Emit(ApplicationSystemBrightnessChangedEvent(current_brightness));
  }
  if (emit_locale) {
    target->Emit(ApplicationLocaleChangedEvent(std::move(current_locale)));
  }
}

}  // namespace

class Application::Impl {
 public:
  explicit Impl(Application* app) : state_(std::make_shared<IosAppState>()) {
    state_->app = app;
    state_->last_brightness = ReadIosSystemBrightness();
    state_->last_locale = ReadIosSystemLocale();
    if ([NSThread isMainThread]) {
      UIApplication* shared = [UIApplication sharedApplication];
      if (shared) {
        state_->phase = ApplicationStateToPhase(shared.applicationState);
      }
      RegisterObservers();
      AttachTraitObserverView(state_);
    } else {
      std::weak_ptr<IosAppState> weak = state_;
      ios::DispatchToMain([this, weak] {
        auto s = weak.lock();
        if (!s) {
          return;
        }
        {
          std::lock_guard<std::mutex> lock(s->mutex);
          if (!s->alive) {
            return;
          }
          if (UIApplication* shared = [UIApplication sharedApplication]) {
            s->phase = ApplicationStateToPhase(shared.applicationState);
          }
        }
        RegisterObservers();
        AttachTraitObserverView(s);
      });
    }
  }

  ~Impl() {
    NativeApiTraitObserverView* view_to_remove = nil;
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      state_->alive = false;
      state_->app = nullptr;
      view_to_remove = state_->trait_view;
      state_->trait_view = nil;
    }
    UnregisterObservers();
    if (view_to_remove) {
      view_to_remove.onTraitChange = nil;
      if ([NSThread isMainThread]) {
        [view_to_remove removeFromSuperview];
        NATIVEAPI_IOS_RELEASE(view_to_remove);
      } else {
        dispatch_async(dispatch_get_main_queue(), ^{
          [view_to_remove removeFromSuperview];
          NATIVEAPI_IOS_RELEASE(view_to_remove);
        });
      }
    }
  }

  ApplicationLifecyclePhase GetPhase() const {
    if ([NSThread isMainThread]) {
      if (UIApplication* shared = [UIApplication sharedApplication]) {
        const auto live = ApplicationStateToPhase(shared.applicationState);
        std::lock_guard<std::mutex> lock(state_->mutex);
        state_->phase = live;
        return live;
      }
    }
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->phase;
  }

  bool SetBadgeLabel(const std::string& label) {
    NSInteger count = 0;
    if (!ParseBadgeCount(label, count)) {
      return false;
    }
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      state_->has_custom_badge = true;
      state_->badge_label = count > 0 ? std::to_string(static_cast<long long>(count)) : "";
    }
    if (@available(iOS 16.0, *)) {
      [[UNUserNotificationCenter currentNotificationCenter] setBadgeCount:count
                                                    withCompletionHandler:nil];
      return true;
    }
    auto apply_legacy = [count] {
      [UIApplication sharedApplication].applicationIconBadgeNumber = count;
    };
    if ([NSThread isMainThread]) {
      apply_legacy();
    } else {
      ios::DispatchToMain(std::move(apply_legacy));
    }
    return true;
  }

  std::string GetBadgeLabel() const {
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      if (state_->has_custom_badge) {
        return state_->badge_label;
      }
    }
    if ([NSThread isMainThread]) {
      const NSInteger count = [UIApplication sharedApplication].applicationIconBadgeNumber;
      return count > 0 ? std::to_string(static_cast<long long>(count)) : "";
    }
    return "";
  }

  bool SetBrightness(Brightness brightness) {
    if (@available(iOS 13.0, *)) {
      UIUserInterfaceStyle style = UIUserInterfaceStyleUnspecified;
      if (brightness == Brightness::Light) {
        style = UIUserInterfaceStyleLight;
      } else if (brightness == Brightness::Dark) {
        style = UIUserInterfaceStyleDark;
      }
      auto apply_style = [style] {
        @autoreleasepool {
          UIApplication* app = [UIApplication sharedApplication];
          for (UIScene* scene in app.connectedScenes) {
            if (![scene isKindOfClass:[UIWindowScene class]]) {
              continue;
            }
            UIWindowScene* window_scene = (UIWindowScene*)scene;
            for (UIWindow* window in window_scene.windows) {
              window.overrideUserInterfaceStyle = style;
            }
          }
        }
      };
      if ([NSThread isMainThread]) {
        apply_style();
      } else {
        ios::DispatchToMain(std::move(apply_style));
      }
      return true;
    }
    return brightness != Brightness::Dark;
  }

 private:
  void RegisterObservers() {
    std::lock_guard<std::mutex> lock(observers_mutex_);
    if (!observers_.empty()) {
      return;
    }

    NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
    NSOperationQueue* main_queue = [NSOperationQueue mainQueue];
    std::weak_ptr<IosAppState> weak = state_;

    auto add = [&](NSNotificationName name, void (^block)(NSNotification*)) {
      id token = [center addObserverForName:name object:nil queue:main_queue usingBlock:block];
      if (token) {
        observers_.push_back(NATIVEAPI_IOS_RETAIN(token));
      }
    };

    add(UIApplicationDidFinishLaunchingNotification, ^(NSNotification*) {
      auto s = weak.lock();
      if (!s) return;
      Application* target = nullptr;
      {
        std::lock_guard<std::mutex> g(s->mutex);
        if (!s->alive) return;
        target = s->app;
      }
      AttachTraitObserverView(s);
      if (target) {
        target->Emit<ApplicationStartedEvent>();
      }
    });

    add(UIApplicationDidBecomeActiveNotification, ^(NSNotification*) {
      auto s = weak.lock();
      if (!s) return;
      Application* target = nullptr;
      bool emit_phase = false;
      {
        std::lock_guard<std::mutex> g(s->mutex);
        if (!s->alive) return;
        target = s->app;
        if (s->phase != ApplicationLifecyclePhase::Active) {
          s->phase = ApplicationLifecyclePhase::Active;
          emit_phase = true;
        }
      }
      AttachTraitObserverView(s);
      if (target) {
        target->Emit<ApplicationActivatedEvent>();
        if (emit_phase) {
          target->Emit<ApplicationLifecyclePhaseChangedEvent>(ApplicationLifecyclePhase::Active);
        }
      }
      CheckBrightnessAndLocale(s);
    });

    add(UIApplicationWillResignActiveNotification, ^(NSNotification*) {
      auto s = weak.lock();
      if (!s) return;
      Application* target = nullptr;
      bool emit_phase = false;
      {
        std::lock_guard<std::mutex> g(s->mutex);
        if (!s->alive) return;
        target = s->app;
        if (s->phase != ApplicationLifecyclePhase::Inactive) {
          s->phase = ApplicationLifecyclePhase::Inactive;
          emit_phase = true;
        }
      }
      if (target) {
        target->Emit<ApplicationDeactivatedEvent>();
        if (emit_phase) {
          target->Emit<ApplicationLifecyclePhaseChangedEvent>(ApplicationLifecyclePhase::Inactive);
        }
      }
    });

    add(UIApplicationDidEnterBackgroundNotification, ^(NSNotification*) {
      auto s = weak.lock();
      if (!s) return;
      Application* target = nullptr;
      bool emit_inactive_first = false;
      bool emit_background = false;
      {
        std::lock_guard<std::mutex> g(s->mutex);
        if (!s->alive) return;
        target = s->app;
        if (s->phase == ApplicationLifecyclePhase::Active) {
          emit_inactive_first = true;
        }
        if (s->phase != ApplicationLifecyclePhase::Background) {
          s->phase = ApplicationLifecyclePhase::Background;
          emit_background = true;
        }
      }
      if (target) {
        if (emit_inactive_first) {
          target->Emit<ApplicationDeactivatedEvent>();
          target->Emit<ApplicationLifecyclePhaseChangedEvent>(ApplicationLifecyclePhase::Inactive);
        }
        if (emit_background) {
          target->Emit<ApplicationLifecyclePhaseChangedEvent>(
              ApplicationLifecyclePhase::Background);
        }
      }
    });

    add(UIApplicationWillEnterForegroundNotification, ^(NSNotification*) {
      auto s = weak.lock();
      if (!s) return;
      // Intentionally do not emit Inactive here so Background -> Active is
      // dispatched cleanly when UIApplicationDidBecomeActiveNotification arrives.
      CheckBrightnessAndLocale(s);
    });

    add(UIApplicationWillTerminateNotification, ^(NSNotification*) {
      auto s = weak.lock();
      if (!s) return;
      Application* target = nullptr;
      {
        std::lock_guard<std::mutex> g(s->mutex);
        if (!s->alive) return;
        target = s->app;
      }
      if (target) {
        target->Emit<ApplicationExitingEvent>(0);
      }
    });

    add(UIApplicationDidReceiveMemoryWarningNotification, ^(NSNotification*) {
      auto s = weak.lock();
      if (!s) return;
      Application* target = nullptr;
      {
        std::lock_guard<std::mutex> g(s->mutex);
        if (!s->alive) return;
        target = s->app;
      }
      if (target) {
        target->Emit<ApplicationMemoryWarningEvent>(MemoryPressureLevel::Critical);
      }
    });

    add(NSCurrentLocaleDidChangeNotification, ^(NSNotification*) {
      auto s = weak.lock();
      if (!s) return;
      CheckBrightnessAndLocale(s);
    });
  }

  void UnregisterObservers() {
    std::vector<id> to_remove;
    {
      std::lock_guard<std::mutex> lock(observers_mutex_);
      to_remove.swap(observers_);
    }
    if (to_remove.empty()) {
      return;
    }
    NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
    for (id token : to_remove) {
      [center removeObserver:token];
      NATIVEAPI_IOS_RELEASE(token);
    }
  }

  std::shared_ptr<IosAppState> state_;
  std::mutex observers_mutex_;
  std::vector<id> observers_;
};

Application::Application()
    : pimpl_(std::make_unique<Impl>(this)), initialized_(true), running_(true), exit_code_(0) {}

Application::~Application() {
  ShutdownEmitter();
  InvalidateQuitRequest();
}

int Application::Run() { return 0; }
int Application::Run(std::shared_ptr<Window>) { return 0; }
void Application::Quit(int) {}
void Application::PerformQuit(int exit_code) { Quit(exit_code); }

bool Application::IsRunning() const {
  return [UIApplication sharedApplication] != nil;
}

bool Application::IsSingleInstance() const {
  return true;  // iOS apps are always single instance
}

bool Application::IsActive() const {
  return GetLifecyclePhase() == ApplicationLifecyclePhase::Active;
}

namespace {
struct IosApplicationObservers {
  id became_active = nil;
  id resigned_active = nil;
};

IosApplicationObservers& AppObservers() {
  static auto* observers = new IosApplicationObservers;
  return *observers;
}
}  // namespace

void Application::StartEventListening() {
  auto& obs = AppObservers();
  if (obs.became_active || obs.resigned_active) {
    return;
  }
  NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
  auto on_active = CreateGuardedCallback<>(std::function<void()>([this]() {
    Emit<ApplicationActivatedEvent>();
  }));
  auto on_resign = CreateGuardedCallback<>(std::function<void()>([this]() {
    Emit<ApplicationDeactivatedEvent>();
  }));
  obs.became_active = [center addObserverForName:UIApplicationDidBecomeActiveNotification
                                          object:nil
                                           queue:[NSOperationQueue mainQueue]
                                      usingBlock:^(NSNotification*) {
                                        on_active();
                                      }];
  obs.resigned_active = [center addObserverForName:UIApplicationWillResignActiveNotification
                                            object:nil
                                             queue:[NSOperationQueue mainQueue]
                                        usingBlock:^(NSNotification*) {
                                          on_resign();
                                        }];
#if !__has_feature(objc_arc)
  [obs.became_active retain];
  [obs.resigned_active retain];
#endif
}

void Application::StopEventListening() {
  auto& obs = AppObservers();
  NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
  if (obs.became_active) {
    [center removeObserver:obs.became_active];
#if !__has_feature(objc_arc)
    [obs.became_active release];
#endif
    obs.became_active = nil;
  }
  if (obs.resigned_active) {
    [center removeObserver:obs.resigned_active];
#if !__has_feature(objc_arc)
    [obs.resigned_active release];
#endif
    obs.resigned_active = nil;
  }
}

ApplicationLifecyclePhase Application::GetLifecyclePhase() const {
  return pimpl_->GetPhase();
}

bool Application::SetBadgeLabel(const std::string& label) {
  return pimpl_->SetBadgeLabel(label);
}

std::string Application::GetBadgeLabel() const {
  return pimpl_->GetBadgeLabel();
}

bool Application::SetBrightness(Brightness brightness) {
  return pimpl_->SetBrightness(brightness);
}

Brightness Application::GetSystemBrightness() const {
  return ReadIosSystemBrightness();
}

std::string Application::GetSystemLocale() const {
  return ReadIosSystemLocale();
}

std::vector<std::string> Application::GetPreferredLanguages() const {
  return ReadIosPreferredLanguages();
}

#define NATIVEAPI_APPLICATION_CUSTOM_LIFECYCLE
#define NATIVEAPI_APPLICATION_CUSTOM_RUNNING
#define NATIVEAPI_APPLICATION_CUSTOM_SINGLE_INSTANCE
#define NATIVEAPI_APPLICATION_CUSTOM_ACTIVE
#define NATIVEAPI_APPLICATION_CUSTOM_LIFECYCLE_PHASE
#define NATIVEAPI_APPLICATION_CUSTOM_BADGE
#define NATIVEAPI_APPLICATION_CUSTOM_BRIGHTNESS
#define NATIVEAPI_APPLICATION_CUSTOM_EVENTS
#define NATIVEAPI_APPLICATION_CUSTOM_SYSTEM_BRIGHTNESS
#define NATIVEAPI_APPLICATION_CUSTOM_LOCALE
#include "../shared/stubs/application_noop.inl"

}  // namespace nativeapi
