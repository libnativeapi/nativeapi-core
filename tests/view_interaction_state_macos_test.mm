#import <Cocoa/Cocoa.h>

#include <iostream>
#include <memory>
#include <vector>

#include "../src/application.h"
#include "../src/platform/macos/view_internal_macos.h"
#include "../src/view.h"
#include "../src/view_controls.h"
#include "../src/window.h"

using nativeapi::Application;
using nativeapi::Button;
using nativeapi::Checkbox;
using nativeapi::Picker;
using nativeapi::Rectangle;
using nativeapi::Toggle;
using nativeapi::View;
using nativeapi::ViewInteractionState;
using nativeapi::ViewInteractionStateChangedEvent;
using nativeapi::ViewStateValue;
using nativeapi::Window;

namespace {

NSEvent* MakeEnterExitEvent(NSEventType type, NSWindow* win, NSPoint loc, NSTimeInterval ts) {
  return [NSEvent enterExitEventWithType:type
                                location:loc
                           modifierFlags:0
                               timestamp:ts
                            windowNumber:win.windowNumber
                                 context:nil
                             eventNumber:1
                          trackingNumber:0
                                userData:nullptr];
}

NSTrackingArea* FindHoverTrackingArea(NSView* view) {
  for (NSTrackingArea* area in view.trackingAreas) {
    if ((area.options & NSTrackingMouseEnteredAndExited) != 0) {
      return area;
    }
  }
  return nil;
}

}  // namespace

int main() {
  @autoreleasepool {
    int failures = 0;
    auto check = [&](bool ok, const char* what) {
      if (!ok) {
        std::cerr << "FAIL: " << what << std::endl;
        ++failures;
      }
    };

    Application::GetInstance();

    auto window = std::make_shared<Window>();
    window->SetContentSize(nativeapi::Size{420.0, 320.0});
    window->SetNonActivating(true);

    auto root = window->GetContentView();
    check(root != nullptr, "macOS window content view exists");
    if (!root) {
      return 1;
    }

    auto button = std::make_shared<Button>("Press");
    button->SetFrame(Rectangle{20, 20, 120, 32});
    root->AddSubview(button);

    auto checkbox = std::make_shared<Checkbox>("Agree", false);
    checkbox->SetFrame(Rectangle{20, 64, 140, 28});
    root->AddSubview(checkbox);

    auto toggle = std::make_shared<Toggle>(false);
    toggle->SetFrame(Rectangle{20, 104, 60, 28});
    root->AddSubview(toggle);

    auto picker = std::make_shared<Picker>();
    picker->SetFrame(Rectangle{20, 144, 160, 32});
    picker->SetItems({"First", "Second", "Third"});
    picker->SetSelectedIndex(0);
    root->AddSubview(picker);

    NSView* ns_btn_view = (__bridge NSView*)button->GetNativeObject();
    NSView* ns_cb_view = (__bridge NSView*)checkbox->GetNativeObject();
    NSView* ns_tg_view = (__bridge NSView*)toggle->GetNativeObject();
    NSView* ns_pk_view = (__bridge NSView*)picker->GetNativeObject();
    NSWindow* ns_win = ns_btn_view.window;

    check([ns_btn_view isKindOfClass:[NativeApiButton class]] &&
              !((NativeApiButton*)ns_btn_view).isCheckbox,
          "Button uses NativeApiButton with isCheckbox=NO");
    check([ns_cb_view isKindOfClass:[NativeApiButton class]] &&
              ((NativeApiButton*)ns_cb_view).isCheckbox,
          "Checkbox uses NativeApiButton with isCheckbox=YES");
    check([ns_tg_view isKindOfClass:[NativeApiSwitch class]], "Toggle uses NativeApiSwitch");
    check([ns_pk_view isKindOfClass:[NativeApiPopUpButton class]],
          "Picker uses NativeApiPopUpButton");
    check(ns_win != nil, "Controls are attached to NSWindow");
    if (!ns_win) {
      window->Close();
      return 1;
    }

    // 1. Hover enter / leave via AppKit tracking area callbacks.
    {
      std::vector<ViewInteractionState> states;
      auto lid = button->AddListener<ViewInteractionStateChangedEvent>(
          [&](const ViewInteractionStateChangedEvent& ev) { states.push_back(ev.GetState()); });

      NSTrackingArea* area = FindHoverTrackingArea(ns_btn_view);
      check(area != nil, "Listening Button installs hover NSTrackingArea");
      if (area) {
        id owner = area.owner;
        NSEvent* enter_ev = MakeEnterExitEvent(NSEventTypeMouseEntered, ns_win, NSMakePoint(40, 280), 10.0);
        NSEvent* exit_ev = MakeEnterExitEvent(NSEventTypeMouseExited, ns_win, NSMakePoint(2, 2), 11.0);
        [owner mouseEntered:enter_ev];
        check(button->GetInteractionState().hovered == ViewStateValue::Active,
              "AppKit mouseEntered sets Button hovered=Active");
        [owner mouseExited:exit_ev];
        check(button->GetInteractionState().hovered == ViewStateValue::Inactive,
              "AppKit mouseExited clears Button hovered=Inactive");
        check(states.size() >= 2 && states[states.size() - 2].hovered == ViewStateValue::Active &&
                  states.back().hovered == ViewStateValue::Inactive,
              "AppKit hover enter/leave emits ViewInteractionStateChangedEvent");
      }
      button->RemoveListener(lid);
    }

    // 2. Press, drag-out release, and cancel via native NSCell highlight / trackingPressed.
    {
      std::vector<ViewInteractionState> btn_states;
      auto btn_lid = button->AddListener<ViewInteractionStateChangedEvent>(
          [&](const ViewInteractionStateChangedEvent& ev) { btn_states.push_back(ev.GetState()); });
      NSButton* ns_btn = (NSButton*)ns_btn_view;
      [ns_btn.cell setHighlighted:YES];
      check(button->GetInteractionState().pressed == ViewStateValue::Active,
            "AppKit Button cell highlight sets pressed=Active");
      [ns_btn.cell setHighlighted:NO];
      check(button->GetInteractionState().pressed == ViewStateValue::Inactive,
            "AppKit Button cell unhighlight (drag-out/release/cancel) clears pressed=Inactive");
      check(btn_states.size() >= 2 &&
                btn_states[btn_states.size() - 2].pressed == ViewStateValue::Active &&
                btn_states.back().pressed == ViewStateValue::Inactive,
            "AppKit Button press/release observed via ViewInteractionStateChangedEvent");
      button->RemoveListener(btn_lid);

      std::vector<ViewInteractionState> cb_states;
      auto cb_lid = checkbox->AddListener<ViewInteractionStateChangedEvent>(
          [&](const ViewInteractionStateChangedEvent& ev) { cb_states.push_back(ev.GetState()); });
      NSButton* ns_cb = (NSButton*)ns_cb_view;
      [ns_cb.cell setHighlighted:YES];
      check(checkbox->GetInteractionState().pressed == ViewStateValue::Active,
            "AppKit Checkbox cell highlight sets pressed=Active");
      [ns_cb.cell setHighlighted:NO];
      check(checkbox->GetInteractionState().pressed == ViewStateValue::Inactive,
            "AppKit Checkbox cell unhighlight clears pressed=Inactive");
      check(cb_states.size() >= 2 &&
                cb_states[cb_states.size() - 2].pressed == ViewStateValue::Active &&
                cb_states.back().pressed == ViewStateValue::Inactive,
            "AppKit Checkbox press/release observed via ViewInteractionStateChangedEvent");
      checkbox->RemoveListener(cb_lid);

      std::vector<ViewInteractionState> pk_states;
      auto pk_lid = picker->AddListener<ViewInteractionStateChangedEvent>(
          [&](const ViewInteractionStateChangedEvent& ev) { pk_states.push_back(ev.GetState()); });
      NSPopUpButton* ns_pk = (NSPopUpButton*)ns_pk_view;
      [ns_pk.cell setHighlighted:YES];
      check(picker->GetInteractionState().pressed == ViewStateValue::Active,
            "AppKit Picker cell highlight sets pressed=Active");
      [ns_pk.cell setHighlighted:NO];
      check(picker->GetInteractionState().pressed == ViewStateValue::Inactive,
            "AppKit Picker cell unhighlight clears pressed=Inactive");
      check(pk_states.size() >= 2 &&
                pk_states[pk_states.size() - 2].pressed == ViewStateValue::Active &&
                pk_states.back().pressed == ViewStateValue::Inactive,
            "AppKit Picker press/release observed via ViewInteractionStateChangedEvent");
      picker->RemoveListener(pk_lid);

      NativeApiSwitch* ns_tg = (NativeApiSwitch*)ns_tg_view;
      ns_tg.trackingPressed = YES;
      check(toggle->GetInteractionState().pressed == ViewStateValue::Active,
            "AppKit Toggle trackingPressed=YES reports pressed=Active");
      ns_tg.trackingPressed = NO;
      check(toggle->GetInteractionState().pressed == ViewStateValue::Inactive,
            "AppKit Toggle trackingPressed=NO reports pressed=Inactive");
    }

    // 3. Control focus vs window focus distinction + keyboard focus switching.
    {
      std::vector<ViewInteractionState> btn_states;
      std::vector<ViewInteractionState> cb_states;
      auto btn_lid = button->AddListener<ViewInteractionStateChangedEvent>(
          [&](const ViewInteractionStateChangedEvent& ev) { btn_states.push_back(ev.GetState()); });
      auto cb_lid = checkbox->AddListener<ViewInteractionStateChangedEvent>(
          [&](const ViewInteractionStateChangedEvent& ev) { cb_states.push_back(ev.GetState()); });

      button->Focus();
      const auto focused_btn = button->GetInteractionState();
      check(button->IsFocused() && focused_btn.focused == ViewStateValue::Active,
            "AppKit Button Focus() sets focused=Active");
      check(focused_btn.window_focused == ViewStateValue::Inactive,
            "Non-key NSWindow distinguishes control focused=Active from window_focused=Inactive");

      checkbox->Focus();
      check(!button->IsFocused() &&
                button->GetInteractionState().focused == ViewStateValue::Inactive &&
                checkbox->IsFocused() &&
                checkbox->GetInteractionState().focused == ViewStateValue::Active,
            "AppKit focus switch moves focused=Active from Button to Checkbox");
      check(!btn_states.empty() && btn_states.back().focused == ViewStateValue::Inactive &&
                !cb_states.empty() && cb_states.back().focused == ViewStateValue::Active,
            "AppKit focus switch emits ViewInteractionStateChangedEvent for both controls");

      checkbox->Blur();
      check(!checkbox->IsFocused() &&
                checkbox->GetInteractionState().focused == ViewStateValue::Inactive,
            "AppKit Blur() clears focused=Inactive");

      button->RemoveListener(btn_lid);
      checkbox->RemoveListener(cb_lid);
    }

    // 4. Window blur (NSWindowDidResignKeyNotification) clears stale hover and press.
    {
      std::vector<ViewInteractionState> tg_states;
      auto tg_lid = toggle->AddListener<ViewInteractionStateChangedEvent>(
          [&](const ViewInteractionStateChangedEvent& ev) { tg_states.push_back(ev.GetState()); });

      NSTrackingArea* area = FindHoverTrackingArea(ns_tg_view);
      if (area) {
        NSEvent* enter_ev =
            MakeEnterExitEvent(NSEventTypeMouseEntered, ns_win, NSMakePoint(30, 200), 20.0);
        [area.owner mouseEntered:enter_ev];
      }
      NativeApiSwitch* ns_tg = (NativeApiSwitch*)ns_tg_view;
      ns_tg.trackingPressed = YES;
      check(toggle->GetInteractionState().hovered == ViewStateValue::Active &&
                toggle->GetInteractionState().pressed == ViewStateValue::Active,
            "Toggle is hovered and pressed before window resign-key");

      [[NSNotificationCenter defaultCenter] postNotificationName:NSWindowDidResignKeyNotification
                                                          object:ns_win];
      const auto after_blur = toggle->GetInteractionState();
      check(after_blur.hovered == ViewStateValue::Inactive &&
                after_blur.pressed == ViewStateValue::Inactive &&
                after_blur.window_focused == ViewStateValue::Inactive,
            "NSWindowDidResignKeyNotification clears stale hovered and pressed");
      toggle->RemoveListener(tg_lid);
    }

    // 5. Disabled state clears focus, hover, and press on AppKit.
    {
      auto btn_lid = button->AddListener<ViewInteractionStateChangedEvent>([](const auto&) {});
      button->Focus();
      NSTrackingArea* area = FindHoverTrackingArea(ns_btn_view);
      if (area) {
        NSEvent* enter_ev =
            MakeEnterExitEvent(NSEventTypeMouseEntered, ns_win, NSMakePoint(40, 280), 30.0);
        [area.owner mouseEntered:enter_ev];
      }
      [((NSButton*)ns_btn_view).cell setHighlighted:YES];
      button->SetEnabled(false);
      const auto disabled_btn = button->GetInteractionState();
      check(disabled_btn.disabled == ViewStateValue::Active &&
                disabled_btn.hovered == ViewStateValue::Inactive &&
                disabled_btn.pressed == ViewStateValue::Inactive &&
                disabled_btn.focused == ViewStateValue::Inactive && !button->IsFocused(),
            "Disabling AppKit Button clears hover, press, and firstResponder focus");
      [((NSButton*)ns_btn_view).cell setHighlighted:NO];
      button->SetEnabled(true);
      check(button->GetInteractionState().hovered == ViewStateValue::Inactive &&
                button->GetInteractionState().pressed == ViewStateValue::Inactive,
            "Re-enabling AppKit Button leaves no stale hover or press");
      button->RemoveListener(btn_lid);
    }

    // 6. Live native reads stay consistent when AppKit controls are updated directly.
    {
      ((NSButton*)ns_cb_view).state = NSControlStateValueOn;
      check(checkbox->IsChecked() &&
                checkbox->GetInteractionState().checked == ViewStateValue::Active,
            "Checkbox reads live NSButton.state == On");
      ((NSButton*)ns_cb_view).state = NSControlStateValueOff;
      check(!checkbox->IsChecked() &&
                checkbox->GetInteractionState().checked == ViewStateValue::Inactive,
            "Checkbox reads live NSButton.state == Off");

      ((NSSwitch*)ns_tg_view).state = NSControlStateValueOn;
      check(toggle->IsChecked() && toggle->GetInteractionState().checked == ViewStateValue::Active,
            "Toggle reads live NSSwitch.state == On");
      ((NSSwitch*)ns_tg_view).state = NSControlStateValueOff;
      check(!toggle->IsChecked() &&
                toggle->GetInteractionState().checked == ViewStateValue::Inactive,
            "Toggle reads live NSSwitch.state == Off");

      [((NSPopUpButton*)ns_pk_view) selectItemAtIndex:2];
      check(picker->GetSelectedIndex() == 2 &&
                picker->GetInteractionState().selected == ViewStateValue::Active,
            "Picker reads live NSPopUpButton.indexOfSelectedItem == 2");
      [((NSPopUpButton*)ns_pk_view) selectItemAtIndex:-1];
      check(picker->GetSelectedIndex() == -1 &&
                picker->GetInteractionState().selected == ViewStateValue::Inactive,
            "Picker reads live NSPopUpButton.indexOfSelectedItem == -1");
    }

    window->Close();

    if (failures == 0) {
      std::cout << "view_interaction_state_macos_test: all passed" << std::endl;
    }
    return failures == 0 ? 0 : 1;
  }
}
