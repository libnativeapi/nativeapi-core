// Cross-platform pixel boundary rounding & multi-scale drift regression tests.
// Exercises src/pixel_rounding.h directly (no platform headers, runs everywhere
// including WASI) across Windows fractional scales (125%, 150%, 175%) and
// Linux/macOS integer scales (1x, 2x).

#include "../src/pixel_rounding.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

using nativeapi::Point;
using nativeapi::Rectangle;
using nativeapi::pixel_rounding::PixelRect;
using nativeapi::pixel_rounding::PixelsToLogicalPoint;
using nativeapi::pixel_rounding::PixelsToLogicalRect;
using nativeapi::pixel_rounding::SafeScaleFactor;
using nativeapi::pixel_rounding::SnapCoordinateToPixel;
using nativeapi::pixel_rounding::SnapRectToPixels;
using nativeapi::pixel_rounding::SnapSizeToPixels;

namespace {

int g_failures = 0;

void Check(bool ok, const std::string& what) {
  if (!ok) {
    std::printf("FAIL: %s\n", what.c_str());
    ++g_failures;
  }
}

void TestSafeScaleFactor() {
  Check(SafeScaleFactor(1.0) == 1.0, "SafeScaleFactor(1.0)");
  Check(SafeScaleFactor(1.25) == 1.25, "SafeScaleFactor(1.25)");
  Check(SafeScaleFactor(1.5) == 1.5, "SafeScaleFactor(1.5)");
  Check(SafeScaleFactor(1.75) == 1.75, "SafeScaleFactor(1.75)");
  Check(SafeScaleFactor(2.0) == 2.0, "SafeScaleFactor(2.0)");
  Check(SafeScaleFactor(0.0) == 1.0, "SafeScaleFactor(0.0) falls back to 1.0");
  Check(SafeScaleFactor(-1.5) == 1.0, "SafeScaleFactor(-1.5) falls back to 1.0");
  Check(SafeScaleFactor(std::numeric_limits<double>::quiet_NaN()) == 1.0,
        "SafeScaleFactor(NaN) falls back to 1.0");
  Check(SafeScaleFactor(std::numeric_limits<double>::infinity()) == 1.0,
        "SafeScaleFactor(Inf) falls back to 1.0");
}

void TestNegativeAndHalfPixelRounding() {
  // Consistent half-up rule: floor(v * scale + 0.5 + 1e-8).
  // Half-pixel values on both sides of zero tie-break toward +inf so integer
  // pixel translations across zero never jump an extra pixel.
  Check(SnapCoordinateToPixel(0.5, 1.0) == 1, "+0.5 @ 1x -> 1");
  Check(SnapCoordinateToPixel(-0.5, 1.0) == 0, "-0.5 @ 1x -> 0");
  Check(SnapCoordinateToPixel(-1.5, 1.0) == -1, "-1.5 @ 1x -> -1");
  Check(SnapCoordinateToPixel(1.5, 1.0) == 2, "+1.5 @ 1x -> 2");
  Check(SnapCoordinateToPixel(-0.5001, 1.0) == -1, "-0.5001 @ 1x -> -1");
  Check(SnapCoordinateToPixel(std::numeric_limits<double>::quiet_NaN(), 1.5) == 0,
        "NaN coordinate -> 0");

  // Translation invariance across zero at every target scale.
  const double scales[] = {1.0, 1.25, 1.5, 1.75, 2.0};
  const double samples[] = {-13.5, -5.25, -2.5, -1.0, -0.5, -0.25, 0.0, 0.25, 0.5, 1.0, 2.5, 7.75};
  for (double s : scales) {
    for (double v : samples) {
      const long base = SnapCoordinateToPixel(v, s);
      for (int px_shift = -7; px_shift <= 7; ++px_shift) {
        const double shifted = v + static_cast<double>(px_shift) / s;
        const long got = SnapCoordinateToPixel(shifted, s);
        if (got != base + px_shift) {
          Check(false, "translation invariance failed at scale=" + std::to_string(s) +
                           " v=" + std::to_string(v) + " shift=" + std::to_string(px_shift));
          return;
        }
      }
    }
  }

  Check(SnapSizeToPixels(-10.0, 1.5) == 0, "negative size clamps to 0");
  Check(SnapSizeToPixels(0.0, 1.5) == 0, "zero size is 0");
  Check(SnapSizeToPixels(10.0, 1.25) == 13, "10.0 @ 1.25x -> 13px");
  Check(SnapSizeToPixels(10.0, 1.5) == 15, "10.0 @ 1.5x -> 15px");
  Check(SnapSizeToPixels(10.0, 1.75) == 18, "10.0 @ 1.75x -> 18px");
  Check(SnapSizeToPixels(10.0, 2.0) == 20, "10.0 @ 2.0x -> 20px");
}

void TestAdjacentRectsZeroGapZeroOverlap() {
  // Windows fractional scales (125%, 150%, 175%) and Linux/macOS integer scales (1x, 2x).
  const double scales[] = {1.0, 1.25, 1.5, 1.75, 2.0};
  const double origins[] = {-25.5, -1.0, 0.0, 0.5, 1.0, 13.25};
  const std::vector<std::vector<double>> tile_sets = {
      {1.0, 1.0, 1.0, 1.0},
      {2.0, 2.0, 2.0},
      {50.5, 49.5, 33.25, 66.75},
      {100.0 / 3.0, 100.0 / 3.0, 100.0 / 3.0},
      {17.0, 19.0, 23.0, 29.0, 31.0},
  };

  for (double s : scales) {
    for (double origin : origins) {
      for (const auto& widths : tile_sets) {
        double cursor = origin;
        double total_logical = 0.0;
        std::vector<PixelRect> h_tiles;
        std::vector<PixelRect> v_tiles;
        for (double w : widths) {
          h_tiles.push_back(SnapRectToPixels(nativeapi::Rectangle{cursor, origin, w, 24.5}, s));
          v_tiles.push_back(SnapRectToPixels(nativeapi::Rectangle{origin, cursor, 40.5, w}, s));
          cursor += w;
          total_logical += w;
        }
        const PixelRect h_outer = SnapRectToPixels(nativeapi::Rectangle{origin, origin, total_logical, 24.5}, s);
        const PixelRect v_outer = SnapRectToPixels(nativeapi::Rectangle{origin, origin, 40.5, total_logical}, s);

        Check(h_tiles.front().left == h_outer.left && h_tiles.back().right == h_outer.right,
              "horizontal outer span matches at scale=" + std::to_string(s));
        Check(v_tiles.front().top == v_outer.top && v_tiles.back().bottom == v_outer.bottom,
              "vertical outer span matches at scale=" + std::to_string(s));

        for (size_t i = 0; i + 1 < h_tiles.size(); ++i) {
          Check(h_tiles[i].right == h_tiles[i + 1].left,
                "zero horizontal gap/overlap at scale=" + std::to_string(s) +
                    " tile=" + std::to_string(i));
          Check(v_tiles[i].bottom == v_tiles[i + 1].top,
                "zero vertical gap/overlap at scale=" + std::to_string(s) +
                    " tile=" + std::to_string(i));
        }
      }
    }
  }
}

void TestNestedRoundTripAndMultiScaleZeroDrift() {
  // Simulate a nested control hierarchy retaining unquantized logical frames
  // while the owning window transitions across 100% -> 125% -> 150% -> 175% -> 200% -> 100%.
  const nativeapi::Rectangle requested_parent{12.5, 18.25, 240.5, 120.5};
  const nativeapi::Rectangle requested_child_a{0.0, 0.0, 80.5, 40.5};
  const nativeapi::Rectangle requested_child_b{80.5, 0.0, 80.0, 40.5};
  const nativeapi::Rectangle requested_child_c{160.5, 0.0, 80.0, 40.5};

  const double transition_sequence[] = {1.0, 1.25, 1.5, 1.75, 2.0, 1.5, 1.25, 1.0};
  const PixelRect baseline_parent = SnapRectToPixels(requested_parent, 1.0);
  const PixelRect baseline_a = SnapRectToPixels(requested_child_a, 1.0);
  const PixelRect baseline_b = SnapRectToPixels(requested_child_b, 1.0);
  const PixelRect baseline_c = SnapRectToPixels(requested_child_c, 1.0);

  PixelRect last_parent{};
  PixelRect last_a{};
  PixelRect last_b{};
  PixelRect last_c{};

  for (double s : transition_sequence) {
    last_parent = SnapRectToPixels(requested_parent, s);
    last_a = SnapRectToPixels(requested_child_a, s);
    last_b = SnapRectToPixels(requested_child_b, s);
    last_c = SnapRectToPixels(requested_child_c, s);

    Check(last_a.right == last_b.left && last_b.right == last_c.left,
          "nested sibling adjacency preserved at scale=" + std::to_string(s));
    Check(last_c.right - last_a.left == SnapRectToPixels(nativeapi::Rectangle{0.0, 0.0, 240.5, 40.5}, s).Width(),
          "nested sibling span matches container width at scale=" + std::to_string(s));

    // Round-trip logical -> physical -> logical stays within <= 0.5 physical pixel per edge.
    const nativeapi::Rectangle roundtrip = PixelsToLogicalRect(last_parent, s);
    const double edge_tol = 0.5 / s + 1e-6;
    Check(std::fabs(roundtrip.x - requested_parent.x) <= edge_tol &&
              std::fabs(roundtrip.y - requested_parent.y) <= edge_tol &&
              std::fabs((roundtrip.x + roundtrip.width) -
                        (requested_parent.x + requested_parent.width)) <= edge_tol &&
              std::fabs((roundtrip.y + roundtrip.height) -
                        (requested_parent.y + requested_parent.height)) <= edge_tol,
          "rect round-trip within half physical pixel at scale=" + std::to_string(s));

    const Point pt_in{-17.25, 43.75};
    const long px = SnapCoordinateToPixel(pt_in.x, s);
    const long py = SnapCoordinateToPixel(pt_in.y, s);
    const Point pt_back = PixelsToLogicalPoint(px, py, s);
    Check(std::fabs(pt_back.x - pt_in.x) <= edge_tol &&
              std::fabs(pt_back.y - pt_in.y) <= edge_tol,
          "point round-trip within half physical pixel at scale=" + std::to_string(s));
  }

  // Returning to 1.0x after 7 scale hops must match baseline bit-for-bit (zero drift).
  Check(last_parent == baseline_parent, "parent zero drift after multi-scale transitions");
  Check(last_a == baseline_a && last_b == baseline_b && last_c == baseline_c,
        "children zero drift after multi-scale transitions");
}

}  // namespace

int main() {
  TestSafeScaleFactor();
  TestNegativeAndHalfPixelRounding();
  TestAdjacentRectsZeroGapZeroOverlap();
  TestNestedRoundTripAndMultiScaleZeroDrift();
  std::printf("pixel_rounding_test: %s\n", g_failures ? "FAILED" : "OK");
  return g_failures ? 1 : 0;
}
