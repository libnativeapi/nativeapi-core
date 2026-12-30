#pragma once

// Shared between view_macos.mm and view_controls_macos.mm: the platform half of
// View::Impl and the Objective-C glue that turns AppKit callbacks into events.

#import <Cocoa/Cocoa.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../../image.h"
#include "../../view_impl.h"

namespace nativeapi {
class View;
struct MacFrameFenceState;
}

/// Target / delegate for the controls: forwards actions and text-field
/// notifications to the owning View::Impl.
@interface NativeApiViewBridge : NSObject <NSTextFieldDelegate>
@property(nonatomic, assign) nativeapi::ViewInternal::Impl* impl;
@property(nonatomic, assign) BOOL multiline;
- (void)buttonClicked:(id)sender;
- (void)mouseEntered:(NSEvent*)event;
- (void)mouseExited:(NSEvent*)event;
- (void)mouseMoved:(NSEvent*)event;
@end

/// Plain container with a top-left origin, so subview frames need no flipping.
@interface NativeApiContainerView : NSView
@property(nonatomic, assign) BOOL hitTestVisible;
@property(nonatomic, strong) NSCursor* nativeCursor;
@property(nonatomic, assign) double transformScaleX;
@property(nonatomic, assign) double transformScaleY;
@property(nonatomic, assign) double transformRotationDegrees;
- (void)reapplyNativeTransform;
@end

/// Label cell supporting Top / Center / Bottom vertical alignment inside the
/// label's content box with zero horizontal fragment padding so layout matches
/// TextKit measurement exactly.
@interface NativeApiLabelCell : NSTextFieldCell
@property(nonatomic, assign) nativeapi::TextVerticalAlignment verticalAlignment;
@property(nonatomic, assign) CGFloat contentBorderInset;
@property(nonatomic, assign) NSInteger labelMaxLines;
@end

/// Text fields that report focus themselves. The delegate's begin / end editing
/// callbacks only come once the user types; focus arrives earlier, when the
/// field becomes first responder, and leaves when its field editor ends.
@interface NativeApiTextField : NSTextField
@property(nonatomic, assign) BOOL hitTestVisible;
@property(nonatomic, strong) NSCursor* nativeCursor;
@end
@interface NativeApiSecureTextField : NSSecureTextField
@property(nonatomic, assign) BOOL hitTestVisible;
@property(nonatomic, strong) NSCursor* nativeCursor;
@end

/// Read-only label that keeps the full original text for GetText() and
/// NSAccessibility even when multiline Head/Middle or explicit-newline
/// truncation renders a display-clamped string, and re-syncs truncation on resize.
@interface NativeApiLabelField : NSTextField
@property(nonatomic, assign) BOOL hitTestVisible;
@property(nonatomic, strong) NSCursor* nativeCursor;
@property(nonatomic, copy) NSString* fullText;
@property(nonatomic, assign) BOOL usesTruncatedDisplay;
@property(nonatomic, assign) BOOL syncingDisplay;
@property(nonatomic, assign) nativeapi::ViewInternal::Impl* impl;
@end

/// Receives cursorUpdate: for views that are not custom subclasses (buttons,
/// image views, or borrowed root NSViews).
@interface NativeApiCursorTracker : NSObject
@property(nonatomic, assign) nativeapi::ViewInternal::Impl* impl;
@end

/// Custom button cell that observes native highlighted (pressed) transitions.
@interface NativeApiButtonCell : NSButtonCell
@end

/// Push button and switch checkbox with native focus, hit-test, and press hooks.
@interface NativeApiButton : NSButton
@property(nonatomic, assign) nativeapi::ViewInternal::Impl* impl;
@property(nonatomic, assign) BOOL isCheckbox;
@property(nonatomic, assign) BOOL hitTestVisible;
@property(nonatomic, strong) NSCursor* nativeCursor;
@end

/// Switch toggle with native focus, hit-test, and press tracking hooks.
@interface NativeApiSwitch : NSSwitch
@property(nonatomic, assign) nativeapi::ViewInternal::Impl* impl;
@property(nonatomic, assign) BOOL hitTestVisible;
@property(nonatomic, assign) BOOL trackingPressed;
@property(nonatomic, strong) NSCursor* nativeCursor;
@end

/// Custom pop-up button cell that observes native highlighted transitions.
@interface NativeApiPopUpButtonCell : NSPopUpButtonCell
@end

/// Pop-up picker with native focus, hit-test, and press tracking hooks.
@interface NativeApiPopUpButton : NSPopUpButton
@property(nonatomic, assign) nativeapi::ViewInternal::Impl* impl;
@property(nonatomic, assign) BOOL hitTestVisible;
@property(nonatomic, assign) BOOL trackingPressed;
@property(nonatomic, strong) NSCursor* nativeCursor;
@end

namespace nativeapi {

struct View::Impl::Platform {
  Platform(Impl* impl, NSView* view);
  ~Platform();

  Impl* impl;
  NSView* view;
  NativeApiViewBridge* bridge = nil;
  NSObject* frame_observer = nil;
  NSObject* window_become_key_observer = nil;
  NSObject* window_resign_key_observer = nil;
  NSObject* window_close_observer = nil;
  NSWindow* observed_window = nil;
  NSObject* backing_observer = nil;
  ::id input_monitor = nil;
  NSTrackingArea* cursor_tracking_area = nil;
  NativeApiCursorTracker* cursor_tracker = nil;
  NSTrackingArea* tracking_area = nil;
  NSTimeInterval last_move_timestamp = -1.0;
  bool pointer_inside = false;
  bool pointer_captured = false;
  bool becoming_focus = false;
  bool resigning_focus = false;
  bool listening = false;
  std::shared_ptr<MacFrameFenceState> frame_fence;

  /// Swaps the native control for `replacement`, keeping frame, superview,
  /// z-order and the listening state. Used when a text field turns secure.
  void ReplaceView(NSView* replacement);
  /// (Re)applies target / action / delegate to the current control.
  void HookControl();
  void UnhookControl();
  void InstallInputMonitor();
  void RemoveInputMonitor();
  void UpdateWindowObservers();
  void RemoveWindowObservers();
  void RemoveCursorTracking();
  void UpdateTrackingArea();
  void RemoveTrackingArea();
  void ApplyTransform();
  void ApplyVisualProperties();
  void SyncLabelDisplay();
};

/// Reads the CGFloat size AppKit reports as "no intrinsic metric" as 0.
inline double IntrinsicMetric(CGFloat value) {
  return value < 0 ? 0.0 : static_cast<double>(value);
}

inline NSColor* ToNSColor(Color color) {
  return [NSColor colorWithSRGBRed:color.r / 255.0
                             green:color.g / 255.0
                              blue:color.b / 255.0
                             alpha:color.a / 255.0];
}

inline NSTextAlignment ToNSTextAlignment(TextAlignment alignment) {
  switch (alignment) {
    case TextAlignment::Center:
      return NSTextAlignmentCenter;
    case TextAlignment::End:
      return NSTextAlignmentRight;
    case TextAlignment::Start:
    default:
      return NSTextAlignmentLeft;
  }
}

inline TextAlignment FromNSTextAlignment(NSTextAlignment alignment) {
  switch (alignment) {
    case NSTextAlignmentCenter:
      return TextAlignment::Center;
    case NSTextAlignmentRight:
      return TextAlignment::End;
    default:
      return TextAlignment::Start;
  }
}

/// Resolves an AppKit NSFont consistently across Label rendering and
/// View::MeasureText / MeasureTextLayout / MeasureTextRunsLayout.
NSFont* ResolveMacFont(const std::string& family,
                       double font_size,
                       int font_weight,
                       bool italic);

/// Builds an autoreleased NSAttributedString for rich runs with inherited base
/// options, matching Label::SetTextRuns().
NSAttributedString* BuildMacRunsAttributedString(const std::vector<TextRun>& runs,
                                                 const TextLayoutOptions& options,
                                                 NSColor* default_color,
                                                 bool allow_alignment);

/// Measures baselines, line count, logical bounds, tight CoreText glyph ink
/// bounds, and clipping margins for @p attr_str.
TextLayoutMetrics MeasureMacAttributedStringLayout(NSAttributedString* attr_str,
                                                   double max_width,
                                                   int line_limit,
                                                   double scale_factor,
                                                   bool preserve_horizontal_origin);

}  // namespace nativeapi
