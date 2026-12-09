// CanvasView on Windows: GDI+ custom painting (and WinUI 3 XAML Path / WriteableBitmap
// when NATIVEAPI_ENABLE_WINUI3 is enabled).

#include "../../canvas_view.h"

// clang-format off
#include <windows.h>
#include <algorithm>
using std::max;
using std::min;
#include <gdiplus.h>
// clang-format on
#undef GetCurrentTime

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "view_internal_windows.h"

#ifdef NATIVEAPI_ENABLE_WINUI3
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.h>
#endif

namespace nativeapi {

namespace {

const wchar_t* const kCanvasWindowClass = L"NativeApiCanvasView";

struct GdiPlusGuard {
  ULONG_PTR token = 0;
  bool started = false;
  GdiPlusGuard() {
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok) {
      started = true;
    }
  }
  ~GdiPlusGuard() {
    if (started) {
      Gdiplus::GdiplusShutdown(token);
    }
  }
};

void EnsureGdiPlus() {
  static GdiPlusGuard guard;
  (void)guard;
}

Gdiplus::Color ToGdipColor(Color c) {
  return Gdiplus::Color(c.a, c.r, c.g, c.b);
}

void BuildGdipPath(Gdiplus::GraphicsPath& path,
                   const std::vector<PathCommand>& commands,
                   float width_px,
                   float height_px,
                   float scale) {
  if (commands.empty()) {
    path.AddRectangle(Gdiplus::RectF(0.0f, 0.0f, width_px, height_px));
    return;
  }
  float cur_x = 0.0f;
  float cur_y = 0.0f;
  bool has_current = false;
  for (const auto& cmd : commands) {
    switch (cmd.op) {
      case 0:  // Move
        path.StartFigure();
        cur_x = static_cast<float>(cmd.x1) * scale;
        cur_y = static_cast<float>(cmd.y1) * scale;
        has_current = true;
        break;
      case 1: {  // Line
        const float tx = static_cast<float>(cmd.x1) * scale;
        const float ty = static_cast<float>(cmd.y1) * scale;
        if (!has_current) {
          path.StartFigure();
          has_current = true;
        } else {
          path.AddLine(cur_x, cur_y, tx, ty);
        }
        cur_x = tx;
        cur_y = ty;
        break;
      }
      case 2: {  // Cubic
        const float x1 = static_cast<float>(cmd.x1) * scale;
        const float y1 = static_cast<float>(cmd.y1) * scale;
        const float x2 = static_cast<float>(cmd.x2) * scale;
        const float y2 = static_cast<float>(cmd.y2) * scale;
        const float x3 = static_cast<float>(cmd.x3) * scale;
        const float y3 = static_cast<float>(cmd.y3) * scale;
        if (!has_current) {
          path.StartFigure();
          has_current = true;
        }
        path.AddBezier(cur_x, cur_y, x1, y1, x2, y2, x3, y3);
        cur_x = x3;
        cur_y = y3;
        break;
      }
      case 3:  // Close
        if (has_current) {
          path.CloseFigure();
        }
        break;
      default:
        break;
    }
  }
}

struct CanvasWin32Host {
  CanvasView* owner = nullptr;
  ViewInternal::Impl* impl = nullptr;
  void (*paint_fn)(CanvasView*, HDC, int, int, double) = nullptr;
#ifdef NATIVEAPI_ENABLE_WINUI3
  winrt::Microsoft::UI::Xaml::Controls::Grid xaml_root{nullptr};
  winrt::Microsoft::UI::Xaml::Shapes::Path xaml_path{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Image xaml_image{nullptr};
  winrt::event_token size_changed_token{};
#endif
};

LRESULT CALLBACK CanvasWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  auto* host = reinterpret_cast<CanvasWin32Host*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg) {
    case WM_ERASEBKGND:
      return 1;
    case WM_NCHITTEST:
      if (host && host->impl && !host->impl->hit_test_visible) {
        return HTTRANSPARENT;
      }
      return HTCLIENT;
    case WM_PAINT: {
      PAINTSTRUCT ps{};
      HDC hdc = BeginPaint(hwnd, &ps);
      RECT rc{};
      GetClientRect(hwnd, &rc);
      const int w = rc.right - rc.left;
      const int h = rc.bottom - rc.top;
      if (host && host->owner && host->paint_fn && w > 0 && h > 0) {
        host->paint_fn(host->owner, hdc, w, h, ScaleFor(hwnd));
      }
      EndPaint(hwnd, &ps);
      return 0;
    }
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

void EnsureCanvasClass() {
  static bool registered = false;
  if (registered) {
    return;
  }
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = CanvasWndProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW, whatever UNICODE says
  wc.lpszClassName = kCanvasWindowClass;
  RegisterClassExW(&wc);
  registered = true;
}

#ifdef NATIVEAPI_ENABLE_WINUI3
winrt::Windows::UI::Color ToWinUIColor(Color c) {
  return winrt::Windows::UI::Color{c.a, c.r, c.g, c.b};
}

winrt::Microsoft::UI::Xaml::Media::PathGeometry BuildWinUIGeometry(
    const std::vector<PathCommand>& commands,
    bool even_odd,
    double width,
    double height) {
  namespace M = winrt::Microsoft::UI::Xaml::Media;
  using winrt::Windows::Foundation::Point;

  M::PathGeometry geom;
  geom.FillRule(even_odd ? M::FillRule::EvenOdd : M::FillRule::Nonzero);
  if (commands.empty()) {
    M::PathFigure fig;
    fig.StartPoint(Point{0.0f, 0.0f});
    fig.IsClosed(true);
    fig.IsFilled(true);
    M::LineSegment l1;
    l1.Point(Point{static_cast<float>(width), 0.0f});
    M::LineSegment l2;
    l2.Point(Point{static_cast<float>(width), static_cast<float>(height)});
    M::LineSegment l3;
    l3.Point(Point{0.0f, static_cast<float>(height)});
    fig.Segments().Append(l1);
    fig.Segments().Append(l2);
    fig.Segments().Append(l3);
    geom.Figures().Append(fig);
    return geom;
  }

  M::PathFigure current{nullptr};
  for (const auto& cmd : commands) {
    switch (cmd.op) {
      case 0: {  // Move
        current = M::PathFigure{};
        current.StartPoint(Point{static_cast<float>(cmd.x1), static_cast<float>(cmd.y1)});
        current.IsFilled(true);
        geom.Figures().Append(current);
        break;
      }
      case 1: {  // Line
        if (!current) {
          current = M::PathFigure{};
          current.StartPoint(Point{static_cast<float>(cmd.x1), static_cast<float>(cmd.y1)});
          current.IsFilled(true);
          geom.Figures().Append(current);
        } else {
          M::LineSegment seg;
          seg.Point(Point{static_cast<float>(cmd.x1), static_cast<float>(cmd.y1)});
          current.Segments().Append(seg);
        }
        break;
      }
      case 2: {  // Cubic
        if (!current) {
          current = M::PathFigure{};
          current.StartPoint(Point{0.0f, 0.0f});
          current.IsFilled(true);
          geom.Figures().Append(current);
        }
        M::BezierSegment seg;
        seg.Point1(Point{static_cast<float>(cmd.x1), static_cast<float>(cmd.y1)});
        seg.Point2(Point{static_cast<float>(cmd.x2), static_cast<float>(cmd.y2)});
        seg.Point3(Point{static_cast<float>(cmd.x3), static_cast<float>(cmd.y3)});
        current.Segments().Append(seg);
        break;
      }
      case 3:  // Close
        if (current) {
          current.IsClosed(true);
        }
        break;
      default:
        break;
    }
  }
  return geom;
}
#endif

}  // namespace

View::NativeControl CanvasView::CreateNativeCanvas() {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (XamlView::IsActive()) {
    try {
      winrt::Microsoft::UI::Xaml::Controls::Grid root;
      winrt::Windows::Foundation::IInspectable boxed = root;
      void* raw = winrt::detach_abi(boxed);
      return ViewInternal::NativeControl{raw};
    } catch (...) {
    }
  }
#endif
  EnsureGdiPlus();
  EnsureCanvasClass();
  HWND hwnd = CreateWindowExW(0, kCanvasWindowClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                              0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr),
                              nullptr);
  return ViewInternal::NativeControl{hwnd};
}

void CanvasView::AttachNativeCanvas() {
  auto& impl = ViewInternal::Of(*this);
  auto* host = new CanvasWin32Host();
  host->owner = this;
  host->impl = &impl;
  host->paint_fn = [](CanvasView* self, HDC hdc, int width_px, int height_px, double scale) {
    if (!self || !self->state_) {
      return;
    }
    const auto& s = *self->state_;
    EnsureGdiPlus();
    Gdiplus::Bitmap back_buffer(width_px, height_px, PixelFormat32bppPARGB);
    Gdiplus::Graphics g(&back_buffer);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.Clear(Gdiplus::Color(0, 0, 0, 0));

    Gdiplus::GraphicsPath path(s.even_odd ? Gdiplus::FillModeAlternate : Gdiplus::FillModeWinding);
    BuildGdipPath(path, s.commands, static_cast<float>(width_px), static_cast<float>(height_px),
                  static_cast<float>(scale));

    if (s.fill_kind == State::kFillSolid && s.fill_color.a > 0) {
      Gdiplus::SolidBrush brush(ToGdipColor(s.fill_color));
      g.FillPath(&brush, &path);
    } else if (s.fill_kind == State::kFillLinear && !s.gradient_stops.empty()) {
      const float sx = static_cast<float>(s.gradient_start.x * scale);
      const float sy = static_cast<float>(s.gradient_start.y * scale);
      float ex = static_cast<float>(s.gradient_end.x * scale);
      float ey = static_cast<float>(s.gradient_end.y * scale);
      if (std::fabs(ex - sx) < 1e-3f && std::fabs(ey - sy) < 1e-3f) {
        ex = sx + 1.0f;
      }
      Gdiplus::LinearGradientBrush brush(Gdiplus::PointF(sx, sy), Gdiplus::PointF(ex, ey),
                                         ToGdipColor(s.gradient_stops.front().color),
                                         ToGdipColor(s.gradient_stops.back().color));
      brush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
      std::vector<Gdiplus::Color> colors;
      std::vector<Gdiplus::REAL> positions;
      colors.reserve(s.gradient_stops.size() + 2);
      positions.reserve(s.gradient_stops.size() + 2);
      if (s.gradient_stops.front().location > 0.0) {
        colors.push_back(ToGdipColor(s.gradient_stops.front().color));
        positions.push_back(0.0f);
      }
      for (const auto& stop : s.gradient_stops) {
        colors.push_back(ToGdipColor(stop.color));
        positions.push_back(static_cast<Gdiplus::REAL>(stop.location));
      }
      if (s.gradient_stops.back().location < 1.0) {
        colors.push_back(ToGdipColor(s.gradient_stops.back().color));
        positions.push_back(1.0f);
      }
      brush.SetInterpolationColors(colors.data(), positions.data(),
                                   static_cast<INT>(colors.size()));
      g.FillPath(&brush, &path);
    } else if ((s.fill_kind == State::kFillRadial || s.fill_kind == State::kFillAngular) &&
               !s.gradient_stops.empty()) {
      Gdiplus::Bitmap grad_bmp(width_px, height_px, PixelFormat32bppPARGB);
      Gdiplus::BitmapData data{};
      Gdiplus::Rect lock_rect(0, 0, width_px, height_px);
      if (grad_bmp.LockBits(&lock_rect, Gdiplus::ImageLockModeWrite, PixelFormat32bppPARGB,
                            &data) == Gdiplus::Ok) {
        const double inv_scale = scale > 0.0 ? (1.0 / scale) : 1.0;
        for (int py = 0; py < height_px; ++py) {
          auto* row = static_cast<uint8_t*>(data.Scan0) + py * data.Stride;
          const double dy = (static_cast<double>(py) + 0.5) * inv_scale - s.gradient_center.y;
          for (int px = 0; px < width_px; ++px) {
            const double dx = (static_cast<double>(px) + 0.5) * inv_scale - s.gradient_center.x;
            const double frac =
                (s.fill_kind == State::kFillRadial)
                    ? RadialFraction(dx, dy, s.gradient_start_radius, s.gradient_end_radius)
                    : AngularFraction(dx, dy, s.gradient_start_angle, s.gradient_end_angle);
            const Color c = SampleGradientColor(s.gradient_stops, frac);
            const double a = static_cast<double>(c.a) / 255.0;
            row[px * 4 + 0] = static_cast<uint8_t>(std::round(c.b * a));
            row[px * 4 + 1] = static_cast<uint8_t>(std::round(c.g * a));
            row[px * 4 + 2] = static_cast<uint8_t>(std::round(c.r * a));
            row[px * 4 + 3] = c.a;
          }
        }
        grad_bmp.UnlockBits(&data);
        Gdiplus::GraphicsState saved = g.Save();
        g.SetClip(&path, Gdiplus::CombineModeReplace);
        g.DrawImage(&grad_bmp, 0, 0, width_px, height_px);
        g.Restore(saved);
      }
    }

    if (s.has_stroke && s.stroke_width > 0.0 && s.stroke_color.a > 0) {
      Gdiplus::Pen pen(ToGdipColor(s.stroke_color), static_cast<float>(s.stroke_width * scale));
      g.DrawPath(&pen, &path);
    }

    Gdiplus::Graphics screen_g(hdc);
    screen_g.DrawImage(&back_buffer, 0, 0);
  };
  state_->platform_data = host;

#ifdef NATIVEAPI_ENABLE_WINUI3
  if (impl.platform && impl.platform->xaml && impl.native) {
    try {
      winrt::Windows::Foundation::IInspectable unk;
      winrt::copy_from_abi(unk, impl.native);
      if (auto grid = unk.try_as<winrt::Microsoft::UI::Xaml::Controls::Grid>()) {
        host->xaml_root = grid;
        host->xaml_path = winrt::Microsoft::UI::Xaml::Shapes::Path{};
        host->xaml_image = winrt::Microsoft::UI::Xaml::Controls::Image{};
        host->xaml_image.Stretch(winrt::Microsoft::UI::Xaml::Media::Stretch::Fill);
        grid.Children().Append(host->xaml_image);
        grid.Children().Append(host->xaml_path);
        host->size_changed_token = grid.SizeChanged([this](auto const&, auto const&) {
          InvalidateNativeCanvas();
        });
      }
    } catch (...) {
    }
    return;
  }
#endif

  if (impl.platform && impl.platform->hwnd) {
    SetWindowLongPtrW(impl.platform->hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(host));
  }
}

void CanvasView::DetachNativeCanvas() {
  auto& impl = ViewInternal::Of(*this);
  auto* host = static_cast<CanvasWin32Host*>(state_ ? state_->platform_data : nullptr);
  if (impl.platform && impl.platform->hwnd) {
    SetWindowLongPtrW(impl.platform->hwnd, GWLP_USERDATA, 0);
  }
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (host && host->xaml_root) {
    try {
      host->xaml_root.SizeChanged(host->size_changed_token);
    } catch (...) {
    }
  }
#endif
  if (state_) {
    state_->platform_data = nullptr;
  }
  delete host;
}

void CanvasView::InvalidateNativeCanvas() {
  auto& impl = ViewInternal::Of(*this);
#ifdef NATIVEAPI_ENABLE_WINUI3
  auto* host = static_cast<CanvasWin32Host*>(state_ ? state_->platform_data : nullptr);
  if (host && host->xaml_root && host->xaml_path && host->xaml_image && state_) {
    try {
      namespace M = winrt::Microsoft::UI::Xaml::Media;
      const auto& s = *state_;
      const double w = host->xaml_root.ActualWidth() > 0.0 ? host->xaml_root.ActualWidth()
                                                           : impl.frame.width;
      const double h = host->xaml_root.ActualHeight() > 0.0 ? host->xaml_root.ActualHeight()
                                                            : impl.frame.height;
      const auto geom = BuildWinUIGeometry(s.commands, s.even_odd, w, h);
      host->xaml_path.Data(geom);
      host->xaml_image.Source(nullptr);

      if (s.fill_kind == State::kFillSolid && s.fill_color.a > 0) {
        host->xaml_path.Fill(M::SolidColorBrush(ToWinUIColor(s.fill_color)));
      } else if (s.fill_kind == State::kFillLinear && !s.gradient_stops.empty()) {
        M::LinearGradientBrush brush;
        brush.MappingMode(M::BrushMappingMode::Absolute);
        brush.StartPoint(winrt::Windows::Foundation::Point{
            static_cast<float>(s.gradient_start.x), static_cast<float>(s.gradient_start.y)});
        brush.EndPoint(winrt::Windows::Foundation::Point{
            static_cast<float>(s.gradient_end.x), static_cast<float>(s.gradient_end.y)});
        for (const auto& stop : s.gradient_stops) {
          M::GradientStop gs;
          gs.Color(ToWinUIColor(stop.color));
          gs.Offset(stop.location);
          brush.GradientStops().Append(gs);
        }
        host->xaml_path.Fill(brush);
      } else if ((s.fill_kind == State::kFillRadial || s.fill_kind == State::kFillAngular) &&
                 !s.gradient_stops.empty() && w > 0.0 && h > 0.0) {
        host->xaml_path.Fill(nullptr);
        const int px_w = std::clamp(static_cast<int>(std::ceil(w)), 1, 2048);
        const int px_h = std::clamp(static_cast<int>(std::ceil(h)), 1, 2048);
        M::Imaging::WriteableBitmap bmp(px_w, px_h);
        if (auto buf = bmp.PixelBuffer(); buf) {
          auto* bytes = buf.data();
          for (int py = 0; py < px_h; ++py) {
            const double dy = (static_cast<double>(py) + 0.5) - s.gradient_center.y;
            for (int px = 0; px < px_w; ++px) {
              const double dx = (static_cast<double>(px) + 0.5) - s.gradient_center.x;
              const double frac =
                  (s.fill_kind == State::kFillRadial)
                      ? RadialFraction(dx, dy, s.gradient_start_radius, s.gradient_end_radius)
                      : AngularFraction(dx, dy, s.gradient_start_angle, s.gradient_end_angle);
              const Color c = SampleGradientColor(s.gradient_stops, frac);
              const double a = static_cast<double>(c.a) / 255.0;
              const size_t off =
                  (static_cast<size_t>(py) * static_cast<size_t>(px_w) + static_cast<size_t>(px)) *
                  4u;
              bytes[off + 0] = static_cast<uint8_t>(std::round(c.b * a));
              bytes[off + 1] = static_cast<uint8_t>(std::round(c.g * a));
              bytes[off + 2] = static_cast<uint8_t>(std::round(c.r * a));
              bytes[off + 3] = c.a;
            }
          }
        }
        host->xaml_image.Source(bmp);
      } else {
        host->xaml_path.Fill(nullptr);
      }

      if (s.has_stroke && s.stroke_width > 0.0 && s.stroke_color.a > 0) {
        host->xaml_path.Stroke(M::SolidColorBrush(ToWinUIColor(s.stroke_color)));
        host->xaml_path.StrokeThickness(s.stroke_width);
      } else {
        host->xaml_path.Stroke(nullptr);
        host->xaml_path.StrokeThickness(0.0);
      }
    } catch (...) {
    }
    return;
  }
#endif
  if (impl.platform && impl.platform->hwnd) {
    InvalidateRect(impl.platform->hwnd, nullptr, FALSE);
  }
}

}  // namespace nativeapi
