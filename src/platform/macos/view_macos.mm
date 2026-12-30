#include "../../view.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../../foundation/dispatcher.h"
#include "../../foundation/id_allocator.h"
#include "../../foundation/keyboard.h"
#include "../../window.h"
#include "view_internal_macos.h"

#import <CoreText/CoreText.h>
#import <CoreVideo/CoreVideo.h>
#import <QuartzCore/QuartzCore.h>

// ---------------------------------------------------------------------------
// Objective-C glue
// ---------------------------------------------------------------------------

namespace {

void ApplyNativeCursorRect(NSView* view, NSCursor* cursor, BOOL hitTestVisible) {
  if (cursor != nil && !view.hidden && hitTestVisible) {
    [view addCursorRect:view.bounds cursor:cursor];
  }
}

// Non-zero while a view takes its native control out of the window on the way
// to destruction. Removing a focused field (or a container holding one) ends
// editing, and the blur that follows must not reach listeners: they may run
// while the rest of the tree is going away, as at process exit.
int g_views_being_destroyed = 0;

// The bridge is the delegate only while the view listens (HookControl), so a
// field that nobody listens to reports nothing.
NativeApiViewBridge* ListeningBridge(NSTextField* field) {
  id delegate = field.delegate;
  if (![delegate isKindOfClass:[NativeApiViewBridge class]]) return nil;
  NativeApiViewBridge* bridge = delegate;
  return bridge.impl ? bridge : nil;
}

void ReportFocus(NSTextField* field, bool focused) {
  NativeApiViewBridge* bridge = ListeningBridge(field);
  if (!bridge || g_views_being_destroyed > 0) return;
  if (focused) {
    bridge.impl->Emit(nativeapi::ViewFocusedEvent(bridge.impl->id));
  } else {
    bridge.impl->Emit(nativeapi::ViewBlurredEvent(bridge.impl->id));
  }
}

CATransform3D MakeViewLayerTransform(NSView* view,
                                     double scale_x,
                                     double scale_y,
                                     double rotation_degrees) {
  if (!view || (scale_x == 1.0 && scale_y == 1.0 && rotation_degrees == 0.0)) {
    return CATransform3DIdentity;
  }
  const CGPoint anchor = view.layer ? view.layer.anchorPoint : CGPointZero;
  const CGFloat cx = view.bounds.size.width * (0.5 - anchor.x);
  const CGFloat cy = view.bounds.size.height * (0.5 - anchor.y);
  const CGFloat radians = static_cast<CGFloat>(rotation_degrees * M_PI / 180.0);
  CATransform3D t = CATransform3DMakeTranslation(cx, cy, 0.0);
  t = CATransform3DRotate(t, radians, 0.0, 0.0, 1.0);
  t = CATransform3DScale(t, static_cast<CGFloat>(scale_x),
                         static_cast<CGFloat>(scale_y), 1.0);
  t = CATransform3DTranslate(t, -cx, -cy, 0.0);
  return t;
}

}  // namespace

@implementation NativeApiContainerView

- (instancetype)initWithFrame:(NSRect)frameRect {
  if ((self = [super initWithFrame:frameRect])) {
    _hitTestVisible = YES;
    _transformScaleX = 1.0;
    _transformScaleY = 1.0;
    _transformRotationDegrees = 0.0;
  }
  return self;
}
- (BOOL)isFlipped { return YES; }
- (NSView*)hitTest:(NSPoint)point { return self.hitTestVisible ? [super hitTest:point] : nil; }
- (void)reapplyNativeTransform {
  if (self.transformScaleX == 1.0 && self.transformScaleY == 1.0 &&
      self.transformRotationDegrees == 0.0) {
    if (self.layer) {
      self.layer.transform = CATransform3DIdentity;
    }
    return;
  }
  self.wantsLayer = YES;
  if (self.layer) {
    self.layer.transform = MakeViewLayerTransform(
        self, self.transformScaleX, self.transformScaleY, self.transformRotationDegrees);
  }
}
- (void)viewWillDraw {
  [super viewWillDraw];
  // AppKit can reset the transform when committing the first backing layer.
  if (self.transformScaleX != 1.0 || self.transformScaleY != 1.0 ||
      self.transformRotationDegrees != 0.0) {
    [self reapplyNativeTransform];
  }
}
- (void)layout {
  [super layout];
  if (self.transformScaleX != 1.0 || self.transformScaleY != 1.0 ||
      self.transformRotationDegrees != 0.0) {
    [self reapplyNativeTransform];
  }
}
- (void)viewDidMoveToWindow {
  [super viewDidMoveToWindow];
  if (self.transformScaleX != 1.0 || self.transformScaleY != 1.0 ||
      self.transformRotationDegrees != 0.0) {
    [self reapplyNativeTransform];
  }
}
- (void)resetCursorRects {
  [super resetCursorRects];
  ApplyNativeCursorRect(self, self.nativeCursor, self.hitTestVisible);
}

@end

@implementation NativeApiTextField

- (instancetype)initWithFrame:(NSRect)frameRect {
  if ((self = [super initWithFrame:frameRect])) _hitTestVisible = YES;
  return self;
}
- (NSView*)hitTest:(NSPoint)point { return self.hitTestVisible ? [super hitTest:point] : nil; }
- (BOOL)becomeFirstResponder {
  BOOL became = [super becomeFirstResponder];
  if (became) ReportFocus(self, true);
  return became;
}
- (void)textDidEndEditing:(NSNotification*)notification {
  [super textDidEndEditing:notification];
  ReportFocus(self, false);
}
- (void)resetCursorRects {
  [super resetCursorRects];
  ApplyNativeCursorRect(self, self.nativeCursor, self.hitTestVisible);
}

@end

@implementation NativeApiSecureTextField

- (instancetype)initWithFrame:(NSRect)frameRect {
  if ((self = [super initWithFrame:frameRect])) _hitTestVisible = YES;
  return self;
}
- (NSView*)hitTest:(NSPoint)point { return self.hitTestVisible ? [super hitTest:point] : nil; }
- (BOOL)becomeFirstResponder {
  BOOL became = [super becomeFirstResponder];
  if (became) ReportFocus(self, true);
  return became;
}
- (void)textDidEndEditing:(NSNotification*)notification {
  [super textDidEndEditing:notification];
  ReportFocus(self, false);
}
- (void)resetCursorRects {
  [super resetCursorRects];
  ApplyNativeCursorRect(self, self.nativeCursor, self.hitTestVisible);
}

@end

namespace {

NSCursor* ToNSCursor(nativeapi::ViewCursor cursor) {
  switch (cursor) {
    case nativeapi::ViewCursor::Default:
      return [NSCursor arrowCursor];
    case nativeapi::ViewCursor::Pointer:
      return [NSCursor pointingHandCursor];
    case nativeapi::ViewCursor::Text:
      return [NSCursor IBeamCursor];
    case nativeapi::ViewCursor::Crosshair:
      return [NSCursor crosshairCursor];
    case nativeapi::ViewCursor::Grab:
      return [NSCursor openHandCursor];
    case nativeapi::ViewCursor::Grabbing:
      return [NSCursor closedHandCursor];
    case nativeapi::ViewCursor::ResizeHorizontal:
      return [NSCursor resizeLeftRightCursor];
    case nativeapi::ViewCursor::ResizeVertical:
      return [NSCursor resizeUpDownCursor];
    case nativeapi::ViewCursor::NotAllowed:
      return [NSCursor operationNotAllowedCursor];
    case nativeapi::ViewCursor::Inherit:
    default:
      return nil;
  }
}

void InvalidateWindowCursorRects(NSWindow* window, NSView* view) {
  if (!window) {
    return;
  }
  if (view && view.window == window) {
    [window invalidateCursorRectsForView:view];
  }
  if (window.contentView && window.contentView != view) {
    [window invalidateCursorRectsForView:window.contentView];
  }
}

void MacTrackHoverState(nativeapi::ViewInternal::Impl* impl, bool inside);

}  // namespace

@implementation NativeApiCursorTracker

- (void)cursorUpdate:(NSEvent*)event {
  (void)event;
  if (!self.impl || !self.impl->platform || !self.impl->platform->view) {
    return;
  }
  NSView* view = self.impl->platform->view;
  if (view.hidden || !view.window) {
    return;
  }
  NSCursor* cursor = ToNSCursor(self.impl->EffectiveCursor());
  if (cursor) {
    [cursor set];
  } else {
    [[NSCursor arrowCursor] set];
  }
}

@end

@implementation NativeApiViewBridge

- (void)buttonClicked:(id)sender {
  if (self.impl) {
    self.impl->Emit(nativeapi::ButtonClickedEvent(self.impl->id));
  }
}

- (void)controlTextDidChange:(NSNotification*)notification {
  if (!self.impl) {
    return;
  }
  NSTextField* field = notification.object;
  self.impl->Emit(nativeapi::TextFieldChangedEvent(
      self.impl->id, std::string([field.stringValue UTF8String] ?: "")));
}

- (BOOL)control:(NSControl*)control
               textView:(NSTextView*)textView
    doCommandBySelector:(SEL)commandSelector {
  if (commandSelector != @selector(insertNewline:)) {
    return NO;
  }
  if (self.multiline) {
    [textView insertNewlineIgnoringFieldEditor:nil];
    return YES;
  }
  if (self.impl) {
    self.impl->Emit(nativeapi::TextFieldSubmittedEvent(self.impl->id));
  }
  return NO;
}

static int TrackingModifiersFromNSEvent(NSEventModifierFlags flags) {
  uint32_t mods = 0;
  if (flags & NSEventModifierFlagShift) mods |= static_cast<uint32_t>(nativeapi::ModifierKey::Shift);
  if (flags & NSEventModifierFlagControl) mods |= static_cast<uint32_t>(nativeapi::ModifierKey::Ctrl);
  if (flags & NSEventModifierFlagOption) mods |= static_cast<uint32_t>(nativeapi::ModifierKey::Alt);
  if (flags & NSEventModifierFlagCommand) mods |= static_cast<uint32_t>(nativeapi::ModifierKey::Meta);
  if (flags & NSEventModifierFlagFunction) mods |= static_cast<uint32_t>(nativeapi::ModifierKey::Fn);
  if (flags & NSEventModifierFlagCapsLock) mods |= static_cast<uint32_t>(nativeapi::ModifierKey::CapsLock);
  return static_cast<int>(mods);
}

static void TrackingEventToRoot(NSWindow* win,
                                NSView* target,
                                NSEvent* event,
                                double* root_x,
                                double* root_y) {
  NSView* root_view = win.contentView ?: target;
  const NSPoint loc_in_window =
      (event && (event.window == win || event.windowNumber == win.windowNumber))
          ? event.locationInWindow
          : [win convertPointFromScreen:[NSEvent mouseLocation]];
  const NSPoint pt_root = [root_view convertPoint:loc_in_window fromView:nil];
  *root_x = static_cast<double>(pt_root.x);
  double y = static_cast<double>(pt_root.y);
  if (!root_view.isFlipped) {
    y = static_cast<double>(root_view.bounds.size.height) - y;
  }
  *root_y = y;
}

- (void)emitTracking:(NSEvent*)event
                kind:(nativeapi::ViewPointerEventKind)kind
              window:(NSWindow*)win
              target:(NSView*)target {
  double root_x = 0.0, root_y = 0.0;
  if (win) TrackingEventToRoot(win, target, event, &root_x, &root_y);
  const int mods = TrackingModifiersFromNSEvent(event ? event.modifierFlags : NSEvent.modifierFlags);
  auto keep_alive = self.impl->owner->weak_from_this().lock();
  if (kind == nativeapi::ViewPointerEventKind::Move && !self.impl->platform->pointer_inside) {
    self.impl->platform->pointer_inside = true;
    MacTrackHoverState(self.impl, true);
    self.impl->Emit(nativeapi::ViewPointerEvent(
        self.impl->id, nativeapi::ViewPointerEventKind::Enter, root_x, root_y, mods, 0));
  }
  self.impl->Emit(nativeapi::ViewPointerEvent(self.impl->id, kind, root_x, root_y, mods, 0));
}

- (void)mouseEntered:(NSEvent*)event {
  if (!self.impl || !self.impl->platform || !self.impl->platform->view) return;
  NSView* target = self.impl->platform->view;
  NSWindow* win = target.window;
  if (!win || !self.impl->hit_test_visible || target.isHiddenOrHasHiddenAncestor ||
      self.impl->platform->pointer_inside) {
    return;
  }
  self.impl->platform->pointer_inside = true;
  MacTrackHoverState(self.impl, true);
  [self emitTracking:event kind:nativeapi::ViewPointerEventKind::Enter window:win target:target];
}

- (void)mouseExited:(NSEvent*)event {
  if (!self.impl || !self.impl->platform || !self.impl->platform->view ||
      !self.impl->platform->pointer_inside) {
    return;
  }
  NSView* target = self.impl->platform->view;
  self.impl->platform->pointer_inside = false;
  MacTrackHoverState(self.impl, false);
  [self emitTracking:event
                kind:nativeapi::ViewPointerEventKind::Leave
              window:target.window
              target:target];
}

- (void)mouseMoved:(NSEvent*)event {
  if (!self.impl || !self.impl->platform || !self.impl->platform->view) return;
  NSView* target = self.impl->platform->view;
  NSWindow* win = target.window;
  if (!win || !self.impl->hit_test_visible || target.isHiddenOrHasHiddenAncestor) return;
  if (event && event.timestamp == self.impl->platform->last_move_timestamp) return;
  if (event) self.impl->platform->last_move_timestamp = event.timestamp;
  [self emitTracking:event kind:nativeapi::ViewPointerEventKind::Move window:win target:target];
}

@end

namespace nativeapi {

namespace detail {
void InvalidateViewTextMetricsCache();
}  // namespace detail
struct MacFrameFenceState {
  std::weak_ptr<View> root_view;
  uint64_t fence_token = 0;
  CVDisplayLinkRef display_link = nullptr;
  std::atomic<bool> active{false};
  std::atomic<bool> fired{false};
  std::atomic<uint64_t> commit_host_time{0};
  std::atomic<int> post_commit_ticks{0};
#if __has_feature(objc_arc)
  NSObject* __strong close_observer = nil;
  NSObject* __strong will_mini_observer = nil;
  NSObject* __strong did_mini_observer = nil;
  NSObject* __strong occlusion_observer = nil;
  NSObject* __strong hide_observer = nil;
#else
  NSObject* close_observer = nil;
  NSObject* will_mini_observer = nil;
  NSObject* did_mini_observer = nil;
  NSObject* occlusion_observer = nil;
  NSObject* hide_observer = nil;
#endif

  void RemoveObserver(
#if __has_feature(objc_arc)
      NSObject* __strong& observer
#else
      NSObject*& observer
#endif
  ) {
    if (!observer) {
      return;
    }
    [[NSNotificationCenter defaultCenter] removeObserver:observer];
#if !__has_feature(objc_arc)
    [observer release];
#endif
    observer = nil;
  }

  void StopAndCleanup() {
    active.store(false, std::memory_order_release);
    if (display_link) {
      // CVDisplayLinkStop blocks until any in-flight callback returns, so
      // releasing this state afterwards cannot race with MacDisplayLinkCallback.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      CVDisplayLinkStop(display_link);
      CVDisplayLinkRelease(display_link);
#pragma clang diagnostic pop
      display_link = nullptr;
    }
    RemoveObserver(close_observer);
    RemoveObserver(will_mini_observer);
    RemoveObserver(did_mini_observer);
    RemoveObserver(occlusion_observer);
    RemoveObserver(hide_observer);
  }

  ~MacFrameFenceState() { StopAndCleanup(); }
};

namespace {

CGDirectDisplayID ResolveMacDisplayForWindow(NSWindow* win) {
  NSScreen* screen = win ? (win.screen ?: [NSScreen mainScreen]) : [NSScreen mainScreen];
  if (screen) {
    NSNumber* screen_num = screen.deviceDescription[@"NSScreenNumber"];
    if (screen_num) {
      const CGDirectDisplayID id = static_cast<CGDirectDisplayID>([screen_num unsignedIntValue]);
      if (id != kCGNullDirectDisplay) {
        return id;
      }
    }
  }
  return CGMainDisplayID();
}

bool HasActiveMacDisplaySync(NSWindow* win) {
  const CGDirectDisplayID display_id = ResolveMacDisplayForWindow(win);
  if (display_id == kCGNullDirectDisplay) {
    return false;
  }
  return CGDisplayIsActive(display_id) && !CGDisplayIsAsleep(display_id);
}

CVReturn MacDisplayLinkCallback(CVDisplayLinkRef,
                                const CVTimeStamp* in_now,
                                const CVTimeStamp*,
                                CVOptionFlags,
                                CVOptionFlags*,
                                void* context) {
  auto* state = static_cast<MacFrameFenceState*>(context);
  if (!state || !state->active.load(std::memory_order_acquire)) {
    return kCVReturnSuccess;
  }
  const uint64_t commit_time = state->commit_host_time.load(std::memory_order_acquire);
  if (in_now && (in_now->flags & kCVTimeStampHostTimeValid) != 0 && in_now->hostTime < commit_time) {
    return kCVReturnSuccess;
  }
  // Tick 1 after CATransaction flush is the vsync where WindowServer latches
  // the committed layer tree; Tick 2 confirms that frame has been composited
  // and presented to the display surface for capture.
  const int ticks = state->post_commit_ticks.fetch_add(1, std::memory_order_acq_rel) + 1;
  if (ticks >= 2 && !state->fired.exchange(true, std::memory_order_acq_rel)) {
    std::weak_ptr<View> weak_root = state->root_view;
    const uint64_t token = state->fence_token;
    RunOnMainThread([weak_root, token]() {
      if (auto root = weak_root.lock()) {
        ViewInternal::Of(*root).CompleteNativeFrameFence(
            token, ViewFrameStage::Capturable, ViewFrameNotificationStatus::Completed);
      }
    });
  }
  return kCVReturnSuccess;
}

// Plain helper function (never a [&] C++ lambda) so the Objective-C block
// captures weak_root and weak_state by value instead of capturing a dangling
// pointer to a stack-allocated lambda closure.
NSObject* InstallFrameFenceObserver(NSNotificationCenter* center,
                                    NSWindow* win,
                                    const std::shared_ptr<MacFrameFenceState>& state,
                                    NSNotificationName name,
                                    ViewFrameNotificationStatus abort_status,
                                    bool check_visibility) {
  std::weak_ptr<View> weak_root = state->root_view;
  std::weak_ptr<MacFrameFenceState> weak_state = state;
  NSObject* obs = [center addObserverForName:name
                                      object:win
                                       queue:[NSOperationQueue mainQueue]
                                  usingBlock:^(NSNotification* note) {
                                    auto fence = weak_state.lock();
                                    if (!fence || !fence->active.load(std::memory_order_acquire)) {
                                      return;
                                    }
                                    auto root = weak_root.lock();
                                    if (!root) {
                                      return;
                                    }
                                    if (check_visibility) {
                                      NSWindow* target_win = (NSWindow*)note.object;
                                      if (target_win && [target_win isMiniaturized]) {
                                        ViewInternal::Of(*root).AbortNativeFrameFence(
                                            ViewFrameNotificationStatus::WindowMinimized);
                                        return;
                                      }
                                      if (target_win && [target_win isVisible]) {
                                        return;
                                      }
                                    }
                                    ViewInternal::Of(*root).AbortNativeFrameFence(abort_status);
                                  }];
#if !__has_feature(objc_arc)
  [obs retain];
#endif
  return obs;
}

}  // namespace

// Shared layout batching; this backend schedules painting itself (or is a stub).
bool View::Impl::RequestNativeUpdate() { return PostUpdate(); }

void View::Impl::BeginNativeUpdates() {}
void View::Impl::EndNativeUpdates(bool) {}

ViewFrameStage View::Impl::GetGuaranteedNativeFrameStage() const {
  NSView* view = platform ? platform->view : nil;
  NSWindow* win = view ? view.window : nil;
  return HasActiveMacDisplaySync(win) ? ViewFrameStage::Capturable : ViewFrameStage::Painted;
}

ViewFrameNotificationStatus View::Impl::QueryNativeFrameWindowState() const {
  NSView* view = platform ? platform->view : nil;
  if (!view) {
    return ViewFrameNotificationStatus::ViewDetached;
  }
  if (auto owning_window = window.lock()) {
    if (!owning_window->GetNativeObject()) {
      return ViewFrameNotificationStatus::WindowClosed;
    }
  }
  NSWindow* win = view.window;
  if (!win) {
    return ViewFrameNotificationStatus::WindowClosed;
  }
  if ([win isMiniaturized]) {
    return ViewFrameNotificationStatus::WindowMinimized;
  }
  if (![win isVisible]) {
    return ViewFrameNotificationStatus::WindowHidden;
  }
  return ViewFrameNotificationStatus::Completed;
}

void View::Impl::CancelNativeFrameFence() {
  if (platform && platform->frame_fence) {
    platform->frame_fence->StopAndCleanup();
    platform->frame_fence.reset();
  }
}

void View::Impl::BeginNativeFrameFence(uint64_t fence_token, ViewFrameStage requested_stage) {
  CancelNativeFrameFence();
  const ViewFrameNotificationStatus initial_state = QueryNativeFrameWindowState();
  if (initial_state != ViewFrameNotificationStatus::Completed) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::None, initial_state);
    return;
  }
  NSView* view = platform->view;
  NSWindow* win = view.window;

  // Step 1: Commit AppKit layout on the main thread.
  [win layoutIfNeeded];
  if (requested_stage == ViewFrameStage::LayoutCommitted) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::LayoutCommitted,
                             ViewFrameNotificationStatus::Completed);
    return;
  }

  // Step 2: Execute AppKit draw passes and flush Core Animation to WindowServer.
  [win displayIfNeeded];
  [CATransaction flush];

  const ViewFrameNotificationStatus post_draw_state = QueryNativeFrameWindowState();
  if (post_draw_state != ViewFrameNotificationStatus::Completed) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::None, post_draw_state);
    return;
  }

  if (requested_stage == ViewFrameStage::Painted) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::Painted,
                             ViewFrameNotificationStatus::Completed);
    return;
  }

  // Step 3: Wait for real post-commit CoreVideo display sync so WindowServer
  // finishes compositing the flushed transaction before capture.
  const CGDirectDisplayID display_id = ResolveMacDisplayForWindow(win);
  if (display_id == kCGNullDirectDisplay || !CGDisplayIsActive(display_id) ||
      CGDisplayIsAsleep(display_id)) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::Painted,
                             ViewFrameNotificationStatus::Unavailable);
    return;
  }

  CVDisplayLinkRef link = nullptr;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  const CVReturn create_ret = CVDisplayLinkCreateWithCGDisplay(display_id, &link);
#pragma clang diagnostic pop
  if (create_ret != kCVReturnSuccess || !link) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::Painted,
                             ViewFrameNotificationStatus::Unavailable);
    return;
  }

  auto state = std::make_shared<MacFrameFenceState>();
  state->root_view = owner->weak_from_this();
  state->fence_token = fence_token;
  state->display_link = link;
  state->commit_host_time.store(CVGetCurrentHostTime(), std::memory_order_release);
  state->active.store(true, std::memory_order_release);

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  const CVReturn cb_ret = CVDisplayLinkSetOutputCallback(link, &MacDisplayLinkCallback, state.get());
  const CVReturn start_ret = (cb_ret == kCVReturnSuccess) ? CVDisplayLinkStart(link) : cb_ret;
#pragma clang diagnostic pop
  if (start_ret != kCVReturnSuccess) {
    state->StopAndCleanup();
    CompleteNativeFrameFence(fence_token, ViewFrameStage::Painted,
                             ViewFrameNotificationStatus::Unavailable);
    return;
  }

  NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
  state->close_observer = InstallFrameFenceObserver(
      center, win, state, NSWindowWillCloseNotification,
      ViewFrameNotificationStatus::WindowClosed, false);
  state->will_mini_observer = InstallFrameFenceObserver(
      center, win, state, NSWindowWillMiniaturizeNotification,
      ViewFrameNotificationStatus::WindowMinimized, false);
  state->did_mini_observer = InstallFrameFenceObserver(
      center, win, state, NSWindowDidMiniaturizeNotification,
      ViewFrameNotificationStatus::WindowMinimized, false);
  state->hide_observer = InstallFrameFenceObserver(
      center, win, state, @"NativeApiWindowDidHideNotification",
      ViewFrameNotificationStatus::WindowHidden, false);
  state->occlusion_observer = InstallFrameFenceObserver(
      center, win, state, NSWindowDidChangeOcclusionStateNotification,
      ViewFrameNotificationStatus::WindowHidden, true);

  platform->frame_fence = std::move(state);
}

namespace {

CFTypeRef RetainObjC(id obj) {
  if (!obj) return nullptr;
#if __has_feature(objc_arc)
  return (__bridge_retained CFTypeRef)obj;
#else
  return CFRetain((__bridge CFTypeRef)obj);
#endif
}

struct MacFontKey {
  std::string family;
  int64_t size_milli = 0;
  int weight = 400;
  bool italic = false;

  bool operator==(const MacFontKey& o) const {
    return size_milli == o.size_milli && weight == o.weight && italic == o.italic &&
           family == o.family;
  }
};

struct MacFontKeyHash {
  size_t operator()(const MacFontKey& k) const noexcept {
    size_t h = std::hash<std::string>{}(k.family);
    auto mix = [&h](size_t v) {
      h ^= v + static_cast<size_t>(0x9e3779b97f4a7c15ULL) + (h << 6) + (h >> 2);
    };
    mix(std::hash<int64_t>{}(k.size_milli));
    mix(static_cast<size_t>(k.weight));
    mix(static_cast<size_t>(k.italic ? 1 : 0));
    return h;
  }
};

struct MacTextKitCache {
  static constexpr size_t kMaxFonts = 128;
  CFTypeRef storage = nullptr;
  CFTypeRef layout_manager = nullptr;
  CFTypeRef container = nullptr;
  CFTypeRef paragraph = nullptr;
  CFTypeRef attrs = nullptr;
  std::unordered_map<MacFontKey, CFTypeRef, MacFontKeyHash> fonts;

  ~MacTextKitCache() {
    for (auto& [k, f] : fonts) {
      if (f) CFRelease(f);
    }
    fonts.clear();
    if (attrs) CFRelease(attrs);
    if (paragraph) CFRelease(paragraph);
    if (container) CFRelease(container);
    if (layout_manager) CFRelease(layout_manager);
    if (storage) CFRelease(storage);
  }

  void EnsureTextKit() {
    if (storage) {
      return;
    }
    NSTextStorage* st = [[NSTextStorage alloc] init];
    NSLayoutManager* lm = [[NSLayoutManager alloc] init];
    NSTextContainer* tc =
        [[NSTextContainer alloc] initWithContainerSize:NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX)];
    tc.lineFragmentPadding = 0.0;
    [lm addTextContainer:tc];
    [st addLayoutManager:lm];
    NSMutableParagraphStyle* ps = [[NSMutableParagraphStyle alloc] init];
    NSMutableDictionary* d = [[NSMutableDictionary alloc] initWithCapacity:4];
#if !__has_feature(objc_arc)
    [st autorelease];
    [lm autorelease];
    [tc autorelease];
    [ps autorelease];
    [d autorelease];
#endif
    storage = RetainObjC(st);
    layout_manager = RetainObjC(lm);
    container = RetainObjC(tc);
    paragraph = RetainObjC(ps);
    attrs = RetainObjC(d);
  }
};

MacTextKitCache& ThreadMacTextKitCache() {
  thread_local MacTextKitCache cache;
  return cache;
}

NSFontWeight MeasureNSFontWeight(int weight) {
  if (weight <= 150) return NSFontWeightUltraLight;
  if (weight <= 250) return NSFontWeightThin;
  if (weight <= 350) return NSFontWeightLight;
  if (weight <= 450) return NSFontWeightRegular;
  if (weight <= 550) return NSFontWeightMedium;
  if (weight <= 650) return NSFontWeightSemibold;
  if (weight <= 750) return NSFontWeightBold;
  if (weight <= 850) return NSFontWeightHeavy;
  return NSFontWeightBlack;
}

NSFont* ResolveMeasureFont(const TextMeasureOptions& options) {
  const CGFloat size = options.font_size > 0.0 ? static_cast<CGFloat>(options.font_size)
                                               : [NSFont systemFontSize];
  auto& cache = ThreadMacTextKitCache();
  MacFontKey key{options.font_family, static_cast<int64_t>(std::llround(size * 1000.0)),
                 options.font_weight, options.italic};
  if (auto it = cache.fonts.find(key); it != cache.fonts.end()) {
    return (__bridge NSFont*)it->second;
  }

  const NSFontWeight ns_weight = MeasureNSFontWeight(options.font_weight);
  NSFont* font = nil;

  if (options.font_family.empty() || options.font_family == "system-ui" ||
      options.font_family == "sans-serif") {
    font = [NSFont systemFontOfSize:size weight:ns_weight];
  } else if (options.font_family == "monospace" || options.font_family == "ui-monospace") {
    font = [NSFont monospacedSystemFontOfSize:size weight:ns_weight];
  } else if (options.font_family == "serif" || options.font_family == "ui-serif") {
    if (@available(macOS 10.15, *)) {
      NSFont* base = [NSFont systemFontOfSize:size weight:ns_weight];
      NSFontDescriptor* serif_desc =
          [base.fontDescriptor fontDescriptorWithDesign:NSFontDescriptorSystemDesignSerif];
      if (serif_desc) {
        font = [NSFont fontWithDescriptor:serif_desc size:size];
      }
    }
    if (!font) {
      NSFontDescriptor* desc = [NSFontDescriptor fontDescriptorWithFontAttributes:@{
        NSFontFamilyAttribute : @"Georgia",
        NSFontTraitsAttribute : @{NSFontWeightTrait : @(ns_weight)},
      }];
      font = [NSFont fontWithDescriptor:desc size:size];
    }
  } else {
    NSString* family_name = [NSString stringWithUTF8String:options.font_family.c_str()];
    if (family_name) {
      NSFontDescriptor* desc = [NSFontDescriptor fontDescriptorWithFontAttributes:@{
        NSFontFamilyAttribute : family_name,
        NSFontTraitsAttribute : @{NSFontWeightTrait : @(ns_weight)},
      }];
      font = [NSFont fontWithDescriptor:desc size:size];
    }
  }

  if (!font) {
    font = [NSFont systemFontOfSize:size weight:ns_weight];
  }

  if (options.italic && font) {
    NSFont* italic_font =
        [[NSFontManager sharedFontManager] convertFont:font toHaveTrait:NSItalicFontMask];
    if (italic_font &&
        (italic_font.fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic) != 0) {
      font = italic_font;
    } else {
      NSFontDescriptor* italic_desc = [font.fontDescriptor
          fontDescriptorWithSymbolicTraits:(font.fontDescriptor.symbolicTraits |
                                            NSFontDescriptorTraitItalic)];
      NSFont* desc_font = italic_desc ? [NSFont fontWithDescriptor:italic_desc size:size] : nil;
      if (desc_font) {
        font = desc_font;
      }
    }
  }

  if (font) {
    if (cache.fonts.size() >= MacTextKitCache::kMaxFonts) {
      for (auto& [k, f] : cache.fonts) {
        if (f) CFRelease(f);
      }
      cache.fonts.clear();
    }
    cache.fonts.emplace(std::move(key), RetainObjC(font));
  }
  return font;
}

}  // namespace

Size View::Impl::MeasureNativeText(const std::string& text, const TextMeasureOptions& options) {
  @autoreleasepool {
    NSString* ns_text = [NSString stringWithUTF8String:text.c_str()];
    if (!ns_text) {
      return MeasureTextFallback(text, options);
    }
    if (ns_text.length == 0) {
      return Size{0.0, 0.0};
    }

    auto& cache = ThreadMacTextKitCache();
    cache.EnsureTextKit();
    NSTextStorage* storage = (__bridge NSTextStorage*)cache.storage;
    NSLayoutManager* layout_manager = (__bridge NSLayoutManager*)cache.layout_manager;
    NSTextContainer* container = (__bridge NSTextContainer*)cache.container;
    NSMutableParagraphStyle* paragraph = (__bridge NSMutableParagraphStyle*)cache.paragraph;
    NSMutableDictionary* attrs = (__bridge NSMutableDictionary*)cache.attrs;

    NSFont* font = ResolveMeasureFont(options);
    const NSLineBreakMode break_mode =
        options.max_width > 0.0 ? NSLineBreakByWordWrapping : NSLineBreakByClipping;
    paragraph.lineBreakMode = break_mode;
    paragraph.lineSpacing = static_cast<CGFloat>(options.line_spacing);

    [attrs removeAllObjects];
    if (font) {
      attrs[NSFontAttributeName] = font;
    }
    attrs[NSParagraphStyleAttributeName] = paragraph;
    if (options.tracking != 0.0) {
      attrs[NSKernAttributeName] = @(options.tracking);
    }
    if (options.italic && font &&
        (font.fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic) == 0) {
      attrs[NSObliquenessAttributeName] = @(0.2);
    }

    const CGFloat container_width =
        options.max_width > 0.0 ? static_cast<CGFloat>(options.max_width) : CGFLOAT_MAX;
    container.containerSize = NSMakeSize(container_width, CGFLOAT_MAX);
    container.maximumNumberOfLines =
        options.line_limit > 0 ? static_cast<NSUInteger>(options.line_limit) : 0;
    container.lineBreakMode = break_mode;

    [storage beginEditing];
    [storage replaceCharactersInRange:NSMakeRange(0, storage.length) withString:ns_text];
    [storage setAttributes:attrs range:NSMakeRange(0, storage.length)];
    [storage endEditing];
    [layout_manager ensureLayoutForTextContainer:container];

    const NSRect used = [layout_manager usedRectForTextContainer:container];
    return Size{std::max(0.0, static_cast<double>(used.size.width)),
                std::max(0.0, static_cast<double>(used.size.height))};
  }
}

namespace {

bool IsGenericFontFamilyName(const std::string& family) {
  return family.empty() || family == "system-ui" || family == "sans-serif" ||
         family == "monospace" || family == "ui-monospace" || family == "serif" ||
         family == "ui-serif";
}

bool MacFontFamilyExists(NSString* family_name) {
  if (!family_name || family_name.length == 0) {
    return false;
  }
  NSDictionary* attrs = @{
    (__bridge NSString*)kCTFontFamilyNameAttribute : family_name,
  };
  CTFontDescriptorRef query =
      CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)attrs);
  if (!query) {
    return false;
  }
  const void* keys[] = {kCTFontFamilyNameAttribute};
  CFSetRef mandatory = CFSetCreate(kCFAllocatorDefault, keys, 1, &kCFTypeSetCallBacks);
  CTFontDescriptorRef match = CTFontDescriptorCreateMatchingFontDescriptor(query, mandatory);
  if (mandatory) {
    CFRelease(mandatory);
  }
  CFRelease(query);
  if (match) {
    CFRelease(match);
    return true;
  }
  return false;
}

}  // namespace

FontMetrics View::Impl::MeasureNativeFontMetrics(const FontMetricsOptions& options) {
  @autoreleasepool {
    FontMetrics metrics{};
    const bool is_generic = IsGenericFontFamilyName(options.font_family);
    bool is_fallback = false;

    if (!is_generic) {
      NSString* requested = [NSString stringWithUTF8String:options.font_family.c_str()];
      if (!MacFontFamilyExists(requested)) {
        is_fallback = true;
      }
    }

    TextMeasureOptions measure_opts;
    measure_opts.font_family = is_fallback ? "" : options.font_family;
    measure_opts.font_size = options.font_size;
    measure_opts.font_weight = options.font_weight;
    measure_opts.italic = options.italic;

    NSFont* font = ResolveMeasureFont(measure_opts);
    if (!font) {
      return metrics;
    }

    CTFontRef ct_font = (__bridge CTFontRef)font;
    metrics.valid = true;
    metrics.is_fallback = is_fallback;
    metrics.font_size = std::max(0.0, static_cast<double>(CTFontGetSize(ct_font)));
    metrics.ascent = std::max(0.0, static_cast<double>(CTFontGetAscent(ct_font)));
    metrics.descent = std::max(0.0, static_cast<double>(CTFontGetDescent(ct_font)));
    metrics.leading = std::max(0.0, static_cast<double>(CTFontGetLeading(ct_font)));
    metrics.line_height = metrics.ascent + metrics.descent + metrics.leading;
    metrics.cap_height = std::max(0.0, static_cast<double>(CTFontGetCapHeight(ct_font)));
    metrics.x_height = std::max(0.0, static_cast<double>(CTFontGetXHeight(ct_font)));

    CFStringRef cf_family = CTFontCopyFamilyName(ct_font);
    if (cf_family) {
      NSString* ns_family = (__bridge NSString*)cf_family;
      if (const char* utf8 = [ns_family UTF8String]) {
        metrics.resolved_family = utf8;
      }
      CFRelease(cf_family);
    } else if (font.familyName) {
      if (const char* utf8 = [font.familyName UTF8String]) {
        metrics.resolved_family = utf8;
      }
    }

    return metrics;
  }
}

namespace {

struct MacControlMeasureCache {
  CFTypeRef push_button = nullptr;
  CFTypeRef checkbox = nullptr;
  CFTypeRef picker = nullptr;

  void Clear() {
    if (push_button) {
      CFRelease(push_button);
      push_button = nullptr;
    }
    if (checkbox) {
      CFRelease(checkbox);
      checkbox = nullptr;
    }
    if (picker) {
      CFRelease(picker);
      picker = nullptr;
    }
  }

  ~MacControlMeasureCache() { Clear(); }
};

MacControlMeasureCache& ThreadMacControlMeasureCache() {
  thread_local MacControlMeasureCache cache;
  return cache;
}

NSFont* ResolveControlMeasureFont(NSControl* control, const ControlMeasureOptions& options) {
  const CGFloat default_size = [NSFont systemFontSizeForControlSize:control.controlSize];
  const CGFloat size =
      options.font_size > 0.0 ? static_cast<CGFloat>(options.font_size) : default_size;
  const bool default_family = options.font_family.empty() || options.font_family == "system-ui" ||
                              options.font_family == "sans-serif";
  if (default_family && options.font_weight <= 0 && !options.italic) {
    return [NSFont systemFontOfSize:size];
  }
  TextMeasureOptions text_opts{};
  text_opts.font_family = options.font_family;
  text_opts.font_size = static_cast<double>(size);
  text_opts.font_weight = options.font_weight > 0 ? options.font_weight : 400;
  text_opts.italic = options.italic;
  return ResolveMeasureFont(text_opts) ?: [NSFont systemFontOfSize:size];
}

}  // namespace

ControlMeasureResult View::Impl::MeasureNativeControl(const ControlMeasureOptions& options,
                                                      const std::vector<std::string>& items,
                                                      const std::shared_ptr<Window>& window) {
  @autoreleasepool {
    ControlMeasureResult result{};
    result.backend = ViewBackend::Native;

    NSWindow* ns_window = nil;
    if (window) {
      void* native_win = window->GetNativeObject();
      if (native_win) {
        NSObject* obj = (__bridge NSObject*)native_win;
        if ([obj isKindOfClass:[NSWindow class]]) {
          ns_window = (NSWindow*)obj;
        }
      }
    }

    NSAppearance* appearance =
        ns_window ? (ns_window.effectiveAppearance ?: [NSApp effectiveAppearance])
                  : [NSApp effectiveAppearance];
    CGFloat backing_scale = 0.0;
    if (ns_window) {
      backing_scale = ns_window.backingScaleFactor;
    }
    if (backing_scale <= 0.0) {
      NSScreen* screen = [NSScreen mainScreen] ?: [NSScreen screens].firstObject;
      backing_scale = screen ? screen.backingScaleFactor : 1.0;
    }
    result.scale_factor = backing_scale > 0.0 ? static_cast<double>(backing_scale) : 1.0;

    auto& cache = ThreadMacControlMeasureCache();
    ControlMeasureResult* result_ptr = &result;
    const ControlMeasureOptions* options_ptr = &options;
    const std::vector<std::string>* items_ptr = &items;
    MacControlMeasureCache* cache_ptr = &cache;

    void (^measure_block)(void) = ^{
      NSControl* control = nil;
      if (options_ptr->kind == ControlKind::Button) {
        if (!cache_ptr->push_button) {
          NSButton* btn = [[NSButton alloc] initWithFrame:NSZeroRect];
          btn.bezelStyle = NSBezelStyleRounded;
          [btn setButtonType:NSButtonTypeMomentaryPushIn];
          cache_ptr->push_button = RetainObjC(btn);
#if !__has_feature(objc_arc)
          [btn release];
#endif
        }
        NSButton* btn = (__bridge NSButton*)cache_ptr->push_button;
        btn.title = [NSString stringWithUTF8String:options_ptr->text.c_str()] ?: @"";
        btn.font = ResolveControlMeasureFont(btn, *options_ptr);
        control = btn;
      } else if (options_ptr->kind == ControlKind::Checkbox) {
        if (!cache_ptr->checkbox) {
          NSButton* cb = [[NSButton alloc] initWithFrame:NSZeroRect];
          [cb setButtonType:NSButtonTypeSwitch];
          cache_ptr->checkbox = RetainObjC(cb);
#if !__has_feature(objc_arc)
          [cb release];
#endif
        }
        NSButton* cb = (__bridge NSButton*)cache_ptr->checkbox;
        cb.title = [NSString stringWithUTF8String:options_ptr->text.c_str()] ?: @"";
        cb.state = options_ptr->checked ? NSControlStateValueOn : NSControlStateValueOff;
        cb.font = ResolveControlMeasureFont(cb, *options_ptr);
        control = cb;
      } else if (options_ptr->kind == ControlKind::Picker) {
        if (!cache_ptr->picker) {
          NSPopUpButton* popup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
          popup.autoenablesItems = NO;
          cache_ptr->picker = RetainObjC(popup);
#if !__has_feature(objc_arc)
          [popup release];
#endif
        }
        NSPopUpButton* popup = (__bridge NSPopUpButton*)cache_ptr->picker;
        NSFont* font = ResolveControlMeasureFont(popup, *options_ptr);
        popup.font = font;
        [popup removeAllItems];
        NSMenu* menu = popup.menu;
        if (menu) {
          menu.font = font;
          for (const auto& item : *items_ptr) {
            NSString* title = [NSString stringWithUTF8String:item.c_str()] ?: @"";
            NSMenuItem* menu_item = [[NSMenuItem alloc] initWithTitle:title
                                                               action:nullptr
                                                        keyEquivalent:@""];
            [menu addItem:menu_item];
#if !__has_feature(objc_arc)
            [menu_item release];
#endif
          }
        }
        if (options_ptr->selected_index >= 0 &&
            options_ptr->selected_index < static_cast<int>(items_ptr->size())) {
          [popup selectItemAtIndex:static_cast<NSInteger>(options_ptr->selected_index)];
        } else {
          [popup selectItem:nil];
        }
        control = popup;
      }

      if (!control) {
        return;
      }
      if (appearance) {
        control.appearance = appearance;
      }
      control.frame = NSZeroRect;
      [control invalidateIntrinsicContentSize];

      // Natural size matches View::Impl::GetNativeIntrinsicSize().
      NSSize nat = control.intrinsicContentSize;
      const NSEdgeInsets align_insets = control.alignmentRectInsets;
      if (nat.width > 0) {
        nat.width += align_insets.left + align_insets.right;
      }
      if (nat.height > 0) {
        nat.height += align_insets.top + align_insets.bottom;
      }
      const NSSize that_fits = [control sizeThatFits:NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX)];
      if (nat.width < 0) {
        nat.width = that_fits.width;
      }
      if (nat.height < 0) {
        nat.height = that_fits.height;
      }
      const double nat_w = IntrinsicMetric(nat.width);
      const double nat_h = IntrinsicMetric(nat.height);
      if (nat_w <= 0.0 && nat_h <= 0.0) {
        return;
      }

      result_ptr->valid = true;
      result_ptr->natural_size = Size{nat_w, nat_h};

      // Native minimum size via AppKit fittingSize (clamped to natural_size).
      const NSSize fit = control.fittingSize;
      if (std::isfinite(fit.width) && std::isfinite(fit.height) && fit.width > 0.0 &&
          fit.height > 0.0) {
        result_ptr->has_minimum_size = true;
        result_ptr->minimum_size =
            Size{std::min(nat_w, static_cast<double>(fit.width)),
                 std::min(nat_h, static_cast<double>(fit.height))};
      }

      // Arrange the offscreen probe control at its natural frame to inspect
      // NSCell content insets and baseline offset relative to frame top-left.
      control.frame = NSMakeRect(0.0, 0.0, nat_w, nat_h);
      const NSRect bounds = control.bounds;
      if (control.cell && bounds.size.width > 0.0 && bounds.size.height > 0.0) {
        const NSRect title_rect = [control.cell titleRectForBounds:bounds];
        const bool non_zero_rect =
            title_rect.size.width > 0.0 || title_rect.size.height > 0.0 ||
            title_rect.origin.x > 0.0 || title_rect.origin.y > 0.0;
        if (non_zero_rect && std::isfinite(title_rect.origin.x) &&
            std::isfinite(title_rect.origin.y) && std::isfinite(title_rect.size.width) &&
            std::isfinite(title_rect.size.height)) {
          const double left = static_cast<double>(title_rect.origin.x);
          const double right = static_cast<double>(bounds.size.width - NSMaxX(title_rect));
          const double top = control.isFlipped
                                 ? static_cast<double>(title_rect.origin.y)
                                 : static_cast<double>(bounds.size.height - NSMaxY(title_rect));
          const double bottom = control.isFlipped
                                    ? static_cast<double>(bounds.size.height - NSMaxY(title_rect))
                                    : static_cast<double>(title_rect.origin.y);
          auto clamp_tiny_neg = [](double v) { return (v < 0.0 && v > -1e-3) ? 0.0 : v; };
          const double ct = clamp_tiny_neg(top);
          const double cr = clamp_tiny_neg(right);
          const double cb = clamp_tiny_neg(bottom);
          const double cl = clamp_tiny_neg(left);
          if (ct >= 0.0 && cr >= 0.0 && cb >= 0.0 && cl >= 0.0 && cl + cr <= nat_w + 1e-2 &&
              ct + cb <= nat_h + 1e-2) {
            result_ptr->has_content_insets = true;
            result_ptr->content_insets = EdgeInsets{ct, cr, cb, cl};
          }
        }
      }

      // Baseline relative to outer frame top edge: firstBaselineOffsetFromTop
      // is measured from the top of the alignment rect, so add alignmentRectInsets.top.
      double baseline = -1.0;
      const CGFloat from_top = control.firstBaselineOffsetFromTop;
      if (std::isfinite(from_top) && from_top > 0.0) {
        baseline = static_cast<double>(align_insets.top + from_top);
      } else {
        const CGFloat from_bottom = control.baselineOffsetFromBottom;
        if (std::isfinite(from_bottom) && from_bottom > 0.0) {
          baseline = nat_h - static_cast<double>(align_insets.bottom + from_bottom);
        }
      }
      if (std::isfinite(baseline) && baseline > 0.0 && baseline <= nat_h + 0.5) {
        result_ptr->has_baseline = true;
        result_ptr->baseline_from_top = std::min(baseline, nat_h);
      }
    };

    if (appearance) {
      if (@available(macOS 11.0, *)) {
        [appearance performAsCurrentDrawingAppearance:measure_block];
      } else {
        measure_block();
      }
    } else {
      measure_block();
    }

    return result;
  }
}

void View::Impl::ReleaseNativeControlMeasureResources() {
  @autoreleasepool {
    ThreadMacControlMeasureCache().Clear();
  }
}

// ---------------------------------------------------------------------------
// Platform state
// ---------------------------------------------------------------------------

View::Impl::Platform::Platform(Impl* impl, NSView* view) : impl(impl), view(view) {
#if !__has_feature(objc_arc)
  [view retain];
#endif
}

namespace {

#if __has_feature(objc_arc)
void RemoveFrameObserver(NSObject* __strong& observer) {
#else
void RemoveFrameObserver(NSObject*& observer) {
#endif
  if (!observer) return;
  [[NSNotificationCenter defaultCenter] removeObserver:observer];
#if !__has_feature(objc_arc)
  [observer release];
#endif
  observer = nil;
}

}  // namespace

View::Impl::Platform::~Platform() {
  if (frame_fence) {
    frame_fence->StopAndCleanup();
    frame_fence.reset();
  }
  RemoveCursorTracking();
  RemoveInputMonitor();
  UnhookControl();
  RemoveFrameObserver(frame_observer);
  RemoveFrameObserver(backing_observer);
#if !__has_feature(objc_arc)
  [bridge release];
  [view release];
#endif
  bridge = nil;
  view = nil;
}

namespace {

int FromNSEventModifiers(NSEventModifierFlags flags) {
  return TrackingModifiersFromNSEvent(flags);
}

// Single shared AppKit local event monitor for all listening views.
// Hit-tests once per pointer event and dispatches along the hit ancestor chain
// (plus any active hover/capture views) instead of invoking O(N_views) monitor
// blocks on every mouse move.
struct MacViewInputRouter {
  static const void* ViewKey(NSView* view) {
    return (__bridge const void*)view;
  }

  std::unordered_map<const void*, ViewInternal::Impl*> by_view;
  std::unordered_map<ViewInternal::Impl*, const void*> view_for_impl;
  std::unordered_set<ViewInternal::Impl*> root_listeners;
  std::unordered_set<ViewInternal::Impl*> hovered_views;
  std::unordered_set<ViewInternal::Impl*> captured_views;
  ::id monitor = nil;

  static MacViewInputRouter& Instance() {
    static auto* router = new MacViewInputRouter();
    return *router;
  }

  bool IsRegistered(ViewInternal::Impl* impl) const {
    return view_for_impl.find(impl) != view_for_impl.end();
  }

  void Register(ViewInternal::Impl* impl) {
    if (!impl || !impl->platform || !impl->platform->view) {
      return;
    }
    const void* view_key = ViewKey(impl->platform->view);
    auto prev_it = view_for_impl.find(impl);
    if (prev_it != view_for_impl.end()) {
      if (impl->is_root) {
        root_listeners.insert(impl);
      } else {
        root_listeners.erase(impl);
      }
      if (prev_it->second == view_key) {
        return;
      }
      by_view.erase(prev_it->second);
    }
    view_for_impl[impl] = view_key;
    by_view[view_key] = impl;
    if (impl->is_root) {
      root_listeners.insert(impl);
    } else {
      root_listeners.erase(impl);
    }
    EnsureMonitorInstalled();
  }

  void Unregister(ViewInternal::Impl* impl) {
    if (!impl) {
      return;
    }
    auto it = view_for_impl.find(impl);
    if (it != view_for_impl.end()) {
      auto rev = by_view.find(it->second);
      if (rev != by_view.end() && rev->second == impl) {
        by_view.erase(rev);
      }
      view_for_impl.erase(it);
    }
    root_listeners.erase(impl);
    hovered_views.erase(impl);
    captured_views.erase(impl);
    if (view_for_impl.empty() && monitor) {
      [NSEvent removeMonitor:monitor];
#if !__has_feature(objc_arc)
      [monitor release];
#endif
      monitor = nil;
    }
  }

  void EnsureMonitorInstalled() {
    if (monitor) {
      return;
    }
    const NSEventMask mask = NSEventMaskLeftMouseDown | NSEventMaskLeftMouseDragged |
                             NSEventMaskLeftMouseUp | NSEventMaskRightMouseDown |
                             NSEventMaskMouseMoved | NSEventMaskScrollWheel |
                             NSEventMaskKeyDown | NSEventMaskKeyUp;
    monitor = [NSEvent
        addLocalMonitorForEventsMatchingMask:mask
                                     handler:^NSEvent*(NSEvent* event) {
                                       return MacViewInputRouter::Instance().HandleEvent(event);
                                     }];
#if !__has_feature(objc_arc)
    [monitor retain];
#endif
  }

  NSEvent* HandleEvent(NSEvent* event) {
    NSWindow* win = event.window;
    if (!win || view_for_impl.empty()) {
      return event;
    }
    const NSEventType type = event.type;
    const int mods = FromNSEventModifiers(event.modifierFlags);

    if (type == NSEventTypeKeyDown || type == NSEventTypeKeyUp) {
      std::vector<ViewInternal::Impl*> candidates;
      auto add_candidate = [&](ViewInternal::Impl* cand) {
        if (!cand || !cand->platform || !cand->platform->view) return;
        NSView* v = cand->platform->view;
        if (v.window != win || v.isHiddenOrHasHiddenAncestor) return;
        if (std::find(candidates.begin(), candidates.end(), cand) == candidates.end()) {
          candidates.push_back(cand);
        }
      };
      if (NSView* content_view = win.contentView) {
        if (auto it = by_view.find(ViewKey(content_view));
            it != by_view.end() && it->second->is_root) {
          add_candidate(it->second);
        }
      }
      for (ViewInternal::Impl* root_impl : root_listeners) {
        add_candidate(root_impl);
      }
      NSResponder* fr = win.firstResponder;
      if ([fr isKindOfClass:[NSView class]]) {
        NSView* fr_view = (NSView*)fr;
        if (auto it = by_view.find(ViewKey(fr_view)); it != by_view.end()) {
          add_candidate(it->second);
        }
        if ([fr_view isKindOfClass:[NSTextView class]]) {
          id del = ((NSTextView*)fr_view).delegate;
          if ([del isKindOfClass:[NSView class]]) {
            if (auto it = by_view.find(ViewKey((NSView*)del)); it != by_view.end()) {
              add_candidate(it->second);
            }
          }
          if (NSScrollView* sv = [fr_view enclosingScrollView]) {
            if (auto it = by_view.find(ViewKey(sv)); it != by_view.end()) {
              add_candidate(it->second);
            }
          }
        }
      }
      const bool is_down = (type == NSEventTypeKeyDown);
      const int key_code = static_cast<int>(event.keyCode);
      const char* utf8_chars = event.characters ? [event.characters UTF8String] : "";
      for (ViewInternal::Impl* cand : candidates) {
        if (!IsRegistered(cand)) continue;
        auto keep_alive = cand->owner ? cand->owner->weak_from_this().lock() : nullptr;
        if (cand->EmitKeyEvent(key_code, is_down, mods, std::string(utf8_chars ?: ""), true)) {
          return nil;
        }
      }
      return event;
    }

    NSView* root_view = win.contentView;
    if (!root_view) {
      return event;
    }
    const NSPoint pt_root = [root_view convertPoint:event.locationInWindow fromView:nil];
    const double root_x = static_cast<double>(pt_root.x);
    double root_y = static_cast<double>(pt_root.y);
    if (!root_view.isFlipped) {
      root_y = static_cast<double>(root_view.bounds.size.height) - root_y;
    }

    const NSPoint hit_pt = root_view.superview
                               ? [root_view.superview convertPoint:event.locationInWindow
                                                          fromView:nil]
                               : event.locationInWindow;
    NSView* hit = [root_view hitTest:hit_pt];

    std::vector<ViewInternal::Impl*> hit_chain;
    for (NSView* cur = hit; cur != nil; cur = cur.superview) {
      auto it = by_view.find(ViewKey(cur));
      if (it != by_view.end()) {
        ViewInternal::Impl* cand = it->second;
        if (cand->hit_test_visible && !cur.isHiddenOrHasHiddenAncestor) {
          hit_chain.push_back(cand);
        }
      }
      if (cur == root_view) {
        break;
      }
    }

    auto in_hit_chain = [&](ViewInternal::Impl* target) {
      return std::find(hit_chain.begin(), hit_chain.end(), target) != hit_chain.end();
    };

    switch (type) {
      case NSEventTypeMouseMoved:
      case NSEventTypeLeftMouseDragged: {
        std::vector<ViewInternal::Impl*> to_leave;
        for (ViewInternal::Impl* hov : hovered_views) {
          if (!hov || !hov->platform || !hov->platform->view) continue;
          if (hov->platform->view.window != win) continue;
          if (!in_hit_chain(hov)) {
            to_leave.push_back(hov);
          }
        }
        for (ViewInternal::Impl* v : to_leave) {
          hovered_views.erase(v);
          if (!IsRegistered(v) || !v->platform || !v->platform->pointer_inside) continue;
          v->platform->pointer_inside = false;
          auto keep_alive = v->owner ? v->owner->weak_from_this().lock() : nullptr;
          v->Emit(ViewPointerEvent(v->id, ViewPointerEventKind::Leave, root_x, root_y, mods, 0));
        }
        for (ViewInternal::Impl* v : hit_chain) {
          if (!IsRegistered(v) || !v->platform) continue;
          auto keep_alive = v->owner ? v->owner->weak_from_this().lock() : nullptr;
          if (!v->platform->pointer_inside) {
            v->platform->pointer_inside = true;
            hovered_views.insert(v);
            v->Emit(ViewPointerEvent(v->id, ViewPointerEventKind::Enter, root_x, root_y, mods, 0));
          }
          if (!IsRegistered(v) || !v->platform) continue;
          v->platform->last_move_timestamp = event.timestamp;
          v->Emit(ViewPointerEvent(v->id, ViewPointerEventKind::Move, root_x, root_y, mods, 0));
        }
        if (!captured_views.empty()) {
          std::vector<ViewInternal::Impl*> extra_captured;
          for (ViewInternal::Impl* cap : captured_views) {
            if (!cap || !cap->platform || !cap->platform->view) continue;
            if (cap->platform->view.window == win && !in_hit_chain(cap)) {
              extra_captured.push_back(cap);
            }
          }
          for (ViewInternal::Impl* v : extra_captured) {
            if (!IsRegistered(v) || !v->platform) continue;
            auto keep_alive = v->owner ? v->owner->weak_from_this().lock() : nullptr;
            v->platform->last_move_timestamp = event.timestamp;
            v->Emit(ViewPointerEvent(v->id, ViewPointerEventKind::Move, root_x, root_y, mods, 0));
          }
        }
        break;
      }
      case NSEventTypeLeftMouseDown: {
        const int clicks = static_cast<int>(event.clickCount);
        for (ViewInternal::Impl* v : hit_chain) {
          if (!IsRegistered(v) || !v->platform) continue;
          auto keep_alive = v->owner ? v->owner->weak_from_this().lock() : nullptr;
          v->platform->pointer_captured = true;
          captured_views.insert(v);
          v->Emit(
              ViewPointerEvent(v->id, ViewPointerEventKind::Down, root_x, root_y, mods, clicks));
        }
        break;
      }
      case NSEventTypeLeftMouseUp: {
        const int clicks = static_cast<int>(event.clickCount);
        std::vector<ViewInternal::Impl*> targets = hit_chain;
        for (ViewInternal::Impl* cap : captured_views) {
          if (!cap || !cap->platform || !cap->platform->view) continue;
          if (cap->platform->view.window == win && !in_hit_chain(cap)) {
            targets.push_back(cap);
          }
        }
        for (ViewInternal::Impl* v : targets) {
          captured_views.erase(v);
          if (!IsRegistered(v) || !v->platform) continue;
          auto keep_alive = v->owner ? v->owner->weak_from_this().lock() : nullptr;
          v->platform->pointer_captured = false;
          v->Emit(ViewPointerEvent(v->id, ViewPointerEventKind::Up, root_x, root_y, mods, clicks));
        }
        break;
      }
      case NSEventTypeRightMouseDown: {
        const int clicks = static_cast<int>(event.clickCount);
        for (ViewInternal::Impl* v : hit_chain) {
          if (!IsRegistered(v) || !v->platform) continue;
          auto keep_alive = v->owner ? v->owner->weak_from_this().lock() : nullptr;
          v->Emit(ViewPointerEvent(v->id, ViewPointerEventKind::SecondaryDown, root_x, root_y, mods,
                                   clicks));
        }
        break;
      }
      case NSEventTypeScrollWheel: {
        const double dx = static_cast<double>(event.scrollingDeltaX);
        const double dy = static_cast<double>(event.scrollingDeltaY);
        for (ViewInternal::Impl* v : hit_chain) {
          if (!IsRegistered(v) || !v->platform) continue;
          auto keep_alive = v->owner ? v->owner->weak_from_this().lock() : nullptr;
          v->Emit(ViewScrollEvent(v->id, root_x, root_y, dx, dy, mods));
        }
        break;
      }
      default:
        break;
    }
    return event;
  }
};

}  // namespace

namespace {

void MacTrackHoverStateImpl(ViewInternal::Impl* impl, bool inside) {
  auto& router = MacViewInputRouter::Instance();
  if (inside) {
    if (router.IsRegistered(impl)) {
      router.hovered_views.insert(impl);
    }
  } else {
    router.hovered_views.erase(impl);
  }
}

}  // namespace

}  // namespace nativeapi

namespace {
void MacTrackHoverState(nativeapi::ViewInternal::Impl* impl, bool inside) {
  nativeapi::MacTrackHoverStateImpl(impl, inside);
}
}  // namespace

namespace nativeapi {

void View::Impl::Platform::UpdateTrackingArea() {
  RemoveTrackingArea();
  if (!listening || !view || !bridge) {
    return;
  }
  NSTrackingAreaOptions options =
      NSTrackingMouseEnteredAndExited | NSTrackingInVisibleRect;
  if (impl->inactive_hover_enabled) {
    options |= NSTrackingActiveAlways | NSTrackingMouseMoved;
  } else {
    options |= NSTrackingActiveInActiveApp;
  }
  tracking_area = [[NSTrackingArea alloc] initWithRect:NSZeroRect
                                               options:options
                                                 owner:bridge
                                              userInfo:nil];
  [view addTrackingArea:tracking_area];
}

void View::Impl::Platform::RemoveTrackingArea() {
  if (tracking_area) {
    if (view) {
      [view removeTrackingArea:tracking_area];
    }
#if !__has_feature(objc_arc)
    [tracking_area release];
#endif
    tracking_area = nil;
  }
}

void View::Impl::Platform::InstallInputMonitor() {
  if (!listening || !view) {
    return;
  }
  UpdateTrackingArea();
  if (view.window) {
    view.window.acceptsMouseMovedEvents = YES;
  }
  MacViewInputRouter::Instance().Register(impl);
}

void View::Impl::Platform::RemoveInputMonitor() {
  RemoveTrackingArea();
  last_move_timestamp = -1.0;
  pointer_inside = false;
  pointer_captured = false;
  MacViewInputRouter::Instance().Unregister(impl);
  if (input_monitor) {
    [NSEvent removeMonitor:input_monitor];
#if !__has_feature(objc_arc)
    [input_monitor release];
#endif
    input_monitor = nil;
  }
}

void View::Impl::Platform::ApplyTransform() {
  if (!view) {
    return;
  }
  if ([view isKindOfClass:[NativeApiContainerView class]]) {
    NativeApiContainerView* container = (NativeApiContainerView*)view;
    container.transformScaleX = impl->scale_x;
    container.transformScaleY = impl->scale_y;
    container.transformRotationDegrees = impl->rotation_degrees;
  }
  if (impl->scale_x == 1.0 && impl->scale_y == 1.0 && impl->rotation_degrees == 0.0) {
    if (view.layer) {
      view.layer.transform = CATransform3DIdentity;
    }
    return;
  }
  view.wantsLayer = YES;
  if (view.layer) {
    view.layer.transform = MakeViewLayerTransform(
        view, impl->scale_x, impl->scale_y, impl->rotation_degrees);
  }
}

void View::Impl::Platform::ApplyVisualProperties() {
  if (!view) {
    return;
  }
  impl->SetNativeBorder(impl->border_color, impl->border_width);
  impl->SetNativeCornerRadius(impl->corner_radius);
  impl->SetNativeOpacity(impl->opacity);
  impl->SetNativeClipToBounds(impl->clip_to_bounds);
  impl->SetNativeHitTestVisible(impl->hit_test_visible);
  impl->SetNativeCursor(impl->cursor);
  impl->SetNativeShadow(impl->has_shadow, impl->shadow_color, impl->shadow_radius,
                        impl->shadow_offset_x, impl->shadow_offset_y);
  ApplyTransform();
}

void View::Impl::Platform::RemoveCursorTracking() {
  if (cursor_tracking_area && view) {
    [view removeTrackingArea:cursor_tracking_area];
  }
  if (cursor_tracker) {
    cursor_tracker.impl = nullptr;
  }
#if !__has_feature(objc_arc)
  [cursor_tracking_area release];
  [cursor_tracker release];
#endif
  cursor_tracking_area = nil;
  cursor_tracker = nil;
}

void View::Impl::Platform::HookControl() {
  if (!listening) {
    return;
  }
  if (!bridge) {
    bridge = [[NativeApiViewBridge alloc] init];
  }
  bridge.impl = impl;
  bridge.multiline = impl->multiline;
  if ([view isKindOfClass:[NSButton class]]) {
    NSButton* button = (NSButton*)view;
    button.target = bridge;
    button.action = @selector(buttonClicked:);
  } else if ([view isKindOfClass:[NSTextField class]]) {
    ((NSTextField*)view).delegate = bridge;
  }
  InstallInputMonitor();
}

void View::Impl::Platform::UnhookControl() {
  RemoveInputMonitor();
  bridge.impl = nullptr;
  if ([view isKindOfClass:[NSButton class]]) {
    NSButton* button = (NSButton*)view;
    if (button.target == bridge) {
      button.target = nil;
      button.action = nil;
    }
  } else if ([view isKindOfClass:[NSTextField class]]) {
    NSTextField* field = (NSTextField*)view;
    if (field.delegate == bridge) {
      field.delegate = nil;
    }
  }
}

void View::Impl::Platform::ReplaceView(NSView* replacement) {
  if (!replacement || replacement == view) {
    return;
  }
  const bool had_frame_observer = frame_observer != nil;
  RemoveFrameObserver(frame_observer);
  RemoveCursorTracking();
  UnhookControl();
  replacement.frame = view.frame;
  replacement.hidden = view.hidden;
  replacement.toolTip = view.toolTip;
  [replacement setAccessibilityLabel:[view accessibilityLabel]];
  NSView* superview = view.superview;
  if (superview) {
    [superview addSubview:replacement positioned:NSWindowAbove relativeTo:view];
    [view removeFromSuperview];
  }
#if !__has_feature(objc_arc)
  [replacement retain];
  [view release];
#endif
  view = replacement;
  impl->NativeReplaced((__bridge void*)replacement);
  ApplyVisualProperties();
  if (had_frame_observer) {
    impl->ObserveNativeResize(true);
  }
  HookControl();
}

// ---------------------------------------------------------------------------
// Impl: construction and the platform seam
// ---------------------------------------------------------------------------

View::Impl::Impl(View* owner, void* native, bool owned)
    : owner(owner), native(native), owned(owned), id(IdAllocator::Allocate<View>()) {
  if (!this->native && owned) {
    this->native = CreateNativeContainer();
  }
  platform = std::make_unique<Platform>(this, (__bridge NSView*)this->native);
}

View::Impl::~Impl() {
  if (owned && platform && platform->view) {
    NSWindow* win = platform->view.window;
    ++g_views_being_destroyed;
    [platform->view removeFromSuperview];
    --g_views_being_destroyed;
    InvalidateWindowCursorRects(win, nil);
  }
  platform.reset();
  native = nullptr;
}

void* View::Impl::CreateNativeContainer() {
  NativeApiContainerView* view = [[NativeApiContainerView alloc] initWithFrame:NSZeroRect];
  view.autoresizingMask = NSViewNotSizable;
  // Handed over autoreleased, so it lives until Platform takes its own
  // reference. Under ARC a plain __bridge return would free it on the way out.
#if __has_feature(objc_arc)
  return (void*)CFAutorelease((__bridge_retained CFTypeRef)view);
#else
  [view autorelease];
  return (__bridge void*)view;
#endif
}

void View::Impl::SetNativeFrame(Rectangle frame) {
  NSView* view = platform->view;
  if (!view || is_root) {
    return;
  }
  NSRect rect = NSMakeRect(frame.x, frame.y, frame.width, frame.height);
  NSView* superview = view.superview;
  if (superview && !superview.isFlipped) {
    rect.origin.y = superview.bounds.size.height - frame.y - frame.height;
  }
  if (!NSEqualRects(view.frame, rect)) {
    view.frame = rect;
    if (scale_x != 1.0 || scale_y != 1.0 || rotation_degrees != 0.0) {
      platform->ApplyTransform();
    }
  }
}

Rectangle View::Impl::GetNativeFrame() const {
  NSView* view = platform->view;
  if (!view) {
    return Rectangle{0, 0, 0, 0};
  }
  if (is_root) {
    NSRect bounds = view.bounds;
    return Rectangle{0, 0, bounds.size.width, bounds.size.height};
  }
  NSRect rect = view.frame;
  NSView* superview = view.superview;
  double y = rect.origin.y;
  if (superview && !superview.isFlipped) {
    y = superview.bounds.size.height - rect.origin.y - rect.size.height;
  }
  return Rectangle{rect.origin.x, y, rect.size.width, rect.size.height};
}

Rectangle View::Impl::GetNativeBoundsInRoot(const Impl& root) const {
  NSView* view = platform->view;
  NSView* root_view = root.platform ? root.platform->view : nil;
  if (!view || !root_view) {
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  }
  if (this == &root || view == root_view) {
    const NSRect bounds = view.bounds;
    return Rectangle{0.0, 0.0, static_cast<double>(bounds.size.width),
                     static_cast<double>(bounds.size.height)};
  }
  if (![view isDescendantOf:root_view]) {
    return AccumulateBoundsInRoot(root);
  }
  const NSRect rect = [view convertRect:view.bounds toView:root_view];
  double y = static_cast<double>(rect.origin.y);
  if (!root_view.isFlipped) {
    y = static_cast<double>(root_view.bounds.size.height) - y -
        static_cast<double>(rect.size.height);
  }
  return Rectangle{static_cast<double>(rect.origin.x), y, static_cast<double>(rect.size.width),
                   static_cast<double>(rect.size.height)};
}

Size View::Impl::GetNativeIntrinsicSize() const {
  NSView* view = platform->view;
  if (!view || [view isKindOfClass:[NativeApiContainerView class]]) {
    return Size{0, 0};
  }
  NSSize size = view.intrinsicContentSize;
  // That is the size of the alignment rect; a frame also covers the alignment
  // insets (a push button's shadow and bezel margin). A process linked against
  // an older SDK has such insets on current macOS, and without them the title
  // would be clipped.
  const NSEdgeInsets insets = view.alignmentRectInsets;
  if (size.width > 0) {
    size.width += insets.left + insets.right;
  }
  if (size.height > 0) {
    size.height += insets.top + insets.bottom;
  }
  if ([view isKindOfClass:[NSControl class]]) {
    // Labels and buttons know their width; an editable field reports none.
    // sizeThatFits: already answers in frame terms.
    NSSize fitting = [(NSControl*)view sizeThatFits:NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX)];
    if (size.width < 0) {
      size.width = [view isKindOfClass:[NSTextField class]] && ((NSTextField*)view).isEditable
                       ? -1
                       : fitting.width;
    }
    if (size.height < 0) {
      size.height = fitting.height;
    }
  }
  return Size{IntrinsicMetric(size.width), IntrinsicMetric(size.height)};
}

void View::Impl::AddNativeSubview(Impl& child, size_t index) {
  NSView* view = platform->view;
  NSView* child_view = child.platform->view;
  if (!view || !child_view) {
    return;
  }
  NSView* below = nil;
  if (index > 0 && index - 1 < subviews.size()) {
    below = subviews[index - 1]->pimpl_->platform->view;
  }
  if (below) {
    [view addSubview:child_view positioned:NSWindowAbove relativeTo:below];
  } else if (index == 0 && subviews.size() > 1) {
    [view addSubview:child_view positioned:NSWindowBelow relativeTo:subviews[1]->pimpl_->platform->view];
  } else {
    [view addSubview:child_view];
  }
  // AppKit can replace a view's backing layer on attachment.
  if (child.scale_x != 1.0 || child.scale_y != 1.0 || child.rotation_degrees != 0.0) {
    child.platform->ApplyTransform();
  }
  if (child.cursor != ViewCursor::Inherit) {
    InvalidateWindowCursorRects(child_view.window, child_view);
  }
}

void View::Impl::RemoveNativeSubview(Impl& child) {
  NSView* child_view = child.platform->view;
  if (child_view && child_view.superview == platform->view) {
    NSWindow* win = child_view.window;
    [child_view removeFromSuperview];
    InvalidateWindowCursorRects(win, nil);
  }
}

void View::Impl::SetNativeVisible(bool is_visible) {
  if (is_root) {
    return;
  }
  platform->view.hidden = !is_visible;
  InvalidateWindowCursorRects(platform->view.window, platform->view);
}

void View::Impl::SetNativeEnabled(bool is_enabled) {
  if (is_root) {
    return;
  }
  NSView* view = platform->view;
  if ([view isKindOfClass:[NSControl class]]) {
    ((NSControl*)view).enabled = is_enabled;
  }
}

bool View::Impl::IsNativeEnabled() const {
  NSView* view = platform->view;
  if ([view isKindOfClass:[NSControl class]]) {
    return ((NSControl*)view).isEnabled;
  }
  return true;
}

void View::Impl::SetNativeBackgroundColor(Color color) {
  NSView* view = platform->view;
  if (!view) {
    return;
  }
  if ([view isKindOfClass:[NSTextField class]]) {
    NSTextField* field = (NSTextField*)view;
    if (color.a == 0) {
      field.drawsBackground = field.isEditable && bordered;
      field.backgroundColor = [NSColor textBackgroundColor];
    } else {
      field.drawsBackground = YES;
      field.backgroundColor = ToNSColor(color);
    }
    return;
  }
  view.wantsLayer = YES;
  view.layer.backgroundColor = color.a == 0 ? nil : ToNSColor(color).CGColor;
}

void View::Impl::SetNativeBorder(Color color, double width) {
  NSView* view = platform->view;
  if (!view) {
    return;
  }
  view.wantsLayer = YES;
  const bool visible_border = width > 0.0 && color.a > 0;
  view.layer.borderWidth = visible_border ? static_cast<CGFloat>(width) : 0.0;
  view.layer.borderColor = visible_border ? ToNSColor(color).CGColor : nil;
}

void View::Impl::SetNativeCornerRadius(double radius) {
  NSView* view = platform->view;
  if (!view) {
    return;
  }
  view.wantsLayer = YES;
  view.layer.cornerRadius = radius > 0.0 ? static_cast<CGFloat>(radius) : 0.0;
}

void View::Impl::SetNativeOpacity(double value) {
  NSView* view = platform->view;
  if (!view) {
    return;
  }
  view.alphaValue = static_cast<CGFloat>(value);
}

void View::Impl::SetNativeClipToBounds(bool is_clip_to_bounds) {
  NSView* view = platform->view;
  if (!view) {
    return;
  }
  view.wantsLayer = YES;
  view.layer.masksToBounds = is_clip_to_bounds ? YES : NO;
}

void View::Impl::SetNativeHitTestVisible(bool is_hit_test_visible) {
  NSView* view = platform->view;
  if (!view) {
    return;
  }
  if ([view isKindOfClass:[NativeApiContainerView class]]) {
    ((NativeApiContainerView*)view).hitTestVisible = is_hit_test_visible ? YES : NO;
  } else if ([view isKindOfClass:[NativeApiTextField class]]) {
    ((NativeApiTextField*)view).hitTestVisible = is_hit_test_visible ? YES : NO;
  } else if ([view isKindOfClass:[NativeApiSecureTextField class]]) {
    ((NativeApiSecureTextField*)view).hitTestVisible = is_hit_test_visible ? YES : NO;
  }
  if (cursor != ViewCursor::Inherit) {
    InvalidateWindowCursorRects(view.window, view);
  }
}

void View::Impl::SetNativeCursor(ViewCursor cursor) {
  NSView* view = platform->view;
  if (!view) {
    return;
  }
  NSCursor* ns_cursor = ToNSCursor(cursor);
  if ([view isKindOfClass:[NativeApiContainerView class]]) {
    ((NativeApiContainerView*)view).nativeCursor = ns_cursor;
  } else if ([view isKindOfClass:[NativeApiTextField class]]) {
    ((NativeApiTextField*)view).nativeCursor = ns_cursor;
  } else if ([view isKindOfClass:[NativeApiSecureTextField class]]) {
    ((NativeApiSecureTextField*)view).nativeCursor = ns_cursor;
  } else {
    platform->RemoveCursorTracking();
    if (cursor != ViewCursor::Inherit) {
      NativeApiCursorTracker* tracker = [[NativeApiCursorTracker alloc] init];
      tracker.impl = this;
      NSTrackingAreaOptions options = NSTrackingCursorUpdate | NSTrackingActiveInActiveApp |
                                      NSTrackingInVisibleRect;
      NSTrackingArea* area = [[NSTrackingArea alloc] initWithRect:NSZeroRect
                                                          options:options
                                                            owner:tracker
                                                         userInfo:nil];
      [view addTrackingArea:area];
      platform->cursor_tracker = tracker;
      platform->cursor_tracking_area = area;
    }
  }
  InvalidateWindowCursorRects(view.window, view);
}

void View::Impl::SetNativeInactiveHoverEnabled(bool) {
  platform->UpdateTrackingArea();
}

void View::Impl::SetNativeShadow(bool enabled,
                                 Color color,
                                 double radius,
                                 double offset_x,
                                 double offset_y) {
  NSView* view = platform->view;
  if (!view) {
    return;
  }
  view.wantsLayer = YES;
  if (!enabled || color.a == 0) {
    view.layer.shadowOpacity = 0.0f;
    view.layer.shadowRadius = 0.0;
    view.layer.shadowOffset = CGSizeZero;
    view.layer.shadowColor = nil;
    return;
  }
  view.layer.shadowColor = ToNSColor(Color{color.r, color.g, color.b, 255}).CGColor;
  view.layer.shadowOpacity = static_cast<float>(color.a) / 255.0f;
  view.layer.shadowRadius = static_cast<CGFloat>(std::max(0.0, radius));
  const CGFloat dy = view.layer.geometryFlipped ? static_cast<CGFloat>(offset_y)
                                                : static_cast<CGFloat>(-offset_y);
  view.layer.shadowOffset = CGSizeMake(static_cast<CGFloat>(offset_x), dy);
}

void View::Impl::SetNativeTransform(double, double, double) {
  platform->ApplyTransform();
}

void View::Impl::SetNativeTooltip(const std::optional<std::string>& tooltip) {
  platform->view.toolTip = tooltip ? [NSString stringWithUTF8String:tooltip->c_str()] : nil;
}

void View::Impl::SetNativeAccessibilityLabel(const std::optional<std::string>& label) {
  if (!platform->view) {
    return;
  }
  NSView* target = editor ? ((NSScrollView*)platform->view).documentView : platform->view;
  [target
      setAccessibilityLabel:label ? [NSString stringWithUTF8String:label->c_str()] : nil];
}

void View::Impl::NativeFocus() {
  NSView* view = editor ? ((NSScrollView*)platform->view).documentView : platform->view;
  if (view.window && view.acceptsFirstResponder) {
    [view.window makeFirstResponder:view];
  }
}

void View::Impl::NativeBlur() {
  NSView* view = platform->view;
  if (view.window && IsNativeFocused()) {
    [view.window makeFirstResponder:nil];
  }
}

bool View::Impl::IsNativeFocused() const {
  NSView* view = platform->view;
  NSResponder* responder = view.window.firstResponder;
  if (!responder) {
    return false;
  }
  if (responder == view || (editor && responder == ((NSScrollView*)view).documentView)) {
    return true;
  }
  // An editing text field hands first responder to the shared field editor.
  if ([responder isKindOfClass:[NSTextView class]]) {
    NSObject* delegate = (NSObject*)((NSTextView*)responder).delegate;
    return delegate == view;
  }
  return false;
}

void View::Impl::StartNativeListening() {
  platform->listening = true;
  platform->HookControl();
}

void View::Impl::StopNativeListening() {
  platform->listening = false;
  platform->UnhookControl();
}

namespace {

void MarkSubtreeNeedsDisplay(NSView* view) {
  if (!view) return;
  [view setNeedsDisplay:YES];
  for (NSView* sub in view.subviews) {
    MarkSubtreeNeedsDisplay(sub);
  }
}

}  // namespace

void View::Impl::ObserveNativeResize(bool observe) {
  NSView* view = platform->view;
  if (!view) {
    return;
  }
  if (observe && !platform->frame_observer) {
    view.postsFrameChangedNotifications = YES;
    Impl* self = this;
    platform->frame_observer = [[NSNotificationCenter defaultCenter]
        addObserverForName:NSViewFrameDidChangeNotification
                    object:view
                     queue:[NSOperationQueue mainQueue]
                usingBlock:^(NSNotification*) {
                  self->OnNativeResized();
                }];
#if !__has_feature(objc_arc)
    [platform->frame_observer retain];
#endif
    if (!platform->backing_observer) {
      NSWindow* observed_window = view.window;
      platform->backing_observer = [[NSNotificationCenter defaultCenter]
          addObserverForName:NSWindowDidChangeBackingPropertiesNotification
                      object:observed_window
                       queue:[NSOperationQueue mainQueue]
                  usingBlock:^(NSNotification* note) {
                    NSView* current_view = self->platform ? self->platform->view : nil;
                    if (!current_view || !current_view.window ||
                        note.object != current_view.window) {
                      return;
                    }
                    detail::InvalidateViewTextMetricsCache();
                    MarkSubtreeNeedsDisplay(current_view);
                    self->OnNativeScaleChanged();
                  }];
#if !__has_feature(objc_arc)
      [platform->backing_observer retain];
#endif
    }
  } else if (!observe) {
    RemoveFrameObserver(platform->frame_observer);
    RemoveFrameObserver(platform->backing_observer);
  }
}

bool View::IsSupported() {
  return true;
}

bool View::IsBackendSupported(ViewBackend backend) {
  return backend == ViewBackend::Native;
}

bool View::SetDefaultBackend(ViewBackend backend) {
  return backend == ViewBackend::Native;
}

ViewBackend View::GetDefaultBackend() {
  return ViewBackend::Native;
}

// ---------------------------------------------------------------------------
// Window::GetContentView
// ---------------------------------------------------------------------------

std::shared_ptr<View> Window::GetContentView() const {
  NSWindow* ns_window = (__bridge NSWindow*)GetNativeObject();
  if (!ns_window || !ns_window.contentView) {
    return nullptr;
  }
  return ContentViewFor((__bridge void*)ns_window.contentView);
}

}  // namespace nativeapi
