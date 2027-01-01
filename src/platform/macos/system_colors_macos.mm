#include "../../system_colors_impl.h"

#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "drag_drop_utils_macos.h"

namespace nativeapi::detail {
bool IsMacWindowClosed(void* ns_window);
}  // namespace nativeapi::detail

namespace {

static char kEffectiveAppearanceContext = 0;

unsigned char FloatChannelToByte(CGFloat value) {
  const double clamped = std::clamp(static_cast<double>(value), 0.0, 1.0);
  return static_cast<unsigned char>(std::clamp<long>(std::lround(clamped * 255.0), 0, 255));
}

bool ConvertNSColorToSRGB(NSColor* ns_color, nativeapi::Color& out_color) {
  if (!ns_color) {
    return false;
  }
  NSColor* srgb = [ns_color colorUsingColorSpace:[NSColorSpace sRGBColorSpace]];
  if (srgb) {
    CGFloat r = 0.0;
    CGFloat g = 0.0;
    CGFloat b = 0.0;
    CGFloat a = 0.0;
    [srgb getRed:&r green:&g blue:&b alpha:&a];
    out_color = nativeapi::Color::FromRGBA(FloatChannelToByte(r), FloatChannelToByte(g),
                                           FloatChannelToByte(b), FloatChannelToByte(a));
    return true;
  }

  CGColorRef cg = ns_color.CGColor;
  if (!cg) {
    return false;
  }
  CGColorSpaceRef srgb_space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  if (!srgb_space) {
    return false;
  }
  CGColorRef matched =
      CGColorCreateCopyByMatchingToColorSpace(srgb_space, kCGRenderingIntentDefault, cg, nullptr);
  CGColorSpaceRelease(srgb_space);
  if (!matched) {
    return false;
  }

  bool ok = false;
  const size_t count = CGColorGetNumberOfComponents(matched);
  const CGFloat* comps = CGColorGetComponents(matched);
  if (comps && count >= 4) {
    out_color =
        nativeapi::Color::FromRGBA(FloatChannelToByte(comps[0]), FloatChannelToByte(comps[1]),
                                   FloatChannelToByte(comps[2]), FloatChannelToByte(comps[3]));
    ok = true;
  } else if (comps && count == 3) {
    out_color = nativeapi::Color::FromRGBA(FloatChannelToByte(comps[0]),
                                           FloatChannelToByte(comps[1]),
                                           FloatChannelToByte(comps[2]), 255);
    ok = true;
  }
  CGColorRelease(matched);
  return ok;
}

nativeapi::SystemColorEntry ResolveEntry(NSColor* color, nativeapi::SystemColorSource source) {
  nativeapi::SystemColorEntry entry{};
  nativeapi::Color resolved{};
  if (ConvertNSColorToSRGB(color, resolved)) {
    entry.available = true;
    entry.color = resolved;
    entry.source = source;
  }
  return entry;
}

NSAppearance* ResolveSystemAppearance() {
  if (@available(macOS 10.14, *)) {
    if (NSApp) {
      if (NSAppearance* effective = NSApp.effectiveAppearance) {
        return effective;
      }
      if (NSAppearance* explicit_app = NSApp.appearance) {
        return explicit_app;
      }
    }
    NSString* style = [[NSUserDefaults standardUserDefaults] stringForKey:@"AppleInterfaceStyle"];
    const BOOL is_dark = [style isEqualToString:@"Dark"];
    const BOOL high_contrast =
        [NSWorkspace sharedWorkspace].accessibilityDisplayShouldIncreaseContrast;
    if (high_contrast) {
      return [NSAppearance appearanceNamed:is_dark
                                               ? NSAppearanceNameAccessibilityHighContrastDarkAqua
                                               : NSAppearanceNameAccessibilityHighContrastAqua];
    }
    return [NSAppearance appearanceNamed:is_dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
  }
  return [NSAppearance appearanceNamed:NSAppearanceNameAqua];
}

nativeapi::Brightness BrightnessFromAppearance(NSAppearance* appearance) {
  if (@available(macOS 10.14, *)) {
    if (appearance) {
      NSAppearanceName match = [appearance bestMatchFromAppearancesWithNames:@[
        NSAppearanceNameAqua, NSAppearanceNameDarkAqua
      ]];
      if ([match isEqualToString:NSAppearanceNameDarkAqua]) {
        return nativeapi::Brightness::Dark;
      }
      return nativeapi::Brightness::Light;
    }
  }
  return nativeapi::Brightness::Light;
}

bool IsHighContrastAppearance(NSAppearance* appearance) {
  if ([NSWorkspace sharedWorkspace].accessibilityDisplayShouldIncreaseContrast) {
    return true;
  }
  if (@available(macOS 10.14, *)) {
    if (appearance && appearance.name) {
      return [appearance.name rangeOfString:@"HighContrast"].location != NSNotFound;
    }
  }
  return false;
}

void PopulateMacSnapshot(NSAppearance* appearance,
                         nativeapi::WindowId window_id,
                         bool window_active,
                         nativeapi::SystemColorsSnapshot& out_snapshot) {
  const bool high_contrast = IsHighContrastAppearance(appearance);
  const nativeapi::SystemColorSource primary_source =
      high_contrast ? nativeapi::SystemColorSource::HighContrast
                    : nativeapi::SystemColorSource::Native;

  auto resolve_all = [&]() {
    out_snapshot.valid = true;
    out_snapshot.window_id = window_id;
    out_snapshot.backend = nativeapi::SystemColorBackend::Native;
    out_snapshot.color_space = nativeapi::SystemColorSpace::SRGB;
    out_snapshot.effective_brightness = BrightnessFromAppearance(appearance);
    out_snapshot.high_contrast = high_contrast;
    out_snapshot.window_active = window_active;
    if (@available(macOS 10.14, *)) {
      out_snapshot.per_window_appearance_supported = true;
    } else {
      out_snapshot.per_window_appearance_supported = false;
    }

    out_snapshot.primary_text = ResolveEntry([NSColor labelColor], primary_source);
    out_snapshot.secondary_text = ResolveEntry([NSColor secondaryLabelColor], primary_source);
    out_snapshot.disabled_text = ResolveEntry([NSColor disabledControlTextColor], primary_source);
    out_snapshot.window_background = ResolveEntry([NSColor windowBackgroundColor], primary_source);
    out_snapshot.control_background =
        ResolveEntry([NSColor controlBackgroundColor], primary_source);

    if (@available(macOS 10.14, *)) {
      out_snapshot.separator = ResolveEntry([NSColor separatorColor], primary_source);
      out_snapshot.accent = ResolveEntry([NSColor controlAccentColor], primary_source);
      out_snapshot.selected_background =
          ResolveEntry([NSColor selectedContentBackgroundColor], primary_source);
      out_snapshot.selected_text =
          ResolveEntry([NSColor alternateSelectedControlTextColor], primary_source);
      out_snapshot.unfocused_selected_background =
          ResolveEntry([NSColor unemphasizedSelectedContentBackgroundColor], primary_source);
      out_snapshot.unfocused_selected_text =
          ResolveEntry([NSColor unemphasizedSelectedTextColor], primary_source);
#if __MAC_OS_X_VERSION_MIN_REQUIRED < 101400
    } else {
      out_snapshot.separator = ResolveEntry([NSColor gridColor],
                                            nativeapi::SystemColorSource::Derived);
      out_snapshot.accent = ResolveEntry([NSColor selectedControlColor],
                                         nativeapi::SystemColorSource::Derived);
      out_snapshot.selected_background =
          ResolveEntry([NSColor alternateSelectedControlColor], primary_source);
      out_snapshot.selected_text =
          ResolveEntry([NSColor alternateSelectedControlTextColor], primary_source);
      out_snapshot.unfocused_selected_background =
          ResolveEntry([NSColor secondarySelectedControlColor], primary_source);
      out_snapshot.unfocused_selected_text =
          ResolveEntry([NSColor controlTextColor], nativeapi::SystemColorSource::Derived);
#endif
    }

    out_snapshot.focus_ring = ResolveEntry([NSColor keyboardFocusIndicatorColor], primary_source);
  };

  if (@available(macOS 11.0, *)) {
    if (appearance) {
      [appearance performAsCurrentDrawingAppearance:^{
        resolve_all();
      }];
      return;
    }
#if __MAC_OS_X_VERSION_MIN_REQUIRED < 110000
  } else if (@available(macOS 10.14, *)) {
    if (appearance) {
      NSAppearance* previous = [NSAppearance currentAppearance];
      [NSAppearance setCurrentAppearance:appearance];
      resolve_all();
      [NSAppearance setCurrentAppearance:previous];
      return;
    }
#endif
  }
  resolve_all();
}

}  // namespace

@interface NativeApiSystemColorsWindowObserver : NSObject
@property(nonatomic, assign) nativeapi::SystemColorsInternal::Impl* impl;
@property(nonatomic, assign) nativeapi::WindowId windowId;
@property(nonatomic, assign) NSWindow* window;
@property(nonatomic, assign) BOOL observing;
@property(nonatomic, assign) BOOL kvoInstalled;
@end

@implementation NativeApiSystemColorsWindowObserver {
  std::vector<id> _tokens;
}

- (instancetype)initWithImpl:(nativeapi::SystemColorsInternal::Impl*)impl
                    windowId:(nativeapi::WindowId)windowId
                      window:(NSWindow*)window {
  self = [super init];
  if (self) {
    _impl = impl;
    _windowId = windowId;
    _window = window;
    _observing = YES;
    _kvoInstalled = NO;

    if (@available(macOS 10.14, *)) {
      [_window addObserver:self
                forKeyPath:@"effectiveAppearance"
                   options:0
                   context:&kEffectiveAppearanceContext];
      _kvoInstalled = YES;
    }

    NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
#if __has_feature(objc_arc)
    __weak NativeApiSystemColorsWindowObserver* weak_self = self;
#else
    NativeApiSystemColorsWindowObserver* weak_self = self;
#endif
    auto add_activation = [&](NSNotificationName name) {
      id token = [center addObserverForName:name
                                     object:_window
                                      queue:nil
                                 usingBlock:^(NSNotification*) {
                                   if (!weak_self.observing || !weak_self.impl) {
                                     return;
                                   }
                                   weak_self.impl->NotifyPlatformWindowChanged(
                                       weak_self.windowId,
                                       nativeapi::SystemColorChangeReason::WindowActivation);
                                 }];
      if (token) {
        _tokens.push_back(nativeapi::RetainIfManual(token));
      }
    };

    add_activation(NSWindowDidBecomeKeyNotification);
    add_activation(NSWindowDidResignKeyNotification);
    add_activation(NSWindowDidBecomeMainNotification);
    add_activation(NSWindowDidResignMainNotification);

    id close_token = [center addObserverForName:NSWindowWillCloseNotification
                                         object:_window
                                          queue:nil
                                     usingBlock:^(NSNotification*) {
                                       nativeapi::SystemColorsInternal::Impl* target = weak_self.impl;
                                       nativeapi::WindowId wid = weak_self.windowId;
                                       [weak_self stopObserving];
                                       if (target) {
                                         target->NotifyPlatformWindowDestroyed(wid);
                                       }
                                     }];
    if (close_token) {
      _tokens.push_back(nativeapi::RetainIfManual(close_token));
    }
  }
  return self;
}

- (void)observeValueForKeyPath:(NSString*)keyPath
                      ofObject:(id)object
                        change:(NSDictionary<NSKeyValueChangeKey, id>*)change
                       context:(void*)context {
  if (context == &kEffectiveAppearanceContext) {
    if (_observing && _impl) {
      _impl->NotifyPlatformWindowChanged(_windowId,
                                         nativeapi::SystemColorChangeReason::WindowAppearance);
    }
    return;
  }
  [super observeValueForKeyPath:keyPath ofObject:object change:change context:context];
}

- (void)stopObserving {
  if (!_observing) {
    return;
  }
  _observing = NO;
  if (_kvoInstalled && _window) {
    @try {
      [_window removeObserver:self
                   forKeyPath:@"effectiveAppearance"
                      context:&kEffectiveAppearanceContext];
    } @catch (NSException*) {
    }
    _kvoInstalled = NO;
  }
  NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
  for (id token : _tokens) {
    [center removeObserver:token];
    nativeapi::ReleaseIfManual(token);
  }
  _tokens.clear();
  _window = nil;
  _impl = nullptr;
}

- (void)dealloc {
  [self stopObserving];
#if !__has_feature(objc_arc)
  [super dealloc];
#endif
}

@end

namespace nativeapi {

struct SystemColors::Impl::Platform {
  std::mutex observer_mutex;
  std::vector<std::pair<NSNotificationCenter*, id>> system_observers;
  std::unordered_map<WindowId, NativeApiSystemColorsWindowObserver*> window_observers;

  void AddSystemObserver(NSNotificationCenter* center,
                         NSNotificationName name,
                         void (^handler)(NSNotification*)) {
    if (id obs = [center addObserverForName:name object:nil queue:nil usingBlock:handler]) {
      system_observers.emplace_back(center, RetainIfManual(obs));
    }
  }

  void ClearSystemObservers() {
    std::vector<std::pair<NSNotificationCenter*, id>> to_remove;
    {
      std::lock_guard<std::mutex> lock(observer_mutex);
      to_remove.swap(system_observers);
    }
    for (auto& [center, obs] : to_remove) {
      [center removeObserver:obs];
      ReleaseIfManual(obs);
    }
  }

  void RemoveWindowObserver(WindowId window_id) {
    NativeApiSystemColorsWindowObserver* obs = nil;
    {
      std::lock_guard<std::mutex> lock(observer_mutex);
      auto it = window_observers.find(window_id);
      if (it != window_observers.end()) {
        obs = it->second;
        window_observers.erase(it);
      }
    }
    if (obs) {
      [obs stopObserving];
      ReleaseIfManual(obs);
    }
  }

  void ClearWindowObservers() {
    std::unordered_map<WindowId, NativeApiSystemColorsWindowObserver*> to_remove;
    {
      std::lock_guard<std::mutex> lock(observer_mutex);
      to_remove.swap(window_observers);
    }
    for (auto& [id, obs] : to_remove) {
      (void)id;
      if (obs) {
        [obs stopObserving];
        ReleaseIfManual(obs);
      }
    }
  }

  ~Platform() {
    ClearSystemObservers();
    ClearWindowObservers();
  }
};

SystemColors::Impl::Impl(SystemColors* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

SystemColors::Impl::~Impl() {
  ShutdownAll();
}

bool SystemColors::Impl::IsNativeSupported() {
  return true;
}

bool SystemColors::Impl::IsNativeBackendSupported(SystemColorBackend backend) {
  return backend == SystemColorBackend::Auto || backend == SystemColorBackend::Native;
}

bool SystemColors::Impl::IsNativePerWindowAppearanceSupported(SystemColorBackend backend) {
  if (!IsNativeBackendSupported(backend)) {
    return false;
  }
  if (@available(macOS 10.14, *)) {
    return true;
  }
  return false;
}

bool SystemColors::Impl::QueryNativeSystemSnapshot(SystemColorBackend backend,
                                                   SystemColorsSnapshot& out_snapshot) {
  if (!IsNativeBackendSupported(backend)) {
    return false;
  }
  @autoreleasepool {
    NSAppearance* appearance = ResolveSystemAppearance();
    PopulateMacSnapshot(appearance, IdAllocator::kInvalidId, false, out_snapshot);
    return out_snapshot.valid;
  }
}

bool SystemColors::Impl::QueryNativeWindowSnapshot(const std::shared_ptr<Window>& window,
                                                   SystemColorBackend backend,
                                                   SystemColorsSnapshot& out_snapshot) {
  if (!window || !IsNativeBackendSupported(backend)) {
    return false;
  }
  void* native = window->GetNativeObject();
  if (!native || detail::IsMacWindowClosed(native)) {
    return false;
  }
  @autoreleasepool {
    NSWindow* ns_window = (__bridge NSWindow*)native;
    if (!ns_window) {
      return false;
    }
    NSAppearance* appearance = nil;
    if (@available(macOS 10.14, *)) {
      // A hidden window may retain its previous effectiveAppearance until
      // the next AppKit update. Respect explicit overrides synchronously.
      appearance = ns_window.appearance ?: NSApp.appearance ?: ns_window.effectiveAppearance;
    }
    if (!appearance) {
      appearance = ResolveSystemAppearance();
    }
    const bool active = [ns_window isKeyWindow] || [ns_window isMainWindow];
    PopulateMacSnapshot(appearance, window->GetId(), active, out_snapshot);
    return out_snapshot.valid;
  }
}

void SystemColors::Impl::StartNativeSystemListening() {
  @autoreleasepool {
    if (!platform) {
      return;
    }
    platform->ClearSystemObservers();

    SystemColorsInternal::Impl* self = this;
    std::lock_guard<std::mutex> lock(platform->observer_mutex);

    NSDistributedNotificationCenter* dist = [NSDistributedNotificationCenter defaultCenter];
    platform->AddSystemObserver(dist, @"AppleInterfaceThemeChangedNotification",
                                ^(NSNotification*) {
                                  self->NotifyPlatformSystemChanged(
                                      SystemColorChangeReason::Theme);
                                });
    platform->AddSystemObserver(dist, @"AppleColorPreferencesChangedNotification",
                                ^(NSNotification*) {
                                  self->NotifyPlatformSystemChanged(
                                      SystemColorChangeReason::AccentColor);
                                });
    platform->AddSystemObserver(dist, @"AppleAquaColorVariantChanged",
                                ^(NSNotification*) {
                                  self->NotifyPlatformSystemChanged(
                                      SystemColorChangeReason::AccentColor);
                                });

    NSNotificationCenter* app_center = [NSNotificationCenter defaultCenter];
    platform->AddSystemObserver(app_center, NSSystemColorsDidChangeNotification,
                                ^(NSNotification*) {
                                  self->NotifyPlatformSystemChanged(
                                      SystemColorChangeReason::AccentColor);
                                });

    NSNotificationCenter* ws_center = [[NSWorkspace sharedWorkspace] notificationCenter];
    platform->AddSystemObserver(ws_center,
                                NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification,
                                ^(NSNotification*) {
                                  self->NotifyPlatformSystemChanged(
                                      SystemColorChangeReason::HighContrast);
                                });
  }
}

void SystemColors::Impl::StopNativeSystemListening() {
  @autoreleasepool {
    if (platform) {
      platform->ClearSystemObservers();
    }
  }
}

void SystemColors::Impl::StartNativeWindowListening(WindowId window_id,
                                                    const std::shared_ptr<Window>& window) {
  if (!platform || !window) {
    return;
  }
  void* native = window->GetNativeObject();
  if (!native || detail::IsMacWindowClosed(native)) {
    return;
  }
  @autoreleasepool {
    NSWindow* ns_window = (__bridge NSWindow*)native;
    if (!ns_window) {
      return;
    }
    platform->RemoveWindowObserver(window_id);
    NativeApiSystemColorsWindowObserver* obs =
        [[NativeApiSystemColorsWindowObserver alloc] initWithImpl:this
                                                         windowId:window_id
                                                           window:ns_window];
    if (!obs) {
      return;
    }
    std::lock_guard<std::mutex> lock(platform->observer_mutex);
    platform->window_observers[window_id] = obs;  // init returns +1 under MRC
  }
}

void SystemColors::Impl::StopNativeWindowListening(WindowId window_id) {
  @autoreleasepool {
    if (platform) {
      platform->RemoveWindowObserver(window_id);
    }
  }
}

void SystemColors::Impl::StopAllNativeWindowListening() {
  @autoreleasepool {
    if (platform) {
      platform->ClearWindowObservers();
    }
  }
}

}  // namespace nativeapi
