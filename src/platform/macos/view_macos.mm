#include "../../view.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../../foundation/font_runtime_state.h"
#include "../../foundation/dispatcher.h"
#include "../../foundation/id_allocator.h"
#include "../../foundation/keyboard.h"
#if !defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURER) && !defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURE)
#include "../../screen_capturer.h"
#endif
#include "../../window.h"
#include "font_resolution_macos.h"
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
  auto* impl = bridge.impl;
  if (!impl || impl->destroying) return;
  auto keep_alive = impl->owner ? impl->owner->weak_from_this().lock() : nullptr;
  if (impl->platform) {
    impl->platform->becoming_focus = focused;
    impl->platform->resigning_focus = !focused;
  }
  if (focused) {
    impl->Emit(nativeapi::ViewFocusedEvent(impl->id));
  } else {
    impl->Emit(nativeapi::ViewBlurredEvent(impl->id));
  }
  impl->NotifyInteractionStateChanged();
  if (impl->platform) {
    impl->platform->becoming_focus = false;
    impl->platform->resigning_focus = false;
  }
}

void ReportControlFocus(nativeapi::ViewInternal::Impl* impl, bool focused) {
  if (!impl || impl->destroying || g_views_being_destroyed > 0) return;
  auto keep_alive = impl->owner ? impl->owner->weak_from_this().lock() : nullptr;
  if (impl->platform) {
    impl->platform->becoming_focus = focused;
    impl->platform->resigning_focus = !focused;
  }
  if (impl->listening_events) {
    if (focused) {
      impl->Emit(nativeapi::ViewFocusedEvent(impl->id));
    } else {
      impl->Emit(nativeapi::ViewBlurredEvent(impl->id));
    }
    impl->NotifyInteractionStateChanged();
  }
  if (impl->platform) {
    impl->platform->becoming_focus = false;
    impl->platform->resigning_focus = false;
  }
}

void NotifyControlInteractionState(nativeapi::ViewInternal::Impl* impl) {
  if (!impl || impl->destroying || g_views_being_destroyed > 0) return;
  impl->NotifyInteractionStateChanged();
}

void AttachControlImpl(NSView* view, nativeapi::ViewInternal::Impl* impl) {
  if ([view isKindOfClass:[NativeApiButton class]]) {
    ((NativeApiButton*)view).impl = impl;
  } else if ([view isKindOfClass:[NativeApiSwitch class]]) {
    ((NativeApiSwitch*)view).impl = impl;
  } else if ([view isKindOfClass:[NativeApiPopUpButton class]]) {
    ((NativeApiPopUpButton*)view).impl = impl;
  }
}

void ClearTrackedControlPressed(NSView* view) {
  if ([view isKindOfClass:[NativeApiSwitch class]]) {
    ((NativeApiSwitch*)view).trackingPressed = NO;
  } else if ([view isKindOfClass:[NativeApiPopUpButton class]]) {
    ((NativeApiPopUpButton*)view).trackingPressed = NO;
  }
}

bool IsPushButtonControl(NSView* view) {
  if (![view isKindOfClass:[NSButton class]]) return false;
  if ([view isKindOfClass:[NSPopUpButton class]]) return false;
  if ([view isKindOfClass:[NativeApiButton class]] && ((NativeApiButton*)view).isCheckbox) {
    return false;
  }
  return true;
}

bool IsControlEnabledForHover(NSView* view) {
  if ([view isKindOfClass:[NSControl class]]) {
    return ((NSControl*)view).isEnabled != NO;
  }
  return true;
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
  const BOOL flipped = (view.layer && view.layer.geometryFlipped) || view.isFlipped;
  const CGFloat direction = flipped ? 1.0 : -1.0;
  const CGFloat radians = static_cast<CGFloat>(rotation_degrees * M_PI / 180.0) * direction;
  CATransform3D t = CATransform3DMakeTranslation(cx, cy, 0.0);
  t = CATransform3DRotate(t, radians, 0.0, 0.0, 1.0);
  t = CATransform3DScale(t, static_cast<CGFloat>(scale_x),
                         static_cast<CGFloat>(scale_y), 1.0);
  t = CATransform3DTranslate(t, -cx, -cy, 0.0);
  return t;
}

}  // namespace

@implementation NativeApiButtonCell

- (void)setHighlighted:(BOOL)flag {
  const BOOL prev = self.isHighlighted;
  [super setHighlighted:flag];
  if (prev != self.isHighlighted) {
    NSView* cv = self.controlView;
    if ([cv isKindOfClass:[NativeApiButton class]]) {
      NotifyControlInteractionState(((NativeApiButton*)cv).impl);
    }
  }
}

@end

@implementation NativeApiButton

+ (Class)cellClass {
  return [NativeApiButtonCell class];
}

- (instancetype)initWithFrame:(NSRect)frameRect {
  if ((self = [super initWithFrame:frameRect])) {
    _hitTestVisible = YES;
  }
  return self;
}

#if !__has_feature(objc_arc)
- (void)dealloc {
  [_nativeCursor release];
  [super dealloc];
}
#endif

- (NSView*)hitTest:(NSPoint)point {
  return self.hitTestVisible ? [super hitTest:point] : nil;
}

- (BOOL)acceptsFirstResponder {
  return self.isEnabled && !self.isHiddenOrHasHiddenAncestor && self.hitTestVisible;
}

- (BOOL)becomeFirstResponder {
  BOOL became = [super becomeFirstResponder];
  if (became) ReportControlFocus(self.impl, true);
  return became;
}

- (BOOL)resignFirstResponder {
  BOOL resigned = [super resignFirstResponder];
  if (resigned) ReportControlFocus(self.impl, false);
  return resigned;
}

- (void)highlight:(BOOL)flag {
  [super highlight:flag];
  NotifyControlInteractionState(self.impl);
}

- (void)viewDidMoveToWindow {
  [super viewDidMoveToWindow];
  if (self.impl && !self.impl->destroying) {
    self.impl->SyncNativeWindowObservation();
  }
}

- (void)resetCursorRects {
  [super resetCursorRects];
  ApplyNativeCursorRect(self, self.nativeCursor, self.hitTestVisible);
}

@end

@implementation NativeApiSwitch

- (instancetype)initWithFrame:(NSRect)frameRect {
  if ((self = [super initWithFrame:frameRect])) {
    _hitTestVisible = YES;
    _trackingPressed = NO;
  }
  return self;
}

#if !__has_feature(objc_arc)
- (void)dealloc {
  [_nativeCursor release];
  [super dealloc];
}
#endif

- (NSView*)hitTest:(NSPoint)point {
  return self.hitTestVisible ? [super hitTest:point] : nil;
}

- (BOOL)acceptsFirstResponder {
  return self.isEnabled && !self.isHiddenOrHasHiddenAncestor && self.hitTestVisible;
}

- (BOOL)becomeFirstResponder {
  BOOL became = [super becomeFirstResponder];
  if (became) ReportControlFocus(self.impl, true);
  return became;
}

- (BOOL)resignFirstResponder {
  BOOL resigned = [super resignFirstResponder];
  if (resigned) ReportControlFocus(self.impl, false);
  return resigned;
}

- (void)setHighlighted:(BOOL)highlighted {
  [super setHighlighted:highlighted];
  NotifyControlInteractionState(self.impl);
}

- (void)mouseDown:(NSEvent*)event {
  if (!self.isEnabled || !self.hitTestVisible || self.isHiddenOrHasHiddenAncestor) {
    return;
  }
  auto* impl = self.impl;
  auto keep_alive = (impl && impl->owner) ? impl->owner->weak_from_this().lock() : nullptr;
  self.trackingPressed = YES;
  NotifyControlInteractionState(impl);

  NativeApiSwitch* sw = self;
  ::id drag_monitor = [NSEvent
      addLocalMonitorForEventsMatchingMask:(NSEventMaskLeftMouseDragged | NSEventMaskLeftMouseUp)
                                   handler:^NSEvent*(NSEvent* ev) {
                                     if (ev.type == NSEventTypeLeftMouseUp) {
                                       if (sw.trackingPressed) {
                                         sw.trackingPressed = NO;
                                         NotifyControlInteractionState(sw.impl);
                                       }
                                     } else if (ev.type == NSEventTypeLeftMouseDragged) {
                                       const NSPoint pt = [sw convertPoint:ev.locationInWindow
                                                                  fromView:nil];
                                       const BOOL inside = NSPointInRect(pt, sw.bounds) &&
                                                           sw.isEnabled &&
                                                           !sw.isHiddenOrHasHiddenAncestor;
                                       if (sw.trackingPressed != inside) {
                                         sw.trackingPressed = inside;
                                         NotifyControlInteractionState(sw.impl);
                                       }
                                     }
                                     return ev;
                                   }];
  [super mouseDown:event];
  if (drag_monitor) {
    [NSEvent removeMonitor:drag_monitor];
  }
  if (self.trackingPressed) {
    self.trackingPressed = NO;
    NotifyControlInteractionState(self.impl);
  }
}

- (void)viewDidMoveToWindow {
  [super viewDidMoveToWindow];
  if (self.impl && !self.impl->destroying) {
    self.impl->SyncNativeWindowObservation();
  }
}

- (void)resetCursorRects {
  [super resetCursorRects];
  ApplyNativeCursorRect(self, self.nativeCursor, self.hitTestVisible);
}

@end

@implementation NativeApiPopUpButtonCell

- (void)setHighlighted:(BOOL)flag {
  const BOOL prev = self.isHighlighted;
  [super setHighlighted:flag];
  if (prev != self.isHighlighted) {
    NSView* cv = self.controlView;
    if ([cv isKindOfClass:[NativeApiPopUpButton class]]) {
      NotifyControlInteractionState(((NativeApiPopUpButton*)cv).impl);
    }
  }
}

@end

@implementation NativeApiPopUpButton

+ (Class)cellClass {
  return [NativeApiPopUpButtonCell class];
}

- (instancetype)initWithFrame:(NSRect)frameRect pullsDown:(BOOL)flag {
  if ((self = [super initWithFrame:frameRect pullsDown:flag])) {
    _hitTestVisible = YES;
    _trackingPressed = NO;
  }
  return self;
}

#if !__has_feature(objc_arc)
- (void)dealloc {
  [_nativeCursor release];
  [super dealloc];
}
#endif

- (NSView*)hitTest:(NSPoint)point {
  return self.hitTestVisible ? [super hitTest:point] : nil;
}

- (BOOL)acceptsFirstResponder {
  return self.isEnabled && !self.isHiddenOrHasHiddenAncestor && self.hitTestVisible;
}

- (BOOL)becomeFirstResponder {
  BOOL became = [super becomeFirstResponder];
  if (became) ReportControlFocus(self.impl, true);
  return became;
}

- (BOOL)resignFirstResponder {
  BOOL resigned = [super resignFirstResponder];
  if (resigned) ReportControlFocus(self.impl, false);
  return resigned;
}

- (void)mouseDown:(NSEvent*)event {
  if (!self.isEnabled || !self.hitTestVisible || self.isHiddenOrHasHiddenAncestor) {
    return;
  }
  auto* impl = self.impl;
  auto keep_alive = (impl && impl->owner) ? impl->owner->weak_from_this().lock() : nullptr;
  self.trackingPressed = YES;
  NotifyControlInteractionState(impl);
  [super mouseDown:event];
  if (self.trackingPressed) {
    self.trackingPressed = NO;
    NotifyControlInteractionState(self.impl);
  }
}

- (void)viewDidMoveToWindow {
  [super viewDidMoveToWindow];
  if (self.impl && !self.impl->destroying) {
    self.impl->SyncNativeWindowObservation();
  }
}

- (void)resetCursorRects {
  [super resetCursorRects];
  ApplyNativeCursorRect(self, self.nativeCursor, self.hitTestVisible);
}

@end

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

@implementation NativeApiLabelCell

- (instancetype)initTextCell:(NSString*)string {
  if ((self = [super initTextCell:string])) {
    _verticalAlignment = nativeapi::TextVerticalAlignment::Top;
    _contentBorderInset = 0.0;
    _labelMaxLines = 0;
  }
  return self;
}

- (void)drawInteriorWithFrame:(NSRect)cellFrame inView:(NSView*)controlView {
  const CGFloat inset = MAX(0.0, self.contentBorderInset);
  const NSRect contentRect = NSInsetRect(cellFrame, inset, inset);
  if (contentRect.size.width <= 0.0 || contentRect.size.height <= 0.0) {
    return;
  }
  NSAttributedString* attrStr = self.attributedStringValue;
  if (!attrStr || attrStr.length == 0) {
    return;
  }
  NSInteger maxLines = self.labelMaxLines;
  if ([controlView isKindOfClass:[NSTextField class]]) {
    maxLines = ((NSTextField*)controlView).maximumNumberOfLines;
  }
  NSTextStorage* storage = [[NSTextStorage alloc] initWithAttributedString:attrStr];
  NSLayoutManager* lm = [[NSLayoutManager alloc] init];
  NSTextContainer* tc = [[NSTextContainer alloc]
      initWithContainerSize:NSMakeSize(contentRect.size.width, CGFLOAT_MAX)];
  tc.lineFragmentPadding = 0.0;
  tc.maximumNumberOfLines = maxLines > 0 ? static_cast<NSUInteger>(maxLines) : 0;
  tc.lineBreakMode = (self.truncatesLastVisibleLine && maxLines > 1 &&
                      self.lineBreakMode == NSLineBreakByWordWrapping)
                         ? NSLineBreakByTruncatingTail
                         : self.lineBreakMode;
  [lm addTextContainer:tc];
  [storage addLayoutManager:lm];
  [lm ensureLayoutForTextContainer:tc];

  const NSRange glyphRange = [lm glyphRangeForTextContainer:tc];
  if (glyphRange.length > 0) {
    const NSRect used = [lm usedRectForTextContainer:tc];
    CGFloat dy = 0.0;
    switch (self.verticalAlignment) {
      case nativeapi::TextVerticalAlignment::Center:
        dy = (contentRect.size.height - used.size.height) * 0.5;
        break;
      case nativeapi::TextVerticalAlignment::Bottom:
        dy = contentRect.size.height - used.size.height;
        break;
      case nativeapi::TextVerticalAlignment::Top:
      default:
        dy = 0.0;
        break;
    }
    const NSPoint drawOrigin = NSMakePoint(contentRect.origin.x, contentRect.origin.y + dy);
    [lm drawBackgroundForGlyphRange:glyphRange atPoint:drawOrigin];
    [lm drawGlyphsForGlyphRange:glyphRange atPoint:drawOrigin];
  }
#if !__has_feature(objc_arc)
  [tc release];
  [lm release];
  [storage release];
#endif
}

- (NSSize)cellSizeForBounds:(NSRect)rect {
  const CGFloat inset = MAX(0.0, self.contentBorderInset);
  NSAttributedString* attrStr = self.attributedStringValue;
  if (!attrStr || attrStr.length == 0) {
    return NSMakeSize(inset * 2.0, inset * 2.0);
  }
  const CGFloat availW = (rect.size.width > 0.0 && rect.size.width < 1e6)
                             ? MAX(0.0, rect.size.width - inset * 2.0)
                             : CGFLOAT_MAX;
  NSTextStorage* storage = [[NSTextStorage alloc] initWithAttributedString:attrStr];
  NSLayoutManager* lm = [[NSLayoutManager alloc] init];
  NSTextContainer* tc =
      [[NSTextContainer alloc] initWithContainerSize:NSMakeSize(availW, CGFLOAT_MAX)];
  tc.lineFragmentPadding = 0.0;
  tc.maximumNumberOfLines =
      self.labelMaxLines > 0 ? static_cast<NSUInteger>(self.labelMaxLines) : 0;
  tc.lineBreakMode = (self.truncatesLastVisibleLine && self.labelMaxLines > 1 &&
                      self.lineBreakMode == NSLineBreakByWordWrapping)
                         ? NSLineBreakByTruncatingTail
                         : self.lineBreakMode;
  [lm addTextContainer:tc];
  [storage addLayoutManager:lm];
  [lm ensureLayoutForTextContainer:tc];
  const NSRect used = [lm usedRectForTextContainer:tc];
#if !__has_feature(objc_arc)
  [tc release];
  [lm release];
  [storage release];
#endif
  return NSMakeSize(ceil(MAX(0.0, used.size.width)) + inset * 2.0,
                    ceil(MAX(0.0, used.size.height)) + inset * 2.0);
}

@end

@implementation NativeApiLabelField

+ (Class)cellClass {
  return [NativeApiLabelCell class];
}

- (instancetype)initWithFrame:(NSRect)frameRect {
  if ((self = [super initWithFrame:frameRect])) {
    _hitTestVisible = YES;
  }
  return self;
}

- (NSEdgeInsets)alignmentRectInsets {
  return NSEdgeInsetsZero;
}

- (NSView*)hitTest:(NSPoint)point {
  return self.hitTestVisible ? [super hitTest:point] : nil;
}

- (void)resetCursorRects {
  [super resetCursorRects];
  ApplyNativeCursorRect(self, self.nativeCursor, self.hitTestVisible);
}

- (id)accessibilityValue {
  if (self.fullText) {
    return self.fullText;
  }
  return [super accessibilityValue];
}

- (void)setFrameSize:(NSSize)newSize {
  const CGFloat prevWidth = self.frame.size.width;
  [super setFrameSize:newSize];
  if (!self.syncingDisplay && self.impl && self.impl->platform && self.impl->line_limit > 0 &&
      std::fabs(static_cast<double>(newSize.width - prevWidth)) > 0.25) {
    self.impl->platform->SyncLabelDisplay();
  }
}

#if !__has_feature(objc_arc)
- (void)dealloc {
  [_fullText release];
  [_nativeCursor release];
  [super dealloc];
}
#endif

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
    self.impl->Emit(nativeapi::ViewMouseEnteredEvent(self.impl->id));
  }
  self.impl->Emit(nativeapi::ViewPointerEvent(self.impl->id, kind, root_x, root_y, mods, 0));
  if (kind == nativeapi::ViewPointerEventKind::Enter) {
    self.impl->Emit(nativeapi::ViewMouseEnteredEvent(self.impl->id));
  } else if (kind == nativeapi::ViewPointerEventKind::Leave) {
    self.impl->Emit(nativeapi::ViewMouseExitedEvent(self.impl->id));
  }
}

- (void)mouseEntered:(NSEvent*)event {
  if (!self.impl || !self.impl->platform || !self.impl->platform->view) return;
  NSView* target = self.impl->platform->view;
  NSWindow* win = target.window;
  if (!win || !self.impl->hit_test_visible || target.isHiddenOrHasHiddenAncestor ||
      !IsControlEnabledForHover(target) || self.impl->platform->pointer_inside) {
    return;
  }
  self.impl->platform->pointer_inside = true;
  MacTrackHoverState(self.impl, true);
  [self emitTracking:event kind:nativeapi::ViewPointerEventKind::Enter window:win target:target];
  NotifyControlInteractionState(self.impl);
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
  NotifyControlInteractionState(self.impl);
}

- (void)mouseMoved:(NSEvent*)event {
  if (!self.impl || !self.impl->platform || !self.impl->platform->view) return;
  NSView* target = self.impl->platform->view;
  NSWindow* win = target.window;
  if (!win || !self.impl->hit_test_visible || target.isHiddenOrHasHiddenAncestor ||
      !IsControlEnabledForHover(target)) {
    return;
  }
  if (event && event.timestamp == self.impl->platform->last_move_timestamp) return;
  if (event) self.impl->platform->last_move_timestamp = event.timestamp;
  const bool was_inside = self.impl->platform->pointer_inside;
  [self emitTracking:event kind:nativeapi::ViewPointerEventKind::Move window:win target:target];
  if (!was_inside && self.impl && self.impl->platform && self.impl->platform->pointer_inside) {
    NotifyControlInteractionState(self.impl);
  }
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
  uint64_t font_epoch = 0;
  CFTypeRef storage = nullptr;
  CFTypeRef layout_manager = nullptr;
  CFTypeRef container = nullptr;
  CFTypeRef paragraph = nullptr;
  CFTypeRef attrs = nullptr;
  std::unordered_map<MacFontKey, CFTypeRef, MacFontKeyHash> fonts;

  void ClearFonts() {
    for (auto& [k, f] : fonts) {
      if (f) CFRelease(f);
    }
    fonts.clear();
  }

  ~MacTextKitCache() {
    ClearFonts();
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

NSFont* ResolveMeasureFont(const TextMeasureOptions& options) {
  return ResolveMacFont(options.font_family, options.font_size, options.font_weight,
                        options.italic);
}

}  // namespace

NSFont* ResolveMacFont(const std::string& family,
                       double font_size,
                       int font_weight,
                       bool italic) {
  const CGFloat size = (std::isfinite(font_size) && font_size > 0.0)
                           ? static_cast<CGFloat>(font_size)
                           : [NSFont systemFontSize];
  const int norm_weight = font_weight > 0 ? std::clamp(font_weight, 100, 900) : 400;
  auto& cache = ThreadMacTextKitCache();
  const uint64_t current_epoch = detail::GetFontCacheEpoch();
  if (cache.font_epoch != current_epoch) {
    cache.ClearFonts();
    cache.font_epoch = current_epoch;
  }
  MacFontKey key{family, static_cast<int64_t>(std::llround(size * 1000.0)), norm_weight, italic};
  if (auto it = cache.fonts.find(key); it != cache.fonts.end()) {
    return (__bridge NSFont*)it->second;
  }

  macos_font::ResolvedMacFont resolved =
      macos_font::ResolveMacFont(family, static_cast<double>(size), norm_weight, italic);
  NSFont* font = resolved.font;
  if (font) {
    if (cache.fonts.size() >= MacTextKitCache::kMaxFonts) {
      cache.ClearFonts();
    }
    cache.fonts.emplace(std::move(key), RetainObjC(font));
  }
  return font;
}

NSAttributedString* BuildMacRunsAttributedString(const std::vector<TextRun>& runs,
                                                 const TextLayoutOptions& options,
                                                 NSColor* default_color,
                                                 bool allow_alignment) {
  NSMutableParagraphStyle* paragraph = [[NSMutableParagraphStyle alloc] init];
  paragraph.alignment =
      allow_alignment ? ToNSTextAlignment(options.text_alignment) : NSTextAlignmentLeft;
  paragraph.lineBreakMode =
      (options.line_limit == 1 && options.max_width > 0.0)
          ? NSLineBreakByTruncatingTail
          : (options.max_width > 0.0 ? NSLineBreakByWordWrapping : NSLineBreakByClipping);
  paragraph.lineSpacing = static_cast<CGFloat>(options.line_spacing);
  if (options.line_height > 0.0) {
    paragraph.minimumLineHeight = static_cast<CGFloat>(options.line_height);
    paragraph.maximumLineHeight = static_cast<CGFloat>(options.line_height);
  }

  NSMutableAttributedString* full = [[NSMutableAttributedString alloc] init];
  for (const auto& run : runs) {
    if (run.text.empty()) {
      continue;
    }
    NSString* ns_text = [NSString stringWithUTF8String:run.text.c_str()];
    if (!ns_text || ns_text.length == 0) {
      continue;
    }
    const std::string& eff_family =
        !run.font_family.empty() ? run.font_family : options.font_family;
    const double eff_size = run.font_size > 0.0 ? run.font_size : options.font_size;
    const int eff_weight = run.font_weight > 0 ? run.font_weight : options.font_weight;
    const bool eff_italic = run.italic || options.italic;
    NSFont* run_font = ResolveMacFont(eff_family, eff_size, eff_weight, eff_italic);

    NSMutableDictionary* attrs = [NSMutableDictionary dictionaryWithCapacity:7];
    if (run_font) {
      attrs[NSFontAttributeName] = run_font;
    }
    if (run.has_foreground) {
      attrs[NSForegroundColorAttributeName] = ToNSColor(run.foreground);
    } else if (default_color) {
      attrs[NSForegroundColorAttributeName] = default_color;
    }
    attrs[NSParagraphStyleAttributeName] = paragraph;
    if (run.underline) {
      attrs[NSUnderlineStyleAttributeName] = @(NSUnderlineStyleSingle);
    }
    if (run.strikethrough) {
      attrs[NSStrikethroughStyleAttributeName] = @(NSUnderlineStyleSingle);
    }
    const double eff_tracking = run.tracking != 0.0 ? run.tracking : options.tracking;
    if (eff_tracking != 0.0) {
      attrs[NSKernAttributeName] = @(eff_tracking);
    }
    if (eff_italic && run_font &&
        (run_font.fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic) == 0) {
      attrs[NSObliquenessAttributeName] = @(0.2);
    }
    NSAttributedString* piece =
        [[NSAttributedString alloc] initWithString:ns_text attributes:attrs];
    [full appendAttributedString:piece];
#if !__has_feature(objc_arc)
    [piece release];
#endif
  }
#if !__has_feature(objc_arc)
  [paragraph release];
  [full autorelease];
#endif
  return full;
}

TextLayoutMetrics MeasureMacAttributedStringLayout(NSAttributedString* attr_str,
                                                   double max_width,
                                                   int line_limit,
                                                   double scale_factor,
                                                   bool preserve_horizontal_origin) {
  TextLayoutMetrics out{};
  out.valid = true;
  out.backend = ViewBackend::Native;
  double eff_scale = scale_factor;
  if (eff_scale <= 0.0) {
    NSScreen* screen = [NSScreen mainScreen];
    eff_scale = screen ? static_cast<double>(screen.backingScaleFactor) : 1.0;
  }
  out.scale_factor = eff_scale > 0.0 ? eff_scale : 1.0;

  if (!attr_str || attr_str.length == 0) {
    return out;
  }

  NSTextStorage* storage = [[NSTextStorage alloc] initWithAttributedString:attr_str];
  NSLayoutManager* lm = [[NSLayoutManager alloc] init];
  const CGFloat container_width =
      max_width > 0.0 ? static_cast<CGFloat>(max_width) : CGFLOAT_MAX;
  NSTextContainer* tc =
      [[NSTextContainer alloc] initWithContainerSize:NSMakeSize(container_width, CGFLOAT_MAX)];
  tc.lineFragmentPadding = 0.0;
  tc.maximumNumberOfLines = line_limit > 0 ? static_cast<NSUInteger>(line_limit) : 0;
  tc.lineBreakMode =
      (line_limit == 1 && max_width > 0.0)
          ? NSLineBreakByTruncatingTail
          : (max_width > 0.0 ? NSLineBreakByWordWrapping : NSLineBreakByClipping);
  [lm addTextContainer:tc];
  [storage addLayoutManager:lm];
  [lm ensureLayoutForTextContainer:tc];

  const NSRange glyphRange = [lm glyphRangeForTextContainer:tc];
  if (glyphRange.length == 0) {
#if !__has_feature(objc_arc)
    [tc release];
    [lm release];
    [storage release];
#endif
    return out;
  }

  __block int line_count = 0;
  __block double first_baseline = 0.0;
  __block double last_baseline = 0.0;
  __block bool has_ink = false;
  __block double ink_min_x = 0.0;
  __block double ink_min_y = 0.0;
  __block double ink_max_x = 0.0;
  __block double ink_max_y = 0.0;

  [lm enumerateLineFragmentsForGlyphRange:glyphRange
                               usingBlock:^(NSRect rect, NSRect usedRect, NSTextContainer*,
                                            NSRange lineGlyphRange, BOOL*) {
                                 if (lineGlyphRange.length == 0) {
                                   return;
                                 }
                                 const NSPoint glyphLoc =
                                     [lm locationForGlyphAtIndex:lineGlyphRange.location];
                                 const double baseline_y = static_cast<double>(rect.origin.y) +
                                                           static_cast<double>(glyphLoc.y);
                                 if (line_count == 0) {
                                   first_baseline = baseline_y;
                                 }
                                 last_baseline = baseline_y;
                                 ++line_count;

                                 NSRange charRange =
                                     [lm characterRangeForGlyphRange:lineGlyphRange
                                                    actualGlyphRange:NULL];
                                 NSString* raw = storage.string;
                                 while (charRange.length > 0) {
                                   const unichar ch =
                                       [raw characterAtIndex:charRange.location + charRange.length - 1];
                                   if (ch == '\n' || ch == '\r') {
                                     --charRange.length;
                                   } else {
                                     break;
                                   }
                                 }
                                 if (charRange.length > 0) {
                                   NSAttributedString* lineSub =
                                       [storage attributedSubstringFromRange:charRange];
                                   CTLineRef ctLine = CTLineCreateWithAttributedString(
                                       (__bridge CFAttributedStringRef)lineSub);
                                   if (ctLine) {
                                     const CGRect pathBounds = CTLineGetBoundsWithOptions(
                                         ctLine, kCTLineBoundsUseGlyphPathBounds);
                                     CFRelease(ctLine);
                                     if (!CGRectIsEmpty(pathBounds) && pathBounds.size.width > 0.0 &&
                                         pathBounds.size.height > 0.0) {
                                       const double ix0 = static_cast<double>(usedRect.origin.x) +
                                                          static_cast<double>(pathBounds.origin.x);
                                       const double ix1 =
                                           ix0 + static_cast<double>(pathBounds.size.width);
                                       const double iy0 =
                                           baseline_y -
                                           static_cast<double>(pathBounds.origin.y +
                                                               pathBounds.size.height);
                                       const double iy1 =
                                           baseline_y - static_cast<double>(pathBounds.origin.y);
                                       if (!has_ink) {
                                         ink_min_x = ix0;
                                         ink_max_x = ix1;
                                         ink_min_y = iy0;
                                         ink_max_y = iy1;
                                         has_ink = true;
                                       } else {
                                         ink_min_x = std::min(ink_min_x, ix0);
                                         ink_max_x = std::max(ink_max_x, ix1);
                                         ink_min_y = std::min(ink_min_y, iy0);
                                         ink_max_y = std::max(ink_max_y, iy1);
                                       }
                                     }
                                   }
                                 }
                               }];

  const NSRect totalUsed = [lm usedRectForTextContainer:tc];
  const double shift_x =
      preserve_horizontal_origin ? 0.0 : static_cast<double>(totalUsed.origin.x);
  const double shift_y = static_cast<double>(totalUsed.origin.y);

  out.line_count = line_count;
  out.size = Size{std::max(0.0, static_cast<double>(totalUsed.size.width)),
                  std::max(0.0, static_cast<double>(totalUsed.size.height))};
  out.logical_bounds = Rectangle{static_cast<double>(totalUsed.origin.x) - shift_x, 0.0,
                                 out.size.width, out.size.height};
  out.first_baseline = line_count > 0 ? (first_baseline - shift_y) : 0.0;
  out.last_baseline = line_count > 0 ? (last_baseline - shift_y) : 0.0;
  if (has_ink) {
    out.ink_bounds = Rectangle{ink_min_x - shift_x, ink_min_y - shift_y,
                               std::max(0.0, ink_max_x - ink_min_x),
                               std::max(0.0, ink_max_y - ink_min_y)};
    out.clip_margins = EdgeInsets{
        std::max(0.0, out.logical_bounds.y - out.ink_bounds.y),
        std::max(0.0, (out.ink_bounds.x + out.ink_bounds.width) -
                          (out.logical_bounds.x + out.logical_bounds.width)),
        std::max(0.0, (out.ink_bounds.y + out.ink_bounds.height) -
                          (out.logical_bounds.y + out.logical_bounds.height)),
        std::max(0.0, out.logical_bounds.x - out.ink_bounds.x),
    };
  } else {
    out.ink_bounds = Rectangle{out.logical_bounds.x, out.logical_bounds.y, 0.0, 0.0};
    out.clip_margins = EdgeInsets{0.0, 0.0, 0.0, 0.0};
  }

#if !__has_feature(objc_arc)
  [tc release];
  [lm release];
  [storage release];
#endif
  return out;
}

TextLayoutMetrics View::Impl::MeasureNativeTextLayout(const std::string& text,
                                                      const TextLayoutOptions& options) {
  @autoreleasepool {
    if (text.empty()) {
      return MeasureMacAttributedStringLayout(nil, options.max_width, options.line_limit,
                                              options.scale_factor, false);
    }
    TextRun run;
    run.text = text;
    run.font_family = options.font_family;
    run.font_size = options.font_size;
    run.font_weight = options.font_weight;
    run.italic = options.italic;
    run.tracking = options.tracking;
    const bool align_in_width = options.max_width > 0.0;
    NSAttributedString* attr =
        BuildMacRunsAttributedString({run}, options, nil, align_in_width);
    return MeasureMacAttributedStringLayout(attr, options.max_width, options.line_limit,
                                            options.scale_factor, align_in_width);
  }
}

TextLayoutMetrics View::Impl::MeasureNativeTextRunsLayout(const std::vector<TextRun>& runs,
                                                          const TextLayoutOptions& options) {
  @autoreleasepool {
    const bool align_in_width = options.max_width > 0.0;
    NSAttributedString* attr =
        BuildMacRunsAttributedString(runs, options, nil, align_in_width);
    return MeasureMacAttributedStringLayout(attr, options.max_width, options.line_limit,
                                            options.scale_factor, align_in_width);
  }
}

namespace {

NSLineBreakMode ToMacTruncationLineBreakMode(TextTruncationMode mode) {
  switch (NormalizeTextTruncationMode(mode)) {
    case TextTruncationMode::Head:
      return NSLineBreakByTruncatingHead;
    case TextTruncationMode::Middle:
      return NSLineBreakByTruncatingMiddle;
    case TextTruncationMode::None:
      return NSLineBreakByClipping;
    case TextTruncationMode::Tail:
    default:
      return NSLineBreakByTruncatingTail;
  }
}

}  // namespace

Size View::Impl::MeasureNativeText(const std::string& text, const TextMeasureOptions& options) {
  if (options.line_limit <= 0) {
    const auto metrics = MeasureNativeTextMetrics(text, options);
    return metrics.valid ? metrics.measured_size : MeasureTextFallback(text, options);
  }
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
    const TextTruncationMode mode = NormalizeTextTruncationMode(options.truncation_mode);
    const bool has_nl = TextContainsNewline(text);

    auto layout_with = [&](NSString* str, CGFloat width, NSUInteger max_lines,
                           NSLineBreakMode break_mode) -> NSRect {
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
      container.containerSize = NSMakeSize(width, CGFLOAT_MAX);
      container.maximumNumberOfLines = max_lines;
      container.lineBreakMode = break_mode;

      [storage beginEditing];
      [storage replaceCharactersInRange:NSMakeRange(0, storage.length) withString:str];
      [storage setAttributes:attrs range:NSMakeRange(0, storage.length)];
      [storage endEditing];
      [layout_manager ensureLayoutForTextContainer:container];
      return [layout_manager usedRectForTextContainer:container];
    };

    const CGFloat container_width =
        options.max_width > 0.0 ? static_cast<CGFloat>(options.max_width) : CGFLOAT_MAX;

    if (options.line_limit <= 0) {
      const NSLineBreakMode break_mode =
          options.max_width > 0.0 ? NSLineBreakByWordWrapping : NSLineBreakByClipping;
      const NSRect used = layout_with(ns_text, container_width, 0, break_mode);
      return Size{std::max(0.0, static_cast<double>(used.size.width)),
                  std::max(0.0, static_cast<double>(used.size.height))};
    }

    if (options.line_limit == 1 && options.max_width > 0.0 && !has_nl) {
      const NSLineBreakMode break_mode = ToMacTruncationLineBreakMode(mode);
      const NSRect used = layout_with(ns_text, container_width, 1, break_mode);
      double w = std::max(0.0, static_cast<double>(used.size.width));
      if (w > options.max_width) w = options.max_width;
      return Size{w, std::max(0.0, static_cast<double>(used.size.height))};
    }

    // Multi-line or explicit-newline with line_limit > 0: check whether the
    // full text already fits within line_limit lines without overflowing.
    const NSLineBreakMode wrap_mode =
        options.max_width > 0.0 ? NSLineBreakByWordWrapping : NSLineBreakByClipping;
    const NSRect full_used = layout_with(ns_text, container_width, 0, wrap_mode);
    NSUInteger line_count = 0;
    const NSUInteger glyph_count = layout_manager.numberOfGlyphs;
    NSUInteger glyph_index = 0;
    while (glyph_index < glyph_count) {
      NSRange line_range = NSMakeRange(0, 0);
      [layout_manager lineFragmentRectForGlyphAtIndex:glyph_index effectiveRange:&line_range];
      ++line_count;
      glyph_index = NSMaxRange(line_range);
      if (line_count > static_cast<NSUInteger>(options.line_limit)) {
        break;
      }
    }
    if (line_count <= static_cast<NSUInteger>(options.line_limit)) {
      return Size{std::max(0.0, static_cast<double>(full_used.size.width)),
                  std::max(0.0, static_cast<double>(full_used.size.height))};
    }

    auto measure_single_line = [&](const std::string& candidate) -> double {
      if (candidate.empty()) return 0.0;
      NSString* s = [NSString stringWithUTF8String:candidate.c_str()];
      if (!s || s.length == 0) return 0.0;
      const NSRect r = layout_with(s, CGFLOAT_MAX, 0, NSLineBreakByClipping);
      return std::max(0.0, static_cast<double>(r.size.width));
    };
    const auto truncated = TruncateMultilineUtf8(text, options.max_width, options.line_limit, mode,
                                                 measure_single_line);
    NSString* trunc_ns = [NSString stringWithUTF8String:truncated.text.c_str()] ?: @"";
    if (trunc_ns.length == 0) {
      const NSRect line_rect = layout_with(@" ", CGFLOAT_MAX, 1, NSLineBreakByClipping);
      return Size{0.0, std::max(0.0, static_cast<double>(line_rect.size.height))};
    }
    const NSRect used =
        layout_with(trunc_ns, container_width, static_cast<NSUInteger>(options.line_limit),
                    options.line_limit == 1 ? NSLineBreakByClipping : wrap_mode);
    double w = std::max(0.0, static_cast<double>(used.size.width));
    if (options.max_width > 0.0 && w > options.max_width) {
      w = options.max_width;
    }
    return Size{w, std::max(0.0, static_cast<double>(used.size.height))};
  }
}

TextMetrics View::Impl::MeasureNativeTextMetrics(const std::string& text,
                                                 const TextMeasureOptions& options) {
  @autoreleasepool {
    TextMetrics metrics{};
    metrics.backend = ViewBackend::Native;
    if (text.empty()) {
      metrics.valid = true;
      metrics.ink_source = TextInkMetricsSource::NativeGlyphBounds;
      FinalizeTextMetrics(metrics, EdgeInsets{0.0, 0.0, 0.0, 0.0});
      return metrics;
    }

    NSString* ns_text = [NSString stringWithUTF8String:text.c_str()];
    if (!ns_text) {
      return metrics;
    }
    if (ns_text.length == 0) {
      metrics.valid = true;
      metrics.ink_source = TextInkMetricsSource::NativeGlyphBounds;
      FinalizeTextMetrics(metrics, EdgeInsets{0.0, 0.0, 0.0, 0.0});
      return metrics;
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

    const bool synthetic_oblique =
        options.italic && font &&
        (font.fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic) == 0;

    [attrs removeAllObjects];
    if (font) {
      attrs[NSFontAttributeName] = font;
    }
    attrs[NSParagraphStyleAttributeName] = paragraph;
    if (options.tracking != 0.0) {
      attrs[NSKernAttributeName] = @(options.tracking);
    }
    if (synthetic_oblique) {
      attrs[NSObliquenessAttributeName] = @(0.2);
    }

    const CGFloat container_width =
        options.max_width > 0.0 ? static_cast<CGFloat>(options.max_width) : CGFLOAT_MAX;
    container.containerSize = NSMakeSize(container_width, CGFLOAT_MAX);
    container.maximumNumberOfLines =
        options.line_limit > 0 ? static_cast<NSUInteger>(options.line_limit) : 0;
    container.lineBreakMode = options.line_limit > 0
        ? ToMacTruncationLineBreakMode(NormalizeTextTruncationMode(options.truncation_mode))
        : break_mode;

    [storage beginEditing];
    [storage replaceCharactersInRange:NSMakeRange(0, storage.length) withString:ns_text];
    [storage setAttributes:attrs range:NSMakeRange(0, storage.length)];
    [storage endEditing];
    [layout_manager ensureLayoutForTextContainer:container];

    const NSRect used = [layout_manager usedRectForTextContainer:container];
    const double origin_x = static_cast<double>(used.origin.x);
    const double origin_y = static_cast<double>(used.origin.y);
    const double layout_w = std::max(0.0, static_cast<double>(used.size.width));
    const double layout_h = std::max(0.0, static_cast<double>(used.size.height));

    NSMutableDictionary* ct_attrs = [NSMutableDictionary dictionaryWithCapacity:3];
    CTFontRef sheared_ct_font = nullptr;
    if (font) {
      if (synthetic_oblique) {
        const CGAffineTransform shear = CGAffineTransformMake(1.0, 0.0, 0.2, 1.0, 0.0, 0.0);
        sheared_ct_font =
            CTFontCreateCopyWithAttributes((__bridge CTFontRef)font, 0.0, &shear, nullptr);
      }
      ct_attrs[(__bridge NSString*)kCTFontAttributeName] =
          sheared_ct_font ? (__bridge NSObject*)sheared_ct_font : (NSObject*)font;
    }
    if (options.tracking != 0.0) {
      ct_attrs[(__bridge NSString*)kCTKernAttributeName] = @(options.tracking);
    }

    const NSRange laid_glyphs = [layout_manager glyphRangeForTextContainer:container];
    const NSUInteger total_glyphs = layout_manager.numberOfGlyphs;
    __block bool truncated = (options.line_limit > 0 && NSMaxRange(laid_glyphs) < total_glyphs);
    __block int line_count = 0;
    __block double first_baseline = 0.0;
    __block double last_baseline = 0.0;
    bool has_ink = false;
    double ink_min_x = 0.0;
    double ink_min_y = 0.0;
    double ink_max_x = 0.0;
    double ink_max_y = 0.0;

    auto union_ink = [&](double l, double t, double r, double b) {
      if (r <= l || b <= t) {
        return;
      }
      if (!has_ink) {
        ink_min_x = l;
        ink_min_y = t;
        ink_max_x = r;
        ink_max_y = b;
        has_ink = true;
      } else {
        ink_min_x = std::min(ink_min_x, l);
        ink_min_y = std::min(ink_min_y, t);
        ink_max_x = std::max(ink_max_x, r);
        ink_max_y = std::max(ink_max_y, b);
      }
    };

    if (laid_glyphs.length > 0) {
      [layout_manager
          enumerateLineFragmentsForGlyphRange:laid_glyphs
                                   usingBlock:^(NSRect rect,
                                                NSRect /*usedRect*/,
                                                NSTextContainer* /*tc*/,
                                                NSRange glyphRange,
                                                BOOL* /*stop*/) {
            if (glyphRange.length == 0) {
              return;
            }
            const NSRange trunc_range =
                [layout_manager truncatedGlyphRangeInLineFragmentForGlyphAtIndex:glyphRange.location];
            if (trunc_range.location != NSNotFound && trunc_range.length > 0) {
              truncated = true;
            }

            const NSPoint first_loc = [layout_manager locationForGlyphAtIndex:glyphRange.location];
            const double line_x = static_cast<double>(rect.origin.x) - origin_x;
            const double line_baseline_y =
                (static_cast<double>(rect.origin.y) - origin_y) + static_cast<double>(first_loc.y);
            if (line_count == 0) {
              first_baseline = line_baseline_y;
            }
            last_baseline = line_baseline_y;
            ++line_count;

            const NSRange char_range =
                [layout_manager characterRangeForGlyphRange:glyphRange actualGlyphRange:nullptr];
            if (char_range.location == NSNotFound || char_range.length == 0) {
              return;
            }
            NSString* line_str = [ns_text substringWithRange:char_range];
            while (line_str.length > 0) {
              const unichar ch = [line_str characterAtIndex:line_str.length - 1];
              if (ch == '\n' || ch == '\r' || ch == 0x2028 || ch == 0x2029) {
                line_str = [line_str substringToIndex:line_str.length - 1];
              } else {
                break;
              }
            }
            if (line_str.length == 0) {
              return;
            }

            NSAttributedString* line_attr =
                [[NSAttributedString alloc] initWithString:line_str attributes:ct_attrs];
            CTLineRef ct_line =
                CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)line_attr);
#if !__has_feature(objc_arc)
            [line_attr release];
#endif
            if (!ct_line) {
              return;
            }

            if (synthetic_oblique) {
              CFArrayRef runs = CTLineGetGlyphRuns(ct_line);
              const CFIndex run_count = runs ? CFArrayGetCount(runs) : 0;
              for (CFIndex ri = 0; ri < run_count; ++ri) {
                CTRunRef run = static_cast<CTRunRef>(CFArrayGetValueAtIndex(runs, ri));
                if (!run) continue;
                const CFIndex glyph_count = CTRunGetGlyphCount(run);
                if (glyph_count <= 0) continue;
                CFDictionaryRef run_attrs = CTRunGetAttributes(run);
                CTFontRef run_font =
                    run_attrs ? static_cast<CTFontRef>(
                                    CFDictionaryGetValue(run_attrs, kCTFontAttributeName))
                              : nullptr;
                if (!run_font) continue;
                std::vector<CGGlyph> glyphs(static_cast<size_t>(glyph_count));
                std::vector<CGPoint> positions(static_cast<size_t>(glyph_count));
                std::vector<CGRect> bboxes(static_cast<size_t>(glyph_count));
                CTRunGetGlyphs(run, CFRangeMake(0, glyph_count), glyphs.data());
                CTRunGetPositions(run, CFRangeMake(0, glyph_count), positions.data());
                CTFontGetBoundingRectsForGlyphs(run_font, kCTFontOrientationDefault, glyphs.data(),
                                                bboxes.data(), glyph_count);
                const CGAffineTransform mat = CTFontGetMatrix(run_font);
                const bool needs_shear = std::fabs(static_cast<double>(mat.c)) < 1e-4;
                for (CFIndex gi = 0; gi < glyph_count; ++gi) {
                  const CGRect& gb = bboxes[static_cast<size_t>(gi)];
                  if (CGRectIsNull(gb) || CGRectIsEmpty(gb) || gb.size.width <= 0.0 ||
                      gb.size.height <= 0.0) {
                    continue;
                  }
                  const double px =
                      line_x + static_cast<double>(positions[static_cast<size_t>(gi)].x);
                  const double py =
                      line_baseline_y - static_cast<double>(positions[static_cast<size_t>(gi)].y);
                  double l = px + static_cast<double>(gb.origin.x);
                  double r = l + static_cast<double>(gb.size.width);
                  const double y_bot = static_cast<double>(gb.origin.y);
                  const double y_top = y_bot + static_cast<double>(gb.size.height);
                  if (needs_shear) {
                    l += std::min(y_bot, y_top) * 0.2;
                    r += std::max(y_bot, y_top) * 0.2;
                  }
                  union_ink(l, py - y_top, r, py - y_bot);
                }
              }
            } else {
              const CGRect path_bounds =
                  CTLineGetBoundsWithOptions(ct_line, kCTLineBoundsUseGlyphPathBounds);
              if (!CGRectIsNull(path_bounds) && !CGRectIsEmpty(path_bounds) &&
                  path_bounds.size.width > 0.0 && path_bounds.size.height > 0.0) {
                const double l = line_x + static_cast<double>(path_bounds.origin.x);
                const double r = l + static_cast<double>(path_bounds.size.width);
                const double t = line_baseline_y -
                                 static_cast<double>(path_bounds.origin.y + path_bounds.size.height);
                const double b = line_baseline_y - static_cast<double>(path_bounds.origin.y);
                union_ink(l, t, r, b);
              }
            }
            CFRelease(ct_line);
          }];
    }

    const NSRect extra_rect = layout_manager.extraLineFragmentRect;
    if (!NSIsEmptyRect(extra_rect)) {
      const double ascent =
          font ? std::max(0.0, static_cast<double>(CTFontGetAscent((__bridge CTFontRef)font)))
               : 0.0;
      const double extra_bl = (static_cast<double>(extra_rect.origin.y) - origin_y) + ascent;
      if (line_count == 0) {
        first_baseline = extra_bl;
      }
      last_baseline = extra_bl;
      ++line_count;
    }

    if (sheared_ct_font) {
      CFRelease(sheared_ct_font);
    }

    metrics.valid = true;
    metrics.ink_source = TextInkMetricsSource::NativeGlyphBounds;
    metrics.has_ink = has_ink;
    metrics.is_truncated = truncated;
    metrics.line_count = line_count;
    metrics.first_baseline = first_baseline;
    metrics.last_baseline = last_baseline;
    metrics.layout_bounds = Rectangle{0.0, 0.0, layout_w, layout_h};
    if (has_ink) {
      metrics.ink_bounds = Rectangle{ink_min_x, ink_min_y, ink_max_x - ink_min_x,
                                     ink_max_y - ink_min_y};
    }
    metrics.measured_size = Size{layout_w, layout_h};
    FinalizeTextMetrics(metrics, EdgeInsets{0.0, 0.0, 0.0, 0.0});
    return metrics;
  }
}

FontMetrics View::Impl::MeasureNativeFontMetrics(const FontMetricsOptions& options) {
  @autoreleasepool {
    FontMetrics metrics{};
    macos_font::ResolvedMacFont resolved = macos_font::ResolveMacFont(
        options.font_family, options.font_size, options.font_weight, options.italic);
    NSFont* font = resolved.font;
    if (!font) {
      return metrics;
    }

    CTFontRef ct_font = (__bridge CTFontRef)font;
    metrics.valid = true;
    metrics.is_fallback = resolved.is_family_fallback;
    metrics.font_size = std::max(0.0, static_cast<double>(CTFontGetSize(ct_font)));
    metrics.ascent = std::max(0.0, static_cast<double>(CTFontGetAscent(ct_font)));
    metrics.descent = std::max(0.0, static_cast<double>(CTFontGetDescent(ct_font)));
    metrics.leading = std::max(0.0, static_cast<double>(CTFontGetLeading(ct_font)));
    metrics.line_height = metrics.ascent + metrics.descent + metrics.leading;
    metrics.cap_height = std::max(0.0, static_cast<double>(CTFontGetCapHeight(ct_font)));
    metrics.x_height = std::max(0.0, static_cast<double>(CTFontGetXHeight(ct_font)));
    metrics.resolved_family = macos_font::CopyFamilyName(ct_font);
    if (metrics.resolved_family.empty() && font.familyName) {
      metrics.resolved_family = macos_font::FromNSString(font.familyName);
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
  AttachControlImpl(view, impl);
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
  if ([view isKindOfClass:[NativeApiLabelField class]]) {
    ((NativeApiLabelField*)view).impl = nullptr;
  }
  AttachControlImpl(view, nullptr);
  RemoveWindowObservers();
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
          v->Emit(ViewMouseExitedEvent(v->id));
          v->NotifyInteractionStateChanged();
        }
        for (ViewInternal::Impl* v : hit_chain) {
          if (!IsRegistered(v) || !v->platform) continue;
          if (!IsControlEnabledForHover(v->platform->view)) continue;
          auto keep_alive = v->owner ? v->owner->weak_from_this().lock() : nullptr;
          if (!v->platform->pointer_inside) {
            v->platform->pointer_inside = true;
            hovered_views.insert(v);
            v->Emit(ViewPointerEvent(v->id, ViewPointerEventKind::Enter, root_x, root_y, mods, 0));
            v->Emit(ViewMouseEnteredEvent(v->id));
            v->NotifyInteractionStateChanged();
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

void View::Impl::Platform::RemoveWindowObservers() {
  RemoveFrameObserver(window_become_key_observer);
  RemoveFrameObserver(window_resign_key_observer);
  RemoveFrameObserver(window_close_observer);
  observed_window = nil;
}

void View::Impl::Platform::UpdateWindowObservers() {
  NSWindow* win = (listening && view) ? view.window : nil;
  if (win == observed_window) {
    return;
  }
  RemoveWindowObservers();
  if (!win) {
    return;
  }
  observed_window = win;
  Impl* self = impl;
  NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
  window_become_key_observer =
      [center addObserverForName:NSWindowDidBecomeKeyNotification
                          object:win
                           queue:nil
                      usingBlock:^(NSNotification*) {
                        if (!self || self->destroying) return;
                        self->NotifyInteractionStateChanged();
                      }];
  window_resign_key_observer =
      [center addObserverForName:NSWindowDidResignKeyNotification
                          object:win
                           queue:nil
                      usingBlock:^(NSNotification*) {
                        if (!self || self->destroying) return;
                        self->ResetNativeTransientInteractionState();
                        self->NotifyInteractionStateChanged();
                      }];
  window_close_observer =
      [center addObserverForName:NSWindowWillCloseNotification
                          object:win
                           queue:nil
                      usingBlock:^(NSNotification*) {
                        if (!self || self->destroying) return;
                        self->ResetNativeTransientInteractionState();
                        self->NotifyInteractionStateChanged();
                        if (self->platform) {
                          self->platform->RemoveWindowObservers();
                        }
                      }];
#if !__has_feature(objc_arc)
  [window_become_key_observer retain];
  [window_resign_key_observer retain];
  [window_close_observer retain];
#endif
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
  if (IsPushButtonControl(view)) {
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
  if (IsPushButtonControl(view)) {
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
  AttachControlImpl(view, nullptr);
  RemoveWindowObservers();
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
  AttachControlImpl(view, impl);
  impl->NativeReplaced((__bridge void*)replacement);
  ApplyVisualProperties();
  if (had_frame_observer) {
    impl->ObserveNativeResize(true);
  }
  HookControl();
  UpdateWindowObservers();
}

// ---------------------------------------------------------------------------
// Impl: construction and the platform seam
// ---------------------------------------------------------------------------

View::Impl::Impl(View* owner, void* native, bool owned)
    : owner(owner),
      native(native),
      owned(owned),
      requested_backend(View::GetDefaultBackend()),
      id(IdAllocator::Allocate<View>()) {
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

namespace {

int MacWeightFromCTFont(CTFontRef ct_font) {
  if (!ct_font) {
    return 0;
  }
  // 1. Variable fonts (including macOS SF Pro / .AppleSystemUIFont) store the
  //    resolved instance weight on the 'wght' variation axis; their static OS/2
  //    table stays at the default 400.
  if (CFDictionaryRef variation = CTFontCopyVariation(ct_font)) {
    const int32_t wght_tag = 0x77676874;  // 'wght'
    CFNumberRef wght_key = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &wght_tag);
    int var_weight = 0;
    if (wght_key) {
      CFNumberRef wght_val =
          static_cast<CFNumberRef>(CFDictionaryGetValue(variation, wght_key));
      double w = 0.0;
      if (wght_val && CFNumberGetValue(wght_val, kCFNumberDoubleType, &w) && w >= 100.0 &&
          w <= 900.0) {
        var_weight = static_cast<int>(std::lround(w));
      }
      CFRelease(wght_key);
    }
    CFRelease(variation);
    if (var_weight > 0) {
      return var_weight;
    }
  }
  // 2. CoreText normalized weight trait covers non-variable system/descriptor fonts.
  if (CFDictionaryRef traits = CTFontCopyTraits(ct_font)) {
    int trait_weight = 0;
    CFNumberRef weight_num =
        static_cast<CFNumberRef>(CFDictionaryGetValue(traits, kCTFontWeightTrait));
    double w = 0.0;
    if (weight_num && CFNumberGetValue(weight_num, kCFNumberDoubleType, &w) &&
        std::fabs(w) > 0.01) {
      if (w <= -0.70) trait_weight = 100;
      else if (w <= -0.50) trait_weight = 200;
      else if (w <= -0.30) trait_weight = 300;
      else if (w <= 0.10) trait_weight = 400;
      else if (w <= 0.26) trait_weight = 500;
      else if (w <= 0.35) trait_weight = 600;
      else if (w <= 0.48) trait_weight = 700;
      else if (w <= 0.59) trait_weight = 800;
      else trait_weight = 900;
    }
    CFRelease(traits);
    if (trait_weight > 0) {
      return trait_weight;
    }
  }
  // 3. Static OpenType OS/2 usWeightClass.
  if (CFDataRef os2 = CTFontCopyTable(ct_font, kCTFontTableOS2, kCTFontTableOptionNoOptions)) {
    const CFIndex len = CFDataGetLength(os2);
    int weight = 0;
    if (len >= 6) {
      const UInt8* bytes = CFDataGetBytePtr(os2);
      if (bytes) {
        const int raw = (static_cast<int>(bytes[4]) << 8) | static_cast<int>(bytes[5]);
        if (raw >= 100 && raw <= 900) {
          weight = raw;
        }
      }
    }
    CFRelease(os2);
    if (weight > 0) {
      return weight;
    }
  }
  return 400;
}

std::string MacFamilyNameFromCTFont(CTFontRef ct_font) {
  if (!ct_font) {
    return "";
  }
  CFStringRef cf_fam = CTFontCopyFamilyName(ct_font);
  if (!cf_fam) {
    return "";
  }
  NSString* ns_fam = (__bridge NSString*)cf_fam;
  const char* utf8 = ns_fam ? [ns_fam UTF8String] : nullptr;
  std::string out = utf8 ? utf8 : "";
  CFRelease(cf_fam);
  return out;
}

std::string MacAsciiLower(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (unsigned char c : s) {
    out.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c));
  }
  return out;
}

void PopulateMacFontDiagnostics(NSFont* font,
                                const std::optional<std::string>& requested_family,
                                ViewTextDiagnostics& td) {
  td.requested_font_family = requested_family.value_or("");
  if (!font) {
    return;
  }
  CTFontRef ct_font = (__bridge CTFontRef)font;
  const std::string fam = MacFamilyNameFromCTFont(ct_font);
  if (!fam.empty()) {
    td.actual_font_family = fam;
    td.has_actual_font_family = true;
  } else if (font.familyName) {
    if (const char* utf8 = [font.familyName UTF8String]) {
      td.actual_font_family = utf8;
      td.has_actual_font_family = !td.actual_font_family.empty();
    }
  }
  const double pt = static_cast<double>(CTFontGetSize(ct_font));
  if (pt > 0.0 && std::isfinite(pt)) {
    td.actual_font_size = pt;
    td.has_actual_font_size = true;
  }
  const int weight = MacWeightFromCTFont(ct_font);
  if (weight > 0) {
    td.actual_font_weight = weight;
    td.has_actual_font_weight = true;
  }
  if (!macos_font::IsGenericFamily(td.requested_font_family)) {
    td.has_font_fallback = true;
    td.is_font_fallback = !macos_font::MacFontFamilyExists(td.requested_font_family);
  } else {
    td.has_font_fallback = true;
    td.is_font_fallback = false;
  }
}

void MeasureMacTextControlDiagnostics(NSAttributedString* attr_str,
                                      NSRect text_rect,
                                      double view_width,
                                      double view_height,
                                      NSUInteger max_lines,
                                      bool wraps,
                                      bool constrain_width,
                                      CGFloat line_fragment_padding,
                                      ViewTextDiagnostics& td,
                                      ViewDiagnostics& diag) {
  if (!attr_str || attr_str.length == 0) {
    td.has_line_count = true;
    td.line_count = 0;
    td.has_baselines = false;
    td.has_ink_bounds = true;
    td.ink_bounds = Rectangle{0.0, 0.0, 0.0, 0.0};
    td.has_layout_bounds = true;
    td.layout_bounds = Rectangle{0.0, 0.0, 0.0, 0.0};
    td.has_truncation = true;
    td.is_truncated = false;
    diag.has_content_overflow = true;
    diag.overflows_horizontally = false;
    diag.overflows_vertically = false;
    diag.clipped_by_self_overflow = false;
    return;
  }

  NSTextStorage* storage = [[NSTextStorage alloc] initWithAttributedString:attr_str];
  NSLayoutManager* lm = [[NSLayoutManager alloc] init];
  const CGFloat container_w =
      (constrain_width && text_rect.size.width > 0.0) ? text_rect.size.width : CGFLOAT_MAX;
  NSTextContainer* tc =
      [[NSTextContainer alloc] initWithContainerSize:NSMakeSize(container_w, CGFLOAT_MAX)];
  tc.lineFragmentPadding = line_fragment_padding;
  tc.maximumNumberOfLines = max_lines;
  tc.lineBreakMode = wraps ? NSLineBreakByWordWrapping
                           : (max_lines == 1 ? NSLineBreakByTruncatingTail : NSLineBreakByClipping);
  [lm addTextContainer:tc];
  [storage addLayoutManager:lm];
  [lm ensureLayoutForTextContainer:tc];

  const NSRange container_glyphs = [lm glyphRangeForTextContainer:tc];
  const NSUInteger total_glyphs = lm.numberOfGlyphs;
  __block int line_count = 0;
  __block double first_baseline = 0.0;
  __block double last_baseline = 0.0;
  __block bool has_layout = false;
  __block double layout_min_x = 0.0, layout_min_y = 0.0, layout_max_x = 0.0, layout_max_y = 0.0;
  __block bool has_ink = false;
  __block double ink_min_x = 0.0, ink_min_y = 0.0, ink_max_x = 0.0, ink_max_y = 0.0;
  __block bool truncated_by_limit = (container_glyphs.length < total_glyphs);
  const bool check_glyph_fallback =
      !macos_font::IsGenericFamily(td.requested_font_family) && !td.is_font_fallback;
  const std::string requested_lower = MacAsciiLower(td.requested_font_family);
  __block bool glyph_fallback_detected = false;

  if (container_glyphs.length > 0) {
    [lm enumerateLineFragmentsForGlyphRange:container_glyphs
                                 usingBlock:^(NSRect rect, NSRect usedRect, NSTextContainer*,
                                              NSRange glyphRange, BOOL*) {
                                   if (glyphRange.length == 0) {
                                     return;
                                   }
                                   const NSPoint loc =
                                       [lm locationForGlyphAtIndex:glyphRange.location];
                                   const double baseline_y =
                                       static_cast<double>(text_rect.origin.y + rect.origin.y +
                                                           loc.y);
                                   if (line_count == 0) {
                                     first_baseline = baseline_y;
                                   }
                                   last_baseline = baseline_y;
                                   ++line_count;

                                   const double lx0 =
                                       static_cast<double>(text_rect.origin.x + usedRect.origin.x);
                                   const double ly0 =
                                       static_cast<double>(text_rect.origin.y + usedRect.origin.y);
                                   const double lx1 = lx0 + static_cast<double>(usedRect.size.width);
                                   const double ly1 =
                                       ly0 + static_cast<double>(usedRect.size.height);
                                   if (!has_layout) {
                                     layout_min_x = lx0;
                                     layout_min_y = ly0;
                                     layout_max_x = lx1;
                                     layout_max_y = ly1;
                                     has_layout = true;
                                   } else {
                                     layout_min_x = std::min(layout_min_x, lx0);
                                     layout_min_y = std::min(layout_min_y, ly0);
                                     layout_max_x = std::max(layout_max_x, lx1);
                                     layout_max_y = std::max(layout_max_y, ly1);
                                   }

                                   const NSRange trunc_range =
                                       [lm truncatedGlyphRangeInLineFragmentForGlyphAtIndex:
                                               glyphRange.location];
                                   if (trunc_range.location != NSNotFound) {
                                     truncated_by_limit = true;
                                   }

                                   const NSRange char_range =
                                       [lm characterRangeForGlyphRange:glyphRange
                                                      actualGlyphRange:nil];
                                   if (char_range.length > 0 &&
                                       NSMaxRange(char_range) <= storage.length) {
                                     NSAttributedString* line_attr =
                                         [storage attributedSubstringFromRange:char_range];
                                     CTLineRef ct_line = CTLineCreateWithAttributedString(
                                         (__bridge CFAttributedStringRef)line_attr);
                                     if (ct_line) {
                                       if (check_glyph_fallback && !glyph_fallback_detected) {
                                         CFArrayRef runs = CTLineGetGlyphRuns(ct_line);
                                         const CFIndex run_count =
                                             runs ? CFArrayGetCount(runs) : 0;
                                         for (CFIndex ri = 0; ri < run_count; ++ri) {
                                           CTRunRef run = static_cast<CTRunRef>(
                                               CFArrayGetValueAtIndex(runs, ri));
                                           CFDictionaryRef run_attrs =
                                               run ? CTRunGetAttributes(run) : nullptr;
                                           CTFontRef run_font =
                                               run_attrs
                                                   ? static_cast<CTFontRef>(CFDictionaryGetValue(
                                                         run_attrs, kCTFontAttributeName))
                                                   : nullptr;
                                           if (run_font) {
                                             const std::string run_fam =
                                                 MacFamilyNameFromCTFont(run_font);
                                             if (!run_fam.empty() &&
                                                 MacAsciiLower(run_fam) != requested_lower) {
                                               glyph_fallback_detected = true;
                                               break;
                                             }
                                           }
                                         }
                                       }
                                       const CGRect glyph_ink = CTLineGetBoundsWithOptions(
                                           ct_line, kCTLineBoundsUseGlyphPathBounds);
                                       if (!CGRectIsEmpty(glyph_ink) && !CGRectIsNull(glyph_ink)) {
                                         const double pen_x = lx0 + line_fragment_padding;
                                         const double ix0 =
                                             pen_x + static_cast<double>(glyph_ink.origin.x);
                                         const double ix1 =
                                             ix0 + static_cast<double>(glyph_ink.size.width);
                                         const double iy0 =
                                             baseline_y -
                                             static_cast<double>(glyph_ink.origin.y +
                                                                 glyph_ink.size.height);
                                         const double iy1 =
                                             baseline_y - static_cast<double>(glyph_ink.origin.y);
                                         if (!has_ink) {
                                           ink_min_x = ix0;
                                           ink_min_y = iy0;
                                           ink_max_x = ix1;
                                           ink_max_y = iy1;
                                           has_ink = true;
                                         } else {
                                           ink_min_x = std::min(ink_min_x, ix0);
                                           ink_min_y = std::min(ink_min_y, iy0);
                                           ink_max_x = std::max(ink_max_x, ix1);
                                           ink_max_y = std::max(ink_max_y, iy1);
                                         }
                                       }
                                       CFRelease(ct_line);
                                     }
                                   }
                                 }];
  }

#if !__has_feature(objc_arc)
  [tc release];
  [lm release];
  [storage release];
#endif

  if (glyph_fallback_detected) {
    td.has_font_fallback = true;
    td.is_font_fallback = true;
  }

  td.has_line_count = true;
  td.line_count = line_count;
  if (line_count > 0) {
    td.has_baselines = true;
    td.first_baseline = first_baseline;
    td.last_baseline = last_baseline;
  }
  if (has_layout) {
    td.has_layout_bounds = true;
    td.layout_bounds = Rectangle{layout_min_x, layout_min_y,
                                 std::max(0.0, layout_max_x - layout_min_x),
                                 std::max(0.0, layout_max_y - layout_min_y)};
  }
  if (has_ink) {
    td.has_ink_bounds = true;
    td.ink_bounds = Rectangle{ink_min_x, ink_min_y, std::max(0.0, ink_max_x - ink_min_x),
                              std::max(0.0, ink_max_y - ink_min_y)};
  }

  const bool overflows_h =
      (view_width > 0.0) &&
      ((has_layout && (layout_max_x > view_width + 0.5 || layout_min_x < -0.5)) ||
       (has_ink && (ink_max_x > view_width + 0.5 || ink_min_x < -0.5)));
  const bool overflows_v =
      (view_height > 0.0) &&
      ((has_layout && (layout_max_y > view_height + 0.5 || layout_min_y < -0.5)) ||
       (has_ink && (ink_max_y > view_height + 0.5 || ink_min_y < -0.5)));

  diag.has_content_overflow = true;
  diag.overflows_horizontally = overflows_h;
  diag.overflows_vertically = overflows_v;
  diag.clipped_by_self_overflow = overflows_h || overflows_v;

  td.has_truncation = true;
  td.is_truncated = truncated_by_limit || overflows_h || overflows_v;
}

}  // namespace

ViewDiagnostics View::Impl::GetNativeDiagnostics() const {
  @autoreleasepool {
    ViewDiagnostics diag{};
    FillSharedDiagnosticsBase(diag);
    diag.backend_name = "AppKit";

    NSView* view = platform ? platform->view : nil;
    if (!view) {
      diag.valid = false;
      FinalizeDiagnostics(diag);
      return diag;
    }

    diag.valid = true;
    NSWindow* ns_win = view.window;
    diag.mounted = (ns_win != nil);
    diag.is_visible = !view.isHiddenOrHasHiddenAncestor;

    if (ns_win) {
      double scale = static_cast<double>(ns_win.backingScaleFactor);
      if (scale <= 0.0 && ns_win.screen) {
        scale = static_cast<double>(ns_win.screen.backingScaleFactor);
      }
      if (scale > 0.0 && std::isfinite(scale)) {
        diag.has_window_scale_factor = true;
        diag.window_scale_factor = scale;
      }
    }

    diag.actual_frame = GetNativeFrame();
    diag.has_actual_frame = true;

    NSView* root_view = (ns_win && ns_win.contentView) ? ns_win.contentView : nil;
    if (!root_view) {
      View* lr = LogicalRoot();
      if (lr && lr->pimpl_ && lr->pimpl_->platform) {
        root_view = lr->pimpl_->platform->view;
      }
    }

    auto convert_to_root = [&](NSView* v, NSRect local_rect) -> Rectangle {
      if (!v || !root_view) {
        return Rectangle{0.0, 0.0, 0.0, 0.0};
      }
      const NSRect r = (v == root_view) ? local_rect : [v convertRect:local_rect toView:root_view];
      double y = static_cast<double>(r.origin.y);
      if (!root_view.isFlipped) {
        y = static_cast<double>(root_view.bounds.size.height) - y -
            static_cast<double>(r.size.height);
      }
      return Rectangle{static_cast<double>(r.origin.x), y,
                       std::max(0.0, static_cast<double>(r.size.width)),
                       std::max(0.0, static_cast<double>(r.size.height))};
    };

    if (root_view && (view == root_view || [view isDescendantOf:root_view])) {
      diag.bounds_in_root = convert_to_root(view, view.bounds);
      diag.has_bounds_in_root = true;

      for (NSView* cur = view.superview; cur != nil; cur = cur.superview) {
        if ([cur isKindOfClass:[NSClipView class]] &&
            [cur.superview isKindOfClass:[NSScrollView class]]) {
          const Rectangle vp = convert_to_root(cur, cur.bounds);
          diag.inside_scroll_viewport = true;
          ++diag.scroll_viewport_depth;
          if (!diag.has_scroll_viewport_bounds) {
            diag.scroll_viewport_bounds_in_root = vp;
            diag.has_scroll_viewport_bounds = true;
          } else {
            diag.scroll_viewport_bounds_in_root =
                IntersectRectangles(diag.scroll_viewport_bounds_in_root, vp);
          }
        } else if (cur == root_view) {
          const Rectangle root_rect{0.0, 0.0,
                                    std::max(0.0, static_cast<double>(root_view.bounds.size.width)),
                                    std::max(0.0, static_cast<double>(root_view.bounds.size.height))};
          if (!diag.has_parent_clip_bounds) {
            diag.parent_clip_bounds_in_root = root_rect;
            diag.has_parent_clip_bounds = true;
          } else {
            diag.parent_clip_bounds_in_root =
                IntersectRectangles(diag.parent_clip_bounds_in_root, root_rect);
          }
          break;
        } else if (![cur isKindOfClass:[NSScrollView class]]) {
          const bool clips = cur.wantsLayer && cur.layer != nil && cur.layer.masksToBounds;
          if (clips) {
            const Rectangle clip_r = convert_to_root(cur, cur.bounds);
            if (!diag.has_parent_clip_bounds) {
              diag.parent_clip_bounds_in_root = clip_r;
              diag.has_parent_clip_bounds = true;
            } else {
              diag.parent_clip_bounds_in_root =
                  IntersectRectangles(diag.parent_clip_bounds_in_root, clip_r);
            }
          }
        }
      }
    } else {
      diag.bounds_in_root =
          Rectangle{0.0, 0.0, diag.actual_frame.width, diag.actual_frame.height};
      diag.has_bounds_in_root = true;
    }

    if (diag.has_bounds_in_root) {
      if (diag.has_parent_clip_bounds) {
        diag.clipped_by_parent =
            IsRectClippedBy(diag.bounds_in_root, diag.parent_clip_bounds_in_root);
      }
      if (diag.has_scroll_viewport_bounds) {
        diag.clipped_by_scroll_viewport =
            IsRectClippedBy(diag.bounds_in_root, diag.scroll_viewport_bounds_in_root);
      }
      Rectangle vis = diag.bounds_in_root;
      if (!diag.is_visible) {
        vis.width = 0.0;
        vis.height = 0.0;
      } else {
        if (diag.has_parent_clip_bounds) {
          vis = IntersectRectangles(vis, diag.parent_clip_bounds_in_root);
        }
        if (diag.has_scroll_viewport_bounds) {
          vis = IntersectRectangles(vis, diag.scroll_viewport_bounds_in_root);
        }
      }
      diag.visible_bounds_in_root = vis;
      diag.has_visible_bounds = true;
    }

    // Text control diagnostics (strictly read-only, never mutates live view or focus).
    if (editor && [view isKindOfClass:[NSScrollView class]]) {
      NSScrollView* sv = (NSScrollView*)view;
      NSTextView* tv = [sv.documentView isKindOfClass:[NSTextView class]]
                           ? (NSTextView*)sv.documentView
                           : nil;
      if (tv) {
        diag.text.is_text_control = true;
        diag.text.available = true;
        diag.text.is_secure = false;
        PopulateMacFontDiagnostics(tv.font, font_family, diag.text);
        NSAttributedString* attr_str = nil;
        if (tv.textStorage && tv.textStorage.length > 0) {
          attr_str = [[NSAttributedString alloc] initWithAttributedString:tv.textStorage];
        } else if (tv.string && tv.string.length > 0) {
          NSMutableDictionary* attrs = [NSMutableDictionary dictionary];
          if (tv.font) attrs[NSFontAttributeName] = tv.font;
          if (tv.defaultParagraphStyle) {
            attrs[NSParagraphStyleAttributeName] = tv.defaultParagraphStyle;
          }
          attr_str = [[NSAttributedString alloc] initWithString:tv.string attributes:attrs];
        }
        const CGFloat inset_x = tv.textContainerInset.width;
        const CGFloat inset_y = tv.textContainerInset.height;
        const CGFloat pad = tv.textContainer ? tv.textContainer.lineFragmentPadding : 5.0;
        const CGFloat content_w = std::max(static_cast<CGFloat>(0.0),
                                           sv.contentSize.width - static_cast<CGFloat>(2.0) * inset_x);
        const NSRect text_rect =
            NSMakeRect(inset_x, inset_y - sv.contentView.bounds.origin.y, content_w,
                       sv.contentSize.height);
        MeasureMacTextControlDiagnostics(attr_str, text_rect, diag.actual_frame.width,
                                         diag.actual_frame.height, 0, true, true, pad, diag.text,
                                         diag);
#if !__has_feature(objc_arc)
        [attr_str release];
#endif
      }
    } else if ([view isKindOfClass:[NSTextField class]]) {
      NSTextField* field = (NSTextField*)view;
      const bool is_sec = secure || [view isKindOfClass:[NSSecureTextField class]];
      diag.text.is_text_control = true;
      diag.text.available = true;
      diag.text.is_secure = is_sec;

      NSFont* primary_font = field.font;
      if (!is_sec && field.attributedStringValue.length > 0) {
        NSFont* run0_font = [field.attributedStringValue attribute:NSFontAttributeName
                                                           atIndex:0
                                                    effectiveRange:nil];
        if (run0_font) {
          primary_font = run0_font;
        }
      }
      PopulateMacFontDiagnostics(primary_font, font_family, diag.text);

      if (!is_sec) {
        NSAttributedString* attr_str = field.attributedStringValue;
        NSAttributedString* owned_attr = nil;
        if ((!attr_str || attr_str.length == 0) && field.stringValue.length > 0) {
          NSMutableDictionary* attrs = [NSMutableDictionary dictionary];
          if (field.font) attrs[NSFontAttributeName] = field.font;
          owned_attr = [[NSAttributedString alloc] initWithString:field.stringValue
                                                       attributes:attrs];
          attr_str = owned_attr;
        }
        NSRect text_rect = field.isEditable ? [field.cell drawingRectForBounds:field.bounds]
                                            : [field.cell titleRectForBounds:field.bounds];
        if (!field.isFlipped) {
          text_rect.origin.y =
              field.bounds.size.height - text_rect.origin.y - text_rect.size.height;
        }
        const NSUInteger max_lines =
            field.isEditable ? (multiline ? 0 : 1)
                             : static_cast<NSUInteger>(std::max<NSInteger>(
                                   0, field.maximumNumberOfLines));
        const bool wraps = field.isEditable ? multiline : (field.cell.wraps && max_lines != 1);
        const bool constrain_width = field.isEditable ? multiline : true;
        MeasureMacTextControlDiagnostics(attr_str, text_rect, diag.actual_frame.width,
                                         diag.actual_frame.height, max_lines, wraps,
                                         constrain_width, 2.0, diag.text, diag);
#if !__has_feature(objc_arc)
        [owned_attr release];
#endif
      }
    } else if ([view isKindOfClass:[NSButton class]]) {
      NSButton* button = (NSButton*)view;
      diag.text.is_text_control = true;
      diag.text.available = true;
      diag.text.is_secure = false;
      PopulateMacFontDiagnostics(button.font, font_family, diag.text);

      NSAttributedString* attr_str = button.attributedTitle;
      NSAttributedString* owned_attr = nil;
      if ((!attr_str || attr_str.length == 0) && button.title.length > 0) {
        NSMutableDictionary* attrs = [NSMutableDictionary dictionary];
        if (button.font) attrs[NSFontAttributeName] = button.font;
        owned_attr = [[NSAttributedString alloc] initWithString:button.title attributes:attrs];
        attr_str = owned_attr;
      }
      NSRect text_rect = [button.cell titleRectForBounds:button.bounds];
      if (!button.isFlipped) {
        text_rect.origin.y =
            button.bounds.size.height - text_rect.origin.y - text_rect.size.height;
      }
      MeasureMacTextControlDiagnostics(attr_str, text_rect, diag.actual_frame.width,
                                       diag.actual_frame.height, 1, false, false, 0.0, diag.text,
                                       diag);
#if !__has_feature(objc_arc)
      [owned_attr release];
#endif
    }

    FinalizeDiagnostics(diag);
    return diag;
  }
}

Size View::Impl::GetNativeIntrinsicSize() const {
  NSView* view = platform->view;
  if (!view || [view isKindOfClass:[NativeApiContainerView class]]) {
    return Size{0, 0};
  }
  if ([view isKindOfClass:[NativeApiLabelField class]]) {
    NativeApiLabelField* label = (NativeApiLabelField*)view;
    if (label.usesTruncatedDisplay && label.fullText) {
      TextMeasureOptions opts;
      opts.font_family = font_family.value_or("");
      opts.font_size = font_size;
      opts.font_weight = font_weight > 0 ? font_weight : 400;
      opts.line_limit = line_limit;
      opts.truncation_mode = truncation_mode;
      opts.line_spacing = line_spacing;
      opts.tracking = tracking;
      const std::string full(label.fullText.UTF8String ?: "");
      return MeasureNativeText(full, opts);
    }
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
  // AppKit may replace or reset the backing layer when attaching the view.
  child.platform->ApplyVisualProperties();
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
  if (!is_enabled && IsNativeFocused()) {
    NativeBlur();
  }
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
    const bool is_text_field = [view isKindOfClass:[NativeApiTextField class]] ||
                               [view isKindOfClass:[NativeApiSecureTextField class]];
    if (!is_text_field) {
      field.drawsBackground = NO;
      view.wantsLayer = YES;
      view.layer.backgroundColor = color.a == 0 ? nil : ToNSColor(color).CGColor;
      return;
    }
    if (color.a == 0) {
      field.drawsBackground = bordered;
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
  if ([view isKindOfClass:[NativeApiLabelField class]]) {
    NativeApiLabelCell* cell = (NativeApiLabelCell*)((NSTextField*)view).cell;
    if ([cell isKindOfClass:[NativeApiLabelCell class]]) {
      cell.contentBorderInset = visible_border ? static_cast<CGFloat>(width) : 0.0;
      view.needsDisplay = YES;
    }
  }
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
  if (@available(macOS 14.0, *)) {
    view.clipsToBounds = is_clip_to_bounds ? YES : NO;
  }
  view.layer.masksToBounds = is_clip_to_bounds ? YES : NO;
}

void View::Impl::SetNativeHitTestVisible(bool is_hit_test_visible) {
  NSView* view = platform->view;
  if (!view) {
    return;
  }
  if ([view isKindOfClass:[NativeApiContainerView class]]) {
    ((NativeApiContainerView*)view).hitTestVisible = is_hit_test_visible ? YES : NO;
  } else if ([view isKindOfClass:[NativeApiLabelField class]]) {
    ((NativeApiLabelField*)view).hitTestVisible = is_hit_test_visible ? YES : NO;
  } else if ([view isKindOfClass:[NativeApiTextField class]]) {
    ((NativeApiTextField*)view).hitTestVisible = is_hit_test_visible ? YES : NO;
  } else if ([view isKindOfClass:[NativeApiSecureTextField class]]) {
    ((NativeApiSecureTextField*)view).hitTestVisible = is_hit_test_visible ? YES : NO;
  } else if ([view isKindOfClass:[NativeApiButton class]]) {
    ((NativeApiButton*)view).hitTestVisible = is_hit_test_visible ? YES : NO;
  } else if ([view isKindOfClass:[NativeApiSwitch class]]) {
    ((NativeApiSwitch*)view).hitTestVisible = is_hit_test_visible ? YES : NO;
  } else if ([view isKindOfClass:[NativeApiPopUpButton class]]) {
    ((NativeApiPopUpButton*)view).hitTestVisible = is_hit_test_visible ? YES : NO;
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
  } else if ([view isKindOfClass:[NativeApiLabelField class]]) {
    ((NativeApiLabelField*)view).nativeCursor = ns_cursor;
  } else if ([view isKindOfClass:[NativeApiTextField class]]) {
    ((NativeApiTextField*)view).nativeCursor = ns_cursor;
  } else if ([view isKindOfClass:[NativeApiSecureTextField class]]) {
    ((NativeApiSecureTextField*)view).nativeCursor = ns_cursor;
  } else if ([view isKindOfClass:[NativeApiButton class]]) {
    ((NativeApiButton*)view).nativeCursor = ns_cursor;
  } else if ([view isKindOfClass:[NativeApiSwitch class]]) {
    ((NativeApiSwitch*)view).nativeCursor = ns_cursor;
  } else if ([view isKindOfClass:[NativeApiPopUpButton class]]) {
    ((NativeApiPopUpButton*)view).nativeCursor = ns_cursor;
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
  if (!view || !view.window || view.isHiddenOrHasHiddenAncestor) {
    return;
  }
  if ([view isKindOfClass:[NSControl class]] && !((NSControl*)view).isEnabled) {
    return;
  }
  if (view.acceptsFirstResponder) {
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
  if (platform->resigning_focus) {
    return false;
  }
  if (platform->becoming_focus) {
    return true;
  }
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

ViewInteractionState View::Impl::GetNativeInteractionState() const {
  ViewInteractionState state{};
  NSView* view = platform ? platform->view : nil;
  if (!view) {
    return state;
  }

  const bool is_checkbox =
      [view isKindOfClass:[NativeApiButton class]] && ((NativeApiButton*)view).isCheckbox;
  const bool is_toggle = [view isKindOfClass:[NSSwitch class]];
  const bool is_picker = [view isKindOfClass:[NSPopUpButton class]];
  const bool is_button = [view isKindOfClass:[NSButton class]] && !is_checkbox && !is_picker;
  const bool is_slider = [view isKindOfClass:[NSSlider class]];
  const bool is_editable_text =
      ([view isKindOfClass:[NSTextField class]] && ((NSTextField*)view).isEditable) ||
      editor != nullptr;
  const bool is_control = [view isKindOfClass:[NSControl class]];
  const bool is_focusable_control =
      is_button || is_checkbox || is_toggle || is_picker || is_slider || is_editable_text;
  const bool is_pressable_control = is_button || is_checkbox || is_toggle || is_picker;

  NSWindow* win = view.window;
  const bool win_key = (win != nil) && (win.isKeyWindow != NO);
  state.window_focused = win_key ? ViewStateValue::Active : ViewStateValue::Inactive;

  if (is_control) {
    const bool enabled = ((NSControl*)view).isEnabled != NO;
    state.disabled = enabled ? ViewStateValue::Inactive : ViewStateValue::Active;
  } else {
    state.disabled = ViewStateValue::NotApplicable;
  }

  const bool effective_enabled = (state.disabled != ViewStateValue::Active);
  const bool effective_visible = !view.isHiddenOrHasHiddenAncestor;
  const bool can_interact = (win != nil) && effective_visible && effective_enabled && hit_test_visible;

  if (is_focusable_control) {
    state.focused =
        (can_interact && IsNativeFocused()) ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.focused = ViewStateValue::NotApplicable;
  }

  // Hover applies to interactive controls and containers.
  const bool hover_applicable = is_focusable_control || [view isKindOfClass:[NativeApiContainerView class]];
  if (hover_applicable) {
    bool is_hovered = false;
    if (can_interact) {
      if (platform->pointer_inside) {
        is_hovered = true;
      } else if (win.isVisible && (inactive_hover_enabled || win_key)) {
        const NSPoint screen_pt = [NSEvent mouseLocation];
        const NSInteger top_win = [NSWindow windowNumberAtPoint:screen_pt
                                        belowWindowWithWindowNumber:0];
        if (top_win == win.windowNumber && win.contentView) {
          const NSPoint win_pt = [win convertPointFromScreen:screen_pt];
          NSView* root_view = win.contentView;
          const NSPoint hit_pt =
              root_view.superview ? [root_view.superview convertPoint:win_pt fromView:nil] : win_pt;
          NSView* hit = [root_view hitTest:hit_pt];
          if (hit && (hit == view || [hit isDescendantOf:view])) {
            is_hovered = true;
          }
        }
      }
    }
    state.hovered = is_hovered ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.hovered = ViewStateValue::NotApplicable;
  }

  if (is_pressable_control) {
    bool is_pressed = false;
    if (can_interact) {
      if (is_button || is_checkbox) {
        is_pressed = ((NSButton*)view).isHighlighted != NO;
      } else if (is_toggle) {
        is_pressed = (((NSSwitch*)view).isHighlighted != NO) ||
                     ([view isKindOfClass:[NativeApiSwitch class]] &&
                      ((NativeApiSwitch*)view).trackingPressed != NO);
      } else if (is_picker) {
        is_pressed = (((NSPopUpButton*)view).isHighlighted != NO) ||
                     ([view isKindOfClass:[NativeApiPopUpButton class]] &&
                      ((NativeApiPopUpButton*)view).trackingPressed != NO);
      }
    }
    state.pressed = is_pressed ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.pressed = ViewStateValue::NotApplicable;
  }

  if (is_checkbox) {
    state.checked = (((NSButton*)view).state == NSControlStateValueOn)
                        ? ViewStateValue::Active
                        : ViewStateValue::Inactive;
  } else if (is_toggle) {
    state.checked = (((NSSwitch*)view).state == NSControlStateValueOn)
                        ? ViewStateValue::Active
                        : ViewStateValue::Inactive;
  } else {
    state.checked = ViewStateValue::NotApplicable;
  }

  if (is_picker) {
    state.selected = (((NSPopUpButton*)view).indexOfSelectedItem >= 0)
                         ? ViewStateValue::Active
                         : ViewStateValue::Inactive;
  } else {
    state.selected = ViewStateValue::NotApplicable;
  }

  return state;
}

void View::Impl::ResetNativeTransientInteractionState() {
  if (!platform) {
    return;
  }
  platform->pointer_inside = false;
  platform->pointer_captured = false;
  MacTrackHoverStateImpl(this, false);
  MacViewInputRouter::Instance().captured_views.erase(this);
  ClearTrackedControlPressed(platform->view);
}

void View::Impl::SyncNativeWindowObservation() {
  if (platform) {
    platform->UpdateWindowObservers();
  }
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

namespace {

ViewFeatureSupport QueryMacPartialCaptureSupport() {
#if defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURER) || defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURE)
  return ViewFeatureSupport::Unavailable;
#else
  // Backend support is intentionally independent of ScreenCapturer::HasPermission().
  return ScreenCapturer::IsSupported() ? ViewFeatureSupport::Native
                                       : ViewFeatureSupport::Unavailable;
#endif
}

}  // namespace

uint64_t View::Impl::GetNativeFeatureContextToken(ViewBackend backend) {
  if (backend != ViewBackend::Native) {
    return 0;
  }
  return IsMainThreadDispatchSupported() ? 1ULL : 0ULL;
}

ViewFeatureSupport View::Impl::QueryNativeBackendFeatureSupport(ViewBackend backend,
                                                                ViewFeature feature) {
  if (backend != ViewBackend::Native) {
    return ViewFeatureSupport::Unavailable;
  }
  switch (feature) {
    case ViewFeature::FixedLineHeight:
    case ViewFeature::TextTruncation:
    case ViewFeature::FontWeightResolution:
    case ViewFeature::RoundedCornerClipping:
    case ViewFeature::Antialiasing:
      return ViewFeatureSupport::Native;
    case ViewFeature::PartialCapture:
      return QueryMacPartialCaptureSupport();
    case ViewFeature::FrameNotification:
      return IsMainThreadDispatchSupported() ? ViewFeatureSupport::Approximate
                                             : ViewFeatureSupport::Unavailable;
  }
  return ViewFeatureSupport::Unknown;
}

ViewFeatureSupport View::Impl::QueryNativeFeatureSupport(ViewFeature feature) const {
  if (feature == ViewFeature::PartialCapture) {
    return QueryMacPartialCaptureSupport();
  }
  if (!platform || !platform->view) {
    return feature == ViewFeature::FrameNotification ? ViewFeatureSupport::Unavailable
                                                     : ViewFeatureSupport::Unknown;
  }
  return View::GetBackendFeatureSupport(backend, feature);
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
