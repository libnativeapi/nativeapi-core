// ScrollView on Windows (WinUI 3 ScrollViewer + Canvas, or Win32 scroll container).

#include "../../scroll_view.h"

// clang-format off
#include <windows.h>
#include <commctrl.h>
// clang-format on

#include <algorithm>
#include <cmath>
#include <functional>
#include <unordered_map>

#ifdef NATIVEAPI_ENABLE_WINUI3
#undef GetCurrentTime
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.h>
#endif

#include "view_internal_windows.h"
#include "window_message_dispatcher.h"

namespace nativeapi {

namespace {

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

std::unordered_map<const ViewInternal::Impl*, winrt::event_token>& XamlScrollTokens() {
  static auto* map = new std::unordered_map<const ViewInternal::Impl*, winrt::event_token>();
  return *map;
}
#endif

struct Win32ScrollState {
  HWND viewport = nullptr;
  HWND content = nullptr;
  Size content_size{0.0, 0.0};
  Point offset{0.0, 0.0};
  bool horizontal = false;
  bool vertical = true;
  bool shows_indicators = true;
  std::function<void(double, double)> on_scroll;
};

std::unordered_map<HWND, Win32ScrollState*>& Win32ScrollMap() {
  static auto* map = new std::unordered_map<HWND, Win32ScrollState*>();
  return *map;
}

void SyncWin32ScrollLayout(Win32ScrollState* state, bool emit) {
  if (!state || !state->viewport || !IsWindow(state->viewport)) {
    return;
  }
  RECT client{};
  GetClientRect(state->viewport, &client);
  const double scale = ScaleFor(state->viewport);
  const double view_w = static_cast<double>(client.right - client.left) / scale;
  const double view_h = static_cast<double>(client.bottom - client.top) / scale;
  const double max_x = state->horizontal ? (std::max)(0.0, state->content_size.width - view_w) : 0.0;
  const double max_y = state->vertical ? (std::max)(0.0, state->content_size.height - view_h) : 0.0;
  const Point next{(std::clamp)(state->offset.x, 0.0, max_x),
                   (std::clamp)(state->offset.y, 0.0, max_y)};
  const bool changed = next.x != state->offset.x || next.y != state->offset.y;
  state->offset = next;

  if (state->content && IsWindow(state->content)) {
    SetWindowPos(state->content, nullptr, ToPixels(-state->offset.x, scale),
                 ToPixels(-state->offset.y, scale), ToPixels(state->content_size.width, scale),
                 ToPixels(state->content_size.height, scale), SWP_NOZORDER | SWP_NOACTIVATE);
    if (changed) {
      RedrawWindow(state->viewport, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
  }

  auto update_bar = [&](int bar, bool enabled, double total, double page, double pos) {
    if (enabled && state->shows_indicators && total > page) {
      SCROLLINFO si{};
      si.cbSize = sizeof(si);
      si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
      si.nMin = 0;
      si.nMax = (std::max)(0, ToPixels(total, scale) - 1);
      si.nPage = static_cast<UINT>((std::max)(1, ToPixels(page, scale)));
      si.nPos = ToPixels(pos, scale);
      SetScrollInfo(state->viewport, bar, &si, TRUE);
      ShowScrollBar(state->viewport, bar, TRUE);
    } else {
      ShowScrollBar(state->viewport, bar, FALSE);
    }
  };
  update_bar(SB_HORZ, state->horizontal, state->content_size.width, view_w, state->offset.x);
  update_bar(SB_VERT, state->vertical, state->content_size.height, view_h, state->offset.y);

  if (emit && changed && state->on_scroll) {
    auto cb = state->on_scroll;
    cb(state->offset.x, state->offset.y);
  }
}

LRESULT CALLBACK Win32ScrollSubclass(HWND hwnd,
                                     UINT msg,
                                     WPARAM wp,
                                     LPARAM lp,
                                     UINT_PTR id,
                                     DWORD_PTR data) {
  auto* state = reinterpret_cast<Win32ScrollState*>(data);
  if (msg == WM_NCDESTROY) {
    Win32ScrollMap().erase(hwnd);
    RemoveWindowSubclass(hwnd, Win32ScrollSubclass, id);
    delete state;
    return DefSubclassProc(hwnd, msg, wp, lp);
  }
  if (state) {
    if (msg == WM_SIZE) {
      SyncWin32ScrollLayout(state, false);
    } else if (msg == WM_MOUSEWHEEL && state->vertical) {
      const short delta = GET_WHEEL_DELTA_WPARAM(wp);
      state->offset.y = (std::max)(0.0, state->offset.y - (static_cast<double>(delta) / 120.0) * 48.0);
      SyncWin32ScrollLayout(state, true);
      return 0;
    } else if (msg == WM_MOUSEHWHEEL && state->horizontal) {
      const short delta = GET_WHEEL_DELTA_WPARAM(wp);
      state->offset.x = (std::max)(0.0, state->offset.x + (static_cast<double>(delta) / 120.0) * 48.0);
      SyncWin32ScrollLayout(state, true);
      return 0;
    } else if (msg == WM_VSCROLL && state->vertical) {
      const double scale = ScaleFor(hwnd);
      SCROLLINFO si{};
      si.cbSize = sizeof(si);
      si.fMask = SIF_ALL;
      GetScrollInfo(hwnd, SB_VERT, &si);
      int pos = si.nPos;
      switch (LOWORD(wp)) {
        case SB_LINEUP:
          pos -= ToPixels(24.0, scale);
          break;
        case SB_LINEDOWN:
          pos += ToPixels(24.0, scale);
          break;
        case SB_PAGEUP:
          pos -= static_cast<int>(si.nPage);
          break;
        case SB_PAGEDOWN:
          pos += static_cast<int>(si.nPage);
          break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
          pos = si.nTrackPos;
          break;
        default:
          break;
      }
      state->offset.y = (std::max)(0.0, static_cast<double>(pos) / scale);
      SyncWin32ScrollLayout(state, true);
      return 0;
    } else if (msg == WM_HSCROLL && state->horizontal) {
      const double scale = ScaleFor(hwnd);
      SCROLLINFO si{};
      si.cbSize = sizeof(si);
      si.fMask = SIF_ALL;
      GetScrollInfo(hwnd, SB_HORZ, &si);
      int pos = si.nPos;
      switch (LOWORD(wp)) {
        case SB_LINELEFT:
          pos -= ToPixels(24.0, scale);
          break;
        case SB_LINERIGHT:
          pos += ToPixels(24.0, scale);
          break;
        case SB_PAGELEFT:
          pos -= static_cast<int>(si.nPage);
          break;
        case SB_PAGERIGHT:
          pos += static_cast<int>(si.nPage);
          break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
          pos = si.nTrackPos;
          break;
        default:
          break;
      }
      state->offset.x = (std::max)(0.0, static_cast<double>(pos) / scale);
      SyncWin32ScrollLayout(state, true);
      return 0;
    }
  }
  return DefSubclassProc(hwnd, msg, wp, lp);
}

Win32ScrollState* FindWin32ScrollState(const ViewInternal::Impl& impl) {
  HWND hwnd = impl.platform ? impl.platform->hwnd : nullptr;
  if (!hwnd) {
    return nullptr;
  }
  const auto it = Win32ScrollMap().find(hwnd);
  return it != Win32ScrollMap().end() ? it->second : nullptr;
}

}  // namespace

namespace detail {

ViewInternal::NativeControl CreateNativeScrollView() {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (XamlView::IsActive()) {
    try {
      C::ScrollViewer viewer;
      viewer.HorizontalScrollMode(C::ScrollMode::Disabled);
      viewer.VerticalScrollMode(C::ScrollMode::Enabled);
      viewer.HorizontalScrollBarVisibility(C::ScrollBarVisibility::Disabled);
      viewer.VerticalScrollBarVisibility(C::ScrollBarVisibility::Auto);
      viewer.ZoomMode(C::ZoomMode::Disabled);
      viewer.Background(X::Media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
      return ViewInternal::NativeControl{winrt::detach_abi(viewer.as<IInspectable>())};
    } catch (...) {
      return ViewInternal::NativeControl{nullptr};
    }
  }
#endif
  void* raw = ViewInternal::Impl::CreateNativeContainer();
  HWND hwnd = static_cast<HWND>(raw);
  if (hwnd && IsWindow(hwnd)) {
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_CLIPCHILDREN);
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (ex & WS_EX_TRANSPARENT) {
      SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex & ~WS_EX_TRANSPARENT);
    }
    SetPropW(hwnd, kViewOpaqueSurfaceProperty, reinterpret_cast<HANDLE>(1));
    SetPropW(hwnd, kViewWheelScrollableProperty, reinterpret_cast<HANDLE>(1));
    auto* state = new Win32ScrollState();
    state->viewport = hwnd;
    if (SetWindowSubclass(hwnd, Win32ScrollSubclass, reinterpret_cast<UINT_PTR>(state),
                          reinterpret_cast<DWORD_PTR>(state))) {
      Win32ScrollMap()[hwnd] = state;
    } else {
      delete state;
    }
  }
  return ViewInternal::NativeControl{hwnd};
}

void AttachNativeScrollContent(ViewInternal::Impl& scroll_impl, ViewInternal::Impl& content_impl) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto viewer = BorrowXamlElement(scroll_impl).try_as<C::ScrollViewer>()) {
    if (auto content = BorrowXamlElement(content_impl).try_as<X::UIElement>()) {
      try {
        if (auto fe = content.try_as<X::FrameworkElement>()) {
          fe.HorizontalAlignment(X::HorizontalAlignment::Left);
          fe.VerticalAlignment(X::VerticalAlignment::Top);
        }
        viewer.Content(content);
      } catch (...) {
      }
    }
    return;
  }
#endif
  auto* state = FindWin32ScrollState(scroll_impl);
  HWND content_hwnd = content_impl.platform ? content_impl.platform->hwnd : nullptr;
  if (!state || !content_hwnd || !IsWindow(content_hwnd)) {
    return;
  }
  state->content = content_hwnd;
  SetParent(content_hwnd, state->viewport);
  ShowWindow(content_hwnd, SW_SHOWNA);
  SyncWin32ScrollLayout(state, false);
}

void DetachNativeScrollContent(ViewInternal::Impl& scroll_impl, ViewInternal::Impl& content_impl) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto viewer = BorrowXamlElement(scroll_impl).try_as<C::ScrollViewer>()) {
    try {
      viewer.Content(nullptr);
    } catch (...) {
    }
    return;
  }
#endif
  auto* state = FindWin32ScrollState(scroll_impl);
  HWND content_hwnd = content_impl.platform ? content_impl.platform->hwnd : nullptr;
  if (state && state->content == content_hwnd) {
    state->content = nullptr;
    if (content_hwnd && IsWindow(content_hwnd)) {
      SetParent(content_hwnd, WindowMessageDispatcher::GetInstance().GetHostWindow());
    }
  }
}

void ApplyNativeScrollContentSize(ViewInternal::Impl& scroll_impl,
                                  ViewInternal::Impl& content_impl,
                                  Size size) {
  content_impl.frame = Rectangle{0.0, 0.0, size.width, size.height};
  content_impl.has_frame = true;
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto content = BorrowXamlElement(content_impl).try_as<X::FrameworkElement>()) {
    try {
      content.Width(size.width);
      content.Height(size.height);
      content.InvalidateMeasure();
      content.InvalidateArrange();
      if (auto viewer = BorrowXamlElement(scroll_impl).try_as<C::ScrollViewer>()) {
        viewer.InvalidateMeasure();
        viewer.InvalidateArrange();
      }
    } catch (...) {
    }
    return;
  }
#endif
  if (auto* state = FindWin32ScrollState(scroll_impl)) {
    state->content_size = size;
    SyncWin32ScrollLayout(state, false);
  }
}

void ApplyNativeScrollPolicy(ViewInternal::Impl& scroll_impl,
                             bool horizontal,
                             bool vertical,
                             bool show_indicators) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto viewer = BorrowXamlElement(scroll_impl).try_as<C::ScrollViewer>()) {
    try {
      viewer.HorizontalScrollMode(horizontal ? C::ScrollMode::Enabled : C::ScrollMode::Disabled);
      viewer.VerticalScrollMode(vertical ? C::ScrollMode::Enabled : C::ScrollMode::Disabled);
      viewer.HorizontalScrollBarVisibility(
          horizontal ? (show_indicators ? C::ScrollBarVisibility::Auto
                                        : C::ScrollBarVisibility::Hidden)
                     : C::ScrollBarVisibility::Disabled);
      viewer.VerticalScrollBarVisibility(
          vertical ? (show_indicators ? C::ScrollBarVisibility::Auto
                                      : C::ScrollBarVisibility::Hidden)
                   : C::ScrollBarVisibility::Disabled);
    } catch (...) {
    }
    return;
  }
#endif
  if (auto* state = FindWin32ScrollState(scroll_impl)) {
    state->horizontal = horizontal;
    state->vertical = vertical;
    state->shows_indicators = show_indicators;
    SyncWin32ScrollLayout(state, false);
  }
}

void ApplyNativeScrollOffset(ViewInternal::Impl& scroll_impl, Point offset, bool animated) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto viewer = BorrowXamlElement(scroll_impl).try_as<C::ScrollViewer>()) {
    try {
      viewer.ChangeView(offset.x, offset.y, nullptr, !animated);
    } catch (...) {
    }
    return;
  }
#endif
  (void)animated;
  if (auto* state = FindWin32ScrollState(scroll_impl)) {
    state->offset = offset;
    SyncWin32ScrollLayout(state, false);
  }
}

Point ReadNativeScrollOffset(const ViewInternal::Impl& scroll_impl, Point fallback) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto viewer = BorrowXamlElement(scroll_impl).try_as<C::ScrollViewer>()) {
    try {
      return Point{(std::max)(0.0, viewer.HorizontalOffset()),
                   (std::max)(0.0, viewer.VerticalOffset())};
    } catch (...) {
      return fallback;
    }
  }
#endif
  if (auto* state = FindWin32ScrollState(scroll_impl)) {
    return state->offset;
  }
  return fallback;
}

void HookNativeScrollView(ViewInternal::Impl& scroll_impl,
                          std::function<void(double, double)> on_scroll) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (auto viewer = BorrowXamlElement(scroll_impl).try_as<C::ScrollViewer>()) {
    try {
      auto& tokens = XamlScrollTokens();
      if (auto it = tokens.find(&scroll_impl); it != tokens.end()) {
        viewer.ViewChanged(it->second);
        tokens.erase(it);
      }
      if (on_scroll) {
        tokens[&scroll_impl] = viewer.ViewChanged(
            [cb = std::move(on_scroll)](auto const& sender, auto const&) {
              if (auto sv = sender.template try_as<C::ScrollViewer>()) {
                cb((std::max)(0.0, sv.HorizontalOffset()), (std::max)(0.0, sv.VerticalOffset()));
              }
            });
      }
    } catch (...) {
    }
    return;
  }
#endif
  if (auto* state = FindWin32ScrollState(scroll_impl)) {
    state->on_scroll = std::move(on_scroll);
  }
}

}  // namespace detail
}  // namespace nativeapi
