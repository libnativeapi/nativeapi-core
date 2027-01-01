#include "window_drag_session.h"

#include <algorithm>
#include <cmath>

namespace nativeapi {

Rectangle WindowDragSession::GetResizeHandleBounds(Size size, double thickness, ResizeEdge edge) {
  if (!std::isfinite(size.width) || !std::isfinite(size.height) || !std::isfinite(thickness) ||
      size.width <= 0.0 || size.height <= 0.0 || thickness <= 0.0) {
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  }

  const double clamped_x = std::min(thickness, size.width * 0.5);
  const double clamped_y = std::min(thickness, size.height * 0.5);
  const double inner_width = std::max(0.0, size.width - 2.0 * clamped_x);
  const double inner_height = std::max(0.0, size.height - 2.0 * clamped_y);

  switch (edge) {
    case ResizeEdge::TopLeft:
      return Rectangle{0.0, 0.0, clamped_x, clamped_y};
    case ResizeEdge::TopRight:
      return Rectangle{size.width - clamped_x, 0.0, clamped_x, clamped_y};
    case ResizeEdge::BottomLeft:
      return Rectangle{0.0, size.height - clamped_y, clamped_x, clamped_y};
    case ResizeEdge::BottomRight:
      return Rectangle{size.width - clamped_x, size.height - clamped_y, clamped_x, clamped_y};
    case ResizeEdge::Top:
      if (inner_width <= 0.0) {
        return Rectangle{0.0, 0.0, 0.0, 0.0};
      }
      return Rectangle{clamped_x, 0.0, inner_width, clamped_y};
    case ResizeEdge::Bottom:
      if (inner_width <= 0.0) {
        return Rectangle{0.0, 0.0, 0.0, 0.0};
      }
      return Rectangle{clamped_x, size.height - clamped_y, inner_width, clamped_y};
    case ResizeEdge::Left:
      if (inner_height <= 0.0) {
        return Rectangle{0.0, 0.0, 0.0, 0.0};
      }
      return Rectangle{0.0, clamped_y, clamped_x, inner_height};
    case ResizeEdge::Right:
      if (inner_height <= 0.0) {
        return Rectangle{0.0, 0.0, 0.0, 0.0};
      }
      return Rectangle{size.width - clamped_x, clamped_y, clamped_x, inner_height};
  }

  return Rectangle{0.0, 0.0, 0.0, 0.0};
}

bool WindowDragSession::HasReachedDragThreshold(Point displacement) {
  if (!std::isfinite(displacement.x) || !std::isfinite(displacement.y)) {
    return false;
  }
  constexpr double kDragThresholdLogicalPixels = 2.0;
  return std::hypot(displacement.x, displacement.y) >= kDragThresholdLogicalPixels;
}

bool WindowDragSession::Start(std::shared_ptr<Window> window, Point anchor) {
  Point cursor_position{0, 0};
  bool primary_button_down = false;
  if (!QueryPointer(cursor_position, primary_button_down)) {
    return false;
  }

  // Retargeting an active session releases the previous window silently.
  window_ = std::move(window);
  window_id_ = window_ ? window_->GetId() : 0;
  anchor_ = anchor;
  last_cursor_position_ = cursor_position;
  active_ = true;

  // A gesture can be recognized after the button was already released; the
  // first tick reports the end then, and the window must not jump to wherever
  // the cursor has gone meanwhile.
  if (window_ && primary_button_down) {
    MoveWindow(*window_, cursor_position);
  }
  StartTicking();
  return true;
}

void WindowDragSession::Cancel() {
  if (!active_) {
    return;
  }
  Point cursor_position = last_cursor_position_;
  bool primary_button_down = false;
  QueryPointer(cursor_position, primary_button_down);
  Finish(true, cursor_position);
}

bool WindowDragSession::IsActive() const {
  return active_;
}

WindowId WindowDragSession::GetWindowId() const {
  return active_ ? window_id_ : 0;
}

Point WindowDragSession::GetAnchor() const {
  return anchor_;
}

void WindowDragSession::HandleTick() {
  if (!active_) {
    StopTicking();
    return;
  }

  Point cursor_position = last_cursor_position_;
  bool primary_button_down = false;
  if (!QueryPointer(cursor_position, primary_button_down)) {
    Finish(true, cursor_position);
    return;
  }

  // The window was closed out from under the session.
  if (window_ && window_->GetNativeObject() == nullptr) {
    Finish(true, cursor_position);
    return;
  }

  // Released: the drag is over where the cursor was last followed. Moving now
  // would carry the window to wherever the cursor went after the release.
  if (!primary_button_down) {
    Finish(false, cursor_position);
    return;
  }

  const bool moved = std::fabs(cursor_position.x - last_cursor_position_.x) >= 0.5 ||
                     std::fabs(cursor_position.y - last_cursor_position_.y) >= 0.5;
  if (moved) {
    last_cursor_position_ = cursor_position;
    if (window_) {
      MoveWindow(*window_, cursor_position);
    }
    Emit<WindowDragMovedEvent>(window_id_, cursor_position);
  }
}

void WindowDragSession::Finish(bool cancelled, Point cursor_position) {
  if (!active_) {
    return;
  }
  active_ = false;
  StopTicking();

  const WindowId window_id = window_id_;
  // Keep the window alive until listeners have seen the final event.
  const std::shared_ptr<Window> window = std::move(window_);
  window_id_ = 0;
  last_cursor_position_ = cursor_position;

  if (cancelled) {
    Emit<WindowDragCancelledEvent>(window_id, cursor_position);
  } else {
    Emit<WindowDragEndedEvent>(window_id, cursor_position);
  }
}

}  // namespace nativeapi
