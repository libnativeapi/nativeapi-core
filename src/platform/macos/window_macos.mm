#include <algorithm>
#include <cmath>
#include "../../window_close_dispatch.h"
#include <iostream>
#include <string>
#include "../../foundation/id_allocator.h"
#include "../../foundation/keyboard.h"
#include "../../foundation/log.h"
#include "../../pixel_rounding.h"
#include "../../window.h"
#include "../../window_shape.h"
#include "../../window_manager.h"
#include "../../window_mobile_helpers.h"
#include "../../window_registry.h"
#include "coordinate_utils_macos.h"
#include "window_snapshot_macos.h"
#ifndef NATIVEAPI_EXCLUDE_SYSTEM_COLORS
#include "../../system_colors_impl.h"
#endif

// Import Cocoa headers
#import <Cocoa/Cocoa.h>
#import <IOKit/pwr_mgt/IOPMLib.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/runtime.h>
#include "window_mouse_forwarding_macos.h"

// Key for associated objects (used by both window_macos.mm and window_manager_macos.mm)
const void* kWindowIdKey = &kWindowIdKey;
// Shared with window_drag_session_macos.mm so active pointer drags bypass AppKit frame clamping.
const void* kWindowDragUnconstrainedKey = &kWindowDragUnconstrainedKey;
bool NativeApiWindowIsClosed(NSWindow* window);
void NativeApiNotifyWindowShown(NSWindow* window);

// Window::SetFocusable() and Window::SetNonActivating() state lives on the NSWindow itself
// (associated objects) rather than in Window::Impl: the registry may hand out a fresh
// Window wrapper for the same NSWindow, and the focus overrides below need to read these
// flags without access to the Impl.
static const void* kWindowFocusableKey = &kWindowFocusableKey;
static const void* kWindowNonActivatingKey = &kWindowNonActivatingKey;
// Window::SetTitleBarStyle() / SetMovable() state, kept on the NSWindow for the same reason.
static const void* kWindowTitleBarHiddenKey = &kWindowTitleBarHiddenKey;
static const void* kWindowTitleBarStyleKey = &kWindowTitleBarStyleKey;
static const void* kWindowCompactToolbarKey = &kWindowCompactToolbarKey;
static const void* kWindowCornerPreferenceKey = &kWindowCornerPreferenceKey;
static const void* kWindowCornerRadiusKey = &kWindowCornerRadiusKey;
static const void* kWindowCloseButtonA11yIdKey = &kWindowCloseButtonA11yIdKey;
static const void* kWindowMaximizableKey = &kWindowMaximizableKey;
static const void* kWindowZoomBypassKey = &kWindowZoomBypassKey;
static const void* kWindowFramelessKey = &kWindowFramelessKey;
static const void* kWindowFramelessSavedStyleKey = &kWindowFramelessSavedStyleKey;
static const void* kWindowFramelessTitleViewKey = &kWindowFramelessTitleViewKey;
static const void* kWindowMovableKey = &kWindowMovableKey;
// A shaped window must not inherit AppKit's rounded titled frame. Keep this
// choice after clearing its polygon so the restored rectangle has square corners.
static const void* kWindowShapeFrameKey = &kWindowShapeFrameKey;
// The parent a hidden window is waiting for. AppKit orders a window in when it
// becomes the child of a visible one, so a hidden child is only attached once
// it is shown; see Window::SetParentWindow().
static const void* kWindowPendingParentKey = &kWindowPendingParentKey;
static const void* kWindowKeepScreenOnGuardKey = &kWindowKeepScreenOnGuardKey;
static const void* kWindowClosedKey = &kWindowClosedKey;

namespace {
IOPMAssertionID g_macos_keep_screen_on_assertion = kIOPMNullAssertionID;

nativeapi::detail::KeepScreenOnRegistry& MacKeepScreenOnRegistry() {
  static auto* registry = new nativeapi::detail::KeepScreenOnRegistry(
      []() -> bool {
        if (g_macos_keep_screen_on_assertion != kIOPMNullAssertionID) {
          return true;
        }
        IOReturn result = IOPMAssertionCreateWithName(
            kIOPMAssertionTypePreventUserIdleDisplaySleep, kIOPMAssertionLevelOn,
            CFSTR("nativeapi Window keep screen on"), &g_macos_keep_screen_on_assertion);
        if (result != kIOReturnSuccess) {
          g_macos_keep_screen_on_assertion = kIOPMNullAssertionID;
          NATIVEAPI_LOG_WARN("Window",
                             "IOPMAssertionCreateWithName failed with status=" << result);
          return false;
        }
        return true;
      },
      []() {
        if (g_macos_keep_screen_on_assertion != kIOPMNullAssertionID) {
          IOPMAssertionRelease(g_macos_keep_screen_on_assertion);
          g_macos_keep_screen_on_assertion = kIOPMNullAssertionID;
        }
      });
  return *registry;
}

uintptr_t MacWindowKeepScreenOnKey(NSWindow* window) {
  return reinterpret_cast<uintptr_t>((__bridge void*)window);
}
}  // namespace

@interface NativeApiKeepScreenOnGuard : NSObject
@property(nonatomic, assign) uintptr_t windowKey;
@property(nonatomic, strong) id closeObserver;
@property(nonatomic, strong) id miniaturizeObserver;
@property(nonatomic, strong) id deminiaturizeObserver;
- (instancetype)initWithWindow:(NSWindow*)window;
@end

@implementation NativeApiKeepScreenOnGuard
- (instancetype)initWithWindow:(NSWindow*)window {
  self = [super init];
  if (self && window) {
    _windowKey = MacWindowKeepScreenOnKey(window);
    uintptr_t key = _windowKey;
    NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
    _closeObserver = [center addObserverForName:NSWindowWillCloseNotification
                                         object:window
                                          queue:nil
                                     usingBlock:^(NSNotification*) {
                                       MacKeepScreenOnRegistry().Unregister(key);
                                     }];
    _miniaturizeObserver = [center addObserverForName:NSWindowDidMiniaturizeNotification
                                               object:window
                                                queue:nil
                                           usingBlock:^(NSNotification*) {
                                             MacKeepScreenOnRegistry().SetVisible(key, false);
                                           }];
    _deminiaturizeObserver = [center addObserverForName:NSWindowDidDeminiaturizeNotification
                                                 object:window
                                                  queue:nil
                                             usingBlock:^(NSNotification*) {
                                               MacKeepScreenOnRegistry().SetVisible(key, true);
                                             }];
#if !__has_feature(objc_arc)
    [_closeObserver retain];
    [_miniaturizeObserver retain];
    [_deminiaturizeObserver retain];
#endif
  }
  return self;
}

- (void)dealloc {
  NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
  if (_closeObserver) {
    [center removeObserver:_closeObserver];
#if !__has_feature(objc_arc)
    [_closeObserver release];
#endif
    _closeObserver = nil;
  }
  if (_miniaturizeObserver) {
    [center removeObserver:_miniaturizeObserver];
#if !__has_feature(objc_arc)
    [_miniaturizeObserver release];
#endif
    _miniaturizeObserver = nil;
  }
  if (_deminiaturizeObserver) {
    [center removeObserver:_deminiaturizeObserver];
#if !__has_feature(objc_arc)
    [_deminiaturizeObserver release];
#endif
    _deminiaturizeObserver = nil;
  }
  MacKeepScreenOnRegistry().Unregister(_windowKey);
#if !__has_feature(objc_arc)
  [super dealloc];
#endif
}
@end

static void EnsureMacKeepScreenOnGuard(NSWindow* window) {
  if (!window) return;
  if (!objc_getAssociatedObject(window, kWindowKeepScreenOnGuardKey)) {
    NativeApiKeepScreenOnGuard* guard =
        [[NativeApiKeepScreenOnGuard alloc] initWithWindow:window];
    objc_setAssociatedObject(window, kWindowKeepScreenOnGuardKey, guard,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
#if !__has_feature(objc_arc)
    [guard release];
#endif
  }
}
// Window::SetVisualEffect() state, on the NSWindow like the rest: the effect in force, the
// view that draws it, and the background the content view controller had before the effect
// made it clear.
// Window::SetContentUnderTitleBar() state, and the window control button
// visibility Window::SetTitleBarStyle() / SetWindowControlButtonsVisible() last asked
// for. Both on the NSWindow, for the same reason as the flags above.
static const void* kWindowContentUnderTitleBarKey = &kWindowContentUnderTitleBarKey;
static const void* kWindowButtonsVisibleKey = &kWindowButtonsVisibleKey;
static const void* kWindowVisualEffectKey = &kWindowVisualEffectKey;
static const void* kWindowVisualEffectViewKey = &kWindowVisualEffectViewKey;
static const void* kWindowAspectRatioKey = &kWindowAspectRatioKey;
static const void* kWindowContentBackgroundKey = &kWindowContentBackgroundKey;
static const void* kWindowFullScreenCoordinatorKey = &kWindowFullScreenCoordinatorKey;
static const void* kWindowLightDismissKey = &kWindowLightDismissKey;

// Also called by window_manager_macos.mm, for windows someone else shows.
void NativeApiAttachPendingParentWindow(NSWindow* window) {
  NSWindow* parent = objc_getAssociatedObject(window, kWindowPendingParentKey);
  if (!parent || ![window isVisible]) {
    return;
  }
  objc_setAssociatedObject(window, kWindowPendingParentKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  if ([window parentWindow] != parent) {
    [parent addChildWindow:window ordered:NSWindowAbove];
  }
}

// The other way round, before a child is ordered out: a child that stays
// attached is ordered back in with its parent.
static void NativeApiDetachFromParentWindow(NSWindow* window, bool keep_pending) {
  NSWindow* parent = [window parentWindow];
  if (parent) {
    [parent removeChildWindow:window];
  }
  if (!keep_pending) {
    parent = nil;
  } else if (!parent) {
    return;  // still waiting for whichever parent it had
  }
  objc_setAssociatedObject(window, kWindowPendingParentKey, parent,
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

@class NativeApiLightDismissController;

static NativeApiLightDismissController* NativeApiGetLightDismissController(NSWindow* window,
                                                                           bool create);

static bool NativeApiIsWindowOrDescendant(NSWindow* ancestor, NSWindow* candidate) {
  if (!ancestor || !candidate) {
    return false;
  }
  NSWindow* current = candidate;
  for (int depth = 0; current != nil && depth < 64; ++depth) {
    if (current == ancestor) {
      return true;
    }
    NSWindow* parent = [current parentWindow];
    if (!parent) {
      parent = objc_getAssociatedObject(current, kWindowPendingParentKey);
    }
    if (parent == current) {
      break;
    }
    current = parent;
  }
  return false;
}

static bool NativeApiPointInWindowOrDescendants(NSWindow* root, NSPoint screen_point,
                                                int depth = 0) {
  if (!root || depth >= 16) {
    return false;
  }
  if ([root isVisible] && NSPointInRect(screen_point, [root frame])) {
    return true;
  }
  for (NSWindow* child in [root childWindows]) {
    if (NativeApiPointInWindowOrDescendants(child, screen_point, depth + 1)) {
      return true;
    }
  }
  return false;
}

@interface NativeApiLightDismissController : NSObject {
 @public
  __unsafe_unretained NSWindow* window;
  BOOL enabled;
  id localMonitor;
}
- (void)startMonitoring;
- (void)stopMonitoring;
- (BOOL)handleLocalEvent:(NSEvent*)event;
- (void)emitDismiss;
- (void)windowWillClose:(NSNotification*)notification;
- (void)applicationDidResignActive:(NSNotification*)notification;
@end

static bool NativeApiHasVisibleLightDismissDescendant(NSWindow* root, int depth = 0) {
  if (!root || depth >= 16) {
    return false;
  }
  for (NSWindow* child in [root childWindows]) {
    if ([child isVisible]) {
      auto* controller = NativeApiGetLightDismissController(child, false);
      if (controller && controller->enabled) {
        return true;
      }
    }
    if (NativeApiHasVisibleLightDismissDescendant(child, depth + 1)) {
      return true;
    }
  }
  return false;
}

@implementation NativeApiLightDismissController
- (void)startMonitoring {
  if (!enabled || !window || ![window isVisible]) {
    return;
  }
  __unsafe_unretained NativeApiLightDismissController* weakSelf = self;
  if (localMonitor == nil) {
    constexpr NSEventMask kMask = NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown |
                                  NSEventMaskOtherMouseDown | NSEventMaskKeyDown;
    localMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:kMask
                                                         handler:^NSEvent*(NSEvent* event) {
      NativeApiLightDismissController* active = weakSelf;
      if (!active || !active->enabled) {
        return event;
      }
#if !__has_feature(objc_arc)
      [active retain];
#endif
      const BOOL consumed = [active handleLocalEvent:event];
#if !__has_feature(objc_arc)
      [active release];
#endif
      return consumed ? nil : event;
    }];
#if !__has_feature(objc_arc)
    [localMonitor retain];
#endif
  }
  // Intentionally do not install a global NSEventMaskKeyDown monitor here:
  // macOS gates global key monitors behind Input Monitoring (kTCCServiceListenEvent),
  // which pops a system TCC authorization dialog on first light-dismiss use even in
  // apps that do not need Input Monitoring. Local key/mouse monitoring plus
  // applicationDidResignActive: cover in-app Escape, outside clicks, and deactivation.
}

- (void)stopMonitoring {
  if (localMonitor != nil) {
    [NSEvent removeMonitor:localMonitor];
#if !__has_feature(objc_arc)
    [localMonitor release];
#endif
    localMonitor = nil;
  }
}

- (void)emitDismiss {
  NSWindow* active_window = window;
  if (!enabled || !active_window || ![active_window isVisible]) {
    return;
  }
#if !__has_feature(objc_arc)
  [[active_window retain] autorelease];
#endif
  NSNumber* id_num = objc_getAssociatedObject(active_window, kWindowIdKey);
  if (!id_num) {
    return;
  }
  const nativeapi::WindowId window_id =
      static_cast<nativeapi::WindowId>([id_num unsignedLongLongValue]);
  if (window_id == nativeapi::IdAllocator::kInvalidId) {
    return;
  }
  nativeapi::detail::EmitObservedWindowEvent(nativeapi::WindowDismissRequestedEvent(window_id));
}

- (BOOL)handleLocalEvent:(NSEvent*)event {
  NSWindow* active_window = window;
  if (!enabled || !active_window || ![active_window isVisible] || !event) {
    return NO;
  }
  const NSEventType type = [event type];
  if (type == NSEventTypeKeyDown) {
    constexpr unsigned short kEscapeKeyCode = 53;
    if ([event keyCode] == kEscapeKeyCode &&
        !NativeApiHasVisibleLightDismissDescendant(active_window)) {
      [self emitDismiss];
      return YES;
    }
    return NO;
  }
  if (type == NSEventTypeLeftMouseDown || type == NSEventTypeRightMouseDown ||
      type == NSEventTypeOtherMouseDown) {
    NSWindow* target = [event window];
    if (target != nil) {
      if (NativeApiIsWindowOrDescendant(active_window, target)) {
        return NO;
      }
    } else if (NativeApiPointInWindowOrDescendants(active_window, [NSEvent mouseLocation])) {
      return NO;
    }
    [self emitDismiss];
  }
  return NO;
}

- (void)windowWillClose:(NSNotification*)notification {
  (void)notification;
  [self stopMonitoring];
}

- (void)applicationDidResignActive:(NSNotification*)notification {
  (void)notification;
  if (enabled && window && [window isVisible]) {
    [self emitDismiss];
  }
}

- (void)dealloc {
  [self stopMonitoring];
  [[NSNotificationCenter defaultCenter] removeObserver:self];
#if !__has_feature(objc_arc)
  [super dealloc];
#endif
}
@end

static NativeApiLightDismissController* NativeApiGetLightDismissController(NSWindow* window,
                                                                           bool create) {
  if (!window) {
    return nil;
  }
  auto* controller =
      (NativeApiLightDismissController*)objc_getAssociatedObject(window, kWindowLightDismissKey);
  if (!controller && create) {
    controller = [NativeApiLightDismissController new];
    controller->window = window;
    controller->enabled = NO;
    controller->localMonitor = nil;
    objc_setAssociatedObject(window, kWindowLightDismissKey, controller,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    NSNotificationCenter* nc = [NSNotificationCenter defaultCenter];
    [nc addObserver:controller
           selector:@selector(windowWillClose:)
               name:NSWindowWillCloseNotification
             object:window];
    [nc addObserver:controller
           selector:@selector(applicationDidResignActive:)
               name:NSApplicationDidResignActiveNotification
             object:nil];
#if !__has_feature(objc_arc)
    [controller release];
#endif
  }
  return controller;
}

static void NativeApiRefreshLightDismiss(NSWindow* window) {
  auto* controller = NativeApiGetLightDismissController(window, false);
  if (!controller) {
    return;
  }
  if (controller->enabled && [window isVisible]) {
    [controller startMonitoring];
  } else {
    [controller stopMonitoring];
  }
}

static nativeapi::TitleBarStyle NativeApiWindowGetTitleBarStyle(NSWindow* window);
static BOOL NativeApiWindowIsTitleBarCompact(NSWindow* window);

// Coordinates hiding a fullscreen window (exiting fullscreen first so macOS does
// not leave the user on a black fullscreen Space), suspending NSFloatingWindowLevel
// while in native fullscreen, and providing auto-hide toolbar presentation options
// for TitleBarStyle::Compact windows.
@interface NativeApiFullScreenCoordinator : NSObject <NSWindowDelegate> {
 @public
  NSWindow* __unsafe_unretained window;
  BOOL pending_hide;
  BOOL restore_always_on_top;
  NSInteger restore_level;
}
@end

@implementation NativeApiFullScreenCoordinator
- (instancetype)initWithWindow:(NSWindow*)target {
  if ((self = [super init])) {
    window = target;
    NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
    [center addObserver:self
               selector:@selector(willEnterFullScreen:)
                   name:NSWindowWillEnterFullScreenNotification
                 object:target];
    [center addObserver:self
               selector:@selector(didExitFullScreen:)
                   name:NSWindowDidExitFullScreenNotification
                 object:target];
    [center addObserver:self
               selector:@selector(willClose:)
                   name:NSWindowWillCloseNotification
                 object:target];
  }
  return self;
}

- (NSApplicationPresentationOptions)window:(NSWindow*)target
      willUseFullScreenPresentationOptions:(NSApplicationPresentationOptions)proposedOptions {
  if (NativeApiWindowIsTitleBarCompact(target)) {
    return NSApplicationPresentationFullScreen | NSApplicationPresentationAutoHideMenuBar |
           NSApplicationPresentationAutoHideDock | NSApplicationPresentationAutoHideToolbar;
  }
  return proposedOptions;
}

- (void)willEnterFullScreen:(NSNotification*)note {
  (void)note;
  if (!window) return;
  if ([window level] >= NSFloatingWindowLevel) {
    restore_always_on_top = YES;
    restore_level = [window level];
    [window setLevel:NSNormalWindowLevel];
  }
}

- (void)didExitFullScreen:(NSNotification*)note {
  (void)note;
  if (!window) return;
  if (restore_always_on_top) {
    // Raise level before clearing restore_always_on_top so IsAlwaysOnTop()
    // does not transiently dip to NO while KVO observes the level change.
    [window setLevel:restore_level >= NSFloatingWindowLevel ? restore_level : NSFloatingWindowLevel];
    restore_always_on_top = NO;
  }
  if (pending_hide) {
    pending_hide = NO;
    NativeApiDetachFromParentWindow(window, true);
    [window setIsVisible:NO];
    [window orderOut:nil];
  }
}

- (void)willClose:(NSNotification*)note {
  (void)note;
  [[NSNotificationCenter defaultCenter] removeObserver:self];
  window = nil;
}

- (void)dealloc {
  [[NSNotificationCenter defaultCenter] removeObserver:self];
#if !__has_feature(objc_arc)
  [super dealloc];
#endif
}
@end

static NativeApiFullScreenCoordinator* NativeApiGetFullScreenCoordinator(NSWindow* window,
                                                                         bool create) {
  if (!window) return nil;
  NativeApiFullScreenCoordinator* coordinator =
      objc_getAssociatedObject(window, kWindowFullScreenCoordinatorKey);
  if (!coordinator && create) {
    coordinator = [[NativeApiFullScreenCoordinator alloc] initWithWindow:window];
    objc_setAssociatedObject(window, kWindowFullScreenCoordinatorKey, coordinator,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
#if !__has_feature(objc_arc)
    [coordinator release];
#endif
  }
  return coordinator;
}

static BOOL NativeApiWindowIsAlwaysOnTop(NSWindow* window) {
  if (!window) return NO;
  if (auto* coordinator = NativeApiGetFullScreenCoordinator(window, false)) {
    if (coordinator->restore_always_on_top) return YES;
  }
  return [window level] >= NSFloatingWindowLevel;
}

static NSInteger NativeApiNSWindowLevel(nativeapi::WindowLevel level) {
  switch (level) {
    case nativeapi::WindowLevel::Normal:
      return NSNormalWindowLevel;
    case nativeapi::WindowLevel::Floating:
      return NSFloatingWindowLevel;
    case nativeapi::WindowLevel::Status:
      return NSStatusWindowLevel;
    case nativeapi::WindowLevel::ScreenSaver:
      return CGWindowLevelForKey(kCGScreenSaverWindowLevelKey);
  }
  return NSNormalWindowLevel;
}

static nativeapi::WindowLevel NativeApiWindowLevelFromNS(NSInteger level) {
  if (level >= CGWindowLevelForKey(kCGScreenSaverWindowLevelKey)) {
    return nativeapi::WindowLevel::ScreenSaver;
  }
  if (level >= NSStatusWindowLevel) {
    return nativeapi::WindowLevel::Status;
  }
  if (level >= NSFloatingWindowLevel) {
    return nativeapi::WindowLevel::Floating;
  }
  return nativeapi::WindowLevel::Normal;
}

// Allow windows at Status / ScreenSaver level or windows actively dragged by
// WindowDragSession to move freely across displays without AppKit clamping
// their frame below the menu bar or snapping back to a single screen.
void NativeApiInstallUnconstrainedFrameOverride(NSWindow* window) {
  if (!window) return;
  static const void* installed_key = &installed_key;
  Class cls = object_getClass(window);
  if (objc_getAssociatedObject(cls, installed_key)) return;
  SEL selector = @selector(constrainFrameRect:toScreen:);
  Method method = class_getInstanceMethod(cls, selector);
  if (!method) return;
  auto original = reinterpret_cast<NSRect (*)(id, SEL, NSRect, NSScreen*)>(
      method_getImplementation(method));
  IMP replacement = imp_implementationWithBlock(^NSRect(NSWindow* instance,
                                                        NSRect frame_rect,
                                                        NSScreen* screen) {
    if ([instance level] >= NSStatusWindowLevel ||
        [objc_getAssociatedObject(instance, kWindowDragUnconstrainedKey) boolValue]) {
      return frame_rect;
    }
    return original(instance, selector, frame_rect, screen);
  });
  if (!class_addMethod(cls, selector, replacement, method_getTypeEncoding(method))) {
    class_replaceMethod(cls, selector, replacement, method_getTypeEncoding(method));
  }
  objc_setAssociatedObject(cls, installed_key, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

// Ensure TitleBarStyle::Compact windows always receive auto-hide toolbar full-screen
// presentation options whether they rely on NativeApiFullScreenCoordinator or a host delegate.
static void NativeApiInstallCompactFullScreenOptions(NSWindow* window) {
  if (!window) return;
  NativeApiFullScreenCoordinator* coordinator = NativeApiGetFullScreenCoordinator(window, true);
  id<NSWindowDelegate> delegate = window.delegate;
  if (!delegate) {
    window.delegate = coordinator;
    return;
  }
  if (delegate == coordinator) {
    return;
  }
  static const void* installed_key = &installed_key;
  Class cls = object_getClass(delegate);
  if (objc_getAssociatedObject(cls, installed_key)) return;
  SEL selector = @selector(window:willUseFullScreenPresentationOptions:);
  Method method = class_getInstanceMethod(cls, selector);
  auto original = method
                      ? reinterpret_cast<NSApplicationPresentationOptions (*)(
                            id, SEL, NSWindow*, NSApplicationPresentationOptions)>(
                            method_getImplementation(method))
                      : nullptr;
  IMP replacement = imp_implementationWithBlock(
      ^NSApplicationPresentationOptions(id instance, NSWindow* target,
                                        NSApplicationPresentationOptions proposed) {
        if (NativeApiWindowIsTitleBarCompact(target)) {
          NSApplicationPresentationOptions base =
              original ? original(instance, selector, target, proposed) : proposed;
          return base | NSApplicationPresentationFullScreen |
                 NSApplicationPresentationAutoHideMenuBar |
                 NSApplicationPresentationAutoHideDock |
                 NSApplicationPresentationAutoHideToolbar;
        }
        return original ? original(instance, selector, target, proposed) : proposed;
      });
  const char* types = method ? method_getTypeEncoding(method) : "Q@:@Q";
  if (!class_addMethod(cls, selector, replacement, types)) {
    class_replaceMethod(cls, selector, replacement, types);
  }
  objc_setAssociatedObject(cls, installed_key, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

// The content may paint a backing of its own over the window's background. A view
// controller that has a background colour is the case that matters: a
// FlutterViewController is opaque black by default.
static NSViewController* NativeApiContentWithBackground(NSWindow* window) {
  NSViewController* content = [window contentViewController];
  if ([content respondsToSelector:@selector(setBackgroundColor:)] &&
      [content respondsToSelector:@selector(backgroundColor)]) {
    return content;
  }
  return nil;
}

static nativeapi::TitleBarStyle NativeApiWindowGetTitleBarStyle(NSWindow* window) {
  if (!window) return nativeapi::TitleBarStyle::Normal;
  if (NSNumber* value = objc_getAssociatedObject(window, kWindowTitleBarStyleKey)) {
    switch ([value intValue]) {
      case static_cast<int>(nativeapi::TitleBarStyle::Hidden):
        return nativeapi::TitleBarStyle::Hidden;
      case static_cast<int>(nativeapi::TitleBarStyle::Compact):
        return nativeapi::TitleBarStyle::Compact;
      default:
        return nativeapi::TitleBarStyle::Normal;
    }
  }
  return [objc_getAssociatedObject(window, kWindowTitleBarHiddenKey) boolValue]
             ? nativeapi::TitleBarStyle::Hidden
             : nativeapi::TitleBarStyle::Normal;
}

static BOOL NativeApiWindowIsTitleBarHidden(NSWindow* window) {
  return NativeApiWindowGetTitleBarStyle(window) == nativeapi::TitleBarStyle::Hidden;
}

static BOOL NativeApiWindowIsTitleBarCompact(NSWindow* window) {
  return NativeApiWindowGetTitleBarStyle(window) == nativeapi::TitleBarStyle::Compact;
}

static BOOL NativeApiWindowHasContentUnderTitleBar(NSWindow* window) {
  return [objc_getAssociatedObject(window, kWindowContentUnderTitleBarKey) boolValue];
}

// A hidden title bar and a title bar the content has taken in are the same window: the
// content view covers the frame and the bar draws nothing. They differ only in whether
// the window buttons are left on it, which is applied separately.
static double NativeApiGetAspectRatio(NSWindow* window) {
  NSNumber* value = objc_getAssociatedObject(window, kWindowAspectRatioKey);
  return value ? value.doubleValue : 0.0;
}

// The public ratio is the content's. With a full-size content view the content
// covers the frame, so AppKit's frame ratio is the one to use; otherwise the
// content ratio. The choice follows the title bar style, so it is re-made
// whenever NSWindowStyleMaskFullSizeContentView changes.
static void NativeApiApplyAspectRatio(NSWindow* window) {
  // aspectRatio/resizeIncrements and contentAspectRatio/contentResizeIncrements
  // are each mutually exclusive; resetting both increments clears both ratios.
  window.resizeIncrements = NSMakeSize(1.0, 1.0);
  window.contentResizeIncrements = NSMakeSize(1.0, 1.0);
  const double aspect_ratio = NativeApiGetAspectRatio(window);
  if (aspect_ratio <= 0.0) {
    return;
  }
  const NSSize ratio = NSMakeSize(aspect_ratio, 1.0);
  if (window.styleMask & NSWindowStyleMaskFullSizeContentView) {
    window.aspectRatio = ratio;
  } else {
    window.contentAspectRatio = ratio;
  }
}

static void NativeApiApplyTitleBarAppearance(NSWindow* window) {
  if (!window) {
    return;
  }
  const BOOL is_hidden = NativeApiWindowIsTitleBarHidden(window);
  const BOOL is_compact = NativeApiWindowIsTitleBarCompact(window);
  const BOOL full_size = is_hidden || is_compact || NativeApiWindowHasContentUnderTitleBar(window);

  // Changing NSWindowStyleMaskFullSizeContentView keeps the content size and the
  // bottom-left origin, so the window would grow or shrink by the title bar height and
  // its top edge would jump. Keep the frame instead, as on Windows: the content takes
  // over, or gives back, the title bar area.
  const NSRect frame = window.frame;
  NSNumber* shape_frame = objc_getAssociatedObject(window, kWindowShapeFrameKey);
  NSNumber* frameless_saved = objc_getAssociatedObject(window, kWindowFramelessSavedStyleKey);
  const BOOL is_frameless = [objc_getAssociatedObject(window, kWindowFramelessKey) boolValue];
  auto mask = window.styleMask;
  if ((shape_frame && is_hidden) || is_frameless) {
    mask &= ~(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
              NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskFullSizeContentView);
  } else {
    if (full_size) mask |= NSWindowStyleMaskFullSizeContentView;
    else mask &= ~NSWindowStyleMaskFullSizeContentView;
    if (shape_frame) {
      mask |= [shape_frame unsignedLongLongValue] &
              (NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable);
      objc_setAssociatedObject(window, kWindowShapeFrameKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    if (frameless_saved) {
      mask |= [frameless_saved unsignedLongLongValue] &
              (NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable);
      objc_setAssociatedObject(window, kWindowFramelessSavedStyleKey, nil,
                               OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
  }
  if (window.styleMask != mask) window.styleMask = mask;
  window.titleVisibility = full_size ? NSWindowTitleHidden : NSWindowTitleVisible;
  window.titlebarAppearsTransparent = full_size;

  if (is_compact && !is_frameless) {
    if (@available(macOS 11.0, *)) {
      window.toolbarStyle = NSWindowToolbarStyleUnifiedCompact;
      window.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
    }
    NSToolbar* toolbar = objc_getAssociatedObject(window, kWindowCompactToolbarKey);
    if (!toolbar) {
      toolbar = [[NSToolbar alloc] initWithIdentifier:@"NativeApiCompactToolbar"];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      toolbar.showsBaselineSeparator = NO;
#pragma clang diagnostic pop
      objc_setAssociatedObject(window, kWindowCompactToolbarKey, toolbar,
                               OBJC_ASSOCIATION_RETAIN_NONATOMIC);
#if !__has_feature(objc_arc)
      [toolbar release];
#endif
    }
    if (window.toolbar != toolbar) {
      window.toolbar = toolbar;
    }
    NativeApiInstallCompactFullScreenOptions(window);
  } else {
    NSToolbar* compact_toolbar = objc_getAssociatedObject(window, kWindowCompactToolbarKey);
    if (compact_toolbar) {
      if (window.toolbar == compact_toolbar) {
        window.toolbar = nil;
      }
      objc_setAssociatedObject(window, kWindowCompactToolbarKey, nil,
                               OBJC_ASSOCIATION_RETAIN_NONATOMIC);
      if (@available(macOS 11.0, *)) {
        window.toolbarStyle = NSWindowToolbarStyleAutomatic;
        window.titlebarSeparatorStyle = NSTitlebarSeparatorStyleAutomatic;
      }
    }
  }

  [window setFrame:frame display:YES];
  NativeApiApplyAspectRatio(window);
}

// Zoom and resize are independent policies. Do not remove Resizable merely to
// reject a native zoom; the green button also hosts fullscreen controls.
static BOOL NativeApiWindowIsMaximizable(NSWindow* window) {
  NSNumber* value = objc_getAssociatedObject(window, kWindowMaximizableKey);
  return value ? value.boolValue : YES;
}

static void NativeApiInstallZoomPolicy(NSWindow* window) {
  static const void* installed_key = &installed_key;
  Class cls = object_getClass(window);
  if (objc_getAssociatedObject(cls, installed_key)) return;
  SEL selector = @selector(zoom:);
  Method method = class_getInstanceMethod(cls, selector);
  auto original = reinterpret_cast<void (*)(id, SEL, id)>(method_getImplementation(method));
  IMP replacement = imp_implementationWithBlock(^(NSWindow* instance, id sender) {
    if (!NativeApiWindowIsMaximizable(instance) &&
        ![objc_getAssociatedObject(instance, kWindowZoomBypassKey) boolValue]) return;
    original(instance, selector, sender);
  });
  if (!class_addMethod(cls, selector, replacement, method_getTypeEncoding(method)))
    class_replaceMethod(cls, selector, replacement, method_getTypeEncoding(method));
  objc_setAssociatedObject(cls, installed_key, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

// Whether the window control buttons were last asked for; a window starts with them.
static void NativeApiApplyWindowControlButtons(NSWindow* window) {
  if (objc_getAssociatedObject(window, kWindowMaximizableKey)) NativeApiInstallZoomPolicy(window);
  if ([objc_getAssociatedObject(window, kWindowFramelessKey) boolValue]) {
    NSView* title = [[window standardWindowButton:NSWindowCloseButton] superview].superview;
    title.hidden = YES;
    if (title) objc_setAssociatedObject(window, kWindowFramelessTitleViewKey, title,
                                       OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  NSNumber* value = objc_getAssociatedObject(window, kWindowButtonsVisibleKey);
  if (value) {
    const BOOL hidden = ![value boolValue];
    for (NSWindowButton button :
         {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
      [[window standardWindowButton:button] setHidden:hidden];
    }
  }
  if (NSString* close_id = objc_getAssociatedObject(window, kWindowCloseButtonA11yIdKey)) {
    [[window standardWindowButton:NSWindowCloseButton] setAccessibilityIdentifier:close_id];
  }
}

// Whether the user may move the window, as requested through Window::SetMovable().
static BOOL NativeApiWindowIsMovable(NSWindow* window) {
  NSNumber* value = objc_getAssociatedObject(window, kWindowMovableKey);
  return value ? [value boolValue] : [window isMovable];
}

// With the title bar hidden, the content extends under the title bar band, but AppKit still
// moves the window for drags that start in that band, even over opaque content views that handle
// the mouse themselves (the window server decides from its own drag region, not from
// -mouseDownCanMoveWindow). The content owns the band then, so the system is kept from moving
// the window; Window::StartDragging() (-performWindowDragWithEvent:) and SetPosition() still
// work, and are how apps with a custom title bar move it.
static void NativeApiUpdateWindowMovable(NSWindow* window) {
  BOOL requested = NativeApiWindowIsMovable(window);
  objc_setAssociatedObject(window, kWindowMovableKey, @(requested),
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  [window setMovable:requested && !NativeApiWindowIsTitleBarHidden(window)];
}

static bool NativeApiPerformTitleBarDoubleClick(NSWindow* window) {
  if (!window) return false;
  NSString* action = [NSUserDefaults.standardUserDefaults stringForKey:@"AppleActionOnDoubleClick"];
  if ([action isEqualToString:@"None"]) return true;
  if ((window.styleMask & NSWindowStyleMaskFullScreen) || window.isMiniaturized) return false;
  if ([action isEqualToString:@"Minimize"]) {
    if (!(window.styleMask & NSWindowStyleMaskMiniaturizable)) return false;
    [window miniaturize:nil];
    return true;
  }
  if (!NativeApiWindowIsMaximizable(window)) return false;
  if ([action isEqualToString:@"Fill"]) {
    if (!(window.styleMask & NSWindowStyleMaskResizable)) return false;
    // AppKit exposes no public Fill action. Ask for the native action only
    // when this OS provides it, rather than substituting standard-state zoom.
    SEL selector = NSSelectorFromString(@"_zoomFill:");
    if (![window respondsToSelector:selector]) return false;
    using Action = void (*)(id, SEL, id);
    reinterpret_cast<Action>([window methodForSelector:selector])(window, selector, nil);
    return true;
  }
  if (!action || [action isEqualToString:@"Maximize"] || [action isEqualToString:@"Zoom"]) {
    if (!(window.styleMask & NSWindowStyleMaskResizable)) return false;
    // Use the action itself so custom chrome does not require a native zoom box.
    [window zoom:nil];
    return true;
  }
  return false;
}

// A plain hidden window still has a conventional title-bar band. Only empty
// backgrounds inherit its double-click action: controls and views that handle
// mouse presses/releases own their gestures (Flutter uses the explicit action).
static bool NativeApiIsEmptyTitleBarBackground(NSWindow* window, NSEvent* event) {
  if (!NativeApiWindowIsTitleBarHidden(window) || event.window != window ||
      event.type != NSEventTypeLeftMouseUp || event.clickCount != 2) return false;
  NSView* content = window.contentView;
  if (!content) return false;
  const NSWindowStyleMask mask = (window.styleMask | NSWindowStyleMaskTitled) &
                                 ~NSWindowStyleMaskFullSizeContentView;
  const NSRect frame = NSMakeRect(0, 0, window.frame.size.width, window.frame.size.height);
  const CGFloat height = NSHeight(frame) - NSHeight([NSWindow contentRectForFrameRect:frame styleMask:mask]);
  const NSPoint point = [content convertPoint:event.locationInWindow fromView:nil];
  const NSRect band = NSMakeRect(NSMinX(content.bounds),
      content.isFlipped ? NSMinY(content.bounds) : NSMaxY(content.bounds) - height,
      NSWidth(content.bounds), height);
  if (!NSPointInRect(point, band)) return false;
  const NSPoint hit_point = content.superview
      ? [content.superview convertPoint:event.locationInWindow fromView:nil] : event.locationInWindow;
  NSView* target = [content hitTest:hit_point];
  if (!target) return false;
  const IMP default_down = class_getMethodImplementation([NSView class], @selector(mouseDown:));
  const IMP default_up = class_getMethodImplementation([NSView class], @selector(mouseUp:));
  for (NSView* view = target; view; view = view.superview) {
    if ([view isKindOfClass:[NSControl class]] ||
        class_getMethodImplementation(object_getClass(view), @selector(mouseDown:)) != default_down ||
        class_getMethodImplementation(object_getClass(view), @selector(mouseUp:)) != default_up)
      return false;
    if (view == content) return true;
  }
  return false;
}

// Preserve the live runtime class (including AppKit's KVO bookkeeping). The
// associated hidden flag makes this override inert on other class instances.
static void NativeApiInstallTitleBarDoubleClick(NSWindow* window) {
  static const void* installed_key = &installed_key;
  Class cls = object_getClass(window);
  if (objc_getAssociatedObject(cls, installed_key)) return;
  SEL selector = @selector(sendEvent:);
  Method method = class_getInstanceMethod(cls, selector);
  auto original = reinterpret_cast<void (*)(id, SEL, NSEvent*)>(method_getImplementation(method));
  // A host with its own window-level event dispatch owns the gesture as well.
  const IMP implementation = method_getImplementation(method);
  if (implementation != class_getMethodImplementation([NSWindow class], selector) &&
      implementation != class_getMethodImplementation([NSPanel class], selector)) return;
  IMP replacement = imp_implementationWithBlock(^(NSWindow* instance, NSEvent* event) {
    if (NativeApiIsEmptyTitleBarBackground(instance, event)) {
      if (NativeApiPerformTitleBarDoubleClick(instance) || !NativeApiWindowIsMaximizable(instance)) return;
    }
    original(instance, selector, event);
  });
  if (!class_addMethod(cls, selector, replacement, method_getTypeEncoding(method)))
    class_replaceMethod(cls, selector, replacement, method_getTypeEncoding(method));
  objc_setAssociatedObject(cls, installed_key, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

static BOOL NativeApiWindowIsFocusable(NSWindow* window) {
  NSNumber* value = objc_getAssociatedObject(window, kWindowFocusableKey);
  return value ? [value boolValue] : YES;
}

static BOOL NativeApiWindowIsNonActivating(NSWindow* window) {
  NSNumber* value = objc_getAssociatedObject(window, kWindowNonActivatingKey);
  return value ? [value boolValue] : NO;
}

// NSPanel subclass allocated for windows created by Window::Window(nullptr).
// Behaves like a normal NSWindow by default while supporting
// NSWindowStyleMaskNonactivatingPanel in place whenever SetNonActivating(true)
// is called — avoiding object_setClass(), which breaks AppKit/Foundation KVO
// observation bookkeeping (such as NSHostingView and NSWindow dealloc).
@interface NativeApiPanel : NSPanel
@end

@implementation NativeApiPanel
- (BOOL)canBecomeKeyWindow {
  if (objc_getAssociatedObject(self, kWindowFocusableKey) ||
      NativeApiWindowIsNonActivating(self) ||
      [objc_getAssociatedObject(self, kWindowFramelessKey) boolValue] ||
      (NativeApiWindowIsTitleBarHidden(self) &&
       objc_getAssociatedObject(self, kWindowShapeFrameKey))) {
    return NativeApiWindowIsFocusable(self);
  }
  using Impl = BOOL (*)(id, SEL);
  static Impl nsWindowCanBecomeKey = reinterpret_cast<Impl>(
      class_getMethodImplementation([NSWindow class], @selector(canBecomeKeyWindow)));
  return nsWindowCanBecomeKey(self, _cmd);
}

- (BOOL)canBecomeMainWindow {
  if (NativeApiWindowIsNonActivating(self)) {
    return NO;
  }
  if ([objc_getAssociatedObject(self, kWindowFramelessKey) boolValue]) {
    return NativeApiWindowIsFocusable(self);
  }
  using Impl = BOOL (*)(id, SEL);
  static Impl nsWindowCanBecomeMain = reinterpret_cast<Impl>(
      class_getMethodImplementation([NSWindow class], @selector(canBecomeMainWindow)));
  return nsWindowCanBecomeMain(self, _cmd);
}
@end

// Add a per-window focus override without changing isa: AppKit uses KVO runtime
// classes for its frame, and replacing/subclassing those classes loses its
// observation bookkeeping. Other instances continue through the original method.
static void NativeApiInstallFocusOverride(NSWindow* window) {
  if (!window || [window isKindOfClass:[NativeApiPanel class]]) return;
  static const void* installed_key = &installed_key;
  Class cls = object_getClass(window);
  if (objc_getAssociatedObject(cls, installed_key)) return;
  SEL selector = @selector(canBecomeKeyWindow);
  Method method = class_getInstanceMethod(cls, selector);
  auto original = reinterpret_cast<BOOL (*)(id, SEL)>(method_getImplementation(method));
  IMP replacement = imp_implementationWithBlock(^BOOL(NSWindow* instance) {
    if (objc_getAssociatedObject(instance, kWindowFocusableKey) ||
        NativeApiWindowIsNonActivating(instance) ||
        [objc_getAssociatedObject(instance, kWindowFramelessKey) boolValue] ||
        (NativeApiWindowIsTitleBarHidden(instance) &&
         objc_getAssociatedObject(instance, kWindowShapeFrameKey))) {
      return NativeApiWindowIsFocusable(instance);
    }
    return original(instance, selector);
  });
  if (!class_addMethod(cls, selector, replacement, method_getTypeEncoding(method))) {
    class_replaceMethod(cls, selector, replacement, method_getTypeEncoding(method));
  }
  SEL main_selector = @selector(canBecomeMainWindow);
  Method main_method = class_getInstanceMethod(cls, main_selector);
  if (main_method) {
    auto original_main =
        reinterpret_cast<BOOL (*)(id, SEL)>(method_getImplementation(main_method));
    IMP main_replacement = imp_implementationWithBlock(^BOOL(NSWindow* instance) {
      if (NativeApiWindowIsNonActivating(instance)) {
        return NO;
      }
      if ([objc_getAssociatedObject(instance, kWindowFramelessKey) boolValue] &&
          ![instance isKindOfClass:[NSPanel class]]) {
        return NativeApiWindowIsFocusable(instance);
      }
      return original_main(instance, main_selector);
    });
    if (!class_addMethod(cls, main_selector, main_replacement,
                         method_getTypeEncoding(main_method))) {
      class_replaceMethod(cls, main_selector, main_replacement,
                          method_getTypeEncoding(main_method));
    }
  }
  objc_setAssociatedObject(cls, installed_key, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

// Applies non-activating and focus policies without changing isa so AppKit and
// host KVO observers (such as NSHostingView) keep intact observation tables.
static void NativeApiUpdateWindowClass(NSWindow* window, bool non_activating) {
  if (!window) return;
  objc_setAssociatedObject(window, kWindowNonActivatingKey, @(non_activating),
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  if (non_activating) {
    if ([window isKindOfClass:[NSPanel class]]) {
      window.styleMask |= NSWindowStyleMaskNonactivatingPanel;
      NSPanel* panel = (NSPanel*)window;
      // NSPanel defaults to hiding when the app deactivates, which would pull a pinned
      // helper window away as soon as the user clicks into another app.
      panel.hidesOnDeactivate = NO;
      panel.becomesKeyOnlyIfNeeded = NO;
    }
    NativeApiInstallFocusOverride(window);
    nativeapi::detail::RefreshNativeWindowCloseHooks((__bridge void*)window);
    if (objc_getAssociatedObject(window, kWindowMaximizableKey)) NativeApiInstallZoomPolicy(window);
    if (NativeApiWindowIsTitleBarHidden(window)) NativeApiInstallTitleBarDoubleClick(window);
    return;
  }
  if ([window isKindOfClass:[NSPanel class]]) {
    window.styleMask &= ~NSWindowStyleMaskNonactivatingPanel;
  }
  if (objc_getAssociatedObject(window, kWindowFocusableKey) ||
      (NativeApiWindowIsTitleBarHidden(window) && objc_getAssociatedObject(window, kWindowShapeFrameKey))) {
    NativeApiInstallFocusOverride(window);
  }
  if (NativeApiWindowIsTitleBarHidden(window)) NativeApiInstallTitleBarDoubleClick(window);
  nativeapi::detail::RefreshNativeWindowCloseHooks((__bridge void*)window);
  if (objc_getAssociatedObject(window, kWindowMaximizableKey)) NativeApiInstallZoomPolicy(window);
}

#include "window_shadow_macos.h"
#include "../../window_property_dispatch.h"

// Reports direct changes to the properties WindowPropertyChangedEvent covers:
// KVO on the NSWindow's title, style mask and level, whoever changes them.
// Installed once per NSWindow; never removed, which KVO allows since macOS
// 10.13 when the observed window is deallocated.
@interface NativeApiWindowPropertyObserver : NSObject
@end

@implementation NativeApiWindowPropertyObserver
- (void)observeValueForKeyPath:(NSString*)keyPath
                      ofObject:(id)object
                        change:(NSDictionary*)change
                       context:(void*)context {
  if (![object isKindOfClass:[NSWindow class]]) return;
  NativeApiApplyWindowControlButtons((NSWindow*)object);
  nativeapi::Window window((__bridge void*)object);
  nativeapi::detail::WindowPropertyDispatch::Refresh(window);
}
@end

static const void* kWindowPropertyObserverKey = &kWindowPropertyObserverKey;

static void NativeApiObserveWindowProperties(NSWindow* window) {
  if (!window || objc_getAssociatedObject(window, kWindowPropertyObserverKey)) return;
  NativeApiWindowPropertyObserver* observer = [[NativeApiWindowPropertyObserver alloc] init];
  objc_setAssociatedObject(window, kWindowPropertyObserverKey, observer,
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  for (NSString* key in @[ @"title", @"styleMask", @"level" ]) {
    [window addObserver:observer forKeyPath:key options:0 context:nullptr];
  }
#if !__has_feature(objc_arc)
  [observer release];
#endif
}
#include "window_focus_macos.h"

namespace nativeapi {

namespace detail {

bool IsMacWindowClosed(void* ns_window) {
  if (!ns_window) {
    return true;
  }
  NSWindow* window = (__bridge NSWindow*)ns_window;
  return objc_getAssociatedObject(window, kWindowClosedKey) != nil;
}

}  // namespace detail

// Private implementation class
class Window::Impl {
 public:
  // Every wrapper keeps its NSWindow alive: a handle can outlive the window
  // being closed, and AppKit releases a closed window unless someone else
  // still holds it. Under ARC the strong member already does that.
  Impl(WindowId id, NSWindow* window) : id_(id), ns_window_(window) {
#if !__has_feature(objc_arc)
    [ns_window_ retain];
#endif
    if (ns_window_) {
      Impl* self = this;
      NSWindow* observed_window = ns_window_;
      close_observer_ = [[NSNotificationCenter defaultCenter]
          addObserverForName:NSWindowWillCloseNotification
                      object:ns_window_
                       queue:nil
                  usingBlock:^(NSNotification*) {
                    self->closed_ = true;
                    objc_setAssociatedObject(observed_window, kWindowClosedKey, @YES,
                                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
                    [self->saved_focus_ removeAllObjects];
                  }];
#if !__has_feature(objc_arc)
      [close_observer_ retain];
#endif
    }
  }
  ~Impl() {
    StopModifierMonitoring();
    if (close_observer_) {
      [[NSNotificationCenter defaultCenter] removeObserver:close_observer_];
#if !__has_feature(objc_arc)
      [close_observer_ release];
#endif
    }
#if !__has_feature(objc_arc)
    [saved_focus_ release];
    [ns_window_ release];
#endif
  }
  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;

  void StopModifierMonitoring() {
    if (modifier_monitor_) {
      [NSEvent removeMonitor:modifier_monitor_];
#if !__has_feature(objc_arc)
      [modifier_monitor_ release];
#endif
      modifier_monitor_ = nil;
    }
    if (key_gain_observer_) {
      [[NSNotificationCenter defaultCenter] removeObserver:key_gain_observer_];
#if !__has_feature(objc_arc)
      [key_gain_observer_ release];
#endif
      key_gain_observer_ = nil;
    }
    if (key_resign_observer_) {
      [[NSNotificationCenter defaultCenter] removeObserver:key_resign_observer_];
#if !__has_feature(objc_arc)
      [key_resign_observer_ release];
#endif
      key_resign_observer_ = nil;
    }
    has_observed_modifiers_ = false;
  }

  WindowId id_;
  NSWindow* ns_window_;
  id modifier_monitor_ = nil;
  id key_gain_observer_ = nil;
  id key_resign_observer_ = nil;
  uint32_t last_observed_modifiers_ = 0;
  bool has_observed_modifiers_ = false;
  id close_observer_ = nil;
  bool closed_ = false;
  NSMapTable<NSNumber*, NSResponder*>* saved_focus_ = nil;
  WindowFocusId next_focus_id_ = 1;
};

static uint32_t FromNSEventModifiers(NSEventModifierFlags flags) {
  uint32_t mods = 0;
  if (flags & NSEventModifierFlagShift) mods |= static_cast<uint32_t>(ModifierKey::Shift);
  if (flags & NSEventModifierFlagControl) mods |= static_cast<uint32_t>(ModifierKey::Ctrl);
  if (flags & NSEventModifierFlagOption) mods |= static_cast<uint32_t>(ModifierKey::Alt);
  if (flags & NSEventModifierFlagCommand) mods |= static_cast<uint32_t>(ModifierKey::Meta);
  if (flags & NSEventModifierFlagFunction) mods |= static_cast<uint32_t>(ModifierKey::Fn);
  if (flags & NSEventModifierFlagCapsLock) mods |= static_cast<uint32_t>(ModifierKey::CapsLock);
  return mods;
}

Window::Window() : Window(nullptr) {}

Window::Window(void* native_window) {
  NSWindow* ns_window = nullptr;
  WindowId id;

  if (native_window == nullptr) {
    // Ensure NSApp exists even when a caller constructs Window directly without
    // initializing Application::GetInstance() first.
    [NSApplication sharedApplication];
    // Create new platform object
    id = IdAllocator::Allocate<Window>();
    NativeApiPanel* panel = [[NativeApiPanel alloc] init];
    panel.releasedWhenClosed = NO;
    panel.styleMask = NSWindowStyleMaskResizable | NSWindowStyleMaskTitled |
                      NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable;
    panel.hidesOnDeactivate = NO;
    panel.excludedFromWindowsMenu = NO;
    panel.becomesKeyOnlyIfNeeded = NO;
    ns_window = panel;
    // Store the ID as associated object
    objc_setAssociatedObject(ns_window, kWindowIdKey, [NSNumber numberWithUnsignedLongLong:id],
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  } else {
    // Wrap existing platform object - check if it already has an ID
    ns_window = (__bridge NSWindow*)native_window;
    NSNumber* existingId = objc_getAssociatedObject(ns_window, kWindowIdKey);
    if (existingId) {
      // Use existing ID
      id = [existingId unsignedIntValue];
    } else {
      // Allocate new ID and store it
      id = IdAllocator::Allocate<Window>();
      objc_setAssociatedObject(ns_window, kWindowIdKey, [NSNumber numberWithUnsignedLongLong:id],
                               OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
  }

  // All initialization logic in one place
  pimpl_ = std::make_unique<Impl>(id, ns_window);
  if (ns_window && !objc_getAssociatedObject(ns_window, kWindowPropertyObserverKey)) {
    NativeApiObserveWindowProperties(ns_window);
    // The values later changes are compared with.
    detail::WindowPropertyDispatch::Refresh(*this);
    detail::WindowPropertyDispatch::RefreshOcclusion(*this);
  }
}

Window::~Window() {
  ShutdownEmitter();
}

void Window::Focus() {
  if (!IsFocusable()) return;
  NativeApiFocusWindow(pimpl_->ns_window_, IsNonActivating());
}

void Window::Blur() {
  NativeApiBlurWindow(pimpl_->ns_window_);
}

bool Window::IsFocused() const {
  return pimpl_->ns_window_ && !pimpl_->closed_ &&
         !NativeApiWindowIsClosed(pimpl_->ns_window_) && [pimpl_->ns_window_ isKeyWindow];
}

bool Window::IsKeyWindow() const {
  return pimpl_->ns_window_ && !pimpl_->closed_ &&
         !NativeApiWindowIsClosed(pimpl_->ns_window_) && [pimpl_->ns_window_ isKeyWindow];
}

bool Window::IsKeyWindowSupported() {
  return true;
}

bool Window::IsMainWindow() const {
  return pimpl_->ns_window_ && !pimpl_->closed_ &&
         !NativeApiWindowIsClosed(pimpl_->ns_window_) && [pimpl_->ns_window_ isMainWindow];
}

bool Window::IsMainWindowSupported() {
  return true;
}

uint32_t Window::GetCurrentModifiers() const {
  NSEvent* current = [NSApp currentEvent];
  const NSEventModifierFlags flags = current ? current.modifierFlags : [NSEvent modifierFlags];
  return FromNSEventModifiers(flags);
}

bool Window::IsCapsLockOn() const {
  return ([NSEvent modifierFlags] & NSEventModifierFlagCapsLock) != 0;
}

void Window::StartModifierObservation() {
  NSWindow* window = pimpl_->ns_window_;
  if (!window || pimpl_->modifier_monitor_) {
    return;
  }
  Impl* impl = pimpl_.get();
  Window* owner = this;
  impl->last_observed_modifiers_ = FromNSEventModifiers([NSEvent modifierFlags]);
  impl->has_observed_modifiers_ = true;

  auto publish = [impl, owner](uint32_t mods) {
    if (!impl->has_observed_modifiers_ || mods != impl->last_observed_modifiers_) {
      impl->last_observed_modifiers_ = mods;
      impl->has_observed_modifiers_ = true;
      owner->Emit(WindowModifiersChangedEvent(impl->id_, mods));
    }
  };

  impl->modifier_monitor_ = [NSEvent
      addLocalMonitorForEventsMatchingMask:(NSEventMaskFlagsChanged | NSEventMaskKeyDown)
                                   handler:^NSEvent*(NSEvent* event) {
                                     if (!event) {
                                       return event;
                                     }
                                     NSWindow* target = impl->ns_window_;
                                     if (!target) {
                                       return event;
                                     }
                                     if (event.type == NSEventTypeFlagsChanged) {
                                       if (event.window == target ||
                                           (event.window == nil && [target isKeyWindow])) {
                                         publish(FromNSEventModifiers(event.modifierFlags));
                                       }
                                     } else if (event.type == NSEventTypeKeyDown) {
                                       if (event.window == target ||
                                           (event.window == nil && [target isKeyWindow])) {
                                         const NSEventModifierFlags significant =
                                             event.modifierFlags &
                                             (NSEventModifierFlagCommand |
                                              NSEventModifierFlagControl |
                                              NSEventModifierFlagOption |
                                              NSEventModifierFlagShift);
                                         NSString* chars =
                                             [[event charactersIgnoringModifiers] lowercaseString];
                                         const BOOL is_paste_key =
                                             significant == NSEventModifierFlagCommand &&
                                             ([chars isEqualToString:@"v"] || event.keyCode == 9);
                                         if (is_paste_key) {
                                           NSResponder* fr = [target firstResponder];
                                           const BOOL is_text_input =
                                               [fr isKindOfClass:[NSText class]] ||
                                               ([fr isKindOfClass:[NSTextField class]] &&
                                                [(NSTextField*)fr isEditable]);
                                           if (!is_text_input) {
                                             owner->Emit(WindowPasteRequestedEvent(impl->id_));
                                           }
                                         }
                                       }
                                     }
                                     return event;
                                   }];
#if !__has_feature(objc_arc)
  [impl->modifier_monitor_ retain];
#endif

  auto sync_live = ^(NSNotification*) {
    publish(FromNSEventModifiers([NSEvent modifierFlags]));
  };
  NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
  impl->key_gain_observer_ = [center addObserverForName:NSWindowDidBecomeKeyNotification
                                                 object:window
                                                  queue:nil
                                             usingBlock:sync_live];
  impl->key_resign_observer_ = [center addObserverForName:NSWindowDidResignKeyNotification
                                                   object:window
                                                    queue:nil
                                               usingBlock:sync_live];
#if !__has_feature(objc_arc)
  [impl->key_gain_observer_ retain];
  [impl->key_resign_observer_ retain];
#endif
}

void Window::StopModifierObservation() {
  if (pimpl_) {
    pimpl_->StopModifierMonitoring();
  }
}

WindowFocusId Window::SaveFocus() {
  NSWindow* window = pimpl_->ns_window_;
  if (!window || pimpl_->closed_) {
    return IdAllocator::kInvalidId;
  }
  NSResponder* responder = [window firstResponder];
  if (!responder || responder == window) {
    return IdAllocator::kInvalidId;
  }
  // When an NSTextField is editing, firstResponder is the window's shared
  // field editor; unwrap it to the owning delegate view so restoration
  // re-attaches editing focus to the right control.
  if ([responder isKindOfClass:[NSTextView class]] && [(NSTextView*)responder isFieldEditor]) {
    id delegate = [(NSTextView*)responder delegate];
    if ([delegate isKindOfClass:[NSResponder class]]) {
      responder = (NSResponder*)delegate;
    }
  }
  if (!pimpl_->saved_focus_) {
    pimpl_->saved_focus_ = [NSMapTable strongToWeakObjectsMapTable];
#if !__has_feature(objc_arc)
    [pimpl_->saved_focus_ retain];
#endif
  }
  WindowFocusId focus_id = pimpl_->next_focus_id_++;
  if (focus_id == IdAllocator::kInvalidId) {
    focus_id = pimpl_->next_focus_id_++;
  }
  [pimpl_->saved_focus_ setObject:responder forKey:@(focus_id)];
  return focus_id;
}

void Window::ClearFocus() {
  NSWindow* window = pimpl_->ns_window_;
  if (!window || pimpl_->closed_) {
    return;
  }
  [window makeFirstResponder:nil];
}

bool Window::RestoreFocus(WindowFocusId focus_id) {
  if (focus_id == IdAllocator::kInvalidId || !pimpl_->saved_focus_) {
    return false;
  }
  NSNumber* key = @(focus_id);
  NSResponder* target = [pimpl_->saved_focus_ objectForKey:key];
  [pimpl_->saved_focus_ removeObjectForKey:key];
  NSWindow* window = pimpl_->ns_window_;
  if (!window || pimpl_->closed_ || !target) {
    return false;
  }
  if ([target isKindOfClass:[NSView class]]) {
    NSView* view = (NSView*)target;
    if (view.window != window || view.isHiddenOrHasHiddenAncestor) {
      return false;
    }
    if ([view isKindOfClass:[NSControl class]] && ![(NSControl*)view isEnabled]) {
      return false;
    }
    if ([view isKindOfClass:[NSTextView class]]) {
      NSTextView* text_view = (NSTextView*)view;
      if (!text_view.isEditable && !text_view.isSelectable) {
        return false;
      }
    }
  }
  if (![target acceptsFirstResponder]) {
    return false;
  }
  return [window makeFirstResponder:target] == YES;
}

bool Window::DiscardSavedFocus(WindowFocusId focus_id) {
  if (focus_id == IdAllocator::kInvalidId || !pimpl_->saved_focus_) {
    return false;
  }
  NSNumber* key = @(focus_id);
  const bool existed = [pimpl_->saved_focus_ objectForKey:key] != nil;
  [pimpl_->saved_focus_ removeObjectForKey:key];
  return existed;
}

bool Window::IsTextComposing() const {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) {
    return false;
  }
  NSResponder* responder = [window firstResponder];
  if (!responder) {
    return false;
  }
  if ([responder conformsToProtocol:@protocol(NSTextInputClient)]) {
    return [(id<NSTextInputClient>)responder hasMarkedText] == YES;
  }
  if ([responder isKindOfClass:[NSTextField class]]) {
    NSText* editor = [(NSTextField*)responder currentEditor];
    if (editor && [editor conformsToProtocol:@protocol(NSTextInputClient)]) {
      return [(id<NSTextInputClient>)editor hasMarkedText] == YES;
    }
  }
  return false;
}

void Window::Show() {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return;
  if (auto* coordinator = NativeApiGetFullScreenCoordinator(window, false)) {
    coordinator->pending_hide = NO;
  }
  if (IsFocusable()) NativeApiRememberFocusReturnTarget(window);
  const NSWindowAnimationBehavior saved_anim = window.animationBehavior;
  window.animationBehavior = NSWindowAnimationBehaviorNone;
  [window setIsVisible:YES];
  // Non-activating windows and caller-supplied panels receive key focus when
  // shown without activating the application.
  const BOOL is_non_activating = NativeApiWindowIsNonActivating(window);
  const BOOL is_external_panel =
      [window isKindOfClass:[NSPanel class]] &&
      ![window isKindOfClass:[NativeApiPanel class]];
  if (!is_non_activating && !is_external_panel) {
    [[NSApplication sharedApplication] activateIgnoringOtherApps:YES];
  }
  [window makeKeyAndOrderFront:nil];
  window.animationBehavior = saved_anim;
  NativeApiAttachPendingParentWindow(window);
  NativeApiRefreshLightDismiss(window);
  MacKeepScreenOnRegistry().SetVisible(MacWindowKeepScreenOnKey(window), true);
  NativeApiNotifyWindowShown(window);
}

void Window::ShowInactive() {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return;
  if (auto* coordinator = NativeApiGetFullScreenCoordinator(window, false)) {
    coordinator->pending_hide = NO;
  }
  const NSWindowAnimationBehavior saved_anim = window.animationBehavior;
  window.animationBehavior = NSWindowAnimationBehaviorNone;
  [window setIsVisible:YES];
  [window orderFrontRegardless];
  window.animationBehavior = saved_anim;
  NativeApiAttachPendingParentWindow(window);
  NativeApiRefreshLightDismiss(window);
  MacKeepScreenOnRegistry().SetVisible(MacWindowKeepScreenOnKey(window), true);
  NativeApiNotifyWindowShown(window);
}

void Window::Hide() {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return;
  MacKeepScreenOnRegistry().SetVisible(MacWindowKeepScreenOnKey(window), false);
  if (auto* light_dismiss = NativeApiGetLightDismissController(window, false)) {
    [light_dismiss stopMonitoring];
  }
  if (IsFullScreen()) {
    auto* coordinator = NativeApiGetFullScreenCoordinator(window, true);
    if (!coordinator->pending_hide) {
      coordinator->pending_hide = YES;
      [window toggleFullScreen:nil];
    }
    return;
  }
  if (auto* coordinator = NativeApiGetFullScreenCoordinator(window, false)) {
    coordinator->pending_hide = NO;
  }
  NativeApiDetachFromParentWindow(window, true);
  // Suppress AppKit's fade-and-shrink animation for document windows so Hide()
  // removes the window within a single frame, matching Windows and Linux.
  const NSWindowAnimationBehavior saved_anim = window.animationBehavior;
  window.animationBehavior = NSWindowAnimationBehaviorNone;
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  [window setIsVisible:NO];
  [window orderOut:nil];
  [CATransaction commit];
  window.animationBehavior = saved_anim;
  [[NSNotificationCenter defaultCenter] postNotificationName:@"NativeApiWindowDidHideNotification"
                                                      object:window];
}

bool Window::IsVisible() const {
  return [pimpl_->ns_window_ isVisible];
}

WindowOcclusionState Window::GetOcclusionState() const {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return WindowOcclusionState::Unknown;
  return ([window occlusionState] & NSWindowOcclusionStateVisible) ? WindowOcclusionState::Visible
                                                                   : WindowOcclusionState::Occluded;
}

bool Window::IsOcclusionStateSupported() {
  return true;
}

bool Window::IsPositioningSupported() {
  return true;
}

static void NativeApiProgrammaticZoom(NSWindow* window) {
  NSNumber* previous = objc_getAssociatedObject(window, kWindowZoomBypassKey);
  objc_setAssociatedObject(window, kWindowZoomBypassKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  @try { [window zoom:nil]; }
  @finally {
    objc_setAssociatedObject(window, kWindowZoomBypassKey, previous,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
}

void Window::Maximize() {
  if (!IsMaximized()) NativeApiProgrammaticZoom(pimpl_->ns_window_);
}

void Window::Unmaximize() {
  if (IsMaximized()) NativeApiProgrammaticZoom(pimpl_->ns_window_);
}

bool Window::IsMaximized() const {
  return [pimpl_->ns_window_ isZoomed];
}

void Window::Minimize() {
  if (!IsMinimized()) {
    [pimpl_->ns_window_ miniaturize:nil];
  }
}

void Window::Restore() {
  if (IsMinimized()) {
    [pimpl_->ns_window_ deminiaturize:nil];
  }
}

bool Window::IsMinimized() const {
  return [pimpl_->ns_window_ isMiniaturized];
}

void Window::SetFullScreen(bool is_full_screen) {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return;
  if (is_full_screen) {
    if (!IsFullScreen()) {
      if (NativeApiWindowIsAlwaysOnTop(window)) {
        auto* coordinator = NativeApiGetFullScreenCoordinator(window, true);
        coordinator->restore_always_on_top = YES;
        [window setLevel:NSNormalWindowLevel];
      }
      [window toggleFullScreen:nil];
    }
  } else {
    if (IsFullScreen()) {
      [window toggleFullScreen:nil];
    }
  }
}

bool Window::IsFullScreen() const {
  return [pimpl_->ns_window_ styleMask] & NSWindowStyleMaskFullScreen;
}

//// void Window::SetBackgroundColor(Color color);
//// Color Window::GetBackgroundColor() const;

void Window::SetBounds(Rectangle bounds) {
  // Convert from topLeft coordinate system to bottom-left (macOS default)
  NSRect topLeftRect = NSMakeRect(bounds.x, bounds.y, bounds.width, bounds.height);
  NSRect nsRect = NSRectExt::bottomLeft(topLeftRect);
  [pimpl_->ns_window_ setFrame:nsRect display:YES animate:NO];
  [pimpl_->ns_window_.contentView layoutSubtreeIfNeeded];
}

Rectangle Window::GetBounds() const {
  NSRect frame = [pimpl_->ns_window_ frame];
  // Convert from bottom-left (macOS default) to top-left coordinate system
  CGPoint topLeft = NSRectExt::topLeft(frame);
  Rectangle bounds = {topLeft.x, topLeft.y, static_cast<double>(frame.size.width),
                      static_cast<double>(frame.size.height)};
  return bounds;
}

void Window::SetSize(Size size, bool animate) {
  NSRect frame = [pimpl_->ns_window_ frame];
  frame.origin.y += (frame.size.height - size.height);
  frame.size.width = size.width;
  frame.size.height = size.height;
  if (animate) {
    [[pimpl_->ns_window_ animator] setFrame:frame display:YES animate:YES];
  } else {
    [pimpl_->ns_window_ setFrame:frame display:YES];
  }
}

Size Window::GetSize() const {
  NSRect frame = [pimpl_->ns_window_ frame];
  Size size = {static_cast<double>(frame.size.width), static_cast<double>(frame.size.height)};
  return size;
}

void Window::SetContentSize(Size size) {
  [pimpl_->ns_window_ setContentSize:NSMakeSize(size.width, size.height)];
}

Size Window::GetContentSize() const {
  NSRect frame = [pimpl_->ns_window_ contentRectForFrameRect:[pimpl_->ns_window_ frame]];
  Size size = {static_cast<double>(frame.size.width), static_cast<double>(frame.size.height)};
  return size;
}

std::shared_ptr<Image> Window::CaptureContentImage() const {
  if (!pimpl_->ns_window_ || pimpl_->closed_) {
    return nullptr;
  }
  return detail::CaptureMacNSViewSnapshot(pimpl_->ns_window_.contentView);
}

void Window::SetContentBounds(Rectangle bounds) {
  // Convert from topLeft coordinate system to bottom-left (macOS default)
  NSRect topLeftRect = NSMakeRect(bounds.x, bounds.y, bounds.width, bounds.height);
  NSRect contentRect = NSRectExt::bottomLeft(topLeftRect);

  // Set the content view frame
  NSRect frameRect = [pimpl_->ns_window_ frameRectForContentRect:contentRect];
  [pimpl_->ns_window_ setFrame:frameRect display:YES];
}

Rectangle Window::GetContentBounds() const {
  if (!pimpl_->ns_window_) {
    return {0.0, 0.0, 0.0, 0.0};
  }
  NSRect contentRect = [pimpl_->ns_window_ contentRectForFrameRect:[pimpl_->ns_window_ frame]];
  // Convert from bottom-left (macOS default) to top-left coordinate system
  CGPoint topLeft = NSRectExt::topLeft(contentRect);
  Rectangle bounds = {topLeft.x, topLeft.y, static_cast<double>(contentRect.size.width),
                      static_cast<double>(contentRect.size.height)};
  return bounds;
}

Point Window::ClientToScreen(Point client_point) const {
  if (!pimpl_->ns_window_ || [NSScreen screens].count == 0) {
    return {0.0, 0.0};
  }
  NSRect content_rect = [pimpl_->ns_window_ contentRectForFrameRect:[pimpl_->ns_window_ frame]];
  NSPoint screen_bottom_left =
      NSMakePoint(content_rect.origin.x + client_point.x,
                  content_rect.origin.y + content_rect.size.height - client_point.y);
  CGPoint screen_top_left = NSPointExt::topLeft(screen_bottom_left);
  return {static_cast<double>(screen_top_left.x), static_cast<double>(screen_top_left.y)};
}

Point Window::ScreenToClient(Point screen_point) const {
  if (!pimpl_->ns_window_ || [NSScreen screens].count == 0) {
    return {0.0, 0.0};
  }
  NSRect content_rect = [pimpl_->ns_window_ contentRectForFrameRect:[pimpl_->ns_window_ frame]];
  NSPoint screen_bottom_left = NSPointExt::bottomLeft(CGPointMake(screen_point.x, screen_point.y));
  return {static_cast<double>(screen_bottom_left.x - content_rect.origin.x),
          static_cast<double>(content_rect.origin.y + content_rect.size.height -
                              screen_bottom_left.y)};
}

EdgeInsets Window::GetFrameInsets() const {
  if (!pimpl_->ns_window_) {
    return {0.0, 0.0, 0.0, 0.0};
  }
  NSRect frame = [pimpl_->ns_window_ frame];
  NSRect content = [pimpl_->ns_window_ contentRectForFrameRect:frame];
  const double left = static_cast<double>(content.origin.x - frame.origin.x);
  const double bottom = static_cast<double>(content.origin.y - frame.origin.y);
  const double right = static_cast<double>((frame.origin.x + frame.size.width) -
                                           (content.origin.x + content.size.width));
  const double top = static_cast<double>((frame.origin.y + frame.size.height) -
                                         (content.origin.y + content.size.height));
  return {std::max(0.0, top), std::max(0.0, right), std::max(0.0, bottom), std::max(0.0, left)};
}

double Window::GetScaleFactor() const {
  NSWindow* ns_window = pimpl_->ns_window_;
  if (!ns_window || pimpl_->closed_) {
    return 1.0;
  }
  CGFloat scale = [ns_window backingScaleFactor];
  if (!(scale > 0.0) && ns_window.screen) {
    scale = ns_window.screen.backingScaleFactor;
  }
  return pixel_rounding::SafeScaleFactor(static_cast<double>(scale));
}

void Window::SetMinimumSize(Size size) {
  [pimpl_->ns_window_ setMinSize:NSMakeSize(size.width, size.height)];
}

Size Window::GetMinimumSize() const {
  NSSize size = [pimpl_->ns_window_ minSize];
  return Size{static_cast<double>(size.width), static_cast<double>(size.height)};
}

void Window::SetMaximumSize(Size size) {
  [pimpl_->ns_window_ setMaxSize:NSMakeSize(size.width, size.height)];
}

void Window::SetAspectRatio(double aspect_ratio) {
  NSWindow* window = pimpl_->ns_window_;
  // Stored on the NSWindow, so every wrapper of it (and a later title bar style
  // change) sees the same ratio.
  objc_setAssociatedObject(window, kWindowAspectRatioKey,
                           aspect_ratio > 0.0 ? @(aspect_ratio) : nil,
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  NativeApiApplyAspectRatio(window);
}

double Window::GetAspectRatio() const {
  return NativeApiGetAspectRatio(pimpl_->ns_window_);
}

Size Window::GetMaximumSize() const {
  NSSize size = [pimpl_->ns_window_ maxSize];
  return Size{static_cast<double>(size.width), static_cast<double>(size.height)};
}

void Window::SetResizable(bool is_resizable) {
  detail::WindowPropertyScope property_scope(*this);
  NSUInteger style_mask = [pimpl_->ns_window_ styleMask];
  if (is_resizable) {
    style_mask |= NSWindowStyleMaskResizable;
  } else {
    style_mask &= ~NSWindowStyleMaskResizable;
  }
  [pimpl_->ns_window_ setStyleMask:style_mask];
}

bool Window::IsResizable() const {
  return [pimpl_->ns_window_ styleMask] & NSWindowStyleMaskResizable;
}

void Window::SetMovable(bool is_movable) {
  detail::WindowPropertyScope property_scope(*this);
  NSWindow* window = pimpl_->ns_window_;
  if (!window) {
    return;
  }
  objc_setAssociatedObject(window, kWindowMovableKey, @(is_movable),
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  NativeApiUpdateWindowMovable(window);
}

bool Window::IsMovable() const {
  NSWindow* window = pimpl_->ns_window_;
  return window && NativeApiWindowIsMovable(window);
}

void Window::SetMinimizable(bool is_minimizable) {
  detail::WindowPropertyScope property_scope(*this);
  NSUInteger style_mask = [pimpl_->ns_window_ styleMask];
  if (is_minimizable) {
    style_mask |= NSWindowStyleMaskMiniaturizable;
  } else {
    style_mask &= ~NSWindowStyleMaskMiniaturizable;
  }
  [pimpl_->ns_window_ setStyleMask:style_mask];
}

bool Window::IsMinimizable() const {
  return [pimpl_->ns_window_ styleMask] & NSWindowStyleMaskMiniaturizable;
}

void Window::SetMaximizable(bool is_maximizable) {
  detail::WindowPropertyScope property_scope(*this);
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return;
  objc_setAssociatedObject(window, kWindowMaximizableKey, @(is_maximizable),
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  NativeApiInstallZoomPolicy(window);
}

bool Window::IsMaximizable() const {
  return pimpl_->ns_window_ && NativeApiWindowIsMaximizable(pimpl_->ns_window_);
}

void Window::SetFullScreenable(bool is_full_screenable) {
  detail::WindowPropertyScope property_scope(*this);
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return;
  auto behavior = window.collectionBehavior;
  if (is_full_screenable) {
    behavior &= ~NSWindowCollectionBehaviorFullScreenNone;
    behavior |= NSWindowCollectionBehaviorFullScreenPrimary;
  } else {
    behavior &= ~(NSWindowCollectionBehaviorFullScreenPrimary |
                  NSWindowCollectionBehaviorFullScreenAuxiliary);
    behavior |= NSWindowCollectionBehaviorFullScreenNone;
  }
  @try {
    window.collectionBehavior = behavior;
  } @catch (NSException* exception) {
    NATIVEAPI_LOG_WARN("Window", "Failed to set collectionBehavior in SetFullScreenable: "
                                     << (exception.reason ? [exception.reason UTF8String]
                                                          : "unknown"));
  }
}

bool Window::IsFullScreenable() const {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return false;
  const auto behavior = [window collectionBehavior];
  if (behavior & NSWindowCollectionBehaviorFullScreenNone) return false;
  if (behavior & NSWindowCollectionBehaviorFullScreenPrimary) return true;
  return ([window styleMask] & NSWindowStyleMaskResizable) != 0;
}

void Window::SetClosable(bool is_closable) {
  detail::WindowPropertyScope property_scope(*this);
  NSUInteger style_mask = [pimpl_->ns_window_ styleMask];
  if (is_closable) {
    style_mask |= NSWindowStyleMaskClosable;
  } else {
    style_mask &= ~NSWindowStyleMaskClosable;
  }
  [pimpl_->ns_window_ setStyleMask:style_mask];
}

bool Window::IsClosable() const {
  return [pimpl_->ns_window_ styleMask] & NSWindowStyleMaskClosable;
}

void Window::SetWindowControlButtonsVisible(bool is_visible) {
  detail::WindowPropertyScope property_scope(*this);
  objc_setAssociatedObject(pimpl_->ns_window_, kWindowButtonsVisibleKey, @(is_visible),
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  NativeApiApplyWindowControlButtons(pimpl_->ns_window_);
}

bool Window::IsWindowControlButtonsVisible() const {
  NSWindow* window = pimpl_->ns_window_;
  if (!window || IsFrameless()) return false;
  for (NSWindowButton kind : {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
    NSButton* button = [window standardWindowButton:kind];
    if (button && ![button isHiddenOrHasHiddenAncestor]) return true;
  }
  return false;
}

void Window::SetAlwaysOnTop(bool is_always_on_top) {
  SetLevel(is_always_on_top ? WindowLevel::Floating : WindowLevel::Normal);
}

bool Window::IsAlwaysOnTop() const {
  return NativeApiWindowIsAlwaysOnTop(pimpl_->ns_window_);
}

bool Window::SetLevel(WindowLevel level) {
  detail::WindowPropertyScope property_scope(*this);
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return false;
  const NSInteger target = NativeApiNSWindowLevel(level);
  if (target >= NSStatusWindowLevel) {
    NativeApiInstallUnconstrainedFrameOverride(window);
  }
  if (target >= NSFloatingWindowLevel) {
    auto* coordinator = NativeApiGetFullScreenCoordinator(window, true);
    if (IsFullScreen()) {
      coordinator->restore_always_on_top = YES;
      coordinator->restore_level = target;
      [window setLevel:NSNormalWindowLevel];
    } else {
      coordinator->restore_always_on_top = NO;
      coordinator->restore_level = target;
      [window setLevel:target];
    }
  } else {
    if (auto* coordinator = NativeApiGetFullScreenCoordinator(window, false)) {
      coordinator->restore_always_on_top = NO;
      coordinator->restore_level = NSNormalWindowLevel;
    }
    if ([window level] >= NSFloatingWindowLevel) {
      [window setLevel:NSNormalWindowLevel];
    }
  }
  return true;
}

WindowLevel Window::GetLevel() const {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return WindowLevel::Normal;
  if (auto* coordinator = NativeApiGetFullScreenCoordinator(window, false)) {
    if (coordinator->restore_always_on_top) {
      return NativeApiWindowLevelFromNS(coordinator->restore_level);
    }
  }
  return NativeApiWindowLevelFromNS([window level]);
}

// One level below NSNormalWindowLevel: beneath every ordinary window, above the desktop.
static const NSInteger kAlwaysOnBottomWindowLevel = NSNormalWindowLevel - 1;

void Window::SetAlwaysOnBottom(bool is_always_on_bottom) {
  detail::WindowPropertyScope property_scope(*this);
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return;
  if (is_always_on_bottom) {
    if (auto* coordinator = NativeApiGetFullScreenCoordinator(window, false)) {
      coordinator->restore_always_on_top = NO;
    }
  }
  [window setLevel:is_always_on_bottom ? kAlwaysOnBottomWindowLevel : NSNormalWindowLevel];
}

bool Window::IsAlwaysOnBottom() const {
  return [pimpl_->ns_window_ level] == kAlwaysOnBottomWindowLevel;
}

bool Window::SetParentWindow(std::shared_ptr<Window> parent) {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) {
    return false;
  }
  if (!parent) {
    NativeApiDetachFromParentWindow(window, false);
    InvalidatePopupBindingIfParentChanged(nullptr);
    return true;
  }
  NSWindow* parent_window = (__bridge NSWindow*)parent->GetNativeObject();
  if (!parent_window) {
    return false;
  }
  // Neither itself nor one of its own descendants
  for (NSWindow* ancestor = parent_window; ancestor; ancestor = [ancestor parentWindow]) {
    if (ancestor == window) {
      return false;
    }
  }
  NativeApiDetachFromParentWindow(window, false);
  objc_setAssociatedObject(window, kWindowPendingParentKey, parent_window,
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  NativeApiAttachPendingParentWindow(window);
  InvalidatePopupBindingIfParentChanged(parent);
  return true;
}

std::shared_ptr<Window> Window::GetParentWindow() const {
  NSWindow* window = pimpl_->ns_window_;
  NSWindow* parent_window = [window parentWindow];
  if (!parent_window) {
    parent_window = objc_getAssociatedObject(window, kWindowPendingParentKey);
  }
  if (!parent_window) {
    return nullptr;
  }
  if (NSNumber* existing_id = objc_getAssociatedObject(parent_window, kWindowIdKey)) {
    if (auto registered = WindowManager::GetInstance().Get([existing_id unsignedIntValue])) {
      return registered;
    }
  }
  // The wrapper takes the ID the native window already carries, which is how
  // the registered Window for it, if there is one, is found.
  auto wrapper = std::make_shared<Window>((__bridge void*)parent_window);
  auto registered = WindowManager::GetInstance().Get(wrapper->GetId());
  return registered ? registered : wrapper;
}

void Window::SetNonActivating(bool is_non_activating) {
  NativeApiUpdateWindowClass(pimpl_->ns_window_, is_non_activating);
}

bool Window::IsNonActivating() const {
  return NativeApiWindowIsNonActivating(pimpl_->ns_window_);
}

bool Window::SetLightDismiss(bool is_light_dismiss) {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) {
    return false;
  }
  auto* controller = NativeApiGetLightDismissController(window, is_light_dismiss);
  if (!controller) {
    return true;
  }
  controller->enabled = is_light_dismiss ? YES : NO;
  NativeApiRefreshLightDismiss(window);
  return true;
}

bool Window::IsLightDismiss() const {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) {
    return false;
  }
  auto* controller = NativeApiGetLightDismissController(window, false);
  return controller && controller->enabled;
}

void Window::SetPosition(Point point) {
  // Convert from topLeft coordinate system to bottom-left (macOS default)
  // We need the window height to correctly convert the top-left position
  NSRect frame = [pimpl_->ns_window_ frame];
  CGPoint topLeftPoint = {point.x, point.y};
  NSPoint bottomLeft = NSPointExt::bottomLeftForWindow(topLeftPoint, frame.size.height);
  [pimpl_->ns_window_ setFrameOrigin:bottomLeft];
}

Point Window::GetPosition() const {
  NSRect frame = [pimpl_->ns_window_ frame];
  // Convert from bottom-left (macOS default) to top-left coordinate system
  CGPoint topLeft = NSRectExt::topLeft(frame);
  Point point = {topLeft.x, topLeft.y};
  return point;
}

void Window::Center() {
  // Use NSWindow's center method which automatically centers on the main screen
  [pimpl_->ns_window_ center];
}

void Window::SetTitle(std::string title) {
  detail::WindowPropertyScope property_scope(*this);
  [pimpl_->ns_window_ setTitle:[NSString stringWithUTF8String:title.c_str()]];
}

std::string Window::GetTitle() const {
  NSString* title = [pimpl_->ns_window_ title];
  return title ? std::string([title UTF8String]) : std::string();
}

bool Window::SetFrameless(bool is_frameless) {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return false;
  if (is_frameless == IsFrameless()) return true;
  detail::WindowPropertyScope property_scope(*this);
  if (is_frameless) {
    if (!objc_getAssociatedObject(window, kWindowFramelessSavedStyleKey)) {
      objc_setAssociatedObject(window, kWindowFramelessSavedStyleKey, @(window.styleMask),
                               OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    NativeApiInstallFocusOverride(window);
    objc_setAssociatedObject(window, kWindowFramelessKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    objc_setAssociatedObject(window, kWindowTitleBarHiddenKey, @YES,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    objc_setAssociatedObject(window, kWindowTitleBarStyleKey,
                             @(static_cast<int>(TitleBarStyle::Hidden)),
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    NativeApiApplyTitleBarAppearance(window);
    NSView* title_view = [[window standardWindowButton:NSWindowCloseButton] superview].superview;
    if (title_view) {
      objc_setAssociatedObject(window, kWindowFramelessTitleViewKey, title_view,
                               OBJC_ASSOCIATION_RETAIN_NONATOMIC);
      title_view.hidden = YES;
    }
  } else {
    SetTitleBarStyle(TitleBarStyle::Normal);
  }
  return true;
}

bool Window::IsFrameless() const {
  return [objc_getAssociatedObject(pimpl_->ns_window_, kWindowFramelessKey) boolValue];
}

void Window::SetTitleBarStyle(TitleBarStyle style) {
  detail::WindowPropertyScope property_scope(*this);
  if (!pimpl_->ns_window_) {
    return;
  }
  NSView* frameless_title = objc_getAssociatedObject(pimpl_->ns_window_, kWindowFramelessTitleViewKey);
  frameless_title.hidden = NO;
  objc_setAssociatedObject(pimpl_->ns_window_, kWindowFramelessTitleViewKey, nil,
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  objc_setAssociatedObject(pimpl_->ns_window_, kWindowFramelessKey, nil,
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  const BOOL hidden = style == TitleBarStyle::Hidden;
  const BOOL has_shadow = HasShadow();
  // Record the movable preference before the hidden flag starts to affect -isMovable.
  NativeApiUpdateWindowMovable(pimpl_->ns_window_);
  objc_setAssociatedObject(pimpl_->ns_window_, kWindowTitleBarHiddenKey, @(hidden),
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  objc_setAssociatedObject(pimpl_->ns_window_, kWindowTitleBarStyleKey,
                           @(static_cast<int>(style)), OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  NativeApiUpdateWindowMovable(pimpl_->ns_window_);

  NativeApiApplyTitleBarAppearance(pimpl_->ns_window_);
  NativeApiUpdateWindowClass(pimpl_->ns_window_, NativeApiWindowIsNonActivating(pimpl_->ns_window_));

  // The style says what the buttons do by default; SetWindowControlButtonsVisible()
  // after this call overrides it.
  objc_setAssociatedObject(pimpl_->ns_window_, kWindowButtonsVisibleKey, @(!hidden),
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  NativeApiApplyWindowControlButtons(pimpl_->ns_window_);

  // Title-bar changes must preserve the caller's shadow preference.
  pimpl_->ns_window_.opaque = NO;
  SetHasShadow(has_shadow);
}

bool Window::SetContentUnderTitleBar(bool is_content_under_title_bar) {
  if (!pimpl_->ns_window_) {
    return false;
  }
  objc_setAssociatedObject(pimpl_->ns_window_, kWindowContentUnderTitleBarKey,
                           @(is_content_under_title_bar), OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  NativeApiApplyTitleBarAppearance(pimpl_->ns_window_);
  return true;
}

bool Window::IsContentUnderTitleBar() const {
  return NativeApiWindowHasContentUnderTitleBar(pimpl_->ns_window_);
}

bool Window::SetContentProtection(bool is_content_protected) {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return false;
  const NSWindowSharingType expected =
      is_content_protected ? NSWindowSharingNone : NSWindowSharingReadOnly;
  window.sharingType = expected;
  if (window.sharingType != expected) {
    NATIVEAPI_LOG_WARN("Window", "Failed to set NSWindow sharingType for content protection");
    return false;
  }
  return true;
}

bool Window::IsContentProtected() const {
  NSWindow* window = pimpl_->ns_window_;
  return window && window.sharingType == NSWindowSharingNone;
}

bool Window::IsContentProtectionSupported() {
  return true;
}

static void NativeApiApplyWindowCornerRadius(NSWindow* window,
                                             double radius,
                                             bool masks_to_bounds) {
  if (!window) return;
  NSView* content = [window contentView];
  if (content) {
    content.wantsLayer = YES;
    if (CALayer* layer = content.layer) {
      layer.cornerRadius = static_cast<CGFloat>(radius);
      if (@available(macOS 10.15, *)) {
        layer.cornerCurve = kCACornerCurveContinuous;
      }
      layer.masksToBounds = masks_to_bounds ? YES : NO;
    }
  }
  [window invalidateShadow];
}

bool Window::SetCornerPreference(WindowCornerPreference preference) {
  NSWindow* window = pimpl_->ns_window_;
  if (!window || pimpl_->closed_) return false;
  double radius = 0.0;
  bool masks_to_bounds = false;
  switch (preference) {
    case WindowCornerPreference::Default:
      radius = 0.0;
      masks_to_bounds = false;
      break;
    case WindowCornerPreference::DoNotRound:
      radius = 0.0;
      masks_to_bounds = true;
      break;
    case WindowCornerPreference::Round:
      radius = 10.0;
      masks_to_bounds = true;
      break;
    case WindowCornerPreference::RoundSmall:
      radius = 6.0;
      masks_to_bounds = true;
      break;
    default:
      return false;
  }
  objc_setAssociatedObject(window, kWindowCornerPreferenceKey,
                           @(static_cast<int>(preference)), OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  objc_setAssociatedObject(window, kWindowCornerRadiusKey, @(radius),
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  NativeApiApplyWindowCornerRadius(window, radius, masks_to_bounds);
  return true;
}

WindowCornerPreference Window::GetCornerPreference() const {
  NSWindow* window = pimpl_->ns_window_;
  if (!window || pimpl_->closed_) return WindowCornerPreference::Default;
  NSNumber* value = objc_getAssociatedObject(window, kWindowCornerPreferenceKey);
  if (!value) return WindowCornerPreference::Default;
  switch ([value intValue]) {
    case static_cast<int>(WindowCornerPreference::DoNotRound):
      return WindowCornerPreference::DoNotRound;
    case static_cast<int>(WindowCornerPreference::Round):
      return WindowCornerPreference::Round;
    case static_cast<int>(WindowCornerPreference::RoundSmall):
      return WindowCornerPreference::RoundSmall;
    default:
      return WindowCornerPreference::Default;
  }
}

bool Window::IsCornerPreferenceSupported() {
  return true;
}

bool Window::SetCornerRadius(double radius) {
  NSWindow* window = pimpl_->ns_window_;
  if (!window || pimpl_->closed_ || !std::isfinite(radius) || radius < 0.0) {
    return false;
  }
  const WindowCornerPreference preference =
      radius > 0.0 ? WindowCornerPreference::Round : WindowCornerPreference::DoNotRound;
  objc_setAssociatedObject(window, kWindowCornerPreferenceKey,
                           @(static_cast<int>(preference)), OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  objc_setAssociatedObject(window, kWindowCornerRadiusKey, @(radius),
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  NativeApiApplyWindowCornerRadius(window, radius, radius > 0.0);
  return true;
}

double Window::GetCornerRadius() const {
  NSWindow* window = pimpl_->ns_window_;
  if (!window || pimpl_->closed_) return 0.0;
  NSNumber* value = objc_getAssociatedObject(window, kWindowCornerRadiusKey);
  return value ? [value doubleValue] : 0.0;
}

bool Window::HasAttachedSheet() const {
  NSWindow* window = pimpl_->ns_window_;
  return window && !pimpl_->closed_ && !NativeApiWindowIsClosed(window) &&
         [window attachedSheet] != nil;
}

void Window::SetAccessibilityTitle(const std::string& title) {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return;
  [window setAccessibilityTitle:[NSString stringWithUTF8String:title.c_str()]];
}

std::string Window::GetAccessibilityTitle() const {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return std::string();
  NSString* title = [window accessibilityTitle];
  return title ? std::string([title UTF8String]) : std::string();
}

void Window::SetCloseButtonAccessibilityIdentifier(const std::string& identifier) {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return;
  NSString* ns_id = [NSString stringWithUTF8String:identifier.c_str()];
  objc_setAssociatedObject(window, kWindowCloseButtonA11yIdKey, ns_id,
                           OBJC_ASSOCIATION_COPY_NONATOMIC);
  [[window standardWindowButton:NSWindowCloseButton] setAccessibilityIdentifier:ns_id];
}

std::string Window::GetCloseButtonAccessibilityIdentifier() const {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) return std::string();
  NSString* value = [[window standardWindowButton:NSWindowCloseButton] accessibilityIdentifier];
  if (!value) {
    value = objc_getAssociatedObject(window, kWindowCloseButtonA11yIdKey);
  }
  return value ? std::string([value UTF8String]) : std::string();
}

bool Window::IsContentUnderTitleBarSupported() {
  return true;
}

TitleBarStyle Window::GetTitleBarStyle() const {
  return NativeApiWindowGetTitleBarStyle(pimpl_->ns_window_);
}

void Window::SetHasShadow(bool has_shadow) {
  if (auto* custom = NativeApiGetCustomShadow(pimpl_->ns_window_)) {
    custom->enabled = has_shadow;
    [custom update];
  } else {
    [pimpl_->ns_window_ setHasShadow:has_shadow];
    [pimpl_->ns_window_ invalidateShadow];
  }
}

bool Window::HasShadow() const {
  if (auto* custom = NativeApiGetCustomShadow(pimpl_->ns_window_)) return custom->enabled;
  return [pimpl_->ns_window_ hasShadow];
}

bool Window::SetCustomShadow(std::shared_ptr<WindowShadow> shadow) {
  NSWindow* window = pimpl_->ns_window_;
  if (!window || (shadow && GetTitleBarStyle() != TitleBarStyle::Hidden)) return false;
  const bool enabled = HasShadow();
  auto* state = NativeApiGetCustomShadow(window);
  if (!shadow) {
    [state close];
    objc_setAssociatedObject(window, kNativeApiCustomShadowKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    window.hasShadow = enabled;
    [window invalidateShadow];
    return true;
  }
  if (!state) {
    state = [[NativeApiCustomShadow alloc] init];
    state->target = window;
    objc_setAssociatedObject(window, kNativeApiCustomShadowKey, state, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    for (NSNotificationName name in @[NSWindowDidResizeNotification, NSWindowDidChangeScreenNotification,
                                     NSWindowDidDeminiaturizeNotification,
                                     NSWindowWillCloseNotification])
      [[NSNotificationCenter defaultCenter] addObserver:state selector:@selector(changed:) name:name object:window];
#if !__has_feature(objc_arc)
    [state release];
#endif
  }
  state->options = std::make_shared<WindowShadow>(*shadow);
  state->enabled = enabled;
  [state update];
  return true;
}
std::shared_ptr<WindowShadow> Window::GetCustomShadow() const {
  auto* state = NativeApiGetCustomShadow(pimpl_->ns_window_);
  return state && state->options ? std::make_shared<WindowShadow>(*state->options) : nullptr;
}

void Window::SetOpacity(float opacity) {
  [pimpl_->ns_window_ setAlphaValue:opacity];
}

float Window::GetOpacity() const {
  return [pimpl_->ns_window_ alphaValue];
}

bool Window::SetVisualEffect(VisualEffect effect) {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) {
    return false;
  }
  NSVisualEffectView* effect_view = objc_getAssociatedObject(window, kWindowVisualEffectViewKey);
  NSViewController* content = NativeApiContentWithBackground(window);

  if (effect == VisualEffect::None) {
    if (effect_view) {
      [effect_view removeFromSuperview];
      objc_setAssociatedObject(window, kWindowVisualEffectViewKey, nil,
                               OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    // The content gets back the backing it had, or the one it was given meanwhile.
    NSColor* content_background = objc_getAssociatedObject(window, kWindowContentBackgroundKey);
    if (content_background && content) {
      [content performSelector:@selector(setBackgroundColor:) withObject:content_background];
    }
    objc_setAssociatedObject(window, kWindowContentBackgroundKey, nil,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    objc_setAssociatedObject(window, kWindowVisualEffectKey, nil,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return true;
  }

  NSVisualEffectMaterial material;
  switch (effect) {
    case VisualEffect::Blur:
      material = NSVisualEffectMaterialSidebar;
      break;
    case VisualEffect::Acrylic:
      material = NSVisualEffectMaterialUnderWindowBackground;
      break;
    case VisualEffect::Mica:
      material = NSVisualEffectMaterialWindowBackground;
      break;
    case VisualEffect::MicaAlt:
      material = NSVisualEffectMaterialTitlebar;
      break;
    case VisualEffect::Hud:
      material = NSVisualEffectMaterialHUDWindow;
      break;
    case VisualEffect::Popover:
      material = NSVisualEffectMaterialPopover;
      break;
    case VisualEffect::Menu:
      material = NSVisualEffectMaterialMenu;
      break;
    default:
      return false;
  }

  // The view is the lowest thing in the content view. A content view that draws into
  // layers of its own - a FlutterView does, at z positions from 0 up - would still end
  // up underneath it, so the effect's layer is pushed below those. (Next to the content
  // view is not an option: a foreign subview makes the frame view draw an old-style
  // title bar.) The view blends with what is behind the window, which needs neither a
  // clear background nor a non-opaque window: both stay as SetBackgroundColor() left them.
  NSView* content_view = [window contentView];
  if (!content_view) {
    return false;
  }
  if (!effect_view) {
    effect_view = [[NSVisualEffectView alloc] initWithFrame:[content_view bounds]];
    [effect_view setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
    [effect_view setBlendingMode:NSVisualEffectBlendingModeBehindWindow];
    [effect_view setState:NSVisualEffectStateActive];
    [effect_view setWantsLayer:YES];
    objc_setAssociatedObject(window, kWindowVisualEffectViewKey, effect_view,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  if ([effect_view superview] != content_view) {
    // Also after the content view was replaced: the effect moves to the new one.
    [effect_view setFrame:[content_view bounds]];
    [content_view addSubview:effect_view positioned:NSWindowBelow relativeTo:nil];
    [[effect_view layer] setZPosition:-1];
  }
  [effect_view setMaterial:material];

  if (content && !objc_getAssociatedObject(window, kWindowContentBackgroundKey)) {
    NSColor* content_background = [content performSelector:@selector(backgroundColor)];
    objc_setAssociatedObject(window, kWindowContentBackgroundKey,
                             content_background ?: [NSColor blackColor],
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  if (content) {
    [content performSelector:@selector(setBackgroundColor:) withObject:[NSColor clearColor]];
  }

  objc_setAssociatedObject(window, kWindowVisualEffectKey, @(static_cast<int>(effect)),
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  return true;
}

VisualEffect Window::GetVisualEffect() const {
  NSNumber* effect = objc_getAssociatedObject(pimpl_->ns_window_, kWindowVisualEffectKey);
  return effect ? static_cast<VisualEffect>([effect intValue]) : VisualEffect::None;
}

bool Window::IsVisualEffectSupported(VisualEffect effect) {
  return true;
}

bool Window::IsStatusBarWindow() const {
  if (!pimpl_ || !pimpl_->ns_window_) {
    return false;
  }
  Class status_bar_cls = NSClassFromString(@"NSStatusBarWindow");
  if (status_bar_cls && [pimpl_->ns_window_ isKindOfClass:status_bar_cls]) {
    return true;
  }
  return [NSStringFromClass([pimpl_->ns_window_ class]) isEqualToString:@"NSStatusBarWindow"];
}

bool Window::IsBrightnessSupported() {
  if (@available(macOS 10.14, *)) {
    return true;
  }
  return false;
}

bool Window::SetBrightness(Brightness brightness) {
  if (!pimpl_ || !pimpl_->ns_window_ || pimpl_->closed_) {
    return false;
  }
  if (IsStatusBarWindow()) {
    return false;
  }
  if (@available(macOS 10.14, *)) {
    NSAppearance* appearance = nil;
    switch (brightness) {
      case Brightness::Light:
        appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
        break;
      case Brightness::Dark:
        appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
        break;
      case Brightness::System:
      default:
        appearance = nil;  // Inherit from NSApp.appearance / system.
        break;
    }
    pimpl_->ns_window_.appearance = appearance;
#ifndef NATIVEAPI_EXCLUDE_SYSTEM_COLORS
    detail::NotifySystemColorsWindowAppearanceChanged(GetId());
#endif
    return true;
  }
  return brightness != Brightness::Dark;
}

Brightness Window::GetBrightness() const {
  if (!pimpl_ || !pimpl_->ns_window_) {
    return Brightness::System;
  }
  if (@available(macOS 10.14, *)) {
    NSAppearance* appearance = pimpl_->ns_window_.appearance;
    if (!appearance) {
      return Brightness::System;
    }
    NSAppearanceName match =
        [appearance bestMatchFromAppearancesWithNames:@[
          NSAppearanceNameAqua, NSAppearanceNameDarkAqua
        ]];
    if ([match isEqualToString:NSAppearanceNameDarkAqua]) {
      return Brightness::Dark;
    }
    return Brightness::Light;
  }
  return Brightness::System;
}

void Window::SetBackgroundColor(const Color& color) {
  NSColor* nsColor = [NSColor colorWithRed:color.r / 255.0
                                     green:color.g / 255.0
                                      blue:color.b / 255.0
                                     alpha:color.a / 255.0];
  [pimpl_->ns_window_ setBackgroundColor:nsColor];
  // A translucent background only shows through a window that says it is not
  // opaque; without this AppKit composites it over black.
  [pimpl_->ns_window_ setOpaque:color.a == 255];

  // The content takes the same colour (a FlutterViewController is what makes this
  // necessary) - once the visual effect is gone, if there is one: until then the
  // content stays clear so that the effect shows.
  NSViewController* content = NativeApiContentWithBackground(pimpl_->ns_window_);
  if (!content) {
    return;
  }
  if (objc_getAssociatedObject(pimpl_->ns_window_, kWindowContentBackgroundKey)) {
    objc_setAssociatedObject(pimpl_->ns_window_, kWindowContentBackgroundKey, nsColor,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return;
  }
  [content performSelector:@selector(setBackgroundColor:) withObject:nsColor];
}

Color Window::GetBackgroundColor() const {
  NSColor* nsColor = [pimpl_->ns_window_ backgroundColor];

  // Convert NSColor to RGB color space if needed
  NSColor* rgbColor = [nsColor colorUsingColorSpace:[NSColorSpace sRGBColorSpace]];
  if (!rgbColor) {
    // Fallback if conversion fails
    return Color::White;
  }

  CGFloat r, g, b, a;
  [rgbColor getRed:&r green:&g blue:&b alpha:&a];

  return Color::FromRGBA(
    static_cast<unsigned char>(r * 255),
    static_cast<unsigned char>(g * 255),
    static_cast<unsigned char>(b * 255),
    static_cast<unsigned char>(a * 255)
  );
}

// AppKit rejects conflicting flags in a collection-behavior group. Keep the
// displaced flags on the NSWindow so another wrapper can reverse the policy.
static const void* kAllSpacesBaselineKey = &kAllSpacesBaselineKey;
static const void* kFullScreenVisibilityBaselineKey = &kFullScreenVisibilityBaselineKey;
static bool SetCollectionFlag(NSWindow* window, bool enabled,
                               NSWindowCollectionBehavior flag,
                               NSWindowCollectionBehavior conflicts, const void* key) {
  if (!window) return false;
  auto behavior = window.collectionBehavior;
  NSNumber* baseline = objc_getAssociatedObject(window, key);
  if (enabled) {
    if (!(behavior & flag)) baseline = @(behavior & conflicts);
    behavior = (behavior & ~conflicts) | flag;
  } else if (behavior & flag) {
    behavior = (behavior & ~flag) | (baseline ? baseline.unsignedLongLongValue : 0);
  }
  @try {
    window.collectionBehavior = behavior;
  } @catch (NSException* exception) {
    NATIVEAPI_LOG_WARN("Window", "Failed to set collectionBehavior: "
                                     << (exception.reason ? [exception.reason UTF8String]
                                                          : "unknown"));
    return false;
  }
  objc_setAssociatedObject(window, key, enabled ? baseline : nil,
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  return ((window.collectionBehavior & flag) != 0) == enabled;
}

void Window::SetVisibleOnAllWorkspaces(bool is_visible_on_all_workspaces) {
  SetCollectionFlag(pimpl_->ns_window_, is_visible_on_all_workspaces,
                    NSWindowCollectionBehaviorCanJoinAllSpaces,
                    NSWindowCollectionBehaviorMoveToActiveSpace, kAllSpacesBaselineKey);
}

bool Window::IsVisibleOnAllWorkspaces() const {
  return [pimpl_->ns_window_ collectionBehavior] & NSWindowCollectionBehaviorCanJoinAllSpaces;
}

void Window::SetVisibleInTaskbar(bool is_visible_in_taskbar) {
  // The Dock lists applications, not windows; the closest per-window list is the
  // application's Window menu.
  [pimpl_->ns_window_ setExcludedFromWindowsMenu:!is_visible_in_taskbar];
}

bool Window::IsVisibleInTaskbar() const {
  return ![pimpl_->ns_window_ isExcludedFromWindowsMenu];
}

bool Window::SetIgnoreMouseEvents(bool is_ignore_mouse_events, bool forward) {
  if (!pimpl_->ns_window_) return false;
  auto* forwarder = NativeApiMouseForwarder(pimpl_->ns_window_, is_ignore_mouse_events && forward);
  [pimpl_->ns_window_ setIgnoresMouseEvents:is_ignore_mouse_events];
  if (is_ignore_mouse_events && forward) [forwarder start];
  else [forwarder stop];
  return true;
}

bool Window::IsIgnoreMouseEvents() const {
  if (!pimpl_->ns_window_) return false;
  return [pimpl_->ns_window_ ignoresMouseEvents];
}

bool Window::IsMouseMoveForwardingEnabled() const {
  auto* forwarder = NativeApiMouseForwarder(pimpl_->ns_window_, false);
  return IsIgnoreMouseEvents() && forwarder && forwarder->timer != nil;
}

bool Window::IsMouseMoveForwardingSupported() { return true; }

void Window::SetFocusable(bool is_focusable) {
  NSWindow* window = pimpl_->ns_window_;
  objc_setAssociatedObject(window, kWindowFocusableKey, @(is_focusable),
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  NativeApiUpdateWindowClass(window, NativeApiWindowIsNonActivating(window));
}

bool Window::IsFocusable() const {
  return [pimpl_->ns_window_ canBecomeKeyWindow];
}

// Ends the mouse gesture of the view that received the mouse-down. The native drag and resize
// loops below take the rest of the gesture, including the mouse-up; a view that never sees it
// keeps its button state down (Flutter then reports the next press as a move, and that whole
// gesture is lost).
static void NativeApiSendMouseUp(NSWindow* window, NSEvent* mouse_up) {
  if (!mouse_up) {
    mouse_up = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp
                                  location:[window mouseLocationOutsideOfEventStream]
                             modifierFlags:0
                                 timestamp:[NSProcessInfo processInfo].systemUptime
                              windowNumber:window.windowNumber
                                   context:nil
                               eventNumber:0
                                clickCount:1
                                  pressure:0];
  }
  [window sendEvent:mouse_up];
}

bool Window::ShowSystemMenu(Point /*position*/) {
  return false;
}

bool Window::IsSystemMenuSupported() {
  return false;
}

bool Window::SetMaximizeButtonBounds(Rectangle) {
  return false;
}

Rectangle Window::GetMaximizeButtonBounds() const {
  return {0, 0, 0, 0};
}

bool Window::IsMaximizeButtonBoundsSupported() {
  return false;
}

bool Window::PerformTitleBarDoubleClick() {
  return NativeApiPerformTitleBarDoubleClick(pimpl_->ns_window_);
}

void Window::StartDragging() {
  NSWindow* window = pimpl_->ns_window_;
  NSEvent* event = window.currentEvent;
  // The current event is the press only when this runs while AppKit handles
  // it. A caller that reacts later — a web view's script, a binding whose
  // calls hop to the main thread — finds some other event there, often not
  // even this window's, and AppKit would then anchor the drag at a wrong
  // point. As long as the button is still down, start from where it is now.
  if (!(event.window == window && (event.type == NSEventTypeLeftMouseDown ||
                                   event.type == NSEventTypeLeftMouseDragged))) {
    if (([NSEvent pressedMouseButtons] & 1) == 0) {
      return;
    }
    NSPoint location = [window convertPointFromScreen:NSEvent.mouseLocation];
    event = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
                               location:location
                          modifierFlags:0
                              timestamp:NSProcessInfo.processInfo.systemUptime
                           windowNumber:window.windowNumber
                                context:nil
                            eventNumber:0
                             clickCount:1
                               pressure:1];
  }
  [window performWindowDragWithEvent:event];
  if (event.type == NSEventTypeLeftMouseDown || event.type == NSEventTypeLeftMouseDragged) {
    NativeApiSendMouseUp(window, nil);
  }
}

void Window::StartResizing(ResizeEdge edge) {
  NSWindow* window = pimpl_->ns_window_;
  if (!window) {
    return;
  }

  const bool moves_left = edge == ResizeEdge::Left || edge == ResizeEdge::TopLeft ||
                          edge == ResizeEdge::BottomLeft;
  const bool moves_right = edge == ResizeEdge::Right || edge == ResizeEdge::TopRight ||
                           edge == ResizeEdge::BottomRight;
  const bool moves_top = edge == ResizeEdge::Top || edge == ResizeEdge::TopLeft ||
                         edge == ResizeEdge::TopRight;
  const bool moves_bottom = edge == ResizeEdge::Bottom || edge == ResizeEdge::BottomLeft ||
                            edge == ResizeEdge::BottomRight;
  // Pure vertical edges derive width from height; everything else derives height from width.
  const bool height_driven = edge == ResizeEdge::Top || edge == ResizeEdge::Bottom;

  // AppKit has no API to hand a resize to the system frame, so track the mouse
  // ourselves until the button is released. Screen coordinates have a bottom-left
  // origin, so a positive dy means the mouse moved up.
  const NSPoint start_mouse = [NSEvent mouseLocation];
  const NSRect start_frame = [window frame];
  const NSSize min_size = [window minSize];
  const NSSize max_size = [window maxSize];
  const double aspect_ratio = NativeApiGetAspectRatio(window);

  const NSEventMask mask = NSEventMaskLeftMouseDragged | NSEventMaskLeftMouseUp;
  while (true) {
    NSEvent* event = [NSApp nextEventMatchingMask:mask
                                        untilDate:[NSDate distantFuture]
                                           inMode:NSEventTrackingRunLoopMode
                                          dequeue:YES];
    if (!event || event.type == NSEventTypeLeftMouseUp) {
      NativeApiSendMouseUp(window, event);
      break;
    }

    const NSPoint mouse = [NSEvent mouseLocation];
    const CGFloat dx = mouse.x - start_mouse.x;
    const CGFloat dy = mouse.y - start_mouse.y;

    CGFloat width = start_frame.size.width;
    CGFloat height = start_frame.size.height;
    if (moves_right) {
      width += dx;
    } else if (moves_left) {
      width -= dx;
    }
    if (moves_top) {
      height += dy;
    } else if (moves_bottom) {
      height -= dy;
    }

    if (aspect_ratio > 0.0) {
      // The ratio applies to the content area; convert through the frame insets.
      NSRect content = [window contentRectForFrameRect:NSMakeRect(0, 0, width, height)];
      if (height_driven) {
        content.size.width = content.size.height * aspect_ratio;
      } else {
        content.size.height = content.size.width / aspect_ratio;
      }
      NSRect frame = [window frameRectForContentRect:content];
      width = frame.size.width;
      height = frame.size.height;
    }

    width = MAX(min_size.width, MIN(max_size.width, width));
    height = MAX(min_size.height, MIN(max_size.height, height));

    NSRect frame = start_frame;
    frame.size = NSMakeSize(width, height);
    // Anchor the edge opposite to the one being dragged.
    if (moves_left) {
      frame.origin.x = NSMaxX(start_frame) - width;
    }
    if (moves_bottom) {
      frame.origin.y = NSMaxY(start_frame) - height;
    }
    [window setFrame:frame display:YES];
  }
}

WindowNumber Window::GetNativeNumber() const {
  return static_cast<WindowNumber>([pimpl_->ns_window_ windowNumber]);
}

WindowId Window::GetId() const {
  return pimpl_->id_;
}

void* Window::GetNativeObjectInternal() const {
  return (__bridge void*)pimpl_->ns_window_;
}

bool Window::SetShape(std::shared_ptr<WindowShape> shape) {
  NSWindow* window = pimpl_->ns_window_;
  NSView* view = window.contentView;
  if (!window || !view) return false;
  static NSString* const maskName = @"nativeapi.windowShape";
  if (!shape) {
    if ([view.layer.mask.name isEqualToString:maskName]) view.layer.mask = nil;
    [window invalidateShadow];
    [NativeApiGetCustomShadow(window) update];
    return true;
  }
  if (shape->GetPointCount() < 3 || GetTitleBarStyle() != TitleBarStyle::Hidden ||
      window.isOpaque || GetBackgroundColor().a != 0 ||
      GetVisualEffect() != VisualEffect::None) return false;
  view.wantsLayer = YES;
  // Do not replace a mask installed by the embedding application.
  if (view.layer.mask && ![view.layer.mask.name isEqualToString:maskName]) return false;
  if (!objc_getAssociatedObject(window, kWindowShapeFrameKey)) {
    objc_setAssociatedObject(window, kWindowShapeFrameKey, @(window.styleMask),
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    NativeApiApplyTitleBarAppearance(window);
    NativeApiUpdateWindowClass(window, NativeApiWindowIsNonActivating(window));
  }
  CGMutablePathRef path = CGPathCreateMutable();
  for (size_t i = 0; i < shape->GetPointCount(); ++i) {
    const auto p = shape->GetPointAt(i);
    const double y = view.isFlipped ? p.y : NSHeight(view.bounds) - p.y;
    if (i == 0) CGPathMoveToPoint(path, nullptr, p.x, y);
    else CGPathAddLineToPoint(path, nullptr, p.x, y);
  }
  CGPathCloseSubpath(path);
  CAShapeLayer* mask = [CAShapeLayer layer];
  mask.name = maskName;
  mask.frame = view.bounds;
  mask.fillRule = kCAFillRuleEvenOdd;
  mask.path = path;
  CGPathRelease(path);
  view.layer.mask = mask;
  [window invalidateShadow];
  [NativeApiGetCustomShadow(window) update];
  return true;
}

bool Window::IsShaped() const {
  return [pimpl_->ns_window_.contentView.layer.mask.name isEqualToString:@"nativeapi.windowShape"];
}

bool Window::IsShapeSupported() { return true; }

bool Window::SetInputShape(std::shared_ptr<WindowShape> shape) { return false; }
bool Window::IsInputShaped() const { return false; }
bool Window::IsInputShapeSupported() { return false; }

// Optional desktop window capabilities.
bool Window::SetMaximizedVertically(bool) { return false; }
bool Window::IsMaximizedVertically() const { return false; }
bool Window::IsVerticalMaximizeSupported() { return false; }
bool Window::Dock(WindowDockSide, double) { return false; }
bool Window::Undock() { return false; }
WindowDockSide Window::GetDockSide() const { return WindowDockSide::None; }
bool Window::IsDockingSupported() { return false; }
bool Window::GrabKeyboard() { return false; }
bool Window::UngrabKeyboard() { return false; }
bool Window::IsKeyboardGrabbed() const { return false; }
bool Window::IsKeyboardGrabSupported() { return false; }

bool Window::AnimateBounds(Rectangle bounds) {
  NSWindow* window = pimpl_->ns_window_;
  if (!window || IsFullScreen() || !std::isfinite(bounds.x) || !std::isfinite(bounds.y) ||
      !std::isfinite(bounds.width) || !std::isfinite(bounds.height) ||
      bounds.width <= 0 || bounds.height <= 0) return false;
  const NSRect frame = NSRectExt::bottomLeft(
      NSMakeRect(bounds.x, bounds.y, bounds.width, bounds.height));
  [[window animator] setFrame:frame display:YES animate:YES];
  return true;
}

bool Window::IsBoundsAnimationSupported() { return true; }

bool Window::SetVisibleOnFullScreen(bool is_visible_on_full_screen) {
  return SetCollectionFlag(pimpl_->ns_window_, is_visible_on_full_screen,
      NSWindowCollectionBehaviorFullScreenAuxiliary,
      NSWindowCollectionBehaviorFullScreenPrimary | NSWindowCollectionBehaviorFullScreenNone,
      kFullScreenVisibilityBaselineKey);
}

bool Window::IsVisibleOnFullScreen() const {
  return pimpl_->ns_window_ &&
         (pimpl_->ns_window_.collectionBehavior & NSWindowCollectionBehaviorFullScreenAuxiliary);
}

bool Window::IsVisibleOnFullScreenSupported() { return true; }

EdgeInsets Window::GetSafeAreaInsets() const {
  NSWindow* window = pimpl_->ns_window_;
  if (!window || pimpl_->closed_ || !IsFullScreen()) {
    return {0.0, 0.0, 0.0, 0.0};
  }
  if (@available(macOS 12.0, *)) {
    NSScreen* screen = window.screen;
    if (screen) {
      const NSEdgeInsets insets = screen.safeAreaInsets;
      return {static_cast<double>(insets.top), static_cast<double>(insets.right),
              static_cast<double>(insets.bottom), static_cast<double>(insets.left)};
    }
  }
  return {0.0, 0.0, 0.0, 0.0};
}

EdgeInsets Window::GetKeyboardInsets() const {
  return {0.0, 0.0, 0.0, 0.0};
}

bool Window::SetEdgeToEdge(bool) { return false; }
bool Window::IsEdgeToEdge() const { return false; }

bool Window::SetSystemBarContentBrightness(Brightness) { return false; }
Brightness Window::GetSystemBarContentBrightness() const { return Brightness::System; }

bool Window::SetKeepScreenOn(bool is_keep_screen_on) {
  NSWindow* window = pimpl_->ns_window_;
  if (!window || pimpl_->closed_) {
    return false;
  }
  if (is_keep_screen_on) {
    EnsureMacKeepScreenOnGuard(window);
  }
  const bool visible = [window isVisible] && ![window isMiniaturized];
  return MacKeepScreenOnRegistry().SetRequested(MacWindowKeepScreenOnKey(window),
                                                is_keep_screen_on, visible);
}

bool Window::IsKeepScreenOn() const {
  NSWindow* window = pimpl_->ns_window_;
  if (!window || pimpl_->closed_) {
    return false;
  }
  return MacKeepScreenOnRegistry().IsRequested(MacWindowKeepScreenOnKey(window));
}

bool Window::SetPreferredOrientation(WindowOrientation) { return false; }
WindowOrientation Window::GetPreferredOrientation() const {
  return WindowOrientation::Unspecified;
}

bool Window::SetScreenLuminance(double) { return false; }
double Window::GetScreenLuminance() const { return -1.0; }

}  // namespace nativeapi

namespace nativeapi {
bool Window::SetTitleBarColors(const Color&, const Color&) { return false; }
bool Window::ResetTitleBarColors() { return false; }
}
