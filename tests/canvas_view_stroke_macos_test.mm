#include "../src/application.h"
#include "../src/canvas_view.h"
#include "../src/view.h"

#import <Cocoa/Cocoa.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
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
using nativeapi::StrokeDash;
using nativeapi::StrokeLineCap;
using nativeapi::StrokeLineJoin;

namespace {

constexpr int kCanvasW = 120;
constexpr int kCanvasH = 80;

struct RenderedCanvas {
  int px_w = 0;
  int px_h = 0;
  int scale = 1;
  std::vector<uint8_t> rgba;

  uint8_t AlphaAt(int lx, int ly) const {
    const int px = std::clamp(lx * scale + scale / 2, 0, px_w - 1);
    const int py = std::clamp(ly * scale + scale / 2, 0, px_h - 1);
    return rgba[(static_cast<size_t>(py) * static_cast<size_t>(px_w) + static_cast<size_t>(px)) *
                    4u +
                3u];
  }

  bool IsPainted(int lx, int ly) const { return AlphaAt(lx, ly) >= 160; }
  bool IsEmpty(int lx, int ly) const { return AlphaAt(lx, ly) <= 15; }
};

RenderedCanvas RenderCanvas(const std::shared_ptr<CanvasView>& canvas, int scale) {
  RenderedCanvas out;
  out.scale = scale;
  out.px_w = kCanvasW * scale;
  out.px_h = kCanvasH * scale;
  out.rgba.assign(static_cast<size_t>(out.px_w) * static_cast<size_t>(out.px_h) * 4u, 0u);

  NSView* view = (__bridge NSView*)canvas->GetNativeObject();
  if (!view) {
    return out;
  }
  view.frame = NSMakeRect(0, 0, kCanvasW, kCanvasH);

  CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CGContextRef cg = CGBitmapContextCreate(
      out.rgba.data(), static_cast<size_t>(out.px_w), static_cast<size_t>(out.px_h), 8,
      static_cast<size_t>(out.px_w) * 4u, cs,
      static_cast<uint32_t>(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big);
  CGColorSpaceRelease(cs);
  if (!cg) {
    return out;
  }

  CGContextScaleCTM(cg, static_cast<CGFloat>(scale), static_cast<CGFloat>(scale));
  NSGraphicsContext* ns_ctx = [NSGraphicsContext graphicsContextWithCGContext:cg flipped:NO];
  [NSGraphicsContext saveGraphicsState];
  [NSGraphicsContext setCurrentContext:ns_ctx];
  [view displayRectIgnoringOpacity:view.bounds inContext:ns_ctx];
  [NSGraphicsContext restoreGraphicsState];
  CGContextRelease(cg);
  return out;
}

std::vector<PathCommand> MakeHorizontalLine(double x0, double x1, double y) {
  return {
      PathCommand{0, x0, y, 0, 0, 0, 0},
      PathCommand{1, x1, y, 0, 0, 0, 0},
  };
}

std::vector<PathCommand> MakeAcuteV() {
  // 5-12-13 triangle arms: 1 / sin(theta / 2) = 13 / 5 = 2.6 exactly.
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
  @autoreleasepool {
    Application::GetInstance();
    int failures = 0;
    auto check = [&](bool ok, const char* what) {
      if (!ok) {
        std::cerr << "FAIL: " << what << std::endl;
        ++failures;
      }
    };

    const Color kRed = Color::FromRGBA(255, 0, 0, 255);
    const double kNaN = std::numeric_limits<double>::quiet_NaN();
    auto canvas = std::make_shared<CanvasView>();
    canvas->SetFrame(Rectangle{0.0, 0.0, static_cast<double>(kCanvasW),
                               static_cast<double>(kCanvasH)});

    auto run_scale_suite = [&](int scale) {
      // Orientation sanity check (top-left origin, y down).
      canvas->SetPath(MakeHorizontalLine(20.0, 100.0, 15.0));
      canvas->SetStroke(kRed, 6.0);
      {
        auto img = RenderCanvas(canvas, scale);
        check(img.IsPainted(60, 15) && img.IsEmpty(60, 65),
              "macOS top-down orientation sanity");
      }

      // 1. Open polyline line caps (width=20, half=10, endpoints at x=30 and x=90).
      canvas->SetPath(MakeHorizontalLine(30.0, 90.0, 40.0));
      {
        CanvasStrokeStyle st{20.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 0.0};
        canvas->SetStrokeStyle(kRed, st, {});
        auto img = RenderCanvas(canvas, scale);
        check(img.IsEmpty(23, 40) && img.IsPainted(35, 40) && img.IsEmpty(97, 40),
              "macOS Butt cap terminates flush at endpoints");
      }
      {
        CanvasStrokeStyle st{20.0, StrokeLineCap::Square, StrokeLineJoin::Miter, 10.0, 0.0};
        canvas->SetStrokeStyle(kRed, st, {});
        auto img = RenderCanvas(canvas, scale);
        check(img.IsPainted(23, 40) && img.IsPainted(22, 32) && img.IsEmpty(17, 40) &&
                  img.IsPainted(97, 40) && img.IsPainted(98, 48) && img.IsEmpty(103, 40),
              "macOS Square cap extends half-width with sharp corners");
      }
      {
        CanvasStrokeStyle st{20.0, StrokeLineCap::Round, StrokeLineJoin::Miter, 10.0, 0.0};
        canvas->SetStrokeStyle(kRed, st, {});
        auto img = RenderCanvas(canvas, scale);
        check(img.IsPainted(23, 40) && img.IsEmpty(22, 32) && img.IsEmpty(17, 40) &&
                  img.IsPainted(97, 40) && img.IsEmpty(98, 48),
              "macOS Round cap extends semicircle without square corner");
      }

      // 2. Sharp acute angle join & miter limit (ratio = 2.6, width = 12).
      canvas->SetPath(MakeAcuteV());
      {
        CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 0.0};
        canvas->SetStrokeStyle(kRed, st, {});
        auto img = RenderCanvas(canvas, scale);
        check(img.IsPainted(60, 15) && img.IsPainted(60, 26),
              "macOS Miter join draws spike when ratio <= miter_limit");
      }
      {
        CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 2.0, 0.0};
        canvas->SetStrokeStyle(kRed, st, {});
        auto img = RenderCanvas(canvas, scale);
        check(img.IsEmpty(60, 15) && img.IsEmpty(60, 21) && img.IsPainted(60, 26),
              "macOS Miter join falls back to bevel when ratio > miter_limit");
      }
      {
        CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Bevel, 10.0, 0.0};
        canvas->SetStrokeStyle(kRed, st, {});
        auto img = RenderCanvas(canvas, scale);
        check(img.IsEmpty(60, 15) && img.IsEmpty(60, 22) && img.IsPainted(60, 26),
              "macOS Bevel join flattens corner");
      }
      {
        CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Round, 10.0, 0.0};
        canvas->SetStrokeStyle(kRed, st, {});
        auto img = RenderCanvas(canvas, scale);
        check(img.IsEmpty(60, 15) && img.IsPainted(60, 22) && img.IsPainted(60, 26),
              "macOS Round join draws circular cap at vertex");
      }

      // 3. Closed rectangle outer edges & clipping.
      canvas->SetPath(MakeClosedRect(20.0, 16.0, 100.0, 64.0));
      {
        CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 0.0};
        canvas->SetStrokeStyle(kRed, st, {});
        auto img = RenderCanvas(canvas, scale);
        check(img.IsPainted(16, 12) && img.IsPainted(60, 12) && img.IsEmpty(60, 40),
              "macOS closed rectangle Miter outer edge and corner");
      }
      {
        CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Bevel, 10.0, 0.0};
        canvas->SetStrokeStyle(kRed, st, {});
        auto img = RenderCanvas(canvas, scale);
        check(img.IsEmpty(16, 12) && img.IsPainted(60, 12) && img.IsEmpty(60, 40),
              "macOS closed rectangle Bevel trims outer corner");
      }
      canvas->SetClipToBounds(true);
      canvas->SetPath(MakeHorizontalLine(-10.0, 40.0, 40.0));
      canvas->SetStrokeStyle(
          kRed, CanvasStrokeStyle{12.0, StrokeLineCap::Square, StrokeLineJoin::Miter, 10.0, 0.0},
          {});
      {
        auto img = RenderCanvas(canvas, scale);
        check(img.IsPainted(2, 40) && img.IsEmpty(60, 40),
              "macOS clipped stroke stays inside view bounds");
      }

      // 4. Cubic Bezier curve stroke.
      canvas->SetPath({
          PathCommand{0, 10.0, 65.0, 0, 0, 0, 0},
          PathCommand{2, 30.0, 5.0, 90.0, 5.0, 110.0, 65.0},
      });
      canvas->SetStrokeStyle(
          kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Round, StrokeLineJoin::Round, 10.0, 0.0},
          {});
      {
        auto img = RenderCanvas(canvas, scale);
        check(img.IsPainted(60, 20) && img.IsEmpty(60, 55),
              "macOS cubic Bezier curve stroke renders along curve");
      }

      // 5. Dash pattern, phase (0, +20, +10, -10), odd doubling, dotted {0, 20}, invalid fallback.
      canvas->SetPath(MakeHorizontalLine(10.0, 110.0, 40.0));
      const std::vector<StrokeDash> dash20 = {StrokeDash{20.0}, StrokeDash{20.0}};
      {
        canvas->SetStrokeStyle(
            kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 0.0},
            dash20);
        auto img = RenderCanvas(canvas, scale);
        check(img.IsPainted(20, 40) && img.IsEmpty(40, 40) && img.IsPainted(60, 40) &&
                  img.IsEmpty(80, 40),
              "macOS dash {20,20} phase=0");
      }
      {
        canvas->SetStrokeStyle(
            kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 20.0},
            dash20);
        auto img = RenderCanvas(canvas, scale);
        check(img.IsEmpty(20, 40) && img.IsPainted(40, 40) && img.IsEmpty(60, 40),
              "macOS dash {20,20} phase=20");
      }
      {
        canvas->SetStrokeStyle(
            kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 10.0},
            dash20);
        auto img = RenderCanvas(canvas, scale);
        check(img.IsPainted(15, 40) && img.IsEmpty(30, 40) && img.IsPainted(50, 40),
              "macOS dash {20,20} phase=10");
      }
      {
        canvas->SetStrokeStyle(
            kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, -10.0},
            dash20);
        auto img = RenderCanvas(canvas, scale);
        check(img.IsEmpty(15, 40) && img.IsPainted(30, 40) && img.IsEmpty(50, 40),
              "macOS dash {20,20} negative phase=-10 wraps to 30");
      }
      {
        canvas->SetStrokeStyle(
            kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 20.0},
            {StrokeDash{20.0}});
        auto img = RenderCanvas(canvas, scale);
        check(img.IsEmpty(20, 40) && img.IsPainted(40, 40),
              "macOS odd dash {20} doubles and applies phase=20");
      }
      {
        canvas->SetStrokeStyle(
            kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Round, StrokeLineJoin::Miter, 10.0, 0.0},
            {StrokeDash{0.0}, StrokeDash{20.0}});
        auto img = RenderCanvas(canvas, scale);
        check(img.IsPainted(30, 40) && img.IsEmpty(40, 40) && img.IsPainted(50, 40),
              "macOS dotted {0,20} with Round cap renders dots");
      }
      {
        canvas->SetStrokeStyle(
            kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 5.0},
            {StrokeDash{kNaN}, StrokeDash{10.0}});
        auto img = RenderCanvas(canvas, scale);
        check(img.IsPainted(20, 40) && img.IsPainted(40, 40),
              "macOS invalid NaN dash falls back to solid stroke");
      }

      // 6. Consecutive switch back to legacy SetStroke and ClearStroke leaves zero residual state.
      canvas->SetStrokeStyle(
          kRed, CanvasStrokeStyle{20.0, StrokeLineCap::Round, StrokeLineJoin::Bevel, 2.0, 10.0},
          dash20);
      canvas->SetPath(MakeHorizontalLine(30.0, 90.0, 40.0));
      canvas->SetStroke(kRed, 12.0);
      {
        auto img = RenderCanvas(canvas, scale);
        check(img.IsEmpty(27, 40) && img.IsPainted(40, 40) && img.IsPainted(60, 40),
              "macOS legacy SetStroke resets dashes and caps");
      }
      canvas->SetPath(MakeAcuteV());
      {
        auto img = RenderCanvas(canvas, scale);
        check(img.IsPainted(60, 15),
              "macOS legacy SetStroke restores Miter join and default miter_limit=10");
      }
      canvas->ClearStroke();
      {
        auto img = RenderCanvas(canvas, scale);
        check(img.IsEmpty(60, 26) && img.IsEmpty(60, 15),
              "macOS ClearStroke leaves no residual stroke");
      }
    };

    run_scale_suite(1);
    run_scale_suite(2);
    run_scale_suite(1);

    if (failures == 0) {
      std::cout << "canvas_view_stroke_macos_test: all passed" << std::endl;
    }
    return failures == 0 ? 0 : 1;
  }
}
