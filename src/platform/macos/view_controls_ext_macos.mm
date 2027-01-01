// Toggle, Checkbox, Slider, Picker, ProgressBar, and Separator on AppKit.

#include "../../view_controls.h"

#ifndef NATIVEAPI_EXCLUDE_VIEW_CONTROLS

#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "view_internal_macos.h"

namespace nativeapi {

namespace {

static const void* kExtControlTargetKey = &kExtControlTargetKey;

NSString* ToNSString(const std::string& text) {
  return [NSString stringWithUTF8String:text.c_str()] ?: @"";
}

ViewInternal::NativeControl Adopt(NSView* view) {
  view.autoresizingMask = NSViewNotSizable;
#if !__has_feature(objc_arc)
  [view autorelease];
#endif
  return ViewInternal::NativeControl{(__bridge void*)view};
}

}  // namespace

}  // namespace nativeapi

@interface NativeApiSeparatorBox : NSBox
@property(nonatomic) BOOL vertical;
@end

@implementation NativeApiSeparatorBox
- (NSSize)intrinsicContentSize {
  return self.vertical ? NSMakeSize(1.0, NSViewNoIntrinsicMetric)
                       : NSMakeSize(NSViewNoIntrinsicMetric, 1.0);
}
@end

@interface NativeApiExtControlTarget : NSObject {
 @public
  std::function<void(bool)> boolCallback;
  std::function<void(double)> doubleCallback;
  std::function<void(int)> intCallback;
}
- (void)toggleChanged:(id)sender;
- (void)checkboxChanged:(id)sender;
- (void)sliderChanged:(id)sender;
- (void)pickerChanged:(id)sender;
@end

@implementation NativeApiExtControlTarget
- (void)toggleChanged:(id)sender {
  if (!boolCallback || ![sender isKindOfClass:[NSSwitch class]]) {
    return;
  }
  NSSwitch* sw = (NSSwitch*)sender;
  auto cb = boolCallback;
  cb(sw.state == NSControlStateValueOn);
}

- (void)checkboxChanged:(id)sender {
  if (!boolCallback || ![sender isKindOfClass:[NSButton class]]) {
    return;
  }
  NSButton* btn = (NSButton*)sender;
  auto cb = boolCallback;
  cb(btn.state == NSControlStateValueOn);
}

- (void)sliderChanged:(id)sender {
  if (!doubleCallback || ![sender isKindOfClass:[NSSlider class]]) {
    return;
  }
  NSSlider* slider = (NSSlider*)sender;
  auto cb = doubleCallback;
  cb(slider.doubleValue);
}

- (void)pickerChanged:(id)sender {
  if (!intCallback || ![sender isKindOfClass:[NSPopUpButton class]]) {
    return;
  }
  NSPopUpButton* popup = (NSPopUpButton*)sender;
  auto cb = intCallback;
  cb(static_cast<int>(popup.indexOfSelectedItem));
}
@end

namespace nativeapi {

namespace {

NativeApiExtControlTarget* EnsureTarget(NSControl* control) {
  auto* target =
      (NativeApiExtControlTarget*)objc_getAssociatedObject(control, kExtControlTargetKey);
  if (!target) {
    target = [NativeApiExtControlTarget new];
    objc_setAssociatedObject(control, kExtControlTargetKey, target,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
#if !__has_feature(objc_arc)
    [target release];
#endif
  }
  return target;
}

void ClearTarget(NSControl* control) {
  if (!control) {
    return;
  }
  control.target = nil;
  control.action = nullptr;
  objc_setAssociatedObject(control, kExtControlTargetKey, nil, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

}  // namespace

namespace detail {

// ---------------------------------------------------------------------------
// Toggle (NSSwitch)
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeToggle(bool is_checked) {
  NativeApiSwitch* sw = [[NativeApiSwitch alloc] initWithFrame:NSZeroRect];
  sw.state = is_checked ? NSControlStateValueOn : NSControlStateValueOff;
  return Adopt(sw);
}

void ApplyNativeToggleChecked(ViewInternal::Impl& impl, bool is_checked) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if ([view isKindOfClass:[NSSwitch class]]) {
    ((NSSwitch*)view).state = is_checked ? NSControlStateValueOn : NSControlStateValueOff;
  }
}

bool TryReadNativeToggleChecked(const ViewInternal::Impl& impl, bool* out_checked) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if (![view isKindOfClass:[NSSwitch class]] || !out_checked) {
    return false;
  }
  *out_checked = (((NSSwitch*)view).state == NSControlStateValueOn);
  return true;
}

void HookNativeToggle(ViewInternal::Impl& impl, std::function<void(bool)> on_change) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if (![view isKindOfClass:[NSSwitch class]]) {
    return;
  }
  NSSwitch* sw = (NSSwitch*)view;
  if (!on_change) {
    ClearTarget(sw);
    return;
  }
  NativeApiExtControlTarget* target = EnsureTarget(sw);
  target->boolCallback = std::move(on_change);
  sw.target = target;
  sw.action = @selector(toggleChanged:);
}

// ---------------------------------------------------------------------------
// Checkbox (NSButton switch)
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeCheckbox(const std::string& text, bool is_checked) {
  NativeApiButton* btn = [[NativeApiButton alloc] initWithFrame:NSZeroRect];
  btn.isCheckbox = YES;
  [btn setButtonType:NSButtonTypeSwitch];
  btn.title = ToNSString(text);
  btn.state = is_checked ? NSControlStateValueOn : NSControlStateValueOff;
  return Adopt(btn);
}

void ApplyNativeCheckboxText(ViewInternal::Impl& impl, const std::string& text) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if ([view isKindOfClass:[NSButton class]]) {
    ((NSButton*)view).title = ToNSString(text);
  }
}

void ApplyNativeCheckboxChecked(ViewInternal::Impl& impl, bool is_checked) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if ([view isKindOfClass:[NSButton class]]) {
    ((NSButton*)view).state = is_checked ? NSControlStateValueOn : NSControlStateValueOff;
  }
}

bool TryReadNativeCheckboxChecked(const ViewInternal::Impl& impl, bool* out_checked) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if (![view isKindOfClass:[NSButton class]] || !out_checked) {
    return false;
  }
  *out_checked = (((NSButton*)view).state == NSControlStateValueOn);
  return true;
}

void HookNativeCheckbox(ViewInternal::Impl& impl, std::function<void(bool)> on_change) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if (![view isKindOfClass:[NSButton class]]) {
    return;
  }
  NSButton* btn = (NSButton*)view;
  if (!on_change) {
    ClearTarget(btn);
    return;
  }
  NativeApiExtControlTarget* target = EnsureTarget(btn);
  target->boolCallback = std::move(on_change);
  btn.target = target;
  btn.action = @selector(checkboxChanged:);
}

// ---------------------------------------------------------------------------
// Slider (NSSlider)
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeSlider(double min_value, double max_value, double value) {
  NSSlider* slider = [[NSSlider alloc] initWithFrame:NSZeroRect];
  slider.sliderType = NSSliderTypeLinear;
  slider.minValue = min_value;
  slider.maxValue = max_value;
  slider.doubleValue = value;
  slider.continuous = YES;
  return Adopt(slider);
}

void ApplyNativeSliderRange(ViewInternal::Impl& impl, double min_value, double max_value) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if ([view isKindOfClass:[NSSlider class]]) {
    NSSlider* slider = (NSSlider*)view;
    slider.minValue = min_value;
    slider.maxValue = max_value;
  }
}

void ApplyNativeSliderValue(ViewInternal::Impl& impl, double value) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if ([view isKindOfClass:[NSSlider class]]) {
    ((NSSlider*)view).doubleValue = value;
  }
}

void ApplyNativeSliderStep(ViewInternal::Impl& impl,
                           double step,
                           double min_value,
                           double max_value) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if (![view isKindOfClass:[NSSlider class]]) {
    return;
  }
  NSSlider* slider = (NSSlider*)view;
  if (step > 0.0 && max_value > min_value) {
    const double raw_ticks = std::floor((max_value - min_value) / step) + 1.0;
    if (raw_ticks >= 2.0 && raw_ticks <= 201.0) {
      slider.numberOfTickMarks = static_cast<NSInteger>(raw_ticks);
      slider.allowsTickMarkValuesOnly = YES;
      return;
    }
  }
  slider.numberOfTickMarks = 0;
  slider.allowsTickMarkValuesOnly = NO;
}

void HookNativeSlider(ViewInternal::Impl& impl, std::function<void(double)> on_change) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if (![view isKindOfClass:[NSSlider class]]) {
    return;
  }
  NSSlider* slider = (NSSlider*)view;
  if (!on_change) {
    ClearTarget(slider);
    return;
  }
  NativeApiExtControlTarget* target = EnsureTarget(slider);
  target->doubleCallback = std::move(on_change);
  slider.target = target;
  slider.action = @selector(sliderChanged:);
}

// ---------------------------------------------------------------------------
// Picker (NSPopUpButton)
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativePicker() {
  NativeApiPopUpButton* popup = [[NativeApiPopUpButton alloc] initWithFrame:NSZeroRect
                                                                  pullsDown:NO];
  popup.autoenablesItems = NO;
  return Adopt(popup);
}

void ApplyNativePickerItems(ViewInternal::Impl& impl,
                            const std::vector<std::string>& items,
                            int selected_index) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if (![view isKindOfClass:[NSPopUpButton class]]) {
    return;
  }
  NSPopUpButton* popup = (NSPopUpButton*)view;
  [popup removeAllItems];
  NSMenu* menu = popup.menu;
  for (const auto& item : items) {
    NSMenuItem* menu_item = [[NSMenuItem alloc] initWithTitle:ToNSString(item)
                                                       action:nullptr
                                                keyEquivalent:@""];
    [menu addItem:menu_item];
#if !__has_feature(objc_arc)
    [menu_item release];
#endif
  }
  if (selected_index >= 0 && selected_index < static_cast<int>(items.size())) {
    [popup selectItemAtIndex:static_cast<NSInteger>(selected_index)];
  } else {
    [popup selectItem:nil];
  }
}

void ApplyNativePickerSelectedIndex(ViewInternal::Impl& impl, int selected_index) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if (![view isKindOfClass:[NSPopUpButton class]]) {
    return;
  }
  NSPopUpButton* popup = (NSPopUpButton*)view;
  if (selected_index >= 0 && selected_index < static_cast<int>(popup.numberOfItems)) {
    [popup selectItemAtIndex:static_cast<NSInteger>(selected_index)];
  } else {
    [popup selectItem:nil];
  }
}

bool TryReadNativePickerSelectedIndex(const ViewInternal::Impl& impl, int* out_index) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if (![view isKindOfClass:[NSPopUpButton class]] || !out_index) {
    return false;
  }
  *out_index = static_cast<int>(((NSPopUpButton*)view).indexOfSelectedItem);
  return true;
}

void HookNativePicker(ViewInternal::Impl& impl, std::function<void(int)> on_change) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if (![view isKindOfClass:[NSPopUpButton class]]) {
    return;
  }
  NSPopUpButton* popup = (NSPopUpButton*)view;
  if (!on_change) {
    ClearTarget(popup);
    return;
  }
  NativeApiExtControlTarget* target = EnsureTarget(popup);
  target->intCallback = std::move(on_change);
  popup.target = target;
  popup.action = @selector(pickerChanged:);
}

// ---------------------------------------------------------------------------
// ProgressBar (NSProgressIndicator)
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeProgressBar(double value) {
  NSProgressIndicator* indicator = [[NSProgressIndicator alloc] initWithFrame:NSZeroRect];
  indicator.style = NSProgressIndicatorStyleBar;
  indicator.minValue = 0.0;
  indicator.maxValue = 1.0;
  indicator.doubleValue = value;
  indicator.indeterminate = NO;
  indicator.displayedWhenStopped = YES;
  return Adopt(indicator);
}

void ApplyNativeProgressBarValue(ViewInternal::Impl& impl, double value) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if ([view isKindOfClass:[NSProgressIndicator class]]) {
    ((NSProgressIndicator*)view).doubleValue = value;
  }
}

void ApplyNativeProgressBarIndeterminate(ViewInternal::Impl& impl, bool is_indeterminate) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if (![view isKindOfClass:[NSProgressIndicator class]]) {
    return;
  }
  NSProgressIndicator* indicator = (NSProgressIndicator*)view;
  indicator.indeterminate = is_indeterminate ? YES : NO;
  if (is_indeterminate) {
    [indicator startAnimation:nil];
  } else {
    [indicator stopAnimation:nil];
  }
}

// ---------------------------------------------------------------------------
// Separator (NSBoxSeparator)
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeSeparator(SeparatorOrientation orientation) {
  const BOOL vertical = orientation == SeparatorOrientation::Vertical ? YES : NO;
  const NSRect initial_frame = vertical ? NSMakeRect(0.0, 0.0, 1.0, 100.0)
                                        : NSMakeRect(0.0, 0.0, 100.0, 1.0);
  NativeApiSeparatorBox* box = [[NativeApiSeparatorBox alloc] initWithFrame:initial_frame];
  box.boxType = NSBoxSeparator;
  box.vertical = vertical;
  return Adopt(box);
}

void ApplyNativeSeparatorOrientation(ViewInternal::Impl& impl, SeparatorOrientation orientation) {
  NSView* view = impl.platform ? impl.platform->view : nil;
  if (![view isKindOfClass:[NativeApiSeparatorBox class]]) {
    return;
  }
  NativeApiSeparatorBox* box = (NativeApiSeparatorBox*)view;
  const BOOL vertical = orientation == SeparatorOrientation::Vertical ? YES : NO;
  box.vertical = vertical;
  [box invalidateIntrinsicContentSize];
  const NSRect frame = box.frame;
  if (vertical && frame.size.width > frame.size.height) {
    box.frame = NSMakeRect(frame.origin.x, frame.origin.y, 1.0,
                           frame.size.width > 1.0 ? frame.size.width : 100.0);
  } else if (!vertical && frame.size.height > frame.size.width) {
    box.frame = NSMakeRect(frame.origin.x, frame.origin.y,
                           frame.size.height > 1.0 ? frame.size.height : 100.0, 1.0);
  }
}

}  // namespace detail
}  // namespace nativeapi

#endif  // NATIVEAPI_EXCLUDE_VIEW_CONTROLS
