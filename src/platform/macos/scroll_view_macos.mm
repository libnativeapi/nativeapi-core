// ScrollView on AppKit (NSScrollView + flipped document view).

#include "../../scroll_view.h"

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/runtime.h>

#include <algorithm>
#include <functional>

#include "view_internal_macos.h"

@interface NativeApiScrollView : NSScrollView
@property(nonatomic, assign) BOOL horizontalScrollEnabled;
@property(nonatomic, assign) BOOL verticalScrollEnabled;
@end

@implementation NativeApiScrollView
- (void)scrollWheel:(NSEvent*)event {
  if (!self.horizontalScrollEnabled && !self.verticalScrollEnabled) {
    [[self nextResponder] scrollWheel:event];
    return;
  }
  const NSPoint before = self.contentView.bounds.origin;
  [super scrollWheel:event];
  NSPoint after = self.contentView.bounds.origin;
  bool clamp = false;
  if (!self.horizontalScrollEnabled && after.x != before.x) {
    after.x = before.x;
    clamp = true;
  }
  if (!self.verticalScrollEnabled && after.y != before.y) {
    after.y = before.y;
    clamp = true;
  }
  if (clamp) {
    [self.contentView scrollToPoint:after];
    [self reflectScrolledClipView:self.contentView];
  }
}
@end

@interface NativeApiScrollObserver : NSObject {
 @public
  __unsafe_unretained NSScrollView* scrollView;
  std::function<void(double, double)> callback;
}
- (void)boundsDidChange:(NSNotification*)notification;
@end

@implementation NativeApiScrollObserver
- (void)boundsDidChange:(NSNotification*)notification {
  (void)notification;
  NSScrollView* sv = scrollView;
  if (!sv || !callback) {
    return;
  }
  const NSPoint origin = sv.contentView.bounds.origin;
  auto cb = callback;
  cb(std::max(0.0, static_cast<double>(origin.x)), std::max(0.0, static_cast<double>(origin.y)));
}

- (void)dealloc {
  [[NSNotificationCenter defaultCenter] removeObserver:self];
#if !__has_feature(objc_arc)
  [super dealloc];
#endif
}
@end

namespace nativeapi {

namespace {

static const void* kScrollObserverKey = &kScrollObserverKey;

ViewInternal::NativeControl Adopt(NSView* view) {
  view.autoresizingMask = NSViewNotSizable;
#if !__has_feature(objc_arc)
  [view autorelease];
#endif
  return ViewInternal::NativeControl{(__bridge void*)view};
}

}  // namespace

namespace detail {

ViewInternal::NativeControl CreateNativeScrollView() {
  NativeApiScrollView* sv = [[NativeApiScrollView alloc] initWithFrame:NSZeroRect];
  sv.drawsBackground = NO;
  sv.borderType = NSNoBorder;
  sv.autohidesScrollers = YES;
  sv.horizontalScrollEnabled = NO;
  sv.verticalScrollEnabled = YES;
  sv.hasHorizontalScroller = NO;
  sv.hasVerticalScroller = YES;
  sv.contentView.postsBoundsChangedNotifications = NO;
  return Adopt(sv);
}

void AttachNativeScrollContent(ViewInternal::Impl& scroll_impl, ViewInternal::Impl& content_impl) {
  NSView* sv_view = scroll_impl.platform ? scroll_impl.platform->view : nil;
  NSView* content_view = content_impl.platform ? content_impl.platform->view : nil;
  if (![sv_view isKindOfClass:[NSScrollView class]] || !content_view) {
    return;
  }
  NSScrollView* sv = (NSScrollView*)sv_view;
  [sv setDocumentView:content_view];
}

void DetachNativeScrollContent(ViewInternal::Impl& scroll_impl, ViewInternal::Impl& content_impl) {
  NSView* sv_view = scroll_impl.platform ? scroll_impl.platform->view : nil;
  NSView* content_view = content_impl.platform ? content_impl.platform->view : nil;
  if (![sv_view isKindOfClass:[NSScrollView class]]) {
    return;
  }
  NSScrollView* sv = (NSScrollView*)sv_view;
  if (sv.documentView == content_view) {
    [sv setDocumentView:nil];
  }
}

void ApplyNativeScrollContentSize(ViewInternal::Impl& scroll_impl,
                                  ViewInternal::Impl& content_impl,
                                  Size size) {
  (void)scroll_impl;
  NSView* content_view = content_impl.platform ? content_impl.platform->view : nil;
  content_impl.frame = Rectangle{0.0, 0.0, size.width, size.height};
  content_impl.has_frame = true;
  if (content_view) {
    [content_view setFrame:NSMakeRect(0.0, 0.0, static_cast<CGFloat>(size.width),
                                      static_cast<CGFloat>(size.height))];
  }
}

void ApplyNativeScrollPolicy(ViewInternal::Impl& scroll_impl,
                             bool horizontal,
                             bool vertical,
                             bool show_indicators) {
  NSView* sv_view = scroll_impl.platform ? scroll_impl.platform->view : nil;
  if (![sv_view isKindOfClass:[NativeApiScrollView class]]) {
    return;
  }
  NativeApiScrollView* sv = (NativeApiScrollView*)sv_view;
  sv.horizontalScrollEnabled = horizontal ? YES : NO;
  sv.verticalScrollEnabled = vertical ? YES : NO;
  sv.hasHorizontalScroller = (horizontal && show_indicators) ? YES : NO;
  sv.hasVerticalScroller = (vertical && show_indicators) ? YES : NO;
}

void ApplyNativeScrollOffset(ViewInternal::Impl& scroll_impl, Point offset, bool animated) {
  NSView* sv_view = scroll_impl.platform ? scroll_impl.platform->view : nil;
  if (![sv_view isKindOfClass:[NSScrollView class]]) {
    return;
  }
  NSScrollView* sv = (NSScrollView*)sv_view;
  NSClipView* clip = sv.contentView;
  NSView* doc = sv.documentView;
  if (!clip) {
    return;
  }
  const double max_x = doc ? std::max(0.0, static_cast<double>(doc.frame.size.width -
                                                               clip.bounds.size.width))
                           : 0.0;
  const double max_y = doc ? std::max(0.0, static_cast<double>(doc.frame.size.height -
                                                               clip.bounds.size.height))
                           : 0.0;
  const NSPoint target = NSMakePoint(static_cast<CGFloat>(std::clamp(offset.x, 0.0, max_x)),
                                     static_cast<CGFloat>(std::clamp(offset.y, 0.0, max_y)));
  if (animated) {
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext* context) {
      context.allowsImplicitAnimation = YES;
      [[clip animator] setBoundsOrigin:target];
    }
                        completionHandler:nil];
  } else {
    [clip scrollToPoint:target];
    [sv reflectScrolledClipView:clip];
  }
}

Point ReadNativeScrollOffset(const ViewInternal::Impl& scroll_impl, Point fallback) {
  NSView* sv_view = scroll_impl.platform ? scroll_impl.platform->view : nil;
  if (![sv_view isKindOfClass:[NSScrollView class]]) {
    return fallback;
  }
  NSScrollView* sv = (NSScrollView*)sv_view;
  const NSPoint origin = sv.contentView.bounds.origin;
  return Point{std::max(0.0, static_cast<double>(origin.x)),
               std::max(0.0, static_cast<double>(origin.y))};
}

void HookNativeScrollView(ViewInternal::Impl& scroll_impl,
                          std::function<void(double, double)> on_scroll) {
  NSView* sv_view = scroll_impl.platform ? scroll_impl.platform->view : nil;
  if (![sv_view isKindOfClass:[NSScrollView class]]) {
    return;
  }
  NSScrollView* sv = (NSScrollView*)sv_view;
  NSClipView* clip = sv.contentView;
  if (!on_scroll) {
    if (auto* existing =
            (NativeApiScrollObserver*)objc_getAssociatedObject(sv, kScrollObserverKey)) {
      [[NSNotificationCenter defaultCenter] removeObserver:existing];
      existing->callback = {};
      objc_setAssociatedObject(sv, kScrollObserverKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    if (clip) {
      clip.postsBoundsChangedNotifications = NO;
    }
    return;
  }
  auto* observer = (NativeApiScrollObserver*)objc_getAssociatedObject(sv, kScrollObserverKey);
  if (!observer) {
    observer = [NativeApiScrollObserver new];
    observer->scrollView = sv;
    objc_setAssociatedObject(sv, kScrollObserverKey, observer, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    if (clip) {
      clip.postsBoundsChangedNotifications = YES;
      [[NSNotificationCenter defaultCenter] addObserver:observer
                                               selector:@selector(boundsDidChange:)
                                                   name:NSViewBoundsDidChangeNotification
                                                 object:clip];
    }
#if !__has_feature(objc_arc)
    [observer release];
#endif
  }
  observer->callback = std::move(on_scroll);
}

}  // namespace detail
}  // namespace nativeapi
