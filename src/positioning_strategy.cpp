#include "positioning_strategy.h"
#include "window.h"
#include <algorithm>
#include <utility>

namespace nativeapi {

namespace {

enum class PrimaryEdge {
  Top,
  Right,
  Bottom,
  Left,
};

enum class CrossAlignment {
  Start,
  Center,
  End,
};

struct PlacementParts {
  PrimaryEdge edge;
  CrossAlignment alignment;
};

struct PlacementEntry {
  Placement placement;
  PrimaryEdge edge;
  CrossAlignment alignment;
};

constexpr PlacementEntry kPlacementTable[] = {
    {Placement::Top, PrimaryEdge::Top, CrossAlignment::Center},
    {Placement::TopStart, PrimaryEdge::Top, CrossAlignment::Start},
    {Placement::TopEnd, PrimaryEdge::Top, CrossAlignment::End},
    {Placement::Right, PrimaryEdge::Right, CrossAlignment::Center},
    {Placement::RightStart, PrimaryEdge::Right, CrossAlignment::Start},
    {Placement::RightEnd, PrimaryEdge::Right, CrossAlignment::End},
    {Placement::Bottom, PrimaryEdge::Bottom, CrossAlignment::Center},
    {Placement::BottomStart, PrimaryEdge::Bottom, CrossAlignment::Start},
    {Placement::BottomEnd, PrimaryEdge::Bottom, CrossAlignment::End},
    {Placement::Left, PrimaryEdge::Left, CrossAlignment::Center},
    {Placement::LeftStart, PrimaryEdge::Left, CrossAlignment::Start},
    {Placement::LeftEnd, PrimaryEdge::Left, CrossAlignment::End},
};

PlacementParts SplitPlacement(Placement placement) {
  for (const auto& entry : kPlacementTable) {
    if (entry.placement == placement)
      return {entry.edge, entry.alignment};
  }
  return {PrimaryEdge::Bottom, CrossAlignment::Center};
}

PrimaryEdge OppositeEdge(PrimaryEdge edge) {
  switch (edge) {
    case PrimaryEdge::Top: return PrimaryEdge::Bottom;
    case PrimaryEdge::Bottom: return PrimaryEdge::Top;
    case PrimaryEdge::Left: return PrimaryEdge::Right;
    case PrimaryEdge::Right: return PrimaryEdge::Left;
  }
  return PrimaryEdge::Bottom;
}

Placement CombinePlacement(PrimaryEdge edge, CrossAlignment alignment) {
  for (const auto& entry : kPlacementTable) {
    if (entry.edge == edge && entry.alignment == alignment)
      return entry.placement;
  }
  return Placement::Bottom;
}

double AlignCrossAxis(double anchor_start,
                      double anchor_extent,
                      double popup_extent,
                      CrossAlignment alignment) {
  switch (alignment) {
    case CrossAlignment::Start: return anchor_start;
    case CrossAlignment::Center: return anchor_start + (anchor_extent - popup_extent) * 0.5;
    case CrossAlignment::End: return anchor_start + anchor_extent - popup_extent;
  }
  return anchor_start;
}

double AvailableSpaceForEdge(PrimaryEdge edge,
                             const Rectangle& anchor,
                             double safe_left,
                             double safe_top,
                             double safe_right,
                             double safe_bottom,
                             double gap) {
  switch (edge) {
    case PrimaryEdge::Top:
      return (anchor.y - gap) - safe_top;
    case PrimaryEdge::Bottom:
      return safe_bottom - (anchor.y + anchor.height + gap);
    case PrimaryEdge::Left:
      return (anchor.x - gap) - safe_left;
    case PrimaryEdge::Right:
      return safe_right - (anchor.x + anchor.width + gap);
  }
  return 0.0;
}

double ClampAxis(double pos, double size, double safe_start, double safe_end) {
  const double max_pos = safe_end - size;
  if (max_pos <= safe_start) {
    return safe_start;
  }
  return std::clamp(pos, safe_start, max_pos);
}

}  // namespace

PositioningStrategy::PositioningStrategy(Type type)
    : type_(type),
      absolute_position_{0, 0},
      relative_rect_{0, 0, 0, 0},
      relative_offset_{0, 0},
      relative_window_(nullptr) {}

PositioningStrategy PositioningStrategy::Absolute(const Point& point) {
  PositioningStrategy strategy(Type::Absolute);
  strategy.absolute_position_ = point;
  return strategy;
}

PositioningStrategy PositioningStrategy::CursorPosition() {
  return PositioningStrategy(Type::CursorPosition);
}

PositioningStrategy PositioningStrategy::Relative(const Rectangle& rect, const Point& offset) {
  PositioningStrategy strategy(Type::Relative);
  strategy.relative_rect_ = rect;
  strategy.relative_offset_ = offset;
  strategy.relative_window_ = nullptr;
  return strategy;
}

PositioningStrategy PositioningStrategy::Relative(std::shared_ptr<Window> window, Point offset) {
  PositioningStrategy strategy(Type::Relative);
  strategy.relative_window_ = std::move(window);
  strategy.relative_offset_ = offset;
  // relative_rect_ will be obtained dynamically in GetRelativeRectangle()
  return strategy;
}

Rectangle PositioningStrategy::GetRelativeRectangle() const {
  if (relative_window_) {
    return relative_window_->GetContentBounds();
  }
  return relative_rect_;
}

PopupLayoutResult PositioningStrategy::ComputeAnchoredPopupLayout(
    const Rectangle& anchor_screen_rect,
    const Size& popup_size,
    Placement preferred_placement,
    const Rectangle& work_area,
    double margin,
    double gap) {
  const Rectangle anchor{
      anchor_screen_rect.x,
      anchor_screen_rect.y,
      std::max(0.0, anchor_screen_rect.width),
      std::max(0.0, anchor_screen_rect.height),
  };
  const double popup_w = std::max(0.0, popup_size.width);
  const double popup_h = std::max(0.0, popup_size.height);
  const double work_w = std::max(0.0, work_area.width);
  const double work_h = std::max(0.0, work_area.height);

  const double safe_margin = std::max(0.0, margin);
  const double margin_x = std::min(safe_margin, work_w * 0.5);
  const double margin_y = std::min(safe_margin, work_h * 0.5);

  const double safe_left = work_area.x + margin_x;
  const double safe_top = work_area.y + margin_y;
  const double safe_right = work_area.x + work_w - margin_x;
  const double safe_bottom = work_area.y + work_h - margin_y;

  const PlacementParts preferred = SplitPlacement(preferred_placement);
  const PrimaryEdge opposite_edge = OppositeEdge(preferred.edge);

  const bool is_vertical_primary =
      (preferred.edge == PrimaryEdge::Top || preferred.edge == PrimaryEdge::Bottom);
  const double primary_extent = is_vertical_primary ? popup_h : popup_w;

  const double preferred_space = AvailableSpaceForEdge(
      preferred.edge, anchor, safe_left, safe_top, safe_right, safe_bottom, gap);
  const double opposite_space = AvailableSpaceForEdge(
      opposite_edge, anchor, safe_left, safe_top, safe_right, safe_bottom, gap);

  PrimaryEdge resolved_primary = preferred.edge;
  bool flipped = false;
  if (preferred_space < primary_extent &&
      (opposite_space >= primary_extent || opposite_space > preferred_space)) {
    resolved_primary = opposite_edge;
    flipped = true;
  }

  double x = 0.0;
  double y = 0.0;
  if (is_vertical_primary) {
    y = (resolved_primary == PrimaryEdge::Top)
            ? (anchor.y - gap - popup_h)
            : (anchor.y + anchor.height + gap);
    x = AlignCrossAxis(anchor.x, anchor.width, popup_w, preferred.alignment);
  } else {
    x = (resolved_primary == PrimaryEdge::Left)
            ? (anchor.x - gap - popup_w)
            : (anchor.x + anchor.width + gap);
    y = AlignCrossAxis(anchor.y, anchor.height, popup_h, preferred.alignment);
  }

  x = ClampAxis(x, popup_w, safe_left, safe_right);
  y = ClampAxis(y, popup_h, safe_top, safe_bottom);

  const double anchor_center_x = anchor.x + anchor.width * 0.5;
  const double anchor_center_y = anchor.y + anchor.height * 0.5;
  const double arrow_offset = is_vertical_primary
                                  ? std::clamp(anchor_center_x - x, 0.0, popup_w)
                                  : std::clamp(anchor_center_y - y, 0.0, popup_h);

  PopupLayoutResult result;
  result.bounds = Rectangle{x, y, popup_w, popup_h};
  result.resolved_edge = CombinePlacement(resolved_primary, preferred.alignment);
  result.arrow_offset = arrow_offset;
  result.flipped = flipped;
  return result;
}

}  // namespace nativeapi
