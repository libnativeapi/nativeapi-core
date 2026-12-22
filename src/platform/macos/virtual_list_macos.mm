// VirtualList on AppKit: NSScrollView viewport manager with O(viewport) slot recycling.

#include "../../virtual_list.h"

#import <Cocoa/Cocoa.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "view_internal_macos.h"

@interface NativeApiVirtualListDocumentView : NSView
@end

@implementation NativeApiVirtualListDocumentView
- (BOOL)isFlipped {
  return YES;
}
@end

@interface NativeApiVirtualListScrollView : NSScrollView
@property(nonatomic, assign) BOOL hitTestVisible;
@end

@implementation NativeApiVirtualListScrollView
- (instancetype)initWithFrame:(NSRect)frame {
  self = [super initWithFrame:frame];
  if (self) {
    _hitTestVisible = YES;
  }
  return self;
}

- (NSView*)hitTest:(NSPoint)point {
  if (!_hitTestVisible) {
    return nil;
  }
  return [super hitTest:point];
}
@end

@interface NativeApiVirtualListObserver : NSObject
@property(nonatomic, assign) void* owner;
@property(nonatomic, assign) void (*viewportCallback)(void*);
- (void)viewportChanged:(NSNotification*)note;
@end

@implementation NativeApiVirtualListObserver
- (void)viewportChanged:(NSNotification*)note {
  (void)note;
  if (_owner && _viewportCallback) {
    _viewportCallback(_owner);
  }
}
@end

namespace nativeapi {

namespace {

struct VirtualListMacHost {
  NativeApiVirtualListScrollView* scroll_view = nil;
  NativeApiVirtualListDocumentView* document_view = nil;
  NativeApiVirtualListObserver* observer = nil;
  bool syncing = false;
};

}  // namespace

View::NativeControl VirtualList::CreateNativeList() {
  NativeApiVirtualListScrollView* scroll =
      [[NativeApiVirtualListScrollView alloc] initWithFrame:NSZeroRect];
  scroll.autoresizingMask = NSViewNotSizable;
  scroll.drawsBackground = NO;
  scroll.borderType = NSNoBorder;
  scroll.hasVerticalScroller = YES;
  scroll.hasHorizontalScroller = NO;
  scroll.autohidesScrollers = YES;

  NativeApiVirtualListDocumentView* doc =
      [[NativeApiVirtualListDocumentView alloc] initWithFrame:NSZeroRect];
  scroll.documentView = doc;
  scroll.contentView.postsBoundsChangedNotifications = YES;
  scroll.postsFrameChangedNotifications = YES;
#if !__has_feature(objc_arc)
  [doc release];
  [scroll autorelease];
#endif
  return ViewInternal::NativeControl{(__bridge void*)scroll};
}

void VirtualList::AttachNativeList() {
  auto& impl = ViewInternal::Of(*this);
  if (!impl.platform ||
      ![impl.platform->view isKindOfClass:[NativeApiVirtualListScrollView class]]) {
    return;
  }
  auto* host = new VirtualListMacHost();
  host->scroll_view = (NativeApiVirtualListScrollView*)impl.platform->view;
  host->document_view = (NativeApiVirtualListDocumentView*)host->scroll_view.documentView;
  host->observer = [[NativeApiVirtualListObserver alloc] init];
  host->observer.owner = this;
  host->observer.viewportCallback = [](void* self_ptr) {
    auto* self = static_cast<VirtualList*>(self_ptr);
    if (!self || !self->state_) {
      return;
    }
    auto* h = static_cast<VirtualListMacHost*>(self->state_->platform_data);
    if (!h || !h->scroll_view || h->syncing) {
      return;
    }
    h->syncing = true;
    const NSRect vis = h->scroll_view.contentView.documentVisibleRect;
    const double ox = std::max<double>(0.0, vis.origin.x);
    const double oy = std::max<double>(0.0, vis.origin.y);
    const double offset = self->state_->vertical ? oy : ox;
    const double vp_main = self->state_->vertical ? vis.size.height : vis.size.width;
    const double vp_cross = self->state_->vertical ? vis.size.width : vis.size.height;
    self->NotifyScrolled(ox, oy);
    self->SyncViewportSlots(offset, vp_main, vp_cross);
    h->syncing = false;
  };
  NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
  [center addObserver:host->observer
             selector:@selector(viewportChanged:)
                 name:NSViewBoundsDidChangeNotification
               object:host->scroll_view.contentView];
  [center addObserver:host->observer
             selector:@selector(viewportChanged:)
                 name:NSViewFrameDidChangeNotification
               object:host->scroll_view];
  state_->platform_data = host;
}

void VirtualList::DetachNativeList() {
  auto* host = static_cast<VirtualListMacHost*>(state_ ? state_->platform_data : nullptr);
  if (host) {
    if (host->observer) {
      host->observer.owner = nullptr;
      host->observer.viewportCallback = nullptr;
      [[NSNotificationCenter defaultCenter] removeObserver:host->observer];
#if !__has_feature(objc_arc)
      [host->observer release];
#endif
      host->observer = nil;
    }
    delete host;
  }
  if (state_) {
    state_->platform_data = nullptr;
  }
}

void VirtualList::RefreshNativeList(bool reload_all) {
  auto* host = static_cast<VirtualListMacHost*>(state_ ? state_->platform_data : nullptr);
  if (!host || !host->scroll_view || !host->document_view) {
    return;
  }
  host->scroll_view.hasVerticalScroller = state_->vertical ? YES : NO;
  host->scroll_view.hasHorizontalScroller = state_->vertical ? NO : YES;

  const NSRect clip_bounds = host->scroll_view.contentView.bounds;
  const double total = TotalContentExtent();
  const NSSize doc_size =
      state_->vertical
          ? NSMakeSize(std::max<CGFloat>(clip_bounds.size.width, 0.0),
                       std::max<CGFloat>(static_cast<CGFloat>(total), clip_bounds.size.height))
          : NSMakeSize(std::max<CGFloat>(static_cast<CGFloat>(total), clip_bounds.size.width),
                       std::max<CGFloat>(clip_bounds.size.height, 0.0));
  if (!NSEqualSizes(host->document_view.frame.size, doc_size)) {
    [host->document_view setFrameSize:doc_size];
  }

  if (reload_all) {
    std::vector<int64_t> active_ids;
    for (const auto& [slot_id, record] : state_->slots) {
      if (record.active) {
        active_ids.push_back(slot_id);
      }
    }
    for (int64_t slot_id : active_ids) {
      auto it = state_->slots.find(slot_id);
      if (it == state_->slots.end()) {
        continue;
      }
      it->second.active = false;
      it->second.row_index = -1;
      NativePositionSlotView(slot_id, Rectangle{0.0, 0.0, 0.0, 0.0}, false);
      NotifyRecycleSlot(slot_id);
      state_->free_slots.push_back(slot_id);
    }
  }

  if (!host->syncing) {
    host->syncing = true;
    const NSRect vis = host->scroll_view.contentView.documentVisibleRect;
    const double offset = state_->vertical ? vis.origin.y : vis.origin.x;
    const double vp_main = state_->vertical ? vis.size.height : vis.size.width;
    const double vp_cross = state_->vertical ? vis.size.width : vis.size.height;
    SyncViewportSlots(offset, vp_main, vp_cross);
    host->syncing = false;
  }
}

void VirtualList::NativeAttachSlotView(int64_t slot_id,
                                       const std::shared_ptr<View>& content_view) {
  (void)slot_id;
  auto* host = static_cast<VirtualListMacHost*>(state_ ? state_->platform_data : nullptr);
  if (!host || !host->document_view || !content_view) {
    return;
  }
  auto& child_impl = ViewInternal::Of(*content_view);
  if (!child_impl.platform || !child_impl.platform->view) {
    return;
  }
  NSView* child = child_impl.platform->view;
  if (child.superview != host->document_view) {
    [child removeFromSuperview];
    [host->document_view addSubview:child];
  }
}

void VirtualList::NativeDetachSlotView(int64_t slot_id,
                                       const std::shared_ptr<View>& content_view) {
  (void)slot_id;
  if (!content_view) {
    return;
  }
  auto& child_impl = ViewInternal::Of(*content_view);
  if (child_impl.platform && child_impl.platform->view) {
    [child_impl.platform->view removeFromSuperview];
  }
}

void VirtualList::NativePositionSlotView(int64_t slot_id, Rectangle frame, bool visible) {
  auto it = state_->slots.find(slot_id);
  if (it == state_->slots.end() || !it->second.content_view) {
    return;
  }
  auto& child_impl = ViewInternal::Of(*it->second.content_view);
  if (!child_impl.platform || !child_impl.platform->view) {
    return;
  }
  NSView* child = child_impl.platform->view;
  child.hidden = visible ? NO : YES;
  if (visible) {
    it->second.content_view->SetFrame(frame);
  }
}

void VirtualList::NativeScrollToIndex(int index, double target_offset, bool animated) {
  (void)index;
  auto* host = static_cast<VirtualListMacHost*>(state_ ? state_->platform_data : nullptr);
  if (!host || !host->scroll_view || !host->document_view) {
    return;
  }
  const NSRect clip_bounds = host->scroll_view.contentView.bounds;
  const double total = TotalContentExtent();
  const double vp_main = state_->vertical ? clip_bounds.size.height : clip_bounds.size.width;
  const double max_offset = std::max(0.0, total - vp_main);
  const double clamped = std::clamp(target_offset, 0.0, max_offset);
  const NSPoint origin = state_->vertical
                             ? NSMakePoint(clip_bounds.origin.x, static_cast<CGFloat>(clamped))
                             : NSMakePoint(static_cast<CGFloat>(clamped), clip_bounds.origin.y);
  if (animated) {
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext* ctx) {
      ctx.allowsImplicitAnimation = YES;
      [host->scroll_view.contentView.animator setBoundsOrigin:origin];
    }];
  } else {
    [host->scroll_view.contentView scrollToPoint:origin];
    [host->scroll_view reflectScrolledClipView:host->scroll_view.contentView];
  }
  RefreshNativeList(/*reload_all=*/false);
}

Point VirtualList::NativeGetScrollOffset() const {
  auto* host = static_cast<VirtualListMacHost*>(state_ ? state_->platform_data : nullptr);
  if (host && host->scroll_view) {
    const NSRect vis = host->scroll_view.contentView.documentVisibleRect;
    return Point{std::max<double>(0.0, vis.origin.x), std::max<double>(0.0, vis.origin.y)};
  }
  return state_ ? state_->scroll_offset_point : Point{0.0, 0.0};
}

Rectangle VirtualList::NativeGetSlotFrame(int64_t slot_id) const {
  if (!state_) {
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  }
  auto it = state_->slots.find(slot_id);
  if (it == state_->slots.end() || !it->second.active || it->second.row_index < 0) {
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  }
  const Point scroll = NativeGetScrollOffset();
  const double pos = OffsetForRow(it->second.row_index);
  const double extent = ExtentForRow(it->second.row_index);
  return state_->vertical
             ? Rectangle{-scroll.x, pos - scroll.y, state_->viewport_cross, extent}
             : Rectangle{pos - scroll.x, -scroll.y, extent, state_->viewport_cross};
}

}  // namespace nativeapi
