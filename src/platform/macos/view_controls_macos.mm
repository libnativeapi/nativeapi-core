// Label, Button, TextField and ImageView on AppKit.

#include "../../view.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "font_resolution_macos.h"
#include "view_internal_macos.h"

@interface NativeApiTextView : NSTextView
@property(nonatomic, assign) nativeapi::TextEditor* editor;
@property(nonatomic, copy) NSString* hint;
@property(nonatomic, strong) NSColor* hintColor;
@property(nonatomic, assign) BOOL wrapsHint;
- (CGFloat)documentHeight;
@end

@implementation NativeApiTextView
- (CGFloat)documentHeight {
  NSLayoutManager* layout = self.layoutManager;
  [layout ensureLayoutForTextContainer:self.textContainer];
  CGFloat height = NSMaxY([layout usedRectForTextContainer:self.textContainer]);
  height = MAX(height, NSMaxY(layout.extraLineFragmentRect));
  return ceil(MAX(height, [layout defaultLineHeightForFont:self.font]) + 2*self.textContainerInset.height);
}

- (void)setFrameSize:(NSSize)size {
  [super setFrameSize:size];
  if (_editor) _editor->ReportHeight();
}

- (void)didChangeText {
  [super didChangeText];
  self.needsDisplay = YES;
  if (_editor) _editor->Changed();
}

- (void)setMarkedText:(id)text selectedRange:(NSRange)selection replacementRange:(NSRange)range {
  [super setMarkedText:text selectedRange:selection replacementRange:range];
  self.needsDisplay = YES;
}

- (void)unmarkText {
  [super unmarkText];
  self.needsDisplay = YES;
}

- (void)drawRect:(NSRect)rect {
  [super drawRect:rect];
  if (!self.hint.length || self.string.length || self.hasMarkedText) return;
  NSMutableParagraphStyle* style = [NSParagraphStyle.defaultParagraphStyle mutableCopy];
  style.lineBreakMode = self.wrapsHint ? NSLineBreakByWordWrapping : NSLineBreakByTruncatingTail;
  CGFloat x = self.textContainerInset.width + self.textContainer.lineFragmentPadding;
  NSRect bounds = NSInsetRect(self.bounds, x, self.textContainerInset.height);
  if (!self.wrapsHint) bounds.size.height = ceil([self.layoutManager defaultLineHeightForFont:self.font]);
  [self.hint drawInRect:bounds withAttributes:@{NSFontAttributeName:self.font,
     NSForegroundColorAttributeName:self.hintColor, NSParagraphStyleAttributeName:style}];
#if !__has_feature(objc_arc)
  [style release];
#endif
}

- (void)keyDown:(NSEvent*)event {
  if (!_editor || self.hasMarkedText) {
    [super keyDown:event];
    return;
  }
  NSEventModifierFlags flags = event.modifierFlags;
  if (event.keyCode == 48) {
    if (flags & NSEventModifierFlagShift) [self.window selectPreviousKeyView:self];
    else [self.window selectNextKeyView:self];
    return;
  }
  if (event.keyCode == 53) {
    [self.nextResponder keyDown:event];
    return;
  }
  if ((event.keyCode == 36 || event.keyCode == 76) &&
      !(flags & (NSEventModifierFlagOption | NSEventModifierFlagControl)) &&
      _editor->Submit(flags & NSEventModifierFlagCommand, flags & NSEventModifierFlagShift)) return;
  [super keyDown:event];
}

- (void)paste:(id)sender {
  if (!_editor || !_editor->InterceptPaste()) [super paste:sender];
}

- (BOOL)becomeFirstResponder {
  BOOL ok = [super becomeFirstResponder];
  if (ok && _editor) {
    _editor->impl->platform->becoming_focus = true;
    _editor->impl->Emit(nativeapi::ViewFocusedEvent(_editor->impl->id));
    _editor->impl->NotifyInteractionStateChanged();
    _editor->impl->platform->becoming_focus = false;
  }
  return ok;
}
- (BOOL)resignFirstResponder {
  BOOL ok = [super resignFirstResponder];
  if (ok && _editor) {
    _editor->impl->platform->resigning_focus = true;
    _editor->impl->Emit(nativeapi::ViewBlurredEvent(_editor->impl->id));
    _editor->impl->NotifyInteractionStateChanged();
    _editor->impl->platform->resigning_focus = false;
  }
  return ok;
}

#if !__has_feature(objc_arc)
- (void)dealloc {
  [_hint release];
  [_hintColor release];
  [super dealloc];
}
#endif
@end

namespace nativeapi {

namespace {

NSString* ToNSString(const std::string& text) {
  return [NSString stringWithUTF8String:text.c_str()] ?: @"";
}

std::string FromNSString(NSString* text) {
  return std::string(text.UTF8String ?: "");
}

/// A control the view will own: alloc'd here, adopted by View(NativeControl).
ViewInternal::NativeControl Adopt(NSView* view) {
  view.autoresizingMask = NSViewNotSizable;
#if !__has_feature(objc_arc)
  [view autorelease];
#endif
  return ViewInternal::NativeControl{(__bridge void*)view};
}

NSTextField* MakeLabel(const std::string& text) {
  NativeApiLabelField* field = [[NativeApiLabelField alloc] initWithFrame:NSZeroRect];
  NSString* initial = ToNSString(text);
  field.fullText = initial;
  field.stringValue = initial;
  field.editable = NO;
  field.selectable = NO;
  field.bezeled = NO;
  field.bordered = NO;
  field.drawsBackground = NO;
  field.lineBreakMode = NSLineBreakByWordWrapping;
  field.cell.wraps = YES;
  field.cell.scrollable = NO;
  field.cell.truncatesLastVisibleLine = NO;
  field.usesSingleLineMode = NO;
  field.maximumNumberOfLines = 0;
  return field;
}

NSTextField* MakeTextField(bool secure, bool bordered) {
  NSTextField* field = secure ? [[NativeApiSecureTextField alloc] initWithFrame:NSZeroRect]
                              : [[NativeApiTextField alloc] initWithFrame:NSZeroRect];
  field.editable = YES;
  field.selectable = YES;
  field.bezeled = bordered;
  if (bordered) {
    field.bezelStyle = NSTextFieldSquareBezel;
  }
  field.bordered = bordered;
  field.drawsBackground = bordered;
  field.focusRingType = bordered ? NSFocusRingTypeDefault : NSFocusRingTypeNone;
  return field;
}

void ApplyMultiline(NSTextField* field, bool multiline) {
  field.cell.wraps = multiline;
  field.cell.scrollable = !multiline;
  field.usesSingleLineMode = !multiline;
  field.maximumNumberOfLines = multiline ? 0 : 1;
  field.lineBreakMode = multiline ? NSLineBreakByWordWrapping : NSLineBreakByClipping;
}

NSFont* ResolveLabelRunFont(NSFont* fallback_font,
                            const std::optional<std::string>& default_family,
                            double default_size,
                            int default_weight,
                            const TextRun& run) {
  const double size =
      run.font_size > 0.0
          ? run.font_size
          : (default_size > 0.0 ? default_size
                                : (fallback_font ? static_cast<double>(fallback_font.pointSize)
                                                 : static_cast<double>([NSFont systemFontSize])));
  const int weight = run.font_weight > 0 ? std::clamp(run.font_weight, 100, 900)
                                         : (default_weight > 0 ? default_weight : 400);
  const std::string family =
      !run.font_family.empty() ? run.font_family : default_family.value_or("");
  return ResolveMacFont(family, size, weight, run.italic);
}

NSMutableParagraphStyle* MakeLabelParagraphStyle(NSTextField* field,
                                                 const ViewInternal::Impl& impl) {
  NSMutableParagraphStyle* paragraph = [[NSMutableParagraphStyle alloc] init];
  paragraph.alignment = field.alignment;
  paragraph.lineBreakMode = field.lineBreakMode;
  paragraph.lineSpacing = static_cast<CGFloat>(impl.line_spacing);
  if (impl.line_height > 0.0) {
    paragraph.minimumLineHeight = paragraph.maximumLineHeight =
        static_cast<CGFloat>(impl.line_height);
  }
  return paragraph;
}

NSLineBreakMode LabelSingleLineBreakMode(TextTruncationMode mode) {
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

double MeasureMacSingleLineForLabel(NSFont* font, double tracking, const std::string& candidate) {
  if (candidate.empty()) return 0.0;
  NSString* str = ToNSString(candidate);
  if (str.length == 0) return 0.0;
  NSMutableDictionary* attrs = [NSMutableDictionary dictionaryWithCapacity:3];
  if (font) attrs[NSFontAttributeName] = font;
  if (tracking != 0.0) attrs[NSKernAttributeName] = @(tracking);
  const NSSize sz = [str sizeWithAttributes:attrs];
  return std::max(0.0, static_cast<double>(sz.width));
}

void ApplyLabelTypography(ViewInternal::Impl& impl) {
  NSView* view = impl.platform->view;
  if (![view isKindOfClass:[NSTextField class]]) return;
  NSTextField* field = (NSTextField*)view;
  if (field.isEditable) return;

  NativeApiLabelField* label_field =
      [view isKindOfClass:[NativeApiLabelField class]] ? (NativeApiLabelField*)view : nil;
  if (label_field && label_field.syncingDisplay) return;
  if (label_field) label_field.syncingDisplay = YES;

  const TextTruncationMode mode = NormalizeTextTruncationMode(impl.truncation_mode);
  const std::string full_text =
      label_field && label_field.fullText ? FromNSString(label_field.fullText)
                                          : FromNSString(field.stringValue);
  const bool has_nl = TextContainsNewline(full_text);
  const bool need_manual_truncate =
      impl.line_limit > 0 &&
      (has_nl || (impl.line_limit > 1 &&
                  (mode == TextTruncationMode::Head || mode == TextTruncationMode::Middle)));

  std::string display_text = full_text;
  bool did_truncate_display = false;
  if (need_manual_truncate) {
    const bool visible_border = impl.border_width > 0.0 && impl.border_color.a > 0;
    const double border_inset = visible_border ? impl.border_width : 0.0;
    const double frame_w =
        impl.has_frame ? impl.frame.width : static_cast<double>(field.bounds.size.width);
    const double avail_w =
        frame_w > 0.0 ? std::max(0.5, frame_w - border_inset * 2.0) : 0.0;
    NSFont* font = field.font ?: [NSFont systemFontOfSize:[NSFont systemFontSize]];
    const auto res = TruncateMultilineUtf8(
        full_text, avail_w, impl.line_limit, mode,
        [&](const std::string& candidate) {
          return MeasureMacSingleLineForLabel(font, impl.tracking, candidate);
        });
    display_text = res.text;
    did_truncate_display = res.truncated;
  }

  if (impl.line_limit <= 0) {
    field.maximumNumberOfLines = 0;
    field.usesSingleLineMode = NO;
    field.cell.wraps = YES;
    field.cell.scrollable = NO;
    field.cell.truncatesLastVisibleLine = NO;
    field.lineBreakMode = NSLineBreakByWordWrapping;
  } else if (did_truncate_display) {
    field.maximumNumberOfLines = static_cast<NSInteger>(impl.line_limit);
    field.usesSingleLineMode = (impl.line_limit == 1) ? YES : NO;
    field.cell.wraps = (impl.line_limit > 1) ? YES : NO;
    field.cell.scrollable = NO;
    field.cell.truncatesLastVisibleLine = NO;
    field.lineBreakMode =
        (impl.line_limit == 1) ? NSLineBreakByClipping : NSLineBreakByWordWrapping;
  } else if (impl.line_limit == 1) {
    field.maximumNumberOfLines = 1;
    field.usesSingleLineMode = YES;
    field.cell.wraps = NO;
    field.cell.scrollable = NO;
    field.cell.truncatesLastVisibleLine = (mode != TextTruncationMode::None) ? YES : NO;
    field.lineBreakMode = LabelSingleLineBreakMode(mode);
  } else {
    field.maximumNumberOfLines = static_cast<NSInteger>(impl.line_limit);
    field.usesSingleLineMode = NO;
    field.cell.wraps = YES;
    field.cell.scrollable = NO;
    field.cell.truncatesLastVisibleLine = (mode == TextTruncationMode::Tail) ? YES : NO;
    field.lineBreakMode = NSLineBreakByWordWrapping;
  }
  if ([field.cell isKindOfClass:[NativeApiLabelCell class]]) {
    ((NativeApiLabelCell*)field.cell).labelMaxLines = field.maximumNumberOfLines;
  }

  if (label_field) {
    label_field.usesTruncatedDisplay = did_truncate_display ? YES : NO;
  }

  if (impl.text_runs.empty() && impl.line_height <= 0.0 && impl.line_spacing == 0.0 &&
      impl.tracking == 0.0) {
    NSString* target = ToNSString(display_text);
    if (![field.stringValue isEqualToString:target]) {
      field.stringValue = target;
    }
    field.needsDisplay = YES;
    if (label_field) label_field.syncingDisplay = NO;
    return;
  }
  NSMutableParagraphStyle* paragraph = MakeLabelParagraphStyle(field, impl);
  if (!impl.text_runs.empty() && !did_truncate_display) {
    NSMutableAttributedString* full = [[NSMutableAttributedString alloc] init];
    for (const auto& run : impl.text_runs) {
      NSMutableDictionary* attrs = [NSMutableDictionary dictionary];
      NSFont* run_font = ResolveLabelRunFont(field.font, impl.font_family, impl.font_size,
                                             impl.font_weight, run);
      if (run_font) attrs[NSFontAttributeName] = run_font;
      if (run.has_foreground) {
        attrs[NSForegroundColorAttributeName] = ToNSColor(run.foreground);
      } else if (field.textColor) {
        attrs[NSForegroundColorAttributeName] = field.textColor;
      }
      attrs[NSParagraphStyleAttributeName] = paragraph;
      if (run.underline) attrs[NSUnderlineStyleAttributeName] = @(NSUnderlineStyleSingle);
      if (run.strikethrough) attrs[NSStrikethroughStyleAttributeName] = @(NSUnderlineStyleSingle);
      const double track = run.tracking != 0.0 ? run.tracking : impl.tracking;
      if (track != 0.0) attrs[NSKernAttributeName] = @(track);
      if (run.italic && run_font &&
          (run_font.fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic) == 0) {
        attrs[NSObliquenessAttributeName] = @(0.2);
      }
      NSAttributedString* piece = [[NSAttributedString alloc] initWithString:ToNSString(run.text)
                                                                  attributes:attrs];
      [full appendAttributedString:piece];
#if !__has_feature(objc_arc)
      [piece release];
#endif
    }
    field.attributedStringValue = full;
#if !__has_feature(objc_arc)
    [full release];
#endif
  } else {
    NSMutableDictionary* attrs = [NSMutableDictionary dictionary];
    if (field.font) attrs[NSFontAttributeName] = field.font;
    if (field.textColor) attrs[NSForegroundColorAttributeName] = field.textColor;
    attrs[NSParagraphStyleAttributeName] = paragraph;
    if (impl.tracking != 0.0) attrs[NSKernAttributeName] = @(impl.tracking);
    NSAttributedString* attributed =
        [[NSAttributedString alloc] initWithString:ToNSString(display_text) attributes:attrs];
    field.attributedStringValue = attributed;
#if !__has_feature(objc_arc)
    [attributed release];
#endif
  }
#if !__has_feature(objc_arc)
  [paragraph release];
#endif
  if (label_field) label_field.syncingDisplay = NO;
}

void ApplyControlFont(ViewInternal::Impl& impl) {
  NSView* view = impl.platform->view;
  if (![view isKindOfClass:[NSControl class]]) return;
  NSControl* control = (NSControl*)view;
  const double default_size =
      [view isKindOfClass:[NSButton class]]
          ? static_cast<double>([NSFont systemFontSizeForControlSize:control.controlSize])
          : static_cast<double>([NSFont systemFontSize]);
  const double size = impl.font_size > 0.0 ? impl.font_size : default_size;
  const std::string family = impl.font_family.value_or("");
  const int weight = impl.font_weight > 0 ? impl.font_weight : 400;
  NSFont* font = ResolveMacFont(family, size, weight, false);
  if (font) {
    control.font = font;
  }
  ApplyLabelTypography(impl);
}

}  // namespace

// ---------------------------------------------------------------------------
// Shared control platform seam
// ---------------------------------------------------------------------------

void View::Impl::ApplyNativeTextColor() {
  NSView* view = platform->view;
  if (![view isKindOfClass:[NSTextField class]]) return;
  NSTextField* field = (NSTextField*)view;
  field.textColor = text_color.a == 0 ? [NSColor textColor] : ToNSColor(text_color);
  if (!field.isEditable) ApplyLabelTypography(*this);
}

void View::Impl::ApplyNativeFont() {
  ApplyControlFont(*this);
}

void View::Impl::ApplyNativeTextAlignment() {
  NSView* view = platform->view;
  if (![view isKindOfClass:[NSTextField class]]) return;
  NSTextField* field = (NSTextField*)view;
  field.alignment = ToNSTextAlignment(text_alignment);
  if (!field.isEditable) ApplyLabelTypography(*this);
}

void View::Impl::ApplyNativeTextVerticalAlignment() {
  NSView* view = platform->view;
  if (![view isKindOfClass:[NativeApiLabelField class]]) return;
  NativeApiLabelCell* cell = (NativeApiLabelCell*)((NSTextField*)view).cell;
  if ([cell isKindOfClass:[NativeApiLabelCell class]]) {
    cell.verticalAlignment = text_vertical_alignment;
    view.needsDisplay = YES;
  }
}

TextLayoutMetrics View::Impl::GetNativeLabelTextLayoutMetrics() const {
  @autoreleasepool {
    TextLayoutMetrics invalid{};
    NSView* view = platform ? platform->view : nil;
    if (!view || ![view isKindOfClass:[NSTextField class]]) {
      return invalid;
    }
    NSTextField* field = (NSTextField*)view;
    if (field.isEditable) {
      return invalid;
    }
    const bool visible_border = border_width > 0.0 && border_color.a > 0;
    const double border_inset = visible_border ? border_width : 0.0;
    const EdgeInsets insets = EdgeInsets::All(border_inset);

    double scale = 1.0;
    if (field.window) {
      scale = static_cast<double>(field.window.backingScaleFactor);
    } else if ([NSScreen mainScreen]) {
      scale = static_cast<double>([NSScreen mainScreen].backingScaleFactor);
    }
    if (scale <= 0.0) scale = 1.0;

    const Rectangle current_frame = has_frame ? frame : GetNativeFrame();
    const double content_w = std::max(0.0, current_frame.width - insets.left - insets.right);
    const double content_h = std::max(0.0, current_frame.height - insets.top - insets.bottom);
    const bool has_width = current_frame.width > 0.0;
    const bool has_height = current_frame.height > 0.0;

    TextLayoutOptions opts{};
    opts.font_family = font_family.value_or("");
    opts.font_size = font_size;
    opts.font_weight = font_weight > 0 ? font_weight : 400;
    opts.italic = false;
    opts.max_width = has_width ? content_w : 0.0;
    opts.line_limit = line_limit;
    opts.line_height = line_height;
    opts.line_spacing = line_spacing;
    opts.tracking = tracking;
    opts.scale_factor = scale;
    opts.text_alignment = text_alignment;

    NSAttributedString* attr = nil;
    if (!text_runs.empty()) {
      attr = BuildMacRunsAttributedString(text_runs, opts, field.textColor, has_width);
    } else {
      const std::string plain = FromNSString(field.stringValue);
      if (!plain.empty()) {
        TextRun single;
        single.text = plain;
        single.font_family = opts.font_family;
        single.font_size = opts.font_size;
        single.font_weight = opts.font_weight;
        single.tracking = opts.tracking;
        attr = BuildMacRunsAttributedString({single}, opts, field.textColor, has_width);
      }
    }

    TextLayoutMetrics metrics =
        MeasureMacAttributedStringLayout(attr, opts.max_width, opts.line_limit, scale, has_width);
    metrics.content_insets = insets;

    double offset_y = insets.top;
    if (has_height && metrics.line_count > 0) {
      switch (text_vertical_alignment) {
        case TextVerticalAlignment::Center:
          offset_y = insets.top + (content_h - metrics.size.height) * 0.5;
          break;
        case TextVerticalAlignment::Bottom:
          offset_y = insets.top + (content_h - metrics.size.height);
          break;
        case TextVerticalAlignment::Top:
        default:
          offset_y = insets.top;
          break;
      }
    }
    const double offset_x = insets.left;
    metrics.logical_bounds.x += offset_x;
    metrics.logical_bounds.y += offset_y;
    if (metrics.line_count > 0) {
      metrics.first_baseline += offset_y;
      metrics.last_baseline += offset_y;
    }
    if (metrics.ink_bounds.width > 0.0 || metrics.ink_bounds.height > 0.0) {
      metrics.ink_bounds.x += offset_x;
      metrics.ink_bounds.y += offset_y;
    } else {
      metrics.ink_bounds.x = metrics.logical_bounds.x;
      metrics.ink_bounds.y = metrics.logical_bounds.y;
    }
    return metrics;
  }
}

void View::Impl::Platform::SyncLabelDisplay() {
  if (impl) {
    ApplyLabelTypography(*impl);
  }
}

void View::Impl::ApplyNativeLabelTypography(double) {
  if (text_runs.empty() && line_height == 0.0 && line_spacing == 0.0 && tracking == 0.0) {
    NSTextField* field = (NSTextField*)platform->view;
    if ([field isKindOfClass:[NativeApiLabelField class]]) {
      NativeApiLabelField* label = (NativeApiLabelField*)field;
      field.stringValue = label.fullText ?: @"";
    } else {
      field.stringValue = field.stringValue ?: @"";
    }
  }
  ApplyLabelTypography(*this);
}

// ---------------------------------------------------------------------------
// Label
// ---------------------------------------------------------------------------

Label::Label(const std::string& text) : View(Adopt(MakeLabel(text))) {
  if (pimpl_ && pimpl_->platform &&
      [pimpl_->platform->view isKindOfClass:[NativeApiLabelField class]]) {
    ((NativeApiLabelField*)pimpl_->platform->view).impl = pimpl_.get();
  }
}

void Label::SetText(const std::string& text) {
  NativeApiLabelField* field = (NativeApiLabelField*)pimpl_->platform->view;
  const bool had_runs = !pimpl_->text_runs.empty();
  if (!had_runs && FromNSString(field.fullText) == text) return;
  pimpl_->text_runs.clear();
  NSString* ns = ToNSString(text);
  field.fullText = ns;
  field.stringValue = ns;
  ApplyLabelTypography(*pimpl_);
  pimpl_->InvalidateIntrinsicSize();
}

std::string Label::GetText() const {
  NativeApiLabelField* field = (NativeApiLabelField*)pimpl_->platform->view;
  return FromNSString(field.fullText ?: field.stringValue);
}

void Label::SetTextRuns(const std::vector<TextRun>& runs) {
  pimpl_->text_runs = runs;
  std::string combined;
  for (const auto& run : runs) combined += run.text;
  NativeApiLabelField* field = (NativeApiLabelField*)pimpl_->platform->view;
  NSString* ns = ToNSString(combined);
  field.fullText = ns;
  if (runs.empty()) field.stringValue = @"";
  ApplyLabelTypography(*pimpl_);
  pimpl_->InvalidateIntrinsicSize();
}

void Label::ClearTextRuns() {
  if (pimpl_->text_runs.empty()) return;
  NativeApiLabelField* field = (NativeApiLabelField*)pimpl_->platform->view;
  pimpl_->text_runs.clear();
  field.stringValue = field.fullText ?: @"";
  ApplyLabelTypography(*pimpl_);
  pimpl_->InvalidateIntrinsicSize();
}

// ---------------------------------------------------------------------------
// Button
// ---------------------------------------------------------------------------

Button::Button(const std::string& text) : View(Adopt([&] {
  NativeApiButton* button = [[NativeApiButton alloc] initWithFrame:NSZeroRect];
  button.isCheckbox = NO;
  button.title = ToNSString(text);
  button.bezelStyle = NSBezelStyleRounded;
  [button setButtonType:NSButtonTypeMomentaryPushIn];
  return button;
}())) {}

void Button::SetText(const std::string& text) {
  NSButton* button = (NSButton*)pimpl_->platform->view;
  if (FromNSString(button.title) == text) return;
  button.title = ToNSString(text);
  pimpl_->InvalidateIntrinsicSize();
}

std::string Button::GetText() const {
  return FromNSString(((NSButton*)pimpl_->platform->view).title);
}

// ---------------------------------------------------------------------------
// TextField
// ---------------------------------------------------------------------------

namespace {
ViewInternal::NativeControl CreateTextEditor() {
  NSScrollView* scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 200, 80)];
  scroll.hasVerticalScroller = YES;
  scroll.autohidesScrollers = YES;
  NativeApiTextView* view = [[NativeApiTextView alloc] initWithFrame:scroll.contentView.bounds];
  view.richText = NO;
  view.allowsUndo = YES;
  view.verticallyResizable = YES;
  view.horizontallyResizable = NO;
  view.autoresizingMask = NSViewWidthSizable;
  view.textContainer.containerSize = NSMakeSize(scroll.contentSize.width, CGFLOAT_MAX);
  view.textContainer.widthTracksTextView = YES;
  scroll.documentView = view;
#if __has_feature(objc_arc)
  return {(void*)CFAutorelease((__bridge_retained CFTypeRef)scroll)};
#else
  [view release];
  return Adopt(scroll);
#endif
}
}  // namespace

TextView::TextView(const std::string& text) : View(CreateTextEditor()) {
  auto* view = (NativeApiTextView*)((NSScrollView*)pimpl_->platform->view).documentView;
  pimpl_->editor = std::make_shared<TextEditor>(pimpl_.get());
  auto* state = pimpl_->editor.get();
  view.string = ToNSString(text);
  state->read = [view] { return FromNSString(view.string); };
  state->write = [view](const std::string& value) {
    view.string = ToNSString(value);
    view.needsDisplay = YES;
  };
  state->select_all = [view] { [view selectAll:nil]; };
  state->paste = [view] { [view paste:nil]; };
  state->marked = [view] { return view.hasMarkedText == YES; };
  state->measure = [view] { return [view documentHeight]; };
  state->apply = [view, state] {
    auto color = [](Color c) {
      return [NSColor colorWithSRGBRed:c.r/255.0 green:c.g/255.0 blue:c.b/255.0 alpha:c.a/255.0];
    };
    view.editable = state->editable;
    view.selectable = state->editable || state->selectable;
    view.font = [NSFont systemFontOfSize:state->font_size];
    NSMutableParagraphStyle* style = [NSParagraphStyle.defaultParagraphStyle mutableCopy];
    style.minimumLineHeight = style.maximumLineHeight = state->line_height;
    view.defaultParagraphStyle = style;
    [view.textStorage addAttribute:NSParagraphStyleAttributeName value:style
                              range:NSMakeRange(0, view.string.length)];
#if !__has_feature(objc_arc)
    [style release];
#endif
    view.selectedTextAttributes = @{NSBackgroundColorAttributeName: color(state->selection_color)};
    view.hint = ToNSString(state->placeholder.value_or(""));
    view.wrapsHint = state->placeholder_wrapped;
    view.hintColor = color(state->placeholder_color);
    view.accessibilityPlaceholderValue = view.hint;
    view.accessibilityIdentifier = ToNSString(state->accessibility_identifier.value_or(""));
    view.needsDisplay = YES;
  };
  state->detach = [view] { view.editor = nullptr; };
  state->apply();
  view.editor = state;
}

TextField::TextField(const std::string& text) : View(Adopt([&] {
  NSTextField* field = MakeTextField(false, true);
  field.stringValue = ToNSString(text);
  ApplyMultiline(field, false);
  return field;
}())) {}

void TextField::SetText(const std::string& text) {
  NSTextField* field = (NSTextField*)pimpl_->platform->view;
  if (FromNSString(field.stringValue) == text) {
    return;
  }
  field.stringValue = ToNSString(text);
}

std::string TextField::GetText() const {
  return FromNSString(((NSTextField*)pimpl_->platform->view).stringValue);
}

void TextField::SetPlaceholder(const std::optional<std::string>& placeholder) {
  if (pimpl_->placeholder == placeholder) return;
  pimpl_->placeholder = placeholder;
  ((NSTextField*)pimpl_->platform->view).placeholderString =
      placeholder ? ToNSString(*placeholder) : nil;
}

void TextField::SetEditable(bool is_editable) {
  if (pimpl_->editable == is_editable) return;
  pimpl_->editable = is_editable;
  ((NSTextField*)pimpl_->platform->view).editable = is_editable;
}

void TextField::SetSecure(bool is_secure) {
  auto& platform = *pimpl_->platform;
  if (pimpl_->secure == is_secure) return;
  // NSSecureTextField is a distinct class: rebuild the control and carry the
  // state over.
  NSTextField* old_field = (NSTextField*)platform.view;
  NSTextField* field = MakeTextField(is_secure, pimpl_->bordered);
  field.stringValue = old_field.stringValue;
  field.placeholderString = old_field.placeholderString;
  field.editable = old_field.isEditable;
  field.enabled = old_field.isEnabled;
  field.alignment = old_field.alignment;
  field.font = old_field.font;
  field.textColor = old_field.textColor;
  field.drawsBackground = old_field.drawsBackground;
  field.backgroundColor = old_field.backgroundColor;
  ApplyMultiline(field, pimpl_->multiline);
  pimpl_->secure = is_secure;
  platform.ReplaceView(field);
#if !__has_feature(objc_arc)
  [field release];
#endif
}

void TextField::SetMultiline(bool is_multiline) {
  auto& platform = *pimpl_->platform;
  pimpl_->multiline = is_multiline;
  ApplyMultiline((NSTextField*)platform.view, is_multiline);
  if (platform.bridge) platform.bridge.multiline = is_multiline;
  pimpl_->InvalidateIntrinsicSize();
}

void TextField::SetBordered(bool is_bordered) {
  auto& platform = *pimpl_->platform;
  if (pimpl_->bordered == is_bordered) return;
  pimpl_->bordered = is_bordered;
  NSTextField* field = (NSTextField*)platform.view;
  field.bezeled = is_bordered;
  if (is_bordered) field.bezelStyle = NSTextFieldSquareBezel;
  field.bordered = is_bordered;
  field.focusRingType = is_bordered ? NSFocusRingTypeDefault : NSFocusRingTypeNone;
  if (pimpl_->background_color.a == 0) {
    field.drawsBackground = field.isEditable && is_bordered;
  }
  pimpl_->InvalidateIntrinsicSize();
}

void TextField::SetSelection(TextRange range) {
  NSTextField* field = (NSTextField*)pimpl_->platform->view;
  NSText* editor = field.currentEditor;
  if (!editor) {
    return;
  }
  const NSUInteger total = editor.string.length;
  const NSUInteger start = range.start > total ? total : static_cast<NSUInteger>(range.start);
  const NSUInteger max_len = total - start;
  const NSUInteger len = range.length > max_len ? max_len : static_cast<NSUInteger>(range.length);
  editor.selectedRange = NSMakeRange(start, len);
}

TextRange TextField::GetSelection() const {
  NSTextField* field = (NSTextField*)pimpl_->platform->view;
  NSText* editor = field.currentEditor;
  if (!editor) {
    return TextRange{0, 0};
  }
  const NSRange sel = editor.selectedRange;
  if (sel.location == NSNotFound) {
    return TextRange{0, 0};
  }
  return TextRange{static_cast<size_t>(sel.location), static_cast<size_t>(sel.length)};
}

bool TextField::IsComposing() const {
  NSTextField* field = (NSTextField*)pimpl_->platform->view;
  NSText* editor = field.currentEditor;
  if (!editor || ![editor conformsToProtocol:@protocol(NSTextInputClient)]) {
    return false;
  }
  return [(id<NSTextInputClient>)editor hasMarkedText] == YES;
}

// ---------------------------------------------------------------------------
// ImageView
// ---------------------------------------------------------------------------

ImageView::ImageView() : View(Adopt([] {
  NSImageView* view = [[NSImageView alloc] initWithFrame:NSZeroRect];
  view.imageScaling = NSImageScaleProportionallyUpOrDown;
  view.imageAlignment = NSImageAlignCenter;
  return view;
}())) {}

void ImageView::SetImage(std::shared_ptr<Image> image) {
  pimpl_->image = image;
  ((NSImageView*)pimpl_->platform->view).image =
      image ? (__bridge NSImage*)image->GetNativeObject() : nil;
  pimpl_->InvalidateIntrinsicSize();
}

}  // namespace nativeapi
