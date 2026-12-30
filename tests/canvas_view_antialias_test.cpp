#include "../src/application.h"
#include "../src/canvas_view.h"
#include "../src/view.h"
#include "../src/window.h"

#ifdef __APPLE__
#include <TargetConditionals.h>
#if !TARGET_OS_IPHONE
#import <Cocoa/Cocoa.h>
#endif
#endif

#if defined(__linux__) && !defined(__ANDROID__)
#include <cairo.h>
#include "gtk_test_compat.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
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
using nativeapi::ViewBackend;
using nativeapi::Window;

#if defined(__linux__) && !defined(__ANDROID__)
namespace nativeapi::detail {
bool RenderLinuxCanvasViewToCairoForTest(CanvasView& canvas, cairo_t* cr, int width, int height);
}
#elif defined(_WIN32)
namespace nativeapi::detail {
bool RenderWin32CanvasViewToBgraForTest(CanvasView& canvas,
                                        int width_px,
                                        int height_px,
                                        double scale,
                                        Color bg,
                                        std::vector<uint8_t>& out_bgra);
#ifdef NATIVEAPI_TEST_WINUI3
bool InspectWinUI3CanvasViewForTest(CanvasView& canvas,
                                    double scale_override,
                                    Color bg,
                                    int& out_px_w,
                                    int& out_px_h,
                                    bool& out_uses_xaml_path_fill,
                                    bool& out_uses_xaml_path_stroke,
                                    bool& out_has_bitmap,
                                    std::vector<uint8_t>& out_bgra);
#endif
}  // namespace nativeapi::detail
#endif

namespace {

constexpr int kLogicalW = 80;
constexpr int kLogicalH = 80;
constexpr Color kOpaqueWhite{255, 255, 255, 255};
constexpr Color kOpaqueBlack{0, 0, 0, 255};

struct RgbImage {
  int width = 0;
  int height = 0;
  // Tightly packed RGB (3 bytes per pixel, row-major top-to-bottom).
  std::vector<uint8_t> rgb;

  uint8_t GrayAt(int x, int y) const {
    const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(width) +
                        static_cast<size_t>(x)) *
                       3u;
    const uint32_t r = rgb[idx + 0];
    const uint32_t g = rgb[idx + 1];
    const uint32_t b = rgb[idx + 2];
    return static_cast<uint8_t>((r + g + b + 1u) / 3u);
  }
};

struct PixelStats {
  int black_count = 0;
  int white_count = 0;
  int intermediate_count = 0;
  int mid_row_intermediate = 0;
  int mid_col_intermediate = 0;
  int min_intermediate = 255;
  int max_intermediate = 0;
};

PixelStats AnalyzeImage(const RgbImage& img) {
  PixelStats stats;
  const int mid_y = img.height / 2;
  const int mid_x = img.width / 2;
  for (int y = 0; y < img.height; ++y) {
    for (int x = 0; x < img.width; ++x) {
      const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(img.width) +
                          static_cast<size_t>(x)) *
                         3u;
      const uint8_t r = img.rgb[idx + 0];
      const uint8_t g = img.rgb[idx + 1];
      const uint8_t b = img.rgb[idx + 2];
      if (r == 0 && g == 0 && b == 0) {
        ++stats.black_count;
      } else if (r == 255 && g == 255 && b == 255) {
        ++stats.white_count;
      } else {
        ++stats.intermediate_count;
        const int gray = static_cast<int>((static_cast<uint32_t>(r) + g + b + 1u) / 3u);
        stats.min_intermediate = std::min(stats.min_intermediate, gray);
        stats.max_intermediate = std::max(stats.max_intermediate, gray);
        if (y == mid_y) {
          ++stats.mid_row_intermediate;
        }
        if (x == mid_x) {
          ++stats.mid_col_intermediate;
        }
      }
    }
  }
  return stats;
}

void PrintEdgeSummary(const char* backend,
                      const char* label,
                      double scale,
                      bool aa,
                      const RgbImage& img,
                      const PixelStats& stats) {
  const int mid_y = img.height / 2;
  std::cout << "[" << backend << "] " << label << " scale=" << scale << "x aa=" << (aa ? "on" : "off")
            << " size=" << img.width << "x" << img.height << " black=" << stats.black_count
            << " white=" << stats.white_count << " inter=" << stats.intermediate_count
            << " midRowInter=" << stats.mid_row_intermediate
            << " midColInter=" << stats.mid_col_intermediate;
  if (stats.intermediate_count > 0) {
    std::cout << " interGray=[" << stats.min_intermediate << "," << stats.max_intermediate << "]";
  }
  // Sample a short horizontal band across the left edge around x = 10 * scale.
  const int edge_x = static_cast<int>(std::lround(10.0 * scale));
  const int x0 = std::max(0, edge_x - 2);
  const int x1 = std::min(img.width - 1, edge_x + 2);
  std::cout << " leftEdge(" << x0 << ".." << x1 << "@y=" << mid_y << ")=[";
  for (int x = x0; x <= x1; ++x) {
    if (x > x0) std::cout << ",";
    std::cout << static_cast<int>(img.GrayAt(x, mid_y));
  }
  std::cout << "]" << std::endl;
}

std::vector<PathCommand> MakeRectPath(double x0, double y0, double x1, double y1) {
  return {
      PathCommand{0, x0, y0, 0.0, 0.0, 0.0, 0.0},
      PathCommand{1, x1, y0, 0.0, 0.0, 0.0, 0.0},
      PathCommand{1, x1, y1, 0.0, 0.0, 0.0, 0.0},
      PathCommand{1, x0, y1, 0.0, 0.0, 0.0, 0.0},
      PathCommand{3, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0},
  };
}

std::vector<PathCommand> MakeCircleCubicPath(double cx, double cy, double r) {
  constexpr double kKappa = 0.5522847498307936;
  const double k = r * kKappa;
  return {
      PathCommand{0, cx + r, cy, 0.0, 0.0, 0.0, 0.0},
      PathCommand{2, cx + r, cy + k, cx + k, cy + r, cx, cy + r},
      PathCommand{2, cx - k, cy + r, cx - r, cy + k, cx - r, cy},
      PathCommand{2, cx - r, cy - k, cx - k, cy - r, cx, cy - r},
      PathCommand{2, cx + k, cy - r, cx + r, cy - k, cx + r, cy},
      PathCommand{3, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0},
  };
}

std::vector<PathCommand> MakeOpenCubicPath() {
  return {
      PathCommand{0, 12.0, 62.0, 0.0, 0.0, 0.0, 0.0},
      PathCommand{2, 26.0, 12.0, 54.0, 68.0, 68.0, 18.0},
  };
}

#if defined(__APPLE__) && !TARGET_OS_IPHONE
bool RenderCanvasToRgb(CanvasView& canvas, double scale, RgbImage& out) {
  @autoreleasepool {
    const int px_w = static_cast<int>(std::lround(kLogicalW * scale));
    const int px_h = static_cast<int>(std::lround(kLogicalH * scale));
    std::vector<uint8_t> rgba(static_cast<size_t>(px_w) * static_cast<size_t>(px_h) * 4u, 255u);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    if (!space) return false;
    CGContextRef ctx = CGBitmapContextCreate(
        rgba.data(), static_cast<size_t>(px_w), static_cast<size_t>(px_h), 8,
        static_cast<size_t>(px_w) * 4u, space,
        static_cast<uint32_t>(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(space);
    if (!ctx) return false;

    CGContextSetRGBFillColor(ctx, 1.0, 1.0, 1.0, 1.0);
    CGContextFillRect(ctx, CGRectMake(0.0, 0.0, static_cast<CGFloat>(px_w),
                                      static_cast<CGFloat>(px_h)));
    CGContextTranslateCTM(ctx, 0.0, static_cast<CGFloat>(px_h));
    CGContextScaleCTM(ctx, static_cast<CGFloat>(scale), -static_cast<CGFloat>(scale));

    NSGraphicsContext* prev = [NSGraphicsContext currentContext];
    NSGraphicsContext* gc = [NSGraphicsContext graphicsContextWithCGContext:ctx flipped:YES];
    [NSGraphicsContext setCurrentContext:gc];
    NSView* ns_view = (__bridge NSView*)canvas.GetNativeObject();
    if (!ns_view) {
      [NSGraphicsContext setCurrentContext:prev];
      CGContextRelease(ctx);
      return false;
    }
    [ns_view drawRect:ns_view.bounds];
    [NSGraphicsContext setCurrentContext:prev];
    CGContextRelease(ctx);

    out.width = px_w;
    out.height = px_h;
    out.rgb.resize(static_cast<size_t>(px_w) * static_cast<size_t>(px_h) * 3u);
    for (int i = 0; i < px_w * px_h; ++i) {
      out.rgb[static_cast<size_t>(i) * 3u + 0] = rgba[static_cast<size_t>(i) * 4u + 0];
      out.rgb[static_cast<size_t>(i) * 3u + 1] = rgba[static_cast<size_t>(i) * 4u + 1];
      out.rgb[static_cast<size_t>(i) * 3u + 2] = rgba[static_cast<size_t>(i) * 4u + 2];
    }
    return true;
  }
}
#elif defined(__linux__) && !defined(__ANDROID__)
bool RenderCanvasToRgb(CanvasView& canvas, double scale, RgbImage& out) {
  const int px_w = static_cast<int>(std::lround(kLogicalW * scale));
  const int px_h = static_cast<int>(std::lround(kLogicalH * scale));
  cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px_w, px_h);
  if (!surface || cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
    if (surface) cairo_surface_destroy(surface);
    return false;
  }
  cairo_t* cr = cairo_create(surface);
  cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
  cairo_paint(cr);
  cairo_scale(cr, scale, scale);
  const bool ok =
      nativeapi::detail::RenderLinuxCanvasViewToCairoForTest(canvas, cr, kLogicalW, kLogicalH);
  cairo_destroy(cr);
  if (!ok) {
    cairo_surface_destroy(surface);
    return false;
  }
  cairo_surface_flush(surface);
  const uint8_t* data = cairo_image_surface_get_data(surface);
  const int stride = cairo_image_surface_get_stride(surface);
  out.width = px_w;
  out.height = px_h;
  out.rgb.resize(static_cast<size_t>(px_w) * static_cast<size_t>(px_h) * 3u);
  for (int y = 0; y < px_h; ++y) {
    const auto* row = reinterpret_cast<const uint32_t*>(data + y * stride);
    for (int x = 0; x < px_w; ++x) {
      const uint32_t p = row[x];
      const size_t dst =
          (static_cast<size_t>(y) * static_cast<size_t>(px_w) + static_cast<size_t>(x)) * 3u;
      out.rgb[dst + 0] = static_cast<uint8_t>((p >> 16) & 0xFFu);
      out.rgb[dst + 1] = static_cast<uint8_t>((p >> 8) & 0xFFu);
      out.rgb[dst + 2] = static_cast<uint8_t>(p & 0xFFu);
    }
  }
  cairo_surface_destroy(surface);
  return true;
}
#elif defined(_WIN32)
void BgraToRgb(const std::vector<uint8_t>& bgra, int px_w, int px_h, RgbImage& out) {
  out.width = px_w;
  out.height = px_h;
  out.rgb.resize(static_cast<size_t>(px_w) * static_cast<size_t>(px_h) * 3u);
  for (int i = 0; i < px_w * px_h; ++i) {
    out.rgb[static_cast<size_t>(i) * 3u + 0] = bgra[static_cast<size_t>(i) * 4u + 2];
    out.rgb[static_cast<size_t>(i) * 3u + 1] = bgra[static_cast<size_t>(i) * 4u + 1];
    out.rgb[static_cast<size_t>(i) * 3u + 2] = bgra[static_cast<size_t>(i) * 4u + 0];
  }
}

bool RenderCanvasToRgb(CanvasView& canvas, double scale, RgbImage& out) {
  const int px_w = static_cast<int>(std::lround(kLogicalW * scale));
  const int px_h = static_cast<int>(std::lround(kLogicalH * scale));
  std::vector<uint8_t> bgra;
  if (!nativeapi::detail::RenderWin32CanvasViewToBgraForTest(canvas, px_w, px_h, scale,
                                                             kOpaqueWhite, bgra)) {
    return false;
  }
  BgraToRgb(bgra, px_w, px_h, out);
  return true;
}
#endif

#if (defined(__APPLE__) && !TARGET_OS_IPHONE) || \
    (defined(__linux__) && !defined(__ANDROID__)) || defined(_WIN32)

void RunPixelMatrixSuite(const char* backend_name,
                         const std::shared_ptr<CanvasView>& canvas,
                         int& failures) {
  auto check = [&](bool ok, const std::string& what) {
    if (!ok) {
      std::cerr << "FAIL [" << backend_name << "]: " << what << std::endl;
      ++failures;
    }
  };

  check(CanvasView::IsAntialiasingControlSupported(), "IsAntialiasingControlSupported()");
  check(canvas->IsAntialiased(), "default IsAntialiased() is true");

  const double scales[] = {1.0, 1.5, 2.0};
  for (double scale : scales) {
    const std::string tag = "scale=" + std::to_string(scale);
    const double half_px = 0.5 / scale;
    const int expected_rect_px =
        static_cast<int>(std::lround(40.0 * scale)) * static_cast<int>(std::lround(40.0 * scale));

    // 1. Pixel-aligned filled rectangle (same coordinates for AA on & off).
    canvas->ClearStroke();
    canvas->SetFillColor(kOpaqueBlack);
    canvas->SetPath(MakeRectPath(10.0, 10.0, 50.0, 50.0), false);
    check(canvas->SetAntialiased(true) && canvas->IsAntialiased(),
          "aligned fill SetAntialiased(true) " + tag);
    RgbImage aligned_on;
    check(RenderCanvasToRgb(*canvas, scale, aligned_on), "render aligned fill AA on " + tag);
    const PixelStats aligned_on_stats = AnalyzeImage(aligned_on);
    PrintEdgeSummary(backend_name, "fill-aligned", scale, true, aligned_on, aligned_on_stats);
    check(aligned_on_stats.intermediate_count == 0 &&
              aligned_on_stats.black_count == expected_rect_px,
          "aligned fill AA on has sharp edges and exact area " + tag);

    check(canvas->SetAntialiased(false) && !canvas->IsAntialiased(),
          "aligned fill SetAntialiased(false) " + tag);
    RgbImage aligned_off;
    check(RenderCanvasToRgb(*canvas, scale, aligned_off), "render aligned fill AA off " + tag);
    const PixelStats aligned_off_stats = AnalyzeImage(aligned_off);
    PrintEdgeSummary(backend_name, "fill-aligned", scale, false, aligned_off, aligned_off_stats);
    check(aligned_off_stats.intermediate_count == 0 &&
              aligned_off_stats.black_count == expected_rect_px,
          "aligned fill AA off has zero edge blend and exact area " + tag);

    // 2. Half-physical-pixel shifted filled rectangle (SetPath called ONCE).
    canvas->SetPath(MakeRectPath(10.0 + half_px, 10.0 + half_px, 50.0 + half_px, 50.0 + half_px),
                    false);
    check(canvas->SetAntialiased(true) && canvas->IsAntialiased(),
          "shifted fill SetAntialiased(true) " + tag);
    RgbImage shifted_on_1;
    check(RenderCanvasToRgb(*canvas, scale, shifted_on_1), "render shifted fill AA on #1 " + tag);
    const PixelStats shifted_on_1_stats = AnalyzeImage(shifted_on_1);
    PrintEdgeSummary(backend_name, "fill-shifted+0.5px", scale, true, shifted_on_1,
                     shifted_on_1_stats);
    check(shifted_on_1_stats.intermediate_count > 0 &&
              shifted_on_1_stats.mid_row_intermediate > 0 &&
              shifted_on_1_stats.mid_col_intermediate > 0,
          "shifted fill AA on produces partial coverage on straight edges " + tag);

    // Toggle AA off WITHOUT modifying path coordinates.
    check(canvas->SetAntialiased(false) && !canvas->IsAntialiased(),
          "shifted fill SetAntialiased(false) " + tag);
    RgbImage shifted_off_1;
    check(RenderCanvasToRgb(*canvas, scale, shifted_off_1), "render shifted fill AA off #1 " + tag);
    const PixelStats shifted_off_1_stats = AnalyzeImage(shifted_off_1);
    PrintEdgeSummary(backend_name, "fill-shifted+0.5px", scale, false, shifted_off_1,
                     shifted_off_1_stats);
    check(shifted_off_1_stats.intermediate_count == 0 && shifted_off_1_stats.black_count > 0,
          "shifted fill AA off has zero blended edge pixels " + tag);

    // Toggle AA back on WITHOUT modifying path coordinates: partial coverage must return identically.
    check(canvas->SetAntialiased(true) && canvas->IsAntialiased(),
          "shifted fill SetAntialiased(true) #2 " + tag);
    RgbImage shifted_on_2;
    check(RenderCanvasToRgb(*canvas, scale, shifted_on_2), "render shifted fill AA on #2 " + tag);
    const PixelStats shifted_on_2_stats = AnalyzeImage(shifted_on_2);
    check(shifted_on_2_stats.intermediate_count == shifted_on_1_stats.intermediate_count &&
              shifted_on_2_stats.black_count == shifted_on_1_stats.black_count,
          "shifted fill repeated toggle preserves exact path coordinates and AA output " + tag);

    // 3. Stroked rectangle (2 physical pixels wide) — aligned and +0.5px shifted.
    canvas->ClearFill();
    canvas->SetStroke(kOpaqueBlack, 2.0 / scale);
    canvas->SetPath(MakeRectPath(10.0, 10.0, 50.0, 50.0), false);
    check(canvas->SetAntialiased(true), "aligned stroke AA on " + tag);
    RgbImage stroke_aligned_on;
    check(RenderCanvasToRgb(*canvas, scale, stroke_aligned_on),
          "render aligned stroke AA on " + tag);
    const PixelStats stroke_aligned_on_stats = AnalyzeImage(stroke_aligned_on);
    PrintEdgeSummary(backend_name, "stroke-aligned", scale, true, stroke_aligned_on,
                     stroke_aligned_on_stats);
    check(stroke_aligned_on_stats.mid_row_intermediate == 0 &&
              stroke_aligned_on_stats.mid_col_intermediate == 0 &&
              stroke_aligned_on_stats.black_count > 0,
          "aligned stroke AA on has sharp straight edges " + tag);

    check(canvas->SetAntialiased(false), "aligned stroke AA off " + tag);
    RgbImage stroke_aligned_off;
    check(RenderCanvasToRgb(*canvas, scale, stroke_aligned_off),
          "render aligned stroke AA off " + tag);
    const PixelStats stroke_aligned_off_stats = AnalyzeImage(stroke_aligned_off);
    PrintEdgeSummary(backend_name, "stroke-aligned", scale, false, stroke_aligned_off,
                     stroke_aligned_off_stats);
    check(stroke_aligned_off_stats.intermediate_count == 0 &&
              stroke_aligned_off_stats.black_count > 0,
          "aligned stroke AA off has zero blended pixels " + tag);

    canvas->SetPath(MakeRectPath(10.0 + half_px, 10.0 + half_px, 50.0 + half_px, 50.0 + half_px),
                    false);
    check(canvas->SetAntialiased(true), "shifted stroke AA on " + tag);
    RgbImage stroke_shifted_on;
    check(RenderCanvasToRgb(*canvas, scale, stroke_shifted_on),
          "render shifted stroke AA on " + tag);
    const PixelStats stroke_shifted_on_stats = AnalyzeImage(stroke_shifted_on);
    PrintEdgeSummary(backend_name, "stroke-shifted+0.5px", scale, true, stroke_shifted_on,
                     stroke_shifted_on_stats);
    check(stroke_shifted_on_stats.intermediate_count > 0 &&
              stroke_shifted_on_stats.mid_row_intermediate > 0 &&
              stroke_shifted_on_stats.mid_col_intermediate > 0,
          "shifted stroke AA on shows partial coverage on straight edges " + tag);

    check(canvas->SetAntialiased(false), "shifted stroke AA off " + tag);
    RgbImage stroke_shifted_off;
    check(RenderCanvasToRgb(*canvas, scale, stroke_shifted_off),
          "render shifted stroke AA off " + tag);
    const PixelStats stroke_shifted_off_stats = AnalyzeImage(stroke_shifted_off);
    PrintEdgeSummary(backend_name, "stroke-shifted+0.5px", scale, false, stroke_shifted_off,
                     stroke_shifted_off_stats);
    check(stroke_shifted_off_stats.intermediate_count == 0 &&
              stroke_shifted_off_stats.black_count > 0,
          "shifted stroke AA off has zero blended pixels " + tag);

    // 4. Cubic Bezier curves — filled circle & stroked open curve.
    canvas->ClearStroke();
    canvas->SetFillColor(kOpaqueBlack);
    canvas->SetPath(MakeCircleCubicPath(40.0, 40.0, 22.0), false);
    check(canvas->SetAntialiased(true), "curve fill AA on " + tag);
    RgbImage curve_fill_on;
    check(RenderCanvasToRgb(*canvas, scale, curve_fill_on), "render curve fill AA on " + tag);
    const PixelStats curve_fill_on_stats = AnalyzeImage(curve_fill_on);
    PrintEdgeSummary(backend_name, "curve-fill", scale, true, curve_fill_on, curve_fill_on_stats);
    check(curve_fill_on_stats.intermediate_count > 0,
          "curve fill AA on has anti-aliased edge pixels " + tag);

    check(canvas->SetAntialiased(false), "curve fill AA off " + tag);
    RgbImage curve_fill_off;
    check(RenderCanvasToRgb(*canvas, scale, curve_fill_off), "render curve fill AA off " + tag);
    const PixelStats curve_fill_off_stats = AnalyzeImage(curve_fill_off);
    PrintEdgeSummary(backend_name, "curve-fill", scale, false, curve_fill_off,
                     curve_fill_off_stats);
    check(curve_fill_off_stats.intermediate_count == 0 && curve_fill_off_stats.black_count > 0,
          "curve fill AA off has zero blended pixels " + tag);

    canvas->ClearFill();
    canvas->SetStroke(kOpaqueBlack, 2.0);
    canvas->SetPath(MakeOpenCubicPath(), false);
    check(canvas->SetAntialiased(true), "curve stroke AA on " + tag);
    RgbImage curve_stroke_on;
    check(RenderCanvasToRgb(*canvas, scale, curve_stroke_on), "render curve stroke AA on " + tag);
    const PixelStats curve_stroke_on_stats = AnalyzeImage(curve_stroke_on);
    PrintEdgeSummary(backend_name, "curve-stroke", scale, true, curve_stroke_on,
                     curve_stroke_on_stats);
    check(curve_stroke_on_stats.intermediate_count > 0,
          "curve stroke AA on has anti-aliased edge pixels " + tag);

    check(canvas->SetAntialiased(false), "curve stroke AA off " + tag);
    RgbImage curve_stroke_off;
    check(RenderCanvasToRgb(*canvas, scale, curve_stroke_off), "render curve stroke AA off " + tag);
    const PixelStats curve_stroke_off_stats = AnalyzeImage(curve_stroke_off);
    PrintEdgeSummary(backend_name, "curve-stroke", scale, false, curve_stroke_off,
                     curve_stroke_off_stats);
    check(curve_stroke_off_stats.intermediate_count == 0 && curve_stroke_off_stats.black_count > 0,
          "curve stroke AA off has zero blended pixels " + tag);
  }

  // 5. ClearDrawing preserves anti-aliasing preference and repeated toggle cycle stays clean.
  check(canvas->SetAntialiased(false) && !canvas->IsAntialiased(),
        "SetAntialiased(false) before ClearDrawing");
  canvas->ClearDrawing();
  check(!canvas->IsAntialiased(), "ClearDrawing preserves IsAntialiased() == false");
  canvas->SetFillColor(kOpaqueBlack);
  canvas->SetPath(MakeRectPath(10.5, 10.5, 50.5, 50.5), false);
  RgbImage after_clear_off;
  check(RenderCanvasToRgb(*canvas, 1.0, after_clear_off), "render after ClearDrawing");
  check(AnalyzeImage(after_clear_off).intermediate_count == 0,
        "after ClearDrawing, canvas still renders aliased without re-setting");

  // Batched update toggling.
  View::BeginUpdates();
  check(canvas->SetAntialiased(true), "batched SetAntialiased(true)");
  check(canvas->SetAntialiased(false), "batched SetAntialiased(false)");
  check(canvas->SetAntialiased(true), "batched SetAntialiased(true) final");
  View::EndUpdates();
  check(canvas->IsAntialiased(), "batched updates settle on final AA state");
  RgbImage after_batch_on;
  check(RenderCanvasToRgb(*canvas, 1.0, after_batch_on), "render after batched toggle");
  check(AnalyzeImage(after_batch_on).intermediate_count > 0,
        "after batched toggle to true, shifted edge renders anti-aliased");
}

#endif

#if defined(_WIN32) && defined(NATIVEAPI_TEST_WINUI3)
void RunWinUI3Suite(int& failures) {
  auto check = [&](bool ok, const std::string& what) {
    if (!ok) {
      std::cerr << "FAIL [WinUI3]: " << what << std::endl;
      ++failures;
    }
  };

  if (!View::IsBackendSupported(ViewBackend::WinUI3)) {
    std::cout << "[WinUI3] backend not supported in this build (skipped)" << std::endl;
    return;
  }
  const ViewBackend prev_backend = View::GetDefaultBackend();
  View::SetDefaultBackend(ViewBackend::WinUI3);

  auto window = std::make_shared<Window>();
  window->SetContentSize(nativeapi::Size{160.0, 160.0});
  auto root = window->GetContentView();
  auto canvas = std::make_shared<CanvasView>();
  if (canvas->GetBackend() != ViewBackend::WinUI3) {
    std::cout << "[WinUI3] Windows App Runtime unavailable on this host (skipped WinUI3 checks)"
              << std::endl;
    window->Close();
    View::SetDefaultBackend(prev_backend);
    return;
  }
  if (root) {
    root->AddSubview(canvas);
  }
  canvas->SetFrame(nativeapi::Rectangle{0.0, 0.0, static_cast<double>(kLogicalW),
                             static_cast<double>(kLogicalH)});

  check(CanvasView::IsAntialiasingControlSupported(), "IsAntialiasingControlSupported()");
  check(canvas->IsAntialiased(), "default IsAntialiased() is true");

  auto inspect = [&](double scale, bool& uses_path_fill, bool& uses_path_stroke, bool& has_bitmap,
                     RgbImage& img) -> bool {
    int px_w = 0;
    int px_h = 0;
    std::vector<uint8_t> bgra;
    if (!nativeapi::detail::InspectWinUI3CanvasViewForTest(
            *canvas, scale, kOpaqueWhite, px_w, px_h, uses_path_fill, uses_path_stroke, has_bitmap,
            bgra)) {
      return false;
    }
    if (has_bitmap && px_w > 0 && px_h > 0) {
      BgraToRgb(bgra, px_w, px_h, img);
    } else {
      img = RgbImage{};
    }
    return true;
  };

  const double scales[] = {1.0, 1.5, 2.0};
  for (double scale : scales) {
    const std::string tag = "scale=" + std::to_string(scale);
    const double half_px = 0.5 / scale;
    const int expected_w = static_cast<int>(std::lround(kLogicalW * scale));
    const int expected_h = static_cast<int>(std::lround(kLogicalH * scale));
    const int expected_rect_px =
        static_cast<int>(std::lround(40.0 * scale)) * static_cast<int>(std::lround(40.0 * scale));

    bool path_fill = false;
    bool path_stroke = false;
    bool has_bmp = false;
    RgbImage img;

    // 1. Pixel-aligned filled rect: AA on uses XAML Shapes::Path, AA off uses aliased bitmap.
    canvas->ClearStroke();
    canvas->SetFillColor(kOpaqueBlack);
    canvas->SetPath(MakeRectPath(10.0, 10.0, 50.0, 50.0), false);
    check(canvas->SetAntialiased(true), "aligned fill AA on " + tag);
    check(inspect(scale, path_fill, path_stroke, has_bmp, img), "inspect aligned fill AA on " + tag);
    check(path_fill && !path_stroke && !has_bmp,
          "WinUI3 aligned fill AA on routes to XAML Shapes::Path " + tag);

    check(canvas->SetAntialiased(false), "aligned fill AA off " + tag);
    check(inspect(scale, path_fill, path_stroke, has_bmp, img),
          "inspect aligned fill AA off " + tag);
    check(!path_fill && !path_stroke && has_bmp && img.width == expected_w &&
              img.height == expected_h,
          "WinUI3 aligned fill AA off routes to scale-matched aliased WriteableBitmap " + tag);
    const PixelStats aligned_off_stats = AnalyzeImage(img);
    PrintEdgeSummary("WinUI3", "fill-aligned", scale, false, img, aligned_off_stats);
    check(aligned_off_stats.intermediate_count == 0 &&
              aligned_off_stats.black_count == expected_rect_px,
          "WinUI3 aligned fill AA off has zero edge blend and exact area " + tag);

    // 2. Shifted +0.5px filled rect: toggle off -> on -> off without re-calling SetPath.
    canvas->SetPath(MakeRectPath(10.0 + half_px, 10.0 + half_px, 50.0 + half_px, 50.0 + half_px),
                    false);
    check(canvas->SetAntialiased(false), "shifted fill AA off " + tag);
    check(inspect(scale, path_fill, path_stroke, has_bmp, img),
          "inspect shifted fill AA off " + tag);
    const PixelStats shifted_off_stats = AnalyzeImage(img);
    PrintEdgeSummary("WinUI3", "fill-shifted+0.5px", scale, false, img, shifted_off_stats);
    check(has_bmp && shifted_off_stats.intermediate_count == 0 && shifted_off_stats.black_count > 0,
          "WinUI3 shifted fill AA off has zero blended edge pixels " + tag);

    check(canvas->SetAntialiased(true), "shifted fill AA back on " + tag);
    check(inspect(scale, path_fill, path_stroke, has_bmp, img),
          "inspect shifted fill AA back on " + tag);
    check(path_fill && !path_stroke && !has_bmp,
          "WinUI3 toggling AA back on cleanly restores XAML Shapes::Path " + tag);

    // 3. Radial gradient on shifted rect directly exercises WinUI3 AA-on vs AA-off pixel coverage.
    const std::vector<GradientStop> black_stops = {
        GradientStop{kOpaqueBlack, 0.0},
        GradientStop{kOpaqueBlack, 1.0},
    };
    canvas->SetRadialGradient(Point{30.0, 30.0}, 0.0, 40.0, black_stops);
    check(canvas->SetAntialiased(true), "radial shifted AA on " + tag);
    check(inspect(scale, path_fill, path_stroke, has_bmp, img),
          "inspect radial shifted AA on " + tag);
    const PixelStats grad_on_stats = AnalyzeImage(img);
    PrintEdgeSummary("WinUI3", "radial-shifted+0.5px", scale, true, img, grad_on_stats);
    check(has_bmp && grad_on_stats.intermediate_count > 0 && grad_on_stats.mid_row_intermediate > 0,
          "WinUI3 radial shifted AA on produces partial coverage " + tag);

    check(canvas->SetAntialiased(false), "radial shifted AA off " + tag);
    check(inspect(scale, path_fill, path_stroke, has_bmp, img),
          "inspect radial shifted AA off " + tag);
    const PixelStats grad_off_stats = AnalyzeImage(img);
    PrintEdgeSummary("WinUI3", "radial-shifted+0.5px", scale, false, img, grad_off_stats);
    check(has_bmp && grad_off_stats.intermediate_count == 0 && grad_off_stats.black_count > 0,
          "WinUI3 radial shifted AA off has zero blended edge pixels " + tag);

    // 4. Shifted stroke (+0.5px) & cubic Bezier curves.
    canvas->ClearFill();
    canvas->SetStroke(kOpaqueBlack, 2.0 / scale);
    canvas->SetPath(MakeRectPath(10.0 + half_px, 10.0 + half_px, 50.0 + half_px, 50.0 + half_px),
                    false);
    check(canvas->SetAntialiased(true), "shifted stroke AA on " + tag);
    check(inspect(scale, path_fill, path_stroke, has_bmp, img),
          "inspect shifted stroke AA on " + tag);
    check(!path_fill && path_stroke && !has_bmp,
          "WinUI3 stroke AA on routes to XAML Shapes::Path " + tag);

    check(canvas->SetAntialiased(false), "shifted stroke AA off " + tag);
    check(inspect(scale, path_fill, path_stroke, has_bmp, img),
          "inspect shifted stroke AA off " + tag);
    const PixelStats stroke_off_stats = AnalyzeImage(img);
    PrintEdgeSummary("WinUI3", "stroke-shifted+0.5px", scale, false, img, stroke_off_stats);
    check(!path_fill && !path_stroke && has_bmp && stroke_off_stats.intermediate_count == 0 &&
              stroke_off_stats.black_count > 0,
          "WinUI3 shifted stroke AA off has zero blended edge pixels " + tag);

    canvas->ClearStroke();
    canvas->SetFillColor(kOpaqueBlack);
    canvas->SetPath(MakeCircleCubicPath(40.0, 40.0, 22.0), false);
    check(canvas->SetAntialiased(false), "curve fill AA off " + tag);
    check(inspect(scale, path_fill, path_stroke, has_bmp, img),
          "inspect curve fill AA off " + tag);
    const PixelStats curve_fill_off = AnalyzeImage(img);
    PrintEdgeSummary("WinUI3", "curve-fill", scale, false, img, curve_fill_off);
    check(has_bmp && curve_fill_off.intermediate_count == 0 && curve_fill_off.black_count > 0,
          "WinUI3 curve fill AA off has zero blended edge pixels " + tag);

    canvas->ClearFill();
    canvas->SetStroke(kOpaqueBlack, 2.0);
    canvas->SetPath(MakeOpenCubicPath(), false);
    check(canvas->SetAntialiased(false), "curve stroke AA off " + tag);
    check(inspect(scale, path_fill, path_stroke, has_bmp, img),
          "inspect curve stroke AA off " + tag);
    const PixelStats curve_stroke_off = AnalyzeImage(img);
    PrintEdgeSummary("WinUI3", "curve-stroke", scale, false, img, curve_stroke_off);
    check(has_bmp && curve_stroke_off.intermediate_count == 0 && curve_stroke_off.black_count > 0,
          "WinUI3 curve stroke AA off has zero blended edge pixels " + tag);
  }

  // ClearDrawing preserves anti-aliasing state and releases bitmap.
  check(canvas->SetAntialiased(false), "WinUI3 AA off before ClearDrawing");
  canvas->ClearDrawing();
  check(!canvas->IsAntialiased(), "WinUI3 ClearDrawing preserves IsAntialiased() == false");
  {
    bool path_fill = false;
    bool path_stroke = false;
    bool has_bmp = false;
    RgbImage img;
    check(inspect(1.0, path_fill, path_stroke, has_bmp, img), "WinUI3 inspect after ClearDrawing");
    check(!path_fill && !path_stroke && !has_bmp,
          "WinUI3 ClearDrawing releases both XAML path brushes and aliased bitmap");
  }

  if (root) {
    root->RemoveSubview(canvas);
  }
  window->Close();
  View::SetDefaultBackend(prev_backend);
}
#endif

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
    return 77;
  }
#else
  (void)argc;
  (void)argv;
#endif

  Application::GetInstance();

  if (!View::IsSupported() || !CanvasView::IsAntialiasingControlSupported()) {
    auto canvas = std::make_shared<CanvasView>();
    check(!CanvasView::IsAntialiasingControlSupported(),
          "unsupported platform reports IsAntialiasingControlSupported() == false");
    check(canvas->IsAntialiased(), "unsupported platform defaults IsAntialiased() to true");
    check(!canvas->SetAntialiased(false) && canvas->IsAntialiased(),
          "unsupported platform refuses SetAntialiased(false) and keeps IsAntialiased() == true");
    check(!canvas->SetAntialiased(true) && canvas->IsAntialiased(),
          "unsupported platform returns false for SetAntialiased(true) and keeps true");
    return failures == 0 ? 0 : 1;
  }

#if defined(_WIN32)
  // Always test Classic Win32 (GDI+) backend independently.
  {
    const ViewBackend prev_backend = View::GetDefaultBackend();
    View::SetDefaultBackend(ViewBackend::Native);
    auto window = std::make_shared<Window>();
    window->SetContentSize(nativeapi::Size{160.0, 160.0});
    auto root = window->GetContentView();
    auto canvas = std::make_shared<CanvasView>();
    check(canvas->GetBackend() == ViewBackend::Native, "Classic Win32 canvas uses Native backend");
    if (root) {
      root->AddSubview(canvas);
    }
    canvas->SetFrame(nativeapi::Rectangle{0.0, 0.0, static_cast<double>(kLogicalW),
                               static_cast<double>(kLogicalH)});
    RunPixelMatrixSuite("Win32-GDI+", canvas, failures);
    if (root) {
      root->RemoveSubview(canvas);
    }
    window->Close();
    View::SetDefaultBackend(prev_backend);
  }
#ifdef NATIVEAPI_TEST_WINUI3
  // Test WinUI 3 backend independently when compiled with NATIVEAPI_ENABLE_WINUI3.
  RunWinUI3Suite(failures);
#endif
#elif (defined(__APPLE__) && !TARGET_OS_IPHONE) || \
    (defined(__linux__) && !defined(__ANDROID__))
  {
    auto window = std::make_shared<Window>();
    window->SetContentSize(nativeapi::Size{160.0, 160.0});
    auto root = window->GetContentView();
    auto canvas = std::make_shared<CanvasView>();
    if (root) {
      root->AddSubview(canvas);
    }
    canvas->SetFrame(nativeapi::Rectangle{0.0, 0.0, static_cast<double>(kLogicalW),
                               static_cast<double>(kLogicalH)});
#if defined(__APPLE__)
    RunPixelMatrixSuite("macOS-CoreGraphics", canvas, failures);
#else
    RunPixelMatrixSuite("Linux-Cairo", canvas, failures);
#endif
    if (root) {
      root->RemoveSubview(canvas);
    }
    window->Close();
  }
#endif

  if (failures == 0) {
    std::cout << "canvas_view_antialias_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
