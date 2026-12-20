#include "../../system_typography_impl.h"

#include <algorithm>
#include <cmath>

#import <Cocoa/Cocoa.h>

namespace nativeapi {

namespace {

std::string NSStringToStdString(NSString* str) {
  if (!str) {
    return {};
  }
  const char* utf8 = [str UTF8String];
  return utf8 ? std::string(utf8) : std::string();
}

int NSFontWeightToNumeric(NSFont* font) {
  if (!font) {
    return 400;
  }
  NSDictionary* traits = [font.fontDescriptor objectForKey:NSFontTraitsAttribute];
  NSNumber* weight_num = traits ? traits[NSFontWeightTrait] : nil;
  if (!weight_num) {
    return 400;
  }
  const double w = [weight_num doubleValue];
  if (w <= -0.7) return 100;
  if (w <= -0.5) return 200;
  if (w <= -0.3) return 300;
  if (w < 0.15) return 400;
  if (w < 0.27) return 500;
  if (w < 0.35) return 600;
  if (w < 0.5) return 700;
  if (w < 0.6) return 800;
  return 900;
}

SystemFontInfo ExtractFontInfo(NSFont* font, double fallback_size) {
  SystemFontInfo info{};
  if (!font) {
    info.size = fallback_size;
    info.weight = 400;
    return info;
  }
  info.family_name = NSStringToStdString(font.familyName);
  info.size = font.pointSize > 0.0 ? static_cast<double>(font.pointSize) : fallback_size;
  info.weight = NSFontWeightToNumeric(font);
  info.italic = (font.fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic) != 0;
  return info;
}

double MeasureControlHeight(NSControlSize ns_size, double fallback_height) {
  if ([NSThread isMainThread]) {
    NSButton* button = [NSButton buttonWithTitle:@"A" target:nil action:nil];
    if (button) {
      button.bezelStyle = NSBezelStyleRounded;
      button.controlSize = ns_size;
      const NSSize intrinsic = button.intrinsicContentSize;
      if (std::isfinite(intrinsic.height) && intrinsic.height > 0.0) {
        return static_cast<double>(intrinsic.height);
      }
    }
  }
  return fallback_height;
}

ControlSizingMetrics MakeMacControlSizing(ControlSize tier,
                                          NSControlSize ns_size,
                                          double fallback_height,
                                          double min_height) {
  ControlSizingMetrics m{};
  m.control_size = tier;
  m.is_native_tier = true;
  m.font_size = static_cast<double>([NSFont systemFontSizeForControlSize:ns_size]);
  m.standard_height = MeasureControlHeight(ns_size, fallback_height);
  m.min_height = std::min(min_height, m.standard_height);
  return m;
}

}  // namespace

struct SystemTypography::Impl::Platform {
  id screen_observer = nil;
  id defaults_observer = nil;
  id colors_observer = nil;
  id accessibility_observer = nil;

  void ClearObservers() {
    NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
    if (screen_observer) {
      [center removeObserver:screen_observer];
#if !__has_feature(objc_arc)
      [screen_observer release];
#endif
      screen_observer = nil;
    }
    if (defaults_observer) {
      [center removeObserver:defaults_observer];
#if !__has_feature(objc_arc)
      [defaults_observer release];
#endif
      defaults_observer = nil;
    }
    if (colors_observer) {
      [center removeObserver:colors_observer];
#if !__has_feature(objc_arc)
      [colors_observer release];
#endif
      colors_observer = nil;
    }
    if (accessibility_observer) {
      [[[NSWorkspace sharedWorkspace] notificationCenter] removeObserver:accessibility_observer];
#if !__has_feature(objc_arc)
      [accessibility_observer release];
#endif
      accessibility_observer = nil;
    }
  }

  ~Platform() { ClearObservers(); }
};

SystemTypography::Impl::Impl(SystemTypography* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

SystemTypography::Impl::~Impl() {
  StopNativeListening();
}

bool SystemTypography::Impl::IsNativeSupported() {
  return true;
}

bool SystemTypography::Impl::QueryNativeTypography(NativeTypographyData& out_data) {
  @autoreleasepool {
    NSFont* body = [NSFont systemFontOfSize:0];
    NSFont* label = [NSFont labelFontOfSize:0];
    NSFont* mono = nil;
    if (@available(macOS 10.15, *)) {
      mono = [NSFont monospacedSystemFontOfSize:0 weight:NSFontWeightRegular];
    }
    if (!mono) {
      mono = [NSFont userFixedPitchFontOfSize:0];
    }

    out_data.snapshot.valid = true;
    out_data.snapshot.body_font = ExtractFontInfo(body, 13.0);
    out_data.snapshot.label_font = ExtractFontInfo(label, 10.0);
    out_data.snapshot.monospace_font = ExtractFontInfo(mono, 13.0);
    out_data.snapshot.text_scale_factor =
        out_data.snapshot.body_font.size > 0.0 ? out_data.snapshot.body_font.size / 13.0 : 1.0;

    NSScreen* screen = [NSScreen mainScreen];
    if (!screen) {
      NSArray<NSScreen*>* screens = [NSScreen screens];
      if (screens.count > 0) {
        screen = screens[0];
      }
    }
    const double backing_scale =
        screen ? static_cast<double>(screen.backingScaleFactor) : 1.0;
    out_data.snapshot.display_scale_factor = backing_scale > 0.0 ? backing_scale : 1.0;

    out_data.control_sizing[ControlSizeToIndex(ControlSize::Mini)] =
        MakeMacControlSizing(ControlSize::Mini, NSControlSizeMini, 15.0, 14.0);
    out_data.control_sizing[ControlSizeToIndex(ControlSize::Small)] =
        MakeMacControlSizing(ControlSize::Small, NSControlSizeSmall, 17.0, 16.0);
    out_data.control_sizing[ControlSizeToIndex(ControlSize::Regular)] =
        MakeMacControlSizing(ControlSize::Regular, NSControlSizeRegular, 22.0, 20.0);
    out_data.control_sizing[ControlSizeToIndex(ControlSize::Large)] =
        MakeMacControlSizing(ControlSize::Large, NSControlSizeLarge, 28.0, 24.0);

    out_data.supported_control_sizes = {
        ControlSize::Mini,
        ControlSize::Small,
        ControlSize::Regular,
        ControlSize::Large,
    };

    bool has_native_extra_large = false;
#if defined(__MAC_26_0)
    if (@available(macOS 26.0, *)) {
      out_data.control_sizing[ControlSizeToIndex(ControlSize::ExtraLarge)] =
          MakeMacControlSizing(ControlSize::ExtraLarge, NSControlSizeExtraLarge, 34.0, 30.0);
      out_data.supported_control_sizes.push_back(ControlSize::ExtraLarge);
      has_native_extra_large = true;
    }
#endif
    if (!has_native_extra_large) {
      const auto& large = out_data.control_sizing[ControlSizeToIndex(ControlSize::Large)];
      ControlSizingMetrics xl{};
      xl.control_size = ControlSize::ExtraLarge;
      xl.is_native_tier = false;
      xl.font_size = std::round(large.font_size * 1.15);
      xl.standard_height = std::round(large.standard_height * 1.2);
      xl.min_height = std::round(large.min_height * 1.2);
      out_data.control_sizing[ControlSizeToIndex(ControlSize::ExtraLarge)] = xl;
    }

    return true;
  }
}

void SystemTypography::Impl::StartNativeListening() {
  @autoreleasepool {
    if (!platform) {
      return;
    }
    platform->ClearObservers();

    SystemTypography::Impl* self = this;
    void (^on_change)(NSNotification*) = ^(NSNotification*) {
      self->NotifyPlatformChanged();
    };

    NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
    platform->screen_observer =
        [center addObserverForName:NSApplicationDidChangeScreenParametersNotification
                            object:nil
                             queue:nil
                        usingBlock:on_change];
    platform->defaults_observer =
        [center addObserverForName:NSUserDefaultsDidChangeNotification
                            object:nil
                             queue:nil
                        usingBlock:on_change];
    platform->colors_observer =
        [center addObserverForName:NSSystemColorsDidChangeNotification
                            object:nil
                             queue:nil
                        usingBlock:on_change];
    platform->accessibility_observer =
        [[[NSWorkspace sharedWorkspace] notificationCenter]
            addObserverForName:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification
                        object:nil
                         queue:nil
                    usingBlock:on_change];
#if !__has_feature(objc_arc)
    [platform->screen_observer retain];
    [platform->defaults_observer retain];
    [platform->colors_observer retain];
    [platform->accessibility_observer retain];
#endif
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
