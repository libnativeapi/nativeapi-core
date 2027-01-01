// WinUI 3 backend regression test for View / CanvasView / Label / ImageView
// corner radius, safe XAML Border.CornerRadius child clipping (without
// Composition Visual.Clip alongside UIElement.Clip that causes failfast
// 0xc000027b on Windows App SDK 1.6), border outer-edge preservation,
// clip-before-transform ordering, opacity, resize, capability reporting,
// and reuse restoration.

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
#include "../src/scroll_view.h"
#include "../src/view.h"
#include "../src/window.h"

using nativeapi::Application;
using nativeapi::Button;
using nativeapi::CanvasView;
using nativeapi::Color;
using nativeapi::ImageView;
using nativeapi::Label;
using nativeapi::PathCommand;
using nativeapi::Rectangle;
using nativeapi::ScrollView;
using nativeapi::Size;
using nativeapi::View;
using nativeapi::ViewBackend;
using nativeapi::ViewFeature;
using nativeapi::ViewFeatureSupport;
using nativeapi::Window;

namespace X = winrt::Microsoft::UI::Xaml;
namespace C = X::Controls;
namespace H = X::Hosting;
namespace M = X::Media;

namespace {

bool Near(double a, double b, double tol = 0.25) {
  return std::fabs(a - b) <= tol;
}

bool HasNoCompositionClip(const X::UIElement& el) {
  if (!el) return true;
  auto visual = H::ElementCompositionPreview::GetElementVisual(el);
  return !visual || visual.Clip() == nullptr;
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

  // 1. Container View: container_border (bg/border) + clip_border (Border.CornerRadius) -> Canvas.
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
  C::Border clip_border{nullptr};
  C::Canvas inner_canvas{nullptr};
  if (host_grid) {
    for (auto const& el : host_grid.Children()) {
      if (auto b = el.try_as<C::Border>()) {
        if (auto c = b.Child().try_as<C::Canvas>()) {
          clip_border = b;
          inner_canvas = c;
        } else if (!container_border) {
          container_border = b;
        }
      }
    }
  }
  check(container_border != nullptr && clip_border != nullptr && inner_canvas != nullptr,
        "container wraps background/border Border + clip Border -> Canvas");

  if (container_border && clip_border && inner_canvas) {
    check(Near(container_border.CornerRadius().TopLeft, 20.0) &&
              Near(container_border.BorderThickness().Left, 4.0),
          "container Border applies CornerRadius=20 and BorderThickness=4");
    check(Near(clip_border.Margin().Left, 4.0) && Near(clip_border.Margin().Top, 4.0) &&
              Near(clip_border.CornerRadius().TopLeft, 0.0) &&
              clip_border.Clip() == nullptr && inner_canvas.Clip() == nullptr &&
              HasNoCompositionClip(clip_border) && HasNoCompositionClip(inner_canvas),
          "clip_to_bounds=false leaves clip_border radius 0 and inner Canvas unclipped");

    // Enable clip_to_bounds: clip_border.CornerRadius clips inner Canvas natively
    // to (w-2*bw, h-2*bw) with inner radius (r-bw), while container_border stays
    // unclipped so outer border stroke remains visible, with ZERO Composition Visual.Clip.
    parent->SetClipToBounds(true);
    auto rect_clip = inner_canvas.Clip().try_as<M::RectangleGeometry>();
    check(rect_clip != nullptr && Near(rect_clip.Rect().Width, 112.0) &&
              Near(rect_clip.Rect().Height, 72.0),
          "inner Canvas RectangleGeometry clip matches border-inset bounds 112x72");
    check(Near(clip_border.CornerRadius().TopLeft, 16.0) &&
              Near(clip_border.CornerRadius().BottomRight, 16.0) &&
              Near(clip_border.Margin().Left, 4.0) && clip_border.Clip() == nullptr,
          "clip_border applies XAML Border.CornerRadius=16 inset by 4 for rounded child clipping");
    check(HasNoCompositionClip(host_grid) && HasNoCompositionClip(container_border) &&
              HasNoCompositionClip(clip_border) && HasNoCompositionClip(inner_canvas),
          "container rounded clip attaches NO Composition Visual.Clip on any XAML element");
    check(container_border.Clip() == nullptr,
          "container Border itself is unclipped so outer border edge stays visible");

    // Oversized radius clamps uniformly to min(w, h)/2 (40 on 120x80, then 20 on 60x40).
    parent->SetCornerRadius(200.0);
    check(Near(container_border.CornerRadius().TopLeft, 40.0),
          "oversized corner radius clamps Border.CornerRadius to min(120,80)/2=40");
    check(Near(clip_border.CornerRadius().TopLeft, 36.0),
          "oversized corner radius clamps clip_border CornerRadius to min(40-4, 72/2)=36");

    parent->SetFrame(nativeapi::Rectangle{40.0, 30.0, 60.0, 40.0});
    check(Near(container_border.CornerRadius().TopLeft, 20.0) &&
              Near(clip_border.CornerRadius().TopLeft, 16.0) &&
              Near(rect_clip.Rect().Width, 52.0) && Near(rect_clip.Rect().Height, 32.0),
          "resizing updates clamped Border.CornerRadius and inner clip bounds");

    // 0x0 resize clamps clip bounds & radius cleanly, resizing back restores both.
    parent->SetFrame(nativeapi::Rectangle{40.0, 30.0, 0.0, 0.0});
    check(Near(container_border.CornerRadius().TopLeft, 0.0) &&
              Near(clip_border.CornerRadius().TopLeft, 0.0) &&
              Near(rect_clip.Rect().Width, 0.0) && Near(rect_clip.Rect().Height, 0.0),
          "0x0 resize zeroes clamped radius and clip bounds");
    parent->SetFrame(nativeapi::Rectangle{40.0, 30.0, 60.0, 40.0});
    check(Near(container_border.CornerRadius().TopLeft, 20.0) &&
              Near(clip_border.CornerRadius().TopLeft, 16.0) &&
              Near(rect_clip.Rect().Width, 52.0) && Near(rect_clip.Rect().Height, 32.0),
          "resizing back from 0x0 restores clamped radius and clip bounds");

    // Clearing border while clipped updates clip_border Margin and expands clip bounds/radius.
    parent->SetBorder(Color{0, 0, 0, 0}, 0.0);
    check(Near(clip_border.Margin().Left, 0.0) &&
              Near(clip_border.CornerRadius().TopLeft, 20.0) &&
              Near(rect_clip.Rect().Width, 60.0) && Near(rect_clip.Rect().Height, 40.0),
          "clearing border while clipped resets Margin and expands inner clip to 60x40 r=20");

    // Transform lives on container_host (parent of clip_border -> Canvas) -> clip before transform.
    parent->SetTransform(1.25, 0.75, 30.0);
    auto transform = host_grid.RenderTransform().try_as<M::CompositeTransform>();
    check(transform != nullptr && Near(transform.ScaleX(), 1.25) &&
              Near(transform.ScaleY(), 0.75) && Near(transform.Rotation(), 30.0) &&
              Near(host_grid.RenderTransformOrigin().X, 0.5) &&
              Near(host_grid.RenderTransformOrigin().Y, 0.5),
          "container_host CompositeTransform applies scale->rotate around (0.5, 0.5) after inner clip");

    parent->SetOpacity(0.5);
    check(Near(host_grid.Opacity(), 0.5), "container Opacity=0.5 applied once on container_host");

    // Zero radius while still clipped removes rounded clip radius, keeps RectangleGeometry.
    parent->SetCornerRadius(0.0);
    check(Near(container_border.CornerRadius().TopLeft, 0.0) &&
              Near(clip_border.CornerRadius().TopLeft, 0.0) &&
              inner_canvas.Clip() != nullptr && HasNoCompositionClip(inner_canvas),
          "SetCornerRadius(0) removes rounded clip while preserving rectangular clip");

    // Full restoration leaves zero stale clip, margin, transform, border, or opacity.
    parent->SetClipToBounds(false);
    parent->ResetTransform();
    parent->SetOpacity(1.0);
    parent->SetBorder(Color{0, 0, 0, 0}, 0.0);
    check(inner_canvas.Clip() == nullptr &&
              Near(clip_border.CornerRadius().TopLeft, 0.0) &&
              Near(clip_border.Margin().Left, 0.0) &&
              HasNoCompositionClip(clip_border) && HasNoCompositionClip(inner_canvas) &&
              host_grid.RenderTransform() == nullptr && Near(host_grid.Opacity(), 1.0) &&
              Near(container_border.BorderThickness().Left, 0.0),
          "restored container has no stale clip, margin, transform, border, or opacity");
  }

  // 2. CanvasView on WinUI 3: background, clamped cornerRadius, top border overlay,
  //    and safe Border.CornerRadius rounded clip around canvas_content.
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

    C::Border canvas_clip_border{nullptr};
    C::Panel canvas_content{nullptr};
    for (auto const& el : canvas_grid.Children()) {
      if (auto b = el.try_as<C::Border>()) {
        if (auto p = b.Child().try_as<C::Panel>()) {
          canvas_clip_border = b;
          canvas_content = p;
          break;
        }
      }
    }
    check(canvas_clip_border != nullptr && canvas_content != nullptr,
          "CanvasView wraps drawing content in clip Border -> Panel");

    // Top Border overlay exists as last child with thickness=3 and cornerRadius=30.
    C::Border top_border{nullptr};
    const uint32_t count = canvas_grid.Children().Size();
    if (count > 0) {
      top_border = canvas_grid.Children().GetAt(count - 1).try_as<C::Border>();
    }
    check(top_border != nullptr && top_border.Child() == nullptr &&
              Near(top_border.BorderThickness().Left, 3.0) &&
              Near(top_border.CornerRadius().TopLeft, 30.0),
          "CanvasView SetBorder appends top Border overlay with clamped CornerRadius");

    if (canvas_clip_border && canvas_content) {
      auto content_rect_clip = canvas_content.Clip().try_as<M::RectangleGeometry>();
      check(Near(canvas_clip_border.CornerRadius().TopLeft, 30.0) &&
                content_rect_clip != nullptr &&
                Near(content_rect_clip.Rect().Width, 120.0) &&
                Near(content_rect_clip.Rect().Height, 60.0),
            "CanvasView SetClipToBounds(true) uses XAML Border.CornerRadius=30 and content Rect clip 120x60");
      check(canvas_grid.Clip() == nullptr && canvas_clip_border.Clip() == nullptr &&
                HasNoCompositionClip(canvas_grid) &&
                HasNoCompositionClip(canvas_clip_border) &&
                HasNoCompositionClip(canvas_content),
            "CanvasView rounded clip attaches NO Composition Visual.Clip on any XAML element");
    }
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

    bool still_has_top_border = false;
    for (auto const& el : canvas_grid.Children()) {
      if (auto b = el.try_as<C::Border>(); b && b.Child() == nullptr) {
        still_has_top_border = true;
      }
    }
    check(canvas_grid.Background() == nullptr && Near(canvas_grid.CornerRadius().TopLeft, 0.0) &&
              !still_has_top_border && canvas_grid.Clip() == nullptr &&
              (!canvas_clip_border || Near(canvas_clip_border.CornerRadius().TopLeft, 0.0)) &&
              (!canvas_content || canvas_content.Clip() == nullptr) &&
              HasNoCompositionClip(canvas_grid) &&
              canvas_grid.RenderTransform() == nullptr && Near(canvas_grid.Opacity(), 1.0),
          "restored CanvasView removes background, border overlay, clips, transform, and opacity");
  }

  // 3. Label and ImageView: native XAML Border.CornerRadius rounded clipping without Visual.Clip.
  auto label = std::make_shared<Label>("Clipped rounded label");
  label->SetFrame(nativeapi::Rectangle{20.0, 130.0, 120.0, 30.0});
  label->SetBorder(Color::FromRGBA(20, 80, 160, 255), 2.0);
  label->SetCornerRadius(10.0);
  label->SetClipToBounds(true);
  root->AddSubview(label);

  auto label_border = BorrowElement(*label).try_as<C::Border>();
  check(label_border != nullptr && label_border.Child() != nullptr,
        "Label wraps child in XAML Border");
  if (label_border && label_border.Child()) {
    auto label_clip = label_border.Child().Clip().try_as<M::RectangleGeometry>();
    check(Near(label_border.CornerRadius().TopLeft, 10.0) && label_clip != nullptr &&
              Near(label_clip.Rect().Width, 116.0) && Near(label_clip.Rect().Height, 26.0) &&
              HasNoCompositionClip(label_border) && HasNoCompositionClip(label_border.Child()),
          "Label uses Border.CornerRadius=10 and child RectangleGeometry 116x26 with no Visual.Clip");
  }

  auto image_view = std::make_shared<ImageView>();
  image_view->SetFrame(nativeapi::Rectangle{160.0, 130.0, 80.0, 60.0});
  image_view->SetCornerRadius(12.0);
  root->AddSubview(image_view);

  auto image_border = BorrowElement(*image_view).try_as<C::Border>();
  auto image_child = image_border ? image_border.Child().try_as<C::Image>() : C::Image{nullptr};
  check(image_border != nullptr && image_child != nullptr,
        "ImageView wraps XAML Image in clip Border");
  if (image_border && image_child) {
    check(Near(image_border.CornerRadius().TopLeft, 0.0) && image_child.Clip() == nullptr,
          "unclipped plain ImageView keeps CornerRadius=0 and Image unclipped");
    image_view->SetClipToBounds(true);
    auto img_clip = image_child.Clip().try_as<M::RectangleGeometry>();
    check(Near(image_border.CornerRadius().TopLeft, 12.0) && img_clip != nullptr &&
              Near(img_clip.Rect().Width, 80.0) && Near(img_clip.Rect().Height, 60.0) &&
              HasNoCompositionClip(image_border) && HasNoCompositionClip(image_child),
          "clipped ImageView applies Border.CornerRadius=12 and Image Rect clip with no Visual.Clip");
    image_view->SetClipToBounds(false);
    check(Near(image_border.CornerRadius().TopLeft, 0.0) && image_child.Clip() == nullptr,
          "unclipping plain ImageView restores CornerRadius=0 and clears Image clip");
  }

  // 4. Honest per-view and backend RoundedCornerClipping capability reporting.
  auto scroll_view = std::make_shared<ScrollView>();
  auto button = std::make_shared<Button>("OK");
  check(View::GetBackendFeatureSupport(ViewBackend::WinUI3, ViewFeature::RoundedCornerClipping) ==
            ViewFeatureSupport::Approximate,
        "WinUI3 backend-level RoundedCornerClipping remains Approximate");
  check(parent->GetFeatureSupport(ViewFeature::RoundedCornerClipping) ==
            ViewFeatureSupport::Native,
        "WinUI3 Container reports Native RoundedCornerClipping");
  check(canvas->GetFeatureSupport(ViewFeature::RoundedCornerClipping) ==
            ViewFeatureSupport::Native,
        "WinUI3 CanvasView reports Native RoundedCornerClipping");
  check(label->GetFeatureSupport(ViewFeature::RoundedCornerClipping) ==
            ViewFeatureSupport::Native,
        "WinUI3 Label reports Native RoundedCornerClipping");
  check(image_view->GetFeatureSupport(ViewFeature::RoundedCornerClipping) ==
            ViewFeatureSupport::Native,
        "WinUI3 ImageView reports Native RoundedCornerClipping");
  check(root->GetFeatureSupport(ViewFeature::RoundedCornerClipping) ==
            ViewFeatureSupport::Approximate,
        "WinUI3 root View reports Approximate RoundedCornerClipping");
  check(scroll_view->GetFeatureSupport(ViewFeature::RoundedCornerClipping) ==
            ViewFeatureSupport::Approximate,
        "WinUI3 ScrollView reports Approximate RoundedCornerClipping");
  check(button->GetFeatureSupport(ViewFeature::RoundedCornerClipping) ==
            ViewFeatureSupport::Approximate,
        "WinUI3 Button reports Approximate RoundedCornerClipping");

  // 5. Re-enable rounded clipping on all four Border-clipped views and verify
  //    XAML UpdateLayout() succeeds cleanly without 0xc000027b failfast.
  parent->SetCornerRadius(16.0);
  parent->SetClipToBounds(true);
  canvas->SetCornerRadius(16.0);
  canvas->SetClipToBounds(true);
  image_view->SetClipToBounds(true);
  if (auto root_fe = BorrowElement(*parent).try_as<X::FrameworkElement>()) {
    root_fe.UpdateLayout();
  }
  if (auto canvas_fe = BorrowElement(*canvas).try_as<X::FrameworkElement>()) {
    canvas_fe.UpdateLayout();
  }
  if (auto label_fe = BorrowElement(*label).try_as<X::FrameworkElement>()) {
    label_fe.UpdateLayout();
  }
  if (auto image_fe = BorrowElement(*image_view).try_as<X::FrameworkElement>()) {
    image_fe.UpdateLayout();
  }

  root->RemoveSubview(image_view);
  root->RemoveSubview(label);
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
