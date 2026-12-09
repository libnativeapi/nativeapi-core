// Toggle, Checkbox, Slider, Picker, and ProgressBar on Windows (WinUI 3 + Win32).

#include "../../view_controls.h"

#ifndef NATIVEAPI_EXCLUDE_VIEW_CONTROLS

// clang-format off
#include <windows.h>
#include <commctrl.h>
// clang-format on

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#ifdef NATIVEAPI_ENABLE_WINUI3
#undef GetCurrentTime
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#endif

#include "view_internal_windows.h"
#include "window_message_dispatcher.h"

namespace nativeapi {

namespace {

constexpr int kWin32SliderScale = 10000;
constexpr int kWin32ProgressScale = 1000;

HWND CreateWin32Control(const wchar_t* class_name, DWORD style, DWORD ex_style) {
  EnsureCommonControls();
  HWND host = WindowMessageDispatcher::GetInstance().GetHostWindow();
  if (!host) {
    return nullptr;
  }
  return CreateWindowExW(ex_style, class_name, L"",
                         WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | style, 0, 0, 0, 0, host,
                         nullptr, GetModuleHandleW(nullptr), nullptr);
}

#ifdef NATIVEAPI_ENABLE_WINUI3
namespace X = winrt::Microsoft::UI::Xaml;
namespace C = X::Controls;
using winrt::Windows::Foundation::IInspectable;

IInspectable BorrowXamlElement(const ViewInternal::Impl& impl) {
  IInspectable out{nullptr};
  if (impl.platform && impl.platform->xaml && impl.native) {
    winrt::copy_from_abi(out, impl.native);
  }
  return out;
}

struct XamlControlTokens {
  winrt::event_token toggled{};
  winrt::event_token checked{};
  winrt::event_token unchecked{};
  winrt::event_token value_changed{};
  winrt::event_token selection_changed{};
};

std::unordered_map<const ViewInternal::Impl*, XamlControlTokens>& XamlTokens() {
  static auto* map = new std::unordered_map<const ViewInternal::Impl*, XamlControlTokens>();
  return *map;
}
#endif

struct Win32SliderMeta {
  double min_value = 0.0;
  double max_value = 1.0;
  double step = 0.0;
};

std::unordered_map<HWND, Win32SliderMeta>& Win32SliderMetaMap() {
  static auto* map = new std::unordered_map<HWND, Win32SliderMeta>();
  return *map;
}

struct Win32ControlHook {
  HWND hwnd = nullptr;
  HWND hooked_parent = nullptr;
  int parent_handler_id = 0;
  std::function<void(bool)> bool_cb;
  std::function<void(double)> double_cb;
  std::function<void(int)> int_cb;
};

std::unordered_map<HWND, Win32ControlHook*>& Win32HookMap() {
  static auto* map = new std::unordered_map<HWND, Win32ControlHook*>();
  return *map;
}

void UnhookWin32Parent(Win32ControlHook* hook) {
  if (!hook) {
    return;
  }
  if (hook->hooked_parent && hook->parent_handler_id != 0) {
    WindowMessageDispatcher::GetInstance().UnregisterHandler(hook->hooked_parent,
                                                             hook->parent_handler_id);
  }
  hook->hooked_parent = nullptr;
  hook->parent_handler_id = 0;
}

void AttachWin32ParentHook(Win32ControlHook* hook) {
  if (!hook || !hook->hwnd || !IsWindow(hook->hwnd)) {
    return;
  }
  HWND parent = GetAncestor(hook->hwnd, GA_PARENT);
  if (parent == hook->hooked_parent) {
    return;
  }
  UnhookWin32Parent(hook);
  if (!parent || !IsWindow(parent)) {
    return;
  }
  hook->hooked_parent = parent;
  HWND target = hook->hwnd;
  hook->parent_handler_id = WindowMessageDispatcher::GetInstance().RegisterHandler(
      parent, [target](HWND, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
        auto it = Win32HookMap().find(target);
        if (it == Win32HookMap().end()) {
          return WindowMessageDispatcher::kNotHandled;
        }
        Win32ControlHook* active = it->second;
        if (msg == WM_COMMAND && reinterpret_cast<HWND>(lp) == target) {
          const UINT code = HIWORD(wp);
          if (code == BN_CLICKED && active->bool_cb) {
            const bool checked = SendMessageW(target, BM_GETCHECK, 0, 0) == BST_CHECKED;
            auto cb = active->bool_cb;
            cb(checked);
          } else if (code == CBN_SELCHANGE && active->int_cb) {
            const int sel = static_cast<int>(SendMessageW(target, CB_GETCURSEL, 0, 0));
            auto cb = active->int_cb;
            cb(sel == CB_ERR ? -1 : sel);
          }
        } else if (msg == WM_HSCROLL && reinterpret_cast<HWND>(lp) == target &&
                   active->double_cb) {
          const auto meta_it = Win32SliderMetaMap().find(target);
          const double min_v = meta_it != Win32SliderMetaMap().end() ? meta_it->second.min_value : 0.0;
          const double max_v = meta_it != Win32SliderMetaMap().end() ? meta_it->second.max_value : 1.0;
          const int pos = static_cast<int>(SendMessageW(target, TBM_GETPOS, 0, 0));
          const double frac =
              (std::clamp)(static_cast<double>(pos) / static_cast<double>(kWin32SliderScale), 0.0,
                           1.0);
          const double value = min_v + frac * (max_v - min_v);
          auto cb = active->double_cb;
          cb(value);
        }
        return WindowMessageDispatcher::kNotHandled;
      });
}

LRESULT CALLBACK Win32ExtControlSubclass(HWND hwnd,
                                         UINT msg,
                                         WPARAM wp,
                                         LPARAM lp,
                                         UINT_PTR id,
                                         DWORD_PTR data) {
  auto* hook = reinterpret_cast<Win32ControlHook*>(data);
  if (msg == WM_WINDOWPOSCHANGED || msg == WM_SHOWWINDOW) {
    AttachWin32ParentHook(hook);
  } else if (msg == WM_NCDESTROY) {
    UnhookWin32Parent(hook);
    Win32HookMap().erase(hwnd);
    Win32SliderMetaMap().erase(hwnd);
    RemoveWindowSubclass(hwnd, Win32ExtControlSubclass, id);
    delete hook;
  }
  return DefSubclassProc(hwnd, msg, wp, lp);
}

Win32ControlHook* EnsureWin32Hook(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return nullptr;
  }
  auto it = Win32HookMap().find(hwnd);
  if (it != Win32HookMap().end()) {
    AttachWin32ParentHook(it->second);
    return it->second;
  }
  auto* hook = new Win32ControlHook();
  hook->hwnd = hwnd;
  if (!SetWindowSubclass(hwnd, Win32ExtControlSubclass, reinterpret_cast<UINT_PTR>(hook),
                         reinterpret_cast<DWORD_PTR>(hook))) {
    delete hook;
    return nullptr;
  }
  Win32HookMap()[hwnd] = hook;
  AttachWin32ParentHook(hook);
  return hook;
}

void RemoveWin32Hook(HWND hwnd) {
  auto it = Win32HookMap().find(hwnd);
  if (it == Win32HookMap().end()) {
    return;
  }
  Win32ControlHook* hook = it->second;
  UnhookWin32Parent(hook);
  Win32HookMap().erase(it);
  if (IsWindow(hwnd)) {
    RemoveWindowSubclass(hwnd, Win32ExtControlSubclass, reinterpret_cast<UINT_PTR>(hook));
  }
  delete hook;
}

int SliderValueToWin32Pos(double value, double min_val, double max_val) {
  if (max_val <= min_val) {
    return 0;
  }
  const double frac = (std::clamp)((value - min_val) / (max_val - min_val), 0.0, 1.0);
  return static_cast<int>(std::lround(frac * static_cast<double>(kWin32SliderScale)));
}

}  // namespace

namespace detail {

// ---------------------------------------------------------------------------
// Toggle
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeToggle(bool is_checked) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (XamlView::IsActive()) {
    try {
      C::ToggleSwitch sw;
      sw.OnContent(IInspectable{nullptr});
      sw.OffContent(IInspectable{nullptr});
      sw.MinWidth(0.0);
      sw.IsOn(is_checked);
      return ViewInternal::NativeControl{winrt::detach_abi(sw.as<IInspectable>())};
    } catch (...) {
      return ViewInternal::NativeControl{nullptr};
    }
  }
#endif
  HWND hwnd = CreateWin32Control(L"BUTTON", WS_TABSTOP | BS_AUTOCHECKBOX | BS_NOTIFY, 0);
  if (hwnd) {
    SendMessageW(hwnd, BM_SETCHECK, is_checked ? BST_CHECKED : BST_UNCHECKED, 0);
  }
  return ViewInternal::NativeControl{hwnd};
}

void ApplyNativeToggleChecked(ViewInternal::Impl& impl, bool is_checked) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto sw = BorrowXamlElement(impl).try_as<C::ToggleSwitch>()) {
    try {
      sw.IsOn(is_checked);
    } catch (...) {
    }
    return;
  }
#endif
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (hwnd && IsWindow(hwnd)) {
    SendMessageW(hwnd, BM_SETCHECK, is_checked ? BST_CHECKED : BST_UNCHECKED, 0);
  }
}

void HookNativeToggle(ViewInternal::Impl& impl, std::function<void(bool)> on_change) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto sw = BorrowXamlElement(impl).try_as<C::ToggleSwitch>()) {
    try {
      auto& tokens = XamlTokens()[&impl];
      if (tokens.toggled) {
        sw.Toggled(tokens.toggled);
        tokens.toggled = {};
      }
      if (on_change) {
        tokens.toggled = sw.Toggled([cb = std::move(on_change)](auto const& sender, auto const&) {
          if (auto s = sender.template try_as<C::ToggleSwitch>()) {
            cb(s.IsOn());
          }
        });
      } else {
        XamlTokens().erase(&impl);
      }
    } catch (...) {
    }
    return;
  }
#endif
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (!hwnd) {
    return;
  }
  if (!on_change) {
    RemoveWin32Hook(hwnd);
    return;
  }
  if (auto* hook = EnsureWin32Hook(hwnd)) {
    hook->bool_cb = std::move(on_change);
  }
}

// ---------------------------------------------------------------------------
// Checkbox
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeCheckbox(const std::string& text, bool is_checked) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (XamlView::IsActive()) {
    try {
      C::CheckBox cb;
      cb.Content(winrt::box_value(winrt::to_hstring(text)));
      cb.IsChecked(is_checked);
      return ViewInternal::NativeControl{winrt::detach_abi(cb.as<IInspectable>())};
    } catch (...) {
      return ViewInternal::NativeControl{nullptr};
    }
  }
#endif
  HWND hwnd = CreateWin32Control(L"BUTTON", WS_TABSTOP | BS_AUTOCHECKBOX | BS_NOTIFY, 0);
  if (hwnd) {
    SetWindowTextUtf8(hwnd, text);
    SendMessageW(hwnd, BM_SETCHECK, is_checked ? BST_CHECKED : BST_UNCHECKED, 0);
  }
  return ViewInternal::NativeControl{hwnd};
}

void ApplyNativeCheckboxText(ViewInternal::Impl& impl, const std::string& text) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto cb = BorrowXamlElement(impl).try_as<C::CheckBox>()) {
    try {
      cb.Content(winrt::box_value(winrt::to_hstring(text)));
    } catch (...) {
    }
    return;
  }
#endif
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (hwnd && IsWindow(hwnd)) {
    SetWindowTextUtf8(hwnd, text);
  }
}

void ApplyNativeCheckboxChecked(ViewInternal::Impl& impl, bool is_checked) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto cb = BorrowXamlElement(impl).try_as<C::CheckBox>()) {
    try {
      cb.IsChecked(is_checked);
    } catch (...) {
    }
    return;
  }
#endif
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (hwnd && IsWindow(hwnd)) {
    SendMessageW(hwnd, BM_SETCHECK, is_checked ? BST_CHECKED : BST_UNCHECKED, 0);
  }
}

void HookNativeCheckbox(ViewInternal::Impl& impl, std::function<void(bool)> on_change) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto cb = BorrowXamlElement(impl).try_as<C::CheckBox>()) {
    try {
      auto& tokens = XamlTokens()[&impl];
      if (tokens.checked) {
        cb.Checked(tokens.checked);
        tokens.checked = {};
      }
      if (tokens.unchecked) {
        cb.Unchecked(tokens.unchecked);
        tokens.unchecked = {};
      }
      if (on_change) {
        auto shared_cb = std::make_shared<std::function<void(bool)>>(std::move(on_change));
        tokens.checked = cb.Checked([shared_cb](auto const&, auto const&) { (*shared_cb)(true); });
        tokens.unchecked =
            cb.Unchecked([shared_cb](auto const&, auto const&) { (*shared_cb)(false); });
      } else {
        XamlTokens().erase(&impl);
      }
    } catch (...) {
    }
    return;
  }
#endif
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (!hwnd) {
    return;
  }
  if (!on_change) {
    RemoveWin32Hook(hwnd);
    return;
  }
  if (auto* hook = EnsureWin32Hook(hwnd)) {
    hook->bool_cb = std::move(on_change);
  }
}

// ---------------------------------------------------------------------------
// Slider
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeSlider(double min_value, double max_value, double value) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (XamlView::IsActive()) {
    try {
      C::Slider slider;
      slider.Minimum(min_value);
      slider.Maximum(max_value);
      slider.Value(value);
      return ViewInternal::NativeControl{winrt::detach_abi(slider.as<IInspectable>())};
    } catch (...) {
      return ViewInternal::NativeControl{nullptr};
    }
  }
#endif
  HWND hwnd = CreateWin32Control(TRACKBAR_CLASSW, WS_TABSTOP | TBS_HORZ | TBS_BOTH, 0);
  if (hwnd) {
    Win32SliderMetaMap()[hwnd] = Win32SliderMeta{min_value, max_value, 0.0};
    SendMessageW(hwnd, TBM_SETRANGEMIN, FALSE, 0);
    SendMessageW(hwnd, TBM_SETRANGEMAX, TRUE, kWin32SliderScale);
    SendMessageW(hwnd, TBM_SETPOS, TRUE, SliderValueToWin32Pos(value, min_value, max_value));
  }
  return ViewInternal::NativeControl{hwnd};
}

void ApplyNativeSliderRange(ViewInternal::Impl& impl, double min_value, double max_value) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto slider = BorrowXamlElement(impl).try_as<C::Slider>()) {
    try {
      slider.Minimum(min_value);
      slider.Maximum(max_value);
    } catch (...) {
    }
    return;
  }
#endif
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (hwnd && IsWindow(hwnd)) {
    auto& meta = Win32SliderMetaMap()[hwnd];
    meta.min_value = min_value;
    meta.max_value = max_value;
  }
}

void ApplyNativeSliderValue(ViewInternal::Impl& impl, double value) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto slider = BorrowXamlElement(impl).try_as<C::Slider>()) {
    try {
      slider.Value(value);
    } catch (...) {
    }
    return;
  }
#endif
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (hwnd && IsWindow(hwnd)) {
    const auto it = Win32SliderMetaMap().find(hwnd);
    const double min_v = it != Win32SliderMetaMap().end() ? it->second.min_value : 0.0;
    const double max_v = it != Win32SliderMetaMap().end() ? it->second.max_value : 1.0;
    SendMessageW(hwnd, TBM_SETPOS, TRUE, SliderValueToWin32Pos(value, min_v, max_v));
  }
}

void ApplyNativeSliderStep(ViewInternal::Impl& impl,
                           double step,
                           double min_value,
                           double max_value) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto slider = BorrowXamlElement(impl).try_as<C::Slider>()) {
    try {
      slider.StepFrequency(step > 0.0 ? step : (max_value > min_value ? (max_value - min_value) / 100.0 : 1.0));
    } catch (...) {
    }
    return;
  }
#endif
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (hwnd && IsWindow(hwnd)) {
    auto& meta = Win32SliderMetaMap()[hwnd];
    meta.min_value = min_value;
    meta.max_value = max_value;
    meta.step = step;
  }
}

void HookNativeSlider(ViewInternal::Impl& impl, std::function<void(double)> on_change) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto slider = BorrowXamlElement(impl).try_as<C::Slider>()) {
    try {
      auto& tokens = XamlTokens()[&impl];
      if (tokens.value_changed) {
        slider.ValueChanged(tokens.value_changed);
        tokens.value_changed = {};
      }
      if (on_change) {
        tokens.value_changed = slider.ValueChanged(
            [cb = std::move(on_change)](auto const&, auto const& args) { cb(args.NewValue()); });
      } else {
        XamlTokens().erase(&impl);
      }
    } catch (...) {
    }
    return;
  }
#endif
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (!hwnd) {
    return;
  }
  if (!on_change) {
    RemoveWin32Hook(hwnd);
    return;
  }
  if (auto* hook = EnsureWin32Hook(hwnd)) {
    hook->double_cb = std::move(on_change);
  }
}

// ---------------------------------------------------------------------------
// Picker
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativePicker() {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (XamlView::IsActive()) {
    try {
      C::ComboBox combo;
      return ViewInternal::NativeControl{winrt::detach_abi(combo.as<IInspectable>())};
    } catch (...) {
      return ViewInternal::NativeControl{nullptr};
    }
  }
#endif
  HWND hwnd = CreateWin32Control(WC_COMBOBOXW, WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, 0);
  return ViewInternal::NativeControl{hwnd};
}

void ApplyNativePickerItems(ViewInternal::Impl& impl,
                            const std::vector<std::string>& items,
                            int selected_index) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto combo = BorrowXamlElement(impl).try_as<C::ComboBox>()) {
    try {
      combo.Items().Clear();
      for (const auto& item : items) {
        combo.Items().Append(winrt::box_value(winrt::to_hstring(item)));
      }
      combo.SelectedIndex(selected_index);
    } catch (...) {
    }
    return;
  }
#endif
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  SendMessageW(hwnd, CB_RESETCONTENT, 0, 0);
  for (const auto& item : items) {
    const std::wstring wide = StringToWString(item);
    SendMessageW(hwnd, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide.c_str()));
  }
  SendMessageW(hwnd, CB_SETCURSEL, static_cast<WPARAM>(selected_index), 0);
}

void ApplyNativePickerSelectedIndex(ViewInternal::Impl& impl, int selected_index) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto combo = BorrowXamlElement(impl).try_as<C::ComboBox>()) {
    try {
      combo.SelectedIndex(selected_index);
    } catch (...) {
    }
    return;
  }
#endif
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (hwnd && IsWindow(hwnd)) {
    SendMessageW(hwnd, CB_SETCURSEL, static_cast<WPARAM>(selected_index), 0);
  }
}

void HookNativePicker(ViewInternal::Impl& impl, std::function<void(int)> on_change) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto combo = BorrowXamlElement(impl).try_as<C::ComboBox>()) {
    try {
      auto& tokens = XamlTokens()[&impl];
      if (tokens.selection_changed) {
        combo.SelectionChanged(tokens.selection_changed);
        tokens.selection_changed = {};
      }
      if (on_change) {
        tokens.selection_changed = combo.SelectionChanged(
            [cb = std::move(on_change)](auto const& sender, auto const&) {
              if (auto c = sender.template try_as<C::ComboBox>()) {
                cb(c.SelectedIndex());
              }
            });
      } else {
        XamlTokens().erase(&impl);
      }
    } catch (...) {
    }
    return;
  }
#endif
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (!hwnd) {
    return;
  }
  if (!on_change) {
    RemoveWin32Hook(hwnd);
    return;
  }
  if (auto* hook = EnsureWin32Hook(hwnd)) {
    hook->int_cb = std::move(on_change);
  }
}

// ---------------------------------------------------------------------------
// ProgressBar
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeProgressBar(double value) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (XamlView::IsActive()) {
    try {
      C::ProgressBar bar;
      bar.Minimum(0.0);
      bar.Maximum(1.0);
      bar.Value(value);
      bar.IsIndeterminate(false);
      return ViewInternal::NativeControl{winrt::detach_abi(bar.as<IInspectable>())};
    } catch (...) {
      return ViewInternal::NativeControl{nullptr};
    }
  }
#endif
  HWND hwnd = CreateWin32Control(PROGRESS_CLASSW, PBS_SMOOTH, 0);
  if (hwnd) {
    SendMessageW(hwnd, PBM_SETRANGE32, 0, kWin32ProgressScale);
    SendMessageW(hwnd, PBM_SETPOS,
                 static_cast<WPARAM>(std::lround(value * static_cast<double>(kWin32ProgressScale))),
                 0);
  }
  return ViewInternal::NativeControl{hwnd};
}

void ApplyNativeProgressBarValue(ViewInternal::Impl& impl, double value) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto bar = BorrowXamlElement(impl).try_as<C::ProgressBar>()) {
    try {
      bar.Value(value);
    } catch (...) {
    }
    return;
  }
#endif
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (hwnd && IsWindow(hwnd)) {
    SendMessageW(hwnd, PBM_SETPOS,
                 static_cast<WPARAM>(std::lround(value * static_cast<double>(kWin32ProgressScale))),
                 0);
  }
}

void ApplyNativeProgressBarIndeterminate(ViewInternal::Impl& impl, bool is_indeterminate) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto bar = BorrowXamlElement(impl).try_as<C::ProgressBar>()) {
    try {
      bar.IsIndeterminate(is_indeterminate);
    } catch (...) {
    }
    return;
  }
#endif
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
  if (is_indeterminate) {
    style |= PBS_MARQUEE;
  } else {
    style &= ~PBS_MARQUEE;
  }
  SetWindowLongPtrW(hwnd, GWL_STYLE, style);
  SendMessageW(hwnd, PBM_SETMARQUEE, is_indeterminate ? TRUE : FALSE, 30);
}

}  // namespace detail
}  // namespace nativeapi

#endif  // NATIVEAPI_EXCLUDE_VIEW_CONTROLS
