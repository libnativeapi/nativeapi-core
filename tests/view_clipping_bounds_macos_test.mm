#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>

#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <vector>

#include "../src/application.h"
#include "../src/canvas_view.h"
#include "../src/view.h"
#include "../src/window.h"

using nativeapi::Application;
using nativeapi::CanvasView;
using nativeapi::Color;
using nativeapi::ImageView;
using nativeapi::Label;
using nativeapi::PathCommand;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::View;
using nativeapi::Window;

namespace {

struct Pixel {
  uint8_t r = 0;
  uint8_t g = 0;
  uint8_t b = 0;
  uint8_t a = 0;
};

// Renders a layer-backed NSView subtree into a top-left-origin RGBA bitmap.
std::vector<uint8_t> RenderLayerRGBA(NSView* view, int width, int height) {
  std::vector<uint8_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u, 0u);
  view.wantsLayer = YES;
  [view layoutSubtreeIfNeeded];
  [view displayIfNeeded];
  [CATransaction flush];
  CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CGContextRef ctx = CGBitmapContextCreate(
      pixels.data(), static_cast<size_t>(width), static_cast<size_t>(height), 8,
      static_cast<size_t>(width) * 4u, space,
      static_cast<uint32_t>(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big);
  if (ctx) {
    // CALayer::renderInContext: draws into the current CTM; when the layer is
    // geometry-flipped (top-left origin), flip the bitmap CTM so row 0 is top.
    if (view.layer.geometryFlipped) {
      CGContextTranslateCTM(ctx, 0.0, static_cast<CGFloat>(height));
      CGContextScaleCTM(ctx, 1.0, -1.0);
    }
    [view.layer renderInContext:ctx];
    CGContextRelease(ctx);
  }
  if (space) {
    CGColorSpaceRelease(space);
  }
  return pixels;
}

Pixel SamplePixel(const std::vector<uint8_t>& pixels, int width, int x, int y) {
  const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4u;
  return Pixel{pixels[idx + 0], pixels[idx + 1], pixels[idx + 2], pixels[idx + 3]};
}

bool NearColor(Pixel p, uint8_t r, uint8_t g, uint8_t b, int tol = 18) {
  return std::abs(static_cast<int>(p.r) - static_cast<int>(r)) <= tol &&
         std::abs(static_cast<int>(p.g) - static_cast<int>(g)) <= tol &&
         std::abs(static_cast<int>(p.b) - static_cast<int>(b)) <= tol;
}

bool NearDouble(double a, double b, double tol = 1e-3) {
  return std::fabs(a - b) <= tol;
}

// Transforms a local 2D point by CATransform3D (row-vector convention).
CGPoint TransformPoint(CATransform3D t, CGFloat x, CGFloat y) {
  return CGPointMake(x * t.m11 + y * t.m21 + t.m41, x * t.m12 + y * t.m22 + t.m42);
}

}  // namespace

int main() {
  @autoreleasepool {
    int failures = 0;
    auto check = [&](bool ok, const char* what) {
      if (!ok) {
        std::cerr << "FAIL: " << what << std::endl;
        ++failures;
      }
    };

    Application::GetInstance();

    auto window = std::make_shared<Window>();
    window->SetContentSize(nativeapi::Size{240.0, 180.0});
    NSWindow* host = (__bridge NSWindow*)window->GetNativeObject();
    [host orderBack:nil];
    [host displayIfNeeded];
    auto root = window->GetContentView();
    check(root != nullptr, "root view exists");
    if (!root) {
      return 1;
    }

    // White backdrop container (flipped NSView -> predictable top-left coordinates).
    auto stage = std::make_shared<View>();
    stage->SetFrame(nativeapi::Rectangle{0.0, 0.0, 240.0, 180.0});
    stage->SetBackgroundColor(Color::FromRGBA(255, 255, 255, 255));
    root->AddSubview(stage);
    NSView* ns_stage = (__bridge NSView*)stage->GetNativeObject();

    // 1. Rounded parent with border + overflowing red child View.
    auto parent = std::make_shared<View>();
    parent->SetFrame(nativeapi::Rectangle{60.0, 40.0, 120.0, 80.0});
    parent->SetBackgroundColor(Color::FromRGBA(240, 240, 240, 255));
    parent->SetBorder(Color::FromRGBA(0, 80, 240, 255), 4.0);
    parent->SetCornerRadius(24.0);
    stage->AddSubview(parent);

    auto child = std::make_shared<View>();
    child->SetFrame(nativeapi::Rectangle{-20.0, -20.0, 160.0, 120.0});
    child->SetBackgroundColor(Color::FromRGBA(240, 30, 30, 255));
    parent->AddSubview(child);

    NSView* ns_parent = (__bridge NSView*)parent->GetNativeObject();
    check(ns_parent.layer != nil && NearDouble(ns_parent.layer.cornerRadius, 24.0) &&
              !ns_parent.layer.masksToBounds && NearDouble(ns_parent.layer.borderWidth, 4.0),
          "macOS CALayer reflects cornerRadius=24, masksToBounds=NO, borderWidth=4");

    // Unclipped: overflowing child paints outside parent left edge (50, 80).
    {
      const auto img = RenderLayerRGBA(ns_stage, 240, 180);
      check(NearColor(SamplePixel(img, 240, 50, 80), 240, 30, 30),
            "unclipped overflowing child is visible outside parent bounds");
    }

    // Clipped: outside edge & rounded corner clipped, border outer edge visible, interior visible.
    parent->SetClipToBounds(true);
    check(ns_parent.layer.masksToBounds == YES, "SetClipToBounds(true) enables masksToBounds");
    {
      const auto img = RenderLayerRGBA(ns_stage, 240, 180);
      check(NearColor(SamplePixel(img, 240, 50, 80), 255, 255, 255),
            "clipped overflowing child is hidden outside parent left edge");
      check(NearColor(SamplePixel(img, 240, 62, 42), 255, 255, 255),
            "clipped overflowing child is hidden outside rounded corner arc");
      check(NearColor(SamplePixel(img, 240, 120, 41), 0, 80, 240),
            "border outer edge remains visible when clip_to_bounds is true");
      check(NearColor(SamplePixel(img, 240, 120, 80), 240, 30, 30),
            "child interior remains visible inside clipped rounded parent");
    }

    // 2. Transform order (scale -> clockwise rotate around center) on both flipped and non-flipped views.
    parent->SetTransform(1.5, 0.5, 90.0);
    {
      // Flipped parent bounds: 120x80, center=(60, 40).
      // Local point (70, 40) -> offset (+10, 0) -> scale (+15, 0) -> CW 90deg (0, +15) -> (60, 55).
      const CGPoint mapped = TransformPoint(ns_parent.layer.transform, 70.0, 40.0);
      check(NearDouble(mapped.x, 60.0, 0.1) && NearDouble(mapped.y, 55.0, 0.1),
            "flipped View applies scale before clockwise rotation around center");
    }
    // Resizing updates the transform center pivot.
    parent->SetFrame(nativeapi::Rectangle{60.0, 40.0, 100.0, 60.0});
    {
      // Center is now (50, 30); local (60, 30) -> (+10, 0) -> (+15, 0) -> (0, +15) -> (50, 45).
      const CGPoint mapped = TransformPoint(ns_parent.layer.transform, 60.0, 30.0);
      check(NearDouble(mapped.x, 50.0, 0.1) && NearDouble(mapped.y, 45.0, 0.1),
            "resizing updates macOS CALayer transform center");
    }
    parent->SetFrame(nativeapi::Rectangle{60.0, 40.0, 120.0, 80.0});
    parent->ResetTransform();
    check(CATransform3DIsIdentity(ns_parent.layer.transform),
          "ResetTransform restores CATransform3DIdentity");

    // Non-flipped view (ImageView) must also rotate clockwise in screen space.
    auto image_view = std::make_shared<ImageView>();
    image_view->SetFrame(nativeapi::Rectangle{10.0, 10.0, 100.0, 60.0});
    stage->AddSubview(image_view);
    image_view->SetTransform(1.5, 0.5, 90.0);
    {
      NSView* ns_img = (__bridge NSView*)image_view->GetNativeObject();
      // In non-flipped y-up coords, clockwise 90deg maps (+10, 0) -> (+15, 0) -> (0, -15) -> (50, 15).
      const CGPoint mapped = TransformPoint(ns_img.layer.transform, 60.0, 30.0);
      const CGFloat expected_y = (ns_img.layer.geometryFlipped || ns_img.isFlipped) ? 45.0 : 15.0;
      check(NearDouble(mapped.x, 50.0, 0.1) && NearDouble(mapped.y, expected_y, 0.1),
            "non-flipped ImageView rotates clockwise with scale-before-rotate");
    }
    stage->RemoveSubview(image_view);

    // 3. Label uses layer.backgroundColor so cornerRadius rounds its background cleanly.
    auto label = std::make_shared<Label>("Badge");
    label->SetFrame(nativeapi::Rectangle{10.0, 10.0, 80.0, 28.0});
    label->SetBackgroundColor(Color::FromRGBA(40, 160, 80, 255));
    label->SetCornerRadius(14.0);
    stage->AddSubview(label);
    {
      NSTextField* ns_label = (__bridge NSTextField*)label->GetNativeObject();
      check(!ns_label.drawsBackground && ns_label.layer.backgroundColor != nil &&
                NearDouble(ns_label.layer.cornerRadius, 14.0),
            "Label paints background via CALayer so cornerRadius rounds it cleanly");
    }
    stage->RemoveSubview(label);

    // 4. Single-pass opacity (no double alpha compositing) + CanvasView boundary properties.
    parent->SetVisible(false);

    // Translucent layer-backed View over white backdrop -> composites once at 0.5 alpha.
    auto translucent = std::make_shared<View>();
    translucent->SetFrame(nativeapi::Rectangle{40.0, 30.0, 120.0, 80.0});
    translucent->SetBackgroundColor(Color::FromRGBA(255, 0, 0, 255));
    translucent->SetCornerRadius(20.0);
    translucent->SetClipToBounds(true);
    translucent->SetOpacity(0.5);
    stage->AddSubview(translucent);
    {
      const auto img = RenderLayerRGBA(ns_stage, 240, 180);
      // 0.5 opaque red over white => RGB ~(255, 128, 128); double opacity would give ~(255, 191, 191).
      const Pixel mid = SamplePixel(img, 240, 100, 70);
      check(NearColor(mid, 255, 128, 128, 22),
            "translucent View opacity=0.5 composites once over white backdrop");
      // Rounded corner outside arc stays white.
      check(NearColor(SamplePixel(img, 240, 42, 32), 255, 255, 255),
            "translucent View rounded corner stays clipped to backdrop");
    }
    translucent->SetOpacity(1.0);
    translucent->SetCornerRadius(0.0);
    translucent->SetClipToBounds(false);
    {
      const auto img = RenderLayerRGBA(ns_stage, 240, 180);
      check(NearColor(SamplePixel(img, 240, 100, 70), 255, 0, 0),
            "restored opacity=1.0 renders full opaque red");
      check(NearColor(SamplePixel(img, 240, 42, 32), 255, 0, 0),
            "restored cornerRadius=0 fills previously clipped corner");
    }
    stage->RemoveSubview(translucent);

    // CanvasView: drawRect: keeps full source alpha (no pre-multiplication by view opacity),
    // while NSView.alphaValue + CALayer cornerRadius/masksToBounds handle compositing and clipping.
    auto canvas = std::make_shared<CanvasView>();
    canvas->SetFrame(nativeapi::Rectangle{40.0, 30.0, 120.0, 80.0});
    canvas->SetFillColor(Color::FromRGBA(255, 0, 0, 255));
    canvas->SetCornerRadius(20.0);
    canvas->SetClipToBounds(true);
    canvas->SetOpacity(0.5);
    stage->AddSubview(canvas);
    {
      NSView* ns_canvas = (__bridge NSView*)canvas->GetNativeObject();
      check(ns_canvas.layer != nil && NearDouble(ns_canvas.layer.cornerRadius, 20.0) &&
                ns_canvas.layer.masksToBounds == YES && NearDouble(ns_canvas.alphaValue, 0.5),
            "CanvasView applies cornerRadius=20, masksToBounds=YES, alphaValue=0.5");

      // Render drawRect: directly into an offscreen bitmap context to verify CanvasView
      // does not bake view opacity=0.5 into its CoreGraphics fill (preventing double alpha).
      std::vector<uint8_t> canvas_px(120u * 80u * 4u, 0u);
      CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
      CGContextRef ctx = CGBitmapContextCreate(
          canvas_px.data(), 120, 80, 8, 120u * 4u, space,
          static_cast<uint32_t>(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big);
      if (ctx) {
        CGContextTranslateCTM(ctx, 0.0, 80.0);
        CGContextScaleCTM(ctx, 1.0, -1.0);
        NSGraphicsContext* prev = [NSGraphicsContext currentContext];
        NSGraphicsContext* ngc = [NSGraphicsContext graphicsContextWithCGContext:ctx flipped:YES];
        [NSGraphicsContext setCurrentContext:ngc];
        [ns_canvas drawRect:ns_canvas.bounds];
        [NSGraphicsContext setCurrentContext:prev];
        CGContextRelease(ctx);
      }
      if (space) {
        CGColorSpaceRelease(space);
      }
      const Pixel drawn = SamplePixel(canvas_px, 120, 60, 40);
      check(NearColor(drawn, 255, 0, 0) && drawn.a >= 245,
            "CanvasView drawRect keeps full alpha so alphaValue composites opacity only once");

      // 5. Restore initial properties on CanvasView: verify no stale clip or opacity.
      canvas->SetOpacity(1.0);
      canvas->SetCornerRadius(0.0);
      canvas->SetClipToBounds(false);
      check(NearDouble(ns_canvas.layer.cornerRadius, 0.0) &&
                ns_canvas.layer.masksToBounds == NO && NearDouble(ns_canvas.alphaValue, 1.0),
            "CanvasView restores cornerRadius=0, masksToBounds=NO, alphaValue=1.0");
    }
    stage->RemoveSubview(canvas);

    parent->SetVisible(true);
    parent->SetClipToBounds(false);
    parent->SetCornerRadius(0.0);
    parent->SetBorder(Color{0, 0, 0, 0}, 0.0);
    {
      const auto img = RenderLayerRGBA(ns_stage, 240, 180);
      check(NearColor(SamplePixel(img, 240, 50, 80), 240, 30, 30),
            "restored parent no longer clips overflowing child");
    }

    window->Close();

    if (failures == 0) {
      std::cout << "view_clipping_bounds_macos_test: all passed" << std::endl;
    }
    return failures == 0 ? 0 : 1;
  }
}
