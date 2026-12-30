// Toggle, Checkbox, Slider, Picker, ProgressBar, and Separator on Windows (WinUI 3 + Win32).

#include "../../view_controls.h"

#ifndef NATIVEAPI_EXCLUDE_VIEW_CONTROLS

// clang-format off
#include <windows.h>
#include <commctrl.h>
#include "gdiplus_compat.h"
// clang-format on

#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#ifdef NATIVEAPI_ENABLE_WINUI3
#undef GetCurrentTime
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.h>
#endif

#include "view_internal_windows.h"
#include "window_message_dispatcher.h"

namespace nativeapi {

namespace {

constexpr int kWin32SliderScale = 10000;
constexpr int kWin32ProgressScale = 1000;
constexpr UINT_PTR kTogglePaintSubclassId = 0x4E415654;  // 'NAVT'

void AddPillPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h) {
  const float d = (std::min)(w, h);
  if (d <= 1.0f) {
    path.AddRectangle(Gdiplus::RectF(x, y, w, h));
    return;
  }
  path.AddArc(x, y, d, d, 90.0f, 180.0f);
  path.AddArc(x + w - d, y, d, d, 270.0f, 180.0f);
  path.CloseFigure();
}

LRESULT CALLBACK Win32TogglePaintSubclass(HWND hwnd,
                                          UINT msg,
                                          WPARAM wp,
                                          LPARAM lp,
                                          UINT_PTR id,
                                          DWORD_PTR) {
  if (msg == WM_NCDESTROY) {
    RemovePropW(hwnd, kViewToggleSwitchProperty);
    RemoveWindowSubclass(hwnd, Win32TogglePaintSubclass, id);
    return DefSubclassProc(hwnd, msg, wp, lp);
  }
  if (msg == WM_ERASEBKGND) {
    return 1;
  }
  if (msg == WM_PAINT) {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (hdc && w > 0 && h > 0 && EnsureGdiPlusStarted()) {
      const double scale = ScaleFor(hwnd);
      const bool checked = SendMessageW(hwnd, BM_GETCHECK, 0, 0) == BST_CHECKED;
      const bool enabled = IsWindowEnabled(hwnd) != FALSE;
      const COLORREF parent_bg = EffectiveBackgroundBehind(hwnd);
      const int luma =
          (GetRValue(parent_bg) * 299 + GetGValue(parent_bg) * 587 + GetBValue(parent_bg) * 114) /
          1000;
      const bool dark_bg = luma < 128;

      Color on_tint{0, 122, 255, 255};
      if (auto* impl =
              reinterpret_cast<ViewInternal::Impl*>(GetPropW(hwnd, kViewImplProperty))) {
        if (impl->background_color.a > 0) {
          on_tint = impl->background_color;
        }
      }

      Gdiplus::Bitmap back_buffer(w, h, PixelFormat32bppPARGB);
      Gdiplus::Graphics g(&back_buffer);
      g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
      g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
      g.Clear(Gdiplus::Color(255, GetRValue(parent_bg), GetGValue(parent_bg),
                             GetBValue(parent_bg)));

      const float pill_h =
          (std::min)(static_cast<float>(h), static_cast<float>(ToPixels(20.0, scale)));
      const float pill_w =
          (std::min)(static_cast<float>(w), static_cast<float>(ToPixels(36.0, scale)));
      const float pill_x = (static_cast<float>(w) - pill_w) * 0.5f;
      const float pill_y = (static_cast<float>(h) - pill_h) * 0.5f;

      Gdiplus::GraphicsPath track_path;
      AddPillPath(track_path, pill_x + 0.5f, pill_y + 0.5f, (std::max)(1.0f, pill_w - 1.0f),
                  (std::max)(1.0f, pill_h - 1.0f));

      COLORREF track_rgb = 0;
      if (checked) {
        track_rgb = BlendColorOver(on_tint, parent_bg);
      } else {
        const Color off_fill = dark_bg ? Color{255, 255, 255, 48} : Color{120, 120, 128, 48};
        track_rgb = BlendColorOver(off_fill, parent_bg);
      }
      if (!enabled) {
        const Color dimmed{GetRValue(track_rgb), GetGValue(track_rgb), GetBValue(track_rgb), 115};
        track_rgb = BlendColorOver(dimmed, parent_bg);
      }
      Gdiplus::SolidBrush track_brush(
          Gdiplus::Color(255, GetRValue(track_rgb), GetGValue(track_rgb), GetBValue(track_rgb)));
      g.FillPath(&track_brush, &track_path);

      if (!checked) {
        const Color border_c = dark_bg ? Color{255, 255, 255, 64} : Color{0, 0, 0, 48};
        const COLORREF border_rgb = BlendColorOver(border_c, parent_bg);
        Gdiplus::Pen border_pen(Gdiplus::Color(enabled ? 255 : 115, GetRValue(border_rgb),
                                               GetGValue(border_rgb), GetBValue(border_rgb)),
                                1.0f);
        g.DrawPath(&border_pen, &track_path);
      }

      const float inset = (std::max)(2.0f, static_cast<float>(ToPixels(2.0, scale)));
      const float knob_d = (std::max)(4.0f, pill_h - inset * 2.0f);
      const float knob_x = checked ? (pill_x + pill_w - inset - knob_d) : (pill_x + inset);
      const float knob_y = pill_y + inset;
      Gdiplus::SolidBrush knob_brush(Gdiplus::Color(enabled ? 255 : 210, 255, 255, 255));
      g.FillEllipse(&knob_brush, knob_x, knob_y, knob_d, knob_d);
      Gdiplus::Pen knob_ring(Gdiplus::Color(enabled ? 40 : 24, 0, 0, 0), 1.0f);
      g.DrawEllipse(&knob_ring, knob_x, knob_y, knob_d, knob_d);

      Gdiplus::Graphics screen_g(hdc);
      screen_g.DrawImage(&back_buffer, 0, 0);
    }
    EndPaint(hwnd, &ps);
    return 0;
  }
  const LRESULT res = DefSubclassProc(hwnd, msg, wp, lp);
  if (msg == BM_SETCHECK || msg == WM_ENABLE || msg == WM_SETFOCUS || msg == WM_KILLFOCUS ||
      msg == WM_LBUTTONUP || msg == WM_KEYUP) {
    InvalidateRect(hwnd, nullptr, FALSE);
  }
  return res;
}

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

template <typename Fn>
ViewInternal::NativeControl CreateXamlControl(Fn&& make_elem) {
  try {
    return ViewInternal::NativeControl{winrt::detach_abi(make_elem().template as<IInspectable>())};
  } catch (...) {
    return ViewInternal::NativeControl{nullptr};
  }
}

template <typename T, typename Fn>
bool WithXaml(const ViewInternal::Impl& impl, Fn&& fn) {
  auto elem = BorrowXamlElement(impl).try_as<T>();
  if (!elem) return false;
  try {
    fn(elem);
  } catch (...) {
  }
  return true;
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
  if (hook->parent_handler_id != 0) {
    WindowMessageDispatcher::GetInstance().UnregisterHandler(hook->parent_handler_id);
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
      parent, {WM_COMMAND, WM_HSCROLL},
      [target](HWND, UINT msg, WPARAM wp, LPARAM lp) -> std::optional<LRESULT> {
        auto it = Win32HookMap().find(target);
        if (it == Win32HookMap().end()) {
          return std::nullopt;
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
        return std::nullopt;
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
  if (it == Win32HookMap().end()) return;
  Win32ControlHook* hook = it->second;
  UnhookWin32Parent(hook);
  Win32HookMap().erase(it);
  if (IsWindow(hwnd)) {
    RemoveWindowSubclass(hwnd, Win32ExtControlSubclass, reinterpret_cast<UINT_PTR>(hook));
  }
  delete hook;
}

template <typename Cb>
void SetWin32HookCallback(ViewInternal::Impl& impl, Cb Win32ControlHook::*field, Cb on_change) {
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (!hwnd) return;
  if (!on_change) {
    RemoveWin32Hook(hwnd);
    return;
  }
  if (auto* hook = EnsureWin32Hook(hwnd)) {
    hook->*field = std::move(on_change);
  }
}

HWND LiveHwnd(const ViewInternal::Impl& impl) {
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  return (hwnd && IsWindow(hwnd)) ? hwnd : nullptr;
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
    return CreateXamlControl([&] {
      C::ToggleSwitch sw;
      sw.OnContent(IInspectable{nullptr});
      sw.OffContent(IInspectable{nullptr});
      sw.MinWidth(0.0);
      sw.Padding(X::Thickness{0, 0, 0, 0});
      sw.IsOn(is_checked);
      return sw;
    });
  }
#endif
  HWND hwnd = CreateWin32Control(L"BUTTON", WS_TABSTOP | BS_AUTOCHECKBOX | BS_NOTIFY, 0);
  if (hwnd) {
    SetPropW(hwnd, kViewToggleSwitchProperty, reinterpret_cast<HANDLE>(1));
    SetWindowSubclass(hwnd, Win32TogglePaintSubclass, kTogglePaintSubclassId, 0);
    SendMessageW(hwnd, BM_SETCHECK, is_checked ? BST_CHECKED : BST_UNCHECKED, 0);
  }
  return ViewInternal::NativeControl{hwnd};
}

void ApplyNativeToggleChecked(ViewInternal::Impl& impl, bool is_checked) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (WithXaml<C::ToggleSwitch>(impl, [&](C::ToggleSwitch& sw) { sw.IsOn(is_checked); })) return;
#endif
  if (HWND hwnd = LiveHwnd(impl)) {
    SendMessageW(hwnd, BM_SETCHECK, is_checked ? BST_CHECKED : BST_UNCHECKED, 0);
  }
}

bool TryReadNativeToggleChecked(const ViewInternal::Impl& impl, bool* out_checked) {
  if (!out_checked) return false;
#ifdef NATIVEAPI_ENABLE_WINUI3
  bool read = false;
  if (WithXaml<C::ToggleSwitch>(impl, [&](C::ToggleSwitch& sw) {
        *out_checked = sw.IsOn();
        read = true;
      }) &&
      read) {
    return true;
  }
#endif
  if (HWND hwnd = LiveHwnd(impl)) {
    *out_checked = (SendMessageW(hwnd, BM_GETCHECK, 0, 0) == BST_CHECKED);
    return true;
  }
  return false;
}

void HookNativeToggle(ViewInternal::Impl& impl, std::function<void(bool)> on_change) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (WithXaml<C::ToggleSwitch>(impl, [&](C::ToggleSwitch& sw) {
        auto& tokens = XamlTokens()[&impl];
        if (tokens.toggled) {
          sw.Toggled(tokens.toggled);
          tokens.toggled = {};
        }
        if (on_change) {
          tokens.toggled = sw.Toggled([cb = std::move(on_change)](auto const& sender, auto const&) {
            if (auto s = sender.template try_as<C::ToggleSwitch>()) cb(s.IsOn());
          });
        } else {
          XamlTokens().erase(&impl);
        }
      })) {
    return;
  }
#endif
  SetWin32HookCallback(impl, &Win32ControlHook::bool_cb, std::move(on_change));
}

// ---------------------------------------------------------------------------
// Checkbox
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeCheckbox(const std::string& text, bool is_checked) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (XamlView::IsActive()) {
    return CreateXamlControl([&] {
      C::CheckBox cb;
      cb.MinWidth(0.0);
      cb.MinHeight(0.0);
      cb.Content(winrt::box_value(winrt::to_hstring(text)));
      cb.IsChecked(is_checked);
      return cb;
    });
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
  if (WithXaml<C::CheckBox>(impl, [&](C::CheckBox& cb) {
        cb.Content(winrt::box_value(winrt::to_hstring(text)));
      })) {
    return;
  }
#endif
  if (HWND hwnd = LiveHwnd(impl)) SetWindowTextUtf8(hwnd, text);
}

void ApplyNativeCheckboxChecked(ViewInternal::Impl& impl, bool is_checked) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (WithXaml<C::CheckBox>(impl, [&](C::CheckBox& cb) { cb.IsChecked(is_checked); })) return;
#endif
  if (HWND hwnd = LiveHwnd(impl)) {
    SendMessageW(hwnd, BM_SETCHECK, is_checked ? BST_CHECKED : BST_UNCHECKED, 0);
  }
}

bool TryReadNativeCheckboxChecked(const ViewInternal::Impl& impl, bool* out_checked) {
  if (!out_checked) return false;
#ifdef NATIVEAPI_ENABLE_WINUI3
  bool read = false;
  if (WithXaml<C::CheckBox>(impl, [&](C::CheckBox& cb) {
        auto val = cb.IsChecked();
        *out_checked = (val != nullptr && val.Value());
        read = true;
      }) &&
      read) {
    return true;
  }
#endif
  if (HWND hwnd = LiveHwnd(impl)) {
    *out_checked = (SendMessageW(hwnd, BM_GETCHECK, 0, 0) == BST_CHECKED);
    return true;
  }
  return false;
}

void HookNativeCheckbox(ViewInternal::Impl& impl, std::function<void(bool)> on_change) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (WithXaml<C::CheckBox>(impl, [&](C::CheckBox& cb) {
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
      })) {
    return;
  }
#endif
  SetWin32HookCallback(impl, &Win32ControlHook::bool_cb, std::move(on_change));
}

// ---------------------------------------------------------------------------
// Slider
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeSlider(double min_value, double max_value, double value) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (XamlView::IsActive()) {
    return CreateXamlControl([&] {
      C::Slider slider;
      slider.Minimum(min_value);
      slider.Maximum(max_value);
      slider.Value(value);
      return slider;
    });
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
  if (WithXaml<C::Slider>(impl, [&](C::Slider& slider) {
        slider.Minimum(min_value);
        slider.Maximum(max_value);
      })) {
    return;
  }
#endif
  if (HWND hwnd = LiveHwnd(impl)) {
    auto& meta = Win32SliderMetaMap()[hwnd];
    meta.min_value = min_value;
    meta.max_value = max_value;
  }
}

void ApplyNativeSliderValue(ViewInternal::Impl& impl, double value) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (WithXaml<C::Slider>(impl, [&](C::Slider& slider) { slider.Value(value); })) return;
#endif
  if (HWND hwnd = LiveHwnd(impl)) {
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
  if (WithXaml<C::Slider>(impl, [&](C::Slider& slider) {
        slider.StepFrequency(step > 0.0
                                 ? step
                                 : (max_value > min_value ? (max_value - min_value) / 100.0 : 1.0));
      })) {
    return;
  }
#endif
  if (HWND hwnd = LiveHwnd(impl)) {
    auto& meta = Win32SliderMetaMap()[hwnd];
    meta.min_value = min_value;
    meta.max_value = max_value;
    meta.step = step;
  }
}

void HookNativeSlider(ViewInternal::Impl& impl, std::function<void(double)> on_change) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (WithXaml<C::Slider>(impl, [&](C::Slider& slider) {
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
      })) {
    return;
  }
#endif
  SetWin32HookCallback(impl, &Win32ControlHook::double_cb, std::move(on_change));
}

// ---------------------------------------------------------------------------
// Picker
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativePicker() {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (XamlView::IsActive()) {
    return CreateXamlControl([] {
      C::ComboBox combo;
      combo.MinWidth(0.0);
      return combo;
    });
  }
#endif
  return ViewInternal::NativeControl{
      CreateWin32Control(WC_COMBOBOXW, WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, 0)};
}

void ApplyNativePickerItems(ViewInternal::Impl& impl,
                            const std::vector<std::string>& items,
                            int selected_index) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (WithXaml<C::ComboBox>(impl, [&](C::ComboBox& combo) {
        combo.Items().Clear();
        for (const auto& item : items) {
          combo.Items().Append(winrt::box_value(winrt::to_hstring(item)));
        }
        combo.SelectedIndex(selected_index);
        impl.InvalidateIntrinsicSize();
      })) {
    return;
  }
#endif
  HWND hwnd = LiveHwnd(impl);
  if (!hwnd) return;
  SendMessageW(hwnd, CB_RESETCONTENT, 0, 0);
  for (const auto& item : items) {
    const std::wstring wide = StringToWString(item);
    SendMessageW(hwnd, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide.c_str()));
  }
  SendMessageW(hwnd, CB_SETCURSEL, static_cast<WPARAM>(selected_index), 0);
}

void ApplyNativePickerSelectedIndex(ViewInternal::Impl& impl, int selected_index) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (WithXaml<C::ComboBox>(impl, [&](C::ComboBox& combo) {
        combo.SelectedIndex(selected_index);
        impl.InvalidateIntrinsicSize();
      })) {
    return;
  }
#endif
  if (HWND hwnd = LiveHwnd(impl)) {
    SendMessageW(hwnd, CB_SETCURSEL, static_cast<WPARAM>(selected_index), 0);
  }
}

bool TryReadNativePickerSelectedIndex(const ViewInternal::Impl& impl, int* out_index) {
  if (!out_index) return false;
#ifdef NATIVEAPI_ENABLE_WINUI3
  bool read = false;
  if (WithXaml<C::ComboBox>(impl, [&](C::ComboBox& combo) {
        *out_index = combo.SelectedIndex();
        read = true;
      }) &&
      read) {
    return true;
  }
#endif
  if (HWND hwnd = LiveHwnd(impl)) {
    const LRESULT cur = SendMessageW(hwnd, CB_GETCURSEL, 0, 0);
    *out_index = (cur == CB_ERR) ? -1 : static_cast<int>(cur);
    return true;
  }
  return false;
}

void HookNativePicker(ViewInternal::Impl& impl, std::function<void(int)> on_change) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (WithXaml<C::ComboBox>(impl, [&](C::ComboBox& combo) {
        auto& tokens = XamlTokens()[&impl];
        if (tokens.selection_changed) {
          combo.SelectionChanged(tokens.selection_changed);
          tokens.selection_changed = {};
        }
        if (on_change) {
          tokens.selection_changed = combo.SelectionChanged(
              [cb = std::move(on_change)](auto const& sender, auto const&) {
                if (auto c = sender.template try_as<C::ComboBox>()) cb(c.SelectedIndex());
              });
        } else {
          XamlTokens().erase(&impl);
        }
      })) {
    return;
  }
#endif
  SetWin32HookCallback(impl, &Win32ControlHook::int_cb, std::move(on_change));
}

// ---------------------------------------------------------------------------
// ProgressBar
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeProgressBar(double value) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (XamlView::IsActive()) {
    return CreateXamlControl([&] {
      C::ProgressBar bar;
      bar.Minimum(0.0);
      bar.Maximum(1.0);
      bar.Value(value);
      bar.IsIndeterminate(false);
      bar.HorizontalAlignment(X::HorizontalAlignment::Stretch);
      bar.VerticalAlignment(X::VerticalAlignment::Center);

      C::ProgressRing ring;
      ring.IsActive(false);
      ring.Visibility(X::Visibility::Collapsed);
      ring.MinWidth(0.0);
      ring.MinHeight(0.0);
      ring.HorizontalAlignment(X::HorizontalAlignment::Center);
      ring.VerticalAlignment(X::VerticalAlignment::Center);

      C::Grid host;
      host.Tag(winrt::box_value(L"nativeapi.ProgressBar"));
      host.Children().Append(bar);
      host.Children().Append(ring);
      return host;
    });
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
  bool handled = false;
  WithXaml<IInspectable>(impl, [&](IInspectable& elem) {
    C::ProgressBar bar{nullptr};
    if (auto grid = elem.try_as<C::Grid>(); grid && grid.Children().Size() >= 1) {
      bar = grid.Children().GetAt(0).try_as<C::ProgressBar>();
    } else {
      bar = elem.try_as<C::ProgressBar>();
    }
    if (bar) {
      bar.Value(value);
      handled = true;
    }
  });
  if (handled) return;
#endif
  if (HWND hwnd = LiveHwnd(impl)) {
    SendMessageW(hwnd, PBM_SETPOS,
                 static_cast<WPARAM>(std::lround(value * static_cast<double>(kWin32ProgressScale))),
                 0);
  }
}

void ApplyNativeProgressBarIndeterminate(ViewInternal::Impl& impl, bool is_indeterminate) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  bool handled = false;
  WithXaml<IInspectable>(impl, [&](IInspectable& elem) {
    if (auto grid = elem.try_as<C::Grid>(); grid && grid.Children().Size() >= 2) {
      if (auto bar = grid.Children().GetAt(0).try_as<C::ProgressBar>()) {
        bar.IsIndeterminate(false);
        bar.Visibility(is_indeterminate ? X::Visibility::Collapsed : X::Visibility::Visible);
      }
      if (auto ring = grid.Children().GetAt(1).try_as<C::ProgressRing>()) {
        ring.Visibility(is_indeterminate ? X::Visibility::Visible : X::Visibility::Collapsed);
        ring.IsActive(is_indeterminate);
      }
      impl.InvalidateIntrinsicSize();
      handled = true;
    } else if (auto bar = elem.try_as<C::ProgressBar>()) {
      bar.IsIndeterminate(is_indeterminate);
      handled = true;
    }
  });
  if (handled) return;
#endif
  HWND hwnd = LiveHwnd(impl);
  if (!hwnd) return;
  LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
  style = is_indeterminate ? (style | PBS_MARQUEE) : (style & ~PBS_MARQUEE);
  SetWindowLongPtrW(hwnd, GWL_STYLE, style);
  SendMessageW(hwnd, PBM_SETMARQUEE, is_indeterminate ? TRUE : FALSE, 30);
}

// ---------------------------------------------------------------------------
// Separator
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeSeparator(SeparatorOrientation orientation) {
  const bool vertical = orientation == SeparatorOrientation::Vertical;
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (XamlView::IsActive()) {
    return CreateXamlControl([&] {
      C::Border border;
      border.Tag(winrt::box_value(vertical ? L"nativeapi.Separator.V" : L"nativeapi.Separator.H"));
      border.Background(X::Media::SolidColorBrush(winrt::Windows::UI::Color{40, 128, 128, 128}));
      border.IsHitTestVisible(false);
      border.MinWidth(vertical ? 1.0 : 0.0);
      border.MinHeight(vertical ? 0.0 : 1.0);
      return border;
    });
  }
#endif
  return ViewInternal::NativeControl{
      CreateWin32Control(L"STATIC", vertical ? SS_ETCHEDVERT : SS_ETCHEDHORZ, 0)};
}

void ApplyNativeSeparatorOrientation(ViewInternal::Impl& impl, SeparatorOrientation orientation) {
  const bool vertical = orientation == SeparatorOrientation::Vertical;
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (WithXaml<C::Border>(impl, [&](C::Border& border) {
        border.Tag(
            winrt::box_value(vertical ? L"nativeapi.Separator.V" : L"nativeapi.Separator.H"));
        border.MinWidth(vertical ? 1.0 : 0.0);
        border.MinHeight(vertical ? 0.0 : 1.0);
      })) {
    return;
  }
#endif
  HWND hwnd = LiveHwnd(impl);
  if (!hwnd) return;
  LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
  style = (style & ~static_cast<LONG_PTR>(SS_TYPEMASK)) |
          static_cast<LONG_PTR>(vertical ? SS_ETCHEDVERT : SS_ETCHEDHORZ);
  SetWindowLongPtrW(hwnd, GWL_STYLE, style);
  SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
  InvalidateRect(hwnd, nullptr, TRUE);
}

}  // namespace detail
}  // namespace nativeapi

#endif  // NATIVEAPI_EXCLUDE_VIEW_CONTROLS
