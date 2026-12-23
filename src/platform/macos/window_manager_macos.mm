#include "../../window_close_dispatch.h"
#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>
#include <cmath>
#include <cstring>
#include <iostream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../../window.h"
#include "../../window_manager.h"
#include "../../window_property_dispatch.h"
#include "../../window_registry.h"
#include "coordinate_utils_macos.h"

@class NativeAPIWindowManagerDelegate;

extern const void* kWindowIdKey;

// Set on an NSWindow once it has closed. Handles to it stay valid, but it is
// no longer one of the application's windows, and GetAll() must not register
// it again — the registry would then keep it alive for good.
static const void* kWindowClosedKey = &kWindowClosedKey;

static bool NativeApiWindowIsClosed(NSWindow* window) {
  return objc_getAssociatedObject(window, kWindowClosedKey) != nil;
}
// Attaches a window that became visible to its pending parent (window_macos.mm)
void NativeApiAttachPendingParentWindow(NSWindow* window);

namespace nativeapi {

struct WindowNotificationBinding {
  NSNotificationName name;
  const char* event_type;
};

static const std::vector<WindowNotificationBinding>& WindowNotificationBindings() {
  static const std::vector<WindowNotificationBinding> kBindings = {
      {NSWindowDidBecomeKeyNotification, "focused"},
      {NSWindowDidResignKeyNotification, "blurred"},
      {NSWindowDidMiniaturizeNotification, "minimized"},
      {NSWindowDidDeminiaturizeNotification, "restored"},
      {NSWindowDidResizeNotification, "resized"},
      {NSWindowDidMoveNotification, "moved"},
      {NSWindowDidChangeBackingPropertiesNotification, "scale_factor_changed"},
      {NSWindowDidEnterFullScreenNotification, "entered_full_screen"},
      {NSWindowDidExitFullScreenNotification, "exited_full_screen"},
      {NSWindowDidChangeOcclusionStateNotification, "occlusion"},
      {NSWindowWillCloseNotification, "closing"},
  };
  return kBindings;
}

class WindowManager::Impl {
 public:
  explicit Impl(WindowManager* manager);
  ~Impl();
  void StartEventListening();
  void StopEventListening();
  void OnWindowEvent(NSWindow* window, const std::string& event_type);

 private:
  WindowManager* manager_;
  NativeAPIWindowManagerDelegate* delegate_;

  std::unordered_map<WindowId, bool> maximized_;
  std::unordered_map<WindowId, Point> positions_;
  std::unordered_map<WindowId, double> scale_factors_;
  std::unordered_set<WindowId> shown_;
  std::shared_ptr<WindowManager::WindowWillShowHook> will_show_hook_;
  std::shared_ptr<WindowManager::WindowWillHideHook> will_hide_hook_;

  friend class WindowManager;
};

using WindowEventTrampoline = void (*)(void* impl, NSWindow* window, const char* event_type);
static WindowEventTrampoline g_window_event_trampoline = nullptr;

static WindowId ResolveWindowId(NSWindow* ns_window);
static WindowId LookupExistingWindowId(NSWindow* ns_window);

static WindowId ResolveSwizzledHookWindowId(NSWindow* ns_window) {
  if (NativeApiWindowIsClosed(ns_window)) {
    return IdAllocator::kInvalidId;
  }
  WindowId window_id = LookupExistingWindowId(ns_window);
  if (window_id == IdAllocator::kInvalidId &&
      [[[NSApplication sharedApplication] windows] containsObject:ns_window]) {
    window_id = ResolveWindowId(ns_window);
  }
  return window_id;
}

}  // namespace nativeapi

// MARK: - NSWindow Swizzling

@interface NSWindow (NativeAPISwizzle)
- (void)na_swizzled_makeKeyAndOrderFront:(id)sender;
- (void)na_swizzled_orderOut:(id)sender;
@end

@implementation NSWindow (NativeAPISwizzle)

- (void)na_swizzled_makeKeyAndOrderFront:(id)sender {
  auto& manager = nativeapi::WindowManager::GetInstance();
  if (manager.HasWillShowHook()) {
    const nativeapi::WindowId window_id = nativeapi::ResolveSwizzledHookWindowId(self);
    if (window_id != nativeapi::IdAllocator::kInvalidId) {
      manager.HandleWillShow(window_id);
      return;
    }
  }
  [self na_swizzled_makeKeyAndOrderFront:sender];
}

- (void)na_swizzled_orderOut:(id)sender {
  auto& manager = nativeapi::WindowManager::GetInstance();
  if (manager.HasWillHideHook()) {
    const nativeapi::WindowId window_id = nativeapi::ResolveSwizzledHookWindowId(self);
    if (window_id != nativeapi::IdAllocator::kInvalidId) {
      manager.HandleWillHide(window_id);
      return;
    }
  }
  [self na_swizzled_orderOut:sender];
}

@end

static void NativeAPISwizzleNSWindowMethod(SEL original_sel, SEL swizzled_sel) {
  Class cls = [NSWindow class];
  Method original = class_getInstanceMethod(cls, original_sel);
  Method swizzled = class_getInstanceMethod(cls, swizzled_sel);
  if (original && swizzled) {
    method_exchangeImplementations(original, swizzled);
  }
}

static void NativeAPIInstallNSWindowWillShowSwizzleOnce() {
  static dispatch_once_t once_token;
  dispatch_once(&once_token, ^{
    NativeAPISwizzleNSWindowMethod(@selector(makeKeyAndOrderFront:),
                                   @selector(na_swizzled_makeKeyAndOrderFront:));
  });
}

static void NativeAPIInstallNSWindowWillHideSwizzleOnce() {
  static dispatch_once_t once_token;
  dispatch_once(&once_token, ^{
    NativeAPISwizzleNSWindowMethod(@selector(orderOut:), @selector(na_swizzled_orderOut:));
  });
}

@interface NativeAPIWindowManagerDelegate : NSObject
@property(nonatomic, assign) void* impl;
- (instancetype)initWithImpl:(void*)impl;
- (void)handleWindowNotification:(NSNotification*)notification;
@end

@implementation NativeAPIWindowManagerDelegate

- (instancetype)initWithImpl:(void*)impl {
  if (self = [super init]) {
    _impl = impl;
  }
  return self;
}

- (void)handleWindowNotification:(NSNotification*)notification {
  NSWindow* window = [notification object];
  if (!_impl || !window || !nativeapi::g_window_event_trampoline) {
    return;
  }
  NSNotificationName name = [notification name];
  for (const auto& binding : nativeapi::WindowNotificationBindings()) {
    if ([binding.name isEqualToString:name]) {
      nativeapi::g_window_event_trampoline(_impl, window, binding.event_type);
      return;
    }
  }
}

@end

namespace nativeapi {

static bool IsShadowHelperWindow(NSWindow* ns_window) {
  static Class shadow_class = NSClassFromString(@"NativeApiShadowWindow");
  if (!shadow_class) {
    shadow_class = NSClassFromString(@"NativeApiShadowWindow");
  }
  return shadow_class && [ns_window isKindOfClass:shadow_class];
}

static WindowId LookupExistingWindowId(NSWindow* ns_window) {
  if (ns_window == nil || IsShadowHelperWindow(ns_window)) {
    return IdAllocator::kInvalidId;
  }
  NSNumber* existing_id = objc_getAssociatedObject(ns_window, kWindowIdKey);
  if (existing_id) {
    WindowId window_id = [existing_id unsignedLongLongValue];
    if (WindowRegistry::GetInstance().Get(window_id)) {
      return window_id;
    }
  }
  return IdAllocator::kInvalidId;
}

static std::shared_ptr<Window> GetOrRegisterWindow(NSWindow* ns_window) {
  if (ns_window == nil || IsShadowHelperWindow(ns_window)) {
    return nullptr;
  }
  if (NSNumber* existing_id = objc_getAssociatedObject(ns_window, kWindowIdKey)) {
    if (auto existing = WindowRegistry::GetInstance().Get([existing_id unsignedLongLongValue])) {
      return existing;
    }
  }
  auto window = std::make_shared<Window>((__bridge void*)ns_window);
  const WindowId window_id = window->GetId();
  if (window_id != IdAllocator::kInvalidId && !WindowRegistry::GetInstance().Get(window_id)) {
    WindowRegistry::GetInstance().Add(window_id, window);
  }
  return window;
}

static WindowId ResolveWindowId(NSWindow* ns_window) {
  WindowId existing = LookupExistingWindowId(ns_window);
  if (existing != IdAllocator::kInvalidId) {
    return existing;
  }
  auto window = GetOrRegisterWindow(ns_window);
  return window ? window->GetId() : IdAllocator::kInvalidId;
}

WindowManager::Impl::Impl(WindowManager* manager) : manager_(manager), delegate_(nullptr) {}

WindowManager::Impl::~Impl() { StopEventListening(); }

void WindowManager::Impl::StartEventListening() {
  if (delegate_) {
    return;
  }
  g_window_event_trampoline = [](void* impl, NSWindow* window, const char* event_type) {
    static_cast<Impl*>(impl)->OnWindowEvent(window, event_type);
  };
  delegate_ = [[NativeAPIWindowManagerDelegate alloc] initWithImpl:this];

  NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
  for (const auto& binding : WindowNotificationBindings()) {
    [center addObserver:delegate_
               selector:@selector(handleWindowNotification:)
                   name:binding.name
                 object:nil];
  }

  for (NSWindow* window in [[NSApplication sharedApplication] windows]) {
    const bool closed = NativeApiWindowIsClosed(window);
    const bool visible = [window isVisible];
    if (closed && !visible) {
      continue;
    }
    const WindowId id = ResolveWindowId(window);
    if (id == IdAllocator::kInvalidId) {
      continue;
    }
    if (!closed) {
      maximized_[id] = [window isZoomed] && ![window isMiniaturized] &&
                       !([window styleMask] & NSWindowStyleMaskFullScreen);
      const auto top_left = NSRectExt::topLeft([window frame]);
      positions_[id] = {top_left.x, top_left.y};
      const double scale = [window backingScaleFactor];
      scale_factors_[id] = scale > 0.0 ? scale : 1.0;
    }
    if (visible) {
      shown_.insert(id);
    }
  }
}

void WindowManager::Impl::StopEventListening() {
  if (delegate_) {
    [[NSNotificationCenter defaultCenter] removeObserver:delegate_];
    delegate_ = nil;
  }
}

void WindowManager::Impl::OnWindowEvent(NSWindow* window, const std::string& event_type) {
  if (event_type == "closing") {
    NSNumber* existing_id = objc_getAssociatedObject(window, kWindowIdKey);
    if (existing_id) {
      const WindowId closing_id = [existing_id unsignedLongLongValue];
      maximized_.erase(closing_id);
      positions_.erase(closing_id);
      scale_factors_.erase(closing_id);
      if (shown_.erase(closing_id) > 0) {
        manager_->DispatchWindowEvent(WindowClosedEvent(closing_id));
      }
      WindowRegistry::GetInstance().Remove(closing_id);
    }
    objc_setAssociatedObject(window, kWindowClosedKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return;
  }

  // Fast path for already-registered application windows: avoid allocating and
  // scanning [[NSApplication sharedApplication] windows] on every 60-120 Hz
  // move/resize/focus notification.
  WindowId window_id = IdAllocator::kInvalidId;
  if (!NativeApiWindowIsClosed(window)) {
    window_id = LookupExistingWindowId(window);
  }
  if (window_id == IdAllocator::kInvalidId) {
    if (IsShadowHelperWindow(window) ||
        ![[[NSApplication sharedApplication] windows] containsObject:window]) {
      return;
    }
    if ([window isVisible] && NativeApiWindowIsClosed(window)) {
      objc_setAssociatedObject(window, kWindowClosedKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
      objc_setAssociatedObject(window, kWindowIdKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    window_id = ResolveWindowId(window);
    if (window_id == IdAllocator::kInvalidId) {
      return;
    }
  }

  NativeApiAttachPendingParentWindow(window);

  if ([window isVisible] && shown_.insert(window_id).second) {
    manager_->DispatchWindowEvent(WindowCreatedEvent(window_id));
  }

  if (event_type != "resized" && event_type != "moved") {
    CGPoint top_left = NSRectExt::topLeft([window frame]);
    positions_.try_emplace(window_id, Point{top_left.x, top_left.y});
  }
  if (event_type != "scale_factor_changed") {
    const double scale = [window backingScaleFactor];
    scale_factors_.try_emplace(window_id, scale > 0.0 ? scale : 1.0);
  }

  if (event_type == "focused") {
    manager_->DispatchWindowEvent(WindowFocusedEvent(window_id));
  } else if (event_type == "blurred") {
    manager_->DispatchWindowEvent(WindowBlurredEvent(window_id));
  } else if (event_type == "minimized") {
    manager_->DispatchWindowEvent(WindowMinimizedEvent(window_id));
  } else if (event_type == "restored") {
    manager_->DispatchWindowEvent(WindowRestoredEvent(window_id));
  } else if (event_type == "entered_full_screen") {
    manager_->DispatchWindowEvent(WindowEnteredFullScreenEvent(window_id));
  } else if (event_type == "exited_full_screen") {
    manager_->DispatchWindowEvent(WindowExitedFullScreenEvent(window_id));
  } else if (event_type == "resized") {
    NSRect frame = [window frame];
    manager_->DispatchWindowEvent(WindowResizedEvent(window_id, {frame.size.width, frame.size.height}));

    CGPoint top_left = NSRectExt::topLeft(frame);
    auto position = positions_.find(window_id);
    if (position != positions_.end() &&
        (position->second.x != top_left.x || position->second.y != top_left.y)) {
      manager_->DispatchWindowEvent(WindowMovedEvent(window_id, {top_left.x, top_left.y}));
    }
    positions_[window_id] = {top_left.x, top_left.y};

    const bool maximized = [window isZoomed] && ![window isMiniaturized] &&
                           !([window styleMask] & NSWindowStyleMaskFullScreen);
    auto it = maximized_.find(window_id);
    const bool was_maximized = it != maximized_.end() && it->second;
    if (maximized != was_maximized) {
      maximized_[window_id] = maximized;
      if (maximized) {
        manager_->DispatchWindowEvent(WindowMaximizedEvent(window_id));
      } else {
        manager_->DispatchWindowEvent(WindowRestoredEvent(window_id));
      }
    }
  } else if (event_type == "occlusion") {
    if (auto existing = WindowRegistry::GetInstance().Get(window_id)) {
      detail::WindowPropertyDispatch::RefreshOcclusion(*existing);
    } else {
      Window wrapper((__bridge void*)window);
      detail::WindowPropertyDispatch::RefreshOcclusion(wrapper);
    }
  } else if (event_type == "moved") {
    CGPoint top_left = NSRectExt::topLeft([window frame]);
    const Point new_position = {top_left.x, top_left.y};
    positions_[window_id] = new_position;
    manager_->DispatchWindowEvent(WindowMovedEvent(window_id, new_position));
  } else if (event_type == "scale_factor_changed") {
    const double raw_scale = [window backingScaleFactor];
    const double scale = raw_scale > 0.0 ? raw_scale : 1.0;
    auto it = scale_factors_.find(window_id);
    if (it == scale_factors_.end() || std::abs(it->second - scale) > 1e-6) {
      scale_factors_[window_id] = scale;
      manager_->DispatchWindowEvent(WindowScaleFactorChangedEvent(window_id, scale));
    }
  }
}

WindowManager::WindowManager() : pimpl_(std::make_unique<Impl>(this)) { StartEventListening(); }

WindowManager::~WindowManager() {
  ShutdownEmitter();
  StopEventListening();
}

std::shared_ptr<Window> WindowManager::Get(WindowId id) {
  if (auto window = WindowRegistry::GetInstance().Get(id)) {
    return window;
  }
  GetAll();
  return WindowRegistry::GetInstance().Get(id);
}

std::vector<std::shared_ptr<Window>> WindowManager::GetAll() {
  NSArray<NSWindow*>* ns_windows = [[NSApplication sharedApplication] windows];
  std::vector<std::shared_ptr<Window>> windows;
  windows.reserve([ns_windows count]);
  for (NSWindow* ns_window in ns_windows) {
    if (NativeApiWindowIsClosed(ns_window)) {
      continue;
    }
    if (auto window = GetOrRegisterWindow(ns_window)) {
      windows.push_back(std::move(window));
    }
  }
  return windows;
}

std::shared_ptr<Window> WindowManager::GetCurrent() {
  NSApplication* app = [NSApplication sharedApplication];
  NSWindow* ns_window = [app mainWindow];
  if (ns_window == nil) {
    NSArray* ns_windows = [app windows];
    if ([ns_windows count] > 0) {
      ns_window = [ns_windows objectAtIndex:0];
    }
  }
  return GetOrRegisterWindow(ns_window);
}

std::shared_ptr<Window> WindowManager::GetWindowAtPoint(Point point, WindowId excluded_window_id) {
  if ([NSScreen screens].count == 0) {
    return nullptr;
  }
  NSPoint location = NSPointExt::bottomLeft(CGPointMake(point.x, point.y));
  NSApplication* app = [NSApplication sharedApplication];

  NSInteger below = 0;
  for (NSUInteger guard = 0; guard <= app.windows.count; ++guard) {
    const NSInteger number = [NSWindow windowNumberAtPoint:location
                               belowWindowWithWindowNumber:below];
    if (number <= 0) {
      return nullptr;
    }
    NSWindow* ns_window = [app windowWithWindowNumber:number];
    if (ns_window == nil) {
      return nullptr;
    }
    const WindowId window_id = ResolveWindowId(ns_window);
    const bool skip = window_id == excluded_window_id || !ns_window.isVisible ||
                      ns_window.ignoresMouseEvents || ns_window.alphaValue <= 0.0;
    if (!skip) {
      return Get(window_id);
    }
    below = number;
  }
  return nullptr;
}

void WindowManager::SetWillShowHook(std::optional<WindowWillShowHook> hook) {
  pimpl_->will_show_hook_ =
      hook && *hook ? std::make_shared<WindowWillShowHook>(std::move(*hook)) : nullptr;
  if (pimpl_->will_show_hook_) {
    NativeAPIInstallNSWindowWillShowSwizzleOnce();
  }
}

void WindowManager::SetWillHideHook(std::optional<WindowWillHideHook> hook) {
  pimpl_->will_hide_hook_ =
      hook && *hook ? std::make_shared<WindowWillHideHook>(std::move(*hook)) : nullptr;
  if (pimpl_->will_hide_hook_) {
    NativeAPIInstallNSWindowWillHideSwizzleOnce();
  }
}

bool WindowManager::HasWillShowHook() const { return pimpl_->will_show_hook_ != nullptr; }
bool WindowManager::HasWillHideHook() const { return pimpl_->will_hide_hook_ != nullptr; }

void WindowManager::HandleWillShow(WindowId id) {
  auto hook = pimpl_->will_show_hook_;
  if (hook) (*hook)(id);
}

void WindowManager::HandleWillHide(WindowId id) {
  auto hook = pimpl_->will_hide_hook_;
  if (hook) (*hook)(id);
}

bool WindowManager::CallOriginalShow(WindowId id) {
  auto window = Get(id);
  void* native = window ? window->GetNativeObject() : nullptr;
  if (!native) return false;
  [(__bridge NSWindow*)native na_swizzled_makeKeyAndOrderFront:nil];
  return true;
}

bool WindowManager::CallOriginalHide(WindowId id) {
  auto window = Get(id);
  void* native = window ? window->GetNativeObject() : nullptr;
  if (!native) return false;
  [(__bridge NSWindow*)native na_swizzled_orderOut:nil];
  return true;
}

void WindowManager::StartEventListening() { pimpl_->StartEventListening(); }
void WindowManager::StopEventListening() { pimpl_->StopEventListening(); }

void WindowManager::DispatchWindowEvent(const WindowEvent& event) {
  detail::EmitObservedWindowEvent(event);
  Emit(event);
}

}  // namespace nativeapi
