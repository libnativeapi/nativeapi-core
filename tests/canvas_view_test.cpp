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
using nativeapi::CanvasView;
using nativeapi::Color;
using nativeapi::GradientStop;
using nativeapi::PathCommand;
using nativeapi::Point;
using nativeapi::Rectangle;
using nativeapi::Size;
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
    canvas->ClearStroke();
    canvas->ClearFill();

    canvas->SetPath(commands, true);
    canvas->SetLinearGradient(Point{0.0, 0.0}, Point{200.0, 120.0}, stops);
    canvas->SetRadialGradient(Point{100.0, 60.0}, 4.0, 80.0, stops);
    canvas->SetAngularGradient(Point{100.0, 60.0}, 0.0, 360.0, stops);
    canvas->ClearDrawing();

    root->RemoveSubview(canvas);
  }

  window->Close();

  if (failures == 0) {
    std::cout << "canvas_view_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
