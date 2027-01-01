// Classic Win32 / GDI+ CanvasView stroke rendering pixel regression test.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "../src/application.h"
#include "../src/canvas_view.h"
#include "../src/platform/windows/dpi_utils_windows.h"
#include "../src/view.h"
#include "../src/window.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <vector>

using nativeapi::Application;
using nativeapi::CanvasStrokeStyle;
using nativeapi::CanvasView;
using nativeapi::Color;
using nativeapi::PathCommand;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::StrokeDash;
using nativeapi::StrokeLineCap;
using nativeapi::StrokeLineJoin;
using nativeapi::View;
using nativeapi::ViewBackend;
using nativeapi::Window;

namespace {

constexpr int kCanvasW = 120;
constexpr int kCanvasH = 80;

struct RenderedCanvas {
  int px_w = 0;
  int px_h = 0;
  double scale = 1.0;
  std::vector<uint8_t> bgra;

  uint8_t RedAt(int lx, int ly) const {
    const int px =
        std::clamp(static_cast<int>(std::floor((static_cast<double>(lx) + 0.5) * scale)), 0,
                   px_w - 1);
    const int py =
        std::clamp(static_cast<int>(std::floor((static_cast<double>(ly) + 0.5) * scale)), 0,
                   px_h - 1);
    return bgra[(static_cast<size_t>(py) * static_cast<size_t>(px_w) + static_cast<size_t>(px)) *
                    4u +
                2u];
  }

  bool IsPainted(int lx, int ly) const { return RedAt(lx, ly) >= 160; }
  bool IsEmpty(int lx, int ly) const { return RedAt(lx, ly) <= 15; }
};

RenderedCanvas RenderCanvasWin32(const std::shared_ptr<CanvasView>& canvas) {
  RenderedCanvas out;
  HWND hwnd = static_cast<HWND>(canvas->GetNativeObject());
  if (!hwnd || !IsWindow(hwnd)) {
    return out;
  }
  RECT rc{};
  GetClientRect(hwnd, &rc);
  out.px_w = rc.right - rc.left;
  out.px_h = rc.bottom - rc.top;
  const double s = nativeapi::GetScaleFactorForWindow(hwnd);
  out.scale = s > 0.0 ? s : 1.0;
  if (out.px_w <= 0 || out.px_h <= 0) {
    return out;
  }

  HDC screen_dc = GetDC(nullptr);
  HDC mem_dc = screen_dc ? CreateCompatibleDC(screen_dc) : nullptr;
  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = out.px_w;
  bmi.bmiHeader.biHeight = -out.px_h;  // top-down DIB
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP dib =
      mem_dc ? CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
  if (dib && bits) {
    const size_t byte_count =
        static_cast<size_t>(out.px_w) * static_cast<size_t>(out.px_h) * 4u;
    std::memset(bits, 0, byte_count);
    HGDIOBJ old = SelectObject(mem_dc, dib);
    SendMessageW(hwnd, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(mem_dc), PRF_CLIENT);
    out.bgra.resize(byte_count);
    std::memcpy(out.bgra.data(), bits, byte_count);
    SelectObject(mem_dc, old);
  }
  if (dib) DeleteObject(dib);
  if (mem_dc) DeleteDC(mem_dc);
  if (screen_dc) ReleaseDC(nullptr, screen_dc);
  return out;
}

std::vector<PathCommand> MakeHorizontalLine(double x0, double x1, double y) {
  return {
      PathCommand{0, x0, y, 0, 0, 0, 0},
      PathCommand{1, x1, y, 0, 0, 0, 0},
  };
}

std::vector<PathCommand> MakeAcuteV() {
  return {
      PathCommand{0, 40.0, 74.0, 0, 0, 0, 0},
      PathCommand{1, 60.0, 26.0, 0, 0, 0, 0},
      PathCommand{1, 80.0, 74.0, 0, 0, 0, 0},
  };
}

std::vector<PathCommand> MakeClosedRect(double x0, double y0, double x1, double y1) {
  return {
      PathCommand{0, x0, y0, 0, 0, 0, 0},
      PathCommand{1, x1, y0, 0, 0, 0, 0},
      PathCommand{1, x1, y1, 0, 0, 0, 0},
      PathCommand{1, x0, y1, 0, 0, 0, 0},
      PathCommand{3, 0, 0, 0, 0, 0, 0},
  };
}

}  // namespace

int main() {
  Application::GetInstance();
  const ViewBackend prev_backend = View::GetDefaultBackend();
  View::SetDefaultBackend(ViewBackend::Native);

  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{static_cast<double>(kCanvasW), static_cast<double>(kCanvasH)});
  auto root = window->GetContentView();
  auto canvas = std::make_shared<CanvasView>();
  check(canvas->GetBackend() == ViewBackend::Native, "Win32 CanvasView uses Native backend");
  if (root) {
    root->AddSubview(canvas);
  }
  canvas->SetFrame(nativeapi::Rectangle{0.0, 0.0, static_cast<double>(kCanvasW),
                             static_cast<double>(kCanvasH)});

  const Color kRed = Color::FromRGBA(255, 0, 0, 255);
  const double kNaN = std::numeric_limits<double>::quiet_NaN();

  // Orientation sanity check.
  canvas->SetPath(MakeHorizontalLine(20.0, 100.0, 15.0));
  canvas->SetStroke(kRed, 6.0);
  {
    auto img = RenderCanvasWin32(canvas);
    check(img.px_w > 0 && img.px_h > 0, "Win32 CanvasView produces non-empty DIB");
    check(img.IsPainted(60, 15) && img.IsEmpty(60, 65),
          "Win32 GDI+ top-down orientation sanity");
  }

  // 1. Open polyline line caps (width=20, half=10, endpoints at x=30 and x=90).
  canvas->SetPath(MakeHorizontalLine(30.0, 90.0, 40.0));
  {
    CanvasStrokeStyle st{20.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 0.0};
    canvas->SetStrokeStyle(kRed, st, {});
    auto img = RenderCanvasWin32(canvas);
    check(img.IsEmpty(23, 40) && img.IsPainted(35, 40) && img.IsEmpty(97, 40),
          "Win32 GDI+ Butt cap terminates flush");
  }
  {
    CanvasStrokeStyle st{20.0, StrokeLineCap::Square, StrokeLineJoin::Miter, 10.0, 0.0};
    canvas->SetStrokeStyle(kRed, st, {});
    auto img = RenderCanvasWin32(canvas);
    check(img.IsPainted(23, 40) && img.IsPainted(22, 32) && img.IsEmpty(17, 40) &&
              img.IsPainted(97, 40) && img.IsPainted(98, 48) && img.IsEmpty(103, 40),
          "Win32 GDI+ Square cap extends half-width with sharp corners");
  }
  {
    CanvasStrokeStyle st{20.0, StrokeLineCap::Round, StrokeLineJoin::Miter, 10.0, 0.0};
    canvas->SetStrokeStyle(kRed, st, {});
    auto img = RenderCanvasWin32(canvas);
    check(img.IsPainted(23, 40) && img.IsEmpty(22, 32) && img.IsEmpty(17, 40) &&
              img.IsPainted(97, 40) && img.IsEmpty(98, 48),
          "Win32 GDI+ Round cap extends semicircle");
  }

  // 2. Sharp acute angle join & miter limit (ratio = 2.6, width = 12).
  canvas->SetPath(MakeAcuteV());
  {
    CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 0.0};
    canvas->SetStrokeStyle(kRed, st, {});
    auto img = RenderCanvasWin32(canvas);
    check(img.IsPainted(60, 15) && img.IsPainted(60, 26),
          "Win32 GDI+ Miter join draws spike within miter_limit");
  }
  {
    CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 2.0, 0.0};
    canvas->SetStrokeStyle(kRed, st, {});
    auto img = RenderCanvasWin32(canvas);
    check(img.IsEmpty(60, 15) && img.IsEmpty(60, 21) && img.IsPainted(60, 26),
          "Win32 GDI+ Miter join (LineJoinMiterClipped) bevels above miter_limit");
  }
  {
    CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Bevel, 10.0, 0.0};
    canvas->SetStrokeStyle(kRed, st, {});
    auto img = RenderCanvasWin32(canvas);
    check(img.IsEmpty(60, 15) && img.IsEmpty(60, 22) && img.IsPainted(60, 26),
          "Win32 GDI+ Bevel join flattens corner");
  }
  {
    CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Round, 10.0, 0.0};
    canvas->SetStrokeStyle(kRed, st, {});
    auto img = RenderCanvasWin32(canvas);
    check(img.IsEmpty(60, 15) && img.IsPainted(60, 22) && img.IsPainted(60, 26),
          "Win32 GDI+ Round join draws circular cap");
  }

  // 3. Closed rectangle outer edges & clipping.
  canvas->SetPath(MakeClosedRect(20.0, 16.0, 100.0, 64.0));
  {
    CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 0.0};
    canvas->SetStrokeStyle(kRed, st, {});
    auto img = RenderCanvasWin32(canvas);
    check(img.IsPainted(16, 12) && img.IsPainted(60, 12) && img.IsEmpty(60, 40),
          "Win32 GDI+ closed rect Miter outer edge");
  }
  {
    CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Bevel, 10.0, 0.0};
    canvas->SetStrokeStyle(kRed, st, {});
    auto img = RenderCanvasWin32(canvas);
    check(img.IsEmpty(16, 12) && img.IsPainted(60, 12) && img.IsEmpty(60, 40),
          "Win32 GDI+ closed rect Bevel trims corner");
  }
  canvas->SetClipToBounds(true);
  canvas->SetPath(MakeHorizontalLine(-10.0, 40.0, 40.0));
  canvas->SetStrokeStyle(
      kRed, CanvasStrokeStyle{12.0, StrokeLineCap::Square, StrokeLineJoin::Miter, 10.0, 0.0}, {});
  {
    auto img = RenderCanvasWin32(canvas);
    check(img.IsPainted(2, 40) && img.IsEmpty(60, 40),
          "Win32 GDI+ clipped stroke stays within client bounds");
  }

  // 4. Cubic Bezier curve stroke.
  canvas->SetPath({
      PathCommand{0, 10.0, 65.0, 0, 0, 0, 0},
      PathCommand{2, 30.0, 5.0, 90.0, 5.0, 110.0, 65.0},
  });
  canvas->SetStrokeStyle(
      kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Round, StrokeLineJoin::Round, 10.0, 0.0}, {});
  {
    auto img = RenderCanvasWin32(canvas);
    check(img.IsPainted(60, 20) && img.IsEmpty(60, 55),
          "Win32 GDI+ cubic Bezier curve stroke");
  }

  // 5. Dash pattern, phase (0, +20, +10, -10), odd doubling, dotted {0, 20}, invalid fallback.
  canvas->SetPath(MakeHorizontalLine(10.0, 110.0, 40.0));
  const std::vector<StrokeDash> dash20 = {StrokeDash{20.0}, StrokeDash{20.0}};
  {
    canvas->SetStrokeStyle(
        kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 0.0},
        dash20);
    auto img = RenderCanvasWin32(canvas);
    check(img.IsPainted(20, 40) && img.IsEmpty(40, 40) && img.IsPainted(60, 40) &&
              img.IsEmpty(80, 40),
          "Win32 GDI+ dash {20,20} phase=0");
  }
  {
    canvas->SetStrokeStyle(
        kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 20.0},
        dash20);
    auto img = RenderCanvasWin32(canvas);
    check(img.IsEmpty(20, 40) && img.IsPainted(40, 40) && img.IsEmpty(60, 40),
          "Win32 GDI+ dash {20,20} phase=20");
  }
  {
    canvas->SetStrokeStyle(
        kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 10.0},
        dash20);
    auto img = RenderCanvasWin32(canvas);
    check(img.IsPainted(15, 40) && img.IsEmpty(30, 40) && img.IsPainted(50, 40),
          "Win32 GDI+ dash {20,20} phase=10");
  }
  {
    canvas->SetStrokeStyle(
        kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, -10.0},
        dash20);
    auto img = RenderCanvasWin32(canvas);
    check(img.IsEmpty(15, 40) && img.IsPainted(30, 40) && img.IsEmpty(50, 40),
          "Win32 GDI+ dash {20,20} negative phase=-10 wraps to 30");
  }
  {
    canvas->SetStrokeStyle(
        kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 20.0},
        {StrokeDash{20.0}});
    auto img = RenderCanvasWin32(canvas);
    check(img.IsEmpty(20, 40) && img.IsPainted(40, 40),
          "Win32 GDI+ odd dash {20} doubles and applies phase=20");
  }
  {
    canvas->SetStrokeStyle(
        kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Round, StrokeLineJoin::Miter, 10.0, 0.0},
        {StrokeDash{0.0}, StrokeDash{20.0}});
    auto img = RenderCanvasWin32(canvas);
    check(img.IsPainted(30, 40) && img.IsEmpty(40, 40) && img.IsPainted(50, 40),
          "Win32 GDI+ dotted {0,20} with Round cap renders dots");
  }
  {
    canvas->SetStrokeStyle(
        kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 5.0},
        {StrokeDash{kNaN}, StrokeDash{10.0}});
    auto img = RenderCanvasWin32(canvas);
    check(img.IsPainted(20, 40) && img.IsPainted(40, 40),
          "Win32 GDI+ invalid NaN dash falls back to solid");
  }

  // 6. Consecutive switch back to legacy SetStroke and ClearStroke leaves zero residual state.
  canvas->SetStrokeStyle(
      kRed, CanvasStrokeStyle{20.0, StrokeLineCap::Round, StrokeLineJoin::Bevel, 2.0, 10.0},
      dash20);
  canvas->SetPath(MakeHorizontalLine(30.0, 90.0, 40.0));
  canvas->SetStroke(kRed, 12.0);
  {
    auto img = RenderCanvasWin32(canvas);
    check(img.IsEmpty(27, 40) && img.IsPainted(40, 40) && img.IsPainted(60, 40),
          "Win32 GDI+ legacy SetStroke resets dashes and caps");
  }
  canvas->SetPath(MakeAcuteV());
  {
    auto img = RenderCanvasWin32(canvas);
    check(img.IsPainted(60, 15),
          "Win32 GDI+ legacy SetStroke restores Miter join and default miter_limit=10");
  }
  canvas->ClearStroke();
  {
    auto img = RenderCanvasWin32(canvas);
    check(img.IsEmpty(60, 26) && img.IsEmpty(60, 15),
          "Win32 GDI+ ClearStroke leaves no residual stroke");
  }

  if (root) {
    root->RemoveSubview(canvas);
  }
  window->Close();
  View::SetDefaultBackend(prev_backend);

  if (failures == 0) {
    std::cout << "canvas_view_stroke_windows_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
