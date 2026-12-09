#include "../src/positioning_strategy.h"

#include <cmath>
#include <iostream>
#include <string>

using nativeapi::Placement;
using nativeapi::PopupLayoutResult;
using nativeapi::PositioningStrategy;
using nativeapi::Rectangle;
using nativeapi::Size;

namespace {

constexpr double kEps = 1e-9;

bool Near(double a, double b) {
  return std::fabs(a - b) <= kEps;
}

bool RectNear(const Rectangle& a, const Rectangle& b) {
  return Near(a.x, b.x) && Near(a.y, b.y) && Near(a.width, b.width) && Near(a.height, b.height);
}

const char* PlacementName(Placement p) {
  switch (p) {
    case Placement::Top:
      return "Top";
    case Placement::TopStart:
      return "TopStart";
    case Placement::TopEnd:
      return "TopEnd";
    case Placement::Right:
      return "Right";
    case Placement::RightStart:
      return "RightStart";
    case Placement::RightEnd:
      return "RightEnd";
    case Placement::Bottom:
      return "Bottom";
    case Placement::BottomStart:
      return "BottomStart";
    case Placement::BottomEnd:
      return "BottomEnd";
    case Placement::Left:
      return "Left";
    case Placement::LeftStart:
      return "LeftStart";
    case Placement::LeftEnd:
      return "LeftEnd";
  }
  return "Unknown";
}

}  // namespace

int main() {
  int failures = 0;
  auto check = [&](bool ok, const std::string& what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  auto check_layout = [&](const PopupLayoutResult& actual,
                          const Rectangle& expected_bounds,
                          Placement expected_edge,
                          double expected_arrow,
                          bool expected_flipped,
                          const std::string& label) {
    if (!RectNear(actual.bounds, expected_bounds)) {
      std::cerr << "FAIL [" << label << "] bounds: got {" << actual.bounds.x << ", "
                << actual.bounds.y << ", " << actual.bounds.width << ", " << actual.bounds.height
                << "}, expected {" << expected_bounds.x << ", " << expected_bounds.y << ", "
                << expected_bounds.width << ", " << expected_bounds.height << "}" << std::endl;
      ++failures;
    }
    if (actual.resolved_edge != expected_edge) {
      std::cerr << "FAIL [" << label << "] resolved_edge: got "
                << PlacementName(actual.resolved_edge) << ", expected "
                << PlacementName(expected_edge) << std::endl;
      ++failures;
    }
    if (!Near(actual.arrow_offset, expected_arrow)) {
      std::cerr << "FAIL [" << label << "] arrow_offset: got " << actual.arrow_offset
                << ", expected " << expected_arrow << std::endl;
      ++failures;
    }
    if (actual.flipped != expected_flipped) {
      std::cerr << "FAIL [" << label << "] flipped: got " << (actual.flipped ? "true" : "false")
                << ", expected " << (expected_flipped ? "true" : "false") << std::endl;
      ++failures;
    }
  };

  // 1. All 12 Placement values with ample space (no flip, no clamp).
  {
    const Rectangle work_area{0.0, 0.0, 1440.0, 900.0};
    const Rectangle anchor{600.0, 400.0, 100.0, 40.0};  // center = (650, 420)
    const Size popup{200.0, 120.0};
    const double margin = 4.0;
    const double gap = 6.0;

    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(anchor, popup, Placement::Top, work_area, margin, gap),
                 Rectangle{550.0, 274.0, 200.0, 120.0}, Placement::Top, 100.0, false,
                 "all12: Top");
    check_layout(
        PositioningStrategy::ComputeAnchoredPopupLayout(anchor, popup, Placement::TopStart, work_area, margin, gap),
        Rectangle{600.0, 274.0, 200.0, 120.0}, Placement::TopStart, 50.0, false,
        "all12: TopStart");
    check_layout(
        PositioningStrategy::ComputeAnchoredPopupLayout(anchor, popup, Placement::TopEnd, work_area, margin, gap),
        Rectangle{500.0, 274.0, 200.0, 120.0}, Placement::TopEnd, 150.0, false, "all12: TopEnd");

    check_layout(
        PositioningStrategy::ComputeAnchoredPopupLayout(anchor, popup, Placement::Bottom, work_area, margin, gap),
        Rectangle{550.0, 446.0, 200.0, 120.0}, Placement::Bottom, 100.0, false, "all12: Bottom");
    check_layout(
        PositioningStrategy::ComputeAnchoredPopupLayout(anchor, popup, Placement::BottomStart, work_area, margin, gap),
        Rectangle{600.0, 446.0, 200.0, 120.0}, Placement::BottomStart, 50.0, false,
        "all12: BottomStart");
    check_layout(
        PositioningStrategy::ComputeAnchoredPopupLayout(anchor, popup, Placement::BottomEnd, work_area, margin, gap),
        Rectangle{500.0, 446.0, 200.0, 120.0}, Placement::BottomEnd, 150.0, false,
        "all12: BottomEnd");

    check_layout(
        PositioningStrategy::ComputeAnchoredPopupLayout(anchor, popup, Placement::Left, work_area, margin, gap),
        Rectangle{394.0, 360.0, 200.0, 120.0}, Placement::Left, 60.0, false, "all12: Left");
    check_layout(
        PositioningStrategy::ComputeAnchoredPopupLayout(anchor, popup, Placement::LeftStart, work_area, margin, gap),
        Rectangle{394.0, 400.0, 200.0, 120.0}, Placement::LeftStart, 20.0, false,
        "all12: LeftStart");
    check_layout(
        PositioningStrategy::ComputeAnchoredPopupLayout(anchor, popup, Placement::LeftEnd, work_area, margin, gap),
        Rectangle{394.0, 320.0, 200.0, 120.0}, Placement::LeftEnd, 100.0, false, "all12: LeftEnd");

    check_layout(
        PositioningStrategy::ComputeAnchoredPopupLayout(anchor, popup, Placement::Right, work_area, margin, gap),
        Rectangle{706.0, 360.0, 200.0, 120.0}, Placement::Right, 60.0, false, "all12: Right");
    check_layout(
        PositioningStrategy::ComputeAnchoredPopupLayout(anchor, popup, Placement::RightStart, work_area, margin, gap),
        Rectangle{706.0, 400.0, 200.0, 120.0}, Placement::RightStart, 20.0, false,
        "all12: RightStart");
    check_layout(
        PositioningStrategy::ComputeAnchoredPopupLayout(anchor, popup, Placement::RightEnd, work_area, margin, gap),
        Rectangle{706.0, 320.0, 200.0, 120.0}, Placement::RightEnd, 100.0, false,
        "all12: RightEnd");

    // Verify default arguments (margin = 4.0, gap = 6.0).
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(anchor, popup, Placement::Bottom, work_area),
                 Rectangle{550.0, 446.0, 200.0, 120.0}, Placement::Bottom, 100.0, false,
                 "defaults: margin=4 gap=6");
  }

  // 2. Primary-axis edge flipping on all 4 sides, preserving cross-axis alignment.
  {
    const Rectangle work_area{0.0, 0.0, 1000.0, 800.0};  // safe: [4, 996] x [4, 796]
    const Size popup{200.0, 150.0};

    // Top -> Bottom (preserving Start / Center / End).
    const Rectangle near_top{400.0, 60.0, 100.0, 40.0};  // space_top = 50 < 150, space_bottom = 690
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(near_top, popup, Placement::Top, work_area),
                 Rectangle{350.0, 106.0, 200.0, 150.0}, Placement::Bottom, 100.0, true,
                 "flip: Top -> Bottom");
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(near_top, popup, Placement::TopStart, work_area),
                 Rectangle{400.0, 106.0, 200.0, 150.0}, Placement::BottomStart, 50.0, true,
                 "flip: TopStart -> BottomStart");
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(near_top, popup, Placement::TopEnd, work_area),
                 Rectangle{300.0, 106.0, 200.0, 150.0}, Placement::BottomEnd, 150.0, true,
                 "flip: TopEnd -> BottomEnd");

    // Bottom -> Top (preserving Start / Center / End).
    const Rectangle near_bottom{400.0, 700.0, 100.0, 40.0};  // space_bottom = 50, space_top = 690
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(near_bottom, popup, Placement::Bottom, work_area),
                 Rectangle{350.0, 544.0, 200.0, 150.0}, Placement::Top, 100.0, true,
                 "flip: Bottom -> Top");
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(near_bottom, popup, Placement::BottomStart, work_area),
                 Rectangle{400.0, 544.0, 200.0, 150.0}, Placement::TopStart, 50.0, true,
                 "flip: BottomStart -> TopStart");
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(near_bottom, popup, Placement::BottomEnd, work_area),
                 Rectangle{300.0, 544.0, 200.0, 150.0}, Placement::TopEnd, 150.0, true,
                 "flip: BottomEnd -> TopEnd");

    // Left -> Right (preserving Start / Center / End).
    const Rectangle near_left{60.0, 300.0, 40.0, 60.0};  // space_left = 50, space_right = 890
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(near_left, popup, Placement::Left, work_area),
                 Rectangle{106.0, 255.0, 200.0, 150.0}, Placement::Right, 75.0, true,
                 "flip: Left -> Right");
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(near_left, popup, Placement::LeftStart, work_area),
                 Rectangle{106.0, 300.0, 200.0, 150.0}, Placement::RightStart, 30.0, true,
                 "flip: LeftStart -> RightStart");
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(near_left, popup, Placement::LeftEnd, work_area),
                 Rectangle{106.0, 210.0, 200.0, 150.0}, Placement::RightEnd, 120.0, true,
                 "flip: LeftEnd -> RightEnd");

    // Right -> Left (preserving Start / Center / End).
    const Rectangle near_right{900.0, 300.0, 40.0, 60.0};  // space_right = 50, space_left = 890
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(near_right, popup, Placement::Right, work_area),
                 Rectangle{694.0, 255.0, 200.0, 150.0}, Placement::Left, 75.0, true,
                 "flip: Right -> Left");
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(near_right, popup, Placement::RightStart, work_area),
                 Rectangle{694.0, 300.0, 200.0, 150.0}, Placement::LeftStart, 30.0, true,
                 "flip: RightStart -> LeftStart");
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(near_right, popup, Placement::RightEnd, work_area),
                 Rectangle{694.0, 210.0, 200.0, 150.0}, Placement::LeftEnd, 120.0, true,
                 "flip: RightEnd -> LeftEnd");

    // Exact boundary fit does not flip; 1pt overflow does flip.
    // safe_top = 4, gap = 6, popup.height = 150 => anchor.y == 160 fits exactly (160 - 6 - 150 = 4).
    const Rectangle exact_top{400.0, 160.0, 100.0, 40.0};
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(exact_top, popup, Placement::Top, work_area),
                 Rectangle{350.0, 4.0, 200.0, 150.0}, Placement::Top, 100.0, false,
                 "flip boundary: exact fit stays Top");

    const Rectangle overflow_top{400.0, 159.0, 100.0, 40.0};
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(overflow_top, popup, Placement::Top, work_area),
                 Rectangle{350.0, 205.0, 200.0, 150.0}, Placement::Bottom, 100.0, true,
                 "flip boundary: 1pt overflow flips to Bottom");
  }

  // 3. Tight-space best-fit choice when neither side fits completely.
  {
    const Rectangle work_area{0.0, 0.0, 400.0, 200.0};  // safe: [4, 396] x [4, 196]
    const Size tall_popup{120.0, 150.0};

    // Bottom preferred: space_bottom = 196 - 146 = 50, space_top = 114 - 4 = 110 -> flip to Top.
    const Rectangle low_anchor{150.0, 120.0, 40.0, 20.0};
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(low_anchor, tall_popup, Placement::Bottom, work_area),
                 Rectangle{110.0, 4.0, 120.0, 150.0}, Placement::Top, 60.0, true,
                 "tight vertical: opposite has more room -> flip to Top & clamp");

    // Bottom preferred: space_bottom = 196 - 96 = 100, space_top = 64 - 4 = 60 -> stay Bottom.
    const Rectangle high_anchor{150.0, 70.0, 40.0, 20.0};
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(high_anchor, tall_popup, Placement::Bottom, work_area),
                 Rectangle{110.0, 46.0, 120.0, 150.0}, Placement::Bottom, 60.0, false,
                 "tight vertical: preferred has more room -> stay Bottom & clamp");

    // Equal tight space on Top and Bottom (both 80pt) -> tie stays with preferred.
    const Rectangle mid_v_anchor{150.0, 90.0, 40.0, 20.0};
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(mid_v_anchor, tall_popup, Placement::Bottom, work_area),
                 Rectangle{110.0, 46.0, 120.0, 150.0}, Placement::Bottom, 60.0, false,
                 "tight vertical: tie keeps preferred Bottom");
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(mid_v_anchor, tall_popup, Placement::Top, work_area),
                 Rectangle{110.0, 4.0, 120.0, 150.0}, Placement::Top, 60.0, false,
                 "tight vertical: tie keeps preferred Top");

    // Horizontal tight space.
    const Size wide_popup{300.0, 80.0};
    // Right preferred: anchor [260, 280] -> space_right = 396 - 286 = 110, space_left = 250 -> flip.
    const Rectangle right_anchor{260.0, 60.0, 20.0, 40.0};
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(right_anchor, wide_popup, Placement::Right, work_area),
                 Rectangle{4.0, 40.0, 300.0, 80.0}, Placement::Left, 40.0, true,
                 "tight horizontal: Left has more room -> flip to Left & clamp");

    // Left preferred: anchor [260, 280] -> Left already has more room -> stay Left.
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(right_anchor, wide_popup, Placement::Left, work_area),
                 Rectangle{4.0, 40.0, 300.0, 80.0}, Placement::Left, 40.0, false,
                 "tight horizontal: preferred Left has more room -> stay Left & clamp");

    // Horizontal tie: anchor [190, 210] -> space_left = 180, space_right = 180 -> tie keeps Right.
    const Rectangle mid_h_anchor{190.0, 60.0, 20.0, 40.0};
    check_layout(PositioningStrategy::ComputeAnchoredPopupLayout(mid_h_anchor, wide_popup, Placement::Right, work_area),
                 Rectangle{96.0, 40.0, 300.0, 80.0}, Placement::Right, 40.0, false,
                 "tight horizontal: tie keeps preferred Right");
  }

  // 4. Negative secondary-monitor coordinates (monitor left of and above primary).
  {
    // safe: [-1916, -4] x [-1076, -4]
    const Rectangle neg_work_area{-1920.0, -1080.0, 1920.0, 1080.0};
    const Size popup{240.0, 140.0};

    // Near top-left corner of negative monitor: Top overflows -> flips to Bottom, x clamps to -1916.
    const Rectangle top_left_anchor{-1900.0, -1060.0, 60.0, 24.0};  // center = (-1870, -1048)
    const auto res_tl = PositioningStrategy::ComputeAnchoredPopupLayout(top_left_anchor, popup, Placement::Top,
                                                   neg_work_area);
    check_layout(res_tl, Rectangle{-1916.0, -1030.0, 240.0, 140.0}, Placement::Bottom, 46.0, true,
                 "negative monitor: top-left flip + clamp");
    check(Near(res_tl.bounds.x + res_tl.arrow_offset, -1870.0),
          "negative monitor: top-left arrow points to anchor center");

    // Near bottom-right corner of negative monitor (just left of primary x=0):
    // Right overflows -> flips to Left, y clamps to safe_bottom - 140 = -144.
    const Rectangle bottom_right_anchor{-70.0, -60.0, 50.0, 40.0};  // center = (-45, -40)
    const auto res_br = PositioningStrategy::ComputeAnchoredPopupLayout(bottom_right_anchor, popup, Placement::Right,
                                                   neg_work_area);
    check_layout(res_br, Rectangle{-316.0, -144.0, 240.0, 140.0}, Placement::Left, 104.0, true,
                 "negative monitor: bottom-right flip + clamp");
    check(Near(res_br.bounds.y + res_br.arrow_offset, -40.0),
          "negative monitor: bottom-right arrow points to anchor center");
  }

  // 5. Oversized popups (larger than work area on one or both axes).
  {
    const Rectangle work_area{100.0, 50.0, 300.0, 200.0};  // safe: [104, 396] x [54, 246] (292x192)
    const Rectangle anchor{220.0, 130.0, 40.0, 20.0};      // center = (240, 140)

    // Both axes oversized: anchor to safe origin (104, 54), preserve 500x400 size.
    const auto both_over =
        PositioningStrategy::ComputeAnchoredPopupLayout(anchor, Size{500.0, 400.0}, Placement::Bottom, work_area);
    check_layout(both_over, Rectangle{104.0, 54.0, 500.0, 400.0}, Placement::Bottom, 136.0, false,
                 "oversized: both axes anchored to safe origin");

    // Only width oversized: x anchored to safe_left (104), y placed normally below anchor.
    const auto width_over =
        PositioningStrategy::ComputeAnchoredPopupLayout(anchor, Size{500.0, 60.0}, Placement::Bottom, work_area);
    check_layout(width_over, Rectangle{104.0, 156.0, 500.0, 60.0}, Placement::Bottom, 136.0, false,
                 "oversized: width only");

    // Only height oversized: y anchored to safe_top (54), x placed normally to the right of anchor.
    const auto height_over =
        PositioningStrategy::ComputeAnchoredPopupLayout(anchor, Size{80.0, 400.0}, Placement::Right, work_area);
    check_layout(height_over, Rectangle{266.0, 54.0, 80.0, 400.0}, Placement::Right, 86.0, false,
                 "oversized: height only");

    // Oversized on negative monitor.
    const Rectangle neg_work{-500.0, -400.0, 300.0, 200.0};  // safe origin: (-496, -396)
    const Rectangle neg_anchor{-380.0, -320.0, 40.0, 20.0};  // center = (-360, -310)
    const auto neg_over =
        PositioningStrategy::ComputeAnchoredPopupLayout(neg_anchor, Size{600.0, 500.0}, Placement::Top, neg_work);
    check_layout(neg_over, Rectangle{-496.0, -396.0, 600.0, 500.0}, Placement::Bottom, 136.0, true,
                 "oversized: negative monitor");

    // Degenerate work area smaller than 2*margin.
    const Rectangle tiny_work{10.0, 20.0, 4.0, 4.0};
    const auto tiny_res = PositioningStrategy::ComputeAnchoredPopupLayout(
        Rectangle{11.0, 21.0, 2.0, 2.0}, Size{100.0, 80.0}, Placement::Bottom, tiny_work, 10.0,
        6.0);
    check(RectNear(tiny_res.bounds, Rectangle{12.0, 22.0, 100.0, 80.0}),
          "oversized: degenerate work area smaller than 2*margin stays centered inside work area");
  }

  // 6. Arrow offset accuracy after cross-axis clamping & out-of-range anchor clamping.
  {
    const Rectangle work_area{0.0, 0.0, 1000.0, 800.0};  // safe: [4, 996] x [4, 796]
    const Size popup{200.0, 120.0};

    // Clamped at right edge (Bottom).
    const Rectangle right_edge_anchor{940.0, 100.0, 40.0, 24.0};  // center_x = 960
    const auto clamped_right =
        PositioningStrategy::ComputeAnchoredPopupLayout(right_edge_anchor, popup, Placement::Bottom, work_area);
    check_layout(clamped_right, Rectangle{796.0, 130.0, 200.0, 120.0}, Placement::Bottom, 164.0,
                 false, "arrow clamp: right edge");
    check(Near(clamped_right.bounds.x + clamped_right.arrow_offset, 960.0),
          "arrow clamp: right edge points exactly to anchor center");

    // Clamped at left edge (Top).
    const Rectangle left_edge_anchor{20.0, 500.0, 40.0, 24.0};  // center_x = 40
    const auto clamped_left =
        PositioningStrategy::ComputeAnchoredPopupLayout(left_edge_anchor, popup, Placement::Top, work_area);
    check_layout(clamped_left, Rectangle{4.0, 374.0, 200.0, 120.0}, Placement::Top, 36.0, false,
                 "arrow clamp: left edge");
    check(Near(clamped_left.bounds.x + clamped_left.arrow_offset, 40.0),
          "arrow clamp: left edge points exactly to anchor center");

    // Clamped at bottom edge (Right).
    const Rectangle bottom_edge_anchor{200.0, 750.0, 40.0, 30.0};  // center_y = 765
    const auto clamped_bottom =
        PositioningStrategy::ComputeAnchoredPopupLayout(bottom_edge_anchor, popup, Placement::Right, work_area);
    check_layout(clamped_bottom, Rectangle{246.0, 676.0, 200.0, 120.0}, Placement::Right, 89.0,
                 false, "arrow clamp: bottom edge");
    check(Near(clamped_bottom.bounds.y + clamped_bottom.arrow_offset, 765.0),
          "arrow clamp: bottom edge points exactly to anchor center");

    // Clamped at top edge (Left).
    const Rectangle top_edge_anchor{600.0, 10.0, 40.0, 30.0};  // center_y = 25
    const auto clamped_top =
        PositioningStrategy::ComputeAnchoredPopupLayout(top_edge_anchor, popup, Placement::Left, work_area);
    check_layout(clamped_top, Rectangle{394.0, 4.0, 200.0, 120.0}, Placement::Left, 21.0, false,
                 "arrow clamp: top edge");
    check(Near(clamped_top.bounds.y + clamped_top.arrow_offset, 25.0),
          "arrow clamp: top edge points exactly to anchor center");

    // Anchor completely off-screen left / right -> arrow_offset clamped to [0, popup.width].
    const auto offscreen_left = PositioningStrategy::ComputeAnchoredPopupLayout(
        Rectangle{-200.0, 200.0, 20.0, 20.0}, popup, Placement::Bottom, work_area);
    check(Near(offscreen_left.bounds.x, 4.0) && Near(offscreen_left.arrow_offset, 0.0),
          "arrow clamp: off-screen left clamps to 0");

    const auto offscreen_right = PositioningStrategy::ComputeAnchoredPopupLayout(
        Rectangle{1200.0, 200.0, 20.0, 20.0}, popup, Placement::Bottom, work_area);
    check(Near(offscreen_right.bounds.x, 796.0) && Near(offscreen_right.arrow_offset, 200.0),
          "arrow clamp: off-screen right clamps to popup.width");

    // Wide anchor with narrow Start-aligned popup -> anchor center beyond popup edge -> clamped.
    const auto wide_anchor = PositioningStrategy::ComputeAnchoredPopupLayout(
        Rectangle{200.0, 200.0, 400.0, 30.0}, Size{80.0, 60.0}, Placement::BottomStart, work_area);
    check_layout(wide_anchor, Rectangle{200.0, 236.0, 80.0, 60.0}, Placement::BottomStart, 80.0,
                 false, "arrow clamp: wide anchor narrow BottomStart popup");

    // Zero-size popup -> arrow_offset = 0.0.
    const auto zero_popup = PositioningStrategy::ComputeAnchoredPopupLayout(
        Rectangle{400.0, 400.0, 50.0, 20.0}, Size{0.0, 0.0}, Placement::Bottom, work_area);
    check_layout(zero_popup, Rectangle{425.0, 426.0, 0.0, 0.0}, Placement::Bottom, 0.0, false,
                 "arrow clamp: zero-size popup");
  }

  if (failures == 0) {
    std::cout << "positioning_strategy_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
