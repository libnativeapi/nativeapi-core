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

PlacementParts SplitPlacement(Placement placement) {
  switch (placement) {
    case Placement::Top:
      return {PrimaryEdge::Top, CrossAlignment::Center};
    case Placement::TopStart:
      return {PrimaryEdge::Top, CrossAlignment::Start};
    case Placement::TopEnd:
      return {PrimaryEdge::Top, CrossAlignment::End};
    case Placement::Right:
      return {PrimaryEdge::Right, CrossAlignment::Center};
    case Placement::RightStart:
      return {PrimaryEdge::Right, CrossAlignment::Start};
    case Placement::RightEnd:
      return {PrimaryEdge::Right, CrossAlignment::End};
    case Placement::Bottom:
      return {PrimaryEdge::Bottom, CrossAlignment::Center};
    case Placement::BottomStart:
      return {PrimaryEdge::Bottom, CrossAlignment::Start};
    case Placement::BottomEnd:
      return {PrimaryEdge::Bottom, CrossAlignment::End};
    case Placement::Left:
      return {PrimaryEdge::Left, CrossAlignment::Center};
    case Placement::LeftStart:
      return {PrimaryEdge::Left, CrossAlignment::Start};
    case Placement::LeftEnd:
      return {PrimaryEdge::Left, CrossAlignment::End};
  }
  return {PrimaryEdge::Bottom, CrossAlignment::Center};
}

PrimaryEdge OppositeEdge(PrimaryEdge edge) {
  switch (edge) {
    case PrimaryEdge::Top:
      return PrimaryEdge::Bottom;
    case PrimaryEdge::Bottom:
      return PrimaryEdge::Top;
    case PrimaryEdge::Left:
      return PrimaryEdge::Right;
    case PrimaryEdge::Right:
      return PrimaryEdge::Left;
  }
  return PrimaryEdge::Bottom;
}

Placement CombinePlacement(PrimaryEdge edge, CrossAlignment alignment) {
  switch (edge) {
    case PrimaryEdge::Top:
      switch (alignment) {
        case CrossAlignment::Start:
          return Placement::TopStart;
        case CrossAlignment::Center:
          return Placement::Top;
        case CrossAlignment::End:
          return Placement::TopEnd;
      }
      break;
    case PrimaryEdge::Right:
      switch (alignment) {
        case CrossAlignment::Start:
          return Placement::RightStart;
        case CrossAlignment::Center:
          return Placement::Right;
        case CrossAlignment::End:
          return Placement::RightEnd;
      }
      break;
    case PrimaryEdge::Bottom:
      switch (alignment) {
        case CrossAlignment::Start:
          return Placement::BottomStart;
        case CrossAlignment::Center:
          return Placement::Bottom;
        case CrossAlignment::End:
          return Placement::BottomEnd;
      }
      break;
    case PrimaryEdge::Left:
      switch (alignment) {
        case CrossAlignment::Start:
          return Placement::LeftStart;
        case CrossAlignment::Center:
          return Placement::Left;
        case CrossAlignment::End:
          return Placement::LeftEnd;
      }
      break;
  }
  return Placement::Bottom;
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
    switch (preferred.alignment) {
      case CrossAlignment::Start:
        x = anchor.x;
        break;
      case CrossAlignment::Center:
        x = anchor.x + (anchor.width - popup_w) * 0.5;
        break;
      case CrossAlignment::End:
        x = anchor.x + anchor.width - popup_w;
        break;
    }
  } else {
    x = (resolved_primary == PrimaryEdge::Left)
            ? (anchor.x - gap - popup_w)
            : (anchor.x + anchor.width + gap);
    switch (preferred.alignment) {
      case CrossAlignment::Start:
        y = anchor.y;
        break;
      case CrossAlignment::Center:
        y = anchor.y + (anchor.height - popup_h) * 0.5;
        break;
      case CrossAlignment::End:
        y = anchor.y + anchor.height - popup_h;
        break;
    }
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
