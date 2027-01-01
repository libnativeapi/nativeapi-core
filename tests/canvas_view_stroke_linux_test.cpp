#include "../src/application.h"
#include "../src/canvas_view.h"
#include "../src/view.h"
#include "../src/window.h"
#include "gtk_test_compat.h"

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
using nativeapi::Size;
using nativeapi::StrokeDash;
using nativeapi::StrokeLineCap;
using nativeapi::StrokeLineJoin;
using nativeapi::Window;

namespace {

constexpr int kCanvasW = 120;
constexpr int kCanvasH = 80;

struct RenderedCanvas {
  int px_w = 0;
  int px_h = 0;
  int scale = 1;
  std::vector<uint32_t> argb;

  uint8_t AlphaAt(int lx, int ly) const {
    const int px = std::clamp(lx * scale + scale / 2, 0, px_w - 1);
    const int py = std::clamp(ly * scale + scale / 2, 0, px_h - 1);
    return static_cast<uint8_t>(
        (argb[static_cast<size_t>(py) * static_cast<size_t>(px_w) + static_cast<size_t>(px)] >>
         24) &
        0xFFu);
  }

  bool IsPainted(int lx, int ly) const { return AlphaAt(lx, ly) >= 160; }
  bool IsEmpty(int lx, int ly) const { return AlphaAt(lx, ly) <= 15; }
};

RenderedCanvas RenderCanvas(const std::shared_ptr<CanvasView>& canvas, int scale) {
  RenderedCanvas out;
  out.scale = scale;
  out.px_w = kCanvasW * scale;
  out.px_h = kCanvasH * scale;
  out.argb.assign(static_cast<size_t>(out.px_w) * static_cast<size_t>(out.px_h), 0u);

  GtkWidget* widget = static_cast<GtkWidget*>(canvas->GetNativeObject());
  if (!widget) {
    return out;
  }

  cairo_surface_t* surface =
      cairo_image_surface_create(CAIRO_FORMAT_ARGB32, out.px_w, out.px_h);
  if (!surface || cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
    if (surface) cairo_surface_destroy(surface);
    return out;
  }
  cairo_surface_set_device_scale(surface, static_cast<double>(scale), static_cast<double>(scale));
  cairo_t* cr = cairo_create(surface);
  if (cr) {
#if GTK_MAJOR_VERSION >= 4
    int min_w = 0;
    int nat_w = 0;
    int min_h = 0;
    int nat_h = 0;
    gtk_widget_measure(widget, GTK_ORIENTATION_HORIZONTAL, -1, &min_w, &nat_w, nullptr, nullptr);
    gtk_widget_measure(widget, GTK_ORIENTATION_VERTICAL, kCanvasW, &min_h, &nat_h, nullptr, nullptr);
    gtk_widget_allocate(widget, kCanvasW, kCanvasH, -1, nullptr);
    GtkSnapshot* snapshot = gtk_snapshot_new();
    if (snapshot) {
      GtkWidgetClass* klass = GTK_WIDGET_GET_CLASS(widget);
      if (klass && klass->snapshot) {
        klass->snapshot(widget, snapshot);
      }
      GskRenderNode* node = gtk_snapshot_free_to_node(snapshot);
      if (node) {
        gsk_render_node_draw(node, cr);
        gsk_render_node_unref(node);
      }
    }
#else
    GtkAllocation alloc{0, 0, kCanvasW, kCanvasH};
    gtk_widget_set_allocation(widget, &alloc);
    gboolean handled = FALSE;
    g_signal_emit_by_name(widget, "draw", cr, &handled);
#endif
    cairo_destroy(cr);
  }

  cairo_surface_flush(surface);
  const uint8_t* data = cairo_image_surface_get_data(surface);
  const int stride = cairo_image_surface_get_stride(surface);
  for (int py = 0; py < out.px_h; ++py) {
    const auto* row = reinterpret_cast<const uint32_t*>(data + py * stride);
    std::copy(row, row + out.px_w,
              out.argb.begin() + static_cast<ptrdiff_t>(py) * static_cast<ptrdiff_t>(out.px_w));
  }
  cairo_surface_destroy(surface);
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

int main(int argc, char** argv) {
  if (!GtkTestInit(&argc, &argv)) {
    return 77;
  }

  Application::GetInstance();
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
  if (root) {
    root->AddSubview(canvas);
  }
  canvas->SetFrame(Rectangle{0.0, 0.0, static_cast<double>(kCanvasW),
                             static_cast<double>(kCanvasH)});

  const Color kRed = Color::FromRGBA(255, 0, 0, 255);
  const double kNaN = std::numeric_limits<double>::quiet_NaN();

  auto run_scale_suite = [&](int scale) {
    // Orientation sanity check.
    canvas->SetPath(MakeHorizontalLine(20.0, 100.0, 15.0));
    canvas->SetStroke(kRed, 6.0);
    {
      auto img = RenderCanvas(canvas, scale);
      check(img.IsPainted(60, 15) && img.IsEmpty(60, 65),
            "Linux Cairo top-down orientation sanity");
    }

    // 1. Open polyline line caps (width=20, half=10, endpoints at x=30 and x=90).
    canvas->SetPath(MakeHorizontalLine(30.0, 90.0, 40.0));
    {
      CanvasStrokeStyle st{20.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 0.0};
      canvas->SetStrokeStyle(kRed, st, {});
      auto img = RenderCanvas(canvas, scale);
      check(img.IsEmpty(23, 40) && img.IsPainted(35, 40) && img.IsEmpty(97, 40),
            "Linux Cairo Butt cap terminates flush");
    }
    {
      CanvasStrokeStyle st{20.0, StrokeLineCap::Square, StrokeLineJoin::Miter, 10.0, 0.0};
      canvas->SetStrokeStyle(kRed, st, {});
      auto img = RenderCanvas(canvas, scale);
      check(img.IsPainted(23, 40) && img.IsPainted(22, 32) && img.IsEmpty(17, 40) &&
                img.IsPainted(97, 40) && img.IsPainted(98, 48) && img.IsEmpty(103, 40),
            "Linux Cairo Square cap extends half-width with sharp corners");
    }
    {
      CanvasStrokeStyle st{20.0, StrokeLineCap::Round, StrokeLineJoin::Miter, 10.0, 0.0};
      canvas->SetStrokeStyle(kRed, st, {});
      auto img = RenderCanvas(canvas, scale);
      check(img.IsPainted(23, 40) && img.IsEmpty(22, 32) && img.IsEmpty(17, 40) &&
                img.IsPainted(97, 40) && img.IsEmpty(98, 48),
            "Linux Cairo Round cap extends semicircle");
    }

    // 2. Sharp acute angle join & miter limit (ratio = 2.6, width = 12).
    canvas->SetPath(MakeAcuteV());
    {
      CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 0.0};
      canvas->SetStrokeStyle(kRed, st, {});
      auto img = RenderCanvas(canvas, scale);
      check(img.IsPainted(60, 15) && img.IsPainted(60, 26),
            "Linux Cairo Miter join within miter_limit");
    }
    {
      CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 2.0, 0.0};
      canvas->SetStrokeStyle(kRed, st, {});
      auto img = RenderCanvas(canvas, scale);
      check(img.IsEmpty(60, 15) && img.IsEmpty(60, 21) && img.IsPainted(60, 26),
            "Linux Cairo Miter join falls back to bevel above miter_limit");
    }
    {
      CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Bevel, 10.0, 0.0};
      canvas->SetStrokeStyle(kRed, st, {});
      auto img = RenderCanvas(canvas, scale);
      check(img.IsEmpty(60, 15) && img.IsEmpty(60, 22) && img.IsPainted(60, 26),
            "Linux Cairo Bevel join flattens corner");
    }
    {
      CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Round, 10.0, 0.0};
      canvas->SetStrokeStyle(kRed, st, {});
      auto img = RenderCanvas(canvas, scale);
      check(img.IsEmpty(60, 15) && img.IsPainted(60, 22) && img.IsPainted(60, 26),
            "Linux Cairo Round join draws circular cap");
    }

    // 3. Closed rectangle outer edges & clipping.
    canvas->SetPath(MakeClosedRect(20.0, 16.0, 100.0, 64.0));
    {
      CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 0.0};
      canvas->SetStrokeStyle(kRed, st, {});
      auto img = RenderCanvas(canvas, scale);
      check(img.IsPainted(16, 12) && img.IsPainted(60, 12) && img.IsEmpty(60, 40),
            "Linux Cairo closed rect Miter outer edge");
    }
    {
      CanvasStrokeStyle st{12.0, StrokeLineCap::Butt, StrokeLineJoin::Bevel, 10.0, 0.0};
      canvas->SetStrokeStyle(kRed, st, {});
      auto img = RenderCanvas(canvas, scale);
      check(img.IsEmpty(16, 12) && img.IsPainted(60, 12) && img.IsEmpty(60, 40),
            "Linux Cairo closed rect Bevel trims corner");
    }
    canvas->SetClipToBounds(true);
    canvas->SetPath(MakeHorizontalLine(-10.0, 40.0, 40.0));
    canvas->SetStrokeStyle(
        kRed, CanvasStrokeStyle{12.0, StrokeLineCap::Square, StrokeLineJoin::Miter, 10.0, 0.0},
        {});
    {
      auto img = RenderCanvas(canvas, scale);
      check(img.IsPainted(2, 40) && img.IsEmpty(60, 40),
            "Linux Cairo clipped stroke stays inside widget bounds");
    }

    // 4. Cubic Bezier curve stroke.
    canvas->SetPath({
        PathCommand{0, 10.0, 65.0, 0, 0, 0, 0},
        PathCommand{2, 30.0, 5.0, 90.0, 5.0, 110.0, 65.0},
    });
    canvas->SetStrokeStyle(
        kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Round, StrokeLineJoin::Round, 10.0, 0.0}, {});
    {
      auto img = RenderCanvas(canvas, scale);
      check(img.IsPainted(60, 20) && img.IsEmpty(60, 55),
            "Linux Cairo cubic Bezier curve stroke");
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
            "Linux Cairo dash {20,20} phase=0");
    }
    {
      canvas->SetStrokeStyle(
          kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 20.0},
          dash20);
      auto img = RenderCanvas(canvas, scale);
      check(img.IsEmpty(20, 40) && img.IsPainted(40, 40) && img.IsEmpty(60, 40),
            "Linux Cairo dash {20,20} phase=20");
    }
    {
      canvas->SetStrokeStyle(
          kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 10.0},
          dash20);
      auto img = RenderCanvas(canvas, scale);
      check(img.IsPainted(15, 40) && img.IsEmpty(30, 40) && img.IsPainted(50, 40),
            "Linux Cairo dash {20,20} phase=10");
    }
    {
      canvas->SetStrokeStyle(
          kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, -10.0},
          dash20);
      auto img = RenderCanvas(canvas, scale);
      check(img.IsEmpty(15, 40) && img.IsPainted(30, 40) && img.IsEmpty(50, 40),
            "Linux Cairo dash {20,20} negative phase=-10 wraps to 30");
    }
    {
      canvas->SetStrokeStyle(
          kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 20.0},
          {StrokeDash{20.0}});
      auto img = RenderCanvas(canvas, scale);
      check(img.IsEmpty(20, 40) && img.IsPainted(40, 40),
            "Linux Cairo odd dash {20} doubles and applies phase=20");
    }
    {
      canvas->SetStrokeStyle(
          kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Round, StrokeLineJoin::Miter, 10.0, 0.0},
          {StrokeDash{0.0}, StrokeDash{20.0}});
      auto img = RenderCanvas(canvas, scale);
      check(img.IsPainted(30, 40) && img.IsEmpty(40, 40) && img.IsPainted(50, 40),
            "Linux Cairo dotted {0,20} with Round cap");
    }
    {
      canvas->SetStrokeStyle(
          kRed, CanvasStrokeStyle{8.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 5.0},
          {StrokeDash{kNaN}, StrokeDash{10.0}});
      auto img = RenderCanvas(canvas, scale);
      check(img.IsPainted(20, 40) && img.IsPainted(40, 40),
            "Linux Cairo invalid NaN dash falls back to solid");
    }

    // 6. Consecutive style switching back to legacy SetStroke and ClearStroke leaves no residue.
    canvas->SetStrokeStyle(
        kRed, CanvasStrokeStyle{20.0, StrokeLineCap::Round, StrokeLineJoin::Bevel, 2.0, 10.0},
        dash20);
    canvas->SetPath(MakeHorizontalLine(30.0, 90.0, 40.0));
    canvas->SetStroke(kRed, 12.0);
    {
      auto img = RenderCanvas(canvas, scale);
      check(img.IsEmpty(27, 40) && img.IsPainted(40, 40) && img.IsPainted(60, 40),
            "Linux Cairo legacy SetStroke resets dashes and caps");
    }
    canvas->SetPath(MakeAcuteV());
    {
      auto img = RenderCanvas(canvas, scale);
      check(img.IsPainted(60, 15),
            "Linux Cairo legacy SetStroke restores Miter join and miter_limit=10");
    }
    canvas->ClearStroke();
    {
      auto img = RenderCanvas(canvas, scale);
      check(img.IsEmpty(60, 26) && img.IsEmpty(60, 15),
            "Linux Cairo ClearStroke leaves no residual stroke");
    }
  };

  run_scale_suite(1);
  run_scale_suite(2);
  run_scale_suite(1);

  if (root) {
    root->RemoveSubview(canvas);
  }
  window->Close();

  if (failures == 0) {
    std::cout << "canvas_view_stroke_linux_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
