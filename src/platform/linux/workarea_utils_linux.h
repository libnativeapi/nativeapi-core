#pragma once

#include <algorithm>
#include <optional>
#include <vector>

#include "../../foundation/geometry.h"

namespace nativeapi::linux_workarea {

// Normalized EWMH _NET_WM_STRUT_PARTIAL values in logical screen coordinates.
// left/right/top/bottom are distances reserved from the outer edges of the
// combined X11 root screen [0, screen_size.width] x [0, screen_size.height].
struct StrutPartial {
  double left = 0.0;
  double right = 0.0;
  double top = 0.0;
  double bottom = 0.0;
  double left_start_y = 0.0;
  double left_end_y = 0.0;
  double right_start_y = 0.0;
  double right_end_y = 0.0;
  double top_start_x = 0.0;
  double top_end_x = 0.0;
  double bottom_start_x = 0.0;
  double bottom_end_x = 0.0;
};

// Computes the usable work area for a single monitor given its logical geometry,
// the logical root screen dimensions, optional EWMH _NET_WORKAREA rect, and any
// _NET_WM_STRUT_PARTIAL / _NET_WM_STRUT reservations.
inline Rectangle ComputeMonitorWorkArea(const Rectangle& monitor_geom,
                                        const Size& screen_size,
                                        const std::optional<Rectangle>& net_workarea,
                                        const std::vector<StrutPartial>& struts) {
  if (monitor_geom.width <= 0.0 || monitor_geom.height <= 0.0) {
    return monitor_geom;
  }

  double left = monitor_geom.x;
  double top = monitor_geom.y;
  double right = monitor_geom.x + monitor_geom.width;
  double bottom = monitor_geom.y + monitor_geom.height;

  const double mon_left = left;
  const double mon_top = top;
  const double mon_right = right;
  const double mon_bottom = bottom;

  for (const auto& s : struts) {
    if (s.top > 0.0 && s.top_end_x >= mon_left && s.top_start_x < mon_right) {
      if (s.top > top && s.top < bottom) {
        top = s.top;
      }
    }
    if (s.bottom > 0.0 && screen_size.height > 0.0 && s.bottom_end_x >= mon_left &&
        s.bottom_start_x < mon_right) {
      const double edge = screen_size.height - s.bottom;
      if (edge < bottom && edge > top) {
        bottom = edge;
      }
    }
    if (s.left > 0.0 && s.left_end_y >= mon_top && s.left_start_y < mon_bottom) {
      if (s.left > left && s.left < right) {
        left = s.left;
      }
    }
    if (s.right > 0.0 && screen_size.width > 0.0 && s.right_end_y >= mon_top &&
        s.right_start_y < mon_bottom) {
      const double edge = screen_size.width - s.right;
      if (edge < right && edge > left) {
        right = edge;
      }
    }
  }

  if (net_workarea.has_value() && net_workarea->width > 0.0 && net_workarea->height > 0.0) {
    const double ix_left = std::max(left, net_workarea->x);
    const double ix_top = std::max(top, net_workarea->y);
    const double ix_right = std::min(right, net_workarea->x + net_workarea->width);
    const double ix_bottom = std::min(bottom, net_workarea->y + net_workarea->height);
    // Ignore degenerate/non-overlapping _NET_WORKAREA (e.g. a WM reporting only the
    // primary monitor while querying a secondary monitor).
    if (ix_right > ix_left && ix_bottom > ix_top) {
      left = ix_left;
      top = ix_top;
      right = ix_right;
      bottom = ix_bottom;
    }
  }

  if (right <= left || bottom <= top) {
    return monitor_geom;
  }
  return {left, top, right - left, bottom - top};
}

}  // namespace nativeapi::linux_workarea
