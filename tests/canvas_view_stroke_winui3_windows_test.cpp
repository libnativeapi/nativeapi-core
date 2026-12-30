// WinUI 3 XAML Shapes::Path CanvasView stroke styling regression test.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include "../src/application.h"
#include "../src/canvas_view.h"
#include "../src/view.h"
#include "../src/window.h"

#include <cmath>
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

namespace M = winrt::Microsoft::UI::Xaml::Media;
namespace C = winrt::Microsoft::UI::Xaml::Controls;
namespace S = winrt::Microsoft::UI::Xaml::Shapes;

namespace {

bool Near(double actual, double expected, double eps = 1e-5) {
  return std::isfinite(actual) && std::fabs(actual - expected) <= eps;
}

S::Path ExtractXamlPath(const std::shared_ptr<CanvasView>& canvas) {
  void* raw = canvas ? canvas->GetNativeObject() : nullptr;
  if (!raw) return nullptr;
  winrt::Windows::Foundation::IInspectable unk;
  winrt::copy_from_abi(unk, raw);
  auto grid = unk.try_as<C::Grid>();
  if (!grid) return nullptr;
  for (uint32_t i = 0; i < grid.Children().Size(); ++i) {
    if (auto path = grid.Children().GetAt(i).try_as<S::Path>()) {
      return path;
    }
  }
  return nullptr;
}

}  // namespace

int main() {
  Application::GetInstance();
  if (!View::IsBackendSupported(ViewBackend::WinUI3)) {
    std::cout << "SKIP WinUI3 backend not built\n";
    return 77;
  }
  View::SetDefaultBackend(ViewBackend::WinUI3);

  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{240.0, 160.0});
  auto root = window->GetContentView();
  auto canvas = std::make_shared<CanvasView>();
  if (canvas->GetBackend() != ViewBackend::WinUI3) {
    std::cout << "SKIP WinUI3 runtime unavailable in this session (fell back to Win32)\n";
    window->Close();
    return 77;
  }
  if (root) {
    root->AddSubview(canvas);
  }
  canvas->SetFrame(nativeapi::Rectangle{0.0, 0.0, 120.0, 80.0});

  S::Path path = ExtractXamlPath(canvas);
  check(path != nullptr, "WinUI3 CanvasView hosts Microsoft.UI.Xaml.Shapes.Path");
  if (!path) {
    window->Close();
    return 1;
  }

  const Color kRed = Color::FromRGBA(255, 0, 0, 255);
  const double kNaN = std::numeric_limits<double>::quiet_NaN();

  // 1. Legacy SetStroke defaults: Flat caps, Miter join, miter_limit=10, solid (empty dash array).
  canvas->SetPath({
      PathCommand{0, 10.0, 40.0, 0, 0, 0, 0},
      PathCommand{1, 110.0, 40.0, 0, 0, 0, 0},
  });
  canvas->SetStroke(kRed, 4.0);
  check(path.Stroke() != nullptr && Near(path.StrokeThickness(), 4.0) &&
            path.StrokeStartLineCap() == M::PenLineCap::Flat &&
            path.StrokeEndLineCap() == M::PenLineCap::Flat &&
            path.StrokeDashCap() == M::PenLineCap::Flat &&
            path.StrokeLineJoin() == M::PenLineJoin::Miter &&
            Near(path.StrokeMiterLimit(), 10.0) &&
            (!path.StrokeDashArray() || path.StrokeDashArray().Size() == 0) &&
            Near(path.StrokeDashOffset(), 0.0),
        "WinUI3 legacy SetStroke sets Flat/Miter/10.0/solid on XAML Path");

  // 2. All cap and join mappings.
  {
    CanvasStrokeStyle st{6.0, StrokeLineCap::Round, StrokeLineJoin::Round, 4.0, 0.0};
    canvas->SetStrokeStyle(kRed, st, {});
    check(Near(path.StrokeThickness(), 6.0) &&
              path.StrokeStartLineCap() == M::PenLineCap::Round &&
              path.StrokeEndLineCap() == M::PenLineCap::Round &&
              path.StrokeDashCap() == M::PenLineCap::Round &&
              path.StrokeLineJoin() == M::PenLineJoin::Round &&
              Near(path.StrokeMiterLimit(), 4.0),
          "WinUI3 Round cap/join and miter limit propagate to XAML Path");
  }
  {
    CanvasStrokeStyle st{5.0, StrokeLineCap::Square, StrokeLineJoin::Bevel, 2.5, 0.0};
    canvas->SetStrokeStyle(kRed, st, {});
    check(Near(path.StrokeThickness(), 5.0) &&
              path.StrokeStartLineCap() == M::PenLineCap::Square &&
              path.StrokeEndLineCap() == M::PenLineCap::Square &&
              path.StrokeDashCap() == M::PenLineCap::Square &&
              path.StrokeLineJoin() == M::PenLineJoin::Bevel &&
              Near(path.StrokeMiterLimit(), 2.5),
          "WinUI3 Square cap (including StrokeDashCap) and Bevel join propagate to XAML Path");
  }

  // 3. Dash array & phase converted from logical points to StrokeThickness multiples.
  {
    CanvasStrokeStyle st{4.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 2.0};
    canvas->SetStrokeStyle(kRed, st, {StrokeDash{12.0}, StrokeDash{6.0}});
    auto arr = path.StrokeDashArray();
    check(arr != nullptr && arr.Size() == 2 && Near(arr.GetAt(0), 3.0) &&
              Near(arr.GetAt(1), 1.5) && Near(path.StrokeDashOffset(), 0.5),
          "WinUI3 dash lengths and phase divide by StrokeThickness");
  }

  // 4. Odd-length dash doubling and negative phase normalization.
  {
    CanvasStrokeStyle st{4.0, StrokeLineCap::Square, StrokeLineJoin::Miter, 0.5, -2.0};
    canvas->SetStrokeStyle(kRed, st, {StrokeDash{8.0}});
    auto arr = path.StrokeDashArray();
    // {8} -> {8, 8}, period=16, phase=-2 -> 14, divided by width 4 => {2, 2}, offset=3.5.
    check(Near(path.StrokeMiterLimit(), 1.0) && arr != nullptr && arr.Size() == 2 &&
              Near(arr.GetAt(0), 2.0) && Near(arr.GetAt(1), 2.0) &&
              Near(path.StrokeDashOffset(), 3.5),
          "WinUI3 odd dash doubling, negative phase wrap, and miter_limit clamp");
  }

  // 5. Dotted {0, 8} with Round cap preserved as {0.0, 2.0}.
  {
    CanvasStrokeStyle st{4.0, StrokeLineCap::Round, StrokeLineJoin::Miter, kNaN, 0.0};
    canvas->SetStrokeStyle(kRed, st, {StrokeDash{0.0}, StrokeDash{8.0}});
    auto arr = path.StrokeDashArray();
    check(Near(path.StrokeMiterLimit(), 10.0) && arr != nullptr && arr.Size() == 2 &&
              Near(arr.GetAt(0), 0.0) && Near(arr.GetAt(1), 2.0),
          "WinUI3 dotted {0,8} and NaN miter_limit fallback");
  }

  // 6. Invalid dash sequences fall back to solid (empty StrokeDashArray, offset 0).
  {
    CanvasStrokeStyle st{4.0, StrokeLineCap::Butt, StrokeLineJoin::Miter, 10.0, 6.0};
    canvas->SetStrokeStyle(kRed, st, {StrokeDash{-4.0}, StrokeDash{8.0}});
    auto arr = path.StrokeDashArray();
    check((!arr || arr.Size() == 0) && Near(path.StrokeDashOffset(), 0.0),
          "WinUI3 negative dash clears StrokeDashArray");
  }

  // 7. Closed rect, acute angle, and cubic Bezier paths update PathGeometry without residue.
  canvas->SetPath({
      PathCommand{0, 10.0, 65.0, 0, 0, 0, 0},
      PathCommand{2, 30.0, 5.0, 90.0, 5.0, 110.0, 65.0},
  });
  auto geom = path.Data().try_as<M::PathGeometry>();
  check(geom != nullptr && geom.Figures().Size() == 1, "WinUI3 cubic Bezier updates PathGeometry");

  // 8. Consecutive switch back to legacy SetStroke and ClearStroke leaves zero residual state.
  canvas->SetStrokeStyle(
      kRed, CanvasStrokeStyle{6.0, StrokeLineCap::Round, StrokeLineJoin::Bevel, 2.0, 4.0},
      {StrokeDash{12.0}, StrokeDash{6.0}});
  canvas->SetStroke(kRed, 3.0);
  {
    auto arr = path.StrokeDashArray();
    check(path.Stroke() != nullptr && Near(path.StrokeThickness(), 3.0) &&
              path.StrokeStartLineCap() == M::PenLineCap::Flat &&
              path.StrokeEndLineCap() == M::PenLineCap::Flat &&
              path.StrokeDashCap() == M::PenLineCap::Flat &&
              path.StrokeLineJoin() == M::PenLineJoin::Miter &&
              Near(path.StrokeMiterLimit(), 10.0) && (!arr || arr.Size() == 0) &&
              Near(path.StrokeDashOffset(), 0.0),
          "WinUI3 legacy SetStroke resets all previous style and dash state");
  }
  canvas->ClearStroke();
  {
    auto arr = path.StrokeDashArray();
    check(path.Stroke() == nullptr && Near(path.StrokeThickness(), 0.0) &&
              (!arr || arr.Size() == 0) && Near(path.StrokeDashOffset(), 0.0),
          "WinUI3 ClearStroke clears brush, thickness, and dash array");
  }

  if (root) {
    root->RemoveSubview(canvas);
  }
  window->Close();

  if (failures == 0) {
    std::cout << "canvas_view_stroke_winui3_windows_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
