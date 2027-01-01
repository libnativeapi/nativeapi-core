// Desktop regression suite for single-View capture (Issue #245):
// - Nested views & semi-transparent content
// - Transparent background preservation vs opaque backend rejection
// - Sub-region capture & logical-to-pixel rounding
// - Parent SetClipToBounds clipping & ScrollView viewport clipping
// - 2D transforms (SetTransform)
// - Overlapping external window occlusion isolation
// - Unmounted, hidden, empty region, invalid region, unsupported configs
// - Async cancellation & async window destruction
// - WindowCrop authorization & window_source mismatch rejection
// - Independent Windows classic Win32 (Native) vs WinUI 3 backend verification

#include "../src/application.h"
#include "../src/capture_source.h"
#include "../src/foundation/color.h"
#include "../src/foundation/dispatcher.h"
#include "../src/image.h"
#include "../src/screen_capturer.h"
#include "../src/scroll_view.h"
#include "../src/view.h"
#include "../src/window.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "../src/platform/windows/gdiplus_compat.h"
#ifdef NATIVEAPI_TEST_WINUI3
#include "../src/platform/windows/winui3_runtime_windows.h"
#endif
#elif defined(__APPLE__)
#import <Cocoa/Cocoa.h>
#elif defined(__linux__) && !defined(__ANDROID__)
#include <gdk-pixbuf/gdk-pixbuf.h>
#include "gtk_test_compat.h"
#endif

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using namespace nativeapi;

namespace {

struct PixelRgba {
  uint8_t r = 0;
  uint8_t g = 0;
  uint8_t b = 0;
  uint8_t a = 0;
  bool valid = false;
};

PixelRgba SampleImagePixel(const std::shared_ptr<Image>& image, int x, int y) {
  PixelRgba out{};
  if (!image || x < 0 || y < 0) return out;
  const nativeapi::Size sz = image->GetSize();
  if (x >= static_cast<int>(sz.width) || y >= static_cast<int>(sz.height)) return out;
#ifdef _WIN32
  auto* bmp = static_cast<Gdiplus::Bitmap*>(image->GetNativeObject());
  if (!bmp) return out;
  Gdiplus::Color c;
  if (bmp->GetPixel(x, y, &c) != Gdiplus::Ok) return out;
  out.r = c.GetR();
  out.g = c.GetG();
  out.b = c.GetB();
  out.a = c.GetA();
  out.valid = true;
#elif defined(__APPLE__)
  @autoreleasepool {
    NSImage* ns_image = (__bridge NSImage*)image->GetNativeObject();
    if (!ns_image) return out;
    NSRect proposed = NSMakeRect(0, 0, ns_image.size.width, ns_image.size.height);
    CGImageRef cg = [ns_image CGImageForProposedRect:&proposed context:nil hints:nil];
    if (!cg) return out;
    const size_t w = CGImageGetWidth(cg);
    const size_t h = CGImageGetHeight(cg);
    if (static_cast<size_t>(x) >= w || static_cast<size_t>(y) >= h) return out;
    std::vector<uint8_t> buf(w * h * 4, 0);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(
        buf.data(), w, h, 8, w * 4, space,
        kCGBitmapByteOrder32Big | kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(space);
    if (!ctx) return out;
    CGContextDrawImage(ctx, CGRectMake(0, 0, static_cast<CGFloat>(w), static_cast<CGFloat>(h)), cg);
    CGContextRelease(ctx);
    const uint8_t* p = buf.data() + (static_cast<size_t>(y) * w + static_cast<size_t>(x)) * 4;
    const uint8_t a = p[3];
    if (a == 0) {
      out = {0, 0, 0, 0, true};
    } else if (a == 255) {
      out = {p[0], p[1], p[2], 255, true};
    } else {
      out.r = static_cast<uint8_t>(std::min<unsigned>(255u, (p[0] * 255u + a / 2u) / a));
      out.g = static_cast<uint8_t>(std::min<unsigned>(255u, (p[1] * 255u + a / 2u) / a));
      out.b = static_cast<uint8_t>(std::min<unsigned>(255u, (p[2] * 255u + a / 2u) / a));
      out.a = a;
      out.valid = true;
    }
  }
#elif defined(__linux__) && !defined(__ANDROID__)
  auto* pixbuf = static_cast<GdkPixbuf*>(image->GetNativeObject());
  if (!pixbuf) return out;
  const int channels = gdk_pixbuf_get_n_channels(pixbuf);
  const int stride = gdk_pixbuf_get_rowstride(pixbuf);
  const guchar* pixels = gdk_pixbuf_get_pixels(pixbuf);
  if (!pixels || channels < 3) return out;
  const guchar* p = pixels + static_cast<size_t>(y) * static_cast<size_t>(stride) +
                    static_cast<size_t>(x) * static_cast<size_t>(channels);
  out.r = p[0];
  out.g = p[1];
  out.b = p[2];
  out.a = channels >= 4 ? p[3] : 255;
  out.valid = true;
#endif
  return out;
}

void PumpFor(int ms) {
  auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < deadline) {
    RunMainThreadLoopFor(10);
  }
}

bool WaitUntil(const std::function<bool()>& pred, int timeout_ms = 8000) {
  auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  while (!pred() && std::chrono::steady_clock::now() < deadline) {
    RunMainThreadLoopFor(10);
  }
  return pred();
}

ViewCaptureResult CaptureSync(const std::shared_ptr<View>& view,
                              const ViewCaptureOptions& options,
                              int* call_count = nullptr,
                              bool* non_reentrant = nullptr) {
  ViewCaptureResult captured;
  int calls = 0;
  bool in_call = true;
  bool deferred_ok = true;
  auto req = ScreenCapturer::CaptureView(view, options, [&](const ViewCaptureResult& r) {
    if (in_call) deferred_ok = false;
    ++calls;
    captured = r;
  });
  in_call = false;
  if (req != 0) {
    WaitUntil([&] { return calls > 0; });
    PumpFor(20);
  }
  if (call_count) *call_count = calls;
  if (non_reentrant) *non_reentrant = deferred_ok;
  return captured;
}

const char* BackendName(ViewBackend b) {
  return b == ViewBackend::WinUI3 ? "WinUI3" : "Native";
}

int RunBackendSuite(ViewBackend target_backend) {
  int failures = 0;
  auto check = [&](bool cond, const std::string& label) {
    if (!cond) {
      std::cerr << "FAIL [" << BackendName(target_backend) << "]: " << label << std::endl;
      ++failures;
    }
  };

  if (!View::IsBackendSupported(target_backend)) {
    std::cout << "SKIP [" << BackendName(target_backend) << "]: view backend not compiled in\n";
    return 0;
  }
  View::SetDefaultBackend(target_backend);
  check(ScreenCapturer::IsViewCaptureSupportedForBackend(
            target_backend, ViewCaptureMethod::DirectSnapshot),
        "IsViewCaptureSupportedForBackend(DirectSnapshot) == true");
  check(ScreenCapturer::IsViewCaptureSupported(ViewCaptureMethod::Auto),
        "IsViewCaptureSupported(Auto) == true");

  // 1. Detached / unmounted view -> NotMounted.
  {
    auto detached = std::make_shared<View>();
    detached->SetFrame({0, 0, 80, 40});
    int calls = 0;
    bool deferred = false;
    auto r = CaptureSync(detached, {}, &calls, &deferred);
    check(calls == 1 && deferred, "detached capture invokes callback once asynchronously");
    check(r.status == ViewCaptureStatus::NotMounted && !r.image, "detached view -> NotMounted");
    check(r.view_backend == target_backend, "detached view reports actual view_backend");
  }

  // Create test host window with nested views.
  auto window = std::make_shared<Window>();
  window->SetBounds({120, 120, 420, 340});
  window->SetBackgroundColor(Color::FromRGBA(240, 240, 240, 255));
  auto root = window->GetContentView();
  check(root != nullptr && root->GetBackend() == target_backend,
        "window root view matches requested backend");
  if (!root) {
    return failures + 1;
  }

  // 2. Hidden window -> Hidden.
  {
    auto box = std::make_shared<View>();
    box->SetFrame({20, 20, 100, 80});
    box->SetBackgroundColor(Color::FromRGBA(220, 30, 30, 255));
    root->AddSubview(box);
    auto r = CaptureSync(box, {});
    check(r.status == ViewCaptureStatus::Hidden && !r.image, "hidden window -> Hidden");
    root->RemoveSubview(box);
  }

  window->Show();
  PumpFor(150);

  // 3. Nested semi-transparent container + transparent corner verification.
  auto container = std::make_shared<View>();
  container->SetFrame({20, 20, 160, 100});
  // Leave container background transparent to verify transparency semantics.
  container->SetBackgroundColor(Color::FromRGBA(0, 0, 0, 0));

  auto red_child = std::make_shared<View>();
  red_child->SetFrame({0, 0, 100, 100});
  red_child->SetBackgroundColor(Color::FromRGBA(240, 20, 20, 255));
  container->AddSubview(red_child);

  auto overlay_child = std::make_shared<View>();
  overlay_child->SetFrame({40, 20, 80, 60});
  overlay_child->SetBackgroundColor(Color::FromRGBA(20, 40, 240, 128));
  container->AddSubview(overlay_child);

  root->AddSubview(container);
  PumpFor(150);

  {
    ViewCaptureOptions opts;
    opts.method = ViewCaptureMethod::DirectSnapshot;
    int calls = 0;
    bool deferred = false;
    auto r = CaptureSync(container, opts, &calls, &deferred);
    check(calls == 1 && deferred, "DirectSnapshot delivers asynchronously exactly once");
    check(r.status == ViewCaptureStatus::Succeeded && r.image != nullptr,
          "DirectSnapshot succeeds on nested semi-transparent views: " + r.error_message);
    if (r.status == ViewCaptureStatus::Succeeded && r.image) {
      check(r.method == ViewCaptureMethod::DirectSnapshot, "result.method == DirectSnapshot");
      check(r.view_backend == target_backend, "result.view_backend matches target backend");
      check(r.scale_factor > 0.0, "result.scale_factor > 0");
      check(r.color_space == ViewCaptureColorSpace::Srgb, "result.color_space == Srgb");
      check(r.pixel_format != ViewCapturePixelFormat::Unknown, "result.pixel_format != Unknown");
      check(r.occlusion_behavior == ViewCaptureOcclusionBehavior::Excluded,
            "DirectSnapshot occlusion_behavior == Excluded");
      const nativeapi::Size img_sz = r.image->GetSize();
      check(img_sz.width == r.pixel_size.width && img_sz.height == r.pixel_size.height,
            "image->GetSize() matches result.pixel_size");
      check(r.pixel_bounds.width == r.pixel_size.width &&
                r.pixel_bounds.height == r.pixel_size.height,
            "result.pixel_bounds size matches result.pixel_size");
      const int expected_w = static_cast<int>(std::ceil(160.0 * r.scale_factor - 1e-9));
      const int expected_h = static_cast<int>(std::ceil(100.0 * r.scale_factor - 1e-9));
      check(std::abs(static_cast<int>(r.pixel_size.width) - expected_w) <= 1 &&
                std::abs(static_cast<int>(r.pixel_size.height) - expected_h) <= 1,
            "pixel dimensions match logical size * actual scale_factor");

      // Sample pure red region (x=15, y=50 logical).
      const int red_px = static_cast<int>(std::floor(15.0 * r.scale_factor));
      const int red_py = static_cast<int>(std::floor(50.0 * r.scale_factor));
      const PixelRgba p_red = SampleImagePixel(r.image, red_px, red_py);
      check(p_red.valid && p_red.r > 180 && p_red.g < 80 && p_red.b < 80,
            "pure red child pixel verified");

      // Sample semi-transparent blue over red overlap (x=70, y=50 logical).
      const int blend_px = static_cast<int>(std::floor(70.0 * r.scale_factor));
      const int blend_py = static_cast<int>(std::floor(50.0 * r.scale_factor));
      const PixelRgba p_blend = SampleImagePixel(r.image, blend_px, blend_py);
      check(p_blend.valid && p_blend.b > 60 && p_blend.r > 60,
            "semi-transparent overlay blended over red child verified");

      // Sample transparent corner (x=145, y=10 logical).
      const int bg_px = static_cast<int>(std::floor(145.0 * r.scale_factor));
      const int bg_py = static_cast<int>(std::floor(10.0 * r.scale_factor));
      const PixelRgba p_bg = SampleImagePixel(r.image, bg_px, bg_py);
      if (r.preserves_transparency) {
        check(p_bg.valid && p_bg.a < 20, "transparent background pixel has ~0 alpha");
      } else {
        check(p_bg.valid && p_bg.a == 255, "opaque backend pixel has 255 alpha");
      }
    }
  }

  // 3b. Root view DirectSnapshot with sub-region (verifies identity/root capture path
  // on GTK 4 without solid hot-pink GSK fallback and WinUI 3 RenderTargetBitmap capture
  // with full pixel readback).
  {
    // Snapshot only the view subtree. GTK draws the window background
    // outside it, so give the content itself a deterministic backdrop.
    auto backdrop = std::make_shared<View>();
    backdrop->SetFrame({180, 115, 30, 30});
    backdrop->SetBackgroundColor(Color::FromRGBA(240, 240, 240, 255));
    root->AddSubview(backdrop);
    PumpFor(80);
    ViewCaptureOptions root_opts;
    root_opts.method = ViewCaptureMethod::DirectSnapshot;
    root_opts.region_enabled = true;
    root_opts.region = {10.0, 10.0, 200.0, 130.0};
    auto r = CaptureSync(root, root_opts);
    root->RemoveSubview(backdrop);
    check(r.status == ViewCaptureStatus::Succeeded && r.image != nullptr,
          "root view DirectSnapshot with sub-region succeeds: " + r.error_message);
    if (r.status == ViewCaptureStatus::Succeeded && r.image) {
      const int exp_w = static_cast<int>(std::ceil(200.0 * r.scale_factor - 1e-9));
      const int exp_h = static_cast<int>(std::ceil(130.0 * r.scale_factor - 1e-9));
      check(std::abs(static_cast<int>(r.pixel_size.width) - exp_w) <= 1 &&
                std::abs(static_cast<int>(r.pixel_size.height) - exp_h) <= 1,
            "root view sub-region pixel dimensions match logical region * scale_factor");

      // Sample inside red_child (at root (35, 70) -> region (25, 60)).
      const int red_px = static_cast<int>(std::floor(25.0 * r.scale_factor));
      const int red_py = static_cast<int>(std::floor(60.0 * r.scale_factor));
      const PixelRgba p_red = SampleImagePixel(r.image, red_px, red_py);
      check(p_red.valid && p_red.r > 180 && p_red.g < 80 && p_red.b < 80,
            "root view DirectSnapshot renders red child (not solid hot-pink or blank)");

      // Sample backdrop outside container (at root (195, 130) -> region (185, 120)).
      const int bg_px = static_cast<int>(std::floor(185.0 * r.scale_factor));
      const int bg_py = static_cast<int>(std::floor(120.0 * r.scale_factor));
      const PixelRgba p_win = SampleImagePixel(r.image, bg_px, bg_py);
      check(p_win.valid && p_win.r > 180 && p_win.g > 180 && p_win.b > 180 &&
                !(p_win.r == p_red.r && p_win.g == p_red.g && p_win.b == p_red.b),
            "root view DirectSnapshot preserves distinct light backdrop");
    }
  }

  // 4. Sub-region capture + invalid region checks.
  {
    ViewCaptureOptions sub;
    sub.method = ViewCaptureMethod::DirectSnapshot;
    sub.region_enabled = true;
    sub.region = {10.0, 10.0, 50.0, 40.0};
    auto r = CaptureSync(red_child, sub);
    check(r.status == ViewCaptureStatus::Succeeded && r.image != nullptr,
          "sub-region capture succeeds");
    if (r.status == ViewCaptureStatus::Succeeded) {
      const int exp_w = static_cast<int>(std::ceil(50.0 * r.scale_factor - 1e-9));
      const int exp_h = static_cast<int>(std::ceil(40.0 * r.scale_factor - 1e-9));
      check(std::abs(static_cast<int>(r.pixel_size.width) - exp_w) <= 1 &&
                std::abs(static_cast<int>(r.pixel_size.height) - exp_h) <= 1,
            "sub-region pixel size matches logical sub-region * scale");
    }

    ViewCaptureOptions bad_oob = sub;
    bad_oob.region = {80.0, 0.0, 50.0, 40.0};  // extends past red_child width=100
    auto r_oob = CaptureSync(red_child, bad_oob);
    check(r_oob.status == ViewCaptureStatus::InvalidRegion,
          "out-of-bounds sub-region -> InvalidRegion");

    ViewCaptureOptions bad_nan = sub;
    bad_nan.region = {std::numeric_limits<double>::quiet_NaN(), 0, 10, 10};
    auto r_nan = CaptureSync(red_child, bad_nan);
    check(r_nan.status == ViewCaptureStatus::InvalidRegion, "NaN sub-region -> InvalidRegion");
  }

  // 5. Unsupported options check.
  {
    ViewCaptureOptions bad_cursor;
    bad_cursor.method = ViewCaptureMethod::DirectSnapshot;
    bad_cursor.include_cursor = true;
    check(CaptureSync(red_child, bad_cursor).status == ViewCaptureStatus::Unsupported,
          "DirectSnapshot + include_cursor -> Unsupported");

    ViewCaptureOptions bad_clip;
    bad_clip.method = ViewCaptureMethod::WindowCrop;
    bad_clip.clip_to_ancestors = false;
    check(CaptureSync(red_child, bad_clip).status == ViewCaptureStatus::Unsupported,
          "WindowCrop + clip_to_ancestors=false -> Unsupported");

#ifdef _WIN32
    if (target_backend == ViewBackend::Native) {
      ViewCaptureOptions need_alpha;
      need_alpha.method = ViewCaptureMethod::DirectSnapshot;
      need_alpha.preserve_transparency = true;
      check(CaptureSync(container, need_alpha).status == ViewCaptureStatus::Unsupported,
            "Classic Win32 DirectSnapshot + preserve_transparency=true -> Unsupported");
    } else if (target_backend == ViewBackend::WinUI3) {
      ViewCaptureOptions need_alpha;
      need_alpha.method = ViewCaptureMethod::DirectSnapshot;
      need_alpha.preserve_transparency = true;
      auto r_alpha = CaptureSync(container, need_alpha);
      check(r_alpha.status == ViewCaptureStatus::Succeeded && r_alpha.preserves_transparency,
            "WinUI 3 DirectSnapshot + preserve_transparency=true succeeds");
    }
#endif
  }

  // 6. Hidden view and empty 0x0 view.
  {
    red_child->SetVisible(false);
    check(CaptureSync(red_child, {}).status == ViewCaptureStatus::Hidden, "hidden view -> Hidden");
    red_child->SetVisible(true);

    auto zero_view = std::make_shared<View>();
    zero_view->SetFrame({10, 10, 0, 0});
    root->AddSubview(zero_view);
    PumpFor(40);
    check(CaptureSync(zero_view, {}).status == ViewCaptureStatus::EmptyRegion,
          "0x0 view -> EmptyRegion");
    root->RemoveSubview(zero_view);
  }

  // 7. Parent clipping (SetClipToBounds(true)).
  {
    auto clipper = std::make_shared<View>();
    clipper->SetFrame({200, 20, 80, 80});
    clipper->SetClipToBounds(true);

    auto half_out = std::make_shared<View>();
    half_out->SetFrame({40, 0, 80, 80});
    half_out->SetBackgroundColor(Color::FromRGBA(20, 200, 40, 255));
    clipper->AddSubview(half_out);

    auto all_out = std::make_shared<View>();
    all_out->SetFrame({100, 0, 40, 40});
    all_out->SetBackgroundColor(Color::FromRGBA(20, 200, 40, 255));
    clipper->AddSubview(all_out);

    root->AddSubview(clipper);
    PumpFor(80);

    auto r_half = CaptureSync(half_out, {});
    check(r_half.status == ViewCaptureStatus::Succeeded,
          "partially clipped child captures clipped portion");
    if (r_half.status == ViewCaptureStatus::Succeeded) {
      check(r_half.logical_bounds.width <= 41.0,
            "partially clipped child logical width clipped to parent (~40pt)");
    }
    auto r_all_out = CaptureSync(all_out, {});
    check(r_all_out.status == ViewCaptureStatus::EmptyRegion,
          "fully clipped child -> EmptyRegion");

    root->RemoveSubview(clipper);
  }

  // 8. ScrollView viewport clipping and scroll offset.
  {
    auto scroll = std::make_shared<ScrollView>();
    scroll->SetFrame({20, 140, 140, 80});
    scroll->SetContentSize({140, 240});
    auto content = scroll->GetContentView();

    auto top_item = std::make_shared<View>();
    top_item->SetFrame({0, 0, 120, 50});
    top_item->SetBackgroundColor(Color::FromRGBA(230, 40, 40, 255));
    content->AddSubview(top_item);

    auto bottom_item = std::make_shared<View>();
    bottom_item->SetFrame({0, 170, 120, 50});
    bottom_item->SetBackgroundColor(Color::FromRGBA(30, 210, 60, 255));
    content->AddSubview(bottom_item);

    root->AddSubview(scroll);
    PumpFor(100);

    check(CaptureSync(bottom_item, {}).status == ViewCaptureStatus::EmptyRegion,
          "scrolled-out bottom item -> EmptyRegion before scroll");

    scroll->SetScrollOffset({0, 150}, false);
    PumpFor(100);

    auto r_bottom = CaptureSync(bottom_item, {});
    check(r_bottom.status == ViewCaptureStatus::Succeeded && r_bottom.image != nullptr,
          "scrolled-in bottom item captures after SetScrollOffset");
    if (r_bottom.status == ViewCaptureStatus::Succeeded && r_bottom.image) {
      const PixelRgba p = SampleImagePixel(
          r_bottom.image, static_cast<int>(r_bottom.pixel_size.width / 2),
          static_cast<int>(r_bottom.pixel_size.height / 2));
      check(p.valid && p.g > 150 && p.r < 90, "scrolled-in green item pixel verified");
    }
    check(CaptureSync(top_item, {}).status == ViewCaptureStatus::EmptyRegion,
          "scrolled-out top item -> EmptyRegion after scroll");

    root->RemoveSubview(scroll);
  }

  // 8b. 2D transform (SetTransform) verification on backends that apply native transforms.
  {
    auto transformed = std::make_shared<View>();
    transformed->SetFrame({220, 140, 60, 40});
    transformed->SetBackgroundColor(Color::FromRGBA(220, 160, 20, 255));
    transformed->SetTransform(1.5, 1.5, 45.0);
    root->AddSubview(transformed);
    PumpFor(100);

    auto r_xf = CaptureSync(transformed, {});
    check(r_xf.status == ViewCaptureStatus::Succeeded && r_xf.image != nullptr,
          "transformed view DirectSnapshot succeeds");
    if (r_xf.status == ViewCaptureStatus::Succeeded) {
#if defined(__APPLE__) || defined(NATIVEAPI_LINUX_GTK4)
      check(r_xf.logical_bounds.width > 65.0 && r_xf.logical_bounds.height > 65.0,
            "scaled+rotated view expands captured logical bounding box");
#elif defined(_WIN32)
      if (target_backend == ViewBackend::WinUI3) {
        check(r_xf.logical_bounds.width > 65.0 && r_xf.logical_bounds.height > 65.0,
              "WinUI 3 scaled+rotated view expands captured logical bounding box");
      }
#endif
    }
    root->RemoveSubview(transformed);
  }

  // 9. Occlusion isolation: place an overlapping opaque green window directly on top.
  {
    auto occluder = std::make_shared<Window>();
    occluder->SetBounds(window->GetBounds());
    occluder->SetBackgroundColor(Color::FromRGBA(0, 255, 0, 255));
    auto occ_root = occluder->GetContentView();
    if (occ_root) {
      auto occ_fill = std::make_shared<View>();
      occ_fill->SetFrame({0, 0, 420, 340});
      occ_fill->SetBackgroundColor(Color::FromRGBA(0, 255, 0, 255));
      occ_root->AddSubview(occ_fill);
    }
    occluder->Show();
    occluder->Focus();
    PumpFor(120);

    auto r = CaptureSync(red_child, {});
    check(r.status == ViewCaptureStatus::Succeeded && r.image != nullptr,
          "DirectSnapshot succeeds while occluded by another window");
    if (r.status == ViewCaptureStatus::Succeeded && r.image) {
      check(r.occlusion_behavior == ViewCaptureOcclusionBehavior::Excluded,
            "occluded capture reports Excluded");
      const PixelRgba p = SampleImagePixel(
          r.image, static_cast<int>(r.pixel_size.width / 2),
          static_cast<int>(r.pixel_size.height / 2));
      check(p.valid && p.r > 180 && p.g < 80,
            "occluded red view contains zero green bleed from overlapping window");
    }

    // 10. WindowCrop with mismatched window_source must fail explicitly.
    if (ScreenCapturer::IsViewCaptureSupportedForBackend(target_backend,
                                                         ViewCaptureMethod::WindowCrop)) {
      auto wrong_source = CaptureSource::FromWindow(occluder);
      if (wrong_source) {
        ViewCaptureOptions mismatch;
        mismatch.method = ViewCaptureMethod::WindowCrop;
        mismatch.window_source = wrong_source;
        auto r_mis = CaptureSync(red_child, mismatch);
        check(r_mis.status != ViewCaptureStatus::Succeeded && !r_mis.image,
              "WindowCrop rejects mismatched window_source without widening scope");
      }
    }
    occluder->Close();
    PumpFor(60);
  }

  // 11. Authorized WindowCrop vs macOS unauthorized PermissionDenied check.
  if (ScreenCapturer::IsViewCaptureSupportedForBackend(target_backend,
                                                       ViewCaptureMethod::WindowCrop)) {
#ifdef __APPLE__
    if (!ScreenCapturer::HasPermission()) {
      ViewCaptureOptions wc;
      wc.method = ViewCaptureMethod::WindowCrop;
      auto r_perm = CaptureSync(red_child, wc);
      check(r_perm.status == ViewCaptureStatus::PermissionDenied && !r_perm.image,
            "macOS unauthorized WindowCrop -> PermissionDenied without DirectSnapshot fallback");
    } else
#endif
    {
      ViewCaptureOptions wc;
      wc.method = ViewCaptureMethod::WindowCrop;
      wc.window_source = CaptureSource::FromWindow(window);
      auto r_wc = CaptureSync(red_child, wc);
      check(r_wc.status == ViewCaptureStatus::Succeeded && r_wc.image != nullptr,
            "authorized WindowCrop succeeds: " + r_wc.error_message);
      if (r_wc.status == ViewCaptureStatus::Succeeded && r_wc.image) {
        check(r_wc.method == ViewCaptureMethod::WindowCrop, "result.method == WindowCrop");
        check(r_wc.view_backend == target_backend,
              "WindowCrop result.view_backend matches target backend");
        check(r_wc.scale_factor > 0.0 && r_wc.color_space == ViewCaptureColorSpace::Srgb &&
                  r_wc.pixel_format != ViewCapturePixelFormat::Unknown,
              "WindowCrop metadata populated");
        // The translucent blue sibling starts at x=40 and covers the
        // center. Sample the unobscured quarter for an opaque red pixel.
        const PixelRgba p = SampleImagePixel(
            r_wc.image, static_cast<int>(r_wc.pixel_size.width / 4),
            static_cast<int>(r_wc.pixel_size.height / 2));
        check(p.valid && p.r > 180 && p.g < 80, "WindowCrop red view pixel verified");
      }
    }
  }

  // 12. Async cancellation via CancelViewCapture().
  {
    int calls = 0;
    ViewCaptureStatus got = ViewCaptureStatus::None;
    auto req = ScreenCapturer::CaptureView(red_child, {}, [&](const ViewCaptureResult& r) {
      ++calls;
      got = r.status;
    });
    check(req != 0 && ScreenCapturer::IsViewCapturePending(req),
          "CaptureView returns pending request ID");
    check(ScreenCapturer::CancelViewCapture(req), "CancelViewCapture succeeds on pending request");
    check(!ScreenCapturer::CancelViewCapture(req), "second CancelViewCapture returns false");
    WaitUntil([&] { return calls > 0; });
    PumpFor(30);
    check(calls == 1 && got == ViewCaptureStatus::Cancelled,
          "cancelled request delivers Cancelled exactly once");
  }

  // 13. Async window destruction -> WindowDestroyed.
  {
    int calls = 0;
    ViewCaptureStatus got = ViewCaptureStatus::None;
    auto req = ScreenCapturer::CaptureView(red_child, {}, [&](const ViewCaptureResult& r) {
      ++calls;
      got = r.status;
    });
    check(req != 0, "CaptureView accepted before window destruction");
#if defined(__linux__) && !defined(__ANDROID__)
    // A GTK event handler owns the default context. Without ownership Close
    // queues behind the pending capture and this tests a live window instead.
    GMainContext* context = g_main_context_default();
    const bool acquired = g_main_context_acquire(context);
    check(acquired, "GTK close runs on the owning main context");
#endif
    check(window->Close(), "window close accepted");
    window.reset();
#if defined(__linux__) && !defined(__ANDROID__)
    if (acquired) g_main_context_release(context);
#endif
    WaitUntil([&] { return calls > 0; });
    PumpFor(30);
    check(calls == 1 && got == ViewCaptureStatus::WindowDestroyed,
          "closing window while capture in flight -> WindowDestroyed");
  }

  std::cout << (failures == 0 ? "PASS" : "FAIL") << " [" << BackendName(target_backend)
            << "]: view_capture_test (failures=" << failures << ")\n";
  return failures;
}

}  // namespace

int main(int argc, char** argv) {
#if defined(__linux__) && !defined(__ANDROID__)
  if (!GtkTestInit(&argc, &argv)) {
    std::cout << "SKIP: no display available for GTK view capture test\n";
    return 77;
  }
#else
  (void)argc;
  (void)argv;
#endif
#ifdef _WIN32
  DWORD session = 0;
  ProcessIdToSessionId(GetCurrentProcessId(), &session);
  if (!session) {
    std::cout << "SKIP: interactive desktop session required for Windows view capture test\n";
    return 77;
  }
#endif

  Application::GetInstance();
  SetMainThread();

  if (!View::IsSupported()) {
    std::cout << "SKIP: View is unsupported on this platform\n";
    return 77;
  }

  int failures = 0;
  failures += RunBackendSuite(ViewBackend::Native);
#ifdef _WIN32
  if (View::IsBackendSupported(ViewBackend::WinUI3)) {
    failures += RunBackendSuite(ViewBackend::WinUI3);
  }
#endif
#ifdef NATIVEAPI_TEST_WINUI3
  nativeapi::ShutdownWinUI3();
#endif
  return failures == 0 ? 0 : 1;
}
