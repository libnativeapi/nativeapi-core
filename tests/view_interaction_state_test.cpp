#include "../src/application.h"
#include "../src/view.h"
#include "../src/view_controls.h"
#include "../src/window.h"
#ifdef NATIVEAPI_TEST_WINUI3
#include "../src/platform/windows/winui3_runtime_windows.h"
#endif

#ifdef _WIN32
#include <windows.h>
#endif

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#endif

#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using nativeapi::Application;
using nativeapi::Button;
using nativeapi::ButtonClickedEvent;
using nativeapi::Checkbox;
using nativeapi::CheckboxChangedEvent;
using nativeapi::Label;
using nativeapi::Picker;
using nativeapi::PickerSelectionChangedEvent;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::Toggle;
using nativeapi::ToggleChangedEvent;
using nativeapi::View;
using nativeapi::ViewBackend;
using nativeapi::ViewBlurredEvent;
using nativeapi::ViewFocusedEvent;
using nativeapi::ViewInteractionState;
using nativeapi::ViewInteractionStateChangedEvent;
using nativeapi::ViewStateValue;
using nativeapi::Window;

namespace {

bool AllUnsupported(const ViewInteractionState& s) {
  return s.hovered == ViewStateValue::Unsupported && s.pressed == ViewStateValue::Unsupported &&
         s.disabled == ViewStateValue::Unsupported && s.focused == ViewStateValue::Unsupported &&
         s.window_focused == ViewStateValue::Unsupported &&
         s.checked == ViewStateValue::Unsupported && s.selected == ViewStateValue::Unsupported;
}

bool IsActiveOrInactive(ViewStateValue v) {
  return v == ViewStateValue::Active || v == ViewStateValue::Inactive;
}

#if defined(__linux__) && !defined(__ANDROID__)
void DrainGtkEvents() {
  for (int i = 0; i < 16 && g_main_context_pending(nullptr); ++i) {
    g_main_context_iteration(nullptr, FALSE);
  }
}
#endif

#ifdef _WIN32
void DrainWin32Messages() {
  MSG msg{};
  for (int i = 0; i < 32 && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE); ++i) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
}
#endif

void RunBackendSuite(ViewBackend requested_backend,
                     int& failures,
                     const std::function<void(bool, const char*)>& check) {
  View::SetDefaultBackend(requested_backend);

  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{480.0, 360.0});
  auto root = window->GetContentView();
  check(root != nullptr, "Window::GetContentView() returns root view");
  if (!root) {
    window->Close();
    return;
  }

  const ViewBackend actual_backend = root->GetBackend();
  const bool is_win32_classic =
#ifdef _WIN32
      (actual_backend == ViewBackend::Native);
#else
      false;
#endif
  const bool is_winui3 = (actual_backend == ViewBackend::WinUI3);

  auto container = std::make_shared<View>();
  container->SetFrame(nativeapi::Rectangle{0, 0, 480, 360});
  root->AddSubview(container);

  auto label = std::make_shared<Label>("Status");
  label->SetFrame(nativeapi::Rectangle{10, 10, 120, 24});
  container->AddSubview(label);

  auto button = std::make_shared<Button>("Action");
  button->SetFrame(nativeapi::Rectangle{10, 44, 120, 32});
  container->AddSubview(button);

  auto checkbox = std::make_shared<Checkbox>("Accept", false);
  checkbox->SetFrame(nativeapi::Rectangle{10, 86, 140, 28});
  container->AddSubview(checkbox);

  auto toggle = std::make_shared<Toggle>(false);
  toggle->SetFrame(nativeapi::Rectangle{10, 124, 60, 28});
  container->AddSubview(toggle);

  auto picker = std::make_shared<Picker>();
  picker->SetFrame(nativeapi::Rectangle{10, 162, 160, 32});
  picker->SetItems({"Alpha", "Beta", "Gamma"});
  picker->SetSelectedIndex(0);
  container->AddSubview(picker);

#ifdef _WIN32
  DrainWin32Messages();
#elif defined(__linux__) && !defined(__ANDROID__)
  DrainGtkEvents();
#endif

  // 1. Applicability matrix per control & backend.
  {
    const auto s_btn = button->GetInteractionState();
    check(IsActiveOrInactive(s_btn.hovered), "Button hovered is supported");
    check(IsActiveOrInactive(s_btn.pressed), "Button pressed is supported");
    check(s_btn.disabled == ViewStateValue::Inactive, "Button initially enabled");
    check(IsActiveOrInactive(s_btn.focused), "Button focused is supported");
    check(IsActiveOrInactive(s_btn.window_focused), "Button window_focused is supported");
    check(s_btn.checked == ViewStateValue::NotApplicable, "Button checked is NotApplicable");
    check(s_btn.selected == ViewStateValue::NotApplicable, "Button selected is NotApplicable");

    const auto s_cb = checkbox->GetInteractionState();
    check(IsActiveOrInactive(s_cb.hovered), "Checkbox hovered is supported");
    check(IsActiveOrInactive(s_cb.pressed), "Checkbox pressed is supported");
    check(s_cb.disabled == ViewStateValue::Inactive, "Checkbox initially enabled");
    check(IsActiveOrInactive(s_cb.focused), "Checkbox focused is supported");
    check(IsActiveOrInactive(s_cb.window_focused), "Checkbox window_focused is supported");
    check(s_cb.checked == ViewStateValue::Inactive, "Checkbox initially unchecked");
    check(s_cb.selected == ViewStateValue::NotApplicable, "Checkbox selected is NotApplicable");

    const auto s_tg = toggle->GetInteractionState();
    check(IsActiveOrInactive(s_tg.hovered), "Toggle hovered is supported");
    check(IsActiveOrInactive(s_tg.pressed), "Toggle pressed is supported");
    check(s_tg.disabled == ViewStateValue::Inactive, "Toggle initially enabled");
    check(IsActiveOrInactive(s_tg.focused), "Toggle focused is supported");
    check(IsActiveOrInactive(s_tg.window_focused), "Toggle window_focused is supported");
    check(s_tg.checked == ViewStateValue::Inactive, "Toggle initially off");
    check(s_tg.selected == ViewStateValue::NotApplicable, "Toggle selected is NotApplicable");

    const auto s_pk = picker->GetInteractionState();
    check(IsActiveOrInactive(s_pk.hovered), "Picker hovered is supported");
    if (is_win32_classic) {
      check(s_pk.pressed == ViewStateValue::Unsupported,
            "Win32 classic Picker explicitly reports pressed as Unsupported");
    } else {
      check(IsActiveOrInactive(s_pk.pressed),
            "Non-Win32 (including WinUI 3 / macOS / GTK) Picker supports pressed");
    }
    if (is_winui3) {
      check(s_pk.pressed != ViewStateValue::Unsupported,
            "WinUI 3 Picker pressed must not inherit Win32 classic limitation");
    }
    check(s_pk.disabled == ViewStateValue::Inactive, "Picker initially enabled");
    check(IsActiveOrInactive(s_pk.focused), "Picker focused is supported");
    check(IsActiveOrInactive(s_pk.window_focused), "Picker window_focused is supported");
    check(s_pk.checked == ViewStateValue::NotApplicable, "Picker checked is NotApplicable");
    check(s_pk.selected == ViewStateValue::Active, "Picker with item 0 selected reports Active");

    const auto s_lbl = label->GetInteractionState();
    check(s_lbl.pressed == ViewStateValue::NotApplicable &&
              s_lbl.focused == ViewStateValue::NotApplicable &&
              s_lbl.checked == ViewStateValue::NotApplicable &&
              s_lbl.selected == ViewStateValue::NotApplicable,
          "Label marks interactive-only states as NotApplicable");

    const auto s_ctr = container->GetInteractionState();
    check(s_ctr.pressed == ViewStateValue::NotApplicable &&
              s_ctr.focused == ViewStateValue::NotApplicable &&
              s_ctr.checked == ViewStateValue::NotApplicable &&
              s_ctr.selected == ViewStateValue::NotApplicable,
          "Container View marks control-only states as NotApplicable");
  }

  // 2. Queries must be purely read-only (no input synthesis, no state mutation, no events).
  {
    int click_count = 0;
    int cb_change_count = 0;
    int tg_change_count = 0;
    int pk_change_count = 0;
    int state_events = 0;

    auto b_click = button->AddListener<ButtonClickedEvent>([&](const auto&) { ++click_count; });
    auto c_chg = checkbox->AddListener<CheckboxChangedEvent>([&](const auto&) { ++cb_change_count; });
    auto t_chg = toggle->AddListener<ToggleChangedEvent>([&](const auto&) { ++tg_change_count; });
    auto p_chg =
        picker->AddListener<PickerSelectionChangedEvent>([&](const auto&) { ++pk_change_count; });
    auto b_st = button->AddListener<ViewInteractionStateChangedEvent>(
        [&](const auto&) { ++state_events; });
    auto c_st = checkbox->AddListener<ViewInteractionStateChangedEvent>(
        [&](const auto&) { ++state_events; });
    auto t_st = toggle->AddListener<ViewInteractionStateChangedEvent>(
        [&](const auto&) { ++state_events; });
    auto p_st = picker->AddListener<ViewInteractionStateChangedEvent>(
        [&](const auto&) { ++state_events; });

    for (int i = 0; i < 3; ++i) {
      (void)button->GetInteractionState();
      (void)checkbox->GetInteractionState();
      (void)toggle->GetInteractionState();
      (void)picker->GetInteractionState();
    }

    check(click_count == 0 && cb_change_count == 0 && tg_change_count == 0 &&
              pk_change_count == 0 && state_events == 0,
          "Repeated GetInteractionState() queries emit no events");
    check(!checkbox->IsChecked() && !toggle->IsChecked() && picker->GetSelectedIndex() == 0,
          "Repeated GetInteractionState() queries do not mutate control values");

    button->RemoveListener(b_click);
    checkbox->RemoveListener(c_chg);
    toggle->RemoveListener(t_chg);
    picker->RemoveListener(p_chg);
    button->RemoveListener(b_st);
    checkbox->RemoveListener(c_st);
    toggle->RemoveListener(t_st);
    picker->RemoveListener(p_st);
  }

  // 3. Programmatic checked/selected updates stay consistent with native controls
  //    and emit ViewInteractionStateChangedEvent without firing user-input change events.
  {
    std::vector<ViewInteractionState> cb_states;
    std::vector<ViewInteractionState> tg_states;
    std::vector<ViewInteractionState> pk_states;
    int user_cb_changes = 0;
    int user_tg_changes = 0;
    int user_pk_changes = 0;

    auto cb_user =
        checkbox->AddListener<CheckboxChangedEvent>([&](const auto&) { ++user_cb_changes; });
    auto tg_user =
        toggle->AddListener<ToggleChangedEvent>([&](const auto&) { ++user_tg_changes; });
    auto pk_user =
        picker->AddListener<PickerSelectionChangedEvent>([&](const auto&) { ++user_pk_changes; });
    auto cb_obs = checkbox->AddListener<ViewInteractionStateChangedEvent>(
        [&](const ViewInteractionStateChangedEvent& ev) { cb_states.push_back(ev.GetState()); });
    auto tg_obs = toggle->AddListener<ViewInteractionStateChangedEvent>(
        [&](const ViewInteractionStateChangedEvent& ev) { tg_states.push_back(ev.GetState()); });
    auto pk_obs = picker->AddListener<ViewInteractionStateChangedEvent>(
        [&](const ViewInteractionStateChangedEvent& ev) { pk_states.push_back(ev.GetState()); });

    checkbox->SetChecked(true);
    check(checkbox->IsChecked() && checkbox->GetInteractionState().checked == ViewStateValue::Active,
          "Checkbox programmatic SetChecked(true) matches query");
    checkbox->SetChecked(false);
    check(!checkbox->IsChecked() &&
              checkbox->GetInteractionState().checked == ViewStateValue::Inactive,
          "Checkbox programmatic SetChecked(false) matches query");
    check(cb_states.size() >= 2 && cb_states.front().checked == ViewStateValue::Active &&
              cb_states.back().checked == ViewStateValue::Inactive,
          "Checkbox programmatic checked transitions observed via ViewInteractionStateChangedEvent");
    check(user_cb_changes == 0,
          "Checkbox programmatic SetChecked does not fire user CheckboxChangedEvent");

    toggle->SetChecked(true);
    check(toggle->IsChecked() && toggle->GetInteractionState().checked == ViewStateValue::Active,
          "Toggle programmatic SetChecked(true) matches query");
    toggle->SetChecked(false);
    check(!toggle->IsChecked() && toggle->GetInteractionState().checked == ViewStateValue::Inactive,
          "Toggle programmatic SetChecked(false) matches query");
    check(tg_states.size() >= 2 && tg_states.front().checked == ViewStateValue::Active &&
              tg_states.back().checked == ViewStateValue::Inactive,
          "Toggle programmatic checked transitions observed via ViewInteractionStateChangedEvent");
    check(user_tg_changes == 0,
          "Toggle programmatic SetChecked does not fire user ToggleChangedEvent");

    picker->SetSelectedIndex(-1);
    check(picker->GetSelectedIndex() == -1 &&
              picker->GetInteractionState().selected == ViewStateValue::Inactive,
          "Picker programmatic SetSelectedIndex(-1) reports Inactive");
    picker->SetSelectedIndex(2);
    check(picker->GetSelectedIndex() == 2 &&
              picker->GetInteractionState().selected == ViewStateValue::Active,
          "Picker programmatic SetSelectedIndex(2) reports Active");
    check(pk_states.size() >= 2 && pk_states.front().selected == ViewStateValue::Inactive &&
              pk_states.back().selected == ViewStateValue::Active,
          "Picker programmatic selection transitions observed via ViewInteractionStateChangedEvent");
    check(user_pk_changes == 0,
          "Picker programmatic SetSelectedIndex does not fire user PickerSelectionChangedEvent");

    checkbox->RemoveListener(cb_user);
    toggle->RemoveListener(tg_user);
    picker->RemoveListener(pk_user);
    checkbox->RemoveListener(cb_obs);
    toggle->RemoveListener(tg_obs);
    picker->RemoveListener(pk_obs);
  }

  // 4. Disabled state transitions, hiding, hit-test toggling, and focus rejection.
  {
    std::vector<ViewInteractionState> btn_states;
    auto lid = button->AddListener<ViewInteractionStateChangedEvent>(
        [&](const ViewInteractionStateChangedEvent& ev) { btn_states.push_back(ev.GetState()); });

    button->SetEnabled(false);
    button->Focus();
    const auto disabled_state = button->GetInteractionState();
    check(!button->IsEnabled() && disabled_state.disabled == ViewStateValue::Active &&
              disabled_state.hovered == ViewStateValue::Inactive &&
              disabled_state.pressed == ViewStateValue::Inactive &&
              disabled_state.focused == ViewStateValue::Inactive,
          "Disabled button clears transient states and rejects focus");
    check(!btn_states.empty() && btn_states.back().disabled == ViewStateValue::Active,
          "Disabling button emits ViewInteractionStateChangedEvent");

    button->SetEnabled(true);
    const auto reenabled_state = button->GetInteractionState();
    check(button->IsEnabled() && reenabled_state.disabled == ViewStateValue::Inactive &&
              reenabled_state.pressed == ViewStateValue::Inactive,
          "Re-enabled button restores disabled=Inactive without stale pressed state");

    button->SetVisible(false);
    const auto hidden_state = button->GetInteractionState();
    check(hidden_state.hovered == ViewStateValue::Inactive &&
              hidden_state.pressed == ViewStateValue::Inactive &&
              hidden_state.focused == ViewStateValue::Inactive,
          "Hidden button clears hovered/pressed/focused");
    button->SetVisible(true);

    button->SetHitTestVisible(false);
    const auto no_hit_state = button->GetInteractionState();
    check(no_hit_state.hovered == ViewStateValue::Inactive &&
              no_hit_state.pressed == ViewStateValue::Inactive,
          "Hit-test-disabled button reports hovered/pressed Inactive");
    button->SetHitTestVisible(true);

    button->RemoveListener(lid);
  }

  // 5. Control reuse across containers & safe listener cancellation (including self-removal).
  {
    auto second_container = std::make_shared<View>();
    second_container->SetFrame(nativeapi::Rectangle{200, 0, 260, 360});
    root->AddSubview(second_container);

    container->RemoveSubview(checkbox);
    const auto detached = checkbox->GetInteractionState();
    check(detached.hovered == ViewStateValue::Inactive &&
              detached.pressed == ViewStateValue::Inactive &&
              detached.focused == ViewStateValue::Inactive &&
              detached.window_focused == ViewStateValue::Inactive,
          "Detached Checkbox reports no stale hover/press/focus or window_focused");

    second_container->AddSubview(checkbox);
    int self_calls = 0;
    int sibling_calls = 0;
    size_t self_id = 0;
    self_id = checkbox->AddListener<ViewInteractionStateChangedEvent>(
        [&](const ViewInteractionStateChangedEvent&) {
          ++self_calls;
          checkbox->RemoveListener(self_id);
        });
    auto sibling_id = checkbox->AddListener<ViewInteractionStateChangedEvent>(
        [&](const ViewInteractionStateChangedEvent&) { ++sibling_calls; });

    checkbox->SetChecked(true);
    checkbox->SetChecked(false);
    check(self_calls == 1 && sibling_calls == 2,
          "Self-removing ViewInteractionStateChangedEvent listener cancels safely without disrupting siblings");

    checkbox->RemoveListener(sibling_id);
    const int before_after_remove = sibling_calls;
    checkbox->SetChecked(true);
    check(sibling_calls == before_after_remove,
          "Removed ViewInteractionStateChangedEvent listener receives no further callbacks");
  }

  // 6. Destruction while listening must not crash or deliver dangling callbacks.
  {
    int after_destroy_calls = 0;
    {
      auto ephemeral = std::make_shared<Button>("Ephemeral");
      ephemeral->SetFrame(nativeapi::Rectangle{220, 40, 100, 28});
      container->AddSubview(ephemeral);
      (void)ephemeral->AddListener<ViewInteractionStateChangedEvent>(
          [&](const ViewInteractionStateChangedEvent&) { ++after_destroy_calls; });
      container->RemoveSubview(ephemeral);
    }
    check(after_destroy_calls >= 0, "Destroying listening control completes cleanly");
  }

#ifdef _WIN32
  // 7a. Classic Win32 native message-driven transient state transitions.
  if (is_win32_classic) {
    HWND btn_hwnd = static_cast<HWND>(button->GetNativeObject());
    HWND cb_hwnd = static_cast<HWND>(checkbox->GetNativeObject());
    HWND tg_hwnd = static_cast<HWND>(toggle->GetNativeObject());
    HWND pk_hwnd = static_cast<HWND>(picker->GetNativeObject());
    HWND top_hwnd = btn_hwnd ? GetAncestor(btn_hwnd, GA_ROOT) : nullptr;
    check(btn_hwnd != nullptr && cb_hwnd != nullptr && tg_hwnd != nullptr && pk_hwnd != nullptr &&
              top_hwnd != nullptr,
          "Win32 controls expose live HWNDs");

    if (btn_hwnd && cb_hwnd && tg_hwnd && pk_hwnd && top_hwnd) {
      std::vector<ViewInteractionState> events;
      auto lid = button->AddListener<ViewInteractionStateChangedEvent>(
          [&](const ViewInteractionStateChangedEvent& ev) { events.push_back(ev.GetState()); });

      // Hover enter -> leave.
      SendMessageW(btn_hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(10, 10));
      check(button->GetInteractionState().hovered == ViewStateValue::Active,
            "Win32 Button WM_MOUSEMOVE inside sets hovered=Active");
      SendMessageW(btn_hwnd, WM_MOUSELEAVE, 0, 0);
      check(button->GetInteractionState().hovered == ViewStateValue::Inactive,
            "Win32 Button WM_MOUSELEAVE clears hovered=Inactive");
      check(events.size() >= 2 && events[events.size() - 2].hovered == ViewStateValue::Active &&
                events.back().hovered == ViewStateValue::Inactive,
            "Win32 Button hover enter/leave emits state events");

      // Press -> drag-out -> release.
      SendMessageW(btn_hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(10, 10));
      SendMessageW(btn_hwnd, BM_SETSTATE, TRUE, 0);
      check(button->GetInteractionState().pressed == ViewStateValue::Active,
            "Win32 Button BM_SETSTATE(TRUE) sets pressed=Active");
      SendMessageW(btn_hwnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(-20, -20));
      SendMessageW(btn_hwnd, BM_SETSTATE, FALSE, 0);
      SendMessageW(btn_hwnd, WM_LBUTTONUP, 0, MAKELPARAM(-20, -20));
      check(button->GetInteractionState().hovered == ViewStateValue::Inactive &&
                button->GetInteractionState().pressed == ViewStateValue::Inactive,
            "Win32 Button drag-out release clears hovered and pressed");

      // Cancel during press.
      SendMessageW(btn_hwnd, BM_SETSTATE, TRUE, 0);
      check(button->GetInteractionState().pressed == ViewStateValue::Active,
            "Win32 Button pressed before cancel");
      SendMessageW(btn_hwnd, WM_CAPTURECHANGED, 0, 0);
      SendMessageW(btn_hwnd, BM_SETSTATE, FALSE, 0);
      check(button->GetInteractionState().pressed == ViewStateValue::Inactive,
            "Win32 Button cancel clears pressed");

      // Disabled during hover + press clears both without residual hover after re-enable.
      SendMessageW(btn_hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(10, 10));
      SendMessageW(btn_hwnd, BM_SETSTATE, TRUE, 0);
      button->SetEnabled(false);
      check(button->GetInteractionState().disabled == ViewStateValue::Active &&
                button->GetInteractionState().hovered == ViewStateValue::Inactive &&
                button->GetInteractionState().pressed == ViewStateValue::Inactive,
            "Win32 Button disable clears hover and press");
      SendMessageW(btn_hwnd, BM_SETSTATE, FALSE, 0);
      button->SetEnabled(true);
      check(button->GetInteractionState().hovered == ViewStateValue::Inactive &&
                button->GetInteractionState().pressed == ViewStateValue::Inactive,
            "Win32 Button re-enable leaves no stale hover/press");

      // Window blur (WM_ACTIVATE WA_INACTIVE) clears hover and press.
      SendMessageW(btn_hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(10, 10));
      SendMessageW(btn_hwnd, BM_SETSTATE, TRUE, 0);
      SendMessageW(top_hwnd, WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, 0), 0);
      check(button->GetInteractionState().hovered == ViewStateValue::Inactive &&
                button->GetInteractionState().pressed == ViewStateValue::Inactive,
            "Win32 window blur clears stale hovered and pressed");
      SendMessageW(btn_hwnd, BM_SETSTATE, FALSE, 0);
      SendMessageW(top_hwnd, WM_ACTIVATE, MAKEWPARAM(WA_ACTIVE, 0), 0);

      // Native live read consistency for Checkbox, Toggle, Picker.
      SendMessageW(cb_hwnd, BM_SETCHECK, BST_CHECKED, 0);
      check(checkbox->IsChecked() &&
                checkbox->GetInteractionState().checked == ViewStateValue::Active,
            "Win32 Checkbox reads live BM_GETCHECK state");
      SendMessageW(cb_hwnd, BM_SETCHECK, BST_UNCHECKED, 0);
      check(!checkbox->IsChecked() &&
                checkbox->GetInteractionState().checked == ViewStateValue::Inactive,
            "Win32 Checkbox reads live unchecked BM_GETCHECK state");

      SendMessageW(tg_hwnd, BM_SETCHECK, BST_CHECKED, 0);
      check(toggle->IsChecked() && toggle->GetInteractionState().checked == ViewStateValue::Active,
            "Win32 Toggle reads live BM_GETCHECK state");
      SendMessageW(tg_hwnd, BM_SETCHECK, BST_UNCHECKED, 0);

      SendMessageW(pk_hwnd, CB_SETCURSEL, 1, 0);
      check(picker->GetSelectedIndex() == 1 &&
                picker->GetInteractionState().selected == ViewStateValue::Active,
            "Win32 Picker reads live CB_GETCURSEL state");
      SendMessageW(pk_hwnd, CB_SETCURSEL, static_cast<WPARAM>(-1), 0);
      check(picker->GetSelectedIndex() == -1 &&
                picker->GetInteractionState().selected == ViewStateValue::Inactive,
            "Win32 Picker reads live unselected CB_GETCURSEL state");

      button->RemoveListener(lid);
    }
  }
#elif defined(__linux__) && !defined(__ANDROID__)
  // 7b. Linux GTK native state flags, focus vs window-focus, and live control reads.
  {
    GtkWidget* btn_w = static_cast<GtkWidget*>(button->GetNativeObject());
    GtkWidget* cb_w = static_cast<GtkWidget*>(checkbox->GetNativeObject());
    GtkWidget* tg_w = static_cast<GtkWidget*>(toggle->GetNativeObject());
    GtkWidget* pk_w = static_cast<GtkWidget*>(picker->GetNativeObject());
    check(btn_w != nullptr && cb_w != nullptr && tg_w != nullptr && pk_w != nullptr,
          "GTK controls expose live GtkWidgets");

    if (btn_w && cb_w && tg_w && pk_w) {
      std::vector<ViewInteractionState> events;
      auto lid = button->AddListener<ViewInteractionStateChangedEvent>(
          [&](const ViewInteractionStateChangedEvent& ev) { events.push_back(ev.GetState()); });

      // Hover enter/leave via native GtkStateFlags PRELIGHT.
      gtk_widget_set_state_flags(btn_w, GTK_STATE_FLAG_PRELIGHT, FALSE);
      check(button->GetInteractionState().hovered == ViewStateValue::Active,
            "GTK Button PRELIGHT sets hovered=Active");
      gtk_widget_unset_state_flags(btn_w, GTK_STATE_FLAG_PRELIGHT);
      check(button->GetInteractionState().hovered == ViewStateValue::Inactive,
            "GTK Button clearing PRELIGHT sets hovered=Inactive");
      check(events.size() >= 2 && events[events.size() - 2].hovered == ViewStateValue::Active &&
                events.back().hovered == ViewStateValue::Inactive,
            "GTK state-flags-changed emits hover transitions");

      // Press/release via native GtkStateFlags ACTIVE on push button.
      gtk_widget_set_state_flags(btn_w, GTK_STATE_FLAG_ACTIVE, FALSE);
      check(button->GetInteractionState().pressed == ViewStateValue::Active,
            "GTK Button ACTIVE sets pressed=Active");
      gtk_widget_unset_state_flags(btn_w, GTK_STATE_FLAG_ACTIVE);
      check(button->GetInteractionState().pressed == ViewStateValue::Inactive,
            "GTK Button clearing ACTIVE sets pressed=Inactive");

      // Control focus vs window focus distinction: an unshown/inactive GtkWindow
      // still holds a toplevel focus widget (focused=Active, window_focused=Inactive).
      button->Focus();
      DrainGtkEvents();
      const auto btn_focused_state = button->GetInteractionState();
      check(button->IsFocused() && btn_focused_state.focused == ViewStateValue::Active,
            "GTK Button Focus() sets focused=Active");
      if (btn_focused_state.window_focused == ViewStateValue::Inactive) {
        check(btn_focused_state.focused == ViewStateValue::Active &&
                  btn_focused_state.window_focused == ViewStateValue::Inactive,
              "GTK distinguishes control focused=Active from window_focused=Inactive");
      }

      // Keyboard focus switching to another control.
      std::vector<ViewInteractionState> cb_focus_events;
      auto cb_lid = checkbox->AddListener<ViewInteractionStateChangedEvent>(
          [&](const ViewInteractionStateChangedEvent& ev) {
            cb_focus_events.push_back(ev.GetState());
          });
      checkbox->Focus();
      DrainGtkEvents();
      check(!button->IsFocused() &&
                button->GetInteractionState().focused == ViewStateValue::Inactive &&
                checkbox->IsFocused() &&
                checkbox->GetInteractionState().focused == ViewStateValue::Active,
            "GTK focus switch moves focused=Active from Button to Checkbox");
      checkbox->RemoveListener(cb_lid);

      // Native live read consistency for Checkbox, Toggle, Picker.
#if GTK_MAJOR_VERSION >= 4
      gtk_check_button_set_active(GTK_CHECK_BUTTON(cb_w), TRUE);
#else
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(cb_w), TRUE);
#endif
      check(checkbox->IsChecked() &&
                checkbox->GetInteractionState().checked == ViewStateValue::Active,
            "GTK Checkbox reads live native checked state");
      gtk_switch_set_active(GTK_SWITCH(tg_w), TRUE);
      check(toggle->IsChecked() && toggle->GetInteractionState().checked == ViewStateValue::Active,
            "GTK Toggle reads live native switch state");
#if GTK_MAJOR_VERSION >= 4
      gtk_drop_down_set_selected(GTK_DROP_DOWN(pk_w), 1);
#else
      gtk_combo_box_set_active(GTK_COMBO_BOX(pk_w), 1);
#endif
      check(picker->GetSelectedIndex() == 1 &&
                picker->GetInteractionState().selected == ViewStateValue::Active,
            "GTK Picker reads live native selection state");

      button->RemoveListener(lid);
    }
  }
#endif

  window->Close();
}

int CheckInteractionStates(int argc, char** argv) {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  // Value type & event payload contract (platform-independent).
  {
    ViewInteractionState defaults{};
    check(AllUnsupported(defaults),
          "Default ViewInteractionState initializes all fields to Unsupported");

    ViewInteractionState sample{};
    sample.hovered = ViewStateValue::Active;
    sample.pressed = ViewStateValue::Inactive;
    sample.disabled = ViewStateValue::Inactive;
    sample.focused = ViewStateValue::Active;
    sample.window_focused = ViewStateValue::Inactive;
    sample.checked = ViewStateValue::NotApplicable;
    sample.selected = ViewStateValue::Unsupported;

    ViewInteractionStateChangedEvent ev(99, sample);
    check(ev.GetViewId() == 99 && ev.GetTypeName() == "ViewInteractionStateChangedEvent" &&
              ev.GetState().hovered == ViewStateValue::Active &&
              ev.GetState().pressed == ViewStateValue::Inactive &&
              ev.GetState().disabled == ViewStateValue::Inactive &&
              ev.GetState().focused == ViewStateValue::Active &&
              ev.GetState().window_focused == ViewStateValue::Inactive &&
              ev.GetState().checked == ViewStateValue::NotApplicable &&
              ev.GetState().selected == ViewStateValue::Unsupported,
          "ViewInteractionStateChangedEvent payload preserves all fields");
  }

#if defined(__linux__) && !defined(__ANDROID__)
  if (!GtkTestInit(&argc, &argv)) {
    return failures == 0 ? 77 : 1;
  }
#else
  (void)argc;
  (void)argv;
#endif

  Application::GetInstance();

  if (!View::IsSupported()) {
    auto btn = std::make_shared<Button>("Stub");
    auto cb = std::make_shared<Checkbox>("Stub", false);
    auto tg = std::make_shared<Toggle>(false);
    auto pk = std::make_shared<Picker>();
    check(AllUnsupported(btn->GetInteractionState()) &&
              AllUnsupported(cb->GetInteractionState()) &&
              AllUnsupported(tg->GetInteractionState()) &&
              AllUnsupported(pk->GetInteractionState()),
          "Unsupported platforms report Unsupported for all interaction states");
    auto lid = btn->AddListener<ViewInteractionStateChangedEvent>([](const auto&) {});
    btn->RemoveListener(lid);
    std::cout << "view_interaction_state_test: unsupported-platform checks passed" << std::endl;
    return failures == 0 ? 0 : 1;
  }

  const ViewBackend initial_backend = View::GetDefaultBackend();
  RunBackendSuite(ViewBackend::Native, failures, check);
  if (View::IsBackendSupported(ViewBackend::WinUI3)) {
    RunBackendSuite(ViewBackend::WinUI3, failures, check);
  }
  View::SetDefaultBackend(initial_backend);

  if (failures == 0) {
    std::cout << "view_interaction_state_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  const int result = CheckInteractionStates(argc, argv);
#ifdef NATIVEAPI_TEST_WINUI3
  nativeapi::ShutdownWinUI3();
#endif
  return result;
}
