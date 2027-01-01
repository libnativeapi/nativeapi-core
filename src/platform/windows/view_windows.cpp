#include "../../view.h"

// clang-format off
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <dwrite_1.h>
#include <objidl.h>
#include <oleacc.h>
#include "gdiplus_compat.h"
// clang-format on
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <functional>
#include <limits>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../foundation/font_runtime_state.h"
#include "../../foundation/dispatcher.h"
#include "../../foundation/id_allocator.h"
#include "../../foundation/keyboard.h"
#include "../../foundation/log.h"
#if !defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURER) && !defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURE)
#include "../../screen_capturer.h"
#endif
#include "../../window.h"
#include "font_resolution_windows.h"
#include "gdi_text_layout_windows.h"
#include "view_internal_windows.h"
#include "view_update_scheduler_windows.h"
#include "window_message_dispatcher.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdiplus.lib")

namespace nativeapi {

namespace detail {
void InvalidateViewTextMetricsCache();
void NotifyWin32BackgroundTreeChanged();
#ifndef NATIVEAPI_EXCLUDE_CANVAS_VIEW
void FlushPendingWin32Canvases();
#endif
}  // namespace detail

const wchar_t* const kViewContainerClass = L"NativeApiView";
const wchar_t* const kViewImageClass = L"NativeApiImageView";
const wchar_t* const kViewOpaqueSurfaceProperty = L"NativeApiViewOpaqueSurface";
const wchar_t* const kViewWheelScrollableProperty = L"NativeApiViewWheelScrollable";
const wchar_t* const kViewBackgroundProperty = L"NativeApiViewBackground";
const wchar_t* const kViewImplProperty = L"NativeApiViewImpl";
const wchar_t* const kViewToggleSwitchProperty = L"NativeApiViewToggleSwitch";

namespace {

const wchar_t* const kViewBorderColorProperty = L"NativeApiViewBorderColor";
const wchar_t* const kViewBorderWidthProperty = L"NativeApiViewBorderWidth";
const wchar_t* const kViewCornerRadiusProperty = L"NativeApiViewCornerRadius";
// The same encoding on a top-level window of the library's own class, set by
// Window::SetBackgroundColor (window_windows.cpp) as 0x1RRGGBB. Read here only.
const wchar_t* const kWindowBackgroundProperty = L"NativeAPIBackgroundColor";

constexpr UINT_PTR kEditSubclassId = 0x4E415649;        // 'NAVI'
constexpr UINT_PTR kInputSubclassId = 0x4E41564A;       // 'NAVJ'
constexpr UINT_PTR kLabelPaintSubclassId = 0x4E41564B;  // 'NAVK'

constexpr CLSID kClsidAccPropServices = {
    0xb5f8350b, 0x0548, 0x48b1, {0xa6, 0xee, 0x88, 0xbd, 0x00, 0xb4, 0xa5, 0xe7}};
constexpr IID kIidAccPropServices = {
    0x6e26e776, 0x04f0, 0x495d, {0x80, 0xe4, 0x33, 0x30, 0x35, 0x2e, 0x31, 0x69}};
constexpr MSAAPROPID kPropidAccName = {
    0xc3a6921b, 0x4a99, 0x44f1, {0xbc, 0xa6, 0x61, 0x18, 0x70, 0x52, 0xc4, 0x31}};

void ApplyHwndAccessibleName(HWND hwnd, bool& has_acc_name, const std::optional<std::string>& label) {
  if (!hwnd || !IsWindow(hwnd)) {
    has_acc_name = false;
    return;
  }
  if (!label && !has_acc_name) {
    return;
  }
  IAccPropServices* acc = nullptr;
  HRESULT hr = CoCreateInstance(kClsidAccPropServices, nullptr, CLSCTX_INPROC_SERVER,
                                kIidAccPropServices, reinterpret_cast<void**>(&acc));
  if (hr == CO_E_NOTINITIALIZED) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    hr = CoCreateInstance(kClsidAccPropServices, nullptr, CLSCTX_INPROC_SERVER,
                          kIidAccPropServices, reinterpret_cast<void**>(&acc));
  }
  if (FAILED(hr) || !acc) {
    return;
  }
  if (label) {
    const std::wstring wide = StringToWString(*label);
    if (SUCCEEDED(acc->SetHwndPropStr(hwnd, OBJID_CLIENT, CHILDID_SELF, kPropidAccName,
                                      wide.c_str()))) {
      has_acc_name = true;
    }
  } else if (has_acc_name) {
    acc->ClearHwndProps(hwnd, OBJID_CLIENT, CHILDID_SELF, &kPropidAccName, 1);
    has_acc_name = false;
  }
  acc->Release();
}

// Shared by all View wrappers on this UI thread. Never disable WM_SETREDRAW:
// DefWindowProc changes WS_VISIBLE and can accidentally reveal hidden views.
struct PendingMove {
  HWND parent;
  RECT frame;
  RECT before;
};
struct NativeUpdateQueue;
thread_local NativeUpdateQueue* native_updates = nullptr;
struct NativeUpdateQueue {
  bool batching = false;
  std::unordered_map<HWND, PendingMove> moves;
  std::unordered_map<HWND, RECT> damage;
  NativeUpdateQueue() { native_updates = this; }
  ~NativeUpdateQueue() { native_updates = nullptr; }
};

bool BatchingViews() {
  return native_updates && native_updates->batching;
}
void CancelMove(HWND hwnd) {
  if (native_updates)
    native_updates->moves.erase(hwnd);
}

RECT ParentFrame(HWND hwnd) {
  RECT frame{};
  GetWindowRect(hwnd, &frame);
  MapWindowPoints(nullptr, GetAncestor(hwnd, GA_PARENT), reinterpret_cast<POINT*>(&frame), 2);
  return frame;
}

bool IsContainerClass(HWND hwnd) {
  wchar_t name[64] = {};
  if (!hwnd || !GetClassNameW(hwnd, name, static_cast<int>(sizeof(name) / sizeof(name[0])))) {
    return false;
  }
  return _wcsicmp(name, kViewContainerClass) == 0;
}

bool IsOpaqueSurface(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  if (!IsContainerClass(hwnd)) {
    return true;
  }
  return GetPropW(hwnd, kViewBackgroundProperty) != nullptr ||
         GetPropW(hwnd, kViewOpaqueSurfaceProperty) != nullptr;
}

HWND FindOpaqueAncestor(HWND hwnd) {
  for (HWND cur = GetAncestor(hwnd, GA_PARENT); cur; cur = GetAncestor(cur, GA_PARENT)) {
    if (IsOpaqueSurface(cur)) {
      return cur;
    }
  }
  return GetAncestor(hwnd, GA_PARENT);
}

void DamageParent(HWND hwnd, RECT before, RECT after) {
  const HWND parent = GetAncestor(hwnd, GA_PARENT);
  if (!parent)
    return;
  RECT damage{};
  UnionRect(&damage, &before, &after);
  HWND target = IsOpaqueSurface(parent) ? parent : FindOpaqueAncestor(parent);
  if (!target || !IsWindow(target)) {
    target = parent;
  }
  if (target != parent) {
    MapWindowPoints(parent, target, reinterpret_cast<POINT*>(&damage), 2);
  }
  RECT client{};
  GetClientRect(target, &client);
  if (!IntersectRect(&damage, &damage, &client))
    return;
  auto& accumulated = native_updates->damage[target];
  UnionRect(&accumulated, &accumulated, &damage);
}

ViewKind DetectKind(HWND hwnd) {
  wchar_t name[64] = {};
  if (!hwnd || !GetClassNameW(hwnd, name, static_cast<int>(sizeof(name) / sizeof(name[0])))) {
    return ViewKind::Container;
  }
  if (_wcsicmp(name, kViewImageClass) == 0) {
    return ViewKind::ImageView;
  }
  if (_wcsicmp(name, L"Static") == 0) {
    const LONG_PTR static_type = GetWindowLongPtrW(hwnd, GWL_STYLE) & SS_TYPEMASK;
    if (static_type == SS_BITMAP) {
      return ViewKind::ImageView;
    }
    if (static_type == SS_ETCHEDHORZ || static_type == SS_ETCHEDVERT) {
      return ViewKind::Separator;
    }
    return ViewKind::Label;
  }
  if (_wcsicmp(name, L"Button") == 0) {
    if (GetPropW(hwnd, kViewToggleSwitchProperty) != nullptr) {
      return ViewKind::Toggle;
    }
    const LONG_PTR btn_type = GetWindowLongPtrW(hwnd, GWL_STYLE) & BS_TYPEMASK;
    if (btn_type == BS_AUTOCHECKBOX || btn_type == BS_CHECKBOX || btn_type == BS_3STATE ||
        btn_type == BS_AUTO3STATE) {
      return ViewKind::Checkbox;
    }
    return ViewKind::Button;
  }
  if (_wcsicmp(name, L"Edit") == 0) {
    return ViewKind::TextField;
  }
  if (_wcsicmp(name, L"NativeApiCanvasView") == 0) {
    return ViewKind::Canvas;
  }
  if (_wcsicmp(name, L"ComboBox") == 0) {
    return ViewKind::Picker;
  }
  if (_wcsicmp(name, L"msctls_trackbar32") == 0) {
    return ViewKind::Slider;
  }
  if (_wcsicmp(name, L"msctls_progress32") == 0) {
    return ViewKind::ProgressBar;
  }
  if (_wcsicmp(name, L"NativeApiVirtualList") == 0) {
    return ViewKind::VirtualList;
  }
  return ViewKind::Container;
}

bool IsInteractiveNativeControl(ViewKind kind) {
  return kind == ViewKind::Button || kind == ViewKind::Checkbox || kind == ViewKind::Toggle ||
         kind == ViewKind::TextField || kind == ViewKind::Picker || kind == ViewKind::Slider;
}

bool IsFontControl(ViewKind kind) {
  return kind == ViewKind::Label || kind == ViewKind::Button || kind == ViewKind::Checkbox ||
         kind == ViewKind::Toggle || kind == ViewKind::TextField || kind == ViewKind::Picker;
}

Color DecodeArgbColor(uintptr_t stored) {
  const uint8_t a = static_cast<uint8_t>((stored >> 24) & 0xFF);
  return Color{static_cast<uint8_t>((stored >> 16) & 0xFF),
               static_cast<uint8_t>((stored >> 8) & 0xFF), static_cast<uint8_t>(stored & 0xFF),
               a == 0 ? static_cast<uint8_t>(255) : a};
}

COLORREF StoredWindowColor(uintptr_t stored) {
  return RGB((stored >> 16) & 0xFF, (stored >> 8) & 0xFF, stored & 0xFF);
}

void AddRoundedRectToPath(Gdiplus::GraphicsPath& path,
                          float x,
                          float y,
                          float w,
                          float h,
                          float r) {
  const float radius = (std::min)(r, (std::min)(w, h) * 0.5f);
  if (radius <= 0.5f) {
    path.AddRectangle(Gdiplus::RectF(x, y, w, h));
    return;
  }
  const float d = radius * 2.0f;
  path.AddArc(x, y, d, d, 180.0f, 90.0f);
  path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
  path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
  path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
  path.CloseFigure();
}

LRESULT CALLBACK ContainerWindowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  switch (msg) {
    case WM_ERASEBKGND: {
      if (!IsOpaqueSurface(hwnd)) {
        return 1;
      }
      RECT client = {};
      GetClientRect(hwnd, &client);
      HBRUSH brush = CreateSolidBrush(EffectiveBackgroundColor(hwnd));
      if (brush) {
        FillRect(reinterpret_cast<HDC>(wparam), &client, brush);
        DeleteObject(brush);
      }
      return 1;
    }
    case WM_PAINT: {
      PAINTSTRUCT ps = {};
      HDC hdc = BeginPaint(hwnd, &ps);
      const auto border_color_prop =
          reinterpret_cast<uintptr_t>(GetPropW(hwnd, kViewBorderColorProperty));
      const auto border_width_prop =
          reinterpret_cast<uintptr_t>(GetPropW(hwnd, kViewBorderWidthProperty));
      if (hdc && border_color_prop != 0 && border_width_prop != 0) {
        RECT client = {};
        GetClientRect(hwnd, &client);
        const int w = client.right - client.left;
        const int h = client.bottom - client.top;
        const int pen_width = (std::max)(1, static_cast<int>(border_width_prop));
        const Color border_rgba = DecodeArgbColor(border_color_prop);
        const auto radius_px =
            static_cast<int>(reinterpret_cast<uintptr_t>(GetPropW(hwnd, kViewCornerRadiusProperty)));
        if (w > 0 && h > 0 && radius_px > 0 && EnsureGdiPlusStarted()) {
          Gdiplus::Graphics g(hdc);
          g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
          g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
          const COLORREF blended = BlendColorOver(border_rgba, EffectiveBackgroundColor(hwnd));
          Gdiplus::Pen pen(Gdiplus::Color(255, GetRValue(blended), GetGValue(blended),
                                          GetBValue(blended)),
                           static_cast<float>(pen_width));
          const float half = static_cast<float>(pen_width) * 0.5f;
          const float clamped_r = (std::min)(static_cast<float>(radius_px),
                                             static_cast<float>((std::min)(w, h)) * 0.5f);
          const float stroke_r = (std::max)(0.0f, clamped_r - half);
          Gdiplus::GraphicsPath path;
          AddRoundedRectToPath(path, half, half,
                               (std::max)(0.0f, static_cast<float>(w) - static_cast<float>(pen_width)),
                               (std::max)(0.0f, static_cast<float>(h) - static_cast<float>(pen_width)),
                               stroke_r);
          g.DrawPath(&pen, &path);
        } else {
          const COLORREF blended = BlendColorOver(border_rgba, EffectiveBackgroundColor(hwnd));
          HPEN pen = CreatePen(PS_INSIDEFRAME, pen_width, blended);
          HGDIOBJ old_pen = pen ? SelectObject(hdc, pen) : nullptr;
          HGDIOBJ old_brush = SelectObject(hdc, GetStockObject(HOLLOW_BRUSH));
          ::Rectangle(hdc, client.left, client.top, client.right, client.bottom);
          if (old_brush) SelectObject(hdc, old_brush);
          if (old_pen) SelectObject(hdc, old_pen);
          if (pen) DeleteObject(pen);
        }
      }
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_NCDESTROY:
      RemovePropW(hwnd, kViewBackgroundProperty);
      RemovePropW(hwnd, kViewBorderColorProperty);
      RemovePropW(hwnd, kViewBorderWidthProperty);
      RemovePropW(hwnd, kViewCornerRadiusProperty);
      RemovePropW(hwnd, kViewOpaqueSurfaceProperty);
      RemovePropW(hwnd, kViewWheelScrollableProperty);
      RemovePropW(hwnd, kViewImplProperty);
      detail::NotifyWin32BackgroundTreeChanged();
      break;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LOGFONTW BuildWindowsLogFont(const std::optional<std::string>& font_family,
                             double font_size,
                             int font_weight,
                             bool italic,
                             double scale,
                             bool underline = false,
                             bool strikethrough = false) {
  return windows_font::BuildResolvedGdiLogFont(font_family, font_size, font_weight, italic, scale,
                                               underline, strikethrough);
}

LRESULT CALLBACK ImageWindowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  switch (msg) {
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps = {};
      HDC hdc = BeginPaint(hwnd, &ps);
      if (hdc && (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) == 0 &&
          EnsureGdiPlusStarted()) {
        if (auto* impl =
                reinterpret_cast<ViewInternal::Impl*>(GetPropW(hwnd, kViewImplProperty))) {
          if (impl->platform) {
            RECT rc = {};
            GetClientRect(hwnd, &rc);
            const int width = rc.right - rc.left;
            const int height = rc.bottom - rc.top;
            if (width > 0 && height > 0) {
              Gdiplus::Graphics g(hdc);
              g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
              g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
              if (impl->background_color.a != 0) {
                Gdiplus::SolidBrush bg_brush(Gdiplus::Color(
                    impl->background_color.a, impl->background_color.r, impl->background_color.g,
                    impl->background_color.b));
                g.FillRectangle(&bg_brush, 0, 0, width, height);
              }
              auto* source = impl->image
                                 ? static_cast<Gdiplus::Bitmap*>(impl->image->GetNativeObject())
                                 : nullptr;
              if (source) {
                const double iw = source->GetWidth();
                const double ih = source->GetHeight();
                if (iw > 0.0 && ih > 0.0) {
                  const double fit = (std::min)(width / iw, height / ih);
                  const int dw = (std::max)(1, static_cast<int>(std::lround(iw * fit)));
                  const int dh = (std::max)(1, static_cast<int>(std::lround(ih * fit)));
                  const int dx = (width - dw) / 2;
                  const int dy = (height - dh) / 2;
                  g.DrawImage(source, Gdiplus::Rect(dx, dy, dw, dh));
                }
              }
            }
          }
        }
      }
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_SIZE:
    case kMsgRefreshLayered: {
      if (auto* impl =
              reinterpret_cast<ViewInternal::Impl*>(GetPropW(hwnd, kViewImplProperty))) {
        if (impl->platform) {
          impl->platform->RenderImage();
        }
      }
      return 0;
    }
    case WM_NCDESTROY:
      RemovePropW(hwnd, kViewImplProperty);
      break;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

void EnsureSimpleWindowClass(const wchar_t* class_name, WNDPROC proc, bool& registered) {
  if (registered) return;
  WNDCLASSEXW wc = {};
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = proc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW
  wc.lpszClassName = class_name;
  if (RegisterClassExW(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
    registered = true;
  }
}

void EnsureImageClass() {
  static bool registered = false;
  EnsureSimpleWindowClass(kViewImageClass, ImageWindowProc, registered);
}

void EnsureContainerClass() {
  static bool registered = false;
  EnsureSimpleWindowClass(kViewContainerClass, ContainerWindowProc, registered);
}

/// Measures `text` with `font` the way a STATIC draws it: every line, no
/// mnemonic prefix. An empty text measures one line high and zero wide.
SIZE MeasureControlText(HWND hwnd, HFONT font, const std::wstring& text) {
  SIZE size = {0, 0};
  HDC hdc = GetDC(hwnd);
  if (!hdc) {
    return size;
  }
  if (!font)
    font = reinterpret_cast<HFONT>(SendMessageW(hwnd, WM_GETFONT, 0, 0));
  HGDIOBJ previous = SelectObject(hdc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
  RECT rect = {0, 0, 0, 0};
  DrawTextW(hdc, text.empty() ? L" " : text.c_str(), -1, &rect,
            DT_CALCRECT | DT_NOPREFIX | DT_EXPANDTABS);
  size.cx = text.empty() ? 0 : rect.right;
  size.cy = rect.bottom;
  if (previous) {
    SelectObject(hdc, previous);
  }
  ReleaseDC(hwnd, hdc);
  return size;
}

/// The line height of `font`, in pixels.
int FontLineHeight(HWND hwnd, HFONT font) {
  HDC hdc = GetDC(hwnd);
  if (!hdc) {
    return 0;
  }
  HGDIOBJ previous = SelectObject(hdc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
  TEXTMETRICW metrics = {};
  int height = GetTextMetricsW(hdc, &metrics) ? metrics.tmHeight + metrics.tmExternalLeading : 0;
  if (previous) {
    SelectObject(hdc, previous);
  }
  ReleaseDC(hwnd, hdc);
  return height;
}

std::wstring WindowTextWide(HWND hwnd) {
  const int length = hwnd ? GetWindowTextLengthW(hwnd) : 0;
  if (length <= 0) {
    return std::wstring();
  }
  std::wstring text(static_cast<size_t>(length) + 1, L'\0');
  const int copied = GetWindowTextW(hwnd, &text[0], length + 1);
  text.resize(copied > 0 ? static_cast<size_t>(copied) : 0);
  return text;
}

/// Enter in a single-line EDIT submits instead of beeping; a multi-line one
/// keeps its newline (ES_WANTRETURN).
void PaintMultilineCue(ViewInternal::Impl& impl, HWND hwnd) {
  auto& platform = *impl.platform;
  if (!impl.placeholder || impl.placeholder->empty()) {
    return;
  }
  RECT rect = {};
  SendMessageW(hwnd, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&rect));
  if (rect.right <= rect.left || rect.bottom <= rect.top) {
    GetClientRect(hwnd, &rect);
  }
  if (rect.right <= rect.left || rect.bottom <= rect.top) {
    return;
  }

  COLORREF background;
  if (impl.background_color.a != 0) {
    background = ToColorRef(impl.background_color);
  } else {
    background = GetSysColor(impl.editable && IsWindowEnabled(hwnd) ? COLOR_WINDOW : COLOR_3DFACE);
  }
  COLORREF cue;
  if (impl.text_color.a != 0 || impl.background_color.a != 0) {
    const COLORREF text =
        impl.text_color.a != 0
            ? ToColorRef(impl.text_color)
            : GetSysColor(IsWindowEnabled(hwnd) ? COLOR_WINDOWTEXT : COLOR_GRAYTEXT);
    auto blend = [](BYTE fg, BYTE bg) -> BYTE {
      return static_cast<BYTE>((static_cast<int>(fg) * 122 + static_cast<int>(bg) * 133 + 127) /
                               255);
    };
    cue = RGB(blend(GetRValue(text), GetRValue(background)),
              blend(GetGValue(text), GetGValue(background)),
              blend(GetBValue(text), GetBValue(background)));
  } else {
    cue = GetSysColor(COLOR_GRAYTEXT);
  }

  HDC hdc = GetDC(hwnd);
  if (!hdc) {
    return;
  }
  const bool focused = GetFocus() == hwnd;
  if (focused) {
    HideCaret(hwnd);
  }
  const int saved = SaveDC(hdc);
  IntersectClipRect(hdc, rect.left, rect.top, rect.right, rect.bottom);
  FillRect(hdc, &rect, platform.BrushFor(background));
  HFONT font = reinterpret_cast<HFONT>(SendMessageW(hwnd, WM_GETFONT, 0, 0));
  if (!font) {
    font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
  }
  SelectObject(hdc, font);
  SetBkMode(hdc, TRANSPARENT);
  SetTextColor(hdc, impl.editor ? ToColorRef(impl.editor->placeholder_color) : cue);
  UINT format = DT_TOP | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX;
  if (impl.editor && !impl.editor->placeholder_wrapped)
    format = DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX;
  switch (impl.text_alignment) {
    case TextAlignment::Center:
      format |= DT_CENTER;
      break;
    case TextAlignment::End:
      format |= DT_RIGHT;
      break;
    case TextAlignment::Start:
    default:
      format |= DT_LEFT;
      break;
  }
  const std::wstring wide = StringToWString(*impl.placeholder);
  DrawTextW(hdc, wide.c_str(), static_cast<int>(wide.size()), &rect, format);
  RestoreDC(hdc, saved);
  if (focused) {
    ShowCaret(hwnd);
  }
  ReleaseDC(hwnd, hdc);
}

bool ShouldSyncEditCueAfterMessage(UINT msg, WPARAM wparam) {
  switch (msg) {
    case WM_SETTEXT:
    case WM_CHAR:
    case WM_UNICHAR:
    case WM_DEADCHAR:
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_PASTE:
    case WM_CUT:
    case WM_CLEAR:
    case WM_UNDO:
    case EM_UNDO:
    case EM_REPLACESEL:
    case EM_SETSEL:
    case EM_SETREADONLY:
    case WM_IME_CHAR:
    case WM_IME_COMPOSITION:
    case WM_IME_ENDCOMPOSITION:
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_ENABLE:
    case WM_SETFONT:
    case WM_STYLECHANGED:
    case WM_SIZE:
      return true;
    case WM_MOUSEMOVE:
      return (wparam & MK_LBUTTON) != 0;
    default:
      return false;
  }
}

LRESULT CALLBACK EditSubclassProc(HWND hwnd,
                                  UINT msg,
                                  WPARAM wparam,
                                  LPARAM lparam,
                                  UINT_PTR /*subclass_id*/,
                                  DWORD_PTR ref_data) {
  auto* impl = reinterpret_cast<ViewInternal::Impl*>(ref_data);
  if (impl && impl->editor) {
    auto editor = impl->editor;
    if (msg == WM_PASTE && editor->InterceptPaste()) return 0;
    if (!editor->editable && !editor->selectable &&
        (msg == WM_LBUTTONDOWN || msg == WM_SETFOCUS || msg == WM_COPY)) return 0;
    if (msg == WM_KEYDOWN) {
      editor->suppress_return = false;
      if (wparam == VK_RETURN && !(GetKeyState(VK_MENU) & 0x8000) &&
          editor->Submit(GetKeyState(VK_CONTROL) & 0x8000, GetKeyState(VK_SHIFT) & 0x8000)) {
        editor->suppress_return = true;
        return 0;
      }
      if (wparam == VK_TAB && !editor->IsComposing()) {
        HWND next = GetNextDlgTabItem(GetAncestor(hwnd, GA_ROOT), hwnd, GetKeyState(VK_SHIFT) & 0x8000);
        if (next && next != hwnd) SetFocus(next);
        return 0;
      }
    }
    if (msg == WM_CHAR && (wparam == L'\t' ||
        (editor->suppress_return && (wparam == L'\r' || wparam == L'\n')))) return 0;
  }
  auto has_empty_cue = [](ViewInternal::Impl* target, HWND control) {
    return target && target->platform && target->platform->hwnd == control && !target->multiline &&
           target->placeholder && !target->placeholder->empty() &&
           GetWindowTextLengthW(control) == 0;
  };
  auto has_multiline_cue = [](ViewInternal::Impl* target, HWND control) {
    return target && target->platform && target->platform->hwnd == control && target->multiline &&
           !target->platform->ime_composing && target->placeholder &&
           !target->placeholder->empty() && GetWindowTextLengthW(control) == 0;
  };
  switch (msg) {
    case WM_IME_STARTCOMPOSITION:
      if (impl && impl->platform && impl->platform->hwnd == hwnd) {
        impl->platform->ime_composing = true;
        if (impl->platform->multiline_cue_drawn) {
          impl->platform->multiline_cue_drawn = false;
          InvalidateRect(hwnd, nullptr, TRUE);
        }
      }
      break;
    case WM_IME_ENDCOMPOSITION:
    case WM_KILLFOCUS:
      if (impl && impl->platform && impl->platform->hwnd == hwnd && impl->platform->ime_composing) {
        impl->platform->ime_composing = false;
        InvalidateRect(hwnd, nullptr, TRUE);
      }
      break;
    case WM_LBUTTONDBLCLK:
      // Win32's EDIT enters word-selection drag on double-click and erases its
      // cue banner directly on GetDC(hwnd) without scheduling WM_PAINT.
      if (has_empty_cue(impl, hwnd) || has_multiline_cue(impl, hwnd)) {
        if (IsWindowEnabled(hwnd) && GetFocus() != hwnd) {
          SetFocus(hwnd);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
      }
      break;
    case WM_PAINT: {
      const LRESULT painted = DefSubclassProc(hwnd, msg, wparam, lparam);
      DWORD_PTR current_ref = 0;
      if (IsWindow(hwnd) &&
          GetWindowSubclass(hwnd, EditSubclassProc, kEditSubclassId, &current_ref)) {
        auto* target = reinterpret_cast<ViewInternal::Impl*>(current_ref);
        if (has_multiline_cue(target, hwnd)) {
          target->platform->multiline_cue_drawn = true;
          PaintMultilineCue(*target, hwnd);
        } else if (target && target->platform && target->platform->hwnd == hwnd) {
          target->platform->multiline_cue_drawn = false;
        }
      }
      return painted;
    }
    case WM_KEYDOWN:
      if (wparam == VK_RETURN && impl && impl->platform && !impl->multiline) {
        if (impl->platform->listening) {
          impl->Emit(TextFieldSubmittedEvent(impl->id));
        }
        // `impl` may be gone: a listener can destroy the view.
        return 0;
      }
      break;
    case WM_CHAR:
      if (wparam == L'\r' && impl && impl->platform && !impl->multiline) {
        return 0;
      }
      break;
    case WM_NCDESTROY:
      RemoveWindowSubclass(hwnd, EditSubclassProc, kEditSubclassId);
      if (impl && impl->platform && impl->platform->hwnd == hwnd) {
        impl->platform->subclassed = false;
        impl->platform->ime_composing = false;
        impl->platform->multiline_cue_drawn = false;
      }
      return DefSubclassProc(hwnd, msg, wparam, lparam);
    default:
      break;
  }
  const LRESULT result = DefSubclassProc(hwnd, msg, wparam, lparam);
  if (ShouldSyncEditCueAfterMessage(msg, wparam) && IsWindow(hwnd)) {
    DWORD_PTR current_ref = 0;
    if (GetWindowSubclass(hwnd, EditSubclassProc, kEditSubclassId, &current_ref)) {
      auto* target = reinterpret_cast<ViewInternal::Impl*>(current_ref);
      if (target && target->platform && target->platform->hwnd == hwnd) {
        const bool want_multiline_cue = has_multiline_cue(target, hwnd);
        if (want_multiline_cue != target->platform->multiline_cue_drawn ||
            (msg == WM_SIZE && want_multiline_cue)) {
          target->platform->multiline_cue_drawn = false;
          InvalidateRect(hwnd, nullptr, TRUE);
        } else if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP ||
                   (msg == WM_MOUSEMOVE && (wparam & MK_LBUTTON) != 0) || msg == WM_KEYDOWN ||
                   msg == EM_SETSEL || msg == WM_SETFOCUS || msg == WM_KILLFOCUS) {
          if (has_empty_cue(target, hwnd) || want_multiline_cue) {
            InvalidateRect(hwnd, nullptr, FALSE);
          }
        }
      }
    }
  }
  return result;
}

}  // namespace

// ---------------------------------------------------------------------------
// Shared helpers (view_internal_windows.h)
// ---------------------------------------------------------------------------

uintptr_t EncodeArgbColor(Color color) {
  return (static_cast<uintptr_t>(color.a) << 24) | (static_cast<uintptr_t>(color.r) << 16) |
         (static_cast<uintptr_t>(color.g) << 8) | color.b;
}

bool EnsureGdiPlusStarted() {
  static bool started = []() -> bool {
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartupInput input;
    return Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok;
  }();
  return started;
}

namespace {

struct GdiFontKey {
  LONG height = 0;
  LONG weight = 0;
  BYTE italic = 0;
  BYTE underline = 0;
  BYTE strike_out = 0;
  std::wstring face;

  bool operator==(const GdiFontKey& o) const {
    return height == o.height && weight == o.weight && italic == o.italic &&
           underline == o.underline && strike_out == o.strike_out && face == o.face;
  }
};

struct GdiFontKeyHash {
  size_t operator()(const GdiFontKey& k) const noexcept {
    size_t h = std::hash<std::wstring>{}(k.face);
    auto mix = [&h](size_t v) {
      h ^= v + static_cast<size_t>(0x9e3779b9u) + (h << 6) + (h >> 2);
    };
    mix(static_cast<size_t>(k.height));
    mix(static_cast<size_t>(k.weight));
    mix(static_cast<size_t>((k.italic ? 4 : 0) | (k.underline ? 2 : 0) | (k.strike_out ? 1 : 0)));
    return h;
  }
};

struct GdiResourceCache {
  static constexpr size_t kMaxFonts = 128;
  uint64_t font_epoch = 0;
  HDC mem_dc = nullptr;
  std::unordered_map<GdiFontKey, HFONT, GdiFontKeyHash> fonts;

  void ClearFonts() {
    for (auto& [k, f] : fonts) {
      if (f) DeleteObject(f);
    }
    fonts.clear();
  }

  ~GdiResourceCache() {
    ClearFonts();
    if (mem_dc) {
      DeleteDC(mem_dc);
      mem_dc = nullptr;
    }
  }

  HDC GetMemoryDc() {
    if (!mem_dc) mem_dc = CreateCompatibleDC(nullptr);
    return mem_dc;
  }

  HFONT GetOrCreateFont(const LOGFONTW& lf) {
    const uint64_t epoch = detail::GetFontCacheEpoch();
    if (font_epoch != epoch) {
      ClearFonts();
      font_epoch = epoch;
    }
    GdiFontKey key{lf.lfHeight, lf.lfWeight, lf.lfItalic, lf.lfUnderline, lf.lfStrikeOut,
                   std::wstring(lf.lfFaceName)};
    if (auto it = fonts.find(key); it != fonts.end()) return it->second;
    HFONT created = CreateFontIndirectW(&lf);
    if (!created) return nullptr;
    if (fonts.size() >= kMaxFonts) ClearFonts();
    fonts.emplace(std::move(key), created);
    return created;
  }
};

GdiResourceCache& ThreadGdiCache() {
  thread_local GdiResourceCache cache;
  return cache;
}

std::atomic<uint64_t> g_bg_tree_generation{1};

struct ParentBgCacheEntry {
  uint64_t generation = 0;
  std::vector<std::pair<HWND, int>> bg_children;  // (hwnd, z_index from top=0 downward)
  std::unordered_map<HWND, int> child_z;
};

struct ParentBgCache {
  static constexpr size_t kMaxParents = 256;
  uint64_t generation = 0;
  std::unordered_map<HWND, ParentBgCacheEntry> parents;
};

ParentBgCache& ThreadParentBgCache() {
  thread_local ParentBgCache cache;
  return cache;
}

const ParentBgCacheEntry& GetOrBuildParentBgCache(HWND parent, uint64_t gen) {
  auto& cache = ThreadParentBgCache();
  if (cache.generation != gen) {
    cache.parents.clear();
    cache.generation = gen;
  } else if (cache.parents.size() >= ParentBgCache::kMaxParents) {
    cache.parents.clear();
  }
  auto it = cache.parents.find(parent);
  if (it != cache.parents.end() && it->second.generation == gen) {
    return it->second;
  }
  ParentBgCacheEntry entry;
  entry.generation = gen;
  int z = 0;
  for (HWND child = GetWindow(parent, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT), ++z) {
    entry.child_z.emplace(child, z);
    if (GetPropW(child, kViewBackgroundProperty) != nullptr) {
      entry.bg_children.emplace_back(child, z);
    }
  }
  auto [inserted, _] = cache.parents.insert_or_assign(parent, std::move(entry));
  return inserted->second;
}

COLORREF ResolveEffectiveBackground(HWND hwnd, bool include_self) {
  // Fast path: opaque self background needs no GetWindowRect or tree walk.
  if (include_self && hwnd) {
    if (const auto stored = reinterpret_cast<uintptr_t>(GetPropW(hwnd, kViewBackgroundProperty))) {
      const Color c = DecodeArgbColor(stored);
      if (c.a == 255) {
        return RGB(c.r, c.g, c.b);
      }
    }
  }

  std::vector<Color> layers;
  COLORREF base = GetSysColor(COLOR_WINDOW);
  RECT target_rc = {};
  POINT target_pt = {0, 0};
  bool target_pt_resolved = false;
  bool has_target_pt = false;
  auto ensure_target_pt = [&]() -> bool {
    if (!target_pt_resolved) {
      target_pt_resolved = true;
      has_target_pt = hwnd && IsWindow(hwnd) && GetWindowRect(hwnd, &target_rc) &&
                      target_rc.right > target_rc.left && target_rc.bottom > target_rc.top;
      if (has_target_pt) {
        target_pt.x = (target_rc.left + target_rc.right) / 2;
        target_pt.y = (target_rc.top + target_rc.bottom) / 2;
      }
    }
    return has_target_pt;
  };

  auto push_layer = [&](uintptr_t stored) -> bool {
    if (!stored) {
      return false;
    }
    const Color c = DecodeArgbColor(stored);
    if (c.a == 255) {
      base = RGB(c.r, c.g, c.b);
      return true;
    }
    layers.push_back(c);
    return false;
  };

  const uint64_t bg_gen = g_bg_tree_generation.load(std::memory_order_acquire);

  for (HWND ancestor = hwnd; ancestor; ancestor = GetAncestor(ancestor, GA_PARENT)) {
    const bool is_self = (ancestor == hwnd);
    if (!is_self || include_self) {
      if (const auto stored =
              reinterpret_cast<uintptr_t>(GetPropW(ancestor, kViewBackgroundProperty))) {
        if (push_layer(stored)) {
          break;
        }
      }
    }
    // Check visible ZStack siblings behind `ancestor` whose rect covers `target_pt`
    // (e.g. a RoundedRectangle CanvasView card/pill behind a TextField or Checkbox).
    if ((GetWindowLongPtrW(ancestor, GWL_STYLE) & WS_CHILD) != 0) {
      HWND parent = GetAncestor(ancestor, GA_PARENT);
      auto* parent_impl =
          parent ? reinterpret_cast<ViewInternal::Impl*>(GetPropW(parent, kViewImplProperty))
                 : nullptr;
      const bool non_overlapping_parent =
          parent_impl &&
          (parent_impl->layout != ViewLayout::Absolute ||
           (parent_impl->platform && parent_impl->platform->kind == ViewKind::VirtualList));
      if (parent && !non_overlapping_parent) {
        const auto& parent_cache = GetOrBuildParentBgCache(parent, bg_gen);
        if (!parent_cache.bg_children.empty() && ensure_target_pt()) {
          auto check_sibling = [&](HWND sib) -> bool {
            if ((GetWindowLongPtrW(sib, GWL_STYLE) & WS_VISIBLE) == 0) return false;
            const auto stored =
                reinterpret_cast<uintptr_t>(GetPropW(sib, kViewBackgroundProperty));
            if (!stored) return false;
            RECT sib_rc = {};
            return GetWindowRect(sib, &sib_rc) && PtInRect(&sib_rc, target_pt) &&
                   push_layer(stored);
          };
          auto z_it = parent_cache.child_z.find(ancestor);
          bool hit_opaque = false;
          if (z_it != parent_cache.child_z.end()) {
            const int my_z = z_it->second;
            for (const auto& [sib, sib_z] : parent_cache.bg_children) {
              if (sib_z > my_z && IsWindow(sib) && check_sibling(sib)) {
                hit_opaque = true;
                break;
              }
            }
          } else {
            for (HWND sib = GetWindow(ancestor, GW_HWNDNEXT); sib;
                 sib = GetWindow(sib, GW_HWNDNEXT)) {
              if (check_sibling(sib)) {
                hit_opaque = true;
                break;
              }
            }
          }
          if (hit_opaque) break;
        }
      }
    }
    if (IsContainerClass(ancestor)) {
      continue;
    }
    // A top-level window, of the library's class or not: the walk ends here.
    if (const auto stored =
            reinterpret_cast<uintptr_t>(GetPropW(ancestor, kWindowBackgroundProperty))) {
      base = StoredWindowColor(stored);
      break;
    }
    if ((GetWindowLongPtrW(ancestor, GWL_STYLE) & WS_CHILD) == 0) {
      break;
    }
  }
  COLORREF result = base;
  for (auto it = layers.rbegin(); it != layers.rend(); ++it) {
    result = BlendColorOver(*it, result);
  }
  return result;
}

}  // namespace

namespace detail {

void NotifyWin32BackgroundTreeChanged() {
  g_bg_tree_generation.fetch_add(1, std::memory_order_acq_rel);
}

}  // namespace detail

COLORREF EffectiveBackgroundColor(HWND hwnd) {
  return ResolveEffectiveBackground(hwnd, /*include_self=*/true);
}

COLORREF EffectiveBackgroundBehind(HWND hwnd) {
  return ResolveEffectiveBackground(hwnd, /*include_self=*/false);
}

void InvalidateOpaqueAncestor(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  HWND target = FindOpaqueAncestor(hwnd);
  if (!target || !IsWindow(target)) {
    InvalidateRect(hwnd, nullptr, TRUE);
    return;
  }
  RECT rc = {};
  if (!GetWindowRect(hwnd, &rc)) {
    InvalidateRect(target, nullptr, TRUE);
    return;
  }
  MapWindowPoints(nullptr, target, reinterpret_cast<POINT*>(&rc), 2);
  RedrawWindow(target, &rc, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

HWND CreateLayeredImageViewHwnd() {
  EnsureImageClass();
  HWND host = WindowMessageDispatcher::GetInstance().GetHostWindow();
  if (!host) {
    return nullptr;
  }
  HWND hwnd = CreateWindowExW(WS_EX_LAYERED, kViewImageClass, L"",
                              WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 0, 0, host, nullptr,
                              GetModuleHandleW(nullptr), nullptr);
  if (!hwnd) {
    hwnd = CreateWindowExW(0, kViewImageClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0,
                           0, 0, host, nullptr, GetModuleHandleW(nullptr), nullptr);
  }
  return hwnd;
}

std::string WindowTextUtf8(HWND hwnd) {
  std::wstring text = WindowTextWide(hwnd);
  std::wstring unix_text;
  unix_text.reserve(text.size());
  for (wchar_t c : text) {
    if (c != L'\r') {
      unix_text.push_back(c);
    }
  }
  return WStringToString(unix_text);
}

void SetWindowTextUtf8(HWND hwnd, const std::string& text) {
  if (!hwnd) {
    return;
  }
  std::wstring wide = StringToWString(text);
  std::wstring windows_text;
  windows_text.reserve(wide.size() + 8);
  for (size_t i = 0; i < wide.size(); ++i) {
    if (wide[i] == L'\n' && (i == 0 || wide[i - 1] != L'\r')) {
      windows_text.push_back(L'\r');
    }
    windows_text.push_back(wide[i]);
  }
  SetWindowTextW(hwnd, windows_text.c_str());
}

void EnsureCommonControls() {
  static bool initialized = false;
  if (initialized) {
    return;
  }
  INITCOMMONCONTROLSEX init = {};
  init.dwSize = sizeof(init);
  init.dwICC = ICC_STANDARD_CLASSES | ICC_BAR_CLASSES;  // buttons, edits, statics, tooltips
  InitCommonControlsEx(&init);
  initialized = true;
}

// ---------------------------------------------------------------------------
// Platform state
// ---------------------------------------------------------------------------

View::Impl::Platform::Platform(Impl* impl, HWND hwnd)
    : impl(impl), hwnd(hwnd), kind(DetectKind(hwnd)) {
  if (hwnd && IsWindow(hwnd)) {
    SetPropW(hwnd, kViewImplProperty, impl);
  }
  if (impl->owned) {
    if (IsFontControl(kind)) {
      ApplyFont();
    }
    if (kind == ViewKind::TextField) {
      Subclass();
    }
    UpdateInputSubclass();
  }
}

View::Impl::Platform::~Platform() {
  RemoveWindowActivateHook();
  UnhookParent();
  Unsubclass();
  RemoveLabelPaintSubclass();
  RemoveInputSubclass();
  if (resize_handler_id) {
    WindowMessageDispatcher::GetInstance().UnregisterHandler(resize_handler_id);
    resize_handler_id = 0;
  }
  if (frame_window_handler_id) {
    WindowMessageDispatcher::GetInstance().UnregisterHandler(frame_window_handler_id);
    frame_window_handler_id = 0;
  }
  if (frame_dwm_cancel) {
    frame_dwm_cancel->store(true, std::memory_order_release);
    frame_dwm_cancel.reset();
  }
  DestroyTooltip();
  if (hwnd && IsWindow(hwnd)) {
    RemovePropW(hwnd, kViewImplProperty);
    if (has_acc_name) {
      ApplyHwndAccessibleName(hwnd, has_acc_name, std::nullopt);
    }
    if (font) {
      SendMessageW(hwnd, WM_SETFONT, 0, FALSE);
    }
    if (bitmap) {
      SendMessageW(hwnd, STM_SETIMAGE, IMAGE_BITMAP, 0);
    }
  }
  if (font) {
    DeleteObject(font);
    font = nullptr;
  }
  if (bitmap) {
    DeleteObject(bitmap);
    bitmap = nullptr;
  }
  if (color_brush) {
    DeleteObject(color_brush);
    color_brush = nullptr;
  }
  hwnd = nullptr;
  impl = nullptr;
}

void View::Impl::Platform::HookParent() {
  if (!hwnd || kind == ViewKind::Container || kind == ViewKind::Canvas ||
      kind == ViewKind::ImageView || kind == ViewKind::VirtualList) {
    return;  // containers/canvas/image/virtual-list paint themselves and send no WM_CTLCOLOR*
  }
  HWND parent = GetAncestor(hwnd, GA_PARENT);
  auto& dispatcher = WindowMessageDispatcher::GetInstance();
  if (!parent || parent == dispatcher.GetHostWindow()) {
    UnhookParent();
    return;
  }
  if (hooked_parent != parent) {
    UnhookParent();
  }
  hooked_parent = parent;
  Impl* self = impl;
  if (!color_handler_id) {
    color_handler_id = dispatcher.RegisterHandler(
        parent, {WM_CTLCOLORSTATIC, WM_CTLCOLOREDIT},
        [self](HWND, UINT msg, WPARAM wparam, LPARAM lparam) -> std::optional<LRESULT> {
          if ((msg != WM_CTLCOLORSTATIC && msg != WM_CTLCOLOREDIT) || !self->platform ||
              reinterpret_cast<HWND>(lparam) != self->platform->hwnd) {
            return std::nullopt;
          }
          // Borrowing an existing control must preserve the host's appearance
          // unless the caller explicitly requested a View background colour.
          if (!self->owned && self->background_color.a == 0 && self->text_color.a == 0)
            return std::nullopt;
          return reinterpret_cast<LRESULT>(
              self->platform->OnControlColor(reinterpret_cast<HDC>(wparam)));
        });
  }
  auto on_command = [self](HWND, UINT msg, WPARAM wparam, LPARAM lparam) -> std::optional<LRESULT> {
    if (msg != WM_COMMAND || !self->platform ||
        reinterpret_cast<HWND>(lparam) != self->platform->hwnd) {
      return std::nullopt;
    }
    const ViewKind kind = self->platform->kind;
    self->platform->OnCommand(HIWORD(wparam));
    // `self` may be gone: a listener can destroy the view.
    // Leave WM_COMMAND unconsumed for ext controls so Win32ExtControlSubclass
    // still receives BN_CLICKED / CBN_SELCHANGE regardless of registration order.
    if (kind == ViewKind::Checkbox || kind == ViewKind::Toggle || kind == ViewKind::Picker) {
      return std::nullopt;
    }
    return std::optional<LRESULT>(0);
  };
  if (listening && !command_handler_id) {
    command_handler_id = dispatcher.RegisterHandler(parent, {WM_COMMAND}, on_command);
  }
  if (listening && kind == ViewKind::TextField && !host_command_handler_id) {
    host_command_handler_id =
        dispatcher.RegisterHandler(dispatcher.GetHostWindow(), {WM_COMMAND}, on_command);
  }
}

void View::Impl::Platform::UnhookParent() {
  auto& dispatcher = WindowMessageDispatcher::GetInstance();
  if (color_handler_id) {
    dispatcher.UnregisterHandler(color_handler_id);
    color_handler_id = 0;
  }
  if (command_handler_id) {
    dispatcher.UnregisterHandler(command_handler_id);
    command_handler_id = 0;
  }
  if (host_command_handler_id) {
    dispatcher.UnregisterHandler(host_command_handler_id);
    host_command_handler_id = 0;
  }
  hooked_parent = nullptr;
}

void View::Impl::Platform::Subclass() {
  if (!hwnd || kind != ViewKind::TextField || subclassed) {
    return;
  }
  subclassed = SetWindowSubclass(hwnd, EditSubclassProc, kEditSubclassId,
                                 reinterpret_cast<DWORD_PTR>(impl)) != FALSE;
}

void View::Impl::Platform::Unsubclass() {
  if (!subclassed) {
    return;
  }
  if (hwnd && IsWindow(hwnd)) {
    RemoveWindowSubclass(hwnd, EditSubclassProc, kEditSubclassId);
  }
  subclassed = false;
}

namespace {

int CurrentWin32Modifiers() {
  uint32_t mods = 0;
  if (GetKeyState(VK_SHIFT) & 0x8000) mods |= static_cast<uint32_t>(ModifierKey::Shift);
  if (GetKeyState(VK_CONTROL) & 0x8000) mods |= static_cast<uint32_t>(ModifierKey::Ctrl);
  if (GetKeyState(VK_MENU) & 0x8000) mods |= static_cast<uint32_t>(ModifierKey::Alt);
  if ((GetKeyState(VK_LWIN) & 0x8000) || (GetKeyState(VK_RWIN) & 0x8000)) {
    mods |= static_cast<uint32_t>(ModifierKey::Meta);
  }
  if (GetKeyState(VK_CAPITAL) & 0x0001) mods |= static_cast<uint32_t>(ModifierKey::CapsLock);
  return static_cast<int>(mods);
}

ViewInternal::Impl* FindListeningRoot(HWND hwnd, ViewInternal::Impl* self) {
  if (self && self->platform && self->platform->listening) {
    return self;
  }
  for (HWND cur = GetAncestor(hwnd, GA_PARENT); cur; cur = GetAncestor(cur, GA_PARENT)) {
    auto* candidate = reinterpret_cast<ViewInternal::Impl*>(GetPropW(cur, kViewImplProperty));
    if (candidate && candidate->platform && candidate->platform->listening) {
      return candidate;
    }
  }
  if (self) {
    View* root_view = self->Root();
    if (root_view) {
      auto& root_impl = ViewInternal::Of(*root_view);
      if (root_impl.platform && root_impl.platform->listening) {
        return &root_impl;
      }
    }
  }
  return nullptr;
}

void Win32ToRootCoords(ViewInternal::Impl* target_root,
                       HWND hwnd,
                       LPARAM lparam,
                       bool is_screen_coords,
                       double* root_x,
                       double* root_y) {
  POINT pt{static_cast<int>(static_cast<short>(LOWORD(lparam))),
           static_cast<int>(static_cast<short>(HIWORD(lparam)))};
  if (!is_screen_coords) {
    ::ClientToScreen(hwnd, &pt);
  }
  HWND root_hwnd = (target_root && target_root->platform) ? target_root->platform->hwnd : nullptr;
  if (!root_hwnd || !IsWindow(root_hwnd)) {
    View* root_view = target_root ? target_root->Root() : nullptr;
    root_hwnd = (root_view && ViewInternal::Of(*root_view).platform)
                    ? ViewInternal::Of(*root_view).platform->hwnd
                    : nullptr;
  }
  if (root_hwnd && IsWindow(root_hwnd)) {
    ::ScreenToClient(root_hwnd, &pt);
  } else {
    ::ScreenToClient(hwnd, &pt);
  }
  const double scale = ScaleFor(root_hwnd && IsWindow(root_hwnd) ? root_hwnd : hwnd);
  *root_x = pt.x / scale;
  *root_y = pt.y / scale;
}

std::string Win32KeyToUtf8(WPARAM wparam, LPARAM lparam) {
  BYTE keyboard_state[256] = {};
  if (!GetKeyboardState(keyboard_state)) {
    return "";
  }
  const UINT scan_code = static_cast<UINT>((lparam >> 16) & 0xFF);
  wchar_t chars[8] = {};
  const int count = ToUnicode(static_cast<UINT>(wparam), scan_code, keyboard_state, chars, 8, 0);
  if (count <= 0) {
    return "";
  }
  return WStringToString(std::wstring(chars, static_cast<size_t>(count)));
}

int NextWin32ClickCount(ViewInternal::Impl::Platform& platform,
                        double rx,
                        double ry,
                        bool secondary) {
  const ULONGLONG now = GetTickCount64();
  const ULONGLONG max_interval = static_cast<ULONGLONG>(GetDoubleClickTime());
  const bool within_time =
      platform.last_click_time != 0 && (now - platform.last_click_time) <= max_interval;
  const bool within_dist =
      std::fabs(rx - platform.last_click_x) <= 4.0 && std::fabs(ry - platform.last_click_y) <= 4.0;
  if (within_time && within_dist && platform.last_click_secondary == secondary) {
    platform.last_click_count = (std::max)(1, platform.last_click_count) + 1;
  } else {
    platform.last_click_count = 1;
  }
  platform.last_click_time = now;
  platform.last_click_x = rx;
  platform.last_click_y = ry;
  platform.last_click_secondary = secondary;
  return platform.last_click_count;
}

LRESULT CALLBACK InputSubclassProc(HWND hwnd,
                                   UINT msg,
                                   WPARAM wparam,
                                   LPARAM lparam,
                                   UINT_PTR,
                                   DWORD_PTR ref_data) {
  auto* impl = reinterpret_cast<ViewInternal::Impl*>(ref_data);
  if (!impl || !impl->platform) {
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }
  if (msg == WM_NCHITTEST && !impl->hit_test_visible) {
    return HTTRANSPARENT;
  }
  if (msg == WM_SETCURSOR && LOWORD(lparam) == HTCLIENT) {
    const ViewCursor effective = impl->EffectiveCursor();
    if (effective != ViewCursor::Inherit) {
      LPCTSTR idc = IDC_ARROW;
      switch (effective) {
        case ViewCursor::Default:
          idc = IDC_ARROW;
          break;
        case ViewCursor::Pointer:
        case ViewCursor::Grab:
        case ViewCursor::Grabbing:
          idc = IDC_HAND;
          break;
        case ViewCursor::Text:
          idc = IDC_IBEAM;
          break;
        case ViewCursor::Crosshair:
          idc = IDC_CROSS;
          break;
        case ViewCursor::ResizeHorizontal:
          idc = IDC_SIZEWE;
          break;
        case ViewCursor::ResizeVertical:
          idc = IDC_SIZENS;
          break;
        case ViewCursor::NotAllowed:
          idc = IDC_NO;
          break;
        case ViewCursor::Inherit:
        default:
          break;
      }
      if (HCURSOR hcursor = LoadCursor(nullptr, idc)) {
        ::SetCursor(hcursor);
        return TRUE;
      }
    }
  }

  // Route mouse wheel to the scrollable ancestor under the cursor even when
  // focus sits on the top-level window or a non-scrollable child control.
  if (msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL) {
    const POINT screen_pt{static_cast<int>(static_cast<short>(LOWORD(lparam))),
                          static_cast<int>(static_cast<short>(HIWORD(lparam)))};
    HWND under = WindowFromPoint(screen_pt);
    HWND my_top = GetAncestor(hwnd, GA_ROOT);
    if (under && my_top && GetAncestor(under, GA_ROOT) == my_top) {
      for (HWND cur = under; cur && cur != my_top; cur = GetAncestor(cur, GA_PARENT)) {
        if (GetPropW(cur, kViewWheelScrollableProperty) != nullptr) {
          if (cur == hwnd) {
            break;  // let this scrollable HWND's own subclass handle it
          }
          return SendMessageW(cur, msg, wparam, lparam);
        }
      }
    }
  }

  const bool state_sync_message =
      msg == BM_SETSTATE || msg == BM_SETCHECK || msg == CB_SETCURSEL ||
      msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_CAPTURECHANGED ||
      msg == WM_ENABLE || msg == WM_SHOWWINDOW || msg == WM_SETFOCUS || msg == WM_KILLFOCUS;

  // Most subclass messages are unrelated to input (e.g. WM_SETTEXT,
  // WM_PAINT and WM_WINDOWPOSCHANGED). Do not walk the HWND ancestry,
  // retain owners or query keyboard state for those messages.
  const bool input_message = (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) ||
                             (msg >= WM_KEYFIRST && msg <= WM_KEYLAST) ||
                             msg == WM_MOUSELEAVE || msg == WM_CAPTURECHANGED;
  if (!input_message && !state_sync_message) {
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }
  if (!input_message && state_sync_message) {
    if ((msg == WM_ENABLE || msg == WM_SHOWWINDOW) && wparam == FALSE) {
      impl->platform->pointer_inside = false;
      impl->platform->pointer_captured = false;
    } else if (msg == BM_SETSTATE && wparam != FALSE) {
      impl->platform->suppress_stale_transient = false;
    }
    const LRESULT res = DefSubclassProc(hwnd, msg, wparam, lparam);
    DWORD_PTR current_ref = 0;
    if (IsWindow(hwnd) &&
        GetWindowSubclass(hwnd, InputSubclassProc, kInputSubclassId, &current_ref)) {
      if (auto* target_impl = reinterpret_cast<ViewInternal::Impl*>(current_ref)) {
        target_impl->NotifyInteractionStateChanged();
      }
    }
    return res;
  }

  if (msg == WM_CHAR || msg == WM_SYSCHAR) {
    if (impl->platform->suppress_next_char) {
      impl->platform->suppress_next_char = false;
      return 0;
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }

  if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYUP) {
    const bool is_down = (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN);
    impl->platform->suppress_next_char = false;
    const int mods = CurrentWin32Modifiers();
    const std::string chars = Win32KeyToUtf8(wparam, lparam);
    // Capture phase: deliver to listening root view before focused child view.
    View* root_view = impl->Root();
    if (root_view && root_view != impl->owner) {
      auto& root_impl = ViewInternal::Of(*root_view);
      if (root_impl.platform && root_impl.platform->listening) {
        if (root_impl.EmitKeyEvent(static_cast<int>(wparam), is_down, mods, chars, true)) {
          if (is_down) {
            impl->platform->suppress_next_char = true;
          }
          return 0;
        }
      }
    }
    if (impl->platform->listening) {
      if (impl->EmitKeyEvent(static_cast<int>(wparam), is_down, mods, chars, true)) {
        if (is_down) {
          impl->platform->suppress_next_char = true;
        }
        return 0;
      }
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }

  const bool forward_pointer =
      impl->platform->listening || !IsInteractiveNativeControl(impl->platform->kind);
  ViewInternal::Impl* target = forward_pointer ? FindListeningRoot(hwnd, impl) : nullptr;
  if (target) {
    auto keep_self = impl->owner ? impl->owner->weak_from_this().lock() : nullptr;
    auto keep_target = target->owner ? target->owner->weak_from_this().lock() : nullptr;
    const int mods = CurrentWin32Modifiers();
    switch (msg) {
      case WM_LBUTTONDOWN:
      case WM_LBUTTONDBLCLK: {
        if (impl->hit_test_visible) {
          impl->platform->suppress_stale_transient = false;
          double rx = 0.0, ry = 0.0;
          Win32ToRootCoords(target, hwnd, lparam, false, &rx, &ry);
          const int clicks = NextWin32ClickCount(*target->platform, rx, ry, false);
          impl->platform->pointer_captured = true;
          SetCapture(hwnd);
          target->Emit(
              ViewPointerEvent(target->id, ViewPointerEventKind::Down, rx, ry, mods, clicks));
        }
        break;
      }
      case WM_LBUTTONUP: {
        if (impl->hit_test_visible || impl->platform->pointer_captured) {
          double rx = 0.0, ry = 0.0;
          Win32ToRootCoords(target, hwnd, lparam, false, &rx, &ry);
          const bool was_captured = impl->platform->pointer_captured;
          impl->platform->pointer_captured = false;
          if (was_captured && GetCapture() == hwnd) {
            ReleaseCapture();
          }
          const int clicks = (std::max)(1, target->platform->last_click_count);
          target->Emit(
              ViewPointerEvent(target->id, ViewPointerEventKind::Up, rx, ry, mods, clicks));
        }
        break;
      }
      case WM_RBUTTONDOWN:
      case WM_RBUTTONDBLCLK: {
        if (impl->hit_test_visible) {
          double rx = 0.0, ry = 0.0;
          Win32ToRootCoords(target, hwnd, lparam, false, &rx, &ry);
          const int clicks = NextWin32ClickCount(*target->platform, rx, ry, true);
          target->Emit(ViewPointerEvent(target->id, ViewPointerEventKind::SecondaryDown, rx, ry,
                                        mods, clicks));
        }
        break;
      }
      case WM_MOUSEMOVE: {
        if (impl->hit_test_visible || impl->platform->pointer_captured) {
          double rx = 0.0, ry = 0.0;
          Win32ToRootCoords(target, hwnd, lparam, false, &rx, &ry);
          RECT rc = {};
          GetClientRect(hwnd, &rc);
          const POINT client_pt{static_cast<int>(static_cast<short>(LOWORD(lparam))),
                                static_cast<int>(static_cast<short>(HIWORD(lparam)))};
          const bool in_bounds = PtInRect(&rc, client_pt) != FALSE;
          const bool active_hover =
              in_bounds && impl->hit_test_visible && IsWindowEnabled(hwnd) && IsWindowVisible(hwnd);
          if (active_hover) {
            impl->platform->suppress_stale_transient = false;
            if (!impl->platform->pointer_inside) {
              impl->platform->pointer_inside = true;
              TRACKMOUSEEVENT tme = {};
              tme.cbSize = sizeof(tme);
              tme.dwFlags = TME_LEAVE;
              tme.hwndTrack = hwnd;
              TrackMouseEvent(&tme);
              target->Emit(
                  ViewPointerEvent(target->id, ViewPointerEventKind::Enter, rx, ry, mods));
              target->Emit(ViewMouseEnteredEvent(target->id));
              impl->NotifyInteractionStateChanged();
            }
          } else if (impl->platform->pointer_inside) {
            impl->platform->pointer_inside = false;
            impl->NotifyInteractionStateChanged();
          }
          target->Emit(ViewPointerEvent(target->id, ViewPointerEventKind::Move, rx, ry, mods));
        }
        break;
      }
      case WM_MOUSELEAVE: {
        impl->platform->pointer_inside = false;
        POINT pt = {};
        GetCursorPos(&pt);
        double rx = 0.0, ry = 0.0;
        Win32ToRootCoords(target, hwnd, MAKELPARAM(pt.x, pt.y), true, &rx, &ry);
        target->Emit(ViewPointerEvent(target->id, ViewPointerEventKind::Leave, rx, ry, mods));
        target->Emit(ViewMouseExitedEvent(target->id));
        impl->NotifyInteractionStateChanged();
        break;
      }
      case WM_CAPTURECHANGED: {
        if (impl->platform->pointer_captured && reinterpret_cast<HWND>(lparam) != hwnd) {
          impl->platform->pointer_captured = false;
          POINT pt = {};
          GetCursorPos(&pt);
          double rx = 0.0, ry = 0.0;
          Win32ToRootCoords(target, hwnd, MAKELPARAM(pt.x, pt.y), true, &rx, &ry);
          target->Emit(ViewPointerEvent(target->id, ViewPointerEventKind::Cancel, rx, ry, mods));
        }
        break;
      }
      case WM_MOUSEWHEEL:
      case WM_MOUSEHWHEEL: {
        if (impl->platform->listening && impl->hit_test_visible) {
          double rx = 0.0, ry = 0.0;
          Win32ToRootCoords(target, hwnd, lparam, true, &rx, &ry);
          const double delta =
              static_cast<double>(GET_WHEEL_DELTA_WPARAM(wparam)) / static_cast<double>(WHEEL_DELTA);
          const double dx = msg == WM_MOUSEHWHEEL ? delta : 0.0;
          const double dy = msg == WM_MOUSEWHEEL ? delta : 0.0;
          target->Emit(ViewScrollEvent(target->id, rx, ry, dx, dy, mods));
        }
        break;
      }
      default:
        break;
    }
  } else {
    // Track hover and capture transitions even when no pointer listener is attached.
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
      if (impl->hit_test_visible && IsWindowEnabled(hwnd) && IsWindowVisible(hwnd)) {
        impl->platform->suppress_stale_transient = false;
      }
    } else if (msg == WM_MOUSEMOVE) {
      RECT rc = {};
      GetClientRect(hwnd, &rc);
      const POINT client_pt{static_cast<int>(static_cast<short>(LOWORD(lparam))),
                            static_cast<int>(static_cast<short>(HIWORD(lparam)))};
      const bool active_hover = PtInRect(&rc, client_pt) != FALSE && impl->hit_test_visible &&
                                IsWindowEnabled(hwnd) && IsWindowVisible(hwnd);
      if (active_hover) {
        impl->platform->suppress_stale_transient = false;
        if (!impl->platform->pointer_inside) {
          impl->platform->pointer_inside = true;
          TRACKMOUSEEVENT tme = {};
          tme.cbSize = sizeof(tme);
          tme.dwFlags = TME_LEAVE;
          tme.hwndTrack = hwnd;
          TrackMouseEvent(&tme);
          impl->NotifyInteractionStateChanged();
        }
      } else if (impl->platform->pointer_inside) {
        impl->platform->pointer_inside = false;
        impl->NotifyInteractionStateChanged();
      }
    } else if (msg == WM_MOUSELEAVE) {
      if (impl->platform->pointer_inside) {
        impl->platform->pointer_inside = false;
        impl->NotifyInteractionStateChanged();
      }
    } else if (msg == WM_CAPTURECHANGED && reinterpret_cast<HWND>(lparam) != hwnd) {
      impl->platform->pointer_captured = false;
    }
  }
  const LRESULT res = DefSubclassProc(hwnd, msg, wparam, lparam);
  if (state_sync_message && IsWindow(hwnd)) {
    DWORD_PTR current_ref = 0;
    if (GetWindowSubclass(hwnd, InputSubclassProc, kInputSubclassId, &current_ref)) {
      if (auto* target_impl = reinterpret_cast<ViewInternal::Impl*>(current_ref)) {
        target_impl->NotifyInteractionStateChanged();
      }
    }
  }
  return res;
}

}  // namespace

void View::Impl::Platform::UpdateWindowActivateHook() {
  HWND host = WindowMessageDispatcher::GetInstance().GetHostWindow();
  HWND root = (listening && hwnd && IsWindow(hwnd)) ? GetAncestor(hwnd, GA_ROOT) : nullptr;
  if (root == host || (root && !IsWindow(root))) {
    root = nullptr;
  }
  if (root == observed_root_window) {
    return;
  }
  RemoveWindowActivateHook();
  if (!root) {
    return;
  }
  observed_root_window = root;
  Impl* self = impl;
  window_activate_handler_id = WindowMessageDispatcher::GetInstance().RegisterHandler(
      root, {WM_ACTIVATE, WM_DESTROY},
      [self](HWND, UINT msg, WPARAM wp, LPARAM) -> std::optional<LRESULT> {
        if (!self || self->destroying || !self->platform) {
          return std::nullopt;
        }
        if (msg == WM_DESTROY) {
          self->platform->suppress_stale_transient = true;
          self->ResetNativeTransientInteractionState();
          self->NotifyInteractionStateChanged();
          self->platform->RemoveWindowActivateHook();
        } else if (msg == WM_ACTIVATE) {
          if (LOWORD(wp) == WA_INACTIVE) {
            self->platform->suppress_stale_transient = true;
            self->ResetNativeTransientInteractionState();
          } else {
            self->platform->suppress_stale_transient = false;
          }
          self->NotifyInteractionStateChanged();
        }
        return std::nullopt;
      });
}

void View::Impl::Platform::RemoveWindowActivateHook() {
  if (window_activate_handler_id != 0) {
    WindowMessageDispatcher::GetInstance().UnregisterHandler(window_activate_handler_id);
    window_activate_handler_id = 0;
  }
  observed_root_window = nullptr;
}

void View::Impl::Platform::UpdateInputSubclass() {
  const bool need = hwnd && IsWindow(hwnd) &&
                    (listening || impl->owned || !impl->hit_test_visible ||
                     impl->cursor != ViewCursor::Inherit);
  if (need && !input_subclassed) {
    input_subclassed = SetWindowSubclass(hwnd, InputSubclassProc, kInputSubclassId,
                                         reinterpret_cast<DWORD_PTR>(impl)) != FALSE;
  } else if (!need && input_subclassed) {
    RemoveInputSubclass();
  }
}

void View::Impl::Platform::RemoveInputSubclass() {
  pointer_inside = false;
  pointer_captured = false;
  if (!input_subclassed) {
    return;
  }
  if (hwnd && IsWindow(hwnd)) {
    RemoveWindowSubclass(hwnd, InputSubclassProc, kInputSubclassId);
  }
  input_subclassed = false;
}

namespace {

struct GdiPaintedRun {
  HFONT hfont = nullptr;
  COLORREF fg = 0;
  int extra_px = 0;
  int ascent_px = 0;
  int descent_px = 0;
  int overhang_px = 0;
};

struct GdiResolvedLineGeometry {
  int x_px = 0;
  int top_y_px = 0;
  int baseline_y_px = 0;
  int box_height_px = 0;
};

struct GdiVerticalLayoutSummary {
  std::vector<GdiResolvedLineGeometry> lines;
  int min_line_x_px = 0;
  int max_line_right_px = 0;
  int total_height_px = 0;
  int first_baseline_px = 0;
  int last_baseline_px = 0;
};

GdiVerticalLayoutSummary ResolveGdiLineGeometry(const GdiTextLayoutResult& layout,
                                                int avail_w_px,
                                                TextAlignment alignment,
                                                int fixed_lh_px,
                                                int spacing_px,
                                                bool clamp_center_x) {
  GdiVerticalLayoutSummary summary;
  summary.lines.reserve(layout.lines.size());
  if (layout.lines.empty()) {
    return summary;
  }

  const int ref_w = avail_w_px > 0 ? avail_w_px : layout.width_px;
  int cur_y = 0;
  bool has_x = false;

  for (size_t i = 0; i < layout.lines.size(); ++i) {
    const auto& line = layout.lines[i];
    GdiResolvedLineGeometry geom;
    if (alignment == TextAlignment::Center) {
      const int centered = (ref_w - line.visual_width_px) / 2;
      geom.x_px = clamp_center_x ? (std::max)(0, centered) : centered;
    } else if (alignment == TextAlignment::End) {
      geom.x_px = ref_w - line.visual_width_px;
    } else {
      geom.x_px = 0;
    }

    if (fixed_lh_px > 0) {
      const int natural_h = (std::max)(1, line.max_ascent_px + line.max_descent_px);
      const int top_pad = (fixed_lh_px - natural_h) / 2;
      geom.top_y_px = cur_y;
      geom.baseline_y_px = cur_y + top_pad + line.max_ascent_px;
      geom.box_height_px = fixed_lh_px;
      if (i + 1 < layout.lines.size()) {
        cur_y += (std::max)(1, fixed_lh_px + spacing_px);
      } else {
        cur_y += fixed_lh_px;
      }
    } else {
      geom.top_y_px = line.y_px;
      geom.baseline_y_px = line.y_px + line.max_ascent_px;
      geom.box_height_px = line.max_height_px;
    }

    if (!has_x) {
      summary.min_line_x_px = geom.x_px;
      summary.max_line_right_px = geom.x_px + line.visual_width_px;
      has_x = true;
    } else {
      summary.min_line_x_px = (std::min)(summary.min_line_x_px, geom.x_px);
      summary.max_line_right_px =
          (std::max)(summary.max_line_right_px, geom.x_px + line.visual_width_px);
    }
    summary.lines.push_back(geom);
  }

  summary.total_height_px = fixed_lh_px > 0 ? (std::max)(0, cur_y) : layout.height_px;
  summary.first_baseline_px = summary.lines.front().baseline_y_px;
  summary.last_baseline_px = summary.lines.back().baseline_y_px;
  return summary;
}

void BuildGdiLabelRuns(HWND hwnd,
                       HDC hdc,
                       const ViewInternal::Impl* impl,
                       COLORREF bg,
                       COLORREF default_fg,
                       double scale,
                       std::vector<GdiTextRunSpec>* out_specs,
                       std::vector<GdiPaintedRun>* out_painted) {
  auto* platform = impl->platform.get();
  HFONT base_font = platform->font
                        ? platform->font
                        : reinterpret_cast<HFONT>(SendMessageW(hwnd, WM_GETFONT, 0, 0));
  if (!base_font) {
    base_font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
  }
  auto populate_metrics = [&](HFONT hfont, GdiTextRunSpec& spec, GdiPaintedRun& pr) {
    if (hfont) {
      SelectObject(hdc, hfont);
    }
    TEXTMETRICW tm = {};
    if (GetTextMetricsW(hdc, &tm)) {
      spec.ascent_px = (std::max)(1, static_cast<int>(tm.tmAscent));
      spec.descent_px = (std::max)(0, static_cast<int>(tm.tmDescent));
      spec.line_height_px = (std::max)(1, static_cast<int>(tm.tmHeight + tm.tmExternalLeading));
      pr.overhang_px = (std::max)(0, static_cast<int>(tm.tmOverhang));
    } else {
      spec.ascent_px = (std::max)(1, GdiLengthToPixels(11.0, scale));
      spec.descent_px = (std::max)(1, GdiLengthToPixels(3.0, scale));
      spec.line_height_px = (std::max)(1, GdiLengthToPixels(14.0, scale));
      pr.overhang_px = 0;
    }
    pr.ascent_px = spec.ascent_px;
    pr.descent_px = spec.descent_px;
  };

  if (!impl->text_runs.empty()) {
    auto& gdi_cache = ThreadGdiCache();
    out_specs->reserve(impl->text_runs.size());
    out_painted->reserve(impl->text_runs.size());
    for (const auto& tr : impl->text_runs) {
      GdiTextRunSpec spec;
      spec.text = StringToWString(tr.text);
      const std::optional<std::string> fam =
          !tr.font_family.empty() ? std::optional<std::string>(tr.font_family) : impl->font_family;
      const double sz = tr.font_size > 0.0 ? tr.font_size : impl->font_size;
      const int wt = tr.font_weight > 0 ? tr.font_weight : impl->font_weight;
      const LOGFONTW lf =
          BuildWindowsLogFont(fam, sz, wt, tr.italic, scale, tr.underline, tr.strikethrough);
      HFONT hfont = gdi_cache.GetOrCreateFont(lf);
      if (!hfont) {
        hfont = base_font;
      }
      const double eff_tracking = tr.tracking != 0.0 ? tr.tracking : impl->tracking;
      spec.extra_px = GdiSignedDeltaToPixels(eff_tracking, scale);

      GdiPaintedRun pr;
      pr.hfont = hfont;
      pr.fg = tr.has_foreground ? BlendColorOver(tr.foreground, bg) : default_fg;
      pr.extra_px = spec.extra_px;
      populate_metrics(hfont, spec, pr);

      out_specs->push_back(std::move(spec));
      out_painted->push_back(pr);
    }
  } else {
    GdiTextRunSpec spec;
    spec.text = WindowTextWide(hwnd);
    spec.extra_px = GdiSignedDeltaToPixels(impl->tracking, scale);

    GdiPaintedRun pr;
    pr.hfont = base_font;
    pr.fg = default_fg;
    pr.extra_px = spec.extra_px;
    populate_metrics(base_font, spec, pr);

    out_specs->push_back(std::move(spec));
    out_painted->push_back(pr);
  }
}

template <typename MeasurePieceFn>
GdiTextLayoutResult LayoutGdiTextWithTruncation(const std::vector<GdiTextRunSpec>& specs,
                                                const GdiTextLayoutOptions& base_opts,
                                                TextTruncationMode truncation_mode,
                                                bool apply_truncation,
                                                MeasurePieceFn&& measure_piece) {
  auto trailing_overhang_for = [&](size_t run_idx) -> int {
    return (run_idx < specs.size() && specs[run_idx].extra_px < 0) ? -specs[run_idx].extra_px : 0;
  };

  const TextTruncationMode mode = NormalizeTextTruncationMode(truncation_mode);

  // Plain-text path with line limit: apply UAX #29 grapheme-safe wrapping and
  // Head / Middle / Tail / None truncation first, then feed the resulting lines
  // through LayoutGdiText so line spacing, negative tracking overhang, and
  // pixel metrics stay strictly same-source between paint and measurement.
  if (apply_truncation && base_opts.line_limit > 0 && specs.size() == 1) {
    const auto& spec = specs[0];
    if (spec.text.empty()) {
      return GdiTextLayoutResult{};
    }
    const int overhang_px = trailing_overhang_for(0);
    const std::string full_utf8 = WStringToString(spec.text);
    const double max_w_d =
        base_opts.max_width_px > 0 ? static_cast<double>(base_opts.max_width_px) : 0.0;
    auto measure_visual_px = [&](const std::string& candidate) -> double {
      if (candidate.empty()) return 0.0;
      const std::wstring w = StringToWString(candidate);
      if (w.empty()) return 0.0;
      return static_cast<double>(measure_piece(0, w) + overhang_px);
    };
    const TextTruncationResult trunc_res =
        TruncateMultilineUtf8(full_utf8, max_w_d, base_opts.line_limit, mode, measure_visual_px);
    if (trunc_res.truncated) {
      std::vector<GdiTextRunSpec> trunc_specs(1, spec);
      trunc_specs[0].text = StringToWString(trunc_res.text);
      GdiTextLayoutOptions no_wrap_opts = base_opts;
      no_wrap_opts.max_width_px = 0;
      no_wrap_opts.append_ellipsis = false;
      GdiTextLayoutResult layout = LayoutGdiText(trunc_specs, no_wrap_opts, measure_piece);
      if (layout.lines.empty()) {
        layout.height_px = (std::max)(1, spec.line_height_px);
      }
      layout.truncated = true;
      return layout;
    }
  }

  GdiTextLayoutOptions lay_opts = base_opts;
  lay_opts.append_ellipsis = false;
  GdiTextLayoutResult layout = LayoutGdiText(specs, lay_opts, measure_piece);

  if (!apply_truncation || base_opts.line_limit <= 0 || layout.lines.empty()) {
    return layout;
  }

  auto& last = layout.lines.back();
  const int last_overhang =
      last.spans.empty() ? 0 : trailing_overhang_for(last.spans.back().run_idx);
  const bool needs_truncate =
      layout.truncated ||
      (base_opts.max_width_px > 0 && last.total_width_px + last_overhang > base_opts.max_width_px);
  if (!needs_truncate) {
    return layout;
  }

  const size_t ell_run = last.spans.empty() ? 0 : last.spans.back().run_idx;
  if (ell_run < specs.size()) {
    if (mode == TextTruncationMode::Head || mode == TextTruncationMode::Middle) {
      std::wstring combined_last;
      for (const auto& sp : last.spans) {
        combined_last += sp.text;
      }
      const int ell_overhang = trailing_overhang_for(ell_run);
      const std::string last_utf8 = WStringToString(combined_last);
      const double max_w_d =
          base_opts.max_width_px > 0 ? static_cast<double>(base_opts.max_width_px) : 0.0;
      const auto res = TruncateSingleLineUtf8(
          last_utf8, max_w_d, mode,
          /*force_ellipsis=*/layout.truncated,
          [&](const std::string& cand) -> double {
            if (cand.empty()) return 0.0;
            const std::wstring w = StringToWString(cand);
            if (w.empty()) return 0.0;
            return static_cast<double>(measure_piece(ell_run, w) + ell_overhang);
          });
      const std::wstring wres = StringToWString(res.text);
      const int wres_w = wres.empty() ? 0 : measure_piece(ell_run, wres);
      last.spans.clear();
      if (!wres.empty()) {
        last.spans.push_back({ell_run, wres, wres_w});
      }
      last.total_width_px = wres_w;
      last.visual_width_px = wres.empty() ? 0 : (std::max)(0, wres_w + ell_overhang);
      last.max_ascent_px = (std::max)(last.max_ascent_px, specs[ell_run].ascent_px);
      last.max_descent_px = (std::max)(last.max_descent_px, specs[ell_run].descent_px);
      last.max_height_px = (std::max)(last.max_height_px, specs[ell_run].line_height_px);
    } else {
      const bool add_ellipsis = (mode != TextTruncationMode::None);
      const std::wstring ell = L"\u2026";
      const int ell_w = add_ellipsis ? measure_piece(ell_run, ell) : 0;
      const int ell_cost = add_ellipsis ? (ell_w + trailing_overhang_for(ell_run)) : 0;
      if (base_opts.max_width_px > 0) {
        const int budget = (std::max)(0, base_opts.max_width_px - ell_cost);
        while (!last.spans.empty() &&
               last.total_width_px +
                       (add_ellipsis ? 0 : trailing_overhang_for(last.spans.back().run_idx)) >
                   budget) {
          auto& sp = last.spans.back();
          const int prefix_w = last.total_width_px - sp.width_px;
          const int sp_overhang = add_ellipsis ? 0 : trailing_overhang_for(sp.run_idx);
          if (sp.text.empty() || prefix_w + sp_overhang >= budget) {
            last.total_width_px = prefix_w;
            last.spans.pop_back();
            continue;
          }
          const int span_budget = budget - prefix_w;
          const auto clusters = SegmentGraphemeClustersWide(sp.text);
          const size_t n_clusters = clusters.size() > 0 ? clusters.size() - 1 : 0;
          size_t lo = 0;
          size_t hi = n_clusters;
          int best_w = 0;
          while (lo < hi) {
            const size_t mid = lo + (hi - lo + 1) / 2;
            const int w = measure_piece(sp.run_idx, sp.text.substr(0, clusters[mid]));
            if (w + sp_overhang <= span_budget) {
              lo = mid;
              best_w = w;
            } else {
              hi = mid - 1;
            }
          }
          if (lo == 0) {
            last.total_width_px = prefix_w;
            last.spans.pop_back();
          } else {
            sp.text.resize(clusters[lo]);
            sp.width_px = best_w;
            last.total_width_px = prefix_w + best_w;
          }
          break;
        }
      }
      if (add_ellipsis) {
        while (!last.spans.empty() && !last.spans.back().text.empty() &&
               (last.spans.back().text.back() == L' ' || last.spans.back().text.back() == L'\t')) {
          auto& sp = last.spans.back();
          last.total_width_px -= sp.width_px;
          while (!sp.text.empty() && (sp.text.back() == L' ' || sp.text.back() == L'\t')) {
            sp.text.pop_back();
          }
          if (sp.text.empty()) {
            last.spans.pop_back();
          } else {
            sp.width_px = measure_piece(sp.run_idx, sp.text);
            last.total_width_px += sp.width_px;
          }
        }
        last.spans.push_back({ell_run, ell, ell_w});
        last.total_width_px += ell_w;
        last.max_ascent_px = (std::max)(last.max_ascent_px, specs[ell_run].ascent_px);
        last.max_descent_px = (std::max)(last.max_descent_px, specs[ell_run].descent_px);
        last.max_height_px = (std::max)(last.max_height_px, specs[ell_run].line_height_px);
      }
      const int final_overhang =
          last.spans.empty() ? 0 : trailing_overhang_for(last.spans.back().run_idx);
      last.visual_width_px = (std::max)(0, last.total_width_px + final_overhang);
    }
  }

  int max_visual_w = 0;
  for (const auto& ln : layout.lines) {
    if (ln.visual_width_px > max_visual_w) {
      max_visual_w = ln.visual_width_px;
    }
  }
  layout.width_px = max_visual_w;
  layout.truncated = true;
  return layout;
}

void PaintCustomLabel(HWND hwnd, HDC hdc, const RECT& rc, ViewInternal::Impl* impl) {
  const int avail_w = rc.right - rc.left;
  const int avail_h = rc.bottom - rc.top;
  if (!hdc || avail_w <= 0 || avail_h <= 0) {
    return;
  }

  const COLORREF parent_bg = EffectiveBackgroundBehind(hwnd);
  const COLORREF bg =
      impl->background_color.a != 0 ? BlendColorOver(impl->background_color, parent_bg) : parent_bg;
  if (impl->background_color.a != 0) {
    HBRUSH brush = CreateSolidBrush(bg);
    if (brush) {
      FillRect(hdc, &rc, brush);
      DeleteObject(brush);
    }
  }
  const COLORREF default_fg =
      impl->text_color.a != 0
          ? BlendColorOver(impl->text_color, bg)
          : GetSysColor(IsWindowEnabled(hwnd) ? COLOR_WINDOWTEXT : COLOR_GRAYTEXT);
  const double scale = ScaleFor(hwnd);
  const int prev_bk = SetBkMode(hdc, TRANSPARENT);
  const COLORREF prev_fg = SetTextColor(hdc, default_fg);
  const int prev_extra = GetTextCharacterExtra(hdc);
  HGDIOBJ initial_font = GetCurrentObject(hdc, OBJ_FONT);

  std::vector<GdiTextRunSpec> specs;
  std::vector<GdiPaintedRun> painted_runs;
  BuildGdiLabelRuns(hwnd, hdc, impl, bg, default_fg, scale, &specs, &painted_runs);

  auto measure_piece = [&](size_t run_idx, const std::wstring& s) -> int {
    if (s.empty()) {
      return 0;
    }
    const auto& r = painted_runs[run_idx];
    if (r.hfont) {
      SelectObject(hdc, r.hfont);
    }
    SetTextCharacterExtra(hdc, r.extra_px);
    SIZE sz = {0, 0};
    GetTextExtentPoint32W(hdc, s.c_str(), static_cast<int>(s.size()), &sz);
    return static_cast<int>(sz.cx);
  };

  GdiTextLayoutOptions layout_opts;
  layout_opts.max_width_px = avail_w;
  layout_opts.line_limit = impl->line_limit;
  layout_opts.line_spacing_px = GdiSignedDeltaToPixels(impl->line_spacing, scale);
  layout_opts.append_ellipsis = false;

  const GdiTextLayoutResult layout = LayoutGdiTextWithTruncation(
      specs, layout_opts, impl->truncation_mode, /*apply_truncation=*/impl->line_limit > 0,
      measure_piece);
  const int fixed_lh_px =
      impl->line_height > 0.0 ? (std::max)(1, GdiLengthToPixels(impl->line_height, scale)) : 0;
  const GdiVerticalLayoutSummary geom = ResolveGdiLineGeometry(
      layout, avail_w, impl->text_alignment, fixed_lh_px, layout_opts.line_spacing_px,
      /*clamp_center_x=*/true);

  int origin_y = rc.top;
  if (!layout.lines.empty()) {
    switch (impl->text_vertical_alignment) {
      case TextVerticalAlignment::Center:
        origin_y = rc.top + (avail_h - geom.total_height_px) / 2;
        break;
      case TextVerticalAlignment::Bottom:
        origin_y = rc.top + (avail_h - geom.total_height_px);
        break;
      case TextVerticalAlignment::Top:
      default:
        origin_y = rc.top;
        break;
    }
  }

  for (size_t i = 0; i < layout.lines.size(); ++i) {
    const auto& line = layout.lines[i];
    const auto& line_geom = geom.lines[i];
    int x = rc.left + line_geom.x_px;
    for (const auto& sp : line.spans) {
      if (sp.text.empty()) {
        continue;
      }
      const auto& r = painted_runs[sp.run_idx];
      if (r.hfont) {
        SelectObject(hdc, r.hfont);
      }
      SetTextColor(hdc, r.fg);
      SetTextCharacterExtra(hdc, r.extra_px);
      const int draw_y = origin_y + line_geom.baseline_y_px - r.ascent_px;
      ExtTextOutW(hdc, x, draw_y, ETO_CLIPPED, &rc, sp.text.c_str(),
                  static_cast<UINT>(sp.text.size()), nullptr);
      x += sp.width_px;
    }
  }

  if (initial_font) {
    SelectObject(hdc, initial_font);
  }
  SetTextCharacterExtra(hdc, prev_extra);
  SetTextColor(hdc, prev_fg);
  SetBkMode(hdc, prev_bk);
}

Size MeasureCustomLabelIntrinsic(HWND hwnd, const ViewInternal::Impl* impl, double scale) {
  auto& gdi_cache = ThreadGdiCache();
  HDC hdc = gdi_cache.GetMemoryDc();
  if (!hdc) {
    return Size{0.0, 0.0};
  }
  const int prev_extra = GetTextCharacterExtra(hdc);
  HGDIOBJ initial_font = GetCurrentObject(hdc, OBJ_FONT);

  std::vector<GdiTextRunSpec> specs;
  std::vector<GdiPaintedRun> painted_runs;
  BuildGdiLabelRuns(hwnd, hdc, impl, 0, 0, scale, &specs, &painted_runs);

  auto measure_piece = [&](size_t run_idx, const std::wstring& s) -> int {
    if (s.empty()) {
      return 0;
    }
    const auto& r = painted_runs[run_idx];
    if (r.hfont) {
      SelectObject(hdc, r.hfont);
    }
    SetTextCharacterExtra(hdc, r.extra_px);
    SIZE sz = {0, 0};
    GetTextExtentPoint32W(hdc, s.c_str(), static_cast<int>(s.size()), &sz);
    return static_cast<int>(sz.cx);
  };

  GdiTextLayoutOptions layout_opts;
  layout_opts.max_width_px = 0;
  layout_opts.line_limit = impl->line_limit;
  layout_opts.line_spacing_px = GdiSignedDeltaToPixels(impl->line_spacing, scale);
  layout_opts.append_ellipsis = false;

  const GdiTextLayoutResult layout = LayoutGdiTextWithTruncation(
      specs, layout_opts, impl->truncation_mode, /*apply_truncation=*/impl->line_limit > 0,
      measure_piece);
  if (initial_font) {
    SelectObject(hdc, initial_font);
  }
  SetTextCharacterExtra(hdc, prev_extra);

  if (layout.lines.empty()) {
    const int empty_h = impl->line_height > 0.0
                            ? (std::max)(1, GdiLengthToPixels(impl->line_height, scale))
                            : (!specs.empty() ? specs.front().line_height_px : 0);
    return Size{0.0, empty_h > 0 ? GdiPixelsToLogicalCeil(empty_h, scale) + 1.0 : 0.0};
  }
  const int fixed_lh_px =
      impl->line_height > 0.0 ? (std::max)(1, GdiLengthToPixels(impl->line_height, scale)) : 0;
  const int total_h_px =
      fixed_lh_px > 0
          ? ResolveGdiLineGeometry(layout, 0, TextAlignment::Start, fixed_lh_px,
                                   layout_opts.line_spacing_px, false)
                .total_height_px
          : layout.height_px;
  return GdiPixelsToLogicalSize(layout.width_px, total_h_px, 0.0, scale);
}

LRESULT CALLBACK LabelPaintSubclassProc(HWND hwnd,
                                        UINT msg,
                                        WPARAM wparam,
                                        LPARAM lparam,
                                        UINT_PTR,
                                        DWORD_PTR ref_data) {
  auto* impl = reinterpret_cast<ViewInternal::Impl*>(ref_data);
  if (!impl || !impl->platform || impl->platform->kind != ViewKind::Label) {
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }
  const bool needs_custom = !impl->text_runs.empty() || impl->tracking != 0.0 ||
                            impl->line_height > 0.0 || impl->line_spacing != 0.0 ||
                            impl->line_limit > 0 ||
                            impl->text_vertical_alignment != TextVerticalAlignment::Top;
  if (!needs_custom) {
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }

  if (msg == WM_ERASEBKGND) {
    if (impl->background_color.a == 0) {
      return 1;
    }
    RECT rc = {};
    GetClientRect(hwnd, &rc);
    const COLORREF bg =
        BlendColorOver(impl->background_color, EffectiveBackgroundBehind(hwnd));
    HBRUSH brush = CreateSolidBrush(bg);
    if (brush) {
      FillRect(reinterpret_cast<HDC>(wparam), &rc, brush);
      DeleteObject(brush);
    }
    return 1;
  }

  if (msg == WM_PRINTCLIENT) {
    RECT rc = {};
    GetClientRect(hwnd, &rc);
    PaintCustomLabel(hwnd, reinterpret_cast<HDC>(wparam), rc, impl);
    return 0;
  }

  if (msg != WM_PAINT) {
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }

  PAINTSTRUCT ps = {};
  HDC hdc = BeginPaint(hwnd, &ps);
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  PaintCustomLabel(hwnd, hdc, rc, impl);
  EndPaint(hwnd, &ps);
  return 0;
}

}  // namespace

void View::Impl::Platform::UpdateLabelPaintSubclass() {
  const bool need = hwnd && IsWindow(hwnd) && kind == ViewKind::Label &&
                    (!impl->text_runs.empty() || impl->tracking != 0.0 ||
                     impl->line_height > 0.0 || impl->line_spacing != 0.0 ||
                     impl->line_limit > 0 ||
                     impl->text_vertical_alignment != TextVerticalAlignment::Top);
  if (need && !label_paint_subclassed) {
    label_paint_subclassed = SetWindowSubclass(hwnd, LabelPaintSubclassProc, kLabelPaintSubclassId,
                                               reinterpret_cast<DWORD_PTR>(impl)) != FALSE;
  } else if (!need && label_paint_subclassed) {
    RemoveLabelPaintSubclass();
  }
}

void View::Impl::Platform::RemoveLabelPaintSubclass() {
  if (!label_paint_subclassed) {
    return;
  }
  if (hwnd && IsWindow(hwnd)) {
    RemoveWindowSubclass(hwnd, LabelPaintSubclassProc, kLabelPaintSubclassId);
  }
  label_paint_subclassed = false;
}

void View::Impl::Platform::UpdateCornerRegion() {
  if (!hwnd || !IsWindow(hwnd) || kind != ViewKind::Container || !IsContainerClass(hwnd)) {
    return;
  }
  if (impl->corner_radius <= 0.0) {
    RemovePropW(hwnd, kViewCornerRadiusProperty);
    SetWindowRgn(hwnd, nullptr, TRUE);
    return;
  }
  const double scale = ScaleFor(hwnd);
  const int raw_radius_px = (std::max)(1, ToPixels(impl->corner_radius, scale));
  RECT client = {};
  GetClientRect(hwnd, &client);
  const int w = client.right - client.left;
  const int h = client.bottom - client.top;
  if (w <= 0 || h <= 0) {
    SetPropW(hwnd, kViewCornerRadiusProperty,
             reinterpret_cast<HANDLE>(static_cast<uintptr_t>(raw_radius_px)));
    SetWindowRgn(hwnd, nullptr, TRUE);
    return;
  }
  const int clamped_radius_px = (std::min)(raw_radius_px, (std::min)(w, h) / 2);
  SetPropW(hwnd, kViewCornerRadiusProperty,
           reinterpret_cast<HANDLE>(static_cast<uintptr_t>(clamped_radius_px)));
  if (clamped_radius_px <= 0) {
    SetWindowRgn(hwnd, nullptr, TRUE);
    return;
  }
  // Clamp diameter uniformly to min(w, h) so oversized radii form a stadium
  // capsule rather than a stretched ellipse.
  const int diameter =
      (std::min)(ToPixels(impl->corner_radius * 2.0, scale), (std::min)(w, h));
  HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, diameter, diameter);
  if (rgn) {
    SetWindowRgn(hwnd, rgn, TRUE);
  }
}

HBRUSH View::Impl::Platform::OnControlColor(HDC hdc) {
  // A transparent label leaves the background untouched. A system
  // or opaque foreground is independent of the pixels behind it.
  const bool transparent_label = kind == ViewKind::Label && impl->background_color.a == 0;
  const bool needs_background =
      !transparent_label || (impl->text_color.a != 0 && impl->text_color.a != 255);
  const COLORREF parent_bg = needs_background ? EffectiveBackgroundBehind(hwnd) : 0;
  COLORREF background = parent_bg;
  if (impl->background_color.a != 0) {
    background = BlendColorOver(impl->background_color, parent_bg);
  } else if (kind == ViewKind::TextField && impl->bordered) {
    // The theme colour: white while editable, face colour while read-only or
    // disabled, as a plain EDIT would be.
    background = GetSysColor(impl->editable && IsWindowEnabled(hwnd) ? COLOR_WINDOW : COLOR_3DFACE);
  }
  COLORREF text;
  if (impl->text_color.a != 0) {
    text = BlendColorOver(impl->text_color, background);
  } else {
    text = GetSysColor(IsWindowEnabled(hwnd) ? COLOR_WINDOWTEXT : COLOR_GRAYTEXT);
  }
  SetTextColor(hdc, text);
  if (transparent_label) {
    SetBkMode(hdc, TRANSPARENT);
    return static_cast<HBRUSH>(GetStockObject(HOLLOW_BRUSH));
  }
  // Win32 EDIT does not support HOLLOW_BRUSH (it paints solid black); borderless
  // TextFields use an opaque brush matching the composited surface behind them.
  SetBkColor(hdc, background);
  SetBkMode(hdc, OPAQUE);
  return BrushFor(background);
}

void View::Impl::Platform::OnCommand(UINT code) {
  Impl* self = impl;
  switch (kind) {
    case ViewKind::Button:
      if (code == BN_CLICKED) {
        self->Emit(ButtonClickedEvent(self->id));
      } else if (code == BN_SETFOCUS) {
        self->Emit(ViewFocusedEvent(self->id));
        self->NotifyInteractionStateChanged();
      } else if (code == BN_KILLFOCUS) {
        self->Emit(ViewBlurredEvent(self->id));
        self->NotifyInteractionStateChanged();
      }
      break;
    case ViewKind::Checkbox:
    case ViewKind::Toggle:
      if (code == BN_CLICKED) {
        self->NotifyInteractionStateChanged();
      } else if (code == BN_SETFOCUS) {
        self->Emit(ViewFocusedEvent(self->id));
        self->NotifyInteractionStateChanged();
      } else if (code == BN_KILLFOCUS) {
        self->Emit(ViewBlurredEvent(self->id));
        self->NotifyInteractionStateChanged();
      }
      break;
    case ViewKind::Picker:
      if (code == CBN_SETFOCUS) {
        self->Emit(ViewFocusedEvent(self->id));
        self->NotifyInteractionStateChanged();
      } else if (code == CBN_KILLFOCUS) {
        self->Emit(ViewBlurredEvent(self->id));
        self->NotifyInteractionStateChanged();
      } else if (code == CBN_SELCHANGE) {
        self->NotifyInteractionStateChanged();
      }
      break;
    case ViewKind::TextField:
      if (code == EN_CHANGE) {
        if (!suppress_change) {
          if (self->editor) self->editor->Changed();
          else self->Emit(TextFieldChangedEvent(self->id, WindowTextUtf8(hwnd)));
        }
      } else if (code == EN_SETFOCUS) {
        self->Emit(ViewFocusedEvent(self->id));
        self->NotifyInteractionStateChanged();
      } else if (code == EN_KILLFOCUS) {
        self->Emit(ViewBlurredEvent(self->id));
        self->NotifyInteractionStateChanged();
      }
      break;
    default:
      break;
  }
}

void View::Impl::Platform::ApplyFont() {
  if (!hwnd || !IsFontControl(kind)) {
    return;
  }
  const LOGFONTW logfont = BuildWindowsLogFont(impl->font_family, impl->font_size,
                                               impl->font_weight, false, ScaleFor(hwnd));
  HFONT created = CreateFontIndirectW(&logfont);
  if (!created) {
    return;
  }
  SendMessageW(hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(created), TRUE);
  if (font) {
    DeleteObject(font);
  }
  font = created;
  if (kind == ViewKind::Label) {
    InvalidateOpaqueAncestor(hwnd);
  }
}

void View::Impl::Platform::RefreshFontsRecursive() {
  if (impl->owned && IsFontControl(kind)) {
    ApplyFont();
  }
  if (impl->owned && kind == ViewKind::Container && impl->border_width > 0.0 &&
      impl->border_color.a > 0) {
    impl->SetNativeBorder(impl->border_color, impl->border_width);
  }
  if (impl->owned && impl->corner_radius > 0.0) {
    UpdateCornerRegion();
  }
  if (impl->owned && kind == ViewKind::ImageView) {
    RenderImage();
  }
  if (impl->owned && kind == ViewKind::Canvas && hwnd && IsWindow(hwnd)) {
    SendMessageW(hwnd, kMsgRefreshLayered, 0, 0);
  }
  if (impl->owned && kind == ViewKind::Button && hwnd && IsWindow(hwnd) &&
      GetPropW(hwnd, kViewToggleSwitchProperty) != nullptr) {
    InvalidateRect(hwnd, nullptr, FALSE);
  }
  for (const auto& subview : impl->subviews) {
    if (subview && subview->pimpl_ && subview->pimpl_->platform) {
      subview->pimpl_->platform->RefreshFontsRecursive();
    }
  }
}

void View::Impl::Platform::ReplaceHwnd(HWND replacement) {
  if (!replacement || replacement == hwnd) {
    return;
  }
  HWND old = hwnd;
  if (native_updates && old) {
    const auto pending = native_updates->moves.find(old);
    if (pending != native_updates->moves.end()) {
      auto move = pending->second;
      native_updates->moves.erase(pending);
      native_updates->moves[replacement] = move;
    }
    native_updates->damage.erase(old);
  }
  const bool had_resize_handler = resize_handler_id != 0;
  if (resize_handler_id) {
    WindowMessageDispatcher::GetInstance().UnregisterHandler(resize_handler_id);
    resize_handler_id = 0;
  }
  RemoveWindowActivateHook();
  if (frame_window_handler_id) {
    WindowMessageDispatcher::GetInstance().UnregisterHandler(frame_window_handler_id);
    frame_window_handler_id = 0;
  }
  if (frame_dwm_cancel) {
    frame_dwm_cancel->store(true, std::memory_order_release);
    frame_dwm_cancel.reset();
  }
  UnhookParent();
  Unsubclass();
  RemoveLabelPaintSubclass();
  RemoveInputSubclass();
  DestroyTooltip();
  if (old && IsWindow(old)) {
    RemovePropW(old, kViewImplProperty);
    if (has_acc_name) {
      ApplyHwndAccessibleName(old, has_acc_name, std::nullopt);
    }
    RECT rect = {};
    GetWindowRect(old, &rect);
    HWND parent = GetAncestor(old, GA_PARENT);
    if (parent) {
      MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&rect), 2);
      SetParent(replacement, parent);
    }
    // Directly below the old control, which then leaves: same z-slot.
    SetWindowPos(replacement, old, rect.left, rect.top, rect.right - rect.left,
                 rect.bottom - rect.top, SWP_NOACTIVATE);
    EnableWindow(replacement, IsWindowEnabled(old));
    ShowWindow(replacement, (GetWindowLongPtrW(old, GWL_STYLE) & WS_VISIBLE) ? SW_SHOWNA : SW_HIDE);
    const bool focused = GetFocus() == old;
    DestroyWindow(old);
    if (focused) {
      SetFocus(replacement);
    }
  }
  hwnd = replacement;
  SetPropW(hwnd, kViewImplProperty, impl);
  ime_composing = false;
  multiline_cue_drawn = false;
  impl->native = replacement;
  ApplyFont();
  if (impl->tooltip) {
    impl->SetNativeTooltip(impl->tooltip);
  }
  if (impl->accessibility_label) {
    impl->SetNativeAccessibilityLabel(impl->accessibility_label);
  }
  HookParent();
  if (impl->owned || listening) {
    Subclass();
  }
  UpdateLabelPaintSubclass();
  UpdateInputSubclass();
  UpdateWindowActivateHook();
  if (had_resize_handler) {
    impl->ObserveNativeResize(true);
  }
}

void View::Impl::Platform::RenderImage() {
  if (!hwnd || kind != ViewKind::ImageView) {
    return;
  }
  RECT rect = {};
  GetClientRect(hwnd, &rect);
  const int width = rect.right - rect.left;
  const int height = rect.bottom - rect.top;
  if (width <= 0 || height <= 0 || !EnsureGdiPlusStarted()) {
    return;
  }
  wchar_t cls[64] = {};
  const bool is_layered_image =
      GetClassNameW(hwnd, cls, 64) > 0 && _wcsicmp(cls, kViewImageClass) == 0;
  auto* source =
      impl->image ? static_cast<Gdiplus::Bitmap*>(impl->image->GetNativeObject()) : nullptr;

  auto draw_fitted = [&](Gdiplus::Graphics& graphics) {
    if (!source) return;
    const double iw = source->GetWidth();
    const double ih = source->GetHeight();
    if (iw <= 0.0 || ih <= 0.0) return;
    const double fit = (std::min)(width / iw, height / ih);
    const int dw = (std::max)(1, static_cast<int>(std::lround(iw * fit)));
    const int dh = (std::max)(1, static_cast<int>(std::lround(ih * fit)));
    graphics.DrawImage(source, Gdiplus::Rect((width - dw) / 2, (height - dh) / 2, dw, dh));
  };

  if (is_layered_image) {
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (!(ex & WS_EX_LAYERED)) {
      SetWindowLongPtrW(hwnd, GWL_EXSTYLE, (ex & ~WS_EX_TRANSPARENT) | WS_EX_LAYERED);
    }
    bool layered_ok = false;
    if ((GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) != 0) {
      Gdiplus::Bitmap canvas(width, height, PixelFormat32bppPARGB);
      Gdiplus::Graphics graphics(&canvas);
      graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
      graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
      graphics.Clear(impl->background_color.a != 0
                         ? Gdiplus::Color(impl->background_color.a, impl->background_color.r,
                                          impl->background_color.g, impl->background_color.b)
                         : Gdiplus::Color(0, 0, 0, 0));
      draw_fitted(graphics);
      HDC screen_dc = GetDC(nullptr);
      HDC mem_dc = screen_dc ? CreateCompatibleDC(screen_dc) : nullptr;
      BITMAPINFO bmi = {};
      bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
      bmi.bmiHeader.biWidth = width;
      bmi.bmiHeader.biHeight = -height;
      bmi.bmiHeader.biPlanes = 1;
      bmi.bmiHeader.biBitCount = 32;
      bmi.bmiHeader.biCompression = BI_RGB;
      void* bits = nullptr;
      HBITMAP dib = mem_dc ? CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0)
                           : nullptr;
      if (dib && bits) {
        Gdiplus::BitmapData bd{};
        Gdiplus::Rect lock_rect(0, 0, width, height);
        if (canvas.LockBits(&lock_rect, Gdiplus::ImageLockModeRead, PixelFormat32bppPARGB, &bd) ==
            Gdiplus::Ok) {
          const size_t row_bytes = static_cast<size_t>(width) * 4u;
          for (int y = 0; y < height; ++y) {
            std::memcpy(static_cast<uint8_t*>(bits) + static_cast<size_t>(y) * row_bytes,
                        static_cast<const uint8_t*>(bd.Scan0) + y * bd.Stride, row_bytes);
          }
          canvas.UnlockBits(&bd);
        }
        HGDIOBJ old_bmp = SelectObject(mem_dc, dib);
        SIZE sz{width, height};
        POINT pt_src{0, 0};
        BLENDFUNCTION bf{AC_SRC_OVER, 0,
                         static_cast<BYTE>((std::clamp)(std::lround(impl->opacity * 255.0), 0L, 255L)),
                         AC_SRC_ALPHA};
        layered_ok = UpdateLayeredWindow(hwnd, screen_dc, nullptr, &sz, mem_dc, &pt_src, 0, &bf,
                                         ULW_ALPHA) != FALSE;
        SelectObject(mem_dc, old_bmp);
      }
      if (dib) DeleteObject(dib);
      if (mem_dc) DeleteDC(mem_dc);
      if (screen_dc) ReleaseDC(nullptr, screen_dc);
    }
    if (!layered_ok) {
      // Manifest-independent fallback: paint alpha bitmap directly in WM_PAINT.
      const LONG_PTR cur_ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
      SetWindowLongPtrW(hwnd, GWL_EXSTYLE, (cur_ex & ~WS_EX_LAYERED) | WS_EX_TRANSPARENT);
      const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
      if (style & WS_CLIPSIBLINGS) SetWindowLongPtrW(hwnd, GWL_STYLE, style & ~WS_CLIPSIBLINGS);
      InvalidateOpaqueAncestor(hwnd);
    }
    return;
  }

  HBITMAP previous = bitmap;
  bitmap = nullptr;
  if (source && source->GetWidth() > 0 && source->GetHeight() > 0) {
    const COLORREF parent_bg = EffectiveBackgroundColor(GetAncestor(hwnd, GA_PARENT));
    const COLORREF background = impl->background_color.a != 0
                                    ? BlendColorOver(impl->background_color, parent_bg)
                                    : parent_bg;
    const Gdiplus::Color fill(255, GetRValue(background), GetGValue(background),
                              GetBValue(background));
    Gdiplus::Bitmap canvas(width, height, PixelFormat32bppARGB);
    Gdiplus::Graphics graphics(&canvas);
    graphics.Clear(fill);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    draw_fitted(graphics);
    HBITMAP rendered = nullptr;
    if (canvas.GetHBITMAP(fill, &rendered) == Gdiplus::Ok) bitmap = rendered;
  }
  SendMessageW(hwnd, STM_SETIMAGE, IMAGE_BITMAP, reinterpret_cast<LPARAM>(bitmap));
  if (previous) DeleteObject(previous);
  InvalidateRect(hwnd, nullptr, TRUE);
}

HBRUSH View::Impl::Platform::BrushFor(COLORREF color) {
  if (!color_brush || color_brush_color != color) {
    if (color_brush) {
      DeleteObject(color_brush);
    }
    color_brush = CreateSolidBrush(color);
    color_brush_color = color;
  }
  return color_brush ? color_brush : GetSysColorBrush(COLOR_WINDOW);
}

void View::Impl::Platform::DestroyTooltip() {
  if (tooltip_hwnd) {
    if (IsWindow(tooltip_hwnd)) {
      DestroyWindow(tooltip_hwnd);
    }
    tooltip_hwnd = nullptr;
  }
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
#ifdef NATIVEAPI_ENABLE_WINUI3
  // The same question the control constructors asked, so a control and its
  // Impl always agree on the backend.
  if (XamlView::IsActive()) {
    backend = ViewBackend::WinUI3;
    platform = std::make_unique<Platform>(this, nullptr);
    platform->xaml = std::make_unique<XamlView>(*this, native, owned);
    return;
  }
#endif
  if (!this->native && owned) {
    this->native = CreateNativeContainer();
  }
  platform = std::make_unique<Platform>(this, static_cast<HWND>(this->native));
}

View::Impl::~Impl() {
  if (platform && platform->hwnd) {
    CancelMove(platform->hwnd);
    if (native_updates)
      native_updates->damage.erase(platform->hwnd);
  }
  if (platform && platform->xaml) {
    // Take the subviews' elements out first: an element has one parent, and a
    // subview that outlives this view may be added somewhere else.
    for (const auto& subview : subviews) {
      if (subview && subview->pimpl_) {
        RemoveNativeSubview(*subview->pimpl_);
      }
    }
    platform.reset();
    native = nullptr;
    return;
  }
  // DestroyWindow takes every child with it; the subviews may outlive this
  // view through references elsewhere, so park their HWNDs first.
  if (platform && platform->hwnd) {
    for (const auto& subview : subviews) {
      if (subview && subview->pimpl_) {
        RemoveNativeSubview(*subview->pimpl_);
      }
    }
  }
  const HWND hwnd = platform ? platform->hwnd : nullptr;
  platform.reset();
  if (owned && hwnd && IsWindow(hwnd)) {
    DestroyWindow(hwnd);
  }
  native = nullptr;
}

void* View::Impl::CreateNativeContainer() {
  EnsureContainerClass();
  HWND host = WindowMessageDispatcher::GetInstance().GetHostWindow();
  if (!host) {
    return nullptr;  // a WS_CHILD needs a parent
  }
  // Transparent by default so ZStack / .background siblings underneath show
  // through; SetNativeBackgroundColor clears WS_EX_TRANSPARENT when a > 0.
  HWND hwnd = CreateWindowExW(WS_EX_TRANSPARENT, kViewContainerClass, L"",
                              WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 0, 0,
                              host, nullptr, GetModuleHandleW(nullptr), nullptr);
  if (!hwnd) {
    NATIVEAPI_LOG_ERROR("View",
                        "CreateWindowExW for native container failed, error=" << GetLastError());
  }
  return hwnd;
}

void View::Impl::BeginNativeUpdates() {
  thread_local NativeUpdateQueue queue;
  queue.batching = true;
}

bool View::Impl::RequestNativeUpdate() {
  return (backend == ViewBackend::Native || is_root) &&
         detail::ScheduleViewUpdate(owner->weak_from_this().lock());
}

namespace {

struct Win32DwmFlushTask {
  std::weak_ptr<View> root_view;
  uint64_t fence_token = 0;
  std::shared_ptr<std::atomic<bool>> cancelled;
};

VOID CALLBACK Win32DwmFlushCallback(PTP_CALLBACK_INSTANCE, PVOID context) {
  std::unique_ptr<Win32DwmFlushTask> task(static_cast<Win32DwmFlushTask*>(context));
  if (!task || !task->cancelled || task->cancelled->load(std::memory_order_acquire)) {
    return;
  }
  BOOL dwm_enabled = FALSE;
  const bool presented =
      SUCCEEDED(DwmIsCompositionEnabled(&dwm_enabled)) && dwm_enabled && SUCCEEDED(DwmFlush());
  if (task->cancelled->load(std::memory_order_acquire)) {
    return;
  }
  auto weak_root = std::move(task->root_view);
  const uint64_t token = task->fence_token;
  auto cancel = std::move(task->cancelled);
  RunOnMainThread([weak_root, token, cancel, presented]() {
    if (cancel->load(std::memory_order_acquire)) {
      return;
    }
    if (auto root = weak_root.lock()) {
      ViewInternal::Of(*root).CompleteNativeFrameFence(
          token, presented ? ViewFrameStage::Capturable : ViewFrameStage::Painted,
          presented ? ViewFrameNotificationStatus::Completed
                    : ViewFrameNotificationStatus::Unavailable);
    }
  });
}

}  // namespace

ViewFrameStage View::Impl::GetGuaranteedNativeFrameStage() const {
  NATIVEAPI_VIEW_XAML(*this, GetGuaranteedFrameStage())
  BOOL dwm_enabled = FALSE;
  const bool dwm_ok = SUCCEEDED(DwmIsCompositionEnabled(&dwm_enabled)) && dwm_enabled;
  return dwm_ok ? ViewFrameStage::Capturable : ViewFrameStage::Painted;
}

ViewFrameNotificationStatus View::Impl::QueryNativeFrameWindowState() const {
  NATIVEAPI_VIEW_XAML(*this, QueryFrameWindowState())
  HWND hwnd = platform ? platform->hwnd : nullptr;
  if (!hwnd || !IsWindow(hwnd)) {
    return ViewFrameNotificationStatus::WindowClosed;
  }
  if (IsIconic(hwnd)) {
    return ViewFrameNotificationStatus::WindowMinimized;
  }
  if (!IsWindowVisible(hwnd)) {
    return ViewFrameNotificationStatus::WindowHidden;
  }
  return ViewFrameNotificationStatus::Completed;
}

void View::Impl::CancelNativeFrameFence() {
  NATIVEAPI_VIEW_XAML(*this, CancelFrameFence())
  if (!platform) {
    return;
  }
  if (platform->frame_window_handler_id) {
    WindowMessageDispatcher::GetInstance().UnregisterHandler(platform->frame_window_handler_id);
    platform->frame_window_handler_id = 0;
  }
  if (platform->frame_dwm_cancel) {
    platform->frame_dwm_cancel->store(true, std::memory_order_release);
    platform->frame_dwm_cancel.reset();
  }
}

void View::Impl::BeginNativeFrameFence(uint64_t fence_token, ViewFrameStage requested_stage) {
  NATIVEAPI_VIEW_XAML(*this, BeginFrameFence(fence_token, requested_stage))
  CancelNativeFrameFence();
  const ViewFrameNotificationStatus initial = QueryNativeFrameWindowState();
  if (initial != ViewFrameNotificationStatus::Completed) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::None, initial);
    return;
  }
  if (requested_stage == ViewFrameStage::LayoutCommitted) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::LayoutCommitted,
                             ViewFrameNotificationStatus::Completed);
    return;
  }

  HWND hwnd = platform->hwnd;
  // Step 1: Synchronously drain pending Win32 WM_PAINT for this window and its
  // child HWNDs, then flush the GDI command batch into the redirection surface.
  RedrawWindow(hwnd, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
  GdiFlush();

  const ViewFrameNotificationStatus post_paint = QueryNativeFrameWindowState();
  if (post_paint != ViewFrameNotificationStatus::Completed) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::None, post_paint);
    return;
  }
  if (requested_stage == ViewFrameStage::Painted) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::Painted,
                             ViewFrameNotificationStatus::Completed);
    return;
  }

  // Step 2: Confirm DWM composition off the UI thread via DwmFlush() so the
  // UI thread is never blocked while waiting for the next DWM compose frame.
  BOOL dwm_enabled = FALSE;
  if (FAILED(DwmIsCompositionEnabled(&dwm_enabled)) || !dwm_enabled) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::Painted,
                             ViewFrameNotificationStatus::Unavailable);
    return;
  }

  auto weak_root = owner->weak_from_this();
  platform->frame_window_handler_id = WindowMessageDispatcher::GetInstance().RegisterHandler(
      hwnd, {WM_SHOWWINDOW, WM_SIZE, WM_DESTROY, WM_NCDESTROY},
      [weak_root](HWND target, UINT msg, WPARAM wp, LPARAM) -> std::optional<LRESULT> {
        auto root = weak_root.lock();
        if (!root) {
          return std::nullopt;
        }
        if (msg == WM_SHOWWINDOW && wp == FALSE) {
          ViewInternal::Of(*root).AbortNativeFrameFence(
              IsIconic(target) ? ViewFrameNotificationStatus::WindowMinimized
                               : ViewFrameNotificationStatus::WindowHidden);
        } else if (msg == WM_SIZE && (wp == SIZE_MINIMIZED || IsIconic(target))) {
          ViewInternal::Of(*root).AbortNativeFrameFence(
              ViewFrameNotificationStatus::WindowMinimized);
        } else if (msg == WM_DESTROY || msg == WM_NCDESTROY) {
          ViewInternal::Of(*root).AbortNativeFrameFence(
              ViewFrameNotificationStatus::WindowClosed);
        }
        return std::nullopt;
      });

  auto cancel_flag = std::make_shared<std::atomic<bool>>(false);
  platform->frame_dwm_cancel = cancel_flag;
  auto* task = new Win32DwmFlushTask{weak_root, fence_token, cancel_flag};
  if (!TrySubmitThreadpoolCallback(&Win32DwmFlushCallback, task, nullptr)) {
    delete task;
    CancelNativeFrameFence();
    CompleteNativeFrameFence(fence_token, ViewFrameStage::Painted,
                             ViewFrameNotificationStatus::Unavailable);
    return;
  }
}

namespace {

IDWriteFactory* GetDirectWriteFactory() {
  return windows_font::GetDirectWriteFactory();
}

const std::wstring& UserDefaultLocaleNameCached() {
  static const std::wstring* locale = []() -> const std::wstring* {
    wchar_t buf[LOCALE_NAME_MAX_LENGTH] = {};
    if (GetUserDefaultLocaleName(buf, LOCALE_NAME_MAX_LENGTH) > 0 && buf[0] != L'\0') {
      return new std::wstring(buf);
    }
    return new std::wstring(L"");
  }();
  return *locale;
}

std::wstring ResolveWindowsFontFamily(const std::string& family) {
  const bool is_winui3 = View::GetDefaultBackend() == ViewBackend::WinUI3;
  IDWriteFactory* factory = GetDirectWriteFactory();
  IDWriteFontCollection* collection =
      factory ? windows_font::GetSystemFontCollection(factory, false) : nullptr;
  std::wstring resolved = windows_font::ResolveTargetFamilyName(collection, family, is_winui3);
  if (collection) {
    UINT32 idx = 0;
    if (!windows_font::FindFamilyIndex(collection, resolved, &idx)) {
      resolved = windows_font::ResolveDefaultSystemFamilyName(collection, is_winui3);
    }
    collection->Release();
  }
  return resolved;
}

FLOAT ResolveWindowsFontSizeDips(double font_size) {
  const bool is_winui3 = View::GetDefaultBackend() == ViewBackend::WinUI3;
  return static_cast<FLOAT>(windows_font::ResolveFontSizeDips(font_size, is_winui3));
}

// Flipped during atexit (before ExitProcess / LdrShutdownProcess runs main-thread
// thread_local destructors under the loader lock) so cached IDWriteTextFormat
// objects are released normally on worker-thread exit and runtime eviction,
// without calling COM Release() during late process teardown.
std::atomic<bool> g_dwrite_process_exiting{false};

struct DWriteExitGuard {
  ~DWriteExitGuard() { g_dwrite_process_exiting.store(true, std::memory_order_release); }
};

void EnsureDWriteExitGuard() {
  static DWriteExitGuard guard;
  (void)guard;
}

struct DWriteFormatKey {
  std::wstring family;
  int64_t size_milli = 0;
  int weight = 400;
  bool italic = false;
  bool wrap = false;

  bool operator==(const DWriteFormatKey& other) const {
    return size_milli == other.size_milli && weight == other.weight && italic == other.italic &&
           wrap == other.wrap && family == other.family;
  }
};

struct DWriteFormatKeyHash {
  size_t operator()(const DWriteFormatKey& k) const noexcept {
    size_t h = std::hash<std::wstring>{}(k.family);
    auto mix = [&h](size_t v) {
      h ^= v + static_cast<size_t>(0x9e3779b9u) + (h << 6) + (h >> 2);
    };
    mix(std::hash<int64_t>{}(k.size_milli));
    mix(static_cast<size_t>(k.weight));
    mix(static_cast<size_t>((k.italic ? 2 : 0) | (k.wrap ? 1 : 0)));
    return h;
  }
};

struct DWriteFormatCache {
  static constexpr size_t kMaxEntries = 128;
  uint64_t font_epoch = 0;
  std::unordered_map<DWriteFormatKey, IDWriteTextFormat*, DWriteFormatKeyHash> entries;

  void ClearEntries() {
    if (!g_dwrite_process_exiting.load(std::memory_order_acquire)) {
      for (auto& [key, fmt] : entries) {
        if (fmt) {
          fmt->Release();
        }
      }
    }
    entries.clear();
  }

  ~DWriteFormatCache() {
    ClearEntries();
  }

  IDWriteTextFormat* GetOrCreate(IDWriteFactory* factory,
                                 const std::wstring& family,
                                 FLOAT font_size,
                                 int font_weight,
                                 bool italic,
                                 bool wrap) {
    const uint64_t epoch = detail::GetFontCacheEpoch();
    if (font_epoch != epoch) {
      ClearEntries();
      font_epoch = epoch;
    }
    const double clamped_size = (std::clamp)(static_cast<double>(font_size), 0.0, 1.0e6);
    DWriteFormatKey key{
        family,
        static_cast<int64_t>(std::llround(clamped_size * 1000.0)),
        font_weight,
        italic,
        wrap,
    };
    if (auto it = entries.find(key); it != entries.end()) {
      return it->second;
    }
    IDWriteTextFormat* format = nullptr;
    const auto weight = static_cast<DWRITE_FONT_WEIGHT>(font_weight);
    const DWRITE_FONT_STYLE style =
        italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
    const HRESULT hr = factory->CreateTextFormat(family.c_str(), nullptr, weight, style,
                                                 DWRITE_FONT_STRETCH_NORMAL, font_size,
                                                 UserDefaultLocaleNameCached().c_str(),
                                                 &format);
    if (FAILED(hr) || !format) {
      return nullptr;
    }
    format->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    if (entries.size() >= kMaxEntries) {
      for (auto& [k, fmt] : entries) {
        if (fmt) {
          fmt->Release();
        }
      }
      entries.clear();
    }
    entries.emplace(std::move(key), format);
    return format;
  }
};

IDWriteTextFormat* GetCachedDWriteTextFormat(IDWriteFactory* factory,
                                             const std::wstring& family,
                                             FLOAT font_size,
                                             int font_weight,
                                             bool italic,
                                             bool wrap) {
  EnsureDWriteExitGuard();
  thread_local DWriteFormatCache cache;
  return cache.GetOrCreate(factory, family, font_size, font_weight, italic, wrap);
}

bool MeasureTextWithDirectWrite(const std::string& text,
                                const TextMeasureOptions& options,
                                Size* out_size) {
  IDWriteFactory* factory = GetDirectWriteFactory();
  if (!factory) {
    return false;
  }
  const std::wstring wide = StringToWString(text);
  if (wide.empty()) {
    *out_size = Size{0.0, 0.0};
    return true;
  }
  const std::wstring family = ResolveWindowsFontFamily(options.font_family);
  const FLOAT font_size = ResolveWindowsFontSizeDips(options.font_size);
  const bool wrap = options.max_width > 0.0;

  IDWriteTextFormat* format =
      GetCachedDWriteTextFormat(factory, family, font_size, options.font_weight, options.italic,
                                wrap);
  if (!format) {
    return false;
  }

  const FLOAT max_w = wrap ? static_cast<FLOAT>(options.max_width)
                           : (std::numeric_limits<float>::max)();
  const FLOAT max_h = (std::numeric_limits<float>::max)();

  auto create_layout = [&](const wchar_t* str, UINT32 len) -> IDWriteTextLayout* {
    IDWriteTextLayout* layout = nullptr;
    if (FAILED(factory->CreateTextLayout(str, len, format, max_w, max_h, &layout)) || !layout) {
      return nullptr;
    }
    if (options.tracking != 0.0 && len > 0) {
      IDWriteTextLayout1* layout1 = nullptr;
      if (SUCCEEDED(layout->QueryInterface(__uuidof(IDWriteTextLayout1),
                                           reinterpret_cast<void**>(&layout1))) &&
          layout1) {
        const DWRITE_TEXT_RANGE range{0, len};
        layout1->SetCharacterSpacing(0.0f, static_cast<FLOAT>(options.tracking), 0.0f, range);
        layout1->Release();
      }
    }
    return layout;
  };

  IDWriteTextLayout* layout = create_layout(wide.c_str(), static_cast<UINT32>(wide.size()));
  if (!layout) {
    return false;
  }

  DWRITE_TEXT_METRICS metrics = {};
  const HRESULT hr = layout->GetMetrics(&metrics);
  if (FAILED(hr)) {
    layout->Release();
    return false;
  }

  double width = metrics.width > 0.0f ? static_cast<double>(metrics.width)
                                      : static_cast<double>(metrics.widthIncludingTrailingWhitespace);
  double height = static_cast<double>(metrics.height);
  UINT32 effective_lines = metrics.lineCount;

  if (options.line_limit > 0 &&
      (metrics.lineCount > static_cast<UINT32>(options.line_limit) ||
       (options.max_width > 0.0 && width > options.max_width + 1e-3))) {
    IDWriteTextFormat* nowrap_format =
        GetCachedDWriteTextFormat(factory, family, font_size, options.font_weight, options.italic,
                                  /*wrap=*/false);
    auto measure_single_dw = [&](const std::string& candidate) -> double {
      if (candidate.empty() || !nowrap_format) return 0.0;
      const std::wstring w = StringToWString(candidate);
      if (w.empty()) return 0.0;
      IDWriteTextLayout* single = nullptr;
      if (FAILED(factory->CreateTextLayout(w.c_str(), static_cast<UINT32>(w.size()), nowrap_format,
                                           (std::numeric_limits<float>::max)(),
                                           (std::numeric_limits<float>::max)(), &single)) ||
          !single) {
        return 0.0;
      }
      if (options.tracking != 0.0) {
        IDWriteTextLayout1* single1 = nullptr;
        if (SUCCEEDED(single->QueryInterface(__uuidof(IDWriteTextLayout1),
                                             reinterpret_cast<void**>(&single1))) &&
            single1) {
          const DWRITE_TEXT_RANGE range{0, static_cast<UINT32>(w.size())};
          single1->SetCharacterSpacing(0.0f, static_cast<FLOAT>(options.tracking), 0.0f, range);
          single1->Release();
        }
      }
      DWRITE_TEXT_METRICS sm = {};
      double w_out = 0.0;
      if (SUCCEEDED(single->GetMetrics(&sm))) {
        w_out = sm.width > 0.0f ? static_cast<double>(sm.width)
                                : static_cast<double>(sm.widthIncludingTrailingWhitespace);
      }
      single->Release();
      return (std::max)(0.0, w_out);
    };
    const auto truncated = TruncateMultilineUtf8(
        text, options.max_width, options.line_limit, options.truncation_mode, measure_single_dw);
    const std::wstring trunc_wide = StringToWString(truncated.text);
    if (trunc_wide.empty()) {
      width = 0.0;
      std::vector<DWRITE_LINE_METRICS> line_metrics(metrics.lineCount);
      UINT32 actual_count = 0;
      if (SUCCEEDED(layout->GetLineMetrics(line_metrics.data(), metrics.lineCount, &actual_count)) &&
          actual_count > 0) {
        height = static_cast<double>(line_metrics[0].height);
      }
      effective_lines = 1;
    } else if (IDWriteTextLayout* trunc_layout =
                   create_layout(trunc_wide.c_str(), static_cast<UINT32>(trunc_wide.size()))) {
      DWRITE_TEXT_METRICS trunc_metrics = {};
      if (SUCCEEDED(trunc_layout->GetMetrics(&trunc_metrics))) {
        width = trunc_metrics.width > 0.0f
                    ? static_cast<double>(trunc_metrics.width)
                    : static_cast<double>(trunc_metrics.widthIncludingTrailingWhitespace);
        height = static_cast<double>(trunc_metrics.height);
        effective_lines = (std::min)(trunc_metrics.lineCount,
                                     static_cast<UINT32>(options.line_limit));
      }
      trunc_layout->Release();
    }
  }

  if (effective_lines > 1 && options.line_spacing != 0.0) {
    height += static_cast<double>(effective_lines - 1) * options.line_spacing;
  }

  layout->Release();
  // WinUI 3 TextBlock renders through DirectWrite directly, so adding Win32
  // GDI STATIC padding (+2px) creates visible right-side whitespace in compact
  // pills and badges; only pad on the legacy Win32 GDI backend.
  const bool is_winui3 = View::GetDefaultBackend() == ViewBackend::WinUI3;
  const double pad_w = is_winui3 ? 0.0 : 2.0;
  const double pad_h = is_winui3 ? 0.0 : 1.0;
  double final_w = width > 0.0 ? std::ceil(width) + pad_w : 0.0;
  if (options.max_width > 0.0 && final_w > options.max_width) {
    final_w = options.max_width;
  }
  const double final_h = height > 0.0 ? std::ceil(height) + pad_h : 0.0;
  *out_size = Size{(std::max)(0.0, final_w), (std::max)(0.0, final_h)};
  return true;
}

bool MeasureTextWithGdiPlus(const std::string& text,
                            const TextMeasureOptions& options,
                            Size* out_size) {
  if (!EnsureGdiPlusStarted()) {
    return false;
  }
  const std::wstring wide = StringToWString(text);
  if (wide.empty()) {
    *out_size = Size{0.0, 0.0};
    return true;
  }
  HDC hdc = GetDC(nullptr);
  if (!hdc) {
    return false;
  }
  Gdiplus::Graphics graphics(hdc);
  const std::wstring family_name = ResolveWindowsFontFamily(options.font_family);
  const Gdiplus::FontFamily family(family_name.c_str());
  const FLOAT font_size = ResolveWindowsFontSizeDips(options.font_size);
  INT style = Gdiplus::FontStyleRegular;
  if (options.font_weight >= 600) {
    style |= Gdiplus::FontStyleBold;
  }
  if (options.italic) {
    style |= Gdiplus::FontStyleItalic;
  }
  Gdiplus::Font font(family.IsAvailable() ? &family : Gdiplus::FontFamily::GenericSansSerif(),
                     font_size, style, Gdiplus::UnitPixel);
  Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
  if (options.max_width <= 0.0) {
    format.SetFormatFlags(format.GetFormatFlags() | Gdiplus::StringFormatFlagsNoWrap);
  }
  const Gdiplus::RectF layout_rect(
      0.0f, 0.0f,
      options.max_width > 0.0 ? static_cast<Gdiplus::REAL>(options.max_width) : 1.0e7f, 1.0e7f);
  Gdiplus::RectF bounds;
  INT lines_filled = 0;
  const Gdiplus::Status status = graphics.MeasureString(
      wide.c_str(), static_cast<INT>(wide.size()), &font, layout_rect, &format, &bounds, nullptr,
      &lines_filled);
  ReleaseDC(nullptr, hdc);
  if (status != Gdiplus::Ok) {
    return false;
  }
  double height = static_cast<double>(bounds.Height);
  if (options.line_limit > 0 && lines_filled > options.line_limit && lines_filled > 0) {
    height = height * static_cast<double>(options.line_limit) / static_cast<double>(lines_filled);
    lines_filled = options.line_limit;
  }
  if (lines_filled > 1 && options.line_spacing != 0.0) {
    height += static_cast<double>(lines_filled - 1) * options.line_spacing;
  }
  *out_size = Size{(std::max)(0.0, static_cast<double>(bounds.Width)), (std::max)(0.0, height)};
  return true;
}

bool MeasureTextWithGdi(const std::string& text,
                        const TextMeasureOptions& options,
                        Size* out_size) {
  const std::wstring wide = StringToWString(text);
  if (wide.empty()) {
    *out_size = Size{0.0, 0.0};
    return true;
  }
  EnsureProcessDpiAwareness();
  auto& gdi_cache = ThreadGdiCache();
  HDC hdc = gdi_cache.GetMemoryDc();
  if (!hdc) {
    return false;
  }
  // Use the primary monitor's effective DPI scale so GDI hinted glyph widths
  // match the exact HFONT ApplyFont() installs on Win32 STATIC controls.
  const HMONITOR primary = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
  const double monitor_scale = primary ? GetScaleFactorForMonitor(primary) : 0.0;
  const double scale = monitor_scale > 0.0 ? monitor_scale : ScaleFor(nullptr);

  const std::optional<std::string> family_opt =
      options.font_family.empty() ? std::nullopt : std::optional<std::string>(options.font_family);
  const LOGFONTW lf =
      BuildWindowsLogFont(family_opt, options.font_size, options.font_weight, options.italic, scale);
  HFONT hfont = gdi_cache.GetOrCreateFont(lf);
  if (!hfont) {
    return false;
  }
  HGDIOBJ prev_font = SelectObject(hdc, hfont);
  TEXTMETRICW tm = {};
  int ascent_px = 0;
  int descent_px = 0;
  int line_h_px = 1;
  if (GetTextMetricsW(hdc, &tm)) {
    ascent_px = tm.tmAscent;
    descent_px = tm.tmDescent;
    line_h_px = (std::max)(1, static_cast<int>(tm.tmHeight + tm.tmExternalLeading));
  } else {
    const double fallback_pt = options.font_size > 0.0 ? options.font_size : 13.0;
    line_h_px = (std::max)(1, GdiLengthToPixels(fallback_pt, scale));
    ascent_px = (std::max)(1, line_h_px * 4 / 5);
    descent_px = (std::max)(0, line_h_px - ascent_px);
  }

  // Same-source measurement:
  // - Whenever tracking, line spacing, or line limit is active, classic Win32
  //   Labels paint through PaintCustomLabel + LayoutGdiTextWithTruncation
  //   (GetTextExtentPoint32W / ExtTextOutW with SetTextCharacterExtra), because
  //   DrawTextW uses Uniscribe and ignores SetTextCharacterExtra. Share
  //   LayoutGdiTextWithTruncation here so line breaks, explicit newlines, CRLF,
  //   empty lines, truncation modes, and pixel rounding match exactly.
  // - Otherwise, classic Win32 STATIC paints directly with DrawTextW flags
  //   (SS_LEFT | SS_NOPREFIX | SS_EDITCONTROL), so measure with DrawTextW.
  int width_px = 0;
  int height_px = 0;
  const bool use_custom_layout =
      options.tracking != 0.0 || options.line_spacing != 0.0 || options.line_limit > 0;
  if (use_custom_layout) {
    const int prev_extra = GetTextCharacterExtra(hdc);
    const int extra_px = GdiSignedDeltaToPixels(options.tracking, scale);
    SetTextCharacterExtra(hdc, extra_px);

    std::vector<GdiTextRunSpec> specs(1);
    specs[0].text = wide;
    specs[0].ascent_px = ascent_px;
    specs[0].descent_px = descent_px;
    specs[0].line_height_px = line_h_px;
    specs[0].extra_px = extra_px;

    GdiTextLayoutOptions layout_opts;
    layout_opts.max_width_px =
        options.max_width > 0.0 ? (std::max)(1, GdiLengthToPixels(options.max_width, scale)) : 0;
    layout_opts.line_limit = options.line_limit;
    layout_opts.line_spacing_px = GdiSignedDeltaToPixels(options.line_spacing, scale);
    layout_opts.append_ellipsis = false;

    const GdiTextLayoutResult layout = LayoutGdiTextWithTruncation(
        specs, layout_opts, options.truncation_mode,
        /*apply_truncation=*/options.line_limit > 0,
        [&](size_t, const std::wstring& piece) -> int {
          if (piece.empty()) {
            return 0;
          }
          SIZE sz = {0, 0};
          GetTextExtentPoint32W(hdc, piece.c_str(), static_cast<int>(piece.size()), &sz);
          return static_cast<int>(sz.cx);
        });
    SetTextCharacterExtra(hdc, prev_extra);
    width_px = layout.width_px;
    height_px = layout.height_px;
  } else {
    RECT rc = {0, 0, 0, 0};
    UINT flags = DT_CALCRECT | DT_NOPREFIX | DT_EXPANDTABS;
    if (options.max_width > 0.0) {
      rc.right = (std::max)(1, GdiLengthToPixels(options.max_width, scale));
      flags |= DT_WORDBREAK | DT_EDITCONTROL;
    }
    DrawTextW(hdc, wide.c_str(), static_cast<int>(wide.size()), &rc, flags);
    width_px = (std::max)(0, static_cast<int>(rc.right - rc.left));
    height_px = (std::max)(0, static_cast<int>(rc.bottom - rc.top));
  }

  if (prev_font) {
    SelectObject(hdc, prev_font);
  }

  *out_size = GdiPixelsToLogicalSize(width_px, height_px, options.max_width, scale);
  return true;
}

class DirectWriteInkCollector final : public IDWriteTextRenderer {
 public:
  DirectWriteInkCollector(const std::vector<double>& natural_baselines,
                          const std::vector<double>& line_y_offsets)
      : natural_baselines_(natural_baselines), line_y_offsets_(line_y_offsets) {}

  bool has_ink() const { return has_ink_; }
  Rectangle ink_bounds() const {
    if (!has_ink_) {
      return Rectangle{0.0, 0.0, 0.0, 0.0};
    }
    return Rectangle{min_x_, min_y_, max_x_ - min_x_, max_y_ - min_y_};
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
    if (!ppvObject) {
      return E_POINTER;
    }
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWritePixelSnapping) ||
        riid == __uuidof(IDWriteTextRenderer)) {
      *ppvObject = static_cast<IDWriteTextRenderer*>(this);
      AddRef();
      return S_OK;
    }
    *ppvObject = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
  ULONG STDMETHODCALLTYPE Release() override { return 1; }

  HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void* /*clientDrawingContext*/,
                                                    BOOL* isDisabled) override {
    if (!isDisabled) {
      return E_POINTER;
    }
    *isDisabled = TRUE;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetCurrentTransform(void* /*clientDrawingContext*/,
                                                DWRITE_MATRIX* transform) override {
    if (!transform) {
      return E_POINTER;
    }
    *transform = DWRITE_MATRIX{1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void* /*clientDrawingContext*/,
                                            FLOAT* pixelsPerDip) override {
    if (!pixelsPerDip) {
      return E_POINTER;
    }
    *pixelsPerDip = 1.0f;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE DrawGlyphRun(
      void* /*clientDrawingContext*/,
      FLOAT baselineOriginX,
      FLOAT baselineOriginY,
      DWRITE_MEASURING_MODE /*measuringMode*/,
      DWRITE_GLYPH_RUN const* glyphRun,
      DWRITE_GLYPH_RUN_DESCRIPTION const* /*glyphRunDescription*/,
      IUnknown* /*clientDrawingEffect*/) override {
    if (!glyphRun || glyphRun->glyphCount == 0 || !glyphRun->fontFace) {
      return S_OK;
    }
    DWRITE_FONT_METRICS fm = {};
    glyphRun->fontFace->GetMetrics(&fm);
    if (fm.designUnitsPerEm == 0) {
      return S_OK;
    }
    std::vector<DWRITE_GLYPH_METRICS> gm_list(glyphRun->glyphCount);
    if (FAILED(glyphRun->fontFace->GetDesignGlyphMetrics(
            glyphRun->glyphIndices, glyphRun->glyphCount, gm_list.data(), glyphRun->isSideways))) {
      return S_OK;
    }

    const double y_shift = ResolveLineYOffset(static_cast<double>(baselineOriginY));
    const double adjusted_bl_y = static_cast<double>(baselineOriginY) + y_shift;
    const double scale =
        static_cast<double>(glyphRun->fontEmSize) / static_cast<double>(fm.designUnitsPerEm);
    const DWRITE_FONT_SIMULATIONS sims = glyphRun->fontFace->GetSimulations();
    const bool oblique_sim = (sims & DWRITE_FONT_SIMULATIONS_OBLIQUE) != 0;
    const bool bold_sim = (sims & DWRITE_FONT_SIMULATIONS_BOLD) != 0;
    const bool rtl = (glyphRun->bidiLevel & 1) != 0;

    double pen_x = 0.0;
    for (UINT32 i = 0; i < glyphRun->glyphCount; ++i) {
      const DWRITE_GLYPH_METRICS& gm = gm_list[i];
      const double adv = glyphRun->glyphAdvances
                             ? static_cast<double>(glyphRun->glyphAdvances[i])
                             : static_cast<double>(gm.advanceWidth) * scale;
      const double off_x = glyphRun->glyphOffsets
                               ? static_cast<double>(glyphRun->glyphOffsets[i].advanceOffset)
                               : 0.0;
      const double off_y = glyphRun->glyphOffsets
                               ? static_cast<double>(glyphRun->glyphOffsets[i].ascenderOffset)
                               : 0.0;
      if (rtl) {
        pen_x -= adv;
      }

      const int64_t bb_w = static_cast<int64_t>(gm.advanceWidth) -
                           static_cast<int64_t>(gm.leftSideBearing) -
                           static_cast<int64_t>(gm.rightSideBearing);
      const int64_t bb_h = static_cast<int64_t>(gm.advanceHeight) -
                           static_cast<int64_t>(gm.topSideBearing) -
                           static_cast<int64_t>(gm.bottomSideBearing);
      if (bb_w > 0 && bb_h > 0) {
        const double gx = static_cast<double>(baselineOriginX) + pen_x + (rtl ? -off_x : off_x);
        const double gy = adjusted_bl_y - off_y;
        double left = gx + static_cast<double>(gm.leftSideBearing) * scale;
        double right = gx + static_cast<double>(static_cast<int64_t>(gm.advanceWidth) -
                                                static_cast<int64_t>(gm.rightSideBearing)) *
                                scale;
        const double top_above_bl =
            static_cast<double>(static_cast<int64_t>(gm.verticalOriginY) -
                                static_cast<int64_t>(gm.topSideBearing)) *
            scale;
        const double bot_above_bl =
            static_cast<double>(static_cast<int64_t>(gm.verticalOriginY) -
                                static_cast<int64_t>(gm.advanceHeight) +
                                static_cast<int64_t>(gm.bottomSideBearing)) *
            scale;
        double top = gy - top_above_bl;
        double bottom = gy - bot_above_bl;
        if (oblique_sim) {
          // DirectWrite synthetic oblique shears by ~20 degrees around the baseline.
          constexpr double kObliqueShear = 0.36397023426620234;
          left += (std::min)(top_above_bl, bot_above_bl) * kObliqueShear;
          right += (std::max)(top_above_bl, bot_above_bl) * kObliqueShear;
        }
        if (bold_sim) {
          right += static_cast<double>(glyphRun->fontEmSize) * 0.02;
        }
        if (right > left && bottom > top) {
          UnionInk(left, top, right, bottom);
        }
      }

      if (!rtl) {
        pen_x += adv;
      }
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT, DWRITE_UNDERLINE const*,
                                          IUnknown*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT, DWRITE_STRIKETHROUGH const*,
                                              IUnknown*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL,
                                             IUnknown*) override {
    return S_OK;
  }

 private:
  double ResolveLineYOffset(double baseline_y) const {
    if (natural_baselines_.empty() || line_y_offsets_.size() != natural_baselines_.size()) {
      return 0.0;
    }
    size_t best_idx = 0;
    double best_dist = std::fabs(baseline_y - natural_baselines_[0]);
    for (size_t i = 1; i < natural_baselines_.size(); ++i) {
      const double dist = std::fabs(baseline_y - natural_baselines_[i]);
      if (dist < best_dist) {
        best_dist = dist;
        best_idx = i;
      }
    }
    return line_y_offsets_[best_idx];
  }

  void UnionInk(double left, double top, double right, double bottom) {
    if (!has_ink_) {
      min_x_ = left;
      min_y_ = top;
      max_x_ = right;
      max_y_ = bottom;
      has_ink_ = true;
    } else {
      min_x_ = (std::min)(min_x_, left);
      min_y_ = (std::min)(min_y_, top);
      max_x_ = (std::max)(max_x_, right);
      max_y_ = (std::max)(max_y_, bottom);
    }
  }

  const std::vector<double>& natural_baselines_;
  const std::vector<double>& line_y_offsets_;
  bool has_ink_ = false;
  double min_x_ = 0.0;
  double min_y_ = 0.0;
  double max_x_ = 0.0;
  double max_y_ = 0.0;
};

bool MeasureTextMetricsWithDirectWrite(const std::string& text,
                                       const TextMeasureOptions& options,
                                       bool is_winui3,
                                       double winui3_baseline_step,
                                       TextMetrics* out_metrics) {
  if (!out_metrics) {
    return false;
  }
  *out_metrics = TextMetrics{};
  out_metrics->backend = is_winui3 ? ViewBackend::WinUI3 : ViewBackend::Native;
  IDWriteFactory* factory = GetDirectWriteFactory();
  if (!factory) {
    return false;
  }
  if (text.empty()) {
    out_metrics->valid = true;
    out_metrics->ink_source = TextInkMetricsSource::NativeGlyphBounds;
    ViewInternal::Impl::FinalizeTextMetrics(*out_metrics, EdgeInsets{0.0, 0.0, 0.0, 0.0});
    return true;
  }
  const std::wstring wide = StringToWString(text);
  if (wide.empty()) {
    out_metrics->valid = true;
    out_metrics->ink_source = TextInkMetricsSource::NativeGlyphBounds;
    ViewInternal::Impl::FinalizeTextMetrics(*out_metrics, EdgeInsets{0.0, 0.0, 0.0, 0.0});
    return true;
  }

  const std::wstring family = ResolveWindowsFontFamily(options.font_family);
  const FLOAT font_size = ResolveWindowsFontSizeDips(options.font_size);
  const bool wrap = options.max_width > 0.0;

  IDWriteTextFormat* format = GetCachedDWriteTextFormat(
      factory, family, font_size, options.font_weight, options.italic, wrap);
  if (!format) {
    return false;
  }

  const FLOAT max_w = wrap ? static_cast<FLOAT>(options.max_width)
                           : (std::numeric_limits<float>::max)();
  const FLOAT max_h = (std::numeric_limits<float>::max)();

  auto create_layout = [&](const wchar_t* str, UINT32 len) -> IDWriteTextLayout* {
    IDWriteTextLayout* layout = nullptr;
    if (FAILED(factory->CreateTextLayout(str, len, format, max_w, max_h, &layout)) || !layout) {
      return nullptr;
    }
    if (options.tracking != 0.0 && len > 0) {
      IDWriteTextLayout1* layout1 = nullptr;
      if (SUCCEEDED(layout->QueryInterface(__uuidof(IDWriteTextLayout1),
                                           reinterpret_cast<void**>(&layout1))) &&
          layout1) {
        const DWRITE_TEXT_RANGE range{0, len};
        layout1->SetCharacterSpacing(0.0f, static_cast<FLOAT>(options.tracking), 0.0f, range);
        layout1->Release();
      }
    }
    return layout;
  };

  IDWriteTextLayout* full_layout = create_layout(wide.c_str(), static_cast<UINT32>(wide.size()));
  if (!full_layout) {
    return false;
  }

  DWRITE_TEXT_METRICS full_metrics = {};
  if (FAILED(full_layout->GetMetrics(&full_metrics))) {
    full_layout->Release();
    return false;
  }

  IDWriteTextLayout* active_layout = full_layout;
  IDWriteTextLayout* sub_layout = nullptr;
  DWRITE_TEXT_METRICS active_metrics = full_metrics;
  bool is_truncated = false;
  bool empty_truncated_prefix = false;
  double capped_height_from_lines = 0.0;
  bool use_capped_height = false;

  if (options.line_limit > 0 && full_metrics.lineCount > static_cast<UINT32>(options.line_limit)) {
    std::vector<DWRITE_LINE_METRICS> all_lines(full_metrics.lineCount);
    UINT32 actual_count = 0;
    if (SUCCEEDED(full_layout->GetLineMetrics(all_lines.data(), full_metrics.lineCount,
                                              &actual_count)) &&
        actual_count > 0) {
      is_truncated = actual_count > static_cast<UINT32>(options.line_limit);
      const UINT32 cap = (std::min)(actual_count, static_cast<UINT32>(options.line_limit));
      UINT32 prefix_len = 0;
      for (UINT32 i = 0; i < cap; ++i) {
        capped_height_from_lines += static_cast<double>(all_lines[i].height);
        prefix_len += all_lines[i].length;
      }
      if (cap > 0 && prefix_len >= all_lines[cap - 1].newlineLength) {
        prefix_len -= all_lines[cap - 1].newlineLength;
      }
      use_capped_height = true;
      if (prefix_len == 0) {
        empty_truncated_prefix = true;
      } else if (prefix_len < wide.size()) {
        sub_layout = create_layout(wide.c_str(), prefix_len);
        if (sub_layout) {
          DWRITE_TEXT_METRICS sub_metrics = {};
          if (SUCCEEDED(sub_layout->GetMetrics(&sub_metrics))) {
            active_layout = sub_layout;
            active_metrics = sub_metrics;
          }
        }
      }
    }
  }

  std::vector<DWRITE_LINE_METRICS> line_metrics(
      (std::max)(UINT32{1}, active_metrics.lineCount));
  UINT32 line_count_u32 = 0;
  if (FAILED(active_layout->GetLineMetrics(line_metrics.data(),
                                           static_cast<UINT32>(line_metrics.size()),
                                           &line_count_u32))) {
    line_count_u32 = 0;
  }
  if (options.line_limit > 0 && line_count_u32 > static_cast<UINT32>(options.line_limit)) {
    line_count_u32 = static_cast<UINT32>(options.line_limit);
    is_truncated = true;
  }

  std::vector<double> natural_baselines;
  std::vector<double> line_y_offsets;
  natural_baselines.reserve(line_count_u32);
  line_y_offsets.reserve(line_count_u32);

  double y_acc = 0.0;
  double first_baseline = 0.0;
  double last_baseline = 0.0;
  for (UINT32 i = 0; i < line_count_u32; ++i) {
    const double nat_bl = y_acc + static_cast<double>(line_metrics[i].baseline);
    double target_bl = nat_bl;
    if (i > 0) {
      if (winui3_baseline_step > 0.0) {
        target_bl = first_baseline + static_cast<double>(i) * winui3_baseline_step;
      } else if (options.line_spacing != 0.0) {
        target_bl = nat_bl + static_cast<double>(i) * options.line_spacing;
      }
    } else {
      first_baseline = nat_bl;
    }
    last_baseline = target_bl;
    natural_baselines.push_back(nat_bl);
    line_y_offsets.push_back(target_bl - nat_bl);
    y_acc += static_cast<double>(line_metrics[i].height);
  }

  DirectWriteInkCollector collector(natural_baselines, line_y_offsets);
  const HRESULT draw_hr =
      empty_truncated_prefix ? S_OK : active_layout->Draw(nullptr, &collector, 0.0f, 0.0f);

  if (sub_layout) {
    sub_layout->Release();
  }
  full_layout->Release();

  const double legacy_w =
      empty_truncated_prefix
          ? 0.0
          : (active_metrics.width > 0.0f
                 ? static_cast<double>(active_metrics.width)
                 : static_cast<double>(active_metrics.widthIncludingTrailingWhitespace));
  double layout_w = empty_truncated_prefix
                        ? 0.0
                        : (!wrap ? static_cast<double>(active_metrics.widthIncludingTrailingWhitespace)
                                 : legacy_w);
  if (wrap && options.max_width > 0.0 && layout_w > options.max_width) {
    layout_w = options.max_width;
  }

  double layout_h = use_capped_height ? capped_height_from_lines
                                      : static_cast<double>(active_metrics.height);
  const UINT32 effective_lines =
      line_count_u32 > 0 ? line_count_u32 : active_metrics.lineCount;
  if (effective_lines > 1 && options.line_spacing != 0.0) {
    layout_h += static_cast<double>(effective_lines - 1) * options.line_spacing;
  }

  const double pad_w = is_winui3 ? 0.0 : 2.0;
  const double pad_h = is_winui3 ? 0.0 : 1.0;
  double measured_w = legacy_w > 0.0 ? std::ceil(legacy_w) + pad_w : 0.0;
  if (options.max_width > 0.0 && measured_w > options.max_width) {
    measured_w = options.max_width;
  }
  const double measured_h = layout_h > 0.0 ? std::ceil(layout_h) + pad_h : 0.0;

  out_metrics->valid = true;
  out_metrics->ink_source =
      SUCCEEDED(draw_hr) ? TextInkMetricsSource::NativeGlyphBounds
                         : TextInkMetricsSource::Unavailable;
  out_metrics->has_ink = SUCCEEDED(draw_hr) && collector.has_ink();
  out_metrics->is_truncated = is_truncated;
  out_metrics->line_count = static_cast<int>(effective_lines);
  out_metrics->first_baseline = first_baseline;
  out_metrics->last_baseline = last_baseline;
  out_metrics->layout_bounds = Rectangle{0.0, 0.0, layout_w, layout_h};
  if (out_metrics->has_ink) {
    out_metrics->ink_bounds = collector.ink_bounds();
  }
  out_metrics->measured_size = Size{(std::max)(0.0, measured_w), (std::max)(0.0, measured_h)};
  const EdgeInsets dw_cushion{0.0, layout_w > 0.0 ? pad_w : 0.0, layout_h > 0.0 ? pad_h : 0.0,
                              0.0};
  ViewInternal::Impl::FinalizeTextMetrics(*out_metrics, dw_cushion);
  return true;
}

std::vector<std::wstring> BreakGdiTextLines(HDC hdc,
                                            const std::wstring& wide,
                                            int max_w_px,
                                            int max_lines,
                                            bool* out_truncated) {
  std::vector<std::wstring> lines;
  bool truncated = false;

  auto push_line = [&](const std::wstring& line) -> bool {
    if (max_lines > 0 && static_cast<int>(lines.size()) >= max_lines) {
      truncated = true;
      return false;
    }
    lines.push_back(line);
    return true;
  };

  size_t pos = 0;
  while (pos <= wide.size()) {
    size_t nl = wide.find(L'\n', pos);
    const bool has_nl = (nl != std::wstring::npos);
    std::wstring para =
        has_nl ? wide.substr(pos, nl - pos) : wide.substr(pos);
    if (!para.empty() && para.back() == L'\r') {
      para.pop_back();
    }

    if (max_w_px <= 0 || para.empty()) {
      if (!push_line(para)) {
        break;
      }
    } else {
      size_t cursor = 0;
      while (cursor < para.size()) {
        const wchar_t* seg = para.c_str() + cursor;
        const int rem = static_cast<int>(para.size() - cursor);
        INT fit = 0;
        SIZE ext = {0, 0};
        if (!GetTextExtentExPointW(hdc, seg, rem, max_w_px, &fit, nullptr, &ext) || fit <= 0) {
          fit = 1;
        }
        if (fit < rem) {
          // Prefer breaking at the last whitespace within [1, fit].
          int split = fit;
          while (split > 0 && seg[split - 1] != L' ' && seg[split - 1] != L'\t') {
            --split;
          }
          if (split > 0) {
            int visible_end = split;
            while (visible_end > 0 &&
                   (seg[visible_end - 1] == L' ' || seg[visible_end - 1] == L'\t')) {
              --visible_end;
            }
            if (!push_line(para.substr(cursor, static_cast<size_t>(visible_end)))) {
              cursor = para.size();
              break;
            }
            cursor += static_cast<size_t>(split);
            while (cursor < para.size() && (para[cursor] == L' ' || para[cursor] == L'\t')) {
              ++cursor;
            }
          } else {
            if (!push_line(para.substr(cursor, static_cast<size_t>(fit)))) {
              cursor = para.size();
              break;
            }
            cursor += static_cast<size_t>(fit);
          }
        } else {
          if (!push_line(para.substr(cursor))) {
            cursor = para.size();
            break;
          }
          cursor = para.size();
        }
      }
    }

    if (truncated || !has_nl) {
      if (has_nl && max_lines > 0 && static_cast<int>(lines.size()) >= max_lines) {
        truncated = true;
      }
      break;
    }
    pos = nl + 1;
  }

  if (lines.empty()) {
    lines.push_back(L"");
  }
  if (out_truncated) {
    *out_truncated = truncated;
  }
  return lines;
}

bool MeasureTextMetricsWithGdi(const std::string& text,
                               const TextMeasureOptions& options,
                               TextMetrics* out_metrics) {
  if (!out_metrics) {
    return false;
  }
  *out_metrics = TextMetrics{};
  out_metrics->backend = ViewBackend::Native;
  if (text.empty()) {
    out_metrics->valid = true;
    out_metrics->ink_source = TextInkMetricsSource::NativeGlyphBounds;
    ViewInternal::Impl::FinalizeTextMetrics(*out_metrics, EdgeInsets{0.0, 0.0, 0.0, 0.0});
    return true;
  }
  const std::wstring wide = StringToWString(text);
  if (wide.empty()) {
    out_metrics->valid = true;
    out_metrics->ink_source = TextInkMetricsSource::NativeGlyphBounds;
    ViewInternal::Impl::FinalizeTextMetrics(*out_metrics, EdgeInsets{0.0, 0.0, 0.0, 0.0});
    return true;
  }

  auto& gdi_cache = ThreadGdiCache();
  HDC hdc = gdi_cache.GetMemoryDc();
  if (!hdc) {
    return false;
  }
  const HMONITOR primary = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
  const double monitor_scale = primary ? GetScaleFactorForMonitor(primary) : 0.0;
  const double scale = monitor_scale > 0.0 ? monitor_scale : ScaleFor(nullptr);

  const std::optional<std::string> family_opt =
      options.font_family.empty() ? std::nullopt : std::optional<std::string>(options.font_family);
  const LOGFONTW lf = BuildWindowsLogFont(family_opt, options.font_size, options.font_weight,
                                          options.italic, scale);
  HFONT hfont = gdi_cache.GetOrCreateFont(lf);
  if (!hfont) {
    return false;
  }

  HGDIOBJ prev_font = SelectObject(hdc, hfont);
  TEXTMETRICW tm = {};
  const bool has_tm = GetTextMetricsW(hdc, &tm) != FALSE;
  const int line_h_px =
      has_tm ? (std::max)(1, static_cast<int>(tm.tmHeight + tm.tmExternalLeading))
             : (std::max)(1, ToPixels(options.font_size > 0.0 ? options.font_size : 13.0, scale));
  const int ascent_px =
      has_tm ? (std::max)(0, static_cast<int>(tm.tmAscent))
             : (std::max)(1, static_cast<int>(std::lround(line_h_px * 0.8)));
  const double line_h_dips = static_cast<double>(line_h_px) / scale;
  const double ascent_dips = static_cast<double>(ascent_px) / scale;

  // Match MeasureTextWithGdi() layout dimensions exactly for backward compatibility.
  double legacy_w = 0.0;
  double legacy_h = 0.0;
  const int extra_px = options.tracking != 0.0 ? ToPixels(options.tracking, scale) : 0;
  const int max_w_px =
      options.max_width > 0.0 ? (std::max)(1, ToPixels(options.max_width, scale)) : 0;
  if (options.tracking != 0.0) {
    const int prev_extra = GetTextCharacterExtra(hdc);
    SetTextCharacterExtra(hdc, extra_px);
    SIZE ext = {0, 0};
    GetTextExtentPoint32W(hdc, wide.c_str(), static_cast<int>(wide.size()), &ext);
    SetTextCharacterExtra(hdc, prev_extra);
    legacy_w = static_cast<double>(ext.cx) / scale;
    legacy_h = static_cast<double>((std::max)(static_cast<int>(ext.cy), line_h_px)) / scale;
    if (options.max_width > 0.0 && legacy_w > options.max_width) {
      const int est_lines =
          (std::max)(1, static_cast<int>(std::ceil(legacy_w / options.max_width)));
      legacy_w = options.max_width;
      legacy_h = static_cast<double>(est_lines * line_h_px) / scale;
    }
  } else {
    RECT rc = {0, 0, 0, 0};
    UINT flags = DT_CALCRECT | DT_NOPREFIX | DT_EXPANDTABS;
    if (options.max_width > 0.0) {
      rc.right = max_w_px;
      flags |= DT_WORDBREAK | DT_EDITCONTROL;
    }
    DrawTextW(hdc, wide.c_str(), static_cast<int>(wide.size()), &rc, flags);
    legacy_w = static_cast<double>(rc.right - rc.left) / scale;
    legacy_h = static_cast<double>(rc.bottom - rc.top) / scale;
  }

  int total_lines =
      line_h_dips > 0.0 ? (std::max)(1, static_cast<int>(std::round(legacy_h / line_h_dips))) : 1;
  bool is_truncated = options.line_limit > 0 && total_lines > options.line_limit;
  int line_count = is_truncated ? options.line_limit : total_lines;
  double layout_w = legacy_w;
  double layout_h = is_truncated ? static_cast<double>(line_count) * line_h_dips : legacy_h;
  if (line_count > 1 && options.line_spacing != 0.0) {
    layout_h += static_cast<double>(line_count - 1) * options.line_spacing;
  }

  // When truncated, spaced, or tracked, break lines explicitly so only the kept
  // lines are rasterized into the offscreen GDI ink probe.
  std::vector<std::wstring> explicit_lines;
  const bool draw_per_line =
      is_truncated || options.line_spacing != 0.0 || options.tracking != 0.0;
  if (draw_per_line) {
    const int prev_extra = GetTextCharacterExtra(hdc);
    if (options.tracking != 0.0) {
      SetTextCharacterExtra(hdc, extra_px);
    }
    bool break_truncated = false;
    explicit_lines = BreakGdiTextLines(hdc, wide, max_w_px, options.line_limit, &break_truncated);
    is_truncated = is_truncated || break_truncated;
    if (!explicit_lines.empty()) {
      line_count = static_cast<int>(explicit_lines.size());
      int max_line_w_px = 0;
      for (const auto& line : explicit_lines) {
        if (line.empty()) continue;
        if (options.tracking != 0.0) {
          SIZE ext = {0, 0};
          GetTextExtentPoint32W(hdc, line.c_str(), static_cast<int>(line.size()), &ext);
          max_line_w_px = (std::max)(max_line_w_px, static_cast<int>(ext.cx));
        } else {
          RECT lrc = {0, 0, 0, 0};
          DrawTextW(hdc, line.c_str(), static_cast<int>(line.size()), &lrc,
                    DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX | DT_EXPANDTABS);
          max_line_w_px = (std::max)(max_line_w_px, static_cast<int>(lrc.right - lrc.left));
        }
      }
      layout_w = static_cast<double>(max_line_w_px) / scale;
      if (options.max_width > 0.0 && layout_w > options.max_width) {
        layout_w = options.max_width;
      }
      layout_h = static_cast<double>(line_count) * line_h_dips +
                 (line_count > 1 ? static_cast<double>(line_count - 1) * options.line_spacing : 0.0);
    }
    if (options.tracking != 0.0) {
      SetTextCharacterExtra(hdc, prev_extra);
    }
  }

  // Render the exact GDI HFONT into a padded unclipped 32bpp DIB so italic left/right
  // overhang, descenders, and GDI font-linked CJK glyphs are measured faithfully.
  const int layout_w_px = (std::max)(1, static_cast<int>(std::ceil(layout_w * scale)));
  const int layout_h_px = (std::max)(1, static_cast<int>(std::ceil(layout_h * scale)));
  const int pad_x = (std::max)(32, line_h_px * 2);
  const int pad_y = (std::max)(16, line_h_px);
  const int dib_w = layout_w_px + pad_x * 2;
  const int dib_h = layout_h_px + pad_y * 2;

  bool ink_measured = false;
  bool has_ink = false;
  Rectangle ink_rect{0.0, 0.0, 0.0, 0.0};

  if (dib_w > 0 && dib_h > 0 && static_cast<int64_t>(dib_w) * dib_h <= 8LL * 1024 * 1024) {
    HDC dib_dc = CreateCompatibleDC(hdc);
    if (dib_dc) {
      BITMAPINFO bmi = {};
      bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
      bmi.bmiHeader.biWidth = dib_w;
      bmi.bmiHeader.biHeight = -dib_h;  // top-down
      bmi.bmiHeader.biPlanes = 1;
      bmi.bmiHeader.biBitCount = 32;
      bmi.bmiHeader.biCompression = BI_RGB;
      void* bits = nullptr;
      HBITMAP dib = CreateDIBSection(dib_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
      if (dib && bits) {
        HGDIOBJ old_bmp = SelectObject(dib_dc, dib);
        HGDIOBJ old_dib_font = SelectObject(dib_dc, hfont);
        SetBkMode(dib_dc, TRANSPARENT);
        SetTextColor(dib_dc, RGB(255, 255, 255));

        if (!draw_per_line) {
          RECT draw_rc = {pad_x, pad_y, pad_x + (max_w_px > 0 ? max_w_px : layout_w_px),
                          pad_y + layout_h_px};
          UINT draw_flags = DT_NOPREFIX | DT_EXPANDTABS | DT_NOCLIP;
          if (max_w_px > 0) {
            draw_flags |= DT_WORDBREAK | DT_EDITCONTROL;
          }
          DrawTextW(dib_dc, wide.c_str(), static_cast<int>(wide.size()), &draw_rc, draw_flags);
        } else {
          const int prev_extra = GetTextCharacterExtra(dib_dc);
          if (options.tracking != 0.0) {
            SetTextCharacterExtra(dib_dc, extra_px);
          }
          const int spacing_px = ToPixels(options.line_spacing, scale);
          int y_px = pad_y;
          for (const auto& line : explicit_lines) {
            if (!line.empty()) {
              if (options.tracking != 0.0) {
                ExtTextOutW(dib_dc, pad_x, y_px, 0, nullptr, line.c_str(),
                            static_cast<UINT>(line.size()), nullptr);
              } else {
                RECT lrc = {pad_x, y_px, pad_x + layout_w_px, y_px + line_h_px};
                DrawTextW(dib_dc, line.c_str(), static_cast<int>(line.size()), &lrc,
                          DT_SINGLELINE | DT_NOPREFIX | DT_EXPANDTABS | DT_NOCLIP);
              }
            }
            y_px += line_h_px + spacing_px;
          }
          if (options.tracking != 0.0) {
            SetTextCharacterExtra(dib_dc, prev_extra);
          }
        }

        GdiFlush();

        const auto* pixels = static_cast<const uint32_t*>(bits);
        int min_x = dib_w;
        int min_y = dib_h;
        int max_x = -1;
        int max_y = -1;
        for (int y = 0; y < dib_h; ++y) {
          const uint32_t* row = pixels + static_cast<size_t>(y) * static_cast<size_t>(dib_w);
          for (int x = 0; x < dib_w; ++x) {
            if ((row[x] & 0x00FFFFFFu) != 0u) {
              if (x < min_x) min_x = x;
              if (x > max_x) max_x = x;
              if (y < min_y) min_y = y;
              if (y > max_y) max_y = y;
            }
          }
        }
        ink_measured = true;
        if (max_x >= min_x && max_y >= min_y) {
          has_ink = true;
          ink_rect = Rectangle{
              static_cast<double>(min_x - pad_x) / scale,
              static_cast<double>(min_y - pad_y) / scale,
              static_cast<double>(max_x - min_x + 1) / scale,
              static_cast<double>(max_y - min_y + 1) / scale,
          };
        }

        SelectObject(dib_dc, old_dib_font);
        SelectObject(dib_dc, old_bmp);
        DeleteObject(dib);
      }
      DeleteDC(dib_dc);
    }
  }

  if (prev_font) {
    SelectObject(hdc, prev_font);
  }

  double measured_w = legacy_w > 0.0 ? std::ceil(legacy_w) + 2.0 : 0.0;
  if (options.max_width > 0.0 && measured_w > options.max_width) {
    measured_w = options.max_width;
  }
  double measured_h_base =
      (options.line_limit > 0 && total_lines > options.line_limit)
          ? static_cast<double>(options.line_limit) * line_h_dips
          : legacy_h;
  const int legacy_lines =
      (options.line_limit > 0 && total_lines > options.line_limit) ? options.line_limit : total_lines;
  if (legacy_lines > 1 && options.line_spacing != 0.0) {
    measured_h_base += static_cast<double>(legacy_lines - 1) * options.line_spacing;
  }
  const double measured_h = measured_h_base > 0.0 ? std::ceil(measured_h_base) + 1.0 : 0.0;

  out_metrics->valid = true;
  out_metrics->ink_source =
      ink_measured ? TextInkMetricsSource::NativeGlyphBounds : TextInkMetricsSource::Unavailable;
  out_metrics->has_ink = has_ink;
  out_metrics->is_truncated = is_truncated;
  out_metrics->line_count = line_count;
  out_metrics->first_baseline = ascent_dips;
  out_metrics->last_baseline =
      (line_count > 1 ? static_cast<double>(line_count - 1) * (line_h_dips + options.line_spacing)
                      : 0.0) +
      ascent_dips;
  out_metrics->layout_bounds = Rectangle{0.0, 0.0, layout_w, layout_h};
  if (has_ink) {
    out_metrics->ink_bounds = ink_rect;
  }
  out_metrics->measured_size = Size{(std::max)(0.0, measured_w), (std::max)(0.0, measured_h)};
  const EdgeInsets gdi_cushion{0.0, layout_w > 0.0 ? 2.0 : 0.0, layout_h > 0.0 ? 1.0 : 0.0, 0.0};
  ViewInternal::Impl::FinalizeTextMetrics(*out_metrics, gdi_cushion);
  return true;
}

}  // namespace

Size View::Impl::MeasureNativeText(const std::string& text, const TextMeasureOptions& options) {
  Size size{0.0, 0.0};
  bool use_gdi = View::GetDefaultBackend() == ViewBackend::Native;
#ifdef NATIVEAPI_ENABLE_WINUI3
  // Same-source measurement: WinUI 3 TextBlock uses XamlAutoFontFamily and
  // synthetic bold advances at intermediate weights (500/600) that can exceed
  // bare DirectWrite CreateTextFormat widths on CJK text.
  // The requested backend survives a failed startup, but labels on
  // this thread are then regular Win32 controls.
  use_gdi = use_gdi || XamlView::HasStartupFailed();
  if (!use_gdi && XamlView::MeasureText(text, options, &size)) {
    return size;
  }
#endif
  // Same-source measurement: Win32 STATIC renders with GDI HFONT (ApplyFont),
  // whose hinted bold/semibold advances are wider than DirectWrite natural layout.
  if (use_gdi && MeasureTextWithGdi(text, options, &size)) {
    return size;
  }
  if (MeasureTextWithDirectWrite(text, options, &size)) {
    return size;
  }
  if (MeasureTextWithGdiPlus(text, options, &size)) {
    return size;
  }
  return MeasureTextFallback(text, options);
}

TextMetrics View::Impl::MeasureNativeTextMetrics(const std::string& text,
                                                 const TextMeasureOptions& options) {
  TextMetrics metrics{};
  bool use_gdi = View::GetDefaultBackend() == ViewBackend::Native;
#ifdef NATIVEAPI_ENABLE_WINUI3
  use_gdi = use_gdi || XamlView::HasStartupFailed();
  if (!use_gdi) {
    Size xaml_layout{0.0, 0.0};
    Size xaml_measured{0.0, 0.0};
    double xaml_baseline = 0.0;
    bool xaml_truncated = false;
    if (XamlView::MeasureTextLayout(text, options, &xaml_layout, &xaml_measured, &xaml_baseline,
                                    &xaml_truncated)) {
      if (text.empty()) {
        metrics.valid = true;
        metrics.backend = ViewBackend::WinUI3;
        metrics.ink_source = TextInkMetricsSource::NativeGlyphBounds;
        FinalizeTextMetrics(metrics, EdgeInsets{0.0, 0.0, 0.0, 0.0});
        return metrics;
      }
      const double base_size = options.font_size > 0.0 ? options.font_size : 14.0;
      const double winui3_step =
          options.line_spacing != 0.0
              ? (std::max)(1.0, base_size * 1.25 + options.line_spacing)
              : 0.0;
      TextMetrics dw_metrics{};
      if (MeasureTextMetricsWithDirectWrite(text, options, /*is_winui3=*/true, winui3_step,
                                            &dw_metrics) &&
          dw_metrics.valid) {
        metrics = dw_metrics;
      } else {
        metrics.ink_source = TextInkMetricsSource::Unavailable;
        metrics.has_ink = false;
      }
      metrics.valid = true;
      metrics.backend = ViewBackend::WinUI3;
      metrics.layout_bounds = Rectangle{0.0, 0.0, xaml_layout.width, xaml_layout.height};
      metrics.measured_size = xaml_measured;
      metrics.is_truncated = metrics.is_truncated || xaml_truncated;
      if (xaml_baseline > 0.0) {
        if (metrics.has_ink && metrics.first_baseline > 0.0) {
          const double bl_delta = xaml_baseline - metrics.first_baseline;
          metrics.ink_bounds.y += bl_delta;
          metrics.last_baseline += bl_delta;
        }
        metrics.first_baseline = xaml_baseline;
        if (metrics.line_count <= 1) {
          metrics.last_baseline = xaml_baseline;
        }
      }
      // WinUI 3 TextBlock reserves a 0.5 DIP fractional-DPI rounding cushion
      // on the right edge (never classic Win32/GDI's +2/+1 control margin).
      const EdgeInsets winui3_cushion{0.0, xaml_layout.width > 0.0 ? 0.5 : 0.0, 0.0, 0.0};
      FinalizeTextMetrics(metrics, winui3_cushion);
      return metrics;
    }
  }
#endif
  if (use_gdi && MeasureTextMetricsWithGdi(text, options, &metrics)) {
    return metrics;
  }
  if (MeasureTextMetricsWithDirectWrite(text, options, /*is_winui3=*/!use_gdi, 0.0, &metrics)) {
    return metrics;
  }
  return TextMetrics{};
}

FontMetrics View::Impl::MeasureNativeFontMetrics(const FontMetricsOptions& options) {
  FontMetrics metrics{};
  IDWriteFactory* factory = GetDirectWriteFactory();
  if (!factory) {
    return metrics;
  }

  IDWriteFontCollection* collection = windows_font::GetSystemFontCollection(factory, false);
  if (!collection) {
    return metrics;
  }

  const bool is_winui3 = View::GetDefaultBackend() == ViewBackend::WinUI3;
  windows_font::DirectWriteResolvedFont dw{};
  if (!windows_font::ResolveDirectWriteFont(factory, collection, options.font_family,
                                            options.font_weight, options.italic, is_winui3, dw)) {
    collection->Release();
    return metrics;
  }

  DWRITE_FONT_METRICS dw_metrics = {};
  dw.font->GetMetrics(&dw_metrics);
  const std::string resolved_family = dw.canonical_family;
  const bool is_fallback = dw.is_family_fallback;
  dw.Release();
  collection->Release();
  if (dw_metrics.designUnitsPerEm == 0) {
    return metrics;
  }

  const double font_size = windows_font::ResolveFontSizeDips(options.font_size, is_winui3);
  const double scale = font_size / static_cast<double>(dw_metrics.designUnitsPerEm);

  metrics.valid = true;
  metrics.is_fallback = is_fallback;
  metrics.resolved_family = resolved_family;
  metrics.font_size = font_size;
  metrics.ascent = (std::max)(0.0, static_cast<double>(dw_metrics.ascent) * scale);
  metrics.descent = (std::max)(0.0, static_cast<double>(dw_metrics.descent) * scale);
  metrics.leading = (std::max)(0.0, static_cast<double>(dw_metrics.lineGap) * scale);
  metrics.line_height = metrics.ascent + metrics.descent + metrics.leading;
  metrics.cap_height = (std::max)(0.0, static_cast<double>(dw_metrics.capHeight) * scale);
  metrics.x_height = (std::max)(0.0, static_cast<double>(dw_metrics.xHeight) * scale);
  return metrics;
}

TextLayoutMetrics MeasureWin32GdiTextRunsLayout(HDC hdc_opt,
                                                const std::vector<TextRun>& runs,
                                                const TextLayoutOptions& options,
                                                bool preserve_horizontal_origin) {
  TextLayoutMetrics out{};
  EnsureProcessDpiAwareness();
  auto& gdi_cache = ThreadGdiCache();
  HDC hdc = hdc_opt ? hdc_opt : gdi_cache.GetMemoryDc();
  if (!hdc) {
    return out;
  }
  double scale = options.scale_factor;
  if (scale <= 0.0) {
    const HMONITOR primary = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    const double monitor_scale = primary ? GetScaleFactorForMonitor(primary) : 0.0;
    scale = monitor_scale > 0.0 ? monitor_scale : ScaleFor(nullptr);
  }
  if (scale <= 0.0) scale = 1.0;

  out.valid = true;
  out.backend = ViewBackend::Native;
  out.scale_factor = scale;

  bool any_text = false;
  for (const auto& run : runs) {
    if (!run.text.empty()) {
      any_text = true;
      break;
    }
  }
  if (!any_text) {
    return out;
  }

  HGDIOBJ initial_font = GetCurrentObject(hdc, OBJ_FONT);
  const int prev_extra = GetTextCharacterExtra(hdc);

  std::vector<GdiTextRunSpec> specs;
  std::vector<GdiPaintedRun> painted_runs;
  specs.reserve(runs.size());
  painted_runs.reserve(runs.size());
  for (const auto& tr : runs) {
    GdiTextRunSpec spec;
    spec.text = StringToWString(tr.text);
    const std::string& fam_str = !tr.font_family.empty() ? tr.font_family : options.font_family;
    const std::optional<std::string> fam =
        fam_str.empty() ? std::nullopt : std::optional<std::string>(fam_str);
    const double sz = tr.font_size > 0.0 ? tr.font_size : options.font_size;
    const int wt = tr.font_weight > 0 ? tr.font_weight : options.font_weight;
    const bool it = tr.italic || options.italic;
    const LOGFONTW lf =
        BuildWindowsLogFont(fam, sz, wt, it, scale, tr.underline, tr.strikethrough);
    HFONT hfont = gdi_cache.GetOrCreateFont(lf);
    const double eff_tracking = tr.tracking != 0.0 ? tr.tracking : options.tracking;
    spec.extra_px = GdiSignedDeltaToPixels(eff_tracking, scale);

    GdiPaintedRun pr;
    pr.hfont = hfont;
    pr.extra_px = spec.extra_px;
    if (hfont) {
      SelectObject(hdc, hfont);
    }
    TEXTMETRICW tm = {};
    if (GetTextMetricsW(hdc, &tm)) {
      spec.ascent_px = (std::max)(1, static_cast<int>(tm.tmAscent));
      spec.descent_px = (std::max)(0, static_cast<int>(tm.tmDescent));
      spec.line_height_px = (std::max)(1, static_cast<int>(tm.tmHeight + tm.tmExternalLeading));
      pr.overhang_px = (std::max)(0, static_cast<int>(tm.tmOverhang));
    } else {
      spec.ascent_px = (std::max)(1, GdiLengthToPixels(11.0, scale));
      spec.descent_px = (std::max)(0, GdiLengthToPixels(3.0, scale));
      spec.line_height_px = (std::max)(1, GdiLengthToPixels(14.0, scale));
      pr.overhang_px = 0;
    }
    pr.ascent_px = spec.ascent_px;
    pr.descent_px = spec.descent_px;

    specs.push_back(std::move(spec));
    painted_runs.push_back(pr);
  }

  auto measure_piece = [&](size_t run_idx, const std::wstring& s) -> int {
    if (s.empty()) {
      return 0;
    }
    const auto& r = painted_runs[run_idx];
    if (r.hfont) {
      SelectObject(hdc, r.hfont);
    }
    SetTextCharacterExtra(hdc, r.extra_px);
    SIZE sz = {0, 0};
    GetTextExtentPoint32W(hdc, s.c_str(), static_cast<int>(s.size()), &sz);
    return static_cast<int>(sz.cx);
  };

  const int avail_w_px =
      options.max_width > 0.0 ? (std::max)(1, GdiLengthToPixels(options.max_width, scale)) : 0;
  GdiTextLayoutOptions layout_opts;
  layout_opts.max_width_px = avail_w_px;
  layout_opts.line_limit = options.line_limit;
  layout_opts.line_spacing_px = GdiSignedDeltaToPixels(options.line_spacing, scale);
  layout_opts.append_ellipsis = false;

  const GdiTextLayoutResult layout = LayoutGdiText(specs, layout_opts, measure_piece);
  if (layout.lines.empty()) {
    SetTextCharacterExtra(hdc, prev_extra);
    if (initial_font) {
      SelectObject(hdc, initial_font);
    }
    return out;
  }

  const int fixed_lh_px =
      options.line_height > 0.0 ? (std::max)(1, GdiLengthToPixels(options.line_height, scale)) : 0;
  const GdiVerticalLayoutSummary geom = ResolveGdiLineGeometry(
      layout, avail_w_px, options.text_alignment, fixed_lh_px, layout_opts.line_spacing_px,
      /*clamp_center_x=*/true);

  bool has_ink = false;
  int ink_x0 = 0;
  int ink_y0 = 0;
  int ink_x1 = 0;
  int ink_y1 = 0;
  MAT2 identity{};
  identity.eM11.value = 1;
  identity.eM22.value = 1;
  auto union_ink = [&](int x0, int y0, int x1, int y1) {
    if (x1 <= x0 || y1 <= y0) return;
    if (!has_ink) {
      ink_x0 = x0;
      ink_y0 = y0;
      ink_x1 = x1;
      ink_y1 = y1;
      has_ink = true;
    } else {
      ink_x0 = (std::min)(ink_x0, x0);
      ink_y0 = (std::min)(ink_y0, y0);
      ink_x1 = (std::max)(ink_x1, x1);
      ink_y1 = (std::max)(ink_y1, y1);
    }
  };

  for (size_t li = 0; li < layout.lines.size(); ++li) {
    const auto& line = layout.lines[li];
    const auto& line_geom = geom.lines[li];
    int span_x = line_geom.x_px;
    for (const auto& sp : line.spans) {
      const auto& r = painted_runs[sp.run_idx];
      if (r.hfont) {
        SelectObject(hdc, r.hfont);
      }
      SetTextCharacterExtra(hdc, r.extra_px);
      int pen_x = span_x;
      for (size_t ci = 0; ci < sp.text.size(); ++ci) {
        const wchar_t ch = sp.text[ci];
        size_t step_len = 1;
        if (IsUtf16HighSurrogate(ch) && ci + 1 < sp.text.size() &&
            IsUtf16LowSurrogate(sp.text[ci + 1])) {
          step_len = 2;
        }
        SIZE adv = {0, 0};
        GetTextExtentPoint32W(hdc, &sp.text[ci], static_cast<int>(step_len), &adv);
        if (ch != L' ' && ch != L'\t') {
          GLYPHMETRICS gm = {};
          const DWORD ggo =
              step_len == 1
                  ? GetGlyphOutlineW(hdc, static_cast<UINT>(ch), GGO_METRICS, &gm, 0, nullptr,
                                     &identity)
                  : GDI_ERROR;
          if (ggo != GDI_ERROR && (gm.gmBlackBoxX > 0 || gm.gmBlackBoxY > 0)) {
            const int gx0 = pen_x + gm.gmptGlyphOrigin.x;
            const int gx1 = gx0 + static_cast<int>(gm.gmBlackBoxX);
            const int gy0 = line_geom.baseline_y_px - gm.gmptGlyphOrigin.y;
            const int gy1 = gy0 + static_cast<int>(gm.gmBlackBoxY);
            union_ink(gx0, gy0, gx1, gy1);
          } else {
            int left_over = 0;
            int right_over = r.overhang_px;
            ABC abc = {};
            if (step_len == 1 &&
                GetCharABCWidthsW(hdc, static_cast<UINT>(ch), static_cast<UINT>(ch), &abc)) {
              if (abc.abcA < 0) left_over = -abc.abcA;
              if (abc.abcC < 0) right_over = (std::max)(right_over, -abc.abcC);
            }
            const int gx0 = pen_x - left_over;
            const int gx1 = pen_x + static_cast<int>(adv.cx) + right_over;
            const int gy0 = line_geom.baseline_y_px - r.ascent_px;
            const int gy1 = line_geom.baseline_y_px + r.descent_px;
            union_ink(gx0, gy0, gx1, gy1);
          }
        }
        pen_x += static_cast<int>(adv.cx);
        if (step_len == 2) {
          ++ci;
        }
      }
      span_x += sp.width_px;
    }
  }

  SetTextCharacterExtra(hdc, prev_extra);
  if (initial_font) {
    SelectObject(hdc, initial_font);
  }

  const double shift_x_px =
      preserve_horizontal_origin ? 0.0 : static_cast<double>(geom.min_line_x_px);
  out.line_count = static_cast<int>(layout.lines.size());
  out.size = Size{static_cast<double>(layout.width_px) / scale,
                  static_cast<double>(geom.total_height_px) / scale};
  out.logical_bounds = Rectangle{
      (static_cast<double>(geom.min_line_x_px) - shift_x_px) / scale, 0.0,
      static_cast<double>((std::max)(0, geom.max_line_right_px - geom.min_line_x_px)) / scale,
      out.size.height};
  out.first_baseline = static_cast<double>(geom.first_baseline_px) / scale;
  out.last_baseline = static_cast<double>(geom.last_baseline_px) / scale;

  if (has_ink) {
    const double ix0 = (static_cast<double>(ink_x0) - shift_x_px) / scale;
    const double iy0 = static_cast<double>(ink_y0) / scale;
    const double ix1 = (static_cast<double>(ink_x1) - shift_x_px) / scale;
    const double iy1 = static_cast<double>(ink_y1) / scale;
    out.ink_bounds = Rectangle{ix0, iy0, (std::max)(0.0, ix1 - ix0), (std::max)(0.0, iy1 - iy0)};
    out.clip_margins = EdgeInsets{
        (std::max)(0.0, out.logical_bounds.y - out.ink_bounds.y),
        (std::max)(0.0, (out.ink_bounds.x + out.ink_bounds.width) -
                            (out.logical_bounds.x + out.logical_bounds.width)),
        (std::max)(0.0, (out.ink_bounds.y + out.ink_bounds.height) -
                            (out.logical_bounds.y + out.logical_bounds.height)),
        (std::max)(0.0, out.logical_bounds.x - out.ink_bounds.x),
    };
  } else {
    out.ink_bounds = Rectangle{out.logical_bounds.x, out.logical_bounds.y, 0.0, 0.0};
    out.clip_margins = EdgeInsets{0.0, 0.0, 0.0, 0.0};
  }
  return out;
}

TextLayoutMetrics MeasureWindowsDirectWriteTextRunsLayout(
    const std::vector<TextRun>& runs,
    const TextLayoutOptions& options,
    ViewBackend report_backend,
    bool preserve_horizontal_origin) {
  TextLayoutMetrics out{};
  IDWriteFactory* factory = GetDirectWriteFactory();
  if (!factory) {
    return out;
  }

  double scale = options.scale_factor;
  if (scale <= 0.0) {
    const HMONITOR primary = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    const double monitor_scale = primary ? GetScaleFactorForMonitor(primary) : 0.0;
    scale = monitor_scale > 0.0 ? monitor_scale : ScaleFor(nullptr);
  }
  if (scale <= 0.0) scale = 1.0;

  out.valid = true;
  out.backend = report_backend;
  out.scale_factor = scale;

  struct WideSpan {
    UINT32 start = 0;
    UINT32 length = 0;
    const TextRun* run = nullptr;
  };
  std::wstring combined;
  std::vector<WideSpan> spans;
  spans.reserve(runs.size());
  for (const auto& run : runs) {
    if (run.text.empty()) {
      continue;
    }
    const std::wstring w = StringToWString(run.text);
    if (w.empty()) {
      continue;
    }
    const UINT32 start = static_cast<UINT32>(combined.size());
    combined += w;
    spans.push_back(WideSpan{start, static_cast<UINT32>(w.size()), &run});
  }
  if (combined.empty()) {
    return out;
  }

  const std::wstring base_family = ResolveWindowsFontFamily(options.font_family);
  const FLOAT base_size = ResolveWindowsFontSizeDips(options.font_size);
  const int base_weight =
      options.font_weight > 0 ? (std::clamp)(options.font_weight, 100, 900) : 400;
  const bool wrap = options.max_width > 0.0 && options.line_limit != 1;
  const FLOAT max_w =
      wrap ? static_cast<FLOAT>(options.max_width) : (std::numeric_limits<float>::max)();
  const FLOAT max_h = (std::numeric_limits<float>::max)();

  IDWriteTextFormat* format = nullptr;
  const HRESULT fmt_hr = factory->CreateTextFormat(
      base_family.c_str(), nullptr, static_cast<DWRITE_FONT_WEIGHT>(base_weight),
      options.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
      DWRITE_FONT_STRETCH_NORMAL, base_size, UserDefaultLocaleNameCached().c_str(), &format);
  if (FAILED(fmt_hr) || !format) {
    return TextLayoutMetrics{};
  }
  format->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
  if (wrap) {
    DWRITE_TEXT_ALIGNMENT dw_align = DWRITE_TEXT_ALIGNMENT_LEADING;
    if (options.text_alignment == TextAlignment::Center) {
      dw_align = DWRITE_TEXT_ALIGNMENT_CENTER;
    } else if (options.text_alignment == TextAlignment::End) {
      dw_align = DWRITE_TEXT_ALIGNMENT_TRAILING;
    }
    format->SetTextAlignment(dw_align);
  }

  auto build_layout = [&](UINT32 char_len) -> IDWriteTextLayout* {
    IDWriteTextLayout* layout = nullptr;
    if (FAILED(factory->CreateTextLayout(combined.c_str(), char_len, format, max_w, max_h,
                                         &layout)) ||
        !layout) {
      return nullptr;
    }
    IDWriteTextLayout1* layout1 = nullptr;
    (void)layout->QueryInterface(__uuidof(IDWriteTextLayout1),
                                 reinterpret_cast<void**>(&layout1));
    for (const auto& sp : spans) {
      if (sp.start >= char_len) {
        break;
      }
      const UINT32 clipped_len = (std::min)(sp.length, char_len - sp.start);
      if (clipped_len == 0) {
        continue;
      }
      const DWRITE_TEXT_RANGE range{sp.start, clipped_len};
      const TextRun& tr = *sp.run;
      if (!tr.font_family.empty()) {
        const std::wstring run_family = ResolveWindowsFontFamily(tr.font_family);
        layout->SetFontFamilyName(run_family.c_str(), range);
      }
      if (tr.font_size > 0.0) {
        layout->SetFontSize(static_cast<FLOAT>(tr.font_size), range);
      }
      if (tr.font_weight > 0) {
        layout->SetFontWeight(
            static_cast<DWRITE_FONT_WEIGHT>((std::clamp)(tr.font_weight, 100, 900)), range);
      }
      if (tr.italic || options.italic) {
        layout->SetFontStyle(DWRITE_FONT_STYLE_ITALIC, range);
      }
      if (tr.underline) {
        layout->SetUnderline(TRUE, range);
      }
      if (tr.strikethrough) {
        layout->SetStrikethrough(TRUE, range);
      }
      const double eff_tracking = tr.tracking != 0.0 ? tr.tracking : options.tracking;
      if (layout1 && eff_tracking != 0.0) {
        layout1->SetCharacterSpacing(0.0f, static_cast<FLOAT>(eff_tracking), 0.0f, range);
      }
    }
    if (layout1) {
      layout1->Release();
    }
    return layout;
  };

  IDWriteTextLayout* layout = build_layout(static_cast<UINT32>(combined.size()));
  if (!layout) {
    format->Release();
    return TextLayoutMetrics{};
  }

  DWRITE_TEXT_METRICS dw_metrics = {};
  if (FAILED(layout->GetMetrics(&dw_metrics)) || dw_metrics.lineCount == 0) {
    layout->Release();
    format->Release();
    return TextLayoutMetrics{};
  }

  std::vector<DWRITE_LINE_METRICS> line_metrics(dw_metrics.lineCount);
  UINT32 actual_count = 0;
  if (FAILED(layout->GetLineMetrics(line_metrics.data(), dw_metrics.lineCount, &actual_count)) ||
      actual_count == 0) {
    layout->Release();
    format->Release();
    return TextLayoutMetrics{};
  }

  const UINT32 effective_lines =
      (options.line_limit > 0 && actual_count > static_cast<UINT32>(options.line_limit))
          ? static_cast<UINT32>(options.line_limit)
          : actual_count;

  if (effective_lines < actual_count) {
    UINT32 prefix_len = 0;
    for (UINT32 i = 0; i < effective_lines; ++i) {
      prefix_len += line_metrics[i].length;
    }
    if (effective_lines > 0 && prefix_len >= line_metrics[effective_lines - 1].newlineLength) {
      prefix_len -= line_metrics[effective_lines - 1].newlineLength;
    }
    if (prefix_len > 0 && prefix_len < combined.size()) {
      if (IDWriteTextLayout* sub = build_layout(prefix_len)) {
        DWRITE_TEXT_METRICS sub_metrics = {};
        if (SUCCEEDED(sub->GetMetrics(&sub_metrics))) {
          layout->Release();
          layout = sub;
          dw_metrics = sub_metrics;
        } else {
          sub->Release();
        }
      }
    }
  }

  const double width = dw_metrics.width > 0.0f
                           ? static_cast<double>(dw_metrics.width)
                           : static_cast<double>(dw_metrics.widthIncludingTrailingWhitespace);
  double first_baseline = static_cast<double>(line_metrics[0].baseline);
  double last_baseline = first_baseline;
  double total_height = 0.0;

  if (options.line_height > 0.0) {
    const double step = (std::max)(1.0, options.line_height + options.line_spacing);
    const double first_h = static_cast<double>(line_metrics[0].height);
    if (effective_lines == 1) {
      total_height = (std::max)(first_h, options.line_height);
      last_baseline = first_baseline;
    } else {
      last_baseline = first_baseline + static_cast<double>(effective_lines - 1) * step;
      total_height = first_h + static_cast<double>(effective_lines - 1) * step;
    }
  } else {
    double cur_top = 0.0;
    for (UINT32 i = 0; i < effective_lines; ++i) {
      const double lh = static_cast<double>(line_metrics[i].height);
      const double bl = static_cast<double>(line_metrics[i].baseline);
      if (i == 0) {
        first_baseline = cur_top + bl;
      }
      last_baseline = cur_top + bl;
      if (i + 1 < effective_lines) {
        cur_top += (std::max)(1.0, lh + options.line_spacing);
      } else {
        cur_top += lh;
      }
    }
    total_height = cur_top;
  }

  const double box_w = wrap ? options.max_width : (std::max)(1.0, width);
  const double raw_dw_h = (std::max)(1.0, static_cast<double>(dw_metrics.height));
  layout->SetMaxWidth(static_cast<FLOAT>(box_w));
  layout->SetMaxHeight(static_cast<FLOAT>(raw_dw_h));
  DWRITE_OVERHANG_METRICS overhang = {};
  const bool has_overhang = SUCCEEDED(layout->GetOverhangMetrics(&overhang));

  const double logical_left = static_cast<double>(dw_metrics.left);
  double aligned_x = preserve_horizontal_origin ? logical_left : 0.0;
  if (preserve_horizontal_origin && !wrap && options.max_width > 0.0) {
    if (options.text_alignment == TextAlignment::Center) {
      aligned_x = (options.max_width - width) * 0.5;
    } else if (options.text_alignment == TextAlignment::End) {
      aligned_x = options.max_width - width;
    } else {
      aligned_x = 0.0;
    }
  }
  const double shift_x = logical_left - aligned_x;

  out.line_count = static_cast<int>(effective_lines);
  out.size = Size{(std::max)(0.0, width), (std::max)(0.0, total_height)};
  out.logical_bounds = Rectangle{aligned_x, 0.0, out.size.width, out.size.height};
  out.first_baseline = first_baseline;
  out.last_baseline = last_baseline;

  if (has_overhang) {
    const double ink_left = -static_cast<double>(overhang.left) - shift_x;
    const double ink_top = -static_cast<double>(overhang.top);
    const double ink_right = box_w + static_cast<double>(overhang.right) - shift_x;
    const double extra_h = total_height - raw_dw_h;
    const double ink_bottom = raw_dw_h + static_cast<double>(overhang.bottom) + extra_h;
    out.ink_bounds = Rectangle{ink_left, ink_top, (std::max)(0.0, ink_right - ink_left),
                               (std::max)(0.0, ink_bottom - ink_top)};
    out.clip_margins = EdgeInsets{
        (std::max)(0.0, out.logical_bounds.y - out.ink_bounds.y),
        (std::max)(0.0, (out.ink_bounds.x + out.ink_bounds.width) -
                            (out.logical_bounds.x + out.logical_bounds.width)),
        (std::max)(0.0, (out.ink_bounds.y + out.ink_bounds.height) -
                            (out.logical_bounds.y + out.logical_bounds.height)),
        (std::max)(0.0, out.logical_bounds.x - out.ink_bounds.x),
    };
  } else {
    out.ink_bounds = out.logical_bounds;
    out.clip_margins = EdgeInsets{0.0, 0.0, 0.0, 0.0};
  }

  layout->Release();
  format->Release();
  return out;
}

TextLayoutMetrics View::Impl::MeasureNativeTextLayout(const std::string& text,
                                                      const TextLayoutOptions& options) {
  bool use_gdi = View::GetDefaultBackend() == ViewBackend::Native;
#ifdef NATIVEAPI_ENABLE_WINUI3
  use_gdi = use_gdi || XamlView::HasStartupFailed();
  if (!use_gdi) {
    TextLayoutMetrics xaml_metrics{};
    if (XamlView::MeasureTextLayout(text, options, &xaml_metrics)) {
      return xaml_metrics;
    }
  }
#endif
  std::vector<TextRun> runs;
  if (!text.empty()) {
    TextRun single;
    single.text = text;
    single.font_family = options.font_family;
    single.font_size = options.font_size;
    single.font_weight = options.font_weight;
    single.italic = options.italic;
    single.tracking = options.tracking;
    runs.push_back(std::move(single));
  }
  if (use_gdi) {
    return MeasureWin32GdiTextRunsLayout(nullptr, runs, options, options.max_width > 0.0);
  }
  return MeasureWindowsDirectWriteTextRunsLayout(runs, options, ViewBackend::WinUI3,
                                                 options.max_width > 0.0);
}

TextLayoutMetrics View::Impl::MeasureNativeTextRunsLayout(const std::vector<TextRun>& runs,
                                                          const TextLayoutOptions& options) {
  bool use_gdi = View::GetDefaultBackend() == ViewBackend::Native;
#ifdef NATIVEAPI_ENABLE_WINUI3
  use_gdi = use_gdi || XamlView::HasStartupFailed();
  if (!use_gdi) {
    TextLayoutMetrics xaml_metrics{};
    if (XamlView::MeasureTextRunsLayout(runs, options, &xaml_metrics)) {
      return xaml_metrics;
    }
  }
#endif
  if (use_gdi) {
    return MeasureWin32GdiTextRunsLayout(nullptr, runs, options, options.max_width > 0.0);
  }
  return MeasureWindowsDirectWriteTextRunsLayout(runs, options, ViewBackend::WinUI3,
                                                 options.max_width > 0.0);
}

namespace {

const wchar_t* const kWin32MeasureProbeClass = L"NativeApiWin32MeasureProbe";

struct Win32UxThemeMargins {
  int cxLeftWidth;
  int cxRightWidth;
  int cyTopHeight;
  int cyBottomHeight;
};

struct Win32UxThemeApi {
  using OpenThemeDataFn = HANDLE(WINAPI*)(HWND, LPCWSTR);
  using OpenThemeDataForDpiFn = HANDLE(WINAPI*)(HWND, LPCWSTR, UINT);
  using CloseThemeDataFn = HRESULT(WINAPI*)(HANDLE);
  using GetThemeBackgroundContentRectFn = HRESULT(WINAPI*)(HANDLE, HDC, int, int, LPCRECT, LPRECT);
  using GetThemeMarginsFn =
      HRESULT(WINAPI*)(HANDLE, HDC, int, int, int, LPCRECT, Win32UxThemeMargins*);
  using GetThemePartSizeFn = HRESULT(WINAPI*)(HANDLE, HDC, int, int, LPCRECT, int, SIZE*);

  HMODULE mod = nullptr;
  OpenThemeDataFn open_theme = nullptr;
  OpenThemeDataForDpiFn open_theme_dpi = nullptr;
  CloseThemeDataFn close_theme = nullptr;
  GetThemeBackgroundContentRectFn get_content_rect = nullptr;
  GetThemeMarginsFn get_margins = nullptr;
  GetThemePartSizeFn get_part_size = nullptr;

  static const Win32UxThemeApi& Get() {
    static const Win32UxThemeApi api = []() {
      Win32UxThemeApi a{};
      a.mod = LoadLibraryW(L"uxtheme.dll");
      if (a.mod) {
        a.open_theme = reinterpret_cast<OpenThemeDataFn>(GetProcAddress(a.mod, "OpenThemeData"));
        a.open_theme_dpi =
            reinterpret_cast<OpenThemeDataForDpiFn>(GetProcAddress(a.mod, "OpenThemeDataForDpi"));
        a.close_theme =
            reinterpret_cast<CloseThemeDataFn>(GetProcAddress(a.mod, "CloseThemeData"));
        a.get_content_rect = reinterpret_cast<GetThemeBackgroundContentRectFn>(
            GetProcAddress(a.mod, "GetThemeBackgroundContentRect"));
        a.get_margins =
            reinterpret_cast<GetThemeMarginsFn>(GetProcAddress(a.mod, "GetThemeMargins"));
        a.get_part_size =
            reinterpret_cast<GetThemePartSizeFn>(GetProcAddress(a.mod, "GetThemePartSize"));
      }
      return a;
    }();
    return api;
  }

  HANDLE OpenForDpi(HWND hwnd, LPCWSTR cls, UINT dpi) const {
    if (open_theme_dpi && dpi > 0) {
      if (HANDLE h = open_theme_dpi(hwnd, cls, dpi)) {
        return h;
      }
    }
    return open_theme ? open_theme(hwnd, cls) : nullptr;
  }
};

LOGFONTW QueryLiveSystemMessageLogFont() {
  NONCLIENTMETRICSW metrics = {};
  metrics.cbSize = sizeof(metrics);
  if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0)) {
    return metrics.lfMessageFont;
  }
  LOGFONTW fallback = {};
  GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(fallback), &fallback);
  return fallback;
}

LOGFONTW BuildLiveWindowsLogFont(const std::optional<std::string>& font_family,
                                 double font_size,
                                 int font_weight,
                                 bool italic,
                                 double scale) {
  LOGFONTW logfont = QueryLiveSystemMessageLogFont();
  const double safe_scale = scale > 0.0 ? scale : 1.0;
  if (font_size > 0.0) {
    logfont.lfHeight = -ToPixels(font_size, safe_scale);
  } else {
    const double sys_scale = ScaleFor(nullptr);
    logfont.lfHeight = static_cast<LONG>(std::lround(logfont.lfHeight * safe_scale / sys_scale));
  }
  if (font_weight > 0) {
    logfont.lfWeight = (std::clamp)(font_weight, 100, 900);
  }
  if (italic) {
    logfont.lfItalic = TRUE;
  }
  if (font_family && !font_family->empty() && *font_family != "system-ui") {
    std::wstring face;
    if (*font_family == "monospace" || *font_family == "ui-monospace") {
      face = L"Consolas";
    } else if (*font_family == "serif" || *font_family == "ui-serif") {
      face = L"Georgia";
    } else if (*font_family == "sans-serif") {
      face = L"Segoe UI";
    } else {
      face = StringToWString(*font_family);
    }
    if (!face.empty()) {
      wcsncpy_s(logfont.lfFaceName, LF_FACESIZE, face.c_str(), _TRUNCATE);
    }
  }
  return logfont;
}

struct Win32ControlMeasureCache {
  HWND host = nullptr;
  HWND button = nullptr;
  HWND checkbox = nullptr;
  HWND picker = nullptr;
  HFONT active_font = nullptr;

  ~Win32ControlMeasureCache() { Clear(); }

  void Clear() {
    auto clear_font_from = [](HWND h) {
      if (h && IsWindow(h)) {
        SendMessageW(h, WM_SETFONT, 0, FALSE);
      }
    };
    clear_font_from(button);
    clear_font_from(checkbox);
    clear_font_from(picker);
    if (active_font) {
      DeleteObject(active_font);
      active_font = nullptr;
    }
    if (host && IsWindow(host)) {
      DestroyWindow(host);
    }
    host = nullptr;
    button = nullptr;
    checkbox = nullptr;
    picker = nullptr;
  }

  bool EnsureHost(HWND ref_hwnd) {
    static bool registered = false;
    EnsureSimpleWindowClass(kWin32MeasureProbeClass, DefWindowProcW, registered);
    int x = -32000;
    int y = -32000;
    if (ref_hwnd && IsWindow(ref_hwnd)) {
      RECT rc{};
      if (GetWindowRect(ref_hwnd, &rc)) {
        x = rc.left;
        y = rc.top;
      }
    }
    if (!host || !IsWindow(host)) {
      Clear();
      host = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, kWin32MeasureProbeClass, L"",
                             WS_POPUP, x, y, 400, 200, nullptr, nullptr, GetModuleHandleW(nullptr),
                             nullptr);
      if (!host) {
        return false;
      }
    } else if (ref_hwnd && IsWindow(ref_hwnd)) {
      HMONITOR ref_mon = MonitorFromWindow(ref_hwnd, MONITOR_DEFAULTTONEAREST);
      HMONITOR host_mon = MonitorFromWindow(host, MONITOR_DEFAULTTONEAREST);
      if (ref_mon && ref_mon != host_mon) {
        SetWindowPos(host, nullptr, x, y, 400, 200,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE | SWP_HIDEWINDOW);
      }
    }
    return true;
  }

  HWND EnsureControl(ControlKind kind) {
    if (!host || !IsWindow(host)) {
      return nullptr;
    }
    EnsureCommonControls();
    if (kind == ControlKind::Button) {
      if (!button || !IsWindow(button)) {
        button = CreateWindowExW(0, L"BUTTON", L"",
                                 WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON | BS_NOTIFY, 0, 0, 0, 0,
                                 host, nullptr, GetModuleHandleW(nullptr), nullptr);
      }
      return button;
    }
    if (kind == ControlKind::Checkbox) {
      if (!checkbox || !IsWindow(checkbox)) {
        checkbox = CreateWindowExW(0, L"BUTTON", L"",
                                   WS_CHILD | WS_TABSTOP | BS_AUTOCHECKBOX | BS_NOTIFY, 0, 0, 0, 0,
                                   host, nullptr, GetModuleHandleW(nullptr), nullptr);
      }
      return checkbox;
    }
    if (kind == ControlKind::Picker) {
      if (!picker || !IsWindow(picker)) {
        picker = CreateWindowExW(0, WC_COMBOBOXW, L"",
                                 WS_CHILD | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0, 0, 0,
                                 host, nullptr, GetModuleHandleW(nullptr), nullptr);
      }
      return picker;
    }
    return nullptr;
  }

  HFONT ApplyFont(HWND target,
                  const ControlMeasureOptions& options,
                  double scale) {
    const std::optional<std::string> family_opt =
        options.font_family.empty() ? std::nullopt : std::optional<std::string>(options.font_family);
    const LOGFONTW lf =
        BuildLiveWindowsLogFont(family_opt, options.font_size, options.font_weight, options.italic,
                                scale);
    HFONT next = CreateFontIndirectW(&lf);
    if (!next) {
      return nullptr;
    }
    SendMessageW(target, WM_SETFONT, reinterpret_cast<WPARAM>(next), FALSE);
    if (active_font) {
      DeleteObject(active_font);
    }
    active_font = next;
    return active_font;
  }
};

Win32ControlMeasureCache& ThreadWin32ControlMeasureCache() {
  thread_local Win32ControlMeasureCache cache;
  return cache;
}

bool ComputeWin32Baseline(HWND hwnd,
                          HFONT font,
                          double scale,
                          double natural_height,
                          bool has_insets,
                          EdgeInsets insets,
                          double* out_baseline) {
  HDC hdc = GetDC(hwnd);
  if (!hdc) {
    return false;
  }
  HGDIOBJ prev = SelectObject(hdc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
  TEXTMETRICW tm{};
  const BOOL ok = GetTextMetricsW(hdc, &tm);
  if (prev) {
    SelectObject(hdc, prev);
  }
  ReleaseDC(hwnd, hdc);
  if (!ok || tm.tmHeight <= 0 || tm.tmAscent <= 0) {
    return false;
  }
  const double content_top = has_insets ? insets.top : 0.0;
  const double content_bottom = has_insets ? (natural_height - insets.bottom) : natural_height;
  const double content_h = (std::max)(0.0, content_bottom - content_top);
  const double text_h = static_cast<double>(tm.tmHeight) / scale;
  const double ascent = static_cast<double>(tm.tmAscent) / scale;
  const double baseline = content_top + (content_h - text_h) * 0.5 + ascent;
  if (!std::isfinite(baseline) || baseline <= 0.0 || baseline > natural_height + 0.5) {
    return false;
  }
  *out_baseline = (std::min)(baseline, natural_height);
  return true;
}

ControlMeasureResult MeasureWin32Control(HWND ref_hwnd,
                                         const ControlMeasureOptions& options,
                                         const std::vector<std::string>& items) {
  ControlMeasureResult result{};
  result.backend = ViewBackend::Native;
  const double scale = ScaleFor(ref_hwnd);
  result.scale_factor = scale;

  auto& cache = ThreadWin32ControlMeasureCache();
  if (!cache.EnsureHost(ref_hwnd)) {
    return result;
  }
  HWND hwnd = cache.EnsureControl(options.kind);
  if (!hwnd || !IsWindow(hwnd)) {
    return result;
  }

  HFONT hfont = cache.ApplyFont(hwnd, options, scale);
  const UINT dpi = static_cast<UINT>(std::lround(scale * 96.0));
  const auto& ux = Win32UxThemeApi::Get();

  if (options.kind == ControlKind::Button) {
    SetWindowTextUtf8(hwnd, options.text);
    SIZE ideal = {0, 0};
    int nat_w_px = 0;
    int nat_h_px = 0;
    if (SendMessageW(hwnd, BCM_GETIDEALSIZE, 0, reinterpret_cast<LPARAM>(&ideal)) &&
        ideal.cx > 0 && ideal.cy > 0) {
      nat_w_px = ideal.cx;
      nat_h_px = ideal.cy;
    } else {
      const SIZE text_sz = MeasureControlText(hwnd, hfont, StringToWString(options.text));
      nat_w_px = text_sz.cx + ToPixels(20.0, scale);
      nat_h_px =
          (std::max)(static_cast<int>(text_sz.cy) + ToPixels(12.0, scale), ToPixels(23.0, scale));
    }
    if (nat_w_px <= 0 && nat_h_px <= 0) {
      return result;
    }
    result.valid = true;
    result.natural_size = Size{nat_w_px / scale, nat_h_px / scale};

    RECT text_margin = {};
    const bool has_bcm_margin =
        SendMessageW(hwnd, BCM_GETTEXTMARGIN, 0, reinterpret_cast<LPARAM>(&text_margin)) != FALSE;
    HANDLE htheme = ux.OpenForDpi(hwnd, L"BUTTON", dpi);
    if (htheme) {
      if (ux.get_content_rect) {
        HDC hdc = GetDC(hwnd);
        RECT outer_rc = {0, 0, nat_w_px, nat_h_px};
        RECT content_rc = {};
        constexpr int kBpPushButton = 1;
        constexpr int kPbsNormal = 1;
        if (hdc &&
            SUCCEEDED(ux.get_content_rect(htheme, hdc, kBpPushButton, kPbsNormal, &outer_rc,
                                          &content_rc))) {
          const int left_px = content_rc.left + (has_bcm_margin ? text_margin.left : 0);
          const int top_px = content_rc.top + (has_bcm_margin ? text_margin.top : 0);
          const int right_px =
              (nat_w_px - content_rc.right) + (has_bcm_margin ? text_margin.right : 0);
          const int bottom_px =
              (nat_h_px - content_rc.bottom) + (has_bcm_margin ? text_margin.bottom : 0);
          if (left_px >= 0 && top_px >= 0 && right_px >= 0 && bottom_px >= 0 &&
              left_px + right_px <= nat_w_px && top_px + bottom_px <= nat_h_px) {
            result.has_content_insets = true;
            result.content_insets =
                EdgeInsets{top_px / scale, right_px / scale, bottom_px / scale, left_px / scale};
          }
        }
        if (hdc) {
          ReleaseDC(hwnd, hdc);
        }
      }
      if (ux.close_theme) {
        ux.close_theme(htheme);
      }
    }
    if (!result.has_content_insets && has_bcm_margin && text_margin.left >= 0 &&
        text_margin.top >= 0 && text_margin.right >= 0 && text_margin.bottom >= 0 &&
        text_margin.left + text_margin.right <= nat_w_px &&
        text_margin.top + text_margin.bottom <= nat_h_px) {
      result.has_content_insets = true;
      result.content_insets = EdgeInsets{text_margin.top / scale, text_margin.right / scale,
                                         text_margin.bottom / scale, text_margin.left / scale};
    }

    double baseline = -1.0;
    if (ComputeWin32Baseline(hwnd, hfont, scale, result.natural_size.height,
                             result.has_content_insets, result.content_insets, &baseline)) {
      result.has_baseline = true;
      result.baseline_from_top = baseline;
    }
    return result;
  }

  if (options.kind == ControlKind::Checkbox) {
    SetWindowTextUtf8(hwnd, options.text);
    SendMessageW(hwnd, BM_SETCHECK, options.checked ? BST_CHECKED : BST_UNCHECKED, 0);
    SIZE ideal = {0, 0};
    int nat_w_px = 0;
    int nat_h_px = 0;
    if (SendMessageW(hwnd, BCM_GETIDEALSIZE, 0, reinterpret_cast<LPARAM>(&ideal)) &&
        ideal.cx > 0 && ideal.cy > 0) {
      nat_w_px = ideal.cx;
      nat_h_px = ideal.cy;
    } else {
      const SIZE text_sz = MeasureControlText(hwnd, hfont, StringToWString(options.text));
      nat_w_px = text_sz.cx + ToPixels(20.0, scale);
      nat_h_px =
          (std::max)(static_cast<int>(text_sz.cy) + ToPixels(12.0, scale), ToPixels(23.0, scale));
    }
    if (nat_w_px <= 0 && nat_h_px <= 0) {
      return result;
    }
    result.valid = true;
    result.natural_size = Size{nat_w_px / scale, nat_h_px / scale};

    RECT text_margin = {};
    const bool has_bcm_margin =
        SendMessageW(hwnd, BCM_GETTEXTMARGIN, 0, reinterpret_cast<LPARAM>(&text_margin)) != FALSE;
    HANDLE htheme = ux.OpenForDpi(hwnd, L"BUTTON", dpi);
    if (htheme) {
      if (ux.get_part_size) {
        HDC hdc = GetDC(hwnd);
        SIZE glyph_sz = {0, 0};
        Win32UxThemeMargins margins = {};
        constexpr int kBpCheckBox = 3;
        const int cb_state = options.checked ? 5 /*CBS_CHECKEDNORMAL*/ : 1 /*CBS_UNCHECKEDNORMAL*/;
        constexpr int kTsTrue = 1;
        constexpr int kTmtContentMargins = 3602;
        if (hdc && SUCCEEDED(ux.get_part_size(htheme, hdc, kBpCheckBox, cb_state, nullptr, kTsTrue,
                                              &glyph_sz))) {
          const bool has_margins =
              ux.get_margins &&
              SUCCEEDED(ux.get_margins(htheme, hdc, kBpCheckBox, cb_state, kTmtContentMargins,
                                       nullptr, &margins));
          const int left_px = (std::min<int>)(
              nat_w_px, glyph_sz.cx + (has_margins ? margins.cxLeftWidth : 0) +
                            (has_bcm_margin ? text_margin.left : 0));
          const int right_px =
              (has_margins ? margins.cxRightWidth : 0) + (has_bcm_margin ? text_margin.right : 0);
          const int top_px =
              (has_margins ? margins.cyTopHeight : 0) + (has_bcm_margin ? text_margin.top : 0);
          const int bottom_px =
              (has_margins ? margins.cyBottomHeight : 0) + (has_bcm_margin ? text_margin.bottom : 0);
          if (left_px >= 0 && top_px >= 0 && right_px >= 0 && bottom_px >= 0 &&
              left_px + right_px <= nat_w_px && top_px + bottom_px <= nat_h_px) {
            result.has_content_insets = true;
            result.content_insets =
                EdgeInsets{top_px / scale, right_px / scale, bottom_px / scale, left_px / scale};
          }
        }
        if (hdc) {
          ReleaseDC(hwnd, hdc);
        }
      }
      if (ux.close_theme) {
        ux.close_theme(htheme);
      }
    }

    double baseline = -1.0;
    if (ComputeWin32Baseline(hwnd, hfont, scale, result.natural_size.height,
                             result.has_content_insets, result.content_insets, &baseline)) {
      result.has_baseline = true;
      result.baseline_from_top = baseline;
    }
    return result;
  }

  if (options.kind == ControlKind::Picker) {
    SendMessageW(hwnd, CB_RESETCONTENT, 0, 0);
    for (const auto& item : items) {
      const std::wstring wide = StringToWString(item);
      SendMessageW(hwnd, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide.c_str()));
    }
    SendMessageW(hwnd, CB_SETCURSEL, static_cast<WPARAM>(options.selected_index), 0);

    // Match View::Impl::GetNativeIntrinsicSize() for ViewKind::Picker.
    int max_text_px = ToPixels(48.0, scale);
    int text_h_px = FontLineHeight(hwnd, hfont);
    for (const auto& item : items) {
      if (!item.empty()) {
        const SIZE s = MeasureControlText(hwnd, hfont, StringToWString(item));
        if (s.cx > max_text_px) max_text_px = s.cx;
        if (s.cy > text_h_px) text_h_px = s.cy;
      }
    }
    const int nat_w_px = max_text_px + ToPixels(32.0, scale);
    const int nat_h_px = (std::max)(text_h_px + ToPixels(10.0, scale), ToPixels(24.0, scale));
    if (nat_w_px <= 0 && nat_h_px <= 0) {
      return result;
    }
    result.valid = true;
    result.natural_size = Size{nat_w_px / scale, nat_h_px / scale};

    SetWindowPos(hwnd, nullptr, 0, 0, nat_w_px, nat_h_px,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOREDRAW);
    COMBOBOXINFO cbi = {};
    cbi.cbSize = sizeof(cbi);
    if (GetComboBoxInfo(hwnd, &cbi)) {
      RECT client = {};
      GetClientRect(hwnd, &client);
      const int cw = client.right - client.left;
      const int ch = client.bottom - client.top;
      if (cw > 0 && ch > 0 && cbi.rcItem.right >= cbi.rcItem.left &&
          cbi.rcItem.bottom >= cbi.rcItem.top) {
        const int left_px = cbi.rcItem.left;
        const int top_px = cbi.rcItem.top;
        const int right_px = cw - cbi.rcItem.right;
        const int bottom_px = ch - cbi.rcItem.bottom;
        if (left_px >= 0 && top_px >= 0 && right_px >= 0 && bottom_px >= 0 &&
            left_px + right_px <= cw && top_px + bottom_px <= ch) {
          result.has_content_insets = true;
          result.content_insets =
              EdgeInsets{top_px / scale, right_px / scale, bottom_px / scale, left_px / scale};
        }
      }
    }

    double baseline = -1.0;
    if (ComputeWin32Baseline(hwnd, hfont, scale, result.natural_size.height,
                             result.has_content_insets, result.content_insets, &baseline)) {
      result.has_baseline = true;
      result.baseline_from_top = baseline;
    }
    return result;
  }

  return result;
}

}  // namespace

ControlMeasureResult View::Impl::MeasureNativeControl(const ControlMeasureOptions& options,
                                                      const std::vector<std::string>& items,
                                                      const std::shared_ptr<Window>& window) {
  HWND ref_hwnd = nullptr;
  if (window) {
    HWND candidate = static_cast<HWND>(window->GetNativeObject());
    if (candidate && IsWindow(candidate)) {
      ref_hwnd = candidate;
    }
  }

  ViewBackend target_backend = View::GetDefaultBackend();
  if (ref_hwnd) {
#ifdef NATIVEAPI_ENABLE_WINUI3
    if (XamlView::HasRootForWindow(ref_hwnd)) {
      target_backend = ViewBackend::WinUI3;
    } else
#endif
        if (GetPropW(ref_hwnd, kViewImplProperty) != nullptr) {
      target_backend = ViewBackend::Native;
    }
  }

#ifdef NATIVEAPI_ENABLE_WINUI3
  if (target_backend == ViewBackend::WinUI3) {
    if (XamlView::IsActive()) {
      ControlMeasureResult winui_result{};
      // WinUI 3 and Win32 remain strictly independent: when WinUI 3 is active,
      // never substitute classic Win32 metrics on failure.
      (void)XamlView::MeasureControl(ref_hwnd, options, items, &winui_result);
      return winui_result;
    }
    // Windows App Runtime failed to start on this thread, so View creates
    // Win32 controls; report ViewBackend::Native explicitly.
  }
#endif

  return MeasureWin32Control(ref_hwnd, options, items);
}

void View::Impl::ReleaseNativeControlMeasureResources() {
  ThreadWin32ControlMeasureCache().Clear();
#ifdef NATIVEAPI_ENABLE_WINUI3
  XamlView::ReleaseControlMeasureResources();
#endif
}

void View::Impl::EndNativeUpdates(bool redraw) {
  // A transaction must not send synchronous erase/paint work to other windows
  // while publishing geometry. Leave it to the final invalidation boundary.
  constexpr UINT flags =
      SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW | SWP_NOCOPYBITS | SWP_DEFERERASE | SWP_NOSIZE;
  // DeferWindowPos requires every entry in one batch to have the same parent.
  while (!native_updates->moves.empty()) {
    auto moves = std::move(native_updates->moves);
    native_updates->moves.clear();
    // Scrolling commonly translates one container. Avoid allocating groups and
    // an HDWP for that case; descendants retain their parent-local geometry.
    if (moves.size() == 1) {
      const auto& [hwnd, move] = *moves.begin();
      if (IsWindow(hwnd) && GetAncestor(hwnd, GA_PARENT) == move.parent) {
        if (redraw)
          DamageParent(hwnd, move.before, move.frame);
        SetWindowPos(hwnd, nullptr, move.frame.left, move.frame.top, 0, 0, flags);
      }
      continue;
    }
    std::unordered_map<HWND, std::vector<std::pair<HWND, RECT>>> groups;
    for (const auto& [hwnd, move] : moves) {
      if (IsWindow(hwnd) && GetAncestor(hwnd, GA_PARENT) == move.parent) {
        if (redraw)
          DamageParent(hwnd, move.before, move.frame);
        groups[move.parent].push_back({hwnd, move.frame});
      }
    }
    for (const auto& [parent, group] : groups) {
      auto batch = BeginDeferWindowPos(static_cast<int>(group.size()));
      for (const auto& [hwnd, frame] : group) {
        if (!batch)
          break;
        batch = DeferWindowPos(batch, hwnd, nullptr, frame.left, frame.top, 0, 0, flags);
      }
      if (!batch || !EndDeferWindowPos(batch)) {
        for (const auto& [hwnd, frame] : group)
          if (IsWindow(hwnd))
            SetWindowPos(hwnd, nullptr, frame.left, frame.top, 0, 0, flags);
      }
    }
  }
  native_updates->batching = false;
  auto damage = std::move(native_updates->damage);
  native_updates->damage.clear();
  for (const auto& [hwnd, rect] : damage) {
    if (redraw && IsWindow(hwnd))
      RedrawWindow(hwnd, &rect, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
  }
#ifndef NATIVEAPI_EXCLUDE_CANVAS_VIEW
  if (redraw) {
    detail::FlushPendingWin32Canvases();
  }
#endif
#ifdef NATIVEAPI_ENABLE_WINUI3
#ifndef NATIVEAPI_EXCLUDE_CANVAS_VIEW
  FlushPendingWinUI3Canvases();
#endif
  if (redraw) {
    XamlView::FlushRoots();
  }
#endif
}

void View::Impl::SetNativeFrame(Rectangle frame) {
  NATIVEAPI_VIEW_XAML(*this, SetFrame(frame))
  HWND hwnd = platform->hwnd;
  if (!hwnd || is_root) {
    return;
  }
  const double scale = ScaleFor(hwnd);
  RECT before = ParentFrame(hwnd);
  // Edge-snap [left, right) and [top, bottom) so adjacent views sharing a
  // logical edge share the exact same physical pixel boundary at 125%/150%/175%.
  const RECT after = ToPixelRect(frame, scale);
  const int x = after.left;
  const int y = after.top;
  const int width = after.right - after.left;
  const int height = after.bottom - after.top;
  if (EqualRect(&before, &after)) {
    CancelMove(hwnd);
    return;
  }
  const bool resized = before.right - before.left != width || before.bottom - before.top != height;
  if (BatchingViews()) {
    if (!resized) {
      // Damage only the geometry that is actually published. Intermediate
      // positions, cancelled moves and host-owned repaint need no region work.
      native_updates->moves[hwnd] = {GetAncestor(hwnd, GA_PARENT), after, before};
      return;
    }
    DamageParent(hwnd, before, after);
    CancelMove(hwnd);
  }
  // Sizes are needed by nested layout and native hit-region clients now.
  // Translations can wait until the whole batch is ready.
  SetWindowPos(hwnd, nullptr, x, y, width, height,
               SWP_NOZORDER | SWP_NOACTIVATE |
                   (BatchingViews() ? SWP_NOREDRAW | SWP_NOCOPYBITS | SWP_DEFERERASE : 0));
  if (platform->kind == ViewKind::ImageView &&
      (before.right - before.left != width || before.bottom - before.top != height)) {
    platform->RenderImage();
  }
  if (resized && platform->kind == ViewKind::Label && !BatchingViews() &&
      (line_limit > 0 || !text_runs.empty() || tracking != 0.0 || line_spacing != 0.0)) {
    if (background_color.a == 0) {
      InvalidateOpaqueAncestor(hwnd);
    } else {
      InvalidateRect(hwnd, nullptr, TRUE);
    }
  }
  if (resized && corner_radius > 0.0) {
    platform->UpdateCornerRegion();
  }
}

Rectangle View::Impl::GetNativeFrame() const {
  NATIVEAPI_VIEW_XAML(*this, GetFrame())
  HWND hwnd = platform->hwnd;
  if (!hwnd) {
    return Rectangle{0, 0, 0, 0};
  }
  const double scale = ScaleFor(hwnd);
  if (native_updates) {
    const auto pending = native_updates->moves.find(hwnd);
    if (pending != native_updates->moves.end()) {
      const auto& r = pending->second.frame;
      return Rectangle{r.left / scale, r.top / scale, (r.right - r.left) / scale,
                       (r.bottom - r.top) / scale};
    }
  }
  if (is_root) {
    RECT client = {};
    GetClientRect(hwnd, &client);
    return Rectangle{0, 0, (client.right - client.left) / scale,
                     (client.bottom - client.top) / scale};
  }
  RECT rect = {};
  GetWindowRect(hwnd, &rect);
  if (HWND parent = GetAncestor(hwnd, GA_PARENT)) {
    MapWindowPoints(nullptr, parent, reinterpret_cast<POINT*>(&rect), 2);
  }
  return Rectangle{rect.left / scale, rect.top / scale, (rect.right - rect.left) / scale,
                   (rect.bottom - rect.top) / scale};
}

Rectangle View::Impl::GetNativeBoundsInRoot(const Impl& root) const {
  NATIVEAPI_VIEW_XAML(*this, GetBoundsInRoot(root.platform ? root.platform->xaml.get() : nullptr))
  HWND hwnd = platform->hwnd;
  HWND root_hwnd = root.platform ? root.platform->hwnd : nullptr;
  if (!hwnd || !root_hwnd || !IsWindow(hwnd) || !IsWindow(root_hwnd)) {
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  }
  if (this == &root || hwnd == root_hwnd) {
    const Rectangle own = GetNativeFrame();
    return Rectangle{0.0, 0.0, own.width, own.height};
  }
  if (native_updates && !native_updates->moves.empty()) {
    const Impl* current = this;
    while (current && current != &root) {
      if (current->platform && current->platform->hwnd &&
          native_updates->moves.find(current->platform->hwnd) != native_updates->moves.end()) {
        return AccumulateBoundsInRoot(root);
      }
      auto parent_view = current->parent.lock();
      current = parent_view ? &ViewInternal::Of(*parent_view) : nullptr;
    }
  }
  RECT rect = {};
  if (!GetWindowRect(hwnd, &rect)) {
    return AccumulateBoundsInRoot(root);
  }
  MapWindowPoints(nullptr, root_hwnd, reinterpret_cast<POINT*>(&rect), 2);
  const double scale = ScaleFor(root_hwnd);
  return Rectangle{rect.left / scale, rect.top / scale, (rect.right - rect.left) / scale,
                   (rect.bottom - rect.top) / scale};
}

namespace {

bool IsWin32GenericFontFamily(const std::string& family) {
  return family.empty() || family == "system-ui" || family == "-apple-system" ||
         family == "BlinkMacSystemFont" || family == "sans-serif" || family == "ui-sans-serif" ||
         family == "monospace" || family == "ui-monospace" || family == "serif" ||
         family == "ui-serif";
}

bool AccumulateGdiLineInkPixels(HDC hdc,
                                const std::wstring& line_text,
                                int start_x_px,
                                int baseline_y_px,
                                int extra_px,
                                bool& has_ink,
                                int& min_x,
                                int& min_y,
                                int& max_x,
                                int& max_y) {
  if (line_text.empty()) {
    return true;
  }
  MAT2 identity{};
  identity.eM11.value = 1;
  identity.eM22.value = 1;
  int pen_x = start_x_px;
  bool any_measured = false;
  for (size_t i = 0; i < line_text.size(); ++i) {
    const wchar_t ch = line_text[i];
    if (ch == L'\r' || ch == L'\n') {
      continue;
    }
    if (ch == L'\t') {
      SIZE sp_sz{0, 0};
      if (GetTextExtentPoint32W(hdc, L"    ", 4, &sp_sz)) {
        pen_x += static_cast<int>(sp_sz.cx) + 4 * extra_px;
      }
      continue;
    }
    if (ch < 0x20) {
      continue;
    }
    if (ch >= 0xD800 && ch <= 0xDFFF) {
      // Surrogate pair (non-BMP): GDI GetGlyphOutlineW only accepts BMP code units.
      return false;
    }
    GLYPHMETRICS gm{};
    const DWORD res =
        GetGlyphOutlineW(hdc, static_cast<UINT>(ch), GGO_METRICS, &gm, 0, nullptr, &identity);
    if (res == GDI_ERROR) {
      return false;
    }
    if (gm.gmBlackBoxX > 0 && gm.gmBlackBoxY > 0) {
      const int gx0 = pen_x + gm.gmptGlyphOrigin.x;
      const int gy0 = baseline_y_px - gm.gmptGlyphOrigin.y;
      const int gx1 = gx0 + static_cast<int>(gm.gmBlackBoxX);
      const int gy1 = gy0 + static_cast<int>(gm.gmBlackBoxY);
      if (!has_ink) {
        min_x = gx0;
        min_y = gy0;
        max_x = gx1;
        max_y = gy1;
        has_ink = true;
      } else {
        min_x = (std::min)(min_x, gx0);
        min_y = (std::min)(min_y, gy0);
        max_x = (std::max)(max_x, gx1);
        max_y = (std::max)(max_y, gy1);
      }
      any_measured = true;
    }
    pen_x += gm.gmCellIncX + extra_px;
  }
  return any_measured || has_ink;
}

void PopulateWin32GdiTextDiagnostics(const ViewInternal::Impl& impl,
                                     HWND hwnd,
                                     double scale,
                                     ViewDiagnostics& diag) {
  auto& td = diag.text;
  td.is_text_control = true;
  td.available = true;
  td.is_secure = impl.secure;
  td.requested_font_family = impl.font_family.value_or("");

  HDC hdc = GetDC(hwnd);
  if (!hdc) {
    td.available = false;
    return;
  }
  HFONT hfont = impl.platform->font
                    ? impl.platform->font
                    : reinterpret_cast<HFONT>(SendMessageW(hwnd, WM_GETFONT, 0, 0));
  if (!hfont) {
    hfont = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
  }
  HGDIOBJ prev_font = SelectObject(hdc, hfont);
  const int prev_extra = GetTextCharacterExtra(hdc);

  wchar_t face_buf[LF_FACESIZE] = {};
  if (GetTextFaceW(hdc, LF_FACESIZE, face_buf) > 0 && face_buf[0] != L'\0') {
    td.actual_font_family = WStringToString(face_buf);
    td.has_actual_font_family = !td.actual_font_family.empty();
  }

  TEXTMETRICW tm{};
  const bool has_tm = GetTextMetricsW(hdc, &tm) != FALSE;
  if (has_tm && tm.tmWeight > 0) {
    td.actual_font_weight = static_cast<int>(tm.tmWeight);
    td.has_actual_font_weight = true;
  }

  LOGFONTW lf{};
  double font_px = 0.0;
  if (GetObjectW(hfont, sizeof(lf), &lf) > 0 && lf.lfHeight != 0) {
    if (lf.lfHeight < 0) {
      font_px = static_cast<double>(-lf.lfHeight);
    } else if (has_tm && tm.tmHeight > tm.tmInternalLeading) {
      font_px = static_cast<double>(tm.tmHeight - tm.tmInternalLeading);
    }
  } else if (has_tm && tm.tmHeight > tm.tmInternalLeading) {
    font_px = static_cast<double>(tm.tmHeight - tm.tmInternalLeading);
  }
  if (font_px > 0.0 && scale > 0.0) {
    td.actual_font_size = font_px / scale;
    td.has_actual_font_size = true;
  }

  if (!IsWin32GenericFontFamily(td.requested_font_family)) {
    const std::wstring req_wide = StringToWString(td.requested_font_family);
    td.has_font_fallback = true;
    td.is_font_fallback = !td.has_actual_font_family || _wcsicmp(req_wide.c_str(), face_buf) != 0;
  } else {
    td.has_font_fallback = true;
    td.is_font_fallback = false;
  }

  if (impl.secure) {
    SetTextCharacterExtra(hdc, prev_extra);
    if (prev_font) SelectObject(hdc, prev_font);
    ReleaseDC(hwnd, hdc);
    return;
  }

  RECT client{};
  GetClientRect(hwnd, &client);
  const int client_w_px = (std::max)(0, static_cast<int>(client.right - client.left));
  const int client_h_px = (std::max)(0, static_cast<int>(client.bottom - client.top));
  const double view_w = diag.actual_frame.width > 0.0 ? diag.actual_frame.width
                                                      : static_cast<double>(client_w_px) / scale;
  const double view_h = diag.actual_frame.height > 0.0 ? diag.actual_frame.height
                                                       : static_cast<double>(client_h_px) / scale;

  const std::wstring wide = WindowTextWide(hwnd);
  if (wide.empty()) {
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
    SetTextCharacterExtra(hdc, prev_extra);
    if (prev_font) SelectObject(hdc, prev_font);
    ReleaseDC(hwnd, hdc);
    return;
  }

  const int ascent_px = has_tm ? static_cast<int>(tm.tmAscent) : 0;
  const int line_h_px =
      has_tm ? (std::max)(1, static_cast<int>(tm.tmHeight + tm.tmExternalLeading)) : 1;
  const int edit_line_h_px = has_tm ? (std::max)(1, static_cast<int>(tm.tmHeight)) : 1;
  const int extra_px =
      (impl.platform->kind == ViewKind::Label && impl.tracking != 0.0)
          ? ToPixels(impl.tracking, scale)
          : 0;
  if (extra_px != 0) {
    SetTextCharacterExtra(hdc, extra_px);
  }

  struct GdiLineInfo {
    std::wstring text;
    int x_px = 0;
    int y_px = 0;
    int width_px = 0;
    int height_px = 0;
  };
  std::vector<GdiLineInfo> lines;
  bool truncated_by_limit = false;

  if (impl.platform->kind == ViewKind::TextField) {
    RECT edit_rc{};
    SendMessageW(hwnd, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&edit_rc));
    if (edit_rc.right <= edit_rc.left || edit_rc.bottom <= edit_rc.top) {
      edit_rc = client;
    }
    const int total_lines = (std::max)(1, static_cast<int>(SendMessageW(hwnd, EM_GETLINECOUNT, 0, 0)));
    const int first_vis =
        impl.multiline ? static_cast<int>(SendMessageW(hwnd, EM_GETFIRSTVISIBLELINE, 0, 0)) : 0;
    lines.reserve(static_cast<size_t>(total_lines));
    for (int i = 0; i < total_lines; ++i) {
      const int char_idx = static_cast<int>(SendMessageW(hwnd, EM_LINEINDEX, i, 0));
      const int len = char_idx >= 0 ? static_cast<int>(SendMessageW(hwnd, EM_LINELENGTH, char_idx, 0))
                                    : 0;
      std::wstring line_str;
      if (len > 0) {
        std::vector<wchar_t> buf(static_cast<size_t>(len) + 2, L'\0');
        *reinterpret_cast<WORD*>(buf.data()) = static_cast<WORD>((std::min)(len + 1, 0xFFFF));
        const int copied = static_cast<int>(
            SendMessageW(hwnd, EM_GETLINE, i, reinterpret_cast<LPARAM>(buf.data())));
        if (copied > 0) {
          line_str.assign(buf.data(), static_cast<size_t>(copied));
        }
      }
      SIZE sz{0, edit_line_h_px};
      if (!line_str.empty()) {
        GetTextExtentPoint32W(hdc, line_str.c_str(), static_cast<int>(line_str.size()), &sz);
      }
      int x = edit_rc.left;
      const int avail_w = (std::max)(0, static_cast<int>(edit_rc.right - edit_rc.left));
      if (impl.text_alignment == TextAlignment::Center) {
        x = edit_rc.left + (std::max)(0, (avail_w - static_cast<int>(sz.cx)) / 2);
      } else if (impl.text_alignment == TextAlignment::End) {
        x = edit_rc.right - static_cast<int>(sz.cx);
      }
      const int y = edit_rc.top + (i - first_vis) * edit_line_h_px;
      lines.push_back(GdiLineInfo{std::move(line_str), x, y, static_cast<int>(sz.cx), edit_line_h_px});
    }
  } else if (impl.platform->kind == ViewKind::Button) {
    SIZE sz{0, line_h_px};
    GetTextExtentPoint32W(hdc, wide.c_str(), static_cast<int>(wide.size()), &sz);
    const int x = (std::max)(0, (client_w_px - static_cast<int>(sz.cx)) / 2);
    const int y = (std::max)(0, (client_h_px - static_cast<int>(sz.cy)) / 2);
    lines.push_back(GdiLineInfo{wide, x, y, static_cast<int>(sz.cx),
                                (std::max)(line_h_px, static_cast<int>(sz.cy))});
  } else {
    // Label: wrap into lines matching Win32 STATIC / LabelPaintSubclassProc.
    const int avail_w = client_w_px;
    const int spacing_px = impl.line_spacing != 0.0 ? ToPixels(impl.line_spacing, scale) : 0;
    auto measure_w = [&](const std::wstring& s) -> int {
      if (s.empty()) return 0;
      SIZE sz{0, 0};
      GetTextExtentPoint32W(hdc, s.c_str(), static_cast<int>(s.size()), &sz);
      return static_cast<int>(sz.cx);
    };

    if (impl.line_limit == 1) {
      std::wstring first_para;
      for (wchar_t ch : wide) {
        if (ch == L'\r' || ch == L'\n') {
          truncated_by_limit = true;
          break;
        }
        first_para.push_back(ch);
      }
      const int w = measure_w(first_para);
      if (avail_w > 0 && w > avail_w) {
        truncated_by_limit = true;
      }
      int x = 0;
      if (impl.text_alignment == TextAlignment::Center) {
        x = (std::max)(0, (avail_w - w) / 2);
      } else if (impl.text_alignment == TextAlignment::End) {
        x = avail_w - w;
      }
      lines.push_back(GdiLineInfo{std::move(first_para), x, 0, w, line_h_px});
    } else {
      struct RawLine {
        std::wstring text;
        int width = 0;
      };
      std::vector<RawLine> wrapped;
      wrapped.emplace_back();
      size_t i = 0;
      while (i < wide.size()) {
        if (wide[i] == L'\r') {
          ++i;
          continue;
        }
        if (wide[i] == L'\n') {
          wrapped.emplace_back();
          ++i;
          continue;
        }
        const bool is_space = (wide[i] == L' ' || wide[i] == L'\t');
        size_t j = i + 1;
        while (j < wide.size() && wide[j] != L'\r' && wide[j] != L'\n' &&
               ((wide[j] == L' ' || wide[j] == L'\t') == is_space)) {
          ++j;
        }
        const std::wstring tok = wide.substr(i, j - i);
        const int tok_w = measure_w(tok);
        if (avail_w > 0 && !wrapped.back().text.empty() && !is_space &&
            wrapped.back().width + tok_w > avail_w) {
          wrapped.emplace_back();
        }
        if (wrapped.back().text.empty() && is_space && wrapped.size() > 1) {
          i = j;
          continue;
        }
        wrapped.back().text += tok;
        wrapped.back().width += tok_w;
        i = j;
      }
      if (impl.line_limit > 0 && wrapped.size() > static_cast<size_t>(impl.line_limit)) {
        wrapped.resize(static_cast<size_t>(impl.line_limit));
        truncated_by_limit = true;
      }
      int y = 0;
      lines.reserve(wrapped.size());
      for (auto& rl : wrapped) {
        int x = 0;
        if (impl.text_alignment == TextAlignment::Center) {
          x = (std::max)(0, (avail_w - rl.width) / 2);
        } else if (impl.text_alignment == TextAlignment::End) {
          x = avail_w - rl.width;
        }
        lines.push_back(GdiLineInfo{std::move(rl.text), x, y, rl.width, line_h_px});
        y += line_h_px + spacing_px;
      }
    }
  }

  td.has_line_count = true;
  td.line_count = static_cast<int>(lines.size());

  if (!lines.empty() && has_tm) {
    td.has_baselines = true;
    td.first_baseline = static_cast<double>(lines.front().y_px + ascent_px) / scale;
    td.last_baseline = static_cast<double>(lines.back().y_px + ascent_px) / scale;
  }

  if (!lines.empty()) {
    int lmin_x = lines.front().x_px;
    int lmin_y = lines.front().y_px;
    int lmax_x = lines.front().x_px + lines.front().width_px;
    int lmax_y = lines.front().y_px + lines.front().height_px;
    bool ink_ok = has_tm;
    bool has_ink = false;
    int imin_x = 0, imin_y = 0, imax_x = 0, imax_y = 0;
    for (const auto& ln : lines) {
      lmin_x = (std::min)(lmin_x, ln.x_px);
      lmin_y = (std::min)(lmin_y, ln.y_px);
      lmax_x = (std::max)(lmax_x, ln.x_px + ln.width_px);
      lmax_y = (std::max)(lmax_y, ln.y_px + ln.height_px);
      if (ink_ok && !ln.text.empty()) {
        if (!AccumulateGdiLineInkPixels(hdc, ln.text, ln.x_px, ln.y_px + ascent_px, extra_px,
                                        has_ink, imin_x, imin_y, imax_x, imax_y)) {
          ink_ok = false;
        }
      }
    }
    td.has_layout_bounds = true;
    td.layout_bounds = Rectangle{
        static_cast<double>(lmin_x) / scale,
        static_cast<double>(lmin_y) / scale,
        (std::max)(0.0, static_cast<double>(lmax_x - lmin_x) / scale),
        (std::max)(0.0, static_cast<double>(lmax_y - lmin_y) / scale),
    };
    if (ink_ok && has_ink) {
      td.has_ink_bounds = true;
      td.ink_bounds = Rectangle{
          static_cast<double>(imin_x) / scale,
          static_cast<double>(imin_y) / scale,
          (std::max)(0.0, static_cast<double>(imax_x - imin_x) / scale),
          (std::max)(0.0, static_cast<double>(imax_y - imin_y) / scale),
      };
    }
  }

  const bool overflows_h =
      (view_w > 0.0) &&
      ((td.has_layout_bounds &&
        (td.layout_bounds.x + td.layout_bounds.width > view_w + 0.5 ||
         td.layout_bounds.x < -0.5)) ||
       (td.has_ink_bounds &&
        (td.ink_bounds.x + td.ink_bounds.width > view_w + 0.5 || td.ink_bounds.x < -0.5)));
  const bool overflows_v =
      (view_h > 0.0) &&
      ((td.has_layout_bounds &&
        (td.layout_bounds.y + td.layout_bounds.height > view_h + 0.5 ||
         td.layout_bounds.y < -0.5)) ||
       (td.has_ink_bounds &&
        (td.ink_bounds.y + td.ink_bounds.height > view_h + 0.5 || td.ink_bounds.y < -0.5)));

  diag.has_content_overflow = true;
  diag.overflows_horizontally = overflows_h;
  diag.overflows_vertically = overflows_v;
  diag.clipped_by_self_overflow = overflows_h || overflows_v;

  td.has_truncation = true;
  td.is_truncated = truncated_by_limit || overflows_h || overflows_v;

  SetTextCharacterExtra(hdc, prev_extra);
  if (prev_font) SelectObject(hdc, prev_font);
  ReleaseDC(hwnd, hdc);
}

}  // namespace

ViewDiagnostics View::Impl::GetNativeDiagnostics() const {
  NATIVEAPI_VIEW_XAML(*this, GetDiagnostics())
  ViewDiagnostics diag{};
  FillSharedDiagnosticsBase(diag);
  diag.backend_name = "Win32/GDI";

  HWND hwnd = platform ? platform->hwnd : nullptr;
  if (!hwnd || !IsWindow(hwnd)) {
    diag.valid = false;
    FinalizeDiagnostics(diag);
    return diag;
  }

  diag.valid = true;
  HWND host_hwnd = WindowMessageDispatcher::GetInstance().GetHostWindow();
  HWND root_hwnd = GetAncestor(hwnd, GA_ROOT);
  diag.mounted = (root_hwnd != nullptr && root_hwnd != host_hwnd && IsWindow(root_hwnd));

  const double scale = ScaleFor(diag.mounted ? root_hwnd : hwnd);
  if (diag.mounted && scale > 0.0 && std::isfinite(scale)) {
    diag.has_window_scale_factor = true;
    diag.window_scale_factor = scale;
  }

  bool eff_visible = true;
  if (is_root) {
    eff_visible = visible;
  } else {
    for (HWND cur = hwnd; cur != nullptr && cur != root_hwnd && cur != host_hwnd;
         cur = GetAncestor(cur, GA_PARENT)) {
      if ((GetWindowLongPtrW(cur, GWL_STYLE) & WS_VISIBLE) == 0) {
        eff_visible = false;
        break;
      }
    }
  }
  diag.is_visible = eff_visible;

  diag.actual_frame = GetNativeFrame();
  diag.has_actual_frame = true;

  if (diag.mounted) {
    if (is_root || hwnd == root_hwnd) {
      diag.bounds_in_root = Rectangle{0.0, 0.0, diag.actual_frame.width, diag.actual_frame.height};
    } else {
      RECT rc{};
      if (GetWindowRect(hwnd, &rc)) {
        MapWindowPoints(nullptr, root_hwnd, reinterpret_cast<POINT*>(&rc), 2);
        diag.bounds_in_root = Rectangle{
            static_cast<double>(rc.left) / scale,
            static_cast<double>(rc.top) / scale,
            (std::max)(0.0, static_cast<double>(rc.right - rc.left) / scale),
            (std::max)(0.0, static_cast<double>(rc.bottom - rc.top) / scale),
        };
      } else {
        diag.bounds_in_root =
            Rectangle{0.0, 0.0, diag.actual_frame.width, diag.actual_frame.height};
      }
    }
    diag.has_bounds_in_root = true;

    for (HWND cur = GetAncestor(hwnd, GA_PARENT); cur != nullptr && cur != host_hwnd;
         cur = GetAncestor(cur, GA_PARENT)) {
      RECT client{};
      if (GetClientRect(cur, &client)) {
        MapWindowPoints(cur, root_hwnd, reinterpret_cast<POINT*>(&client), 2);
        const Rectangle cur_rect{
            static_cast<double>(client.left) / scale,
            static_cast<double>(client.top) / scale,
            (std::max)(0.0, static_cast<double>(client.right - client.left) / scale),
            (std::max)(0.0, static_cast<double>(client.bottom - client.top) / scale),
        };
        const bool is_scroll = GetPropW(cur, kViewWheelScrollableProperty) != nullptr;
        if (is_scroll) {
          diag.inside_scroll_viewport = true;
          ++diag.scroll_viewport_depth;
          if (!diag.has_scroll_viewport_bounds) {
            diag.scroll_viewport_bounds_in_root = cur_rect;
            diag.has_scroll_viewport_bounds = true;
          } else {
            diag.scroll_viewport_bounds_in_root =
                IntersectRectangles(diag.scroll_viewport_bounds_in_root, cur_rect);
          }
        } else {
          if (!diag.has_parent_clip_bounds) {
            diag.parent_clip_bounds_in_root = cur_rect;
            diag.has_parent_clip_bounds = true;
          } else {
            diag.parent_clip_bounds_in_root =
                IntersectRectangles(diag.parent_clip_bounds_in_root, cur_rect);
          }
        }
      }
      if (cur == root_hwnd) {
        break;
      }
    }
  } else {
    diag.bounds_in_root = Rectangle{0.0, 0.0, diag.actual_frame.width, diag.actual_frame.height};
    diag.has_bounds_in_root = true;
  }

  if (diag.has_bounds_in_root) {
    if (diag.has_parent_clip_bounds) {
      diag.clipped_by_parent = IsRectClippedBy(diag.bounds_in_root, diag.parent_clip_bounds_in_root);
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

  const bool is_text_button = (platform->kind == ViewKind::Button &&
                               GetPropW(hwnd, kViewToggleSwitchProperty) == nullptr);
  if (platform->kind == ViewKind::Label || platform->kind == ViewKind::TextField || is_text_button) {
    PopulateWin32GdiTextDiagnostics(*this, hwnd, scale, diag);
  }

  FinalizeDiagnostics(diag);
  return diag;
}

Size View::Impl::GetNativeIntrinsicSize() const {
  NATIVEAPI_VIEW_XAML(*this, GetIntrinsicSize())
  HWND hwnd = platform->hwnd;
  if (!hwnd) {
    return Size{0, 0};
  }
  const double scale = ScaleFor(hwnd);
  switch (platform->kind) {
    case ViewKind::Label: {
      if (!text_runs.empty() || tracking != 0.0 || line_height > 0.0 || line_spacing != 0.0 ||
          line_limit > 0) {
        return MeasureCustomLabelIntrinsic(hwnd, this, scale);
      }
      const SIZE text = MeasureControlText(hwnd, platform->font, WindowTextWide(hwnd));
      // A little room so glyph overhang is not clipped at the edges.
      return Size{(text.cx + 4) / scale, (text.cy + 2) / scale};
    }
    case ViewKind::Toggle:
      return Size{36.0, 20.0};
    case ViewKind::Checkbox:
    case ViewKind::Button: {
      if (GetPropW(hwnd, kViewToggleSwitchProperty) != nullptr) {
        return Size{36.0, 20.0};
      }
      SIZE ideal = {0, 0};
      if (SendMessageW(hwnd, BCM_GETIDEALSIZE, 0, reinterpret_cast<LPARAM>(&ideal)) &&
          ideal.cx > 0 && ideal.cy > 0) {
        return Size{ideal.cx / scale, ideal.cy / scale};
      }
      // Without comctl32 v6: the text plus the classic push-button margins.
      const SIZE text = MeasureControlText(hwnd, platform->font, WindowTextWide(hwnd));
      const int width = text.cx + ToPixels(20.0, scale);
      const int height =
          (std::max)(static_cast<int>(text.cy) + ToPixels(12.0, scale), ToPixels(23.0, scale));
      return Size{width / scale, height / scale};
    }
    case ViewKind::TextField: {
      // No intrinsic width, like an editable field elsewhere; the height fits
      // the font (one line, or the lines it holds when multi-line) plus the
      // border and the control's inner margin.
      int lines = 1;
      if (multiline) {
        const std::wstring text = WindowTextWide(hwnd);
        lines = 1 + static_cast<int>(std::count(text.begin(), text.end(), L'\n'));
      }
      const int height =
          lines * FontLineHeight(hwnd, platform->font) + ToPixels(bordered ? 8.0 : 2.0, scale);
      return Size{0, height / scale};
    }
    case ViewKind::ImageView:
      return image ? image->GetSize() : Size{0, 0};
    case ViewKind::Slider:
      return Size{120.0, 24.0};
    case ViewKind::ProgressBar:
      return Size{120.0, 14.0};
    case ViewKind::Separator: {
      const LONG_PTR static_type = GetWindowLongPtrW(hwnd, GWL_STYLE) & SS_TYPEMASK;
      return static_type == SS_ETCHEDVERT ? Size{1.0, 0.0} : Size{0.0, 1.0};
    }
    case ViewKind::Picker: {
      const int count = static_cast<int>(SendMessageW(hwnd, CB_GETCOUNT, 0, 0));
      int max_text_px = ToPixels(48.0, scale);
      int text_h_px = FontLineHeight(hwnd, platform->font);
      for (int i = 0; i < count; ++i) {
        const int len = static_cast<int>(SendMessageW(hwnd, CB_GETLBTEXTLEN, i, 0));
        if (len > 0) {
          std::wstring item(static_cast<size_t>(len) + 1, L'\0');
          SendMessageW(hwnd, CB_GETLBTEXT, i, reinterpret_cast<LPARAM>(&item[0]));
          item.resize(static_cast<size_t>(len));
          const SIZE s = MeasureControlText(hwnd, platform->font, item);
          if (s.cx > max_text_px) max_text_px = s.cx;
          if (s.cy > text_h_px) text_h_px = s.cy;
        }
      }
      const int w = max_text_px + ToPixels(32.0, scale);
      const int h = (std::max)(text_h_px + ToPixels(10.0, scale), ToPixels(24.0, scale));
      return Size{w / scale, h / scale};
    }
    case ViewKind::Container:
    default:
      return Size{0, 0};
  }
}

void View::Impl::AddNativeSubview(Impl& child, size_t index) {
  NATIVEAPI_VIEW_XAML(*this,
                      AddSubview(child.platform ? child.platform->xaml.get() : nullptr, index))
  HWND hwnd = platform->hwnd;
  HWND child_hwnd = child.platform ? child.platform->hwnd : nullptr;
  if (!hwnd || !child_hwnd) {
    return;
  }
  const double old_scale = ScaleFor(child_hwnd);
  CancelMove(child_hwnd);
  SetParent(child_hwnd, hwnd);
  // Index 0 is the bottom. `subviews` already holds the child at `index`, so
  // the entry after it is the one it goes directly underneath.
  HWND insert_after = HWND_TOP;
  if (index == 0) {
    insert_after = HWND_BOTTOM;
  } else if (index + 1 < subviews.size()) {
    const auto& above = subviews[index + 1];
    if (above && above->pimpl_ && above->pimpl_->platform && above->pimpl_->platform->hwnd) {
      insert_after = above->pimpl_->platform->hwnd;
    }
  }
  SetWindowPos(child_hwnd, insert_after, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | (BatchingViews() ? SWP_NOREDRAW : 0));
  detail::NotifyWin32BackgroundTreeChanged();
  child.SetNativeVisible(child.visible);
  // Re-apply fonts, borders, corner regions, and rendered images when the
  // monitor DPI actually changed. For already-sized layered children at the
  // same DPI, refresh only their surface.
  if (std::fabs(ScaleFor(child_hwnd) - old_scale) > 1e-4) {
    child.InvalidateTreeForScaleChange();
    child.platform->RefreshFontsRecursive();
  } else if (child.owned) {
    RECT rc = {};
    if (GetClientRect(child_hwnd, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
      if (child.platform->kind == ViewKind::Canvas && IsWindow(child_hwnd)) {
        SendMessageW(child_hwnd, kMsgRefreshLayered, 0, 0);
      } else if (child.platform->kind == ViewKind::ImageView && child.image) {
        child.platform->RenderImage();
      }
    }
  }
  child.platform->HookParent();
  if (child.tooltip) {
    child.platform->DestroyTooltip();
    child.SetNativeTooltip(child.tooltip);
  }
}

void View::Impl::RemoveNativeSubview(Impl& child) {
  NATIVEAPI_VIEW_XAML(*this, RemoveSubview(child.platform ? child.platform->xaml.get() : nullptr))
  HWND child_hwnd = child.platform ? child.platform->hwnd : nullptr;
  if (!child_hwnd || !platform->hwnd || GetAncestor(child_hwnd, GA_PARENT) != platform->hwnd) {
    return;
  }
  child.platform->UnhookParent();
  child.platform->DestroyTooltip();
  CancelMove(child_hwnd);
  InvalidateOpaqueAncestor(child_hwnd);
  child.SetNativeVisible(false);
  // Back under the hidden host, where it was created, until it is added again.
  SetParent(child_hwnd, WindowMessageDispatcher::GetInstance().GetHostWindow());
  detail::NotifyWin32BackgroundTreeChanged();
}

void View::Impl::SetNativeVisible(bool is_visible) {
  NATIVEAPI_VIEW_XAML(*this, SetVisible(is_visible))
  HWND hwnd = platform->hwnd;
  if (!hwnd || is_root) {
    return;
  }
  if (((GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE) != 0) == is_visible)
    return;
  if (BatchingViews()) {
    const auto frame = ParentFrame(hwnd);
    DamageParent(hwnd, frame, frame);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW |
                     SWP_DEFERERASE | (is_visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
  } else {
    if (!is_visible) {
      InvalidateOpaqueAncestor(hwnd);
    }
    ShowWindow(hwnd, is_visible ? SW_SHOWNA : SW_HIDE);
  }
}

void View::Impl::SetNativeEnabled(bool is_enabled) {
  NATIVEAPI_VIEW_XAML(*this, SetEnabled(is_enabled))
  HWND hwnd = platform->hwnd;
  if (!hwnd || is_root) {
    return;
  }
  EnableWindow(hwnd, is_enabled ? TRUE : FALSE);
}

bool View::Impl::IsNativeEnabled() const {
  NATIVEAPI_VIEW_XAML(*this, IsEnabled())
  HWND hwnd = platform->hwnd;
  if (!hwnd) {
    return true;
  }
  return IsWindowEnabled(hwnd) != FALSE;
}

void View::Impl::SetNativeBackgroundColor(Color color) {
  NATIVEAPI_VIEW_XAML(*this, SetBackgroundColor(color))
  HWND hwnd = platform->hwnd;
  if (!hwnd) {
    return;
  }
  if (platform->kind == ViewKind::Container) {
    // Only a container of the library's own class paints from the property;
    // a wrapped window keeps Window::SetBackgroundColor's colour.
    if (!IsContainerClass(hwnd)) {
      return;
    }
    const bool opaque_surface = GetPropW(hwnd, kViewOpaqueSurfaceProperty) != nullptr;
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (color.a == 0) {
      RemovePropW(hwnd, kViewBackgroundProperty);
      detail::NotifyWin32BackgroundTreeChanged();
      if (!opaque_surface && !(ex & WS_EX_TRANSPARENT)) {
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_TRANSPARENT);
      }
      InvalidateOpaqueAncestor(hwnd);
    } else {
      SetPropW(hwnd, kViewBackgroundProperty, reinterpret_cast<HANDLE>(EncodeArgbColor(color)));
      detail::NotifyWin32BackgroundTreeChanged();
      if (ex & WS_EX_TRANSPARENT) {
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex & ~WS_EX_TRANSPARENT);
      }
    }
  } else if (platform->kind == ViewKind::Canvas) {
    SendMessageW(hwnd, kMsgRefreshLayered, 0, 0);
    return;
  } else if (platform->kind == ViewKind::ImageView) {
    platform->RenderImage();
    return;
  } else if (platform->kind == ViewKind::Label) {
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (color.a == 0 && !(ex & WS_EX_TRANSPARENT)) {
      SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_TRANSPARENT);
    } else if (color.a != 0 && (ex & WS_EX_TRANSPARENT)) {
      SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex & ~WS_EX_TRANSPARENT);
    }
    InvalidateOpaqueAncestor(hwnd);
    return;
  }
  // The controls read `background_color` on their next WM_CTLCOLOR*; the
  // children of a container show through to it.
  RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

void View::Impl::SetNativeBorder(Color color, double width) {
  NATIVEAPI_VIEW_XAML(*this, SetBorder(color, width))
  HWND hwnd = platform->hwnd;
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  if (platform->kind == ViewKind::Canvas) {
    SendMessageW(hwnd, kMsgRefreshLayered, 0, 0);
    return;
  }
  if (platform->kind != ViewKind::Container || !IsContainerClass(hwnd)) {
    return;
  }
  if (width <= 0.0 || color.a == 0) {
    RemovePropW(hwnd, kViewBorderColorProperty);
    RemovePropW(hwnd, kViewBorderWidthProperty);
  } else {
    const int px = (std::max)(1, ToPixels(width, ScaleFor(hwnd)));
    SetPropW(hwnd, kViewBorderColorProperty, reinterpret_cast<HANDLE>(EncodeArgbColor(color)));
    SetPropW(hwnd, kViewBorderWidthProperty,
             reinterpret_cast<HANDLE>(static_cast<uintptr_t>(px)));
  }
  InvalidateOpaqueAncestor(hwnd);
}

void View::Impl::SetNativeCornerRadius(double radius) {
  NATIVEAPI_VIEW_XAML(*this, SetCornerRadius(radius))
  HWND hwnd = platform->hwnd;
  if (hwnd && IsWindow(hwnd) && platform->kind == ViewKind::Canvas) {
    SendMessageW(hwnd, kMsgRefreshLayered, 0, 0);
    return;
  }
  platform->UpdateCornerRegion();
  if (hwnd && IsWindow(hwnd)) {
    InvalidateOpaqueAncestor(hwnd);
  }
}

void View::Impl::SetNativeOpacity(double value) {
  NATIVEAPI_VIEW_XAML(*this, SetOpacity(value))
  HWND hwnd = platform->hwnd;
  if (!hwnd || !IsWindow(hwnd) || is_root) {
    return;
  }
  // Layered surfaces driven by UpdateLayeredWindow must never call
  // SetLayeredWindowAttributes; instead re-upload with SourceConstantAlpha.
  if (platform->kind == ViewKind::Canvas) {
    SendMessageW(hwnd, kMsgRefreshLayered, 0, 0);
    return;
  }
  if (platform->kind == ViewKind::ImageView) {
    platform->RenderImage();
    return;
  }
  const LONG_PTR ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
  if (value >= 1.0) {
    if (ex_style & WS_EX_LAYERED) {
      SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex_style & ~WS_EX_LAYERED);
      InvalidateRect(hwnd, nullptr, TRUE);
    }
    return;
  }
  if (!(ex_style & WS_EX_LAYERED)) {
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex_style | WS_EX_LAYERED);
  }
  const auto alpha = static_cast<BYTE>((std::clamp)(std::lround(value * 255.0), 0L, 255L));
  SetLayeredWindowAttributes(hwnd, 0, alpha, LWA_ALPHA);
}

void View::Impl::SetNativeClipToBounds(bool is_clip_to_bounds) {
  NATIVEAPI_VIEW_XAML(*this, SetClipToBounds(is_clip_to_bounds))
  // Win32 child HWNDs are always clipped to their parent's client rectangle;
  // keep WS_CLIPCHILDREN intact so containers never overpaint their children.
  // CanvasView repaints its GDI+ surface to toggle rounded-corner clipping.
  if (platform->hwnd && IsWindow(platform->hwnd) && platform->kind == ViewKind::Canvas) {
    SendMessageW(platform->hwnd, kMsgRefreshLayered, 0, 0);
  }
  (void)is_clip_to_bounds;
}

void View::Impl::SetNativeHitTestVisible(bool is_hit_test_visible) {
  NATIVEAPI_VIEW_XAML(*this, SetHitTestVisible(is_hit_test_visible))
  platform->UpdateInputSubclass();
}

void View::Impl::SetNativeCursor(ViewCursor cursor) {
  NATIVEAPI_VIEW_XAML(*this, SetCursor(cursor))
  platform->UpdateInputSubclass();
  HWND hwnd = platform->hwnd;
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  POINT pt{};
  if (!GetCursorPos(&pt)) {
    return;
  }
  HWND under = WindowFromPoint(pt);
  if (!under || !IsWindow(under)) {
    return;
  }
  DWORD under_pid = 0;
  GetWindowThreadProcessId(under, &under_pid);
  if (under_pid == GetCurrentProcessId() &&
      GetAncestor(under, GA_ROOT) == GetAncestor(hwnd, GA_ROOT)) {
    SendMessageW(under, WM_SETCURSOR, reinterpret_cast<WPARAM>(under),
                 MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
  }
}

void View::Impl::SetNativeInactiveHoverEnabled(bool) {}

void View::Impl::SetNativeShadow(bool enabled,
                                 Color color,
                                 double radius,
                                 double offset_x,
                                 double offset_y) {
  NATIVEAPI_VIEW_XAML(*this, SetShadow(enabled, color, radius, offset_x, offset_y))
}

void View::Impl::SetNativeTransform(double sx, double sy, double deg) {
  NATIVEAPI_VIEW_XAML(*this, SetTransform(sx, sy, deg))
}

void View::Impl::SetNativeTooltip(const std::optional<std::string>& tooltip) {
  NATIVEAPI_VIEW_XAML(*this, SetTooltip(tooltip))
  HWND hwnd = platform->hwnd;
  if (!hwnd) {
    return;
  }
  if (!tooltip) {
    platform->DestroyTooltip();
    return;
  }
  EnsureCommonControls();
  std::wstring text = StringToWString(*tooltip);
  TOOLINFOW info = {};
  info.cbSize = TTTOOLINFOW_V2_SIZE;
  info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
  info.hwnd = hwnd;
  info.uId = reinterpret_cast<UINT_PTR>(hwnd);
  info.lpszText = &text[0];
  if (!platform->tooltip_hwnd) {
    platform->tooltip_hwnd = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                                             WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT,
                                             CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, hwnd,
                                             nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!platform->tooltip_hwnd) {
      return;
    }
    SendMessageW(platform->tooltip_hwnd, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&info));
  } else {
    SendMessageW(platform->tooltip_hwnd, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&info));
  }
}

void View::Impl::SetNativeAccessibilityLabel(const std::optional<std::string>& label) {
  NATIVEAPI_VIEW_XAML(*this, SetAccessibilityLabel(label))
  ApplyHwndAccessibleName(platform->hwnd, platform->has_acc_name, label);
}

void View::Impl::NativeFocus() {
  NATIVEAPI_VIEW_XAML(*this, Focus())
  HWND hwnd = platform->hwnd;
  if (!hwnd || is_root || !IsWindow(hwnd) || !IsWindowEnabled(hwnd) || !IsWindowVisible(hwnd)) {
    return;
  }
  if (IsInteractiveNativeControl(platform->kind)) {
    SetFocus(hwnd);
  }
}

void View::Impl::NativeBlur() {
  NATIVEAPI_VIEW_XAML(*this, Blur())
  HWND hwnd = platform->hwnd;
  if (!hwnd || !IsNativeFocused()) {
    return;
  }
  SetFocus(GetAncestor(hwnd, GA_ROOT));
}

bool View::Impl::IsNativeFocused() const {
  NATIVEAPI_VIEW_XAML(*this, IsFocused())
  HWND hwnd = platform->hwnd;
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  HWND focused = GetFocus();
  if (!focused) {
    return false;
  }
  if (focused == hwnd) {
    return true;
  }
  if (platform->kind == ViewKind::Picker) {
    if (IsChild(hwnd, focused)) {
      return true;
    }
    COMBOBOXINFO cbi = {};
    cbi.cbSize = sizeof(cbi);
    if (GetComboBoxInfo(hwnd, &cbi) && (focused == cbi.hwndItem || focused == cbi.hwndList)) {
      return true;
    }
  }
  return false;
}

ViewInteractionState View::Impl::GetNativeInteractionState() const {
  NATIVEAPI_VIEW_XAML(*this, GetInteractionState())
  ViewInteractionState state{};
  HWND hwnd = platform ? platform->hwnd : nullptr;
  if (!hwnd || !IsWindow(hwnd)) {
    return state;
  }

  HWND host = WindowMessageDispatcher::GetInstance().GetHostWindow();
  HWND top = GetAncestor(hwnd, GA_ROOT);
  const bool attached = top && top != host && IsWindow(top);
  const bool win_focused = attached && GetForegroundWindow() == top;
  state.window_focused = win_focused ? ViewStateValue::Active : ViewStateValue::Inactive;

  const bool enabled = IsWindowEnabled(hwnd) != FALSE;
  const bool visible_ok = IsWindowVisible(hwnd) != FALSE;
  const bool can_interact = attached && visible_ok && enabled && hit_test_visible;
  const ViewKind kind = platform->kind;
  const bool is_interactive = IsInteractiveNativeControl(kind);

  state.disabled = enabled ? ViewStateValue::Inactive : ViewStateValue::Active;

  if (is_interactive) {
    state.focused =
        (can_interact && IsNativeFocused()) ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.focused = ViewStateValue::NotApplicable;
  }

  const bool hover_applicable = is_interactive || kind == ViewKind::Container;
  if (hover_applicable) {
    state.hovered = (can_interact && !platform->suppress_stale_transient &&
                     platform->pointer_inside)
                        ? ViewStateValue::Active
                        : ViewStateValue::Inactive;
  } else {
    state.hovered = ViewStateValue::NotApplicable;
  }

  switch (kind) {
    case ViewKind::Button:
    case ViewKind::Checkbox:
    case ViewKind::Toggle: {
      const bool pushed =
          can_interact && !platform->suppress_stale_transient &&
          ((SendMessageW(hwnd, BM_GETSTATE, 0, 0) & BST_PUSHED) != 0);
      state.pressed = pushed ? ViewStateValue::Active : ViewStateValue::Inactive;
      break;
    }
    case ViewKind::Picker:
      // Classic Win32 ComboBox (CBS_DROPDOWNLIST) has no BM_GETSTATE-equivalent
      // control-level pressed state; report Unsupported rather than estimating.
      state.pressed = ViewStateValue::Unsupported;
      break;
    default:
      state.pressed = ViewStateValue::NotApplicable;
      break;
  }

  if (kind == ViewKind::Checkbox || kind == ViewKind::Toggle) {
    const bool checked = SendMessageW(hwnd, BM_GETCHECK, 0, 0) == BST_CHECKED;
    state.checked = checked ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.checked = ViewStateValue::NotApplicable;
  }

  if (kind == ViewKind::Picker) {
    const LRESULT cur = SendMessageW(hwnd, CB_GETCURSEL, 0, 0);
    state.selected = (cur != CB_ERR) ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.selected = ViewStateValue::NotApplicable;
  }

  return state;
}

void View::Impl::ResetNativeTransientInteractionState() {
  NATIVEAPI_VIEW_XAML(*this, ResetTransientInteractionState())
  if (!platform) {
    return;
  }
  platform->pointer_inside = false;
  if (platform->pointer_captured && platform->hwnd && GetCapture() == platform->hwnd) {
    ReleaseCapture();
  }
  platform->pointer_captured = false;
}

void View::Impl::SyncNativeWindowObservation() {
  NATIVEAPI_VIEW_XAML(*this, SyncWindowObservation())
  if (platform) {
    platform->UpdateWindowActivateHook();
  }
}

void View::Impl::StartNativeListening() {
  NATIVEAPI_VIEW_XAML(*this, StartListening())
  platform->listening = true;
  platform->HookParent();
  platform->Subclass();
  platform->UpdateInputSubclass();
}

void View::Impl::StopNativeListening() {
  NATIVEAPI_VIEW_XAML(*this, StopListening())
  platform->listening = false;
  platform->UpdateInputSubclass();
  auto& dispatcher = WindowMessageDispatcher::GetInstance();
  if (platform->command_handler_id) {
    dispatcher.UnregisterHandler(platform->command_handler_id);
    platform->command_handler_id = 0;
  }
  if (platform->host_command_handler_id) {
    dispatcher.UnregisterHandler(platform->host_command_handler_id);
    platform->host_command_handler_id = 0;
  }
  if (!owned) {
    platform->Unsubclass();
  }
}

void View::Impl::ObserveNativeResize(bool observe) {
  NATIVEAPI_VIEW_XAML(*this, ObserveResize(observe))
  HWND hwnd = platform->hwnd;
  if (!hwnd) {
    return;
  }
  auto& dispatcher = WindowMessageDispatcher::GetInstance();
  if (observe && !platform->resize_handler_id) {
    Impl* self = this;
    platform->resize_handler_id = dispatcher.RegisterHandler(
        hwnd, {WM_SIZE, WM_DPICHANGED},
        [self](HWND, UINT msg, WPARAM, LPARAM) -> std::optional<LRESULT> {
          if (msg == WM_SIZE) {
            self->OnNativeResized();
          } else if (msg == WM_DPICHANGED) {
            InvalidateScreenLayoutCache();
            detail::InvalidateViewTextMetricsCache();
            // Fonts, borders, corner regions, images, and canvases are in pixels
            // of the old monitor; refresh them and re-quantize the full tree from
            // stored logical frames so frame 1 at the new DPI is exact.
            if (self->platform) {
              self->platform->RefreshFontsRecursive();
            }
            self->OnNativeScaleChanged();
          }
          return std::nullopt;
        });
  } else if (!observe && platform->resize_handler_id) {
    dispatcher.UnregisterHandler(platform->resize_handler_id);
    platform->resize_handler_id = 0;
  }
}

bool View::IsSupported() {
  return true;
}

namespace {
// WinUI 3 is the default where it is compiled in, as for menus.
std::atomic<ViewBackend> g_default_backend{
#ifdef NATIVEAPI_ENABLE_WINUI3
    ViewBackend::WinUI3
#else
    ViewBackend::Native
#endif
};
}  // namespace

bool View::IsBackendSupported(ViewBackend backend) {
  if (backend == ViewBackend::Native) {
    return true;
  }
#ifdef NATIVEAPI_ENABLE_WINUI3
  return backend == ViewBackend::WinUI3;
#else
  return false;
#endif
}

bool View::SetDefaultBackend(ViewBackend backend) {
  if (!IsBackendSupported(backend)) {
    return false;
  }
  const bool is_winui3 = (backend == ViewBackend::WinUI3);
  detail::SetWinUI3FontBackendActive(is_winui3);
  if (g_default_backend.exchange(backend) != backend) {
    detail::InvalidateViewTextMetricsCache();
  }
  return true;
}

ViewBackend View::GetDefaultBackend() {
  return g_default_backend;
}

namespace {

ViewFeatureSupport QueryWin32PartialCaptureSupport() {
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
  uint64_t token = static_cast<uint64_t>(GetCurrentThreadId()) << 4;
  if (IsMainThreadDispatchSupported()) {
    token |= 1ULL;
  }
  if (backend == ViewBackend::WinUI3) {
    // Encode runtime state (-1, 0, 1) as (1, 2, 3) in bits 1..2.
    const int rt = XamlView::GetRuntimeState();
    const uint64_t encoded = rt < 0 ? 1ULL : (rt == 0 ? 2ULL : 3ULL);
    token |= (encoded << 1);
  }
  return token;
}

ViewFeatureSupport View::Impl::QueryNativeBackendFeatureSupport(ViewBackend backend,
                                                                ViewFeature feature) {
  if (backend == ViewBackend::WinUI3) {
#ifdef NATIVEAPI_ENABLE_WINUI3
    return XamlView::QueryBackendFeatureSupport(feature);
#else
    return ViewFeatureSupport::Unavailable;
#endif
  }
  if (backend != ViewBackend::Native) {
    return ViewFeatureSupport::Unavailable;
  }
  // Classic Win32 / GDI path (strictly independent of WinUI 3).
  switch (feature) {
    case ViewFeature::FixedLineHeight:
      return ViewFeatureSupport::StoredOnly;
    case ViewFeature::TextTruncation:
      return ViewFeatureSupport::Approximate;
    case ViewFeature::FontWeightResolution:
      return ViewFeatureSupport::Approximate;
    case ViewFeature::RoundedCornerClipping:
      return ViewFeatureSupport::Approximate;
    case ViewFeature::Antialiasing:
      return EnsureGdiPlusStarted() ? ViewFeatureSupport::Approximate
                                    : ViewFeatureSupport::Unavailable;
    case ViewFeature::PartialCapture:
      return QueryWin32PartialCaptureSupport();
    case ViewFeature::FrameNotification:
      return ViewFeatureSupport::Approximate;
  }
  return ViewFeatureSupport::Unknown;
}

ViewFeatureSupport View::Impl::QueryNativeFeatureSupport(ViewFeature feature) const {
  NATIVEAPI_VIEW_XAML(*this, QueryFeatureSupport(feature))
  if (feature == ViewFeature::PartialCapture) {
    return QueryWin32PartialCaptureSupport();
  }
  HWND hwnd = platform ? platform->hwnd : nullptr;
  if (!hwnd || !IsWindow(hwnd)) {
    return feature == ViewFeature::FrameNotification ? ViewFeatureSupport::Unavailable
                                                     : ViewFeatureSupport::Unknown;
  }
  switch (feature) {
    case ViewFeature::RoundedCornerClipping:
      // UpdateCornerRegion() only applies CreateRoundRectRgn to NativeApiView containers.
      return (platform->kind == ViewKind::Container && IsContainerClass(hwnd))
                 ? ViewFeatureSupport::Approximate
                 : ViewFeatureSupport::StoredOnly;
    case ViewFeature::Antialiasing:
      if (!EnsureGdiPlusStarted()) {
        return ViewFeatureSupport::Unavailable;
      }
      if (is_canvas || platform->kind == ViewKind::Canvas) {
        return ViewFeatureSupport::Native;
      }
      return ViewFeatureSupport::Approximate;
    case ViewFeature::FrameNotification:
      return GetWindowThreadProcessId(hwnd, nullptr) == GetCurrentThreadId()
                 ? ViewFeatureSupport::Approximate
                 : ViewFeatureSupport::Unavailable;
    default:
      return View::GetBackendFeatureSupport(ViewBackend::Native, feature);
  }
}

#ifndef NATIVEAPI_ENABLE_WINUI3
// Without the WinUI 3 backend no XamlView is ever made; these keep the
// Platform member linkable.
struct XamlView::State {};
bool XamlView::IsActive() {
  return false;
}
int XamlView::GetRuntimeState() {
  return -1;
}
ViewFeatureSupport XamlView::QueryBackendFeatureSupport(ViewFeature) {
  return ViewFeatureSupport::Unavailable;
}
ViewFeatureSupport XamlView::QueryFeatureSupport(ViewFeature) const {
  return ViewFeatureSupport::Unavailable;
}
void XamlView::FlushRoots() {}
void XamlView::SyncWindowBackground(void*, Color) {}
void XamlView::SyncWindowBrightness(void*) {}
void XamlView::SyncAllWindowBrightnesses() {}
bool XamlView::HasRootForWindow(void*) {
  return false;
}
bool XamlView::MeasureControl(void*,
                              const ControlMeasureOptions&,
                              const std::vector<std::string>&,
                              ControlMeasureResult*) {
  return false;
}
void XamlView::ReleaseControlMeasureResources() {}
void* XamlView::CreateControl(ViewKind, const std::string&) {
  return nullptr;
}
ViewInteractionState XamlView::GetInteractionState() const {
  return ViewInteractionState{};
}
void XamlView::ResetTransientInteractionState() {}
void XamlView::SyncWindowObservation() {}
bool XamlView::IsMountedForCapture() const {
  return false;
}
ViewCaptureStatus XamlView::ResolveCaptureInfo(const ViewCaptureOptions&,
                                               bool,
                                               WinUI3ViewCaptureInfo&,
                                               std::string& out_error) const {
  out_error = "WinUI 3 backend is not enabled in this build";
  return ViewCaptureStatus::Unsupported;
}
void XamlView::CaptureDirectSnapshot(
    const ViewCaptureOptions&,
    bool,
    std::shared_ptr<std::atomic<bool>>,
    std::function<void(std::function<void()>)>,
    std::function<void(ViewCaptureResult)> finish) {
  if (finish) {
    ViewCaptureResult result;
    result.status = ViewCaptureStatus::Unsupported;
    result.method = ViewCaptureMethod::DirectSnapshot;
    result.view_backend = ViewBackend::WinUI3;
    result.error_message = "WinUI 3 backend is not enabled in this build";
    finish(std::move(result));
  }
}
XamlView::~XamlView() = default;
#endif

// ---------------------------------------------------------------------------
// Window::GetContentView
// ---------------------------------------------------------------------------

std::shared_ptr<View> Window::GetContentView() const {
  void* native = GetNativeObject();
  if (!native || !IsWindow(static_cast<HWND>(native))) {
    return nullptr;
  }
  return ContentViewFor(native);
}

}  // namespace nativeapi
