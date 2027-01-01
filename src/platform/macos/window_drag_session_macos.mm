#include "../../window_drag_session.h"

#include "coordinate_utils_macos.h"

#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>

extern const void* kWindowDragUnconstrainedKey;
void NativeApiInstallUnconstrainedFrameOverride(NSWindow* window);

namespace nativeapi {

// Ticks come from two sources: a local event monitor, so the window follows
// mouse-dragged events without lag, and a timer, which keeps the session
// honest when the events are delivered somewhere the monitor cannot see.
class WindowDragSession::Impl {
 public:
  id event_monitor_ = nil;
  NSTimer* timer_ = nil;
  // Weak reference to the NSWindow currently flagged as unconstrained during
  // an active pointer-following drag (NSHashTable works under both ARC and MRC).
  NSHashTable* dragged_window_ = nil;
  // Set while handling the mouse-up event itself: +[NSEvent pressedMouseButtons]
  // may still report the button as down at that point.
  bool release_pending_ = false;

  void SetDraggedWindow(NSWindow* window) {
    NSWindow* previous = dragged_window_ ? [dragged_window_ anyObject] : nil;
    if (previous == window) {
      if (window) {
        NativeApiInstallUnconstrainedFrameOverride(window);
        objc_setAssociatedObject(window, kWindowDragUnconstrainedKey, @YES,
                                 OBJC_ASSOCIATION_RETAIN_NONATOMIC);
      }
      return;
    }
    if (previous) {
      objc_setAssociatedObject(previous, kWindowDragUnconstrainedKey, nil,
                               OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    if (dragged_window_) {
      [dragged_window_ removeAllObjects];
    }
    if (window) {
      if (!dragged_window_) {
        dragged_window_ =
            [[NSHashTable alloc] initWithOptions:NSPointerFunctionsWeakMemory capacity:1];
      }
      [dragged_window_ addObject:window];
      NativeApiInstallUnconstrainedFrameOverride(window);
      objc_setAssociatedObject(window, kWindowDragUnconstrainedKey, @YES,
                               OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
  }

  void ClearDraggedWindow() { SetDraggedWindow(nil); }

  ~Impl() {
    ClearDraggedWindow();
#if !__has_feature(objc_arc)
    [dragged_window_ release];
#endif
    dragged_window_ = nil;
  }
};

bool WindowDragSession::IsRecommendedForCapturedGesture() {
  return false;
}

WindowDragSession::WindowDragSession() : pimpl_(std::make_unique<Impl>()) {}

WindowDragSession::~WindowDragSession() {
  active_ = false;
  StopTicking();
}

void WindowDragSession::StartTicking() {
  pimpl_->release_pending_ = false;
  if (window_) {
    NSWindow* ns_window = (__bridge NSWindow*)window_->GetNativeObject();
    pimpl_->SetDraggedWindow(ns_window);
  } else {
    pimpl_->ClearDraggedWindow();
  }
  if (pimpl_->event_monitor_ == nil) {
    WindowDragSession* session = this;
    NSEventMask mask = NSEventMaskLeftMouseDragged | NSEventMaskLeftMouseUp | NSEventMaskMouseMoved;
    pimpl_->event_monitor_ =
        [NSEvent addLocalMonitorForEventsMatchingMask:mask
                                              handler:^NSEvent*(NSEvent* event) {
                                                if (event.type == NSEventTypeLeftMouseUp) {
                                                  session->pimpl_->release_pending_ = true;
                                                }
                                                session->HandleTick();
                                                return event;
                                              }];
  }
  if (pimpl_->timer_ == nil) {
    WindowDragSession* session = this;
    pimpl_->timer_ = [NSTimer timerWithTimeInterval:1.0 / 120.0
                                            repeats:YES
                                              block:^(NSTimer* timer) {
                                                session->HandleTick();
                                              }];
    // Common modes keep the timer firing during event tracking loops.
    [[NSRunLoop mainRunLoop] addTimer:pimpl_->timer_ forMode:NSRunLoopCommonModes];
  }
}

void WindowDragSession::StopTicking() {
  pimpl_->ClearDraggedWindow();
  if (pimpl_->event_monitor_ != nil) {
    [NSEvent removeMonitor:pimpl_->event_monitor_];
    pimpl_->event_monitor_ = nil;
  }
  if (pimpl_->timer_ != nil) {
    [pimpl_->timer_ invalidate];
    pimpl_->timer_ = nil;
  }
  pimpl_->release_pending_ = false;
}

bool WindowDragSession::QueryPointer(Point& position, bool& primary_button_down) const {
  if ([NSScreen screens].count == 0) {
    return false;
  }
  CGPoint top_left = NSPointExt::topLeft([NSEvent mouseLocation]);
  position = {top_left.x, top_left.y};
  primary_button_down =
      !pimpl_->release_pending_ && ([NSEvent pressedMouseButtons] & (1 << 0)) != 0;
  return true;
}

void WindowDragSession::MoveWindow(Window& window, Point cursor_position) const {
  NSWindow* ns_window = (__bridge NSWindow*)window.GetNativeObject();
  if (!ns_window) {
    return;
  }
  // Keep constrainFrameRect:toScreen: bypassed while dragging so moving across
  // displays with different heights or DPI scales never clamps the window away
  // from the pointer.
  pimpl_->SetDraggedWindow(ns_window);
  const NSRect frame = [ns_window frame];
  const CGPoint top_left = {cursor_position.x - anchor_.x, cursor_position.y - anchor_.y};
  const NSPoint bottom_left = NSPointExt::bottomLeftForWindow(top_left, frame.size.height);
  [ns_window setFrame:NSMakeRect(bottom_left.x, bottom_left.y, frame.size.width, frame.size.height)
              display:YES];
}

}  // namespace nativeapi
