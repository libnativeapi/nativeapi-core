// WinUI 3 backend regression test for View / CanvasView corner radius,
// Composition rounded-rectangle clipping, border outer-edge preservation,
// clip-before-transform ordering, opacity, resize, and reuse restoration.

#include <windows.h>
#undef GetCurrentTime

#include <cmath>
#include <iostream>
#include <memory>
#include <vector>

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include "../src/application.h"
#include "../src/canvas_view.h"
#include "../src/platform/windows/winui3_runtime_windows.h"
#include "../src/view.h"
#include "../src/window.h"

using nativeapi::Application;
using nativeapi::CanvasView;
using nativeapi::Color;
using nativeapi::PathCommand;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::View;
using nativeapi::ViewBackend;
using nativeapi::Window;

namespace X = winrt::Microsoft::UI::Xaml;
namespace C = X::Controls;
namespace H = X::Hosting;
namespace M = X::Media;
namespace Comp = winrt::Microsoft::UI::Composition;

namespace {

bool Near(double a, double b, double tol = 0.25) {
  return std::fabs(a - b) <= tol;
}

winrt::Windows::Foundation::IInspectable BorrowElement(const View& view) {
  winrt::Windows::Foundation::IInspectable out{nullptr};
  if (void* raw = view.GetNativeObject()) {
    winrt::copy_from_abi(out, raw);
  }
  return out;
}

int RunWinUI3Checks() {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  Application::GetInstance();

  if (!View::IsBackendSupported(ViewBackend::WinUI3)) {
    std::cout << "SKIP WinUI3 backend not compiled in" << std::endl;
    return 77;
  }
  View::SetDefaultBackend(ViewBackend::WinUI3);

  auto probe = std::make_shared<View>();
  if (probe->GetBackend() != ViewBackend::WinUI3) {
    std::cout << "SKIP WinUI3 runtime unavailable in this session" << std::endl;
    return 77;
  }
  probe.reset();

  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{360.0, 260.0});
  auto root = window->GetContentView();
  check(root != nullptr && root->GetBackend() == ViewBackend::WinUI3,
        "WinUI3 root View created");
  if (!root) {
    window->Close();
    return 1;
  }

  // 1. Container View: Border.CornerRadius clamping + Composition rounded clip on inner Canvas.
  auto parent = std::make_shared<View>();
  parent->SetFrame(nativeapi::Rectangle{40.0, 30.0, 120.0, 80.0});
  parent->SetBackgroundColor(Color::FromRGBA(240, 244, 250, 255));
  parent->SetBorder(Color::FromRGBA(20, 90, 220, 255), 4.0);
  parent->SetCornerRadius(20.0);
  root->AddSubview(parent);

  auto child = std::make_shared<View>();
  child->SetFrame(nativeapi::Rectangle{-20.0, -20.0, 160.0, 120.0});
  child->SetBackgroundColor(Color::FromRGBA(230, 40, 40, 255));
  parent->AddSubview(child);

  auto host_grid = BorrowElement(*parent).try_as<C::Grid>();
  check(host_grid != nullptr, "container native object is XAML Grid");
  C::Border container_border{nullptr};
  C::Canvas inner_canvas{nullptr};
  if (host_grid) {
    for (auto const& el : host_grid.Children()) {
      if (auto b = el.try_as<C::Border>()) {
        container_border = b;
        inner_canvas = b.Child().try_as<C::Canvas>();
        break;
      }
    }
  }
  check(container_border != nullptr && inner_canvas != nullptr,
        "container wraps Border -> Canvas");

  if (container_border && inner_canvas) {
    check(Near(container_border.CornerRadius().TopLeft, 20.0),
          "container Border applies CornerRadius=20");
    check(inner_canvas.Clip() == nullptr &&
              H::ElementCompositionPreview::GetElementVisual(inner_canvas).Clip() == nullptr,
          "clip_to_bounds=false leaves inner Canvas unclipped");

    // Enable clip_to_bounds: inner Canvas clipped to (w-2*bw, h-2*bw) with inner radius (r-bw),
    // while container_border itself stays unclipped so border outer edge remains visible.
    parent->SetClipToBounds(true);
    auto rect_clip = inner_canvas.Clip().try_as<M::RectangleGeometry>();
    check(rect_clip != nullptr && Near(rect_clip.Rect().Width, 112.0) &&
              Near(rect_clip.Rect().Height, 72.0),
          "inner Canvas RectangleGeometry clip matches border-inset bounds 112x72");

    auto comp_clip = H::ElementCompositionPreview::GetElementVisual(inner_canvas)
                         .Clip()
                         .try_as<Comp::CompositionGeometricClip>();
    auto rounded_geom =
        comp_clip ? comp_clip.Geometry().try_as<Comp::CompositionRoundedRectangleGeometry>()
                  : Comp::CompositionRoundedRectangleGeometry{nullptr};
    check(rounded_geom != nullptr && Near(rounded_geom.Size().x, 112.0) &&
              Near(rounded_geom.Size().y, 72.0) && Near(rounded_geom.CornerRadius().x, 16.0) &&
              Near(rounded_geom.CornerRadius().y, 16.0),
          "inner Canvas CompositionRoundedRectangleGeometry clips with inset size 112x72 and radius 16");
    check(container_border.Clip() == nullptr &&
              H::ElementCompositionPreview::GetElementVisual(container_border).Clip() == nullptr,
          "container Border itself is unclipped so outer border edge stays visible");

    // Oversized radius clamps uniformly to min(w, h)/2 (40 on 120x80, then 20 on 60x40).
    parent->SetCornerRadius(200.0);
    check(Near(container_border.CornerRadius().TopLeft, 40.0),
          "oversized corner radius clamps Border.CornerRadius to min(120,80)/2=40");
    check(Near(rounded_geom.CornerRadius().x, 36.0),
          "oversized corner radius clamps inner rounded clip to min(40-4, 72/2)=36");

    parent->SetFrame(nativeapi::Rectangle{40.0, 30.0, 60.0, 40.0});
    check(Near(container_border.CornerRadius().TopLeft, 20.0) &&
              Near(rounded_geom.Size().x, 52.0) && Near(rounded_geom.Size().y, 32.0) &&
              Near(rounded_geom.CornerRadius().x, 16.0),
          "resizing updates clamped CornerRadius and rounded clip geometry");

    // Transform lives on container_host (parent of Border -> clipped Canvas) -> clip before transform.
    parent->SetTransform(1.25, 0.75, 30.0);
    auto transform = host_grid.RenderTransform().try_as<M::CompositeTransform>();
    check(transform != nullptr && Near(transform.ScaleX(), 1.25) &&
              Near(transform.ScaleY(), 0.75) && Near(transform.Rotation(), 30.0) &&
              Near(host_grid.RenderTransformOrigin().X, 0.5) &&
              Near(host_grid.RenderTransformOrigin().Y, 0.5),
          "container_host CompositeTransform applies scale->rotate around (0.5, 0.5) after inner clip");

    parent->SetOpacity(0.5);
    check(Near(host_grid.Opacity(), 0.5), "container Opacity=0.5 applied once on container_host");

    // Zero radius while still clipped removes Composition rounded clip, keeps RectangleGeometry.
    parent->SetCornerRadius(0.0);
    check(Near(container_border.CornerRadius().TopLeft, 0.0) &&
              inner_canvas.Clip() != nullptr &&
              H::ElementCompositionPreview::GetElementVisual(inner_canvas).Clip() == nullptr,
          "SetCornerRadius(0) removes rounded Composition clip while preserving rectangular clip");

    // Full restoration leaves zero stale clip, transform, border, or opacity.
    parent->SetClipToBounds(false);
    parent->ResetTransform();
    parent->SetOpacity(1.0);
    parent->SetBorder(Color{0, 0, 0, 0}, 0.0);
    check(inner_canvas.Clip() == nullptr &&
              H::ElementCompositionPreview::GetElementVisual(inner_canvas).Clip() == nullptr &&
              host_grid.RenderTransform() == nullptr && Near(host_grid.Opacity(), 1.0) &&
              Near(container_border.BorderThickness().Left, 0.0),
          "restored container has no stale clip, transform, border, or opacity");
  }

  // 2. CanvasView on WinUI 3: background, clamped cornerRadius, top border overlay, rounded clip.
  auto canvas = std::make_shared<CanvasView>();
  check(canvas->GetBackend() == ViewBackend::WinUI3, "CanvasView uses WinUI3 backend");
  canvas->SetFrame(nativeapi::Rectangle{20.0, 20.0, 120.0, 60.0});
  canvas->SetBackgroundColor(Color::FromRGBA(30, 180, 90, 255));
  canvas->SetCornerRadius(100.0);  // clamps to 30 on 120x60
  canvas->SetBorder(Color::FromRGBA(240, 200, 20, 255), 3.0);
  canvas->SetClipToBounds(true);
  canvas->SetPath(
      {
          PathCommand{0, -10.0, -10.0, 0.0, 0.0, 0.0, 0.0},
          PathCommand{1, 140.0, -10.0, 0.0, 0.0, 0.0, 0.0},
          PathCommand{1, 140.0, 80.0, 0.0, 0.0, 0.0, 0.0},
          PathCommand{1, -10.0, 80.0, 0.0, 0.0, 0.0, 0.0},
          PathCommand{3, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0},
      },
      false);
  canvas->SetFillColor(Color::FromRGBA(220, 60, 40, 255));
  canvas->SetOpacity(0.6);
  canvas->SetTransform(1.2, 0.8, 15.0);
  root->AddSubview(canvas);

  auto canvas_grid = BorrowElement(*canvas).try_as<C::Grid>();
  check(canvas_grid != nullptr, "CanvasView native object is XAML Grid");
  if (canvas_grid) {
    check(canvas_grid.Background() != nullptr, "CanvasView SetBackgroundColor applies Grid.Background");
    check(Near(canvas_grid.CornerRadius().TopLeft, 30.0),
          "CanvasView oversized cornerRadius clamps Grid.CornerRadius to 30");

    // Top Border overlay exists as last child with thickness=3 and cornerRadius=30.
    C::Border top_border{nullptr};
    const uint32_t count = canvas_grid.Children().Size();
    if (count > 0) {
      top_border = canvas_grid.Children().GetAt(count - 1).try_as<C::Border>();
    }
    check(top_border != nullptr && Near(top_border.BorderThickness().Left, 3.0) &&
              Near(top_border.CornerRadius().TopLeft, 30.0),
          "CanvasView SetBorder appends top Border overlay with clamped CornerRadius");

    auto canvas_comp_clip = H::ElementCompositionPreview::GetElementVisual(canvas_grid)
                                .Clip()
                                .try_as<Comp::CompositionGeometricClip>();
    auto canvas_rounded =
        canvas_comp_clip
            ? canvas_comp_clip.Geometry().try_as<Comp::CompositionRoundedRectangleGeometry>()
            : Comp::CompositionRoundedRectangleGeometry{nullptr};
    check(canvas_grid.Clip() != nullptr && canvas_rounded != nullptr &&
              Near(canvas_rounded.Size().x, 120.0) && Near(canvas_rounded.Size().y, 60.0) &&
              Near(canvas_rounded.CornerRadius().x, 30.0),
          "CanvasView SetClipToBounds(true) installs rounded Composition clip 120x60 r=30");
    check(Near(canvas_grid.Opacity(), 0.6) && canvas_grid.RenderTransform() != nullptr,
          "CanvasView Opacity and RenderTransform applied on root Grid");

    // Reset CanvasView back to defaults.
    canvas->SetClipToBounds(false);
    canvas->SetCornerRadius(0.0);
    canvas->SetBorder(Color{0, 0, 0, 0}, 0.0);
    canvas->SetBackgroundColor(Color{0, 0, 0, 0});
    canvas->SetOpacity(1.0);
    canvas->ResetTransform();
    canvas->ClearDrawing();

    bool still_has_border = false;
    for (auto const& el : canvas_grid.Children()) {
      if (el.try_as<C::Border>()) {
        still_has_border = true;
      }
    }
    check(canvas_grid.Background() == nullptr && Near(canvas_grid.CornerRadius().TopLeft, 0.0) &&
              !still_has_border && canvas_grid.Clip() == nullptr &&
              H::ElementCompositionPreview::GetElementVisual(canvas_grid).Clip() == nullptr &&
              canvas_grid.RenderTransform() == nullptr && Near(canvas_grid.Opacity(), 1.0),
          "restored CanvasView removes background, border overlay, clips, transform, and opacity");
  }

  root->RemoveSubview(canvas);
  root->RemoveSubview(parent);
  window->Close();

  if (failures == 0) {
    std::cout << "view_clipping_bounds_winui3_windows_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}

}  // namespace

int main() {
  const int result = RunWinUI3Checks();
  nativeapi::ShutdownWinUI3();
  return result;
}
