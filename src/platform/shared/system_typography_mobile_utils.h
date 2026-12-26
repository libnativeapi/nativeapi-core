#pragma once

// Portable internal helper computing deterministic mobile ControlSizingMetrics
// tiers from the OS body font size and touch-target heights.

#include <algorithm>
#include <cmath>

#include "../../system_typography_impl.h"

namespace nativeapi::detail {

inline void PopulateMobileControlSizing(NativeTypographyData& out_data,
                                        double body_pt,
                                        double regular_height,
                                        double regular_min_height) {
  const double base_font = body_pt > 0.0 ? body_pt : 14.0;
  const double base_height = regular_height > 0.0 ? regular_height : 44.0;
  const double base_min =
      regular_min_height > 0.0 ? std::min(regular_min_height, base_height) : base_height;

  auto make_tier = [&](ControlSize tier, bool is_native, double font_scale, double height_scale) {
    ControlSizingMetrics m{};
    m.control_size = tier;
    m.is_native_tier = is_native;
    m.font_size = std::round(base_font * font_scale * 10.0) / 10.0;
    m.standard_height = std::round(base_height * height_scale);
    m.min_height = std::round(base_min * height_scale);
    return m;
  };

  out_data.control_sizing[ControlSizeToIndex(ControlSize::Mini)] =
      make_tier(ControlSize::Mini, false, 0.75, 0.65);
  out_data.control_sizing[ControlSizeToIndex(ControlSize::Small)] =
      make_tier(ControlSize::Small, false, 0.85, 0.80);
  out_data.control_sizing[ControlSizeToIndex(ControlSize::Regular)] =
      make_tier(ControlSize::Regular, true, 1.00, 1.00);
  out_data.control_sizing[ControlSizeToIndex(ControlSize::Large)] =
      make_tier(ControlSize::Large, false, 1.15, 1.20);
  out_data.control_sizing[ControlSizeToIndex(ControlSize::ExtraLarge)] =
      make_tier(ControlSize::ExtraLarge, false, 1.30, 1.40);
  out_data.supported_control_sizes = {ControlSize::Regular};
}

}  // namespace nativeapi::detail
