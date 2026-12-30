#pragma once

// Portable, SDK-independent OpenHarmony text unit conversion, typography math,
// font-family classification, measurement provenance, and UI host lifecycle helpers.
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
#include "../../view_layout.h"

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

// Provenance of an OpenHarmony text measurement result so callers and tests
// can distinguish native measurements from estimated fallback and invalid inputs.
enum class TextMeasureSource {
  Invalid,
  Native,
  Fallback,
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

inline bool HasEmbeddedNul(const std::string& text) {
  return text.find('\0') != std::string::npos;
}

// Classifies the measurement source across UI host states and backend paths:
// - Invalid input (e.g. embedded NUL) always yields Invalid.
// - OH_Drawing typography succeeds independently of ArkTS UIContext state and
//   yields Native.
// - ArkUI UIContext MeasureUtils requires UiHostState::Active to yield Native.
// - When no native path succeeds, returns Fallback only when fallback is allowed
//   (View::MeasureText), and Invalid for strictly-native APIs (MeasureTextMetrics,
//   MeasureTextLayout, MeasureFontMetrics).
inline TextMeasureSource ClassifyTextMeasureSource(bool input_valid,
                                                   bool oh_drawing_succeeded,
                                                   UiHostState host_state,
                                                   bool measure_utils_succeeded,
                                                   bool fallback_allowed) {
  if (!input_valid) {
    return TextMeasureSource::Invalid;
  }
  if (oh_drawing_succeeded) {
    return TextMeasureSource::Native;
  }
  if (host_state == UiHostState::Active && measure_utils_succeeded) {
    return TextMeasureSource::Native;
  }
  return fallback_allowed ? TextMeasureSource::Fallback : TextMeasureSource::Invalid;
}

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

inline UnitScale ResolveEffectiveUnitScale(double requested_scale_factor,
                                           const UnitScale& host_scale) {
  const UnitScale base = SanitizeUnitScale(host_scale.density, host_scale.font_scale);
  if (std::isfinite(requested_scale_factor) && requested_scale_factor >= kMinValidScale &&
      requested_scale_factor <= kMaxValidScale) {
    return UnitScale{requested_scale_factor, base.font_scale};
  }
  return base;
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

// Unified internal measurement request bridging TextMeasureOptions (which carries
// truncation_mode but not line_height/scale_factor/text_alignment) and
// TextLayoutOptions (which carries line_height/scale_factor/text_alignment but not
// truncation_mode) plus Label intrinsic/layout queries.
struct TextLayoutRequest {
  std::string font_family;
  double font_size = 0.0;
  int font_weight = 400;
  bool italic = false;
  double max_width = 0.0;
  int line_limit = 0;
  double line_height = 0.0;
  double line_spacing = 0.0;
  double tracking = 0.0;
  double scale_factor = 0.0;
  TextAlignment text_alignment = TextAlignment::Start;
  TextTruncationMode truncation_mode = TextTruncationMode::Tail;
};

inline TextLayoutRequest MakeTextLayoutRequest(const TextMeasureOptions& options) {
  TextLayoutRequest req{};
  req.font_family = options.font_family;
  req.font_size =
      (std::isfinite(options.font_size) && options.font_size > 0.0) ? options.font_size : 0.0;
  req.font_weight = options.font_weight <= 0 ? 400 : std::clamp(options.font_weight, 100, 900);
  req.italic = options.italic;
  req.max_width =
      (std::isfinite(options.max_width) && options.max_width > 0.0) ? options.max_width : 0.0;
  req.line_limit = options.line_limit > 0 ? options.line_limit : 0;
  req.line_height = 0.0;
  req.line_spacing = std::isfinite(options.line_spacing) ? options.line_spacing : 0.0;
  req.tracking = std::isfinite(options.tracking) ? options.tracking : 0.0;
  req.scale_factor = 0.0;
  req.text_alignment = TextAlignment::Start;
  req.truncation_mode = NormalizeTextTruncationMode(options.truncation_mode);
  return req;
}

inline TextLayoutRequest MakeTextLayoutRequest(
    const TextLayoutOptions& options,
    TextTruncationMode truncation_mode = TextTruncationMode::Tail) {
  TextLayoutRequest req{};
  req.font_family = options.font_family;
  req.font_size =
      (std::isfinite(options.font_size) && options.font_size > 0.0) ? options.font_size : 0.0;
  req.font_weight = options.font_weight <= 0 ? 400 : std::clamp(options.font_weight, 100, 900);
  req.italic = options.italic;
  req.max_width =
      (std::isfinite(options.max_width) && options.max_width > 0.0) ? options.max_width : 0.0;
  req.line_limit = options.line_limit > 0 ? options.line_limit : 0;
  req.line_height =
      (std::isfinite(options.line_height) && options.line_height > 0.0) ? options.line_height : 0.0;
  req.line_spacing = std::isfinite(options.line_spacing) ? options.line_spacing : 0.0;
  req.tracking = std::isfinite(options.tracking) ? options.tracking : 0.0;
  req.scale_factor = (std::isfinite(options.scale_factor) && options.scale_factor > 0.0)
                         ? options.scale_factor
                         : 0.0;
  req.text_alignment = (options.text_alignment == TextAlignment::Start ||
                        options.text_alignment == TextAlignment::Center ||
                        options.text_alignment == TextAlignment::End)
                           ? options.text_alignment
                           : TextAlignment::Start;
  req.truncation_mode = NormalizeTextTruncationMode(truncation_mode);
  return req;
}

inline TextMeasureOptions ToTextMeasureOptions(const TextLayoutRequest& req) {
  TextMeasureOptions out{};
  out.font_family = req.font_family;
  out.font_size = req.font_size;
  out.font_weight = req.font_weight;
  out.italic = req.italic;
  out.max_width = req.max_width;
  out.line_limit = req.line_limit;
  out.line_spacing = req.line_spacing;
  out.tracking = req.tracking;
  out.truncation_mode = NormalizeTextTruncationMode(req.truncation_mode);
  return out;
}

// Unified OHOS text measurement result carrying explicit provenance before
// projection into the public integration/232 structs (Size, TextMetrics,
// TextLayoutMetrics).
struct TextLayoutResult {
  TextMeasureSource source = TextMeasureSource::Invalid;
  Size size{0.0, 0.0};
  int line_count = 0;
  double first_baseline = 0.0;
  double last_baseline = 0.0;
  bool is_truncated = false;
  double scale_factor = 1.0;
};

// Counts visible grapheme clusters in a UTF-8 string (ignoring CR/LF).
inline size_t CountVisibleClusters(const std::string& text) {
  if (text.empty()) {
    return 0;
  }
  const auto bounds = SegmentGraphemeClustersUtf8(text);
  size_t count = 0;
  for (size_t i = 0; i + 1 < bounds.size(); ++i) {
    const char c = text[bounds[i]];
    if (c == '\n' || c == '\r') {
      continue;
    }
    ++count;
  }
  return count;
}

// Trailing character spacing (末字符间距) delta introduced by SkParagraph /
// OH_Drawing per-glyph letterSpacing compared to inter-character-only tracking.
// SkParagraph adds `tracking_vp` after every cluster including the final cluster
// on a line, whereas inter-character tracking applies only between adjacent clusters.
inline double TrailingCharacterSpacingDeltaVp(double tracking_vp, size_t visible_cluster_count) {
  if (visible_cluster_count == 0 || !std::isfinite(tracking_vp) || tracking_vp == 0.0) {
    return 0.0;
  }
  return tracking_vp;
}

// Strips trailing letter-spacing from a per-glyph measured line width to recover
// inter-character-only width (clamped >= 0.0).
// - Positive tracking: removes the trailing +tracking gap after the last glyph.
// - Negative tracking: restores the |tracking| subtracted after the last glyph.
inline double StripTrailingTrackingFromLineWidthVp(double raw_line_width_vp,
                                                   double tracking_vp,
                                                   size_t visible_cluster_count) {
  if (!std::isfinite(raw_line_width_vp) || raw_line_width_vp <= 0.0) {
    return 0.0;
  }
  const double trailing = TrailingCharacterSpacingDeltaVp(tracking_vp, visible_cluster_count);
  return std::max(0.0, raw_line_width_vp - trailing);
}

// Normalizes an OH_Drawing line width for trailing character spacing:
// - Positive tracking: preserves ArkUI's trailing-tracking advance when
//   `match_arkui_trailing_advance` is true so Text nodes sized to the result do
//   not wrap or ellipsize prematurely; strips it when false.
// - Negative tracking: always restores the trailing |tracking| deduction so a
//   line (especially a 1-cluster string or final glyph) never shrinks past its
//   trailing glyph advance.
inline double NormalizeOhDrawingLineWidthVp(double raw_line_width_vp,
                                            double tracking_vp,
                                            size_t visible_cluster_count,
                                            bool match_arkui_trailing_advance = true) {
  if (!std::isfinite(raw_line_width_vp) || raw_line_width_vp <= 0.0) {
    return 0.0;
  }
  if (visible_cluster_count == 0 || !std::isfinite(tracking_vp) || tracking_vp == 0.0) {
    return raw_line_width_vp;
  }
  if (tracking_vp < 0.0 || !match_arkui_trailing_advance) {
    return StripTrailingTrackingFromLineWidthVp(raw_line_width_vp, tracking_vp,
                                                visible_cluster_count);
  }
  return raw_line_width_vp;
}

// Applies inter-line spacing (positive or negative) between consecutive lines
// without altering single-line height or first_baseline.
inline void ApplyInterLineSpacing(TextLayoutResult& result, double line_spacing_vp) {
  if (result.line_count <= 1 || !std::isfinite(line_spacing_vp) || line_spacing_vp == 0.0) {
    return;
  }
  const double delta = static_cast<double>(result.line_count - 1) * line_spacing_vp;
  result.size.height = std::max(0.0, result.size.height + delta);
  result.last_baseline = std::max(result.first_baseline, result.last_baseline + delta);
}

inline void ApplyInterLineSpacing(TextLayoutMetrics& metrics, double line_spacing_vp) {
  if (metrics.line_count <= 1 || !std::isfinite(line_spacing_vp) || line_spacing_vp == 0.0) {
    return;
  }
  const double delta = static_cast<double>(metrics.line_count - 1) * line_spacing_vp;
  metrics.size.height = std::max(0.0, metrics.size.height + delta);
  if (metrics.logical_bounds.height > 0.0) {
    metrics.logical_bounds.height = std::max(0.0, metrics.logical_bounds.height + delta);
  }
  metrics.last_baseline = std::max(metrics.first_baseline, metrics.last_baseline + delta);
}

inline void ApplyInterLineSpacing(TextMetrics& metrics, double line_spacing_vp) {
  if (metrics.line_count <= 1 || !std::isfinite(line_spacing_vp) || line_spacing_vp == 0.0) {
    return;
  }
  const double delta = static_cast<double>(metrics.line_count - 1) * line_spacing_vp;
  metrics.layout_bounds.height = std::max(0.0, metrics.layout_bounds.height + delta);
  metrics.measured_size.height = std::max(0.0, metrics.measured_size.height + delta);
  metrics.last_baseline = std::max(metrics.first_baseline, metrics.last_baseline + delta);
}

// Projects an OHOS measurement result to public TextLayoutMetrics.
// Fallback and Invalid results always project to valid == false so fallback
// heuristics are never misrepresented as native layout metrics.
inline TextLayoutMetrics ToTextLayoutMetrics(
    const TextLayoutResult& result,
    const Rectangle& container_frame = Rectangle{0.0, 0.0, 0.0, 0.0},
    TextAlignment horizontal_alignment = TextAlignment::Start,
    TextVerticalAlignment vertical_alignment = TextVerticalAlignment::Top) {
  TextLayoutMetrics out{};
  if (result.source != TextMeasureSource::Native) {
    return out;
  }
  const double w =
      (std::isfinite(result.size.width) && result.size.width > 0.0) ? result.size.width : 0.0;
  const double h =
      (std::isfinite(result.size.height) && result.size.height > 0.0) ? result.size.height : 0.0;
  const double scale =
      (std::isfinite(result.scale_factor) && result.scale_factor > 0.0) ? result.scale_factor : 1.0;
  const int lines = result.line_count > 0 ? result.line_count : 0;
  const double first_bl =
      (lines > 0 && std::isfinite(result.first_baseline) && result.first_baseline > 0.0)
          ? result.first_baseline
          : 0.0;
  const double last_bl =
      (lines > 0 && std::isfinite(result.last_baseline) && result.last_baseline > 0.0)
          ? std::max(first_bl, result.last_baseline)
          : first_bl;

  double origin_x = 0.0;
  if (std::isfinite(container_frame.width) && container_frame.width > 0.0) {
    if (horizontal_alignment == TextAlignment::Center) {
      origin_x = (container_frame.width - w) * 0.5;
    } else if (horizontal_alignment == TextAlignment::End) {
      origin_x = container_frame.width - w;
    }
  }
  double origin_y = 0.0;
  if (std::isfinite(container_frame.height) && container_frame.height > 0.0) {
    if (vertical_alignment == TextVerticalAlignment::Center) {
      origin_y = (container_frame.height - h) * 0.5;
    } else if (vertical_alignment == TextVerticalAlignment::Bottom) {
      origin_y = container_frame.height - h;
    }
  }

  out.valid = true;
  out.backend = ViewBackend::Native;
  out.scale_factor = scale;
  out.size = Size{w, h};
  out.line_count = lines;
  out.first_baseline = lines > 0 ? origin_y + first_bl : 0.0;
  out.last_baseline = lines > 0 ? origin_y + last_bl : 0.0;
  out.logical_bounds = Rectangle{origin_x, origin_y, w, h};
  return out;
}

// Projects an OHOS measurement result to public TextMetrics.
// Fallback and Invalid results always project to valid == false.
inline TextMetrics ToTextMetrics(const TextLayoutResult& result, double max_width_vp = 0.0) {
  TextMetrics out{};
  out.backend = ViewBackend::Native;
  out.ink_source = TextInkMetricsSource::Unavailable;
  if (result.source != TextMeasureSource::Native) {
    return out;
  }
  const double w =
      (std::isfinite(result.size.width) && result.size.width > 0.0) ? result.size.width : 0.0;
  const double h =
      (std::isfinite(result.size.height) && result.size.height > 0.0) ? result.size.height : 0.0;
  const int lines = result.line_count > 0 ? result.line_count : 0;
  const double first_bl =
      (lines > 0 && std::isfinite(result.first_baseline) && result.first_baseline > 0.0)
          ? result.first_baseline
          : 0.0;
  const double last_bl =
      (lines > 0 && std::isfinite(result.last_baseline) && result.last_baseline > 0.0)
          ? std::max(first_bl, result.last_baseline)
          : first_bl;
  const double measured_w =
      (std::isfinite(max_width_vp) && max_width_vp > 0.0) ? std::min(w, max_width_vp) : w;

  out.valid = true;
  out.is_truncated = result.is_truncated;
  out.line_count = lines;
  out.first_baseline = first_bl;
  out.last_baseline = last_bl;
  out.layout_bounds = Rectangle{0.0, 0.0, w, h};
  out.measured_size = Size{measured_w, h};
  return out;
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
