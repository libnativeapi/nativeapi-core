// Label, Button, TextField and ImageView on AppKit.

#include "../../view.h"

#include <algorithm>
#include <cmath>
#include <string>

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
  if (ok && _editor) _editor->impl->Emit(nativeapi::ViewFocusedEvent(_editor->impl->id));
  return ok;
}
- (BOOL)resignFirstResponder {
  BOOL ok = [super resignFirstResponder];
  if (ok && _editor) _editor->impl->Emit(nativeapi::ViewBlurredEvent(_editor->impl->id));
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
  NSTextField* field = [[NSTextField alloc] initWithFrame:NSZeroRect];
  field.stringValue = ToNSString(text);
  field.editable = NO;
  field.selectable = NO;
  field.bezeled = NO;
  field.bordered = NO;
  field.drawsBackground = NO;
  field.lineBreakMode = NSLineBreakByWordWrapping;
  field.cell.wraps = YES;
  field.cell.scrollable = NO;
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

NSFontWeight ToNSFontWeight(int weight) {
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

NSFont* ResolveLabelRunFont(NSFont* fallback_font,
                            const std::optional<std::string>& default_family,
                            double default_size,
                            int default_weight,
                            const TextRun& run) {
  const CGFloat size =
      run.font_size > 0.0
          ? static_cast<CGFloat>(run.font_size)
          : (default_size > 0.0 ? static_cast<CGFloat>(default_size)
                                : (fallback_font ? fallback_font.pointSize
                                                 : [NSFont systemFontSize]));
  const int weight = run.font_weight > 0 ? std::clamp(run.font_weight, 100, 900)
                                         : (default_weight > 0 ? default_weight : 400);
  const NSFontWeight ns_weight = ToNSFontWeight(weight);
  const std::string family =
      !run.font_family.empty() ? run.font_family : default_family.value_or("");
  NSFont* font = nil;
  if (family.empty() || family == "system-ui" || family == "sans-serif") {
    font = [NSFont systemFontOfSize:size weight:ns_weight];
  } else if (family == "monospace" || family == "ui-monospace") {
    font = [NSFont monospacedSystemFontOfSize:size weight:ns_weight];
  } else {
    NSFontDescriptor* desc = [NSFontDescriptor fontDescriptorWithFontAttributes:@{
      NSFontFamilyAttribute : ToNSString(family),
      NSFontTraitsAttribute : @{NSFontWeightTrait : @(ns_weight)},
    }];
    font = [NSFont fontWithDescriptor:desc size:size];
  }
  if (!font) {
    font = [NSFont systemFontOfSize:size weight:ns_weight];
  }
  if (run.italic && font) {
    NSFont* italic_font =
        [[NSFontManager sharedFontManager] convertFont:font toHaveTrait:NSItalicFontMask];
    if (italic_font &&
        (italic_font.fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic) != 0) {
      font = italic_font;
    } else {
      NSFontDescriptor* italic_desc = [font.fontDescriptor
          fontDescriptorWithSymbolicTraits:(font.fontDescriptor.symbolicTraits |
                                            NSFontDescriptorTraitItalic)];
      if (NSFont* desc_font = italic_desc ? [NSFont fontWithDescriptor:italic_desc size:size] : nil) {
        font = desc_font;
      }
    }
  }
  return font;
}

void ApplyLabelTypography(ViewInternal::Impl& impl) {
  NSView* view = impl.platform->view;
  if (![view isKindOfClass:[NSTextField class]]) {
    return;
  }
  NSTextField* field = (NSTextField*)view;
  if (field.isEditable) {
    return;
  }
  auto& p = *impl.platform;
  field.maximumNumberOfLines = p.line_limit > 0 ? static_cast<NSInteger>(p.line_limit) : 0;
  field.lineBreakMode =
      p.line_limit == 1 ? NSLineBreakByTruncatingTail : NSLineBreakByWordWrapping;
  if (!p.text_runs.empty()) {
    NSMutableParagraphStyle* paragraph = [[NSMutableParagraphStyle alloc] init];
    paragraph.alignment = field.alignment;
    paragraph.lineBreakMode = field.lineBreakMode;
    paragraph.lineSpacing = static_cast<CGFloat>(p.line_spacing);
    if (p.line_height > 0.0) {
      paragraph.minimumLineHeight = paragraph.maximumLineHeight = static_cast<CGFloat>(p.line_height);
    }
    NSMutableAttributedString* full = [[NSMutableAttributedString alloc] init];
    for (const auto& run : p.text_runs) {
      NSString* seg = ToNSString(run.text);
      NSMutableDictionary* attrs = [NSMutableDictionary dictionary];
      NSFont* run_font =
          ResolveLabelRunFont(field.font, p.font_family, p.font_size, p.font_weight, run);
      if (run_font) {
        attrs[NSFontAttributeName] = run_font;
      }
      if (run.has_foreground) {
        attrs[NSForegroundColorAttributeName] = ToNSColor(run.foreground);
      } else if (field.textColor) {
        attrs[NSForegroundColorAttributeName] = field.textColor;
      }
      attrs[NSParagraphStyleAttributeName] = paragraph;
      if (run.underline) {
        attrs[NSUnderlineStyleAttributeName] = @(NSUnderlineStyleSingle);
      }
      if (run.strikethrough) {
        attrs[NSStrikethroughStyleAttributeName] = @(NSUnderlineStyleSingle);
      }
      const double track = run.tracking != 0.0 ? run.tracking : p.tracking;
      if (track != 0.0) {
        attrs[NSKernAttributeName] = @(track);
      }
      if (run.italic && run_font &&
          (run_font.fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic) == 0) {
        attrs[NSObliquenessAttributeName] = @(0.2);
      }
      NSAttributedString* piece = [[NSAttributedString alloc] initWithString:seg attributes:attrs];
      [full appendAttributedString:piece];
#if !__has_feature(objc_arc)
      [piece release];
#endif
    }
    field.attributedStringValue = full;
#if !__has_feature(objc_arc)
    [full release];
    [paragraph release];
#endif
    return;
  }
  if (p.line_height > 0.0 || p.line_spacing != 0.0 || p.tracking != 0.0) {
    NSString* text = field.stringValue ?: @"";
    NSMutableParagraphStyle* paragraph = [[NSMutableParagraphStyle alloc] init];
    paragraph.alignment = field.alignment;
    paragraph.lineBreakMode = field.lineBreakMode;
    paragraph.lineSpacing = static_cast<CGFloat>(p.line_spacing);
    if (p.line_height > 0.0) {
      paragraph.minimumLineHeight = paragraph.maximumLineHeight = static_cast<CGFloat>(p.line_height);
    }
    NSMutableDictionary* attrs = [NSMutableDictionary dictionary];
    if (field.font) {
      attrs[NSFontAttributeName] = field.font;
    }
    if (field.textColor) {
      attrs[NSForegroundColorAttributeName] = field.textColor;
    }
    attrs[NSParagraphStyleAttributeName] = paragraph;
    if (p.tracking != 0.0) {
      attrs[NSKernAttributeName] = @(p.tracking);
    }
    NSAttributedString* attributed = [[NSAttributedString alloc] initWithString:text
                                                                     attributes:attrs];
    field.attributedStringValue = attributed;
#if !__has_feature(objc_arc)
    [attributed release];
    [paragraph release];
#endif
  }
}

void ApplyControlFont(ViewInternal::Impl& impl) {
  NSView* view = impl.platform->view;
  if (![view isKindOfClass:[NSControl class]]) {
    return;
  }
  NSControl* control = (NSControl*)view;
  auto& p = *impl.platform;
  const CGFloat default_size =
      [view isKindOfClass:[NSButton class]]
          ? [NSFont systemFontSizeForControlSize:control.controlSize]
          : [NSFont systemFontSize];
  const CGFloat size = p.font_size > 0.0 ? static_cast<CGFloat>(p.font_size) : default_size;
  const bool has_family =
      p.font_family.has_value() && !p.font_family->empty() && *p.font_family != "system-ui";
  const NSFontWeight ns_weight =
      p.font_weight > 0 ? ToNSFontWeight(p.font_weight) : NSFontWeightRegular;

  NSFont* font = nil;
  if (!has_family) {
    font = p.font_weight > 0 ? [NSFont systemFontOfSize:size weight:ns_weight]
                             : [NSFont systemFontOfSize:size];
  } else if (*p.font_family == "monospace" || *p.font_family == "ui-monospace") {
    font = [NSFont monospacedSystemFontOfSize:size weight:ns_weight];
  } else {
    NSString* family_name = ToNSString(*p.font_family);
    NSDictionary* traits = p.font_weight > 0 ? @{NSFontWeightTrait : @(ns_weight)} : @{};
    NSFontDescriptor* desc = [NSFontDescriptor fontDescriptorWithFontAttributes:@{
      NSFontFamilyAttribute : family_name,
      NSFontTraitsAttribute : traits,
    }];
    font = [NSFont fontWithDescriptor:desc size:size];
    if (!font) {
      font = p.font_weight > 0 ? [NSFont systemFontOfSize:size weight:ns_weight]
                               : [NSFont systemFontOfSize:size];
    }
  }
  control.font = font;
  ApplyLabelTypography(impl);
  impl.InvalidateIntrinsicSize();
}

// The text and font properties shared by Label, Button and TextField.

bool SetFieldTextColor(ViewInternal::Impl& impl, Color color) {
  if (impl.platform->text_color.ToRGBA() == color.ToRGBA()) {
    return false;
  }
  NSTextField* field = (NSTextField*)impl.platform->view;
  impl.platform->text_color = color;
  field.textColor = color.a == 0 ? [NSColor textColor] : ToNSColor(color);
  return true;
}

void SetControlFontSize(ViewInternal::Impl& impl, double size) {
  const double clamped = size < 0 ? 0 : size;
  if (impl.platform->font_size == clamped) {
    return;
  }
  impl.platform->font_size = clamped;
  ApplyControlFont(impl);
}

void SetControlFontFamily(ViewInternal::Impl& impl, const std::optional<std::string>& family) {
  if (impl.platform->font_family == family) {
    return;
  }
  impl.platform->font_family = family;
  ApplyControlFont(impl);
}

void SetControlFontWeight(ViewInternal::Impl& impl, int weight) {
  const int clamped = weight <= 0 ? 0 : std::clamp(weight, 100, 900);
  if (impl.platform->font_weight == clamped) {
    return;
  }
  impl.platform->font_weight = clamped;
  ApplyControlFont(impl);
}

}  // namespace

// ---------------------------------------------------------------------------
// Label
// ---------------------------------------------------------------------------

Label::Label(const std::string& text) : View(Adopt(MakeLabel(text))) {}

void Label::SetText(const std::string& text) {
  NSTextField* field = (NSTextField*)pimpl_->platform->view;
  const bool had_runs = !pimpl_->platform->text_runs.empty();
  if (!had_runs && FromNSString(field.stringValue) == text) {
    return;
  }
  pimpl_->platform->text_runs.clear();
  field.stringValue = ToNSString(text);
  ApplyLabelTypography(*pimpl_);
  pimpl_->InvalidateIntrinsicSize();
}

std::string Label::GetText() const {
  return FromNSString(((NSTextField*)pimpl_->platform->view).stringValue);
}

void Label::SetTextColor(Color color) {
  if (SetFieldTextColor(*pimpl_, color)) {
    ApplyLabelTypography(*pimpl_);
  }
}

Color Label::GetTextColor() const {
  return pimpl_->platform->text_color;
}

void Label::SetFontSize(double size) {
  SetControlFontSize(*pimpl_, size);
}

double Label::GetFontSize() const {
  return pimpl_->platform->font_size;
}

void Label::SetFontFamily(const std::optional<std::string>& family) {
  SetControlFontFamily(*pimpl_, family);
}

std::optional<std::string> Label::GetFontFamily() const {
  return pimpl_->platform->font_family;
}

void Label::SetFontWeight(int weight) {
  SetControlFontWeight(*pimpl_, weight);
}

int Label::GetFontWeight() const {
  return pimpl_->platform->font_weight;
}

void Label::SetTextAlignment(TextAlignment alignment) {
  NSTextField* field = (NSTextField*)pimpl_->platform->view;
  const NSTextAlignment next = ToNSTextAlignment(alignment);
  if (field.alignment == next) {
    return;
  }
  field.alignment = next;
  ApplyLabelTypography(*pimpl_);
}

TextAlignment Label::GetTextAlignment() const {
  return FromNSTextAlignment(((NSTextField*)pimpl_->platform->view).alignment);
}

void Label::SetLineLimit(int limit) {
  const int normalized = limit > 0 ? limit : 0;
  if (pimpl_->platform->line_limit == normalized) {
    return;
  }
  pimpl_->platform->line_limit = normalized;
  ApplyLabelTypography(*pimpl_);
  pimpl_->InvalidateIntrinsicSize();
}

int Label::GetLineLimit() const {
  return pimpl_->platform->line_limit;
}

void Label::SetLineHeight(double height) {
  if (!std::isfinite(height) || height < 0.0 || pimpl_->platform->line_height == height) {
    return;
  }
  pimpl_->platform->line_height = height;
  if (height == 0.0 && pimpl_->platform->line_spacing == 0.0 && pimpl_->platform->tracking == 0.0) {
    NSTextField* field = (NSTextField*)pimpl_->platform->view;
    field.stringValue = field.stringValue ?: @"";
  }
  ApplyLabelTypography(*pimpl_);
  pimpl_->InvalidateIntrinsicSize();
}

double Label::GetLineHeight() const {
  return pimpl_->platform->line_height;
}

void Label::SetLineSpacing(double spacing) {
  if (!std::isfinite(spacing)) {
    return;
  }
  if (pimpl_->platform->line_spacing == spacing) {
    return;
  }
  pimpl_->platform->line_spacing = spacing;
  if (spacing == 0.0 && pimpl_->platform->tracking == 0.0) {
    NSTextField* field = (NSTextField*)pimpl_->platform->view;
    field.stringValue = field.stringValue ?: @"";
  }
  ApplyLabelTypography(*pimpl_);
  pimpl_->InvalidateIntrinsicSize();
}

double Label::GetLineSpacing() const {
  return pimpl_->platform->line_spacing;
}

void Label::SetTracking(double tracking) {
  if (!std::isfinite(tracking)) {
    return;
  }
  if (pimpl_->platform->tracking == tracking) {
    return;
  }
  pimpl_->platform->tracking = tracking;
  if (tracking == 0.0 && pimpl_->platform->line_spacing == 0.0) {
    NSTextField* field = (NSTextField*)pimpl_->platform->view;
    field.stringValue = field.stringValue ?: @"";
  }
  ApplyLabelTypography(*pimpl_);
  pimpl_->InvalidateIntrinsicSize();
}

double Label::GetTracking() const {
  return pimpl_->platform->tracking;
}

void Label::SetTextRuns(const std::vector<TextRun>& runs) {
  if (runs.empty()) {
    pimpl_->platform->text_runs.clear();
    ((NSTextField*)pimpl_->platform->view).stringValue = @"";
    ApplyLabelTypography(*pimpl_);
    pimpl_->InvalidateIntrinsicSize();
    return;
  }
  pimpl_->platform->text_runs = runs;
  ApplyLabelTypography(*pimpl_);
  pimpl_->InvalidateIntrinsicSize();
}

void Label::ClearTextRuns() {
  if (pimpl_->platform->text_runs.empty()) {
    return;
  }
  NSTextField* field = (NSTextField*)pimpl_->platform->view;
  std::string plain = FromNSString(field.stringValue);
  pimpl_->platform->text_runs.clear();
  field.stringValue = ToNSString(plain);
  ApplyLabelTypography(*pimpl_);
  pimpl_->InvalidateIntrinsicSize();
}

// ---------------------------------------------------------------------------
// Button
// ---------------------------------------------------------------------------

Button::Button(const std::string& text) : View(Adopt([&] {
  NSButton* button = [[NSButton alloc] initWithFrame:NSZeroRect];
  button.title = ToNSString(text);
  button.bezelStyle = NSBezelStyleRounded;
  [button setButtonType:NSButtonTypeMomentaryPushIn];
  return button;
}())) {}

void Button::SetText(const std::string& text) {
  NSButton* button = (NSButton*)pimpl_->platform->view;
  if (FromNSString(button.title) == text) {
    return;
  }
  button.title = ToNSString(text);
  pimpl_->InvalidateIntrinsicSize();
}

std::string Button::GetText() const {
  return FromNSString(((NSButton*)pimpl_->platform->view).title);
}

void Button::SetFontSize(double size) {
  SetControlFontSize(*pimpl_, size);
}

double Button::GetFontSize() const {
  return pimpl_->platform->font_size;
}

void Button::SetFontFamily(const std::optional<std::string>& family) {
  SetControlFontFamily(*pimpl_, family);
}

std::optional<std::string> Button::GetFontFamily() const {
  return pimpl_->platform->font_family;
}

void Button::SetFontWeight(int weight) {
  SetControlFontWeight(*pimpl_, weight);
}

int Button::GetFontWeight() const {
  return pimpl_->platform->font_weight;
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

void TextField::SetTextColor(Color color) {
  SetFieldTextColor(*pimpl_, color);
}

Color TextField::GetTextColor() const {
  return pimpl_->platform->text_color;
}

void TextField::SetFontSize(double size) {
  SetControlFontSize(*pimpl_, size);
}

double TextField::GetFontSize() const {
  return pimpl_->platform->font_size;
}

void TextField::SetFontFamily(const std::optional<std::string>& family) {
  SetControlFontFamily(*pimpl_, family);
}

std::optional<std::string> TextField::GetFontFamily() const {
  return pimpl_->platform->font_family;
}

void TextField::SetFontWeight(int weight) {
  SetControlFontWeight(*pimpl_, weight);
}

int TextField::GetFontWeight() const {
  return pimpl_->platform->font_weight;
}

void TextField::SetTextAlignment(TextAlignment alignment) {
  ((NSTextField*)pimpl_->platform->view).alignment = ToNSTextAlignment(alignment);
}

TextAlignment TextField::GetTextAlignment() const {
  return FromNSTextAlignment(((NSTextField*)pimpl_->platform->view).alignment);
}

void TextField::SetPlaceholder(const std::optional<std::string>& placeholder) {
  ((NSTextField*)pimpl_->platform->view).placeholderString =
      placeholder ? ToNSString(*placeholder) : nil;
}

std::optional<std::string> TextField::GetPlaceholder() const {
  NSString* placeholder = ((NSTextField*)pimpl_->platform->view).placeholderString;
  if (!placeholder) {
    return std::nullopt;
  }
  return FromNSString(placeholder);
}

void TextField::SetEditable(bool is_editable) {
  ((NSTextField*)pimpl_->platform->view).editable = is_editable;
}

bool TextField::IsEditable() const {
  return ((NSTextField*)pimpl_->platform->view).isEditable;
}

void TextField::SetSecure(bool is_secure) {
  auto& platform = *pimpl_->platform;
  if (platform.secure == is_secure) {
    return;
  }
  // NSSecureTextField is a distinct class: rebuild the control and carry the
  // state over.
  NSTextField* old_field = (NSTextField*)platform.view;
  NSTextField* field = MakeTextField(is_secure, platform.bordered);
  field.stringValue = old_field.stringValue;
  field.placeholderString = old_field.placeholderString;
  field.editable = old_field.isEditable;
  field.enabled = old_field.isEnabled;
  field.alignment = old_field.alignment;
  field.font = old_field.font;
  field.textColor = old_field.textColor;
  field.drawsBackground = old_field.drawsBackground;
  field.backgroundColor = old_field.backgroundColor;
  ApplyMultiline(field, platform.multiline);
  platform.secure = is_secure;
  platform.ReplaceView(field);
#if !__has_feature(objc_arc)
  [field release];
#endif
}

bool TextField::IsSecure() const {
  return pimpl_->platform->secure;
}

void TextField::SetMultiline(bool is_multiline) {
  auto& platform = *pimpl_->platform;
  platform.multiline = is_multiline;
  ApplyMultiline((NSTextField*)platform.view, is_multiline);
  if (platform.bridge) {
    platform.bridge.multiline = is_multiline;
  }
  pimpl_->InvalidateIntrinsicSize();
}

bool TextField::IsMultiline() const {
  return pimpl_->platform->multiline;
}

void TextField::SetBordered(bool is_bordered) {
  auto& platform = *pimpl_->platform;
  if (platform.bordered == is_bordered) {
    return;
  }
  platform.bordered = is_bordered;
  NSTextField* field = (NSTextField*)platform.view;
  field.bezeled = is_bordered;
  if (is_bordered) {
    field.bezelStyle = NSTextFieldSquareBezel;
  }
  field.bordered = is_bordered;
  field.focusRingType = is_bordered ? NSFocusRingTypeDefault : NSFocusRingTypeNone;
  if (pimpl_->background_color.a == 0) {
    field.drawsBackground = field.isEditable && is_bordered;
  }
  pimpl_->InvalidateIntrinsicSize();
}

bool TextField::IsBordered() const {
  return pimpl_->platform->bordered;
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
  pimpl_->platform->image = image;
  ((NSImageView*)pimpl_->platform->view).image =
      image ? (__bridge NSImage*)image->GetNativeObject() : nil;
  pimpl_->InvalidateIntrinsicSize();
}

std::shared_ptr<Image> ImageView::GetImage() const {
  return pimpl_->platform->image;
}

}  // namespace nativeapi
