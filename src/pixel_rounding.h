#pragma once

// Deterministic logical <-> physical pixel rounding rules shared across
// desktop window geometry, view layout quantization, and cross-platform tests.
// Intentionally free of platform headers so it can be unit-tested everywhere.

#include <algorithm>
#include <cmath>

#include "foundation/geometry.h"

namespace nativeapi {
namespace pixel_rounding {

/**
 * @brief Integer physical-pixel rectangle using half-open [left, right) x [top, bottom) bounds.
 */
struct PixelRect {
  long left = 0;
  long top = 0;
  long right = 0;
  long bottom = 0;

  long Width() const { return right - left; }
  long Height() const { return bottom - top; }

  bool operator==(const PixelRect& other) const {
    return left == other.left && top == other.top && right == other.right && bottom == other.bottom;
  }
  bool operator!=(const PixelRect& other) const { return !(*this == other); }
};

/// Tolerance absorbing sub-nanopixel floating-point drift from equivalent layout math.
inline constexpr double kHalfPixelEpsilon = 1e-8;

/**
 * @brief Returns `scale` when finite and positive, otherwise `1.0`.
 */
inline double SafeScaleFactor(double scale) {
  return (std::isfinite(scale) && scale > 0.0) ? scale : 1.0;
}

/**
 * @brief Rounds a logical coordinate to an integer physical pixel boundary.
 *
 * Uses consistent half-up tie breaking (`floor(logical * scale + 0.5 + 1e-8)`)
 * across both positive and negative coordinates so integer-pixel translations
 * across zero never jump an extra pixel and adjacent shapes sharing a logical
 * edge always agree on the exact same physical boundary pixel.
 */
inline long SnapCoordinateToPixel(double logical, double scale) {
  if (!std::isfinite(logical)) {
    return 0;
  }
  const double s = SafeScaleFactor(scale);
  return static_cast<long>(std::floor(logical * s + 0.5 + kHalfPixelEpsilon));
}

/**
 * @brief Rounds a non-negative logical extent (width/height) to physical pixels.
 */
inline long SnapSizeToPixels(double logical, double scale) {
  if (!std::isfinite(logical) || logical <= 0.0) {
    return 0;
  }
  return (std::max)(0L, SnapCoordinateToPixel(logical, scale));
}

/**
 * @brief Quantizes a logical rectangle to physical pixels by snapping its edges.
 *
 * Snapping `left = snap(x)` and `right = snap(x + width)` (and symmetrically
 * `top`/`bottom`) guarantees that adjacent rectangles (`a.x + a.width == b.x`)
 * meet at the exact same physical pixel (`a_px.right == b_px.left`) with zero
 * 1-pixel gaps and zero 1-pixel overlaps at any fractional or integer scale
 * factor (100%, 125%, 150%, 175%, 200%, ...), including negative and
 * half-pixel coordinates.
 */
inline PixelRect SnapRectToPixels(Rectangle rect, double scale) {
  const double s = SafeScaleFactor(scale);
  const double x = std::isfinite(rect.x) ? rect.x : 0.0;
  const double y = std::isfinite(rect.y) ? rect.y : 0.0;
  const double w = (std::isfinite(rect.width) && rect.width > 0.0) ? rect.width : 0.0;
  const double h = (std::isfinite(rect.height) && rect.height > 0.0) ? rect.height : 0.0;

  const long left = SnapCoordinateToPixel(x, s);
  const long top = SnapCoordinateToPixel(y, s);
  const long right = w > 0.0 ? (std::max)(left, SnapCoordinateToPixel(x + w, s)) : left;
  const long bottom = h > 0.0 ? (std::max)(top, SnapCoordinateToPixel(y + h, s)) : top;
  return PixelRect{left, top, right, bottom};
}

/**
 * @brief Converts a physical pixel point back to logical coordinates at `scale`.
 */
inline Point PixelsToLogicalPoint(long x, long y, double scale) {
  const double s = SafeScaleFactor(scale);
  return Point{static_cast<double>(x) / s, static_cast<double>(y) / s};
}

/**
 * @brief Converts a physical pixel rectangle back to logical coordinates at `scale`.
 */
inline Rectangle PixelsToLogicalRect(PixelRect rect, double scale) {
  const double s = SafeScaleFactor(scale);
  return Rectangle{static_cast<double>(rect.left) / s, static_cast<double>(rect.top) / s,
                   static_cast<double>(rect.Width()) / s, static_cast<double>(rect.Height()) / s};
}

}  // namespace pixel_rounding
}  // namespace nativeapi
