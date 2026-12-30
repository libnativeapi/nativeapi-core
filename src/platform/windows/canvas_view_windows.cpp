// CanvasView on Windows: GDI+ custom painting (and WinUI 3 XAML Path / WriteableBitmap
// when NATIVEAPI_ENABLE_WINUI3 is enabled).

#include "../../canvas_view.h"

// clang-format off
#include <windows.h>
#include "gdiplus_compat.h"
// clang-format on
#undef GetCurrentTime

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

#include "view_internal_windows.h"
#include "window_message_dispatcher.h"
#ifdef NATIVEAPI_ENABLE_WINUI3
#include <combaseapi.h>
#include "winui3_perf_windows.h"
#endif

#ifdef NATIVEAPI_ENABLE_WINUI3
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.h>
#endif

namespace nativeapi {

namespace detail {
void NotifyWin32BackgroundTreeChanged();
#ifdef NATIVEAPI_ENABLE_WINUI3
void MarkWinUI3RootDirty(ViewInternal::Impl* impl);
#endif
}  // namespace detail

namespace {

uint32_t PackColor(Color c) {
  return (static_cast<uint32_t>(c.a) << 24) | (static_cast<uint32_t>(c.r) << 16) |
         (static_cast<uint32_t>(c.g) << 8) | static_cast<uint32_t>(c.b);
}

bool SameStops(const std::vector<GradientStop>& a, const std::vector<GradientStop>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i].location != b[i].location || PackColor(a[i].color) != PackColor(b[i].color)) {
      return false;
    }
  }
  return true;
}

template <typename FractionFn>
void RasterizeGradientLut(uint8_t* dst,
                          ptrdiff_t stride,
                          int px_w,
                          int px_h,
                          double inv_scale,
                          Point center,
                          const uint32_t* lut,
                          size_t lut_size,
                          FractionFn&& fraction_fn) {
  const double lut_scale = static_cast<double>(lut_size - 1);
  for (int py = 0; py < px_h; ++py) {
    auto* row = reinterpret_cast<uint32_t*>(dst + static_cast<ptrdiff_t>(py) * stride);
    const double dy = (static_cast<double>(py) + 0.5) * inv_scale - center.y;
    for (int px = 0; px < px_w; ++px) {
      const double dx = (static_cast<double>(px) + 0.5) * inv_scale - center.x;
      const double frac = fraction_fn(dx, dy);
      const size_t idx = (std::min)(lut_size - 1, static_cast<size_t>(frac * lut_scale + 0.5));
      row[px] = lut[idx];
    }
  }
}

const wchar_t* const kCanvasWindowClass = L"NativeApiCanvasView";

void EnsureGdiPlus() {
  (void)EnsureGdiPlusStarted();
}

bool HasOverlappingSiblingAbove(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  RECT my_rc{};
  if (!GetWindowRect(hwnd, &my_rc) || my_rc.right <= my_rc.left || my_rc.bottom <= my_rc.top) {
    return false;
  }
  for (HWND sib = GetWindow(hwnd, GW_HWNDPREV); sib; sib = GetWindow(sib, GW_HWNDPREV)) {
    // Check the sibling's own WS_VISIBLE bit rather than IsWindowVisible(), which
    // returns FALSE for every child HWND before the top-level window is first shown.
    if ((GetWindowLongPtrW(sib, GWL_STYLE) & WS_VISIBLE) == 0) {
      continue;
    }
    RECT sib_rc{};
    RECT inter{};
    if (GetWindowRect(sib, &sib_rc) && IntersectRect(&inter, &my_rc, &sib_rc)) {
      return true;
    }
  }
  return false;
}

Gdiplus::Color ToGdipColor(Color c) {
  return Gdiplus::Color(c.a, c.r, c.g, c.b);
}

void AddRoundedRectGdipPath(Gdiplus::GraphicsPath& path,
                            float x,
                            float y,
                            float w,
                            float h,
                            float r) {
  if (w <= 0.0f || h <= 0.0f) {
    return;
  }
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

Gdiplus::LineCap ToGdipLineCap(StrokeLineCap cap) {
  switch (cap) {
    case StrokeLineCap::Round:
      return Gdiplus::LineCapRound;
    case StrokeLineCap::Square:
      return Gdiplus::LineCapSquare;
    case StrokeLineCap::Butt:
    default:
      return Gdiplus::LineCapFlat;
  }
}

Gdiplus::DashCap ToGdipDashCap(StrokeLineCap cap) {
  switch (cap) {
    case StrokeLineCap::Round:
      return Gdiplus::DashCapRound;
    case StrokeLineCap::Square:
    case StrokeLineCap::Butt:
    default:
      // GDI+ DashCap only defines Flat, Round, and Triangle (no DashCapSquare).
      return Gdiplus::DashCapFlat;
  }
}

Gdiplus::LineJoin ToGdipLineJoin(StrokeLineJoin join) {
  switch (join) {
    case StrokeLineJoin::Round:
      return Gdiplus::LineJoinRound;
    case StrokeLineJoin::Bevel:
      return Gdiplus::LineJoinBevel;
    case StrokeLineJoin::Miter:
    default:
      // LineJoinMiterClipped falls back to a bevel when miter_limit is exceeded,
      // matching CoreGraphics and Cairo.
      return Gdiplus::LineJoinMiterClipped;
  }
}

void ConfigureGdipPenStyle(Gdiplus::Pen& pen,
                           StrokeLineCap line_cap,
                           StrokeLineJoin line_join,
                           double miter_limit,
                           double stroke_width,
                           double dash_phase,
                           const std::vector<double>& dashes,
                           bool apply_dashes) {
  const Gdiplus::LineCap gdip_cap = ToGdipLineCap(line_cap);
  pen.SetStartCap(gdip_cap);
  pen.SetEndCap(gdip_cap);
  pen.SetDashCap(ToGdipDashCap(line_cap));
  pen.SetLineJoin(ToGdipLineJoin(line_join));
  pen.SetMiterLimit(static_cast<Gdiplus::REAL>((std::clamp)(miter_limit, 1.0, 1e6)));

  if (!apply_dashes || dashes.empty() || stroke_width <= 0.0) {
    pen.SetDashStyle(Gdiplus::DashStyleSolid);
    return;
  }

  constexpr double kMinDashRatio = 1e-4;
  constexpr double kMaxDashRatio = 1e6;
  std::vector<Gdiplus::REAL> pattern;
  pattern.reserve(dashes.size());
  for (size_t i = 0; i < dashes.size(); i += 2) {
    double d = dashes[i] / stroke_width;
    double g = (i + 1 < dashes.size()) ? (dashes[i + 1] / stroke_width) : d;
    if (!std::isfinite(d) || !std::isfinite(g)) {
      pen.SetDashStyle(Gdiplus::DashStyleSolid);
      return;
    }
    if (d < kMinDashRatio && g > 2.0 * kMinDashRatio) {
      g -= (kMinDashRatio - d);
      d = kMinDashRatio;
    } else if (g < kMinDashRatio && d > 2.0 * kMinDashRatio) {
      d -= (kMinDashRatio - g);
      g = kMinDashRatio;
    }
    d = (std::clamp)(d, kMinDashRatio, kMaxDashRatio);
    g = (std::clamp)(g, kMinDashRatio, kMaxDashRatio);
    pattern.push_back(static_cast<Gdiplus::REAL>(d));
    if (i + 1 < dashes.size()) {
      pattern.push_back(static_cast<Gdiplus::REAL>(g));
    }
  }
  if (pattern.empty() ||
      pen.SetDashPattern(pattern.data(), static_cast<INT>(pattern.size())) != Gdiplus::Ok) {
    pen.SetDashStyle(Gdiplus::DashStyleSolid);
    return;
  }
  const double offset_ratio = dash_phase / stroke_width;
  pen.SetDashOffset(std::isfinite(offset_ratio)
                        ? static_cast<Gdiplus::REAL>((std::clamp)(offset_ratio, 0.0, kMaxDashRatio))
                        : 0.0f);
}

void BuildGdipPath(Gdiplus::GraphicsPath& path,
                   const std::vector<PathCommand>& commands,
                   float width_px,
                   float height_px,
                   double scale) {
  if (commands.empty()) {
    path.AddRectangle(Gdiplus::RectF(0.0f, 0.0f, width_px, height_px));
    return;
  }
  float cur_x = 0.0f;
  float cur_y = 0.0f;
  float start_x = 0.0f;
  float start_y = 0.0f;
  bool has_current = false;
  for (const auto& cmd : commands) {
    switch (cmd.op) {
      case 0:  // Move
        path.StartFigure();
        cur_x = static_cast<float>(cmd.x1 * scale);
        cur_y = static_cast<float>(cmd.y1 * scale);
        start_x = cur_x;
        start_y = cur_y;
        has_current = true;
        break;
      case 1: {  // Line
        const float tx = static_cast<float>(cmd.x1 * scale);
        const float ty = static_cast<float>(cmd.y1 * scale);
        if (!has_current) {
          path.StartFigure();
          start_x = tx;
          start_y = ty;
          has_current = true;
        } else {
          path.AddLine(cur_x, cur_y, tx, ty);
        }
        cur_x = tx;
        cur_y = ty;
        break;
      }
      case 2: {  // Cubic
        const float x1 = static_cast<float>(cmd.x1 * scale);
        const float y1 = static_cast<float>(cmd.y1 * scale);
        const float x2 = static_cast<float>(cmd.x2 * scale);
        const float y2 = static_cast<float>(cmd.y2 * scale);
        const float x3 = static_cast<float>(cmd.x3 * scale);
        const float y3 = static_cast<float>(cmd.y3 * scale);
        if (!has_current) {
          path.StartFigure();
          start_x = cur_x;
          start_y = cur_y;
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
          cur_x = start_x;
          cur_y = start_y;
        }
        break;
      default:
        break;
    }
  }
}

struct GradientCacheKey {
  int kind = 0;
  int w = 0;
  int h = 0;
  double scale = 0.0;
  double op = -1.0;
  Point center{0.0, 0.0};
  double r0 = 0.0;
  double r1 = 0.0;
  double a0 = 0.0;
  double a1 = 0.0;
  std::vector<GradientStop> stops;

  bool Matches(const GradientCacheKey& o) const {
    return kind == o.kind && w == o.w && h == o.h && scale == o.scale && op == o.op &&
           center.x == o.center.x && center.y == o.center.y && r0 == o.r0 && r1 == o.r1 &&
           a0 == o.a0 && a1 == o.a1 && SameStops(stops, o.stops);
  }
};

struct CanvasWin32Host {
  CanvasView* owner = nullptr;
  ViewInternal::Impl* impl = nullptr;
  bool layered_mode = false;
  bool transparent_paint = false;
  bool pending_win32_refresh = false;
  std::unique_ptr<Gdiplus::Bitmap> cached_grad_bmp;
  GradientCacheKey cached_grad_key;
  void (*render_bitmap_fn)(CanvasView*, Gdiplus::Bitmap&, int, int, double, bool) = nullptr;
  void (*paint_direct_fn)(CanvasView*, HDC, int, int, double) = nullptr;
  void (*refresh_layered_fn)(CanvasView*, HWND) = nullptr;
#ifdef NATIVEAPI_ENABLE_WINUI3
  void (*flush_winui3_fn)(CanvasView*) = nullptr;
  winrt::Microsoft::UI::Xaml::Controls::Grid xaml_root{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Panel xaml_content{nullptr};
  winrt::Microsoft::UI::Xaml::Shapes::Path xaml_path{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Image xaml_image{nullptr};
  winrt::Microsoft::UI::Xaml::XamlRoot observed_xaml_root{nullptr};
  winrt::event_token size_changed_token{};
  winrt::event_token loaded_token{};
  winrt::event_token xaml_root_changed_token{};
  bool perf_has_bitmap = false;
  bool pending_paint = false;
  bool deferred_paint = false;
  bool painted_once = false;
  bool last_antialiased = true;
  double last_raster_scale = 0.0;
  double test_scale_override = 0.0;
  double last_w = -1.0;
  double last_h = -1.0;
  bool last_has_fill = false;
  bool last_even_odd = false;
  std::vector<PathCommand> last_commands;
  int last_fill_kind = -1;
  uint32_t last_fill_rgba = 0;
  bool last_has_stroke = false;
  uint32_t last_stroke_rgba = 0;
  double last_stroke_width = -1.0;
  StrokeLineCap last_stroke_line_cap = StrokeLineCap::Butt;
  StrokeLineJoin last_stroke_line_join = StrokeLineJoin::Miter;
  double last_stroke_miter_limit = 10.0;
  double last_stroke_dash_phase = 0.0;
  std::vector<double> last_stroke_dashes;
  std::vector<GradientStop> last_gradient_stops;
  Point last_grad_start{0.0, 0.0};
  Point last_grad_end{0.0, 0.0};
  Point last_grad_center{0.0, 0.0};
  double last_grad_r0 = 0.0;
  double last_grad_r1 = 0.0;
  double last_grad_a0 = 0.0;
  double last_grad_a1 = 0.0;
#endif
};

#ifdef NATIVEAPI_ENABLE_WINUI3
struct LiveWinUI3Canvases {
  std::vector<CanvasWin32Host*> entries;
  static inline thread_local LiveWinUI3Canvases* current = nullptr;

  LiveWinUI3Canvases() { current = this; }
  ~LiveWinUI3Canvases() { current = nullptr; }

  static std::vector<CanvasWin32Host*>& Ensure() {
    thread_local LiveWinUI3Canvases list;
    return list.entries;
  }
  static void Add(CanvasWin32Host* host) {
    auto& v = Ensure();
    if (std::find(v.begin(), v.end(), host) == v.end()) {
      v.push_back(host);
    }
  }
  static void Erase(CanvasWin32Host* host) {
    if (!current) return;
    auto& v = current->entries;
    v.erase(std::remove(v.begin(), v.end(), host), v.end());
  }
};
#endif

template <int Tag>
struct DirtyCanvasQueue {
  std::vector<CanvasWin32Host*> entries;
  static inline thread_local DirtyCanvasQueue* current = nullptr;
  static inline thread_local bool flushing = false;

  DirtyCanvasQueue() { current = this; }
  ~DirtyCanvasQueue() { current = nullptr; }

  static std::vector<CanvasWin32Host*>& Ensure() {
    thread_local DirtyCanvasQueue queue;
    return queue.entries;
  }
  static void Erase(CanvasWin32Host* host) {
    if (!current) return;
    auto& q = current->entries;
    q.erase(std::remove(q.begin(), q.end(), host), q.end());
  }
};
using Win32CanvasQueue = DirtyCanvasQueue<0>;
using WinUI3CanvasQueue = DirtyCanvasQueue<1>;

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
    case WM_SIZE:
    case WM_SHOWWINDOW:
    case kMsgRefreshLayered:
      if (msg == WM_SHOWWINDOW && !wparam) {
        break;
      }
      if (host && host->owner && host->refresh_layered_fn) {
        host->refresh_layered_fn(host->owner, hwnd);
      }
      if (msg == kMsgRefreshLayered) {
        return 0;
      }
      break;
    case WM_PRINTCLIENT: {
      HDC hdc = reinterpret_cast<HDC>(wparam);
      RECT rc{};
      GetClientRect(hwnd, &rc);
      const int w = rc.right - rc.left;
      const int h = rc.bottom - rc.top;
      if (hdc && host && host->owner && w > 0 && h > 0 && host->render_bitmap_fn) {
        EnsureGdiPlus();
        Gdiplus::Bitmap back_buffer(w, h, PixelFormat32bppPARGB);
        host->render_bitmap_fn(host->owner, back_buffer, w, h, ScaleFor(hwnd), true);
        Gdiplus::Graphics target_g(hdc);
        target_g.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
        target_g.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
        target_g.DrawImage(&back_buffer, Gdiplus::Rect(0, 0, w, h), 0, 0, w, h,
                           Gdiplus::UnitPixel);
        return 0;
      }
      break;
    }
    case WM_PAINT: {
      PAINTSTRUCT ps{};
      HDC hdc = BeginPaint(hwnd, &ps);
      RECT rc{};
      GetClientRect(hwnd, &rc);
      const int w = rc.right - rc.left;
      const int h = rc.bottom - rc.top;
      if (host && host->owner && !host->layered_mode && w > 0 && h > 0) {
        if (host->transparent_paint && host->paint_direct_fn) {
          host->paint_direct_fn(host->owner, hdc, w, h, ScaleFor(hwnd));
        } else if (host->render_bitmap_fn) {
          EnsureGdiPlus();
          Gdiplus::Bitmap back_buffer(w, h, PixelFormat32bppPARGB);
          host->render_bitmap_fn(host->owner, back_buffer, w, h, ScaleFor(hwnd), false);
          Gdiplus::Graphics screen_g(hdc);
          screen_g.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
          screen_g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
          screen_g.DrawImage(&back_buffer, Gdiplus::Rect(0, 0, w, h), 0, 0, w, h,
                             Gdiplus::UnitPixel);
        }
      }
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_NCDESTROY:
      if (RemovePropW(hwnd, kViewBackgroundProperty) != nullptr) {
        detail::NotifyWin32BackgroundTreeChanged();
      }
      break;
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

winrt::Microsoft::UI::Xaml::Media::PenLineCap ToWinUILineCap(StrokeLineCap cap) {
  namespace M = winrt::Microsoft::UI::Xaml::Media;
  switch (cap) {
    case StrokeLineCap::Round:
      return M::PenLineCap::Round;
    case StrokeLineCap::Square:
      return M::PenLineCap::Square;
    case StrokeLineCap::Butt:
    default:
      return M::PenLineCap::Flat;
  }
}

winrt::Microsoft::UI::Xaml::Media::PenLineJoin ToWinUILineJoin(StrokeLineJoin join) {
  namespace M = winrt::Microsoft::UI::Xaml::Media;
  switch (join) {
    case StrokeLineJoin::Round:
      return M::PenLineJoin::Round;
    case StrokeLineJoin::Bevel:
      return M::PenLineJoin::Bevel;
    case StrokeLineJoin::Miter:
    default:
      return M::PenLineJoin::Miter;
  }
}

struct CanvasBrushCache;
thread_local CanvasBrushCache* g_canvas_brush_cache = nullptr;
thread_local std::unordered_map<const CanvasView*, CanvasWin32Host*> g_winui3_canvas_hosts;

struct CanvasBrushCache {
  std::unordered_map<uint32_t, winrt::Microsoft::UI::Xaml::Media::SolidColorBrush> entries;

  CanvasBrushCache() { g_canvas_brush_cache = this; }
  ~CanvasBrushCache() {
    g_canvas_brush_cache = nullptr;
    if (entries.empty()) return;
    APTTYPE apt{};
    APTTYPEQUALIFIER qual{};
    if (FAILED(CoGetApartmentType(&apt, &qual))) {
      for (auto& [key, brush] : entries) {
        (void)winrt::detach_abi(brush);
      }
    }
    entries.clear();
  }
};

winrt::Microsoft::UI::Xaml::Media::SolidColorBrush CachedCanvasBrush(Color c) {
  namespace M = winrt::Microsoft::UI::Xaml::Media;
  thread_local CanvasBrushCache cache;
  const uint32_t key = PackColor(c);
  if (auto it = cache.entries.find(key); it != cache.entries.end()) {
    return it->second;
  }
  if (cache.entries.size() >= 256) {
    cache.entries.clear();
  }
  M::SolidColorBrush brush(ToWinUIColor(c));
  cache.entries.emplace(key, brush);
  return brush;
}

bool SameCommands(const std::vector<PathCommand>& a, const std::vector<PathCommand>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i].op != b[i].op || a[i].x1 != b[i].x1 || a[i].y1 != b[i].y1 ||
        a[i].x2 != b[i].x2 || a[i].y2 != b[i].y2 || a[i].x3 != b[i].x3 || a[i].y3 != b[i].y3) {
      return false;
    }
  }
  return true;
}

bool IsWinUI3CanvasAttached(CanvasWin32Host* host) {
  if (!host || !host->impl || !host->xaml_root) {
    return false;
  }
  if (!host->impl->parent.expired()) {
    return true;
  }
  try {
    if (host->xaml_root.IsLoaded()) {
      return true;
    }
    if (winrt::Microsoft::UI::Xaml::Media::VisualTreeHelper::GetParent(host->xaml_root)) {
      return true;
    }
  } catch (...) {
  }
  return false;
}

winrt::Microsoft::UI::Xaml::Media::PathGeometry BuildWinUIGeometry(
    const std::vector<PathCommand>& commands,
    bool even_odd,
    bool is_filled,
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
    fig.IsFilled(is_filled);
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
        current.IsFilled(is_filled);
        geom.Figures().Append(current);
        break;
      }
      case 1: {  // Line
        if (!current) {
          current = M::PathFigure{};
          current.StartPoint(Point{static_cast<float>(cmd.x1), static_cast<float>(cmd.y1)});
          current.IsFilled(is_filled);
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
          current.IsFilled(is_filled);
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
      winrt::Microsoft::UI::Xaml::Controls::Border clip_border;
      clip_border.Padding(winrt::Microsoft::UI::Xaml::Thickness{0, 0, 0, 0});
      clip_border.HorizontalAlignment(winrt::Microsoft::UI::Xaml::HorizontalAlignment::Stretch);
      clip_border.VerticalAlignment(winrt::Microsoft::UI::Xaml::VerticalAlignment::Stretch);
      winrt::Microsoft::UI::Xaml::Controls::Canvas content;
      content.HorizontalAlignment(winrt::Microsoft::UI::Xaml::HorizontalAlignment::Stretch);
      content.VerticalAlignment(winrt::Microsoft::UI::Xaml::VerticalAlignment::Stretch);
      clip_border.Child(content);
      root.Children().Append(clip_border);
      winrt::Windows::Foundation::IInspectable boxed = root;
      void* raw = winrt::detach_abi(boxed);
      return ViewInternal::NativeControl{raw};
    } catch (...) {
    }
  }
#endif
  EnsureGdiPlus();
  EnsureCanvasClass();
  HWND parent = WindowMessageDispatcher::GetInstance().GetHostWindow();
  if (!parent) {
    return ViewInternal::NativeControl{nullptr};
  }
  HWND hwnd = CreateWindowExW(0, kCanvasWindowClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                              0, 0, 0, 0, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
  return ViewInternal::NativeControl{hwnd};
}

void CanvasView::AttachNativeCanvas() {
  auto& impl = ViewInternal::Of(*this);
  auto* host = new CanvasWin32Host();
  host->owner = this;
  host->impl = &impl;
  host->render_bitmap_fn = [](CanvasView* self, Gdiplus::Bitmap& back_buffer, int width_px,
                              int height_px, double scale, bool transparent_bg) {
    if (!self || !self->state_) {
      return;
    }
    const auto& s = *self->state_;
    EnsureGdiPlus();
    Gdiplus::Graphics g(&back_buffer);
    g.SetSmoothingMode(s.antialiased ? Gdiplus::SmoothingModeAntiAlias
                                     : Gdiplus::SmoothingModeNone);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    auto& view_impl = ViewInternal::Of(*self);
    if (transparent_bg) {
      g.Clear(Gdiplus::Color(0, 0, 0, 0));
    } else {
      HWND hwnd = view_impl.platform ? view_impl.platform->hwnd : nullptr;
      const COLORREF bg = hwnd ? EffectiveBackgroundBehind(hwnd) : GetSysColor(COLOR_WINDOW);
      g.Clear(Gdiplus::Color(255, GetRValue(bg), GetGValue(bg), GetBValue(bg)));
      const double op = (std::clamp)(view_impl.opacity, 0.0, 1.0);
      if (op < 1.0) {
        if (op > 0.0) {
          Gdiplus::Bitmap layer(width_px, height_px, PixelFormat32bppPARGB);
          auto* h = static_cast<CanvasWin32Host*>(self->state_->platform_data);
          if (h && h->render_bitmap_fn) {
            h->render_bitmap_fn(self, layer, width_px, height_px, scale,
                                /*transparent_bg=*/true);
            Gdiplus::ColorMatrix cm = {{
                {1.0f, 0.0f, 0.0f, 0.0f, 0.0f},
                {0.0f, 1.0f, 0.0f, 0.0f, 0.0f},
                {0.0f, 0.0f, 1.0f, 0.0f, 0.0f},
                {0.0f, 0.0f, 0.0f, static_cast<Gdiplus::REAL>(op), 0.0f},
                {0.0f, 0.0f, 0.0f, 0.0f, 1.0f},
            }};
            Gdiplus::ImageAttributes attrs;
            attrs.SetColorMatrix(&cm, Gdiplus::ColorMatrixFlagsDefault,
                                 Gdiplus::ColorAdjustTypeBitmap);
            g.DrawImage(&layer, Gdiplus::Rect(0, 0, width_px, height_px), 0, 0, width_px,
                        height_px, Gdiplus::UnitPixel, &attrs);
          }
        }
        return;
      }
    }
    const double op = 1.0;
    auto color_with_op = [](Color c) { return ToGdipColor(c); };

    const float fw = static_cast<float>(width_px);
    const float fh = static_cast<float>(height_px);
    const float raw_r =
        static_cast<float>((std::max)(0.0, view_impl.corner_radius) * (scale > 0.0 ? scale : 1.0));
    const float eff_r = (std::min)(raw_r, (std::min)(fw, fh) * 0.5f);

    if (view_impl.background_color.a > 0) {
      Gdiplus::SolidBrush bg_brush(ToGdipColor(view_impl.background_color));
      if (eff_r > 0.5f) {
        Gdiplus::GraphicsPath bg_path;
        AddRoundedRectGdipPath(bg_path, 0.0f, 0.0f, fw, fh, eff_r);
        g.FillPath(&bg_brush, &bg_path);
      } else {
        g.FillRectangle(&bg_brush, 0.0f, 0.0f, fw, fh);
      }
    }

    const bool clip_rounded = view_impl.clip_to_bounds && eff_r > 0.5f;
    Gdiplus::GraphicsState content_saved = 0;
    if (clip_rounded) {
      content_saved = g.Save();
      Gdiplus::GraphicsPath clip_path;
      AddRoundedRectGdipPath(clip_path, 0.0f, 0.0f, fw, fh, eff_r);
      g.SetClip(&clip_path, Gdiplus::CombineModeIntersect);
    }

    Gdiplus::GraphicsPath path(s.even_odd ? Gdiplus::FillModeAlternate : Gdiplus::FillModeWinding);
    BuildGdipPath(path, s.commands, fw, fh, scale);

    if (s.fill_kind == State::kFillSolid && s.fill_color.a > 0) {
      Gdiplus::SolidBrush brush(color_with_op(s.fill_color));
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
                                         color_with_op(s.gradient_stops.front().color),
                                         color_with_op(s.gradient_stops.back().color));
      brush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
      std::vector<Gdiplus::Color> colors;
      std::vector<Gdiplus::REAL> positions;
      colors.reserve(s.gradient_stops.size() + 2);
      positions.reserve(s.gradient_stops.size() + 2);
      if (s.gradient_stops.front().location > 0.0) {
        colors.push_back(color_with_op(s.gradient_stops.front().color));
        positions.push_back(0.0f);
      }
      for (const auto& stop : s.gradient_stops) {
        colors.push_back(color_with_op(stop.color));
        positions.push_back(static_cast<Gdiplus::REAL>(stop.location));
      }
      if (s.gradient_stops.back().location < 1.0) {
        colors.push_back(color_with_op(s.gradient_stops.back().color));
        positions.push_back(1.0f);
      }
      brush.SetInterpolationColors(colors.data(), positions.data(),
                                   static_cast<INT>(colors.size()));
      g.FillPath(&brush, &path);
    } else if ((s.fill_kind == State::kFillRadial || s.fill_kind == State::kFillAngular) &&
               !s.gradient_stops.empty()) {
      auto* h = static_cast<CanvasWin32Host*>(self->state_->platform_data);
      const GradientCacheKey key{s.fill_kind,           width_px,
                                 height_px,             scale,
                                 op,                    s.gradient_center,
                                 s.gradient_start_radius, s.gradient_end_radius,
                                 s.gradient_start_angle, s.gradient_end_angle,
                                 s.gradient_stops};
      const bool cache_hit = h && h->cached_grad_bmp && h->cached_grad_key.Matches(key);
      Gdiplus::Bitmap* grad_ptr = cache_hit ? h->cached_grad_bmp.get() : nullptr;
      std::unique_ptr<Gdiplus::Bitmap> scratch_bmp;
      if (!grad_ptr) {
        auto bmp = std::make_unique<Gdiplus::Bitmap>(width_px, height_px, PixelFormat32bppPARGB);
        Gdiplus::BitmapData data{};
        Gdiplus::Rect lock_rect(0, 0, width_px, height_px);
        if (bmp->LockBits(&lock_rect, Gdiplus::ImageLockModeWrite, PixelFormat32bppPARGB,
                          &data) == Gdiplus::Ok) {
          uint32_t lut[CanvasView::kGradientLutSize];
          BuildPremultipliedGradientLut(s.gradient_stops, op, /*bgra_order=*/true, lut);
          const double inv_scale = scale > 0.0 ? (1.0 / scale) : 1.0;
          const bool is_radial = (s.fill_kind == State::kFillRadial);
          RasterizeGradientLut(
              static_cast<uint8_t*>(data.Scan0), data.Stride, width_px, height_px, inv_scale,
              s.gradient_center, lut, CanvasView::kGradientLutSize, [&](double dx, double dy) {
                return is_radial
                           ? RadialFraction(dx, dy, s.gradient_start_radius, s.gradient_end_radius)
                           : AngularFraction(dx, dy, s.gradient_start_angle, s.gradient_end_angle);
              });
          bmp->UnlockBits(&data);
          if (h) {
            h->cached_grad_bmp = std::move(bmp);
            h->cached_grad_key = key;
            grad_ptr = h->cached_grad_bmp.get();
          } else {
            scratch_bmp = std::move(bmp);
            grad_ptr = scratch_bmp.get();
          }
        }
      }
      if (grad_ptr) {
        Gdiplus::TextureBrush tex_brush(grad_ptr, Gdiplus::WrapModeClamp);
        g.FillPath(&tex_brush, &path);
      }
    }

    if (s.has_stroke && s.stroke_width > 0.0 && s.stroke_color.a > 0) {
      const float pen_width_px =
          (std::max)(1e-4f, static_cast<float>(s.stroke_width * scale));
      Gdiplus::Pen pen(color_with_op(s.stroke_color), pen_width_px);
      ConfigureGdipPenStyle(pen, s.stroke_line_cap, s.stroke_line_join, s.stroke_miter_limit,
                            s.stroke_width, s.stroke_dash_phase, s.stroke_dashes,
                            /*apply_dashes=*/true);
      g.DrawPath(&pen, &path);
    }

    if (clip_rounded) {
      g.Restore(content_saved);
    }

    if (view_impl.border_width > 0.0 && view_impl.border_color.a > 0) {
      const float pen_w = (std::max)(1.0f, static_cast<float>(view_impl.border_width * scale));
      const float half = pen_w * 0.5f;
      const float stroke_r = (std::max)(0.0f, eff_r - half);
      Gdiplus::Pen border_pen(ToGdipColor(view_impl.border_color), pen_w);
      Gdiplus::GraphicsPath border_path;
      AddRoundedRectGdipPath(border_path, half, half, (std::max)(0.0f, fw - pen_w),
                             (std::max)(0.0f, fh - pen_w), stroke_r);
      g.DrawPath(&border_pen, &border_path);
    }
  };
  host->paint_direct_fn = [](CanvasView* self, HDC hdc, int width_px, int height_px, double scale) {
    if (!self || !self->state_) {
      return;
    }
    auto* h = static_cast<CanvasWin32Host*>(self->state_->platform_data);
    if (!h || !h->render_bitmap_fn) {
      return;
    }
    EnsureGdiPlus();
    Gdiplus::Bitmap back_buffer(width_px, height_px, PixelFormat32bppPARGB);
    h->render_bitmap_fn(self, back_buffer, width_px, height_px, scale, /*transparent_bg=*/true);
    Gdiplus::Graphics screen_g(hdc);
    screen_g.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
    screen_g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    auto& view_impl = ViewInternal::Of(*self);
    const double op = (std::clamp)(view_impl.opacity, 0.0, 1.0);
    if (op < 1.0) {
      Gdiplus::ColorMatrix cm = {{
          {1.0f, 0.0f, 0.0f, 0.0f, 0.0f},
          {0.0f, 1.0f, 0.0f, 0.0f, 0.0f},
          {0.0f, 0.0f, 1.0f, 0.0f, 0.0f},
          {0.0f, 0.0f, 0.0f, static_cast<Gdiplus::REAL>(op), 0.0f},
          {0.0f, 0.0f, 0.0f, 0.0f, 1.0f},
      }};
      Gdiplus::ImageAttributes attrs;
      attrs.SetColorMatrix(&cm, Gdiplus::ColorMatrixFlagsDefault, Gdiplus::ColorAdjustTypeBitmap);
      screen_g.DrawImage(&back_buffer, Gdiplus::Rect(0, 0, width_px, height_px), 0, 0, width_px,
                         height_px, Gdiplus::UnitPixel, &attrs);
    } else {
      screen_g.DrawImage(&back_buffer, Gdiplus::Rect(0, 0, width_px, height_px), 0, 0, width_px,
                         height_px, Gdiplus::UnitPixel);
    }
  };
  host->refresh_layered_fn = [](CanvasView* self, HWND hwnd) {
    if (!self || !self->state_ || !hwnd || !IsWindow(hwnd)) {
      return;
    }
    auto* h = static_cast<CanvasWin32Host*>(self->state_->platform_data);
    if (!h) {
      return;
    }
    const auto& s = *self->state_;
    auto& view_impl = ViewInternal::Of(*self);
    // Treat solid fill with alpha == 0 identically to kFillNone so `.clear`
    // stroke-only overlays and SF Symbol vector icons never paint opaque white.
    const bool has_visible_fill =
        (s.fill_kind == State::kFillLinear && !s.gradient_stops.empty()) ||
        (s.fill_kind == State::kFillRadial && !s.gradient_stops.empty()) ||
        (s.fill_kind == State::kFillAngular && !s.gradient_stops.empty()) ||
        (s.fill_kind == State::kFillSolid && s.fill_color.a > 0);
    const bool has_visible_stroke =
        s.has_stroke && s.stroke_width > 0.0 && s.stroke_color.a > 0;
    const bool has_view_bg = view_impl.background_color.a > 0;
    const bool has_view_border =
        view_impl.border_width > 0.0 && view_impl.border_color.a > 0;
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);

    const bool is_background_canvas =
        (has_visible_fill || has_view_bg) && HasOverlappingSiblingAbove(hwnd);
    HANDLE prev_bg_prop = GetPropW(hwnd, kViewBackgroundProperty);
    if (is_background_canvas && s.fill_kind == State::kFillSolid && s.fill_color.a > 0) {
      HANDLE next_bg_prop = reinterpret_cast<HANDLE>(EncodeArgbColor(s.fill_color));
      if (prev_bg_prop != next_bg_prop) {
        SetPropW(hwnd, kViewBackgroundProperty, next_bg_prop);
        detail::NotifyWin32BackgroundTreeChanged();
      }
    } else if (is_background_canvas && has_view_bg) {
      HANDLE next_bg_prop = reinterpret_cast<HANDLE>(EncodeArgbColor(view_impl.background_color));
      if (prev_bg_prop != next_bg_prop) {
        SetPropW(hwnd, kViewBackgroundProperty, next_bg_prop);
        detail::NotifyWin32BackgroundTreeChanged();
      }
    } else if (prev_bg_prop != nullptr) {
      RemovePropW(hwnd, kViewBackgroundProperty);
      detail::NotifyWin32BackgroundTreeChanged();
    }

    if (is_background_canvas) {
      // Background canvases behind siblings stay non-WS_EX_TRANSPARENT in normal
      // GDI Z-order (so they paint behind sibling EDIT/BUTTON controls) and
      // blend cleanly over EffectiveBackgroundBehind(hwnd).
      if (h->layered_mode || h->transparent_paint) {
        h->layered_mode = false;
        h->transparent_paint = false;
        SetWindowRgn(hwnd, nullptr, TRUE);
        if (ex & (WS_EX_LAYERED | WS_EX_TRANSPARENT)) {
          SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex & ~(WS_EX_LAYERED | WS_EX_TRANSPARENT));
        }
        if (!(style & WS_CLIPSIBLINGS)) {
          SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_CLIPSIBLINGS);
        }
      }
      InvalidateOpaqueAncestor(hwnd);
      return;
    }

    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int w = rc.right - rc.left;
    const int hh = rc.bottom - rc.top;
    if (w <= 0 || hh <= 0) {
      return;
    }

    // First attempt true DWM per-pixel alpha via WS_EX_LAYERED + UpdateLayeredWindow
    // (supported on WS_CHILD when the executable declares Win8+/10+ compatibility).
    bool layered_ok = false;
    if (!h->layered_mode && (ex & WS_EX_LAYERED)) {
      SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex & ~WS_EX_LAYERED);
    }
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & ~WS_EX_TRANSPARENT) | WS_EX_LAYERED);
    if ((GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) != 0) {
      SetWindowRgn(hwnd, nullptr, FALSE);
      EnsureGdiPlus();
      Gdiplus::Bitmap back_buffer(w, hh, PixelFormat32bppPARGB);
      h->render_bitmap_fn(self, back_buffer, w, hh, ScaleFor(hwnd), true);

      HDC screen_dc = GetDC(nullptr);
      HDC mem_dc = screen_dc ? CreateCompatibleDC(screen_dc) : nullptr;
      BITMAPINFO bmi{};
      bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
      bmi.bmiHeader.biWidth = w;
      bmi.bmiHeader.biHeight = -hh;
      bmi.bmiHeader.biPlanes = 1;
      bmi.bmiHeader.biBitCount = 32;
      bmi.bmiHeader.biCompression = BI_RGB;
      void* bits = nullptr;
      HBITMAP dib = mem_dc ? CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0)
                           : nullptr;
      if (dib && bits) {
        Gdiplus::BitmapData bd{};
        Gdiplus::Rect lock_rect(0, 0, w, hh);
        if (back_buffer.LockBits(&lock_rect, Gdiplus::ImageLockModeRead, PixelFormat32bppPARGB,
                                 &bd) == Gdiplus::Ok) {
          const size_t row_bytes = static_cast<size_t>(w) * 4u;
          for (int y = 0; y < hh; ++y) {
            std::memcpy(static_cast<uint8_t*>(bits) + static_cast<size_t>(y) * row_bytes,
                        static_cast<const uint8_t*>(bd.Scan0) + y * bd.Stride, row_bytes);
          }
          back_buffer.UnlockBits(&bd);
        }
        HGDIOBJ old_bmp = SelectObject(mem_dc, dib);
        SIZE sz{w, hh};
        POINT pt_src{0, 0};
        BLENDFUNCTION bf{};
        bf.BlendOp = AC_SRC_OVER;
        bf.BlendFlags = 0;
        bf.SourceConstantAlpha =
            static_cast<BYTE>((std::clamp)(std::lround(view_impl.opacity * 255.0), 0L, 255L));
        bf.AlphaFormat = AC_SRC_ALPHA;
        layered_ok = UpdateLayeredWindow(hwnd, screen_dc, nullptr, &sz, mem_dc, &pt_src, 0, &bf,
                                         ULW_ALPHA) != FALSE;
        SelectObject(mem_dc, old_bmp);
      }
      if (dib) DeleteObject(dib);
      if (mem_dc) DeleteDC(mem_dc);
      if (screen_dc) ReleaseDC(nullptr, screen_dc);
    }

    if (layered_ok) {
      h->layered_mode = true;
      h->transparent_paint = false;
      return;
    }

    // Manifest-independent fallback: never silence WM_PAINT when WS_EX_LAYERED
    // is unavailable on WS_CHILD. Carve out the hollow interior with SetWindowRgn
    // and paint anti-aliased strokes directly over underlying siblings.
    h->layered_mode = false;
    h->transparent_paint = true;
    const LONG_PTR cur_ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, (cur_ex & ~WS_EX_LAYERED) | WS_EX_TRANSPARENT);
    if (style & WS_CLIPSIBLINGS) {
      SetWindowLongPtrW(hwnd, GWL_STYLE, style & ~WS_CLIPSIBLINGS);
    }
    if (!has_visible_fill && !has_visible_stroke && !has_view_bg && !has_view_border) {
      HRGN empty_rgn = CreateRectRgn(0, 0, 0, 0);
      if (empty_rgn) {
        SetWindowRgn(hwnd, empty_rgn, TRUE);
      }
    } else if (!has_visible_fill && has_visible_stroke && !has_view_bg && !has_view_border) {
      EnsureGdiPlus();
      const double scale = ScaleFor(hwnd);
      Gdiplus::GraphicsPath stroke_path(s.even_odd ? Gdiplus::FillModeAlternate
                                                   : Gdiplus::FillModeWinding);
      BuildGdipPath(stroke_path, s.commands, static_cast<float>(w), static_cast<float>(hh), scale);
      const float widen_w = (std::max)(3.0f, static_cast<float>(s.stroke_width * scale) + 2.0f);
      Gdiplus::Pen widen_pen(Gdiplus::Color(255, 0, 0, 0), widen_w);
      ConfigureGdipPenStyle(widen_pen, s.stroke_line_cap, s.stroke_line_join, s.stroke_miter_limit,
                            s.stroke_width, 0.0, {}, /*apply_dashes=*/false);
      if (stroke_path.Widen(&widen_pen) == Gdiplus::Ok) {
        Gdiplus::Region region(&stroke_path);
        HDC screen_dc = GetDC(nullptr);
        if (screen_dc) {
          Gdiplus::Graphics g(screen_dc);
          HRGN hrgn = region.GetHRGN(&g);
          ReleaseDC(nullptr, screen_dc);
          if (hrgn) {
            SetWindowRgn(hwnd, hrgn, TRUE);
          }
        }
      }
    } else {
      // Foreground filled vector icons (sparkles, pin.fill, star.fill) and
      // standalone shapes draw anti-aliased PARGB directly over whatever is
      // beneath via WS_EX_TRANSPARENT without opaque clearing or jagged HRGNs.
      SetWindowRgn(hwnd, nullptr, TRUE);
    }
    InvalidateOpaqueAncestor(hwnd);
  };
  state_->platform_data = host;

#ifdef NATIVEAPI_ENABLE_WINUI3
  if (impl.platform && impl.platform->xaml && impl.native) {
    try {
      winrt::Windows::Foundation::IInspectable unk;
      winrt::copy_from_abi(unk, impl.native);
      if (auto grid = unk.try_as<winrt::Microsoft::UI::Xaml::Controls::Grid>()) {
        host->flush_winui3_fn = [](CanvasView* self) {
          if (self) self->InvalidateNativeCanvas();
        };
        host->xaml_root = grid;
        host->xaml_content = grid;
        for (auto const& child : grid.Children()) {
          if (auto clip_border =
                  child.try_as<winrt::Microsoft::UI::Xaml::Controls::Border>()) {
            if (auto content =
                    clip_border.Child().try_as<winrt::Microsoft::UI::Xaml::Controls::Panel>()) {
              host->xaml_content = content;
              break;
            }
          }
        }
        g_winui3_canvas_hosts[this] = host;
        host->xaml_path = winrt::Microsoft::UI::Xaml::Shapes::Path{};
        host->xaml_path.HorizontalAlignment(winrt::Microsoft::UI::Xaml::HorizontalAlignment::Left);
        host->xaml_path.VerticalAlignment(winrt::Microsoft::UI::Xaml::VerticalAlignment::Top);
        host->xaml_path.Stretch(winrt::Microsoft::UI::Xaml::Media::Stretch::None);
        host->xaml_path.StrokeLineJoin(winrt::Microsoft::UI::Xaml::Media::PenLineJoin::Miter);
        host->xaml_path.StrokeStartLineCap(winrt::Microsoft::UI::Xaml::Media::PenLineCap::Flat);
        host->xaml_path.StrokeEndLineCap(winrt::Microsoft::UI::Xaml::Media::PenLineCap::Flat);
        host->xaml_path.StrokeDashCap(winrt::Microsoft::UI::Xaml::Media::PenLineCap::Flat);
        host->xaml_path.StrokeMiterLimit(10.0);
        host->xaml_content.Children().Append(host->xaml_path);
        host->size_changed_token = grid.SizeChanged([this, host](auto const&, auto const&) {
          if (!state_ || !host->xaml_root) return;
          if (host->deferred_paint) {
            host->deferred_paint = false;
            InvalidateNativeCanvas();
            return;
          }
          const double w = host->xaml_root.ActualWidth();
          const double h = host->xaml_root.ActualHeight();
          if (host->painted_once && w == host->last_w && h == host->last_h) {
            return;
          }
          const bool size_dependent =
              !state_->antialiased || state_->commands.empty() ||
              state_->fill_kind == State::kFillRadial || state_->fill_kind == State::kFillAngular;
          if (host->painted_once && !size_dependent) {
            host->last_w = w;
            host->last_h = h;
            return;
          }
          InvalidateNativeCanvas();
        });
        host->loaded_token = grid.Loaded([this, host](auto const&, auto const&) {
          if (!state_ || !host->xaml_root) return;
          const bool needs_scale_refresh =
              !state_->antialiased || state_->fill_kind == State::kFillRadial ||
              state_->fill_kind == State::kFillAngular;
          double cur_scale = 0.0;
          if (auto xr = host->xaml_root.XamlRoot(); xr) {
            cur_scale = (std::clamp)(xr.RasterizationScale(), 1.0, 4.0);
          }
          if (!host->deferred_paint &&
              !(needs_scale_refresh && cur_scale > 0.0 &&
                std::fabs(cur_scale - host->last_raster_scale) > 1e-6)) {
            return;
          }
          host->deferred_paint = false;
          InvalidateNativeCanvas();
        });
        LiveWinUI3Canvases::Add(host);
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
  g_winui3_canvas_hosts.erase(this);
  if (host) {
    LiveWinUI3Canvases::Erase(host);
    if (host->pending_paint) {
      host->pending_paint = false;
      WinUI3CanvasQueue::Erase(host);
    }
    if (host->perf_has_bitmap) {
      host->perf_has_bitmap = false;
      winui3_perf::AddWriteableBitmap(-1);
    }
    if (host->xaml_root) {
      try {
        if (host->size_changed_token.value != 0) {
          host->xaml_root.SizeChanged(host->size_changed_token);
          host->size_changed_token = {};
        }
        if (host->loaded_token.value != 0) {
          host->xaml_root.Loaded(host->loaded_token);
          host->loaded_token = {};
        }
        if (host->observed_xaml_root && host->xaml_root_changed_token.value != 0) {
          host->observed_xaml_root.Changed(host->xaml_root_changed_token);
          host->xaml_root_changed_token = {};
        }
        host->observed_xaml_root = nullptr;
      } catch (...) {
      }
    }
  }
#endif
  if (host && host->pending_win32_refresh) {
    host->pending_win32_refresh = false;
    Win32CanvasQueue::Erase(host);
  }
  if (state_) {
    state_->platform_data = nullptr;
  }
  delete host;
}

namespace detail {

void FlushPendingWin32Canvases() {
  if (!Win32CanvasQueue::current || Win32CanvasQueue::current->entries.empty() ||
      Win32CanvasQueue::flushing) {
    return;
  }
  Win32CanvasQueue::flushing = true;
  auto dirty = std::move(Win32CanvasQueue::current->entries);
  Win32CanvasQueue::current->entries.clear();
  for (CanvasWin32Host* host : dirty) {
    if (!host) continue;
    host->pending_win32_refresh = false;
    if (!host->owner || !host->impl || !host->impl->platform || !host->impl->platform->hwnd) {
      continue;
    }
    HWND hwnd = host->impl->platform->hwnd;
    if (!IsWindow(hwnd)) continue;
    if (host->refresh_layered_fn) host->refresh_layered_fn(host->owner, hwnd);
    else InvalidateRect(hwnd, nullptr, FALSE);
  }
  Win32CanvasQueue::flushing = false;
}

}  // namespace detail

#ifdef NATIVEAPI_ENABLE_WINUI3
void FlushPendingWinUI3Canvases() {
  if (!WinUI3CanvasQueue::current || WinUI3CanvasQueue::current->entries.empty() ||
      WinUI3CanvasQueue::flushing) {
    return;
  }
  WinUI3CanvasQueue::flushing = true;
  auto dirty = std::move(WinUI3CanvasQueue::current->entries);
  WinUI3CanvasQueue::current->entries.clear();
  for (CanvasWin32Host* host : dirty) {
    if (!host) continue;
    host->pending_paint = false;
    if (!IsWinUI3CanvasAttached(host)) {
      host->deferred_paint = true;
      continue;
    }
    host->deferred_paint = false;
    if (host->owner && host->flush_winui3_fn) host->flush_winui3_fn(host->owner);
  }
  WinUI3CanvasQueue::flushing = false;
}

void RefreshWinUI3CanvasesForScale() {
  if (!LiveWinUI3Canvases::current || LiveWinUI3Canvases::current->entries.empty()) {
    return;
  }
  auto snapshot = LiveWinUI3Canvases::current->entries;
  for (CanvasWin32Host* host : snapshot) {
    if (!host || !host->owner || !host->flush_winui3_fn || !host->xaml_root) continue;
    if (!IsWinUI3CanvasAttached(host)) {
      host->deferred_paint = true;
      continue;
    }
    try {
      double current_scale = 0.0;
      if (auto xr = host->xaml_root.XamlRoot(); xr) {
        current_scale = (std::clamp)(xr.RasterizationScale(), 1.0, 4.0);
      }
      if (current_scale > 0.0 && std::fabs(current_scale - host->last_raster_scale) > 1e-4) {
        host->flush_winui3_fn(host->owner);
      }
    } catch (...) {
    }
  }
}

void ClearWinUI3CanvasBrushCache() {
  if (g_canvas_brush_cache) {
    g_canvas_brush_cache->entries.clear();
  }
}
#endif

void CanvasView::InvalidateNativeCanvas() {
  auto& impl = ViewInternal::Of(*this);
#ifdef NATIVEAPI_ENABLE_WINUI3
  auto* host = static_cast<CanvasWin32Host*>(state_ ? state_->platform_data : nullptr);
  if (host && host->xaml_root && host->xaml_path && state_) {
    if (View::IsUpdating() && !WinUI3CanvasQueue::flushing) {
      if (!host->pending_paint) {
        host->pending_paint = true;
        WinUI3CanvasQueue::Ensure().push_back(host);
      }
      return;
    }
    host->deferred_paint = false;
    const auto& s = *state_;
    const double w = host->xaml_root.ActualWidth() > 0.0 ? host->xaml_root.ActualWidth()
                                                         : impl.frame.width;
    const double h = host->xaml_root.ActualHeight() > 0.0 ? host->xaml_root.ActualHeight()
                                                          : impl.frame.height;
    const bool has_fill =
        (s.fill_kind == State::kFillSolid && s.fill_color.a > 0) ||
        ((s.fill_kind == State::kFillLinear || s.fill_kind == State::kFillRadial ||
          s.fill_kind == State::kFillAngular) &&
         !s.gradient_stops.empty());
    const uint32_t fill_rgba = PackColor(s.fill_color);
    const uint32_t stroke_rgba = PackColor(s.stroke_color);
    const bool effective_stroke = s.has_stroke && s.stroke_width > 0.0 && s.stroke_color.a > 0;

    double raster_scale = 1.5;
    bool has_raster_scale = false;
    try {
      if (host->test_scale_override > 0.0) {
        raster_scale = (std::clamp)(host->test_scale_override, 1.0, 4.0);
        has_raster_scale = true;
      } else if (auto xr = host->xaml_root.XamlRoot(); xr) {
        raster_scale = (std::clamp)(xr.RasterizationScale(), 1.0, 4.0);
        has_raster_scale = true;
        if (host->observed_xaml_root != xr) {
          if (host->observed_xaml_root && host->xaml_root_changed_token.value != 0) {
            host->observed_xaml_root.Changed(host->xaml_root_changed_token);
            host->xaml_root_changed_token = {};
          }
          host->observed_xaml_root = xr;
          host->xaml_root_changed_token = xr.Changed([this, host](auto const&, auto const&) {
            if (!state_ || !host->xaml_root) return;
            const bool scale_sensitive =
                !state_->antialiased || state_->fill_kind == State::kFillRadial ||
                state_->fill_kind == State::kFillAngular;
            if (!scale_sensitive) return;
            if (auto cur_xr = host->xaml_root.XamlRoot(); cur_xr) {
              const double cur_scale = (std::clamp)(cur_xr.RasterizationScale(), 1.0, 4.0);
              if (std::fabs(cur_scale - host->last_raster_scale) > 1e-6) {
                InvalidateNativeCanvas();
              }
            }
          });
        }
      }
    } catch (...) {
    }

    const bool antialiased_changed = !host->painted_once || s.antialiased != host->last_antialiased;
    const bool scale_changed =
        has_raster_scale && std::fabs(raster_scale - host->last_raster_scale) > 1e-6;
    const bool size_changed = !host->painted_once || w != host->last_w || h != host->last_h;
    bool path_changed =
        !host->painted_once || antialiased_changed || has_fill != host->last_has_fill ||
        s.even_odd != host->last_even_odd || !SameCommands(s.commands, host->last_commands) ||
        (s.commands.empty() && size_changed);

    bool fill_changed = !host->painted_once || antialiased_changed || s.fill_kind != host->last_fill_kind;
    if (!fill_changed) {
      if (s.fill_kind == State::kFillSolid) {
        fill_changed = fill_rgba != host->last_fill_rgba;
      } else if (s.fill_kind == State::kFillLinear) {
        fill_changed = s.gradient_start.x != host->last_grad_start.x ||
                       s.gradient_start.y != host->last_grad_start.y ||
                       s.gradient_end.x != host->last_grad_end.x ||
                       s.gradient_end.y != host->last_grad_end.y ||
                       !SameStops(s.gradient_stops, host->last_gradient_stops);
      } else if (s.fill_kind == State::kFillRadial || s.fill_kind == State::kFillAngular) {
        fill_changed = size_changed || path_changed || scale_changed ||
                       s.gradient_center.x != host->last_grad_center.x ||
                       s.gradient_center.y != host->last_grad_center.y ||
                       s.gradient_start_radius != host->last_grad_r0 ||
                       s.gradient_end_radius != host->last_grad_r1 ||
                       s.gradient_start_angle != host->last_grad_a0 ||
                       s.gradient_end_angle != host->last_grad_a1 ||
                       !SameStops(s.gradient_stops, host->last_gradient_stops);
      }
    }

    bool stroke_changed =
        !host->painted_once || antialiased_changed || effective_stroke != host->last_has_stroke ||
        (effective_stroke &&
         (stroke_rgba != host->last_stroke_rgba || s.stroke_width != host->last_stroke_width ||
          s.stroke_line_cap != host->last_stroke_line_cap ||
          s.stroke_line_join != host->last_stroke_line_join ||
          s.stroke_miter_limit != host->last_stroke_miter_limit ||
          s.stroke_dash_phase != host->last_stroke_dash_phase ||
          s.stroke_dashes != host->last_stroke_dashes));

    const bool aliased_redraw =
        !s.antialiased &&
        (antialiased_changed || size_changed || scale_changed || path_changed || fill_changed ||
         stroke_changed);

    if (!path_changed && !fill_changed && !stroke_changed && !aliased_redraw) {
      host->last_w = w;
      host->last_h = h;
      return;
    }

    const bool perf_on = winui3_perf::Enabled();
    const int64_t perf_t0 = perf_on ? winui3_perf::NowTicks() : 0;
    bool allocated_bitmap = false;
    try {
      namespace M = winrt::Microsoft::UI::Xaml::Media;
      auto ensure_xaml_image = [&]() {
        if (!host->xaml_image) {
          host->xaml_image = winrt::Microsoft::UI::Xaml::Controls::Image{};
          host->xaml_image.HorizontalAlignment(
              winrt::Microsoft::UI::Xaml::HorizontalAlignment::Left);
          host->xaml_image.VerticalAlignment(
              winrt::Microsoft::UI::Xaml::VerticalAlignment::Top);
          host->xaml_image.Stretch(M::Stretch::Fill);
          host->xaml_image.UseLayoutRounding(false);
          auto content_children =
              host->xaml_content ? host->xaml_content.Children() : host->xaml_root.Children();
          uint32_t path_index = 0;
          if (content_children.IndexOf(host->xaml_path, path_index)) {
            content_children.InsertAt(path_index, host->xaml_image);
          } else {
            content_children.InsertAt(0, host->xaml_image);
          }
        }
      };
      auto clear_xaml_image = [&]() {
        if (host->xaml_image) {
          host->xaml_image.Source(nullptr);
          host->xaml_image.Clip(nullptr);
        }
        if (host->perf_has_bitmap) {
          host->perf_has_bitmap = false;
          winui3_perf::AddWriteableBitmap(-1);
        }
      };

      if (path_changed) {
        const auto geom = BuildWinUIGeometry(s.commands, s.even_odd, has_fill, w, h);
        host->xaml_path.Data(geom);
      }

      if (!s.antialiased) {
        // WinUI 3 XAML Shapes::Path always anti-aliases via Direct2D per-primitive
        // AA and does not expose an aliased edge mode. Render fills, gradients, and
        // strokes into a RasterizationScale-matched WriteableBitmap with binary
        // edge coverage (SmoothingModeNone + PixelOffsetModeHighQuality) so path
        // coordinates stay exact while straight and curved edges have zero AA blend.
        host->xaml_path.Fill(nullptr);
        host->xaml_path.Stroke(nullptr);
        host->xaml_path.StrokeThickness(0.0);
        clear_xaml_image();

        if ((has_fill || effective_stroke) && w > 0.0 && h > 0.0) {
          EnsureGdiPlus();
          const int px_w =
              (std::clamp)(static_cast<int>(std::ceil(w * raster_scale)), 1, 4096);
          const int px_h =
              (std::clamp)(static_cast<int>(std::ceil(h * raster_scale)), 1, 4096);
          const double inv_scale = 1.0 / raster_scale;

          Gdiplus::Bitmap surface(px_w, px_h, PixelFormat32bppPARGB);
          {
            Gdiplus::Graphics g(&surface);
            g.SetSmoothingMode(Gdiplus::SmoothingModeNone);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
            g.Clear(Gdiplus::Color(0, 0, 0, 0));

            Gdiplus::GraphicsPath gdip_path(
                s.even_odd ? Gdiplus::FillModeAlternate : Gdiplus::FillModeWinding);
            BuildGdipPath(gdip_path, s.commands, static_cast<float>(px_w),
                          static_cast<float>(px_h), raster_scale);

            if (s.fill_kind == State::kFillSolid && s.fill_color.a > 0) {
              Gdiplus::SolidBrush brush(ToGdipColor(s.fill_color));
              g.FillPath(&brush, &gdip_path);
            } else if (s.fill_kind == State::kFillLinear && !s.gradient_stops.empty()) {
              const float sx = static_cast<float>(s.gradient_start.x * raster_scale);
              const float sy = static_cast<float>(s.gradient_start.y * raster_scale);
              float ex = static_cast<float>(s.gradient_end.x * raster_scale);
              float ey = static_cast<float>(s.gradient_end.y * raster_scale);
              if (std::fabs(ex - sx) < 1e-3f && std::fabs(ey - sy) < 1e-3f) {
                ex = sx + 1.0f;
              }
              Gdiplus::LinearGradientBrush brush(
                  Gdiplus::PointF(sx, sy), Gdiplus::PointF(ex, ey),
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
              g.FillPath(&brush, &gdip_path);
            } else if ((s.fill_kind == State::kFillRadial || s.fill_kind == State::kFillAngular) &&
                       !s.gradient_stops.empty()) {
              uint32_t lut[CanvasView::kGradientLutSize];
              BuildPremultipliedGradientLut(s.gradient_stops, 1.0, /*bgra_order=*/true, lut);
              const bool is_radial = (s.fill_kind == State::kFillRadial);
              auto sample_frac = [&](double dx, double dy) {
                return is_radial
                           ? RadialFraction(dx, dy, s.gradient_start_radius, s.gradient_end_radius)
                           : AngularFraction(dx, dy, s.gradient_start_angle, s.gradient_end_angle);
              };
              Gdiplus::Bitmap grad_bmp(px_w, px_h, PixelFormat32bppPARGB);
              Gdiplus::BitmapData grad_data{};
              Gdiplus::Rect lock_rect(0, 0, px_w, px_h);
              if (grad_bmp.LockBits(&lock_rect, Gdiplus::ImageLockModeWrite, PixelFormat32bppPARGB,
                                    &grad_data) == Gdiplus::Ok) {
                RasterizeGradientLut(static_cast<uint8_t*>(grad_data.Scan0), grad_data.Stride,
                                     px_w, px_h, inv_scale, s.gradient_center, lut,
                                     CanvasView::kGradientLutSize, sample_frac);
                grad_bmp.UnlockBits(&grad_data);
                Gdiplus::TextureBrush tex_brush(&grad_bmp, Gdiplus::WrapModeClamp);
                g.FillPath(&tex_brush, &gdip_path);
              }
            }

            if (effective_stroke) {
              const float pen_width_px =
                  (std::max)(1e-4f, static_cast<float>(s.stroke_width * raster_scale));
              Gdiplus::Pen pen(ToGdipColor(s.stroke_color), pen_width_px);
              ConfigureGdipPenStyle(pen, s.stroke_line_cap, s.stroke_line_join,
                                    s.stroke_miter_limit, s.stroke_width, s.stroke_dash_phase,
                                    s.stroke_dashes, /*apply_dashes=*/true);
              g.DrawPath(&pen, &gdip_path);
            }
          }

          M::Imaging::WriteableBitmap bmp(px_w, px_h);
          Gdiplus::BitmapData src_data{};
          Gdiplus::Rect lock_rect(0, 0, px_w, px_h);
          if (surface.LockBits(&lock_rect, Gdiplus::ImageLockModeRead, PixelFormat32bppPARGB,
                               &src_data) == Gdiplus::Ok) {
            if (auto buf = bmp.PixelBuffer(); buf) {
              auto* dst = buf.data();
              for (int py = 0; py < px_h; ++py) {
                std::memcpy(dst + static_cast<size_t>(py) * static_cast<size_t>(px_w) * 4u,
                            static_cast<const uint8_t*>(src_data.Scan0) +
                                static_cast<ptrdiff_t>(py) * src_data.Stride,
                            static_cast<size_t>(px_w) * 4u);
              }
              bmp.Invalidate();
            }
            surface.UnlockBits(&src_data);
          }

          ensure_xaml_image();
          const double img_w = static_cast<double>(px_w) / raster_scale;
          const double img_h = static_cast<double>(px_h) / raster_scale;
          host->xaml_image.UseLayoutRounding(false);
          host->xaml_image.Width(img_w);
          host->xaml_image.Height(img_h);
          host->xaml_image.Stretch(M::Stretch::Fill);
          if (img_w > w + 1e-6 || img_h > h + 1e-6) {
            M::RectangleGeometry clip;
            clip.Rect(winrt::Windows::Foundation::Rect{0.0f, 0.0f, static_cast<float>(w),
                                                       static_cast<float>(h)});
            host->xaml_image.Clip(clip);
          } else {
            host->xaml_image.Clip(nullptr);
          }
          host->xaml_image.Source(bmp);
          allocated_bitmap = true;
          host->perf_has_bitmap = true;
          winui3_perf::AddWriteableBitmap(1);
          if (!has_raster_scale) {
            host->deferred_paint = true;
          }
        }
      } else {
        if (fill_changed) {
          clear_xaml_image();
          if (s.fill_kind == State::kFillSolid && s.fill_color.a > 0) {
            host->xaml_path.Fill(CachedCanvasBrush(s.fill_color));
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
            EnsureGdiPlus();
            const int px_w =
                (std::clamp)(static_cast<int>(std::ceil(w * raster_scale)), 1, 2048);
            const int px_h =
                (std::clamp)(static_cast<int>(std::ceil(h * raster_scale)), 1, 2048);
            const double inv_scale = 1.0 / raster_scale;

            uint32_t lut[CanvasView::kGradientLutSize];
            BuildPremultipliedGradientLut(s.gradient_stops, 1.0, /*bgra_order=*/true, lut);
            const bool is_radial = (s.fill_kind == State::kFillRadial);
            auto sample_frac = [&](double dx, double dy) {
              return is_radial
                         ? RadialFraction(dx, dy, s.gradient_start_radius, s.gradient_end_radius)
                         : AngularFraction(dx, dy, s.gradient_start_angle, s.gradient_end_angle);
            };

            M::Imaging::WriteableBitmap bmp(px_w, px_h);
            if (s.commands.empty()) {
              // Fast path: full-rect gradient writes straight into the WriteableBitmap
              // pixel buffer without allocating two intermediate GDI+ bitmaps.
              if (auto buf = bmp.PixelBuffer(); buf) {
                RasterizeGradientLut(buf.data(), static_cast<ptrdiff_t>(px_w) * 4, px_w, px_h,
                                     inv_scale, s.gradient_center, lut,
                                     CanvasView::kGradientLutSize, sample_frac);
                bmp.Invalidate();
              }
            } else {
              Gdiplus::Bitmap grad_bmp(px_w, px_h, PixelFormat32bppPARGB);
              Gdiplus::BitmapData grad_data{};
              Gdiplus::Rect lock_rect(0, 0, px_w, px_h);
              if (grad_bmp.LockBits(&lock_rect, Gdiplus::ImageLockModeWrite, PixelFormat32bppPARGB,
                                    &grad_data) == Gdiplus::Ok) {
                RasterizeGradientLut(static_cast<uint8_t*>(grad_data.Scan0), grad_data.Stride,
                                     px_w, px_h, inv_scale, s.gradient_center, lut,
                                     CanvasView::kGradientLutSize, sample_frac);
                grad_bmp.UnlockBits(&grad_data);
              }

              // Clip radial/angular gradient to the exact anti-aliased Path/Shape.
              Gdiplus::Bitmap masked_bmp(px_w, px_h, PixelFormat32bppPARGB);
              {
                Gdiplus::Graphics g(&masked_bmp);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
                g.Clear(Gdiplus::Color(0, 0, 0, 0));
                Gdiplus::GraphicsPath gdip_path(
                    s.even_odd ? Gdiplus::FillModeAlternate : Gdiplus::FillModeWinding);
                BuildGdipPath(gdip_path, s.commands, static_cast<float>(px_w),
                              static_cast<float>(px_h), raster_scale);
                Gdiplus::TextureBrush tex_brush(&grad_bmp, Gdiplus::WrapModeClamp);
                g.FillPath(&tex_brush, &gdip_path);
              }

              Gdiplus::BitmapData src_data{};
              if (masked_bmp.LockBits(&lock_rect, Gdiplus::ImageLockModeRead, PixelFormat32bppPARGB,
                                      &src_data) == Gdiplus::Ok) {
                if (auto buf = bmp.PixelBuffer(); buf) {
                  auto* dst = buf.data();
                  for (int py = 0; py < px_h; ++py) {
                    std::memcpy(dst + static_cast<size_t>(py) * static_cast<size_t>(px_w) * 4u,
                                static_cast<const uint8_t*>(src_data.Scan0) +
                                    static_cast<ptrdiff_t>(py) * src_data.Stride,
                                static_cast<size_t>(px_w) * 4u);
                  }
                  bmp.Invalidate();
                }
                masked_bmp.UnlockBits(&src_data);
              }
            }
            ensure_xaml_image();
            const double img_w = static_cast<double>(px_w) / raster_scale;
            const double img_h = static_cast<double>(px_h) / raster_scale;
            host->xaml_image.UseLayoutRounding(false);
            host->xaml_image.Width(img_w);
            host->xaml_image.Height(img_h);
            host->xaml_image.Stretch(M::Stretch::Fill);
            if (img_w > w + 1e-6 || img_h > h + 1e-6) {
              M::RectangleGeometry clip;
              clip.Rect(winrt::Windows::Foundation::Rect{0.0f, 0.0f, static_cast<float>(w),
                                                         static_cast<float>(h)});
              host->xaml_image.Clip(clip);
            } else {
              host->xaml_image.Clip(nullptr);
            }
            host->xaml_image.Source(bmp);
            allocated_bitmap = true;
            host->perf_has_bitmap = true;
            winui3_perf::AddWriteableBitmap(1);
          } else {
            host->xaml_path.Fill(nullptr);
          }
        }

        if (stroke_changed) {
          if (effective_stroke) {
            host->xaml_path.Stroke(CachedCanvasBrush(s.stroke_color));
            host->xaml_path.StrokeThickness(s.stroke_width);
            const auto cap = ToWinUILineCap(s.stroke_line_cap);
            host->xaml_path.StrokeStartLineCap(cap);
            host->xaml_path.StrokeEndLineCap(cap);
            host->xaml_path.StrokeDashCap(cap);
            host->xaml_path.StrokeLineJoin(ToWinUILineJoin(s.stroke_line_join));
            host->xaml_path.StrokeMiterLimit(s.stroke_miter_limit);
            if (!s.stroke_dashes.empty()) {
              M::DoubleCollection dash_array;
              bool valid_ratios = true;
              for (double len : s.stroke_dashes) {
                const double ratio = len / s.stroke_width;
                if (!std::isfinite(ratio) || ratio < 0.0) {
                  valid_ratios = false;
                  break;
                }
                dash_array.Append((std::min)(ratio, 1e6));
              }
              const double offset_ratio = s.stroke_dash_phase / s.stroke_width;
              if (valid_ratios && std::isfinite(offset_ratio)) {
                host->xaml_path.StrokeDashArray(dash_array);
                host->xaml_path.StrokeDashOffset((std::clamp)(offset_ratio, 0.0, 1e6));
              } else {
                host->xaml_path.ClearValue(
                    winrt::Microsoft::UI::Xaml::Shapes::Shape::StrokeDashArrayProperty());
                host->xaml_path.StrokeDashOffset(0.0);
              }
            } else {
              host->xaml_path.ClearValue(
                  winrt::Microsoft::UI::Xaml::Shapes::Shape::StrokeDashArrayProperty());
              host->xaml_path.StrokeDashOffset(0.0);
            }
          } else {
            host->xaml_path.Stroke(nullptr);
            host->xaml_path.StrokeThickness(0.0);
            host->xaml_path.StrokeStartLineCap(M::PenLineCap::Flat);
            host->xaml_path.StrokeEndLineCap(M::PenLineCap::Flat);
            host->xaml_path.StrokeDashCap(M::PenLineCap::Flat);
            host->xaml_path.StrokeLineJoin(M::PenLineJoin::Miter);
            host->xaml_path.StrokeMiterLimit(10.0);
            host->xaml_path.ClearValue(
                winrt::Microsoft::UI::Xaml::Shapes::Shape::StrokeDashArrayProperty());
            host->xaml_path.StrokeDashOffset(0.0);
          }
        }
      }

      host->painted_once = true;
      host->last_antialiased = s.antialiased;
      host->last_raster_scale = has_raster_scale ? raster_scale : 0.0;
      host->last_w = w;
      host->last_h = h;
      if (path_changed) {
        host->last_has_fill = has_fill;
        host->last_even_odd = s.even_odd;
        host->last_commands = s.commands;
      }
      if (fill_changed || aliased_redraw) {
        host->last_fill_kind = s.fill_kind;
        host->last_fill_rgba = fill_rgba;
        host->last_gradient_stops = s.gradient_stops;
        host->last_grad_start = s.gradient_start;
        host->last_grad_end = s.gradient_end;
        host->last_grad_center = s.gradient_center;
        host->last_grad_r0 = s.gradient_start_radius;
        host->last_grad_r1 = s.gradient_end_radius;
        host->last_grad_a0 = s.gradient_start_angle;
        host->last_grad_a1 = s.gradient_end_angle;
      }
      if (stroke_changed || aliased_redraw) {
        host->last_has_stroke = effective_stroke;
        host->last_stroke_rgba = stroke_rgba;
        host->last_stroke_width = effective_stroke ? s.stroke_width : 0.0;
        host->last_stroke_line_cap = effective_stroke ? s.stroke_line_cap : StrokeLineCap::Butt;
        host->last_stroke_line_join = effective_stroke ? s.stroke_line_join : StrokeLineJoin::Miter;
        host->last_stroke_miter_limit = effective_stroke ? s.stroke_miter_limit : 10.0;
        host->last_stroke_dash_phase = effective_stroke ? s.stroke_dash_phase : 0.0;
        if (effective_stroke) {
          host->last_stroke_dashes = s.stroke_dashes;
        } else {
          host->last_stroke_dashes.clear();
        }
      }
      if (host->xaml_root.IsLoaded()) {
        host->xaml_path.InvalidateArrange();
        if (allocated_bitmap && host->xaml_image) {
          host->xaml_image.InvalidateArrange();
        }
        detail::MarkWinUI3RootDirty(&impl);
      }
    } catch (...) {
    }
    if (perf_on) {
      winui3_perf::RecordSince(perf_t0, "canvasPaint", allocated_bitmap ? 1 : 0);
    }
    return;
  }
#endif
  if (impl.platform && impl.platform->hwnd) {
    auto* host = static_cast<CanvasWin32Host*>(state_ ? state_->platform_data : nullptr);
    if (host && View::IsUpdating() && !Win32CanvasQueue::flushing) {
      if (!host->pending_win32_refresh) {
        host->pending_win32_refresh = true;
        Win32CanvasQueue::Ensure().push_back(host);
      }
      return;
    }
    if (host && host->refresh_layered_fn) {
      host->refresh_layered_fn(this, impl.platform->hwnd);
    } else {
      InvalidateRect(impl.platform->hwnd, nullptr, FALSE);
    }
  }
}

bool CanvasView::IsAntialiasingControlSupported() {
  return true;
}

bool CanvasView::IsNativeAntialiasingControlSupported() const {
  const auto& impl = ViewInternal::Of(*this);
  if (!impl.platform) {
    return false;
  }
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (impl.platform->xaml) {
    const auto* host = static_cast<const CanvasWin32Host*>(state_ ? state_->platform_data : nullptr);
    return host && host->xaml_root && host->xaml_path;
  }
#endif
  return impl.platform->hwnd != nullptr && IsWindow(impl.platform->hwnd) != FALSE;
}

namespace detail {

namespace {

void CompositePargbOverOpaqueBg(const uint8_t* src_pargb,
                                ptrdiff_t src_stride,
                                int width_px,
                                int height_px,
                                Color bg,
                                std::vector<uint8_t>& out_bgra) {
  out_bgra.resize(static_cast<size_t>(width_px) * static_cast<size_t>(height_px) * 4u);
  for (int py = 0; py < height_px; ++py) {
    const uint8_t* src_row = src_pargb + static_cast<ptrdiff_t>(py) * src_stride;
    uint8_t* dst_row =
        out_bgra.data() + static_cast<size_t>(py) * static_cast<size_t>(width_px) * 4u;
    for (int px = 0; px < width_px; ++px) {
      const uint8_t pb = src_row[px * 4 + 0];
      const uint8_t pg = src_row[px * 4 + 1];
      const uint8_t pr = src_row[px * 4 + 2];
      const uint8_t a = src_row[px * 4 + 3];
      const uint32_t inv_a = 255u - static_cast<uint32_t>(a);
      dst_row[px * 4 + 0] = static_cast<uint8_t>(
          (std::min)(255u,
                     static_cast<uint32_t>(pb) + (static_cast<uint32_t>(bg.b) * inv_a + 127u) / 255u));
      dst_row[px * 4 + 1] = static_cast<uint8_t>(
          (std::min)(255u,
                     static_cast<uint32_t>(pg) + (static_cast<uint32_t>(bg.g) * inv_a + 127u) / 255u));
      dst_row[px * 4 + 2] = static_cast<uint8_t>(
          (std::min)(255u,
                     static_cast<uint32_t>(pr) + (static_cast<uint32_t>(bg.r) * inv_a + 127u) / 255u));
      dst_row[px * 4 + 3] = 255u;
    }
  }
}

}  // namespace

bool RenderWin32CanvasViewToBgraForTest(CanvasView& canvas,
                                        int width_px,
                                        int height_px,
                                        double scale,
                                        Color bg,
                                        std::vector<uint8_t>& out_bgra) {
  if (width_px <= 0 || height_px <= 0 || scale <= 0.0) {
    return false;
  }
  auto& impl = ViewInternal::Of(canvas);
  if (!impl.platform || impl.platform->xaml || !impl.platform->hwnd) {
    return false;
  }
  auto* host =
      reinterpret_cast<CanvasWin32Host*>(GetWindowLongPtrW(impl.platform->hwnd, GWLP_USERDATA));
  if (!host || !host->render_bitmap_fn) {
    return false;
  }
  EnsureGdiPlus();
  Gdiplus::Bitmap back_buffer(width_px, height_px, PixelFormat32bppPARGB);
  host->render_bitmap_fn(&canvas, back_buffer, width_px, height_px, scale, /*transparent_bg=*/true);
  Gdiplus::BitmapData bd{};
  Gdiplus::Rect lock_rect(0, 0, width_px, height_px);
  if (back_buffer.LockBits(&lock_rect, Gdiplus::ImageLockModeRead, PixelFormat32bppPARGB, &bd) !=
      Gdiplus::Ok) {
    return false;
  }
  CompositePargbOverOpaqueBg(static_cast<const uint8_t*>(bd.Scan0), bd.Stride, width_px, height_px,
                             bg, out_bgra);
  back_buffer.UnlockBits(&bd);
  return true;
}

#ifdef NATIVEAPI_ENABLE_WINUI3
bool InspectWinUI3CanvasViewForTest(CanvasView& canvas,
                                    double scale_override,
                                    Color bg,
                                    int& out_px_w,
                                    int& out_px_h,
                                    bool& out_uses_xaml_path_fill,
                                    bool& out_uses_xaml_path_stroke,
                                    bool& out_has_bitmap,
                                    std::vector<uint8_t>& out_bgra) {
  out_px_w = 0;
  out_px_h = 0;
  out_uses_xaml_path_fill = false;
  out_uses_xaml_path_stroke = false;
  out_has_bitmap = false;
  out_bgra.clear();

  auto& impl = ViewInternal::Of(canvas);
  if (!impl.platform || !impl.platform->xaml) {
    return false;
  }
  auto it = g_winui3_canvas_hosts.find(&canvas);
  if (it == g_winui3_canvas_hosts.end() || !it->second) {
    return false;
  }
  CanvasWin32Host* host = it->second;
  if (!host->xaml_root || !host->xaml_path || !host->flush_winui3_fn) {
    return false;
  }

  host->test_scale_override = scale_override;
  host->flush_winui3_fn(&canvas);
  host->test_scale_override = 0.0;

  try {
    out_uses_xaml_path_fill = (host->xaml_path.Fill() != nullptr);
    out_uses_xaml_path_stroke =
        (host->xaml_path.Stroke() != nullptr && host->xaml_path.StrokeThickness() > 0.0);
    if (host->xaml_image && host->xaml_image.Source()) {
      if (auto bmp =
              host->xaml_image.Source()
                  .try_as<winrt::Microsoft::UI::Xaml::Media::Imaging::WriteableBitmap>();
          bmp) {
        out_px_w = bmp.PixelWidth();
        out_px_h = bmp.PixelHeight();
        if (auto buf = bmp.PixelBuffer();
            buf && out_px_w > 0 && out_px_h > 0 &&
            buf.Length() >= static_cast<uint32_t>(out_px_w * out_px_h * 4)) {
          out_has_bitmap = true;
          CompositePargbOverOpaqueBg(buf.data(), static_cast<ptrdiff_t>(out_px_w) * 4, out_px_w,
                                     out_px_h, bg, out_bgra);
        }
      }
    }
    return true;
  } catch (...) {
    return false;
  }
}
#endif

}  // namespace detail

}  // namespace nativeapi
