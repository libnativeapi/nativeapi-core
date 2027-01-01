#include "../src/application.h"
#include "../src/canvas_view.h"
#include "../src/view.h"
#include "../src/view_impl.h"
#include "../src/window.h"

#ifdef NATIVEAPI_TEST_WINUI3
#include "../src/platform/windows/winui3_runtime_windows.h"
#endif

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#include "../src/platform/linux/view_internal_linux.h"
#endif

#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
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

int RunChecks(int argc, char** argv) {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

#if defined(__linux__) && !defined(__ANDROID__)
  if (!GtkTestInit(&argc, &argv)) {
    return 77;
  }
#else
  (void)argc;
  (void)argv;
#endif

  Application::GetInstance();

  if (!View::IsSupported()) {
    std::cout << "view_clipping_bounds_test: View unsupported on this platform (skipped)"
              << std::endl;
    return 0;
  }

  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{360.0, 260.0});
  auto root = window->GetContentView();
  check(root != nullptr, "Window::GetContentView returns root view");
  if (!root) {
    window->Close();
    return 1;
  }

  // 1. Default values and edge-value normalization (zero, negative, NaN, oversized).
  auto parent = std::make_shared<View>();
  parent->SetFrame(nativeapi::Rectangle{60.0, 40.0, 120.0, 80.0});
  root->AddSubview(parent);

  check(parent->GetCornerRadius() == 0.0 && !parent->IsClipToBounds() &&
            parent->GetBorderWidth() == 0.0 && parent->GetOpacity() == 1.0,
        "initial boundary defaults");

  parent->SetCornerRadius(-12.0);
  check(parent->GetCornerRadius() == 0.0, "negative corner radius clamps to 0");
  parent->SetCornerRadius(std::numeric_limits<double>::quiet_NaN());
  check(parent->GetCornerRadius() == 0.0, "NaN corner radius normalizes to 0");
  parent->SetCornerRadius(std::numeric_limits<double>::infinity());
  check(parent->GetCornerRadius() == 0.0, "infinite corner radius normalizes to 0");
  parent->SetCornerRadius(200.0);
  check(parent->GetCornerRadius() == 200.0,
        "oversized corner radius is preserved for subsequent resizes");
  parent->SetCornerRadius(0.0);
  check(parent->GetCornerRadius() == 0.0, "zero corner radius restores square corners");

  parent->SetBorder(Color::FromRGBA(20, 90, 220, 255), -5.0);
  check(parent->GetBorderWidth() == 0.0, "negative border width clamps to 0");
  parent->SetBorder(Color::FromRGBA(20, 90, 220, 255), std::numeric_limits<double>::quiet_NaN());
  check(parent->GetBorderWidth() == 0.0, "NaN border width clamps to 0");

  parent->SetOpacity(0.5);
  parent->SetOpacity(std::numeric_limits<double>::quiet_NaN());
  check(parent->GetOpacity() == 0.5, "NaN opacity is ignored");
  parent->SetOpacity(1.5);
  check(parent->GetOpacity() == 1.0, "opacity clamps above 1.0");
  parent->SetOpacity(-0.5);
  check(parent->GetOpacity() == 0.0, "opacity clamps below 0.0");
  parent->SetOpacity(1.0);

  // 2. Rounded parent with overflowing colored child View and overflowing CanvasView.
  auto overflowing_child = std::make_shared<View>();
  overflowing_child->SetFrame(nativeapi::Rectangle{-20.0, -20.0, 160.0, 120.0});
  overflowing_child->SetBackgroundColor(Color::FromRGBA(230, 40, 40, 255));
  parent->AddSubview(overflowing_child);

  auto overflowing_canvas = std::make_shared<CanvasView>();
  overflowing_canvas->SetFrame(nativeapi::Rectangle{-16.0, -16.0, 152.0, 112.0});
  overflowing_canvas->SetBackgroundColor(Color::FromRGBA(30, 180, 90, 180));
  overflowing_canvas->SetBorder(Color::FromRGBA(10, 80, 40, 255), 3.0);
  overflowing_canvas->SetCornerRadius(14.0);
  overflowing_canvas->SetClipToBounds(true);
  const std::vector<PathCommand> overflow_rect = {
      PathCommand{0, -10.0, -10.0, 0.0, 0.0, 0.0, 0.0},
      PathCommand{1, 170.0, -10.0, 0.0, 0.0, 0.0, 0.0},
      PathCommand{1, 170.0, 130.0, 0.0, 0.0, 0.0, 0.0},
      PathCommand{1, -10.0, 130.0, 0.0, 0.0, 0.0, 0.0},
      PathCommand{3, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0},
  };
  const std::vector<GradientStop> stops = {
      GradientStop{Color::FromRGBA(240, 60, 40, 255), 0.0},
      GradientStop{Color::FromRGBA(40, 110, 240, 255), 1.0},
  };
  overflowing_canvas->SetPath(overflow_rect, false);
  overflowing_canvas->SetFillColor(Color::FromRGBA(240, 120, 30, 255));
  overflowing_canvas->SetStroke(Color::FromRGBA(15, 15, 15, 255), 2.0);
  parent->AddSubview(overflowing_canvas);

  parent->SetBackgroundColor(Color::FromRGBA(240, 244, 250, 255));
  parent->SetBorder(Color::FromRGBA(20, 90, 220, 255), 4.0);
  parent->SetCornerRadius(20.0);

  // Toggle clip switch off -> on -> off -> on.
  parent->SetClipToBounds(false);
  check(!parent->IsClipToBounds(), "parent clip off");
  parent->SetClipToBounds(true);
  check(parent->IsClipToBounds(), "parent clip on");

#if defined(__linux__) && !defined(__ANDROID__)
  {
    auto& parent_impl = nativeapi::ViewInternal::Of(*parent);
    GtkWidget* parent_widget = parent_impl.platform ? parent_impl.platform->widget : nullptr;
    check(parent_widget != nullptr, "Linux parent widget exists");
    if (parent_widget) {
#if NATIVEAPI_GTK4
      check(gtk_widget_get_overflow(parent_widget) == GTK_OVERFLOW_HIDDEN,
            "GTK4 parent SetClipToBounds(true) enables GTK_OVERFLOW_HIDDEN");
      int min_w = 0, nat_w = 0, min_h = 0, nat_h = 0;
      gtk_widget_measure(parent_widget, GTK_ORIENTATION_HORIZONTAL, -1, &min_w, &nat_w, nullptr,
                         nullptr);
      gtk_widget_measure(parent_widget, GTK_ORIENTATION_VERTICAL, -1, &min_h, &nat_h, nullptr,
                         nullptr);
      check(min_w == 120 && nat_w == 120 && min_h == 80 && nat_h == 80,
            "GTK4 framed NativeApiFixed does not expand to overflowing 160x120 children");
#endif
      check(parent_impl.platform->last_css.find("border-radius: 20.00px;") != std::string::npos,
            "Linux parent CSS contains border-radius");
      check(parent_impl.platform->last_css.find("border: 4.00px solid") != std::string::npos,
            "Linux parent CSS contains border");
    }
  }
#endif

  // 3. Nested rounded clipping + gradients + transform + opacity + resizes.
  auto nested = std::make_shared<View>();
  nested->SetFrame(nativeapi::Rectangle{10.0, 10.0, 80.0, 50.0});
  nested->SetBackgroundColor(Color::FromRGBA(255, 250, 220, 255));
  nested->SetBorder(Color::FromRGBA(180, 120, 20, 255), 2.0);
  nested->SetCornerRadius(12.0);
  nested->SetClipToBounds(true);
  auto nested_leaf = std::make_shared<View>();
  nested_leaf->SetFrame(nativeapi::Rectangle{-15.0, -15.0, 110.0, 80.0});
  nested_leaf->SetBackgroundColor(Color::FromRGBA(140, 40, 220, 255));
  nested->AddSubview(nested_leaf);
  parent->AddSubview(nested);

  overflowing_canvas->SetLinearGradient(Point{0.0, 0.0}, Point{152.0, 112.0}, stops);
  overflowing_canvas->SetRadialGradient(Point{76.0, 56.0}, 4.0, 60.0, stops);
  overflowing_canvas->SetAngularGradient(Point{76.0, 56.0}, 0.0, 360.0, stops);

  // Scale + rotation + translucency + resize sequence.
  parent->SetTransform(1.25, 0.8, 25.0);
  parent->SetOpacity(0.5);
  overflowing_canvas->SetTransform(1.1, 0.9, -15.0);
  overflowing_canvas->SetOpacity(0.6);

#if defined(__linux__) && !defined(__ANDROID__)
  {
    auto& parent_impl = nativeapi::ViewInternal::Of(*parent);
    GtkWidget* parent_widget = parent_impl.platform ? parent_impl.platform->widget : nullptr;
    if (parent_widget) {
      check(std::fabs(gtk_widget_get_opacity(parent_widget) - 0.5) < 0.005,
            "Linux parent opacity applied to widget");
#if NATIVEAPI_GTK4
      check(parent_impl.platform->last_css.find("transform: rotate(25.00deg) scale(1.25, 0.80);") !=
                std::string::npos,
            "GTK4 CSS transform applies scale before rotate (rotate(...) scale(...))");
#endif
    }
  }
#endif

  // Resize including oversized radius and zero-sized collapse, then restore.
  parent->SetCornerRadius(200.0);
  parent->SetFrame(nativeapi::Rectangle{60.0, 40.0, 200.0, 100.0});
  parent->SetFrame(nativeapi::Rectangle{60.0, 40.0, 60.0, 40.0});
  parent->SetFrame(nativeapi::Rectangle{60.0, 40.0, 0.0, 0.0});
  parent->SetFrame(nativeapi::Rectangle{60.0, 40.0, 120.0, 80.0});
  overflowing_canvas->SetCornerRadius(100.0);
  overflowing_canvas->SetFrame(nativeapi::Rectangle{-16.0, -16.0, 90.0, 40.0});
  overflowing_canvas->SetFrame(nativeapi::Rectangle{-16.0, -16.0, 152.0, 112.0});

  // 4. Reuse across containers + full restoration to initial state.
  auto alt_host = std::make_shared<View>();
  alt_host->SetFrame(nativeapi::Rectangle{200.0, 40.0, 120.0, 80.0});
  root->AddSubview(alt_host);

  parent->RemoveSubview(overflowing_child);
  parent->RemoveSubview(overflowing_canvas);
  alt_host->AddSubview(overflowing_child);
  alt_host->AddSubview(overflowing_canvas);

  // Restore every visual/boundary property back to defaults.
  parent->SetCornerRadius(0.0);
  parent->SetClipToBounds(false);
  parent->ResetTransform();
  parent->SetOpacity(1.0);
  parent->SetBorder(Color{0, 0, 0, 0}, 0.0);
  parent->SetBackgroundColor(Color{0, 0, 0, 0});

  overflowing_canvas->SetCornerRadius(0.0);
  overflowing_canvas->SetClipToBounds(false);
  overflowing_canvas->ResetTransform();
  overflowing_canvas->SetOpacity(1.0);
  overflowing_canvas->SetBorder(Color{0, 0, 0, 0}, 0.0);
  overflowing_canvas->SetBackgroundColor(Color{0, 0, 0, 0});
  overflowing_canvas->ClearDrawing();

  check(parent->GetCornerRadius() == 0.0 && !parent->IsClipToBounds() &&
            parent->GetBorderWidth() == 0.0 && parent->GetOpacity() == 1.0 &&
            parent->GetBackgroundColor().ToRGBA() == 0,
        "parent properties fully restored after reuse");
  check(overflowing_canvas->GetCornerRadius() == 0.0 && !overflowing_canvas->IsClipToBounds() &&
            overflowing_canvas->GetBorderWidth() == 0.0 &&
            overflowing_canvas->GetOpacity() == 1.0 &&
            overflowing_canvas->GetBackgroundColor().ToRGBA() == 0,
        "canvas properties fully restored after reuse");

#if defined(__linux__) && !defined(__ANDROID__)
  {
    auto& parent_impl = nativeapi::ViewInternal::Of(*parent);
    GtkWidget* parent_widget = parent_impl.platform ? parent_impl.platform->widget : nullptr;
    if (parent_widget) {
#if NATIVEAPI_GTK4
      check(gtk_widget_get_overflow(parent_widget) == GTK_OVERFLOW_VISIBLE,
            "GTK4 parent restored to GTK_OVERFLOW_VISIBLE");
#endif
      check(std::fabs(gtk_widget_get_opacity(parent_widget) - 1.0) < 1e-3,
            "Linux parent opacity restored to 1.0");
      check(parent_impl.platform->last_css.empty(),
            "Linux parent CSS completely cleared after restoring defaults");
    }
    auto& canvas_impl = nativeapi::ViewInternal::Of(*overflowing_canvas);
    GtkWidget* canvas_widget = canvas_impl.platform ? canvas_impl.platform->widget : nullptr;
    if (canvas_widget) {
#if NATIVEAPI_GTK4
      check(gtk_widget_get_overflow(canvas_widget) == GTK_OVERFLOW_VISIBLE,
            "GTK4 canvas restored to GTK_OVERFLOW_VISIBLE");
#endif
      check(std::fabs(gtk_widget_get_opacity(canvas_widget) - 1.0) < 1e-3,
            "Linux canvas opacity restored to 1.0");
      check(canvas_impl.platform->last_css.empty(),
            "Linux canvas CSS completely cleared after restoring defaults");
    }
  }
#endif

  root->RemoveSubview(parent);
  root->RemoveSubview(alt_host);
  window->Close();

  if (failures == 0) {
    std::cout << "view_clipping_bounds_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  const int result = RunChecks(argc, argv);
#ifdef NATIVEAPI_TEST_WINUI3
  nativeapi::ShutdownWinUI3();
#endif
  return result;
}
