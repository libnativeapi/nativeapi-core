#pragma once

// Portable, SDK-independent OpenHarmony text unit conversion, typography math,
// font-family classification, and UI host lifecycle helpers.
// Kept free of N-API / ArkUI / OH_Drawing headers so host unit tests can verify
// every conversion and edge case directly under CTest on all platforms.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "../../view.h"

namespace nativeapi::ohos {

// HarmonyOS default ArkUI Text font size in fp when no explicit size is set.
constexpr double kDefaultSystemFontSizeFp = 16.0;
constexpr double kMinValidScale = 0.25;
constexpr double kMaxValidScale = 16.0;

// Lifecycle state of the OpenHarmony ArkTS UI host relative to text queries.
enum class UiHostState {
  Uninitialized,
  Active,
  Destroyed,
};

// Tracks UI host transitions across N-API environment generations.
struct UiHostLifecycleTracker {
  uint64_t last_active_generation = 0;
  bool ever_initialized = false;

  UiHostState Observe(bool initialized, uint64_t generation, bool has_window) {
    if (initialized && generation > 0) {
      ever_initialized = true;
      last_active_generation = generation;
      return has_window ? UiHostState::Active : UiHostState::Uninitialized;
    }
    return ever_initialized ? UiHostState::Destroyed : UiHostState::Uninitialized;
  }
};

// Display density (vp -> px) and system font scaling (fp -> vp).
// In nativeapi-core on OpenHarmony, 1 logical point (pt) == 1 vp.
struct UnitScale {
  double density = 1.0;
  double font_scale = 1.0;
};

inline UnitScale SanitizeUnitScale(double density, double font_scale) {
  UnitScale out{};
  out.density = (std::isfinite(density) && density >= kMinValidScale && density <= kMaxValidScale)
                    ? density
                    : 1.0;
  out.font_scale =
      (std::isfinite(font_scale) && font_scale >= kMinValidScale && font_scale <= kMaxValidScale)
          ? font_scale
          : 1.0;
  return out;
}

inline UnitScale DeriveUnitScaleFromUiContextRatios(double vp_in_px,
                                                    double fp_in_px,
                                                    double fallback_density = 1.0,
                                                    double fallback_font_scale = 1.0) {
  const bool vp_ok =
      std::isfinite(vp_in_px) && vp_in_px >= kMinValidScale && vp_in_px <= kMaxValidScale;
  const bool fp_ok =
      std::isfinite(fp_in_px) && fp_in_px >= kMinValidScale * kMinValidScale &&
      fp_in_px <= kMaxValidScale * kMaxValidScale;
  const double density = vp_ok ? vp_in_px : fallback_density;
  const double font_scale = (vp_ok && fp_ok) ? (fp_in_px / vp_in_px) : fallback_font_scale;
  return SanitizeUnitScale(density, font_scale);
}

inline double LogicalPtToVp(double pt) {
  return std::isfinite(pt) ? pt : 0.0;
}

inline double VpToLogicalPt(double vp) {
  return std::isfinite(vp) ? vp : 0.0;
}

inline double VpToPx(double vp, const UnitScale& scale) {
  const auto s = SanitizeUnitScale(scale.density, scale.font_scale);
  return std::isfinite(vp) ? vp * s.density : 0.0;
}

inline double PxToVp(double px, const UnitScale& scale) {
  const auto s = SanitizeUnitScale(scale.density, scale.font_scale);
  return std::isfinite(px) ? px / s.density : 0.0;
}

inline double FpToVp(double fp, const UnitScale& scale) {
  const auto s = SanitizeUnitScale(scale.density, scale.font_scale);
  return std::isfinite(fp) ? fp * s.font_scale : 0.0;
}

inline double VpToFp(double vp, const UnitScale& scale) {
  const auto s = SanitizeUnitScale(scale.density, scale.font_scale);
  return std::isfinite(vp) ? vp / s.font_scale : 0.0;
}

inline double FpToPx(double fp, const UnitScale& scale) {
  const auto s = SanitizeUnitScale(scale.density, scale.font_scale);
  return std::isfinite(fp) ? fp * s.font_scale * s.density : 0.0;
}

inline double PxToFp(double px, const UnitScale& scale) {
  const auto s = SanitizeUnitScale(scale.density, scale.font_scale);
  return std::isfinite(px) ? px / (s.density * s.font_scale) : 0.0;
}

// Explicit positive font_size is in logical points (vp) and is not double-scaled
// by system fontSizeScale. Non-positive font_size selects the OS default 16 fp.
inline double ResolveLogicalFontSizeVp(double requested_pt, const UnitScale& scale) {
  if (std::isfinite(requested_pt) && requested_pt > 0.0) {
    return requested_pt;
  }
  return FpToVp(kDefaultSystemFontSizeFp, scale);
}

// Converts a logical-point (vp) value to the fp numeric value expected by
// ArkUI C-API attributes (NODE_FONT_SIZE, NODE_TEXT_LINE_HEIGHT,
// NODE_TEXT_LETTER_SPACING). When the Text node has minFontScale == maxFontScale == 1,
// ArkUI treats 1 fp as 1 vp directly.
inline double ResolveNodeAttributeFp(double logical_vp,
                                     bool node_font_scale_locked,
                                     const UnitScale& scale) {
  if (!std::isfinite(logical_vp)) {
    return 0.0;
  }
  return node_font_scale_locked ? logical_vp : VpToFp(logical_vp, scale);
}

inline std::string FormatArkUiLengthVp(double vp) {
  if (!std::isfinite(vp)) {
    return "0vp";
  }
  if (vp == 0.0) {
    vp = 0.0;
  }
  char buffer[48];
  std::snprintf(buffer, sizeof(buffer), "%.4fvp", vp);
  std::string out(buffer);
  // Trim unnecessary trailing zeroes before "vp" while keeping exact decimal point.
  const size_t vp_pos = out.size() - 2;
  size_t end = vp_pos;
  while (end > 0 && out[end - 1] == '0') {
    --end;
  }
  if (end > 0 && out[end - 1] == '.') {
    --end;
  }
  return out.substr(0, end) + "vp";
}

enum class GenericFontFamilyKind {
  SystemSans,
  Monospace,
  Serif,
  Explicit,
};

inline std::string AsciiLower(const std::string& input) {
  std::string out;
  out.reserve(input.size());
  for (unsigned char ch : input) {
    out.push_back(static_cast<char>(std::tolower(ch)));
  }
  return out;
}

inline GenericFontFamilyKind ClassifyFontFamily(const std::string& family) {
  const std::string lower = AsciiLower(family);
  if (lower.empty() || lower == "system-ui" || lower == "sans-serif" ||
      lower == "ui-sans-serif" || lower == "sans") {
    return GenericFontFamilyKind::SystemSans;
  }
  if (lower == "monospace" || lower == "ui-monospace") {
    return GenericFontFamilyKind::Monospace;
  }
  if (lower == "serif" || lower == "ui-serif") {
    return GenericFontFamilyKind::Serif;
  }
  return GenericFontFamilyKind::Explicit;
}

inline std::vector<std::string> BuildFontFamilyList(const std::string& requested_family,
                                                    bool force_system_fallback = false) {
  if (force_system_fallback) {
    return {};
  }
  switch (ClassifyFontFamily(requested_family)) {
    case GenericFontFamilyKind::SystemSans:
      return {};
    case GenericFontFamilyKind::Monospace:
      return {"HarmonyOS Sans Mono", "monospace"};
    case GenericFontFamilyKind::Serif:
      return {"HarmonyOS Sans Serif", "serif"};
    case GenericFontFamilyKind::Explicit:
      return {requested_family};
  }
  return {};
}

inline std::string DefaultResolvedFamilyName(GenericFontFamilyKind kind) {
  switch (kind) {
    case GenericFontFamilyKind::Monospace:
      return "HarmonyOS Sans Mono";
    case GenericFontFamilyKind::Serif:
      return "HarmonyOS Sans Serif";
    case GenericFontFamilyKind::SystemSans:
    case GenericFontFamilyKind::Explicit:
    default:
      return "HarmonyOS Sans";
  }
}

// Normalizes raw OH_Drawing_Font_Metrics (px; Skia/OH_Drawing ascent is negative
// above the baseline) into nativeapi::FontMetrics in logical vp points.
// Never synthesizes valid metrics when native ascent is missing or non-finite.
inline FontMetrics BuildFontMetricsFromRawPx(double font_size_vp,
                                             double raw_ascent_px,
                                             double raw_descent_px,
                                             double raw_leading_px,
                                             double raw_cap_height_px,
                                             double raw_x_height_px,
                                             const UnitScale& scale,
                                             bool is_fallback,
                                             const std::string& resolved_family) {
  FontMetrics out{};
  if (!std::isfinite(font_size_vp) || font_size_vp <= 0.0 || !std::isfinite(raw_ascent_px) ||
      !std::isfinite(raw_descent_px)) {
    return out;
  }
  const double ascent_px = std::abs(raw_ascent_px);
  const double descent_px = std::max(0.0, raw_descent_px);
  const double leading_px = (std::isfinite(raw_leading_px) && raw_leading_px > 0.0)
                                ? raw_leading_px
                                : 0.0;
  const double cap_px = (std::isfinite(raw_cap_height_px) && raw_cap_height_px > 0.0)
                            ? raw_cap_height_px
                            : 0.0;
  const double x_px =
      (std::isfinite(raw_x_height_px) && raw_x_height_px > 0.0) ? raw_x_height_px : 0.0;
  if (ascent_px <= 0.0) {
    return out;
  }

  out.valid = true;
  out.is_fallback = is_fallback;
  out.resolved_family = resolved_family;
  out.font_size = font_size_vp;
  out.ascent = PxToVp(ascent_px, scale);
  out.descent = PxToVp(descent_px, scale);
  out.leading = PxToVp(leading_px, scale);
  out.line_height = out.ascent + out.descent + out.leading;
  out.cap_height = PxToVp(cap_px, scale);
  out.x_height = PxToVp(x_px, scale);
  return out;
}

// Applies inter-line spacing (positive or negative) between consecutive lines
// without altering single-line height or first_baseline.
inline void ApplyInterLineSpacing(TextLayoutMetrics& metrics, double line_spacing_vp) {
  if (metrics.line_count <= 1 || !std::isfinite(line_spacing_vp) || line_spacing_vp == 0.0) {
    return;
  }
  const double delta = static_cast<double>(metrics.line_count - 1) * line_spacing_vp;
  metrics.size.height = std::max(0.0, metrics.size.height + delta);
  metrics.last_baseline = std::max(metrics.first_baseline, metrics.last_baseline + delta);
}

// Computes the effective fixed line height in logical vp points when a Label
// uses negative line_spacing without an explicit fixed line_height (ArkUI
// NODE_TEXT_LINE_SPACING clamps negative spacing to 0).
inline double ResolveNegativeSpacingLineHeightVp(double explicit_line_height_vp,
                                                 double line_spacing_vp,
                                                 double natural_line_height_vp) {
  if (std::isfinite(explicit_line_height_vp) && explicit_line_height_vp > 0.0) {
    return explicit_line_height_vp;
  }
  if (std::isfinite(line_spacing_vp) && line_spacing_vp < 0.0 &&
      std::isfinite(natural_line_height_vp) && natural_line_height_vp > 0.0) {
    return std::max(1.0, natural_line_height_vp + line_spacing_vp);
  }
  return 0.0;
}

}  // namespace nativeapi::ohos
