#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <objc/runtime.h>

#include <cmath>
#include <mutex>
#include <string>
#include <unordered_map>

#include "../../window.h"
#include "../../window_close_dispatch.h"
#include "../../window_manager.h"
#include "../../window_mobile_helpers.h"
#include "../../window_registry.h"
#include "ios_runtime.h"

namespace nativeapi::ios {
void EmitWindowEvent(const WindowEvent& event);
void InvalidateWindowCloseState(WindowId id);
}  // namespace nativeapi::ios

namespace {

using nativeapi::Brightness;
using nativeapi::EdgeInsets;
using nativeapi::Rectangle;
using nativeapi::WindowId;
using nativeapi::WindowOrientation;
using nativeapi::WindowSafeAreaInsetsChangedEvent;
using nativeapi::detail::ComputeKeyboardBottomInset;
using nativeapi::detail::EdgeInsetsAlmostEqual;
using nativeapi::detail::IsValidBrightness;
using nativeapi::detail::IsValidWindowOrientation;
using nativeapi::detail::KeepScreenOnRegistry;
using nativeapi::detail::NormalizeScreenLuminance;

static const void* kIosWindowStateKey = &kIosWindowStateKey;

void RunOnMainSync(void (^block)(void)) {
  if (!block) return;
  if ([NSThread isMainThread]) {
    block();
  } else {
    dispatch_sync(dispatch_get_main_queue(), block);
  }
}

KeepScreenOnRegistry& IosKeepScreenOnRegistry() {
  static auto* registry = new KeepScreenOnRegistry(
      []() -> bool {
        if ([NSThread isMainThread]) {
          UIApplication* app = [UIApplication sharedApplication];
          if (app) {
            app.idleTimerDisabled = YES;
          }
        } else {
          dispatch_async(dispatch_get_main_queue(), ^{
            UIApplication* app = [UIApplication sharedApplication];
            if (app) {
              app.idleTimerDisabled = YES;
            }
          });
        }
        return true;
      },
      []() {
        if ([NSThread isMainThread]) {
          UIApplication* app = [UIApplication sharedApplication];
          if (app) {
            app.idleTimerDisabled = NO;
          }
        } else {
          dispatch_async(dispatch_get_main_queue(), ^{
            UIApplication* app = [UIApplication sharedApplication];
            if (app) {
              app.idleTimerDisabled = NO;
            }
          });
        }
      });
  return *registry;
}

uintptr_t IosWindowKey(UIWindow* window) {
  return reinterpret_cast<uintptr_t>((__bridge void*)window);
}

EdgeInsets ReadUiWindowSafeAreaInsets(UIWindow* window) {
  if (!window) {
    return {0.0, 0.0, 0.0, 0.0};
  }
  if (@available(iOS 11.0, *)) {
    const UIEdgeInsets insets = window.safeAreaInsets;
    return {static_cast<double>(insets.top), static_cast<double>(insets.right),
            static_cast<double>(insets.bottom), static_cast<double>(insets.left)};
  }
  return {0.0, 0.0, 0.0, 0.0};
}

UIInterfaceOrientationMask ToIosOrientationMask(WindowOrientation orientation, UIWindow* window) {
  switch (orientation) {
    case WindowOrientation::Portrait:
      return UIInterfaceOrientationMaskPortrait;
    case WindowOrientation::Landscape:
      return UIInterfaceOrientationMaskLandscapeRight;
    case WindowOrientation::PortraitInverted:
      return UIInterfaceOrientationMaskPortraitUpsideDown;
    case WindowOrientation::LandscapeInverted:
      return UIInterfaceOrientationMaskLandscapeLeft;
    case WindowOrientation::SensorLandscape:
      return UIInterfaceOrientationMaskLandscape;
    case WindowOrientation::UserLocked: {
      UIInterfaceOrientation current = UIInterfaceOrientationPortrait;
      if (@available(iOS 13.0, *)) {
        if (window && window.windowScene) {
          current = window.windowScene.interfaceOrientation;
        }
      }
      switch (current) {
        case UIInterfaceOrientationPortraitUpsideDown:
          return UIInterfaceOrientationMaskPortraitUpsideDown;
        case UIInterfaceOrientationLandscapeLeft:
          return UIInterfaceOrientationMaskLandscapeLeft;
        case UIInterfaceOrientationLandscapeRight:
          return UIInterfaceOrientationMaskLandscapeRight;
        case UIInterfaceOrientationPortrait:
        default:
          return UIInterfaceOrientationMaskPortrait;
      }
    }
    case WindowOrientation::Sensor:
    case WindowOrientation::Unspecified:
    default:
      return UIInterfaceOrientationMaskAll;
  }
}

UIStatusBarStyle ToIosStatusBarStyle(Brightness brightness) {
  switch (brightness) {
    case Brightness::Light:
      return UIStatusBarStyleLightContent;
    case Brightness::Dark:
      if (@available(iOS 13.0, *)) {
        return UIStatusBarStyleDarkContent;
      }
      return UIStatusBarStyleDefault;
    case Brightness::System:
    default:
      return UIStatusBarStyleDefault;
  }
}

}  // namespace

@interface NativeApiIosWindowState : NSObject
@property(nonatomic, strong) NSHashTable* windowTable;
@property(nonatomic, assign) WindowId windowId;
@property(nonatomic, assign) uintptr_t windowKey;
@property(nonatomic, assign) EdgeInsets safeAreaInsets;
@property(nonatomic, assign) EdgeInsets keyboardInsets;
@property(nonatomic, assign) BOOL edgeToEdge;
@property(nonatomic, assign) Brightness systemBarContentBrightness;
@property(nonatomic, assign) WindowOrientation preferredOrientation;
@property(nonatomic, assign) double luminanceOverride;
@property(nonatomic, assign) double savedSystemLuminance;
@property(nonatomic, strong) NSMutableArray* observers;
- (instancetype)initWithWindow:(UIWindow*)window windowId:(WindowId)windowId;
- (UIWindow*)uiWindow;
- (void)refreshInsetsAndNotify:(BOOL)notify;
- (void)handleKeyboardNotification:(NSNotification*)notification hiding:(BOOL)hiding;
@end

@implementation NativeApiIosWindowState

- (instancetype)initWithWindow:(UIWindow*)window windowId:(WindowId)windowId {
  self = [super init];
  if (self) {
    self.windowTable = [NSHashTable weakObjectsHashTable];
    if (window) {
      [self.windowTable addObject:window];
    }
    _windowId = windowId;
    _windowKey = IosWindowKey(window);
    _safeAreaInsets = ReadUiWindowSafeAreaInsets(window);
    _keyboardInsets = EdgeInsets{0.0, 0.0, 0.0, 0.0};
    _edgeToEdge = YES;
    _systemBarContentBrightness = Brightness::System;
    _preferredOrientation = WindowOrientation::Unspecified;
    _luminanceOverride = -1.0;
    _savedSystemLuminance = -1.0;
    _observers = [[NSMutableArray alloc] init];

    if (window) {
      NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
      // Avoid a retain cycle between _observers and self under both ARC and MRC.
#if __has_feature(objc_arc)
      __weak NativeApiIosWindowState* weakSelf = self;
#else
      __block NativeApiIosWindowState* weakSelf = self;
#endif

      id kbChange = [center
          addObserverForName:UIKeyboardWillChangeFrameNotification
                      object:nil
                       queue:[NSOperationQueue mainQueue]
                  usingBlock:^(NSNotification* note) {
                    NativeApiIosWindowState* strongSelf = weakSelf;
                    if (!strongSelf) return;
                    [strongSelf handleKeyboardNotification:note hiding:NO];
                  }];
      id kbDidChange = [center
          addObserverForName:UIKeyboardDidChangeFrameNotification
                      object:nil
                       queue:[NSOperationQueue mainQueue]
                  usingBlock:^(NSNotification* note) {
                    NativeApiIosWindowState* strongSelf = weakSelf;
                    if (!strongSelf) return;
                    [strongSelf handleKeyboardNotification:note hiding:NO];
                  }];
      id kbHide = [center
          addObserverForName:UIKeyboardWillHideNotification
                      object:nil
                       queue:[NSOperationQueue mainQueue]
                  usingBlock:^(NSNotification* note) {
                    NativeApiIosWindowState* strongSelf = weakSelf;
                    if (!strongSelf) return;
                    [strongSelf handleKeyboardNotification:note hiding:YES];
                  }];
      id winVisible = [center
          addObserverForName:UIWindowDidBecomeVisibleNotification
                      object:window
                       queue:[NSOperationQueue mainQueue]
                  usingBlock:^(NSNotification*) {
                    NativeApiIosWindowState* strongSelf = weakSelf;
                    if (!strongSelf) return;
                    IosKeepScreenOnRegistry().SetVisible(strongSelf.windowKey, true);
                    [strongSelf refreshInsetsAndNotify:YES];
                  }];
      id winHidden = [center
          addObserverForName:UIWindowDidBecomeHiddenNotification
                      object:window
                       queue:[NSOperationQueue mainQueue]
                  usingBlock:^(NSNotification*) {
                    NativeApiIosWindowState* strongSelf = weakSelf;
                    if (!strongSelf) return;
                    IosKeepScreenOnRegistry().SetVisible(strongSelf.windowKey, false);
                  }];
      id winKey = [center
          addObserverForName:UIWindowDidBecomeKeyNotification
                      object:window
                       queue:[NSOperationQueue mainQueue]
                  usingBlock:^(NSNotification*) {
                    NativeApiIosWindowState* strongSelf = weakSelf;
                    if (!strongSelf) return;
                    [strongSelf refreshInsetsAndNotify:YES];
                    if (strongSelf.windowId != nativeapi::IdAllocator::kInvalidId) {
                      nativeapi::ios::EmitWindowEvent(
                          nativeapi::WindowFocusedEvent(strongSelf.windowId));
                      nativeapi::ios::EmitWindowEvent(
                          nativeapi::WindowBecameKeyEvent(strongSelf.windowId));
                    }
                  }];
      id winResignKey = [center
          addObserverForName:UIWindowDidResignKeyNotification
                      object:window
                       queue:[NSOperationQueue mainQueue]
                  usingBlock:^(NSNotification*) {
                    NativeApiIosWindowState* strongSelf = weakSelf;
                    if (!strongSelf) return;
                    if (strongSelf.windowId != nativeapi::IdAllocator::kInvalidId) {
                      nativeapi::ios::EmitWindowEvent(
                          nativeapi::WindowResignedKeyEvent(strongSelf.windowId));
                      nativeapi::ios::EmitWindowEvent(
                          nativeapi::WindowBlurredEvent(strongSelf.windowId));
                    }
                  }];
      id orientationChange = [center
          addObserverForName:UIDeviceOrientationDidChangeNotification
                      object:nil
                       queue:[NSOperationQueue mainQueue]
                  usingBlock:^(NSNotification*) {
                    NativeApiIosWindowState* strongSelf = weakSelf;
                    if (!strongSelf) return;
                    [strongSelf refreshInsetsAndNotify:YES];
                  }];

      [_observers addObject:kbChange];
      [_observers addObject:kbDidChange];
      [_observers addObject:kbHide];
      [_observers addObject:winVisible];
      [_observers addObject:winHidden];
      [_observers addObject:winKey];
      [_observers addObject:winResignKey];
      [_observers addObject:orientationChange];
    }
  }
  return self;
}

- (void)dealloc {
  NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
  for (id observer in _observers) {
    [center removeObserver:observer];
  }
  [_observers removeAllObjects];

  const uintptr_t key = _windowKey;
  if ([NSThread isMainThread]) {
    IosKeepScreenOnRegistry().Unregister(key);
  } else {
    dispatch_async(dispatch_get_main_queue(), ^{
      IosKeepScreenOnRegistry().Unregister(key);
    });
  }
  if (_savedSystemLuminance >= 0.0) {
    double restored = _savedSystemLuminance;
    _savedSystemLuminance = -1.0;
    dispatch_async(dispatch_get_main_queue(), ^{
      UIScreen* screen = [UIScreen mainScreen];
      if (screen) {
        screen.brightness = static_cast<CGFloat>(restored);
      }
    });
  }
  nativeapi::ios::InvalidateWindowCloseState(_windowId);

#if !__has_feature(objc_arc)
  [_observers release];
  [_windowTable release];
  [super dealloc];
#endif
}

- (UIWindow*)uiWindow {
  return (UIWindow*)self.windowTable.anyObject;
}

- (void)refreshInsetsAndNotify:(BOOL)notify {
  UIWindow* window = [self uiWindow];
  if (!window) return;
  const EdgeInsets nextSafe = ReadUiWindowSafeAreaInsets(window);
  const bool changed = !EdgeInsetsAlmostEqual(self.safeAreaInsets, nextSafe);
  self.safeAreaInsets = nextSafe;
  if (notify && changed && self.windowId != nativeapi::IdAllocator::kInvalidId) {
    WindowSafeAreaInsetsChangedEvent event(self.windowId, self.safeAreaInsets, self.keyboardInsets);
    nativeapi::ios::EmitWindowEvent(event);
  }
}

- (void)handleKeyboardNotification:(NSNotification*)notification hiding:(BOOL)hiding {
  UIWindow* window = [self uiWindow];
  if (!window) return;

  const EdgeInsets nextSafe = ReadUiWindowSafeAreaInsets(window);
  EdgeInsets nextKb{0.0, 0.0, 0.0, 0.0};
  if (!hiding && notification.userInfo) {
    NSValue* frameValue = notification.userInfo[UIKeyboardFrameEndUserInfoKey];
    if (frameValue) {
      const CGRect screenKb = [frameValue CGRectValue];
      const CGRect localKb = [window convertRect:screenKb fromWindow:nil];
      const CGRect bounds = window.bounds;
      const Rectangle winRect{static_cast<double>(bounds.origin.x),
                              static_cast<double>(bounds.origin.y),
                              static_cast<double>(bounds.size.width),
                              static_cast<double>(bounds.size.height)};
      const Rectangle kbRect{static_cast<double>(localKb.origin.x),
                             static_cast<double>(localKb.origin.y),
                             static_cast<double>(localKb.size.width),
                             static_cast<double>(localKb.size.height)};
      nextKb = ComputeKeyboardBottomInset(winRect, kbRect);
    }
  }

  const bool changed = !EdgeInsetsAlmostEqual(self.safeAreaInsets, nextSafe) ||
                       !EdgeInsetsAlmostEqual(self.keyboardInsets, nextKb);
  self.safeAreaInsets = nextSafe;
  self.keyboardInsets = nextKb;

  if (changed && self.windowId != nativeapi::IdAllocator::kInvalidId) {
    WindowSafeAreaInsetsChangedEvent event(self.windowId, self.safeAreaInsets, self.keyboardInsets);
    nativeapi::ios::EmitWindowEvent(event);
  }
}

@end

namespace nativeapi {

namespace {

WindowId ResolveIosWindowId(UIWindow* window) {
  if (!window)
    return IdAllocator::kInvalidId;

  static std::unordered_map<void*, WindowId> window_id_map;
  static std::mutex map_mutex;

  std::lock_guard<std::mutex> lock(map_mutex);
  void* key = (__bridge void*)window;
  auto it = window_id_map.find(key);
  if (it != window_id_map.end())
    return it->second;

  WindowId new_id = IdAllocator::Allocate<Window>();
  if (new_id != IdAllocator::kInvalidId)
    window_id_map[key] = new_id;
  return new_id;
}

NativeApiIosWindowState* GetIosWindowState(UIWindow* window, bool create) {
  if (!window)
    return nil;
  NativeApiIosWindowState* state = objc_getAssociatedObject(window, kIosWindowStateKey);
  if (!state && create) {
    state = [[NativeApiIosWindowState alloc] initWithWindow:window
                                                   windowId:ResolveIosWindowId(window)];
    objc_setAssociatedObject(window, kIosWindowStateKey, state, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
#if !__has_feature(objc_arc)
    [state release];
#endif
  }
  return state;
}

}  // namespace

class Window::Impl {
 public:
  explicit Impl(UIWindow* window) : ui_window_(window) {
#if !__has_feature(objc_arc)
    [ui_window_ retain];
#endif
    if (ui_window_) {
      RunOnMainSync(^{
        GetIosWindowState(ui_window_, true);
      });
    }
  }
  ~Impl() {
#if !__has_feature(objc_arc)
    [ui_window_ release];
#endif
  }
  UIWindow* ui_window_;
};

Window::Window() : pimpl_(std::make_unique<Impl>(nil)) {}

Window::Window(void* window) : pimpl_(std::make_unique<Impl>((__bridge UIWindow*)window)) {}

Window::~Window() {
  ShutdownEmitter();
}

WindowId Window::GetId() const {
  return ResolveIosWindowId(pimpl_->ui_window_);
}

void Window::Focus() {
  if (pimpl_->ui_window_)
    [pimpl_->ui_window_ makeKeyWindow];
}

void Window::Blur() {
  if (pimpl_->ui_window_)
    [pimpl_->ui_window_ resignKeyWindow];
}

bool Window::IsFocused() const {
  return pimpl_->ui_window_ && [pimpl_->ui_window_ isKeyWindow];
}

bool Window::IsKeyWindow() const {
  return pimpl_->ui_window_ && [pimpl_->ui_window_ isKeyWindow];
}

bool Window::IsKeyWindowSupported() {
  return true;
}

bool Window::IsMainWindow() const {
  return false;
}

bool Window::IsMainWindowSupported() {
  return false;
}

void Window::Show() {
  if (pimpl_->ui_window_) {
    pimpl_->ui_window_.hidden = NO;
    [pimpl_->ui_window_ makeKeyAndVisible];
    IosKeepScreenOnRegistry().SetVisible(IosWindowKey(pimpl_->ui_window_), true);
  }
}

void Window::ShowInactive() {
  if (pimpl_->ui_window_)
    Show();
}

void Window::Hide() {
  if (pimpl_->ui_window_) {
    IosKeepScreenOnRegistry().SetVisible(IosWindowKey(pimpl_->ui_window_), false);
    pimpl_->ui_window_.hidden = YES;
  }
}

bool Window::IsVisible() const {
  return pimpl_->ui_window_ && !pimpl_->ui_window_.hidden;
}

void Window::Minimize() {}

void Window::Restore() {
  if (pimpl_->ui_window_) {
    [pimpl_->ui_window_ makeKeyAndVisible];
    IosKeepScreenOnRegistry().SetVisible(IosWindowKey(pimpl_->ui_window_), true);
  }
}

bool Window::IsMinimized() const { return false; }

void Window::SetFullScreen(bool is_full_screen) {
  if (pimpl_->ui_window_) {
    if (UIViewController* rootVC = pimpl_->ui_window_.rootViewController) {
      rootVC.modalPresentationStyle =
          is_full_screen ? UIModalPresentationFullScreen : UIModalPresentationPageSheet;
    }
  }
}

bool Window::IsFullScreen() const {
  if (!pimpl_->ui_window_)
    return false;
  UIViewController* rootVC = pimpl_->ui_window_.rootViewController;
  return rootVC && rootVC.modalPresentationStyle == UIModalPresentationFullScreen;
}

void Window::SetBounds(Rectangle bounds) {
  if (pimpl_->ui_window_)
    pimpl_->ui_window_.frame = CGRectMake(bounds.x, bounds.y, bounds.width, bounds.height);
}

Rectangle Window::GetBounds() const {
  if (!pimpl_->ui_window_)
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  CGRect frame = pimpl_->ui_window_.frame;
  return Rectangle{static_cast<double>(frame.origin.x), static_cast<double>(frame.origin.y),
                   static_cast<double>(frame.size.width), static_cast<double>(frame.size.height)};
}

void Window::SetSize(Size size, bool animate) {
  if (!pimpl_->ui_window_)
    return;
  CGRect frame = pimpl_->ui_window_.frame;
  frame.size.width = size.width;
  frame.size.height = size.height;
  if (animate) {
    [UIView animateWithDuration:0.3
                     animations:^{
                       pimpl_->ui_window_.frame = frame;
                     }];
  } else {
    pimpl_->ui_window_.frame = frame;
  }
}

Size Window::GetSize() const {
  if (!pimpl_->ui_window_)
    return Size{0.0, 0.0};
  CGSize size = pimpl_->ui_window_.frame.size;
  return Size{static_cast<double>(size.width), static_cast<double>(size.height)};
}

Point Window::ClientToScreen(Point client_point) const {
  if (!pimpl_->ui_window_)
    return {0.0, 0.0};
  CGRect frame = pimpl_->ui_window_.frame;
  return {static_cast<double>(frame.origin.x) + client_point.x,
          static_cast<double>(frame.origin.y) + client_point.y};
}

Point Window::ScreenToClient(Point screen_point) const {
  if (!pimpl_->ui_window_)
    return {0.0, 0.0};
  CGRect frame = pimpl_->ui_window_.frame;
  return {screen_point.x - static_cast<double>(frame.origin.x),
          screen_point.y - static_cast<double>(frame.origin.y)};
}

double Window::GetScaleFactor() const {
  if (!pimpl_->ui_window_)
    return 1.0;
  UIScreen* screen = pimpl_->ui_window_.screen ?: [UIScreen mainScreen];
  const double scale = screen ? static_cast<double>(screen.scale) : 1.0;
  return (std::isfinite(scale) && scale > 0.0) ? scale : 1.0;
}

void Window::SetPosition(Point point) {
  if (!pimpl_->ui_window_)
    return;
  CGRect frame = pimpl_->ui_window_.frame;
  frame.origin.x = point.x;
  frame.origin.y = point.y;
  pimpl_->ui_window_.frame = frame;
}

Point Window::GetPosition() const {
  if (!pimpl_->ui_window_)
    return Point{0, 0};
  CGPoint origin = pimpl_->ui_window_.frame.origin;
  return Point{static_cast<double>(origin.x), static_cast<double>(origin.y)};
}

void Window::Center() {
  if (!pimpl_->ui_window_)
    return;
  UIScreen* screen = pimpl_->ui_window_.screen ?: [UIScreen mainScreen];
  CGRect screenBounds = screen.bounds;
  CGRect windowFrame = pimpl_->ui_window_.frame;
  windowFrame.origin.x = (screenBounds.size.width - windowFrame.size.width) / 2.0;
  windowFrame.origin.y = (screenBounds.size.height - windowFrame.size.height) / 2.0;
  pimpl_->ui_window_.frame = windowFrame;
}

void Window::SetTitle(std::string title) {
  if (pimpl_->ui_window_) {
    if (UIViewController* rootVC = pimpl_->ui_window_.rootViewController)
      rootVC.title = [NSString stringWithUTF8String:title.c_str()];
  }
}

std::string Window::GetTitle() const {
  if (!pimpl_->ui_window_)
    return "";
  UIViewController* rootVC = pimpl_->ui_window_.rootViewController;
  return (rootVC && rootVC.title) ? std::string([rootVC.title UTF8String]) : "";
}

void Window::SetOpacity(float opacity) {
  if (pimpl_->ui_window_)
    pimpl_->ui_window_.alpha = opacity;
}

float Window::GetOpacity() const {
  return pimpl_->ui_window_ ? pimpl_->ui_window_.alpha : 1.0f;
}

EdgeInsets Window::GetSafeAreaInsets() const {
  UIWindow* window = pimpl_->ui_window_;
  if (!window) {
    return {0.0, 0.0, 0.0, 0.0};
  }
  __block EdgeInsets result{0.0, 0.0, 0.0, 0.0};
  RunOnMainSync(^{
    result = ReadUiWindowSafeAreaInsets(window);
    if (NativeApiIosWindowState* state = GetIosWindowState(window, true)) {
      state.safeAreaInsets = result;
    }
  });
  return result;
}

EdgeInsets Window::GetKeyboardInsets() const {
  UIWindow* window = pimpl_->ui_window_;
  if (!window) {
    return {0.0, 0.0, 0.0, 0.0};
  }
  __block EdgeInsets result{0.0, 0.0, 0.0, 0.0};
  RunOnMainSync(^{
    if (NativeApiIosWindowState* state = GetIosWindowState(window, true)) {
      result = state.keyboardInsets;
    }
  });
  return result;
}

bool Window::SetEdgeToEdge(bool is_edge_to_edge) {
  UIWindow* window = pimpl_->ui_window_;
  if (!window) {
    return false;
  }
  RunOnMainSync(^{
    if (NativeApiIosWindowState* state = GetIosWindowState(window, true)) {
      state.edgeToEdge = is_edge_to_edge ? YES : NO;
    }
    if (UIViewController* rootVC = window.rootViewController) {
      rootVC.edgesForExtendedLayout = is_edge_to_edge ? UIRectEdgeAll : UIRectEdgeNone;
      rootVC.extendedLayoutIncludesOpaqueBars = is_edge_to_edge ? YES : NO;
      [rootVC setNeedsStatusBarAppearanceUpdate];
      [rootVC.viewIfLoaded setNeedsLayout];
    }
  });
  return true;
}

bool Window::IsEdgeToEdge() const {
  UIWindow* window = pimpl_->ui_window_;
  if (!window) {
    return false;
  }
  __block bool result = true;
  RunOnMainSync(^{
    if (NativeApiIosWindowState* state = GetIosWindowState(window, true)) {
      result = state.edgeToEdge == YES;
    }
  });
  return result;
}

bool Window::SetSystemBarContentBrightness(Brightness brightness) {
  UIWindow* window = pimpl_->ui_window_;
  if (!window || !IsValidBrightness(brightness)) {
    return false;
  }
  RunOnMainSync(^{
    if (NativeApiIosWindowState* state = GetIosWindowState(window, true)) {
      state.systemBarContentBrightness = brightness;
    }
    const UIStatusBarStyle style = ToIosStatusBarStyle(brightness);
    // For apps with UIViewControllerBasedStatusBarAppearance == NO, update
    // UIApplication directly; otherwise request a view-controller refresh.
    NSNumber* vcBased =
        [[NSBundle mainBundle] objectForInfoDictionaryKey:@"UIViewControllerBasedStatusBarAppearance"];
    if (vcBased && !vcBased.boolValue) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      [[UIApplication sharedApplication] setStatusBarStyle:style animated:NO];
#pragma clang diagnostic pop
    }
    if (UIViewController* rootVC = window.rootViewController) {
      [rootVC setNeedsStatusBarAppearanceUpdate];
    }
  });
  return true;
}

Brightness Window::GetSystemBarContentBrightness() const {
  UIWindow* window = pimpl_->ui_window_;
  if (!window) {
    return Brightness::System;
  }
  __block Brightness result = Brightness::System;
  RunOnMainSync(^{
    if (NativeApiIosWindowState* state = GetIosWindowState(window, true)) {
      result = state.systemBarContentBrightness;
    }
  });
  return result;
}

bool Window::SetKeepScreenOn(bool is_keep_screen_on) {
  UIWindow* window = pimpl_->ui_window_;
  if (!window) {
    return false;
  }
  __block bool result = false;
  RunOnMainSync(^{
    GetIosWindowState(window, true);
    const bool visible = !window.hidden;
    result = IosKeepScreenOnRegistry().SetRequested(IosWindowKey(window), is_keep_screen_on,
                                                    visible);
  });
  return result;
}

bool Window::IsKeepScreenOn() const {
  UIWindow* window = pimpl_->ui_window_;
  if (!window) {
    return false;
  }
  return IosKeepScreenOnRegistry().IsRequested(IosWindowKey(window));
}

bool Window::SetPreferredOrientation(WindowOrientation orientation) {
  UIWindow* window = pimpl_->ui_window_;
  if (!window || !IsValidWindowOrientation(orientation)) {
    return false;
  }
  RunOnMainSync(^{
    if (NativeApiIosWindowState* state = GetIosWindowState(window, true)) {
      state.preferredOrientation = orientation;
    }
    const UIInterfaceOrientationMask mask = ToIosOrientationMask(orientation, window);
    if (@available(iOS 16.0, *)) {
      if (UIWindowScene* scene = window.windowScene) {
        UIWindowSceneGeometryPreferencesIOS* prefs =
            [[UIWindowSceneGeometryPreferencesIOS alloc] initWithInterfaceOrientations:mask];
        [scene requestGeometryUpdateWithPreferences:prefs
                                       errorHandler:^(NSError*) {}];
#if !__has_feature(objc_arc)
        [prefs release];
#endif
      }
      if (UIViewController* rootVC = window.rootViewController) {
        [rootVC setNeedsUpdateOfSupportedInterfaceOrientations];
      }
    } else {
      [UIViewController attemptRotationToDeviceOrientation];
    }
  });
  return true;
}

WindowOrientation Window::GetPreferredOrientation() const {
  UIWindow* window = pimpl_->ui_window_;
  if (!window) {
    return WindowOrientation::Unspecified;
  }
  __block WindowOrientation result = WindowOrientation::Unspecified;
  RunOnMainSync(^{
    if (NativeApiIosWindowState* state = GetIosWindowState(window, true)) {
      result = state.preferredOrientation;
    }
  });
  return result;
}

bool Window::SetScreenLuminance(double luminance) {
  UIWindow* window = pimpl_->ui_window_;
  double normalized = -1.0;
  if (!window || !NormalizeScreenLuminance(luminance, normalized)) {
    return false;
  }
  __block bool ok = false;
  RunOnMainSync(^{
    UIScreen* screen = window.screen ?: [UIScreen mainScreen];
    if (!screen) {
      return;
    }
    NativeApiIosWindowState* state = GetIosWindowState(window, true);
    if (normalized < 0.0) {
      if (state && state.savedSystemLuminance >= 0.0) {
        screen.brightness = static_cast<CGFloat>(state.savedSystemLuminance);
        state.savedSystemLuminance = -1.0;
      }
      if (state) {
        state.luminanceOverride = -1.0;
      }
      ok = true;
      return;
    }
    if (state && state.savedSystemLuminance < 0.0) {
      state.savedSystemLuminance = static_cast<double>(screen.brightness);
    }
    screen.brightness = static_cast<CGFloat>(normalized);
    if (state) {
      state.luminanceOverride = normalized;
    }
    ok = true;
  });
  return ok;
}

double Window::GetScreenLuminance() const {
  UIWindow* window = pimpl_->ui_window_;
  if (!window) {
    return -1.0;
  }
  __block double result = -1.0;
  RunOnMainSync(^{
    NativeApiIosWindowState* state = GetIosWindowState(window, true);
    if (state && state.luminanceOverride >= 0.0) {
      result = state.luminanceOverride;
      return;
    }
    UIScreen* screen = window.screen ?: [UIScreen mainScreen];
    if (screen) {
      const double value = static_cast<double>(screen.brightness);
      if (std::isfinite(value) && value >= 0.0) {
        result = std::clamp(value, 0.0, 1.0);
      }
    }
  });
  return result;
}

void* Window::GetNativeObjectInternal() const {
  return (__bridge void*)pimpl_->ui_window_;
}

#define NATIVEAPI_WINDOW_HAS_SHADOW_DEFAULT true
#define NATIVEAPI_WINDOW_CUSTOM_KEY_MAIN_WINDOW
#define NATIVEAPI_WINDOW_CUSTOM_OPACITY
#define NATIVEAPI_WINDOW_CUSTOM_MOBILE_POLICIES
#include "../shared/stubs/window_desktop_noop.inl"

}  // namespace nativeapi
