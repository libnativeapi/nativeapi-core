// Focused policy regression for WindowDragSession policy helpers
// (nativeapi-core #247 / nativeapi #270, #251). Requires no desktop or display-server interaction.
#include <cmath>
#include <iostream>
#include <limits>

#include "nativeapi.h"

namespace {
int failures = 0;

void Check(bool ok, const char* label) {
  std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
  failures += !ok;
}

bool RectEquals(const nativeapi::Rectangle& a, const nativeapi::Rectangle& b) {
  constexpr double kEps = 1e-9;
  return std::fabs(a.x - b.x) <= kEps && std::fabs(a.y - b.y) <= kEps &&
         std::fabs(a.width - b.width) <= kEps && std::fabs(a.height - b.height) <= kEps;
}

bool IsEmptyRect(const nativeapi::Rectangle& r) {
  return RectEquals(r, nativeapi::Rectangle{0.0, 0.0, 0.0, 0.0});
}

bool HalfOpenOverlaps(const nativeapi::Rectangle& a, const nativeapi::Rectangle& b) {
  if (a.width <= 0.0 || a.height <= 0.0 || b.width <= 0.0 || b.height <= 0.0) {
    return false;
  }
  return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height &&
         b.y < a.y + a.height;
}
}  // namespace

int main() {
  const bool first = nativeapi::WindowDragSession::IsRecommendedForCapturedGesture();
  const bool second = nativeapi::WindowDragSession::IsRecommendedForCapturedGesture();
  Check(first == second, "IsRecommendedForCapturedGesture is deterministic across calls");

#if defined(_WIN32)
  Check(first, "Windows recommends WindowDragSession for already-captured gestures");
#elif defined(__APPLE__)
  Check(!first, "macOS/Apple does not recommend WindowDragSession for already-captured gestures");
#elif defined(__linux__)
  Check(!first, "Linux does not recommend WindowDragSession for already-captured gestures");
#else
  Check(!first, "Non-Windows platforms do not recommend WindowDragSession for already-captured gestures");
#endif

  using nativeapi::Point;
  using nativeapi::Rectangle;
  using nativeapi::ResizeEdge;
  using nativeapi::Size;
  using nativeapi::WindowDragSession;

  // Normal 100x80 client area with 8px border: all 8 handles exact and pairwise disjoint.
  {
    const Size size{100.0, 80.0};
    const double t = 8.0;
    const Rectangle tl = WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::TopLeft);
    const Rectangle tr = WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::TopRight);
    const Rectangle bl = WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::BottomLeft);
    const Rectangle br = WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::BottomRight);
    const Rectangle top = WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::Top);
    const Rectangle bottom = WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::Bottom);
    const Rectangle left = WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::Left);
    const Rectangle right = WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::Right);

    Check(RectEquals(tl, Rectangle{0.0, 0.0, 8.0, 8.0}), "TopLeft handle bounds (100x80, t=8)");
    Check(RectEquals(tr, Rectangle{92.0, 0.0, 8.0, 8.0}), "TopRight handle bounds (100x80, t=8)");
    Check(RectEquals(bl, Rectangle{0.0, 72.0, 8.0, 8.0}), "BottomLeft handle bounds (100x80, t=8)");
    Check(RectEquals(br, Rectangle{92.0, 72.0, 8.0, 8.0}),
          "BottomRight handle bounds (100x80, t=8)");
    Check(RectEquals(top, Rectangle{8.0, 0.0, 84.0, 8.0}), "Top handle bounds (100x80, t=8)");
    Check(RectEquals(bottom, Rectangle{8.0, 72.0, 84.0, 8.0}),
          "Bottom handle bounds (100x80, t=8)");
    Check(RectEquals(left, Rectangle{0.0, 8.0, 8.0, 64.0}), "Left handle bounds (100x80, t=8)");
    Check(RectEquals(right, Rectangle{92.0, 8.0, 8.0, 64.0}), "Right handle bounds (100x80, t=8)");

    const Rectangle all[8] = {tl, tr, bl, br, top, bottom, left, right};
    bool any_overlap = false;
    for (int i = 0; i < 8; ++i) {
      for (int j = i + 1; j < 8; ++j) {
        if (HalfOpenOverlaps(all[i], all[j])) {
          any_overlap = true;
        }
      }
    }
    Check(!any_overlap, "All 8 resize handles are pairwise disjoint under half-open bounds");
  }

  // Half-size clamp on narrow width: corners take priority, Top/Bottom collapse to empty.
  {
    const Size size{10.0, 80.0};
    const double t = 8.0;
    const Rectangle tl = WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::TopLeft);
    const Rectangle tr = WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::TopRight);
    const Rectangle top = WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::Top);
    const Rectangle bottom = WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::Bottom);
    const Rectangle left = WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::Left);
    const Rectangle right = WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::Right);

    Check(RectEquals(tl, Rectangle{0.0, 0.0, 5.0, 8.0}), "Narrow width clamps TopLeft to width/2");
    Check(RectEquals(tr, Rectangle{5.0, 0.0, 5.0, 8.0}), "Narrow width clamps TopRight to width/2");
    Check(!HalfOpenOverlaps(tl, tr), "Clamped TopLeft and TopRight do not overlap");
    Check(IsEmptyRect(top), "Narrow width collapses Top handle to empty");
    Check(IsEmptyRect(bottom), "Narrow width collapses Bottom handle to empty");
    Check(RectEquals(left, Rectangle{0.0, 8.0, 5.0, 64.0}), "Narrow width clamps Left to width/2");
    Check(RectEquals(right, Rectangle{5.0, 8.0, 5.0, 64.0}),
          "Narrow width clamps Right to width/2");
    Check(!HalfOpenOverlaps(left, right), "Clamped Left and Right do not overlap");
  }

  // Half-size clamp on both axes: all 4 side handles collapse to empty, 4 corners tile the rect.
  {
    const Size size{10.0, 6.0};
    const double t = 8.0;
    Check(RectEquals(WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::TopLeft),
                     Rectangle{0.0, 0.0, 5.0, 3.0}),
          "Tiny window clamps TopLeft to half-size");
    Check(RectEquals(WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::BottomRight),
                     Rectangle{5.0, 3.0, 5.0, 3.0}),
          "Tiny window clamps BottomRight to half-size");
    Check(IsEmptyRect(WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::Left)),
          "Tiny window collapses Left handle to empty");
    Check(IsEmptyRect(WindowDragSession::GetResizeHandleBounds(size, t, ResizeEdge::Right)),
          "Tiny window collapses Right handle to empty");
  }

  // Invalid inputs return empty rectangle.
  {
    const double kNan = std::numeric_limits<double>::quiet_NaN();
    const double kInf = std::numeric_limits<double>::infinity();
    Check(IsEmptyRect(WindowDragSession::GetResizeHandleBounds(Size{0.0, 80.0}, 8.0,
                                                               ResizeEdge::TopLeft)),
          "Zero width returns empty");
    Check(IsEmptyRect(WindowDragSession::GetResizeHandleBounds(Size{100.0, -1.0}, 8.0,
                                                               ResizeEdge::TopLeft)),
          "Negative height returns empty");
    Check(IsEmptyRect(WindowDragSession::GetResizeHandleBounds(Size{100.0, 80.0}, 0.0,
                                                               ResizeEdge::TopLeft)),
          "Zero thickness returns empty");
    Check(IsEmptyRect(WindowDragSession::GetResizeHandleBounds(Size{100.0, 80.0}, -4.0,
                                                               ResizeEdge::TopLeft)),
          "Negative thickness returns empty");
    Check(IsEmptyRect(WindowDragSession::GetResizeHandleBounds(Size{kNan, 80.0}, 8.0,
                                                               ResizeEdge::Top)),
          "NaN width returns empty");
    Check(IsEmptyRect(WindowDragSession::GetResizeHandleBounds(Size{100.0, kInf}, 8.0,
                                                               ResizeEdge::Top)),
          "Inf height returns empty");
    Check(IsEmptyRect(WindowDragSession::GetResizeHandleBounds(Size{100.0, 80.0}, kInf,
                                                               ResizeEdge::Top)),
          "Inf thickness returns empty");
  }

  // HasReachedDragThreshold: Euclidean distance >= 2.0 logical pixels, nonfinite false.
  {
    const double kNan = std::numeric_limits<double>::quiet_NaN();
    const double kInf = std::numeric_limits<double>::infinity();

    Check(!WindowDragSession::HasReachedDragThreshold(Point{0.0, 0.0}),
          "Zero displacement below drag threshold");
    Check(!WindowDragSession::HasReachedDragThreshold(Point{1.99, 0.0}),
          "Horizontal 1.99 below drag threshold");
    Check(!WindowDragSession::HasReachedDragThreshold(Point{0.0, -1.99}),
          "Vertical -1.99 below drag threshold");
    Check(!WindowDragSession::HasReachedDragThreshold(Point{1.4, 1.4}),
          "Diagonal (1.4, 1.4) below drag threshold");

    Check(WindowDragSession::HasReachedDragThreshold(Point{2.0, 0.0}),
          "Horizontal 2.0 reaches drag threshold");
    Check(WindowDragSession::HasReachedDragThreshold(Point{-2.0, 0.0}),
          "Horizontal -2.0 reaches drag threshold");
    Check(WindowDragSession::HasReachedDragThreshold(Point{0.0, 2.0}),
          "Vertical 2.0 reaches drag threshold");
    Check(WindowDragSession::HasReachedDragThreshold(Point{0.0, -2.0}),
          "Vertical -2.0 reaches drag threshold");
    Check(WindowDragSession::HasReachedDragThreshold(Point{1.2, 1.6}),
          "Diagonal (1.2, 1.6) reaches exact 2.0 drag threshold");
    Check(WindowDragSession::HasReachedDragThreshold(Point{1.5, 1.5}),
          "Diagonal (1.5, 1.5) exceeds drag threshold");

    Check(!WindowDragSession::HasReachedDragThreshold(Point{kNan, 0.0}),
          "NaN x returns false for drag threshold");
    Check(!WindowDragSession::HasReachedDragThreshold(Point{0.0, kNan}),
          "NaN y returns false for drag threshold");
    Check(!WindowDragSession::HasReachedDragThreshold(Point{kInf, 0.0}),
          "+Inf x returns false for drag threshold");
    Check(!WindowDragSession::HasReachedDragThreshold(Point{0.0, -kInf}),
          "-Inf y returns false for drag threshold");
  }

  std::cout << (failures ? "FAILED" : "ALL PASS") << std::endl;
  return failures ? 1 : 0;
}
