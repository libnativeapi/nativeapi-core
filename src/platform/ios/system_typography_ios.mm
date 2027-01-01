#include "../../system_typography_impl.h"
#include "../shared/system_typography_mobile_utils.h"

#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#if __has_feature(objc_arc)
#define NATIVEAPI_IOS_RETAIN(obj) (obj)
#define NATIVEAPI_IOS_RELEASE(obj) ((void)(obj))
#else
#define NATIVEAPI_IOS_RETAIN(obj) [(obj) retain]
#define NATIVEAPI_IOS_RELEASE(obj) [(obj) release]
#endif

namespace nativeapi {
namespace {

std::string ToStdString(NSString* value) {
  if (!value) {
    return "";
  }
  const char* utf8 = [value UTF8String];
  return utf8 ? utf8 : "";
}

int UIFontWeightToNumeric(UIFont* font) {
  if (!font) {
    return 400;
  }
  NSDictionary* traits = [font.fontDescriptor objectForKey:UIFontDescriptorTraitsAttribute];
  NSNumber* weight_num = traits ? traits[UIFontWeightTrait] : nil;
  if (!weight_num) {
    return UIAccessibilityIsBoldTextEnabled() ? 600 : 400;
  }
  const double w = [weight_num doubleValue];
  if (w <= -0.7) return 100;
  if (w <= -0.5) return 200;
  if (w <= -0.3) return 300;
  if (w < 0.15) return UIAccessibilityIsBoldTextEnabled() ? 600 : 400;
  if (w < 0.27) return 500;
  if (w < 0.35) return 600;
  if (w < 0.5) return 700;
  if (w < 0.6) return 800;
  return 900;
}

SystemFontInfo ExtractFontInfo(UIFont* font, double fallback_size) {
  SystemFontInfo info{};
  if (!font) {
    info.size = fallback_size;
    info.weight = 400;
    return info;
  }
  info.family_name = ToStdString(font.familyName);
  info.size = font.pointSize > 0.0 ? static_cast<double>(font.pointSize) : fallback_size;
  info.weight = UIFontWeightToNumeric(font);
  info.italic = (font.fontDescriptor.symbolicTraits & UIFontDescriptorTraitItalic) != 0;
  return info;
}

}  // namespace

struct SystemTypography::Impl::Platform {
  struct ObserverState {
    std::mutex mutex;
    SystemTypography::Impl* impl = nullptr;
  };

  std::shared_ptr<ObserverState> state = std::make_shared<ObserverState>();
  std::mutex observers_mutex;
  std::vector<id> observers;

  void ClearObservers() {
    std::vector<id> to_remove;
    {
      std::lock_guard<std::mutex> lock(observers_mutex);
      to_remove.swap(observers);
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

  ~Platform() {
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->impl = nullptr;
    }
    ClearObservers();
  }
};

SystemTypography::Impl::Impl(SystemTypography* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {
  platform->state->impl = this;
}

SystemTypography::Impl::~Impl() {
  StopNativeListening();
}

bool SystemTypography::Impl::IsNativeSupported() {
  return true;
}

bool SystemTypography::Impl::QueryNativeTypography(NativeTypographyData& out_data) {
  @autoreleasepool {
    UIFont* body = [UIFont preferredFontForTextStyle:UIFontTextStyleBody];
    UIFont* label = [UIFont preferredFontForTextStyle:UIFontTextStyleFootnote];
    const CGFloat body_size = (body && body.pointSize > 0.0) ? body.pointSize : 17.0;
    UIFont* mono = nil;
    if (@available(iOS 13.0, *)) {
      mono = [UIFont monospacedSystemFontOfSize:body_size weight:UIFontWeightRegular];
    }
    if (!mono) {
      mono = [UIFont fontWithName:@"Menlo" size:body_size];
    }

    double text_scale = 1.0;
    if (@available(iOS 11.0, *)) {
      const CGFloat scaled = [[UIFontMetrics defaultMetrics] scaledValueForValue:17.0];
      if (scaled > 0.0) {
        text_scale = static_cast<double>(scaled) / 17.0;
      }
    } else if (body_size > 0.0) {
      text_scale = static_cast<double>(body_size) / 17.0;
    }

    const CGFloat screen_scale = [UIScreen mainScreen].scale;

    out_data.snapshot.valid = true;
    out_data.snapshot.body_font = ExtractFontInfo(body, 17.0);
    out_data.snapshot.label_font = ExtractFontInfo(label, 13.0);
    out_data.snapshot.monospace_font = ExtractFontInfo(mono, static_cast<double>(body_size));
    out_data.snapshot.text_scale_factor = text_scale;
    out_data.snapshot.display_scale_factor =
        screen_scale > 0.0 ? static_cast<double>(screen_scale) : 1.0;

    detail::PopulateMobileControlSizing(out_data, out_data.snapshot.body_font.size, 44.0, 36.0);
    return true;
  }
}

void SystemTypography::Impl::StartNativeListening() {
  @autoreleasepool {
    if (!platform) {
      return;
    }
    platform->ClearObservers();

    NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
    NSOperationQueue* main_queue = [NSOperationQueue mainQueue];
    std::weak_ptr<Platform::ObserverState> weak = platform->state;

    NSArray<NSNotificationName>* names = @[
      UIContentSizeCategoryDidChangeNotification,
      UIAccessibilityBoldTextStatusDidChangeNotification,
    ];

    std::lock_guard<std::mutex> lock(platform->observers_mutex);
    for (NSNotificationName name in names) {
      id token = [center addObserverForName:name
                                     object:nil
                                      queue:main_queue
                                 usingBlock:^(NSNotification* /*note*/) {
                                   auto s = weak.lock();
                                   if (!s) {
                                     return;
                                   }
                                   SystemTypography::Impl* target = nullptr;
                                   {
                                     std::lock_guard<std::mutex> g(s->mutex);
                                     target = s->impl;
                                   }
                                   if (target) {
                                     target->NotifyPlatformChanged();
                                   }
                                 }];
      if (token) {
        platform->observers.push_back(NATIVEAPI_IOS_RETAIN(token));
      }
    }
  }
}

void SystemTypography::Impl::StopNativeListening() {
  @autoreleasepool {
    if (platform) {
      platform->ClearObservers();
    }
  }
}

}  // namespace nativeapi
