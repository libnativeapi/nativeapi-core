#include "../src/application.h"
#include "../src/canvas_view.h"
#include "../src/view.h"
#include "../src/window.h"

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#endif

#include <cmath>
#include <iostream>
#include <memory>
#include <vector>

using nativeapi::Application;
using nativeapi::CanvasStrokeStyle;
using nativeapi::CanvasView;
using nativeapi::Color;
using nativeapi::GradientStop;
using nativeapi::PathCommand;
using nativeapi::Point;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::StrokeDash;
using nativeapi::StrokeLineCap;
using nativeapi::StrokeLineJoin;
using nativeapi::View;
using nativeapi::Window;

namespace {

bool ApproxEqual(double actual, double expected, double tolerance = 1.0) {
  return std::isfinite(actual) && std::fabs(actual - expected) <= tolerance;
}

bool RectApproxEqual(const Rectangle& actual,
                     const Rectangle& expected,
                     double tolerance = 1.0) {
  return ApproxEqual(actual.x, expected.x, tolerance) &&
         ApproxEqual(actual.y, expected.y, tolerance) &&
         ApproxEqual(actual.width, expected.width, tolerance) &&
         ApproxEqual(actual.height, expected.height, tolerance);
}

}  // namespace

int main(int argc, char** argv) {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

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
    std::cout << "canvas_view_test: View unsupported on this platform (skipped runtime checks)"
              << std::endl;
    return failures == 0 ? 0 : 1;
  }

  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{320.0, 240.0});
  auto root = window->GetContentView();
  check(root != nullptr, "Window GetContentView returns root View");

  if (root) {
    auto canvas = std::make_shared<CanvasView>();
    root->AddSubview(canvas);
    canvas->SetFrame(Rectangle{12.0, 16.0, 200.0, 120.0});
    check(RectApproxEqual(canvas->GetBoundsInRoot(), Rectangle{12.0, 16.0, 200.0, 120.0}, 1.0),
          "CanvasView GetBoundsInRoot within 1pt");
    check(CanvasView::IsAntialiasingControlSupported(),
          "CanvasView::IsAntialiasingControlSupported() is true on desktop");
    check(canvas->IsAntialiased(), "CanvasView anti-aliasing defaults to enabled");
    check(canvas->SetAntialiased(false) && !canvas->IsAntialiased(),
          "CanvasView SetAntialiased(false) disables anti-aliasing");
    check(canvas->SetAntialiased(false) && !canvas->IsAntialiased(),
          "CanvasView SetAntialiased(false) is idempotent");
    check(canvas->SetAntialiased(true) && canvas->IsAntialiased(),
          "CanvasView SetAntialiased(true) re-enables anti-aliasing");

    const std::vector<PathCommand> commands = {
        PathCommand{0, 10.0, 10.0, 0.0, 0.0, 0.0, 0.0},
        PathCommand{1, 180.0, 10.0, 0.0, 0.0, 0.0, 0.0},
        PathCommand{2, 190.0, 40.0, 160.0, 100.0, 100.0, 110.0},
        PathCommand{1, 10.0, 90.0, 0.0, 0.0, 0.0, 0.0},
        PathCommand{3, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0},
    };
    const std::vector<GradientStop> stops = {
        GradientStop{Color::FromRGBA(240, 80, 60, 255), 0.0},
        GradientStop{Color::FromRGBA(60, 140, 245, 255), 0.5},
        GradientStop{Color::FromRGBA(80, 220, 140, 255), 1.0},
    };

    canvas->SetPath(commands, false);
    canvas->SetFillColor(Color::FromRGBA(40, 120, 220, 200));
    canvas->SetStroke(Color::FromRGBA(20, 20, 20, 255), 2.0);
    check(canvas->HasStroke() && canvas->GetStrokeStyle().line_cap == StrokeLineCap::Butt &&
              canvas->GetStrokeStyle().line_join == StrokeLineJoin::Miter &&
              canvas->GetStrokeDashCount() == 0,
          "CanvasView legacy SetStroke defaults");

    CanvasStrokeStyle dashed_style;
    dashed_style.width = 4.0;
    dashed_style.line_cap = StrokeLineCap::Round;
    dashed_style.line_join = StrokeLineJoin::Bevel;
    dashed_style.miter_limit = 3.0;
    dashed_style.dash_phase = 2.0;
    canvas->SetStrokeStyle(Color::FromRGBA(220, 40, 40, 255), dashed_style,
                           {StrokeDash{10.0}, StrokeDash{6.0}});
    check(canvas->HasStroke() && canvas->GetStrokeStyle().line_cap == StrokeLineCap::Round &&
              canvas->GetStrokeStyle().line_join == StrokeLineJoin::Bevel &&
              canvas->GetStrokeDashCount() == 2,
          "CanvasView SetStrokeStyle applies cap/join/dashes");

    canvas->SetStroke(Color::FromRGBA(20, 20, 20, 255), 2.0);
    check(canvas->HasStroke() && canvas->GetStrokeStyle().line_cap == StrokeLineCap::Butt &&
              canvas->GetStrokeStyle().line_join == StrokeLineJoin::Miter &&
              canvas->GetStrokeDashCount() == 0,
          "CanvasView legacy SetStroke resets prior stroke style");
    canvas->ClearStroke();
    check(!canvas->HasStroke(), "CanvasView ClearStroke clears stroke");
    canvas->ClearFill();

    canvas->SetPath(commands, true);
    canvas->SetLinearGradient(Point{0.0, 0.0}, Point{200.0, 120.0}, stops);
    canvas->SetRadialGradient(Point{100.0, 60.0}, 4.0, 80.0, stops);
    canvas->SetAngularGradient(Point{100.0, 60.0}, 0.0, 360.0, stops);

    // Batched updates defer redraws and repeated radial/angular draws reuse cached surfaces.
    View::BeginUpdates();
    canvas->SetPath({}, false);
    canvas->SetRadialGradient(Point{100.0, 60.0}, 2.0, 90.0, stops);
    canvas->SetStroke(Color::FromRGBA(25, 25, 25, 200), 1.5);
    canvas->SetAngularGradient(Point{100.0, 60.0}, 15.0, 315.0, stops);
    View::EndUpdates();

    // Mutate stops and size to exercise gradient cache invalidation.
    const std::vector<GradientStop> updated_stops = {
        GradientStop{Color::FromRGBA(10, 40, 200, 255), 0.0},
        GradientStop{Color::FromRGBA(250, 200, 40, 255), 1.0},
    };
    canvas->SetAngularGradient(Point{80.0, 50.0}, 0.0, 360.0, updated_stops);
    canvas->SetFrame(Rectangle{12.0, 16.0, 160.0, 100.0});
    canvas->SetRadialGradient(Point{80.0, 50.0}, 0.0, 75.0, updated_stops);
    check(RectApproxEqual(canvas->GetBoundsInRoot(), Rectangle{12.0, 16.0, 160.0, 100.0}, 1.0),
          "CanvasView resized bounds after gradient cache invalidation");
    check(canvas->SetAntialiased(false) && !canvas->IsAntialiased(),
          "CanvasView SetAntialiased(false) before ClearDrawing");
    canvas->ClearDrawing();
    check(!canvas->IsAntialiased(), "CanvasView ClearDrawing preserves anti-aliasing preference");
    check(canvas->SetAntialiased(true) && canvas->IsAntialiased(),
          "CanvasView restores anti-aliasing after ClearDrawing");

    root->RemoveSubview(canvas);
  }

  window->Close();

  if (failures == 0) {
    std::cout << "canvas_view_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
