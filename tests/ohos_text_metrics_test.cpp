#include "../src/platform/ohos/ohos_text_metrics.h"
#include "../src/view.h"
#include "../src/view_impl.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>

using namespace nativeapi;

namespace {

int g_checks = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << std::endl;
    std::exit(1);
  }
  ++g_checks;
}

bool Near(double a, double b, double eps = 1e-6) {
  return std::abs(a - b) <= eps;
}

void TestUnitConversions() {
  // Phone (3x density, 130% font scale) and PC (2x density, 100% font scale).
  const ohos::UnitScale phone = ohos::DeriveUnitScaleFromUiContextRatios(3.0, 3.9);
  Check(Near(phone.density, 3.0) && Near(phone.font_scale, 1.3),
        "phone density=3.0 and font_scale=1.3 derived from vp2px/fp2px");

  const ohos::UnitScale pc = ohos::DeriveUnitScaleFromUiContextRatios(2.0, 2.0);
  Check(Near(pc.density, 2.0) && Near(pc.font_scale, 1.0),
        "PC density=2.0 and font_scale=1.0 derived from vp2px/fp2px");

  // 1 logical pt == 1 vp; px = vp * density; fp = vp / font_scale.
  Check(Near(ohos::LogicalPtToVp(13.0), 13.0) && Near(ohos::VpToLogicalPt(124.0), 124.0),
        "logical pt maps 1:1 to vp");
  Check(Near(ohos::VpToPx(13.0, phone), 39.0) && Near(ohos::PxToVp(39.0, phone), 13.0),
        "vp <-> px round-trip at 3x density");
  Check(Near(ohos::VpToPx(124.0, pc), 248.0) && Near(ohos::PxToVp(248.0, pc), 124.0),
        "vp <-> px round-trip at 2x density");
  Check(Near(ohos::FpToVp(16.0, phone), 20.8) && Near(ohos::VpToFp(20.8, phone), 16.0),
        "fp <-> vp round-trip at 1.3 font scale");
  Check(Near(ohos::FpToPx(16.0, phone), 62.4) && Near(ohos::PxToFp(62.4, phone), 16.0),
        "fp <-> px round-trip at 3x density and 1.3 font scale");

  // Explicit 13 pt stays 13 vp regardless of system font scale; default 0 uses 16 fp.
  Check(Near(ohos::ResolveLogicalFontSizeVp(13.0, phone), 13.0),
        "explicit 13 pt is not double-scaled by system font scale");
  Check(Near(ohos::ResolveLogicalFontSizeVp(0.0, phone), 20.8),
        "default font size resolves to 16 fp * font_scale in vp");
  Check(Near(ohos::ResolveLogicalFontSizeVp(0.0, pc), 16.0),
        "default font size resolves to 16 vp when font_scale == 1.0");

  // ArkUI C-API node attribute fp conversion with locked vs unlocked font scale.
  Check(Near(ohos::ResolveNodeAttributeFp(13.0, true, phone), 13.0),
        "locked Text node keeps 1 fp == 1 vp");
  Check(Near(ohos::ResolveNodeAttributeFp(13.0, false, phone), 10.0),
        "unlocked node compensates fp by dividing by font_scale");

  // Sanitization of non-finite / out-of-range scales.
  const ohos::UnitScale bad = ohos::SanitizeUnitScale(
      std::numeric_limits<double>::quiet_NaN(), -2.0);
  Check(Near(bad.density, 1.0) && Near(bad.font_scale, 1.0),
        "invalid density and font_scale sanitize to 1.0");
  const ohos::UnitScale fallback_from_bad = ohos::DeriveUnitScaleFromUiContextRatios(
      0.0, std::numeric_limits<double>::infinity(), 2.5, 1.15);
  Check(Near(fallback_from_bad.density, 2.5) && Near(fallback_from_bad.font_scale, 1.15),
        "bad UIContext ratios fall back to provided display/config scales");

  // ArkUI length formatting.
  Check(ohos::FormatArkUiLengthVp(13.0) == "13vp", "format integer vp");
  Check(ohos::FormatArkUiLengthVp(124.5) == "124.5vp", "format fractional vp");
  Check(ohos::FormatArkUiLengthVp(-0.75) == "-0.75vp", "format negative vp");
  Check(ohos::FormatArkUiLengthVp(-0.0) == "0vp", "format -0.0 vp");
  Check(ohos::FormatArkUiLengthVp(std::numeric_limits<double>::quiet_NaN()) == "0vp",
        "format NaN vp safely");
}

void TestFontMetricsNormalization() {
  const ohos::UnitScale phone = ohos::SanitizeUnitScale(3.0, 1.3);

  // Typical Skia / OH_Drawing metrics: negative ascent, positive descent, non-negative leading.
  const FontMetrics m = ohos::BuildFontMetricsFromRawPx(
      13.0, /*raw_ascent_px=*/-36.0, /*raw_descent_px=*/9.0, /*raw_leading_px=*/3.0,
      /*raw_cap_height_px=*/27.0, /*raw_x_height_px=*/21.0, phone, false, "HarmonyOS Sans");
  Check(m.valid && !m.is_fallback, "valid non-fallback OH_Drawing font metrics");
  Check(m.resolved_family == "HarmonyOS Sans", "resolved_family preserved");
  Check(Near(m.font_size, 13.0), "font_size in vp");
  Check(Near(m.ascent, 12.0), "negative px ascent normalized to positive vp");
  Check(Near(m.descent, 3.0), "descent converted to vp");
  Check(Near(m.leading, 1.0), "leading converted to vp");
  Check(Near(m.line_height, 16.0) && Near(m.line_height, m.ascent + m.descent + m.leading),
        "natural line_height == ascent + descent + leading");
  Check(Near(m.cap_height, 9.0) && Near(m.x_height, 7.0), "cap_height and x_height in vp");

  // Missing/invalid raw metrics must report valid == false (never fabricate metrics).
  const FontMetrics invalid_zero =
      ohos::BuildFontMetricsFromRawPx(13.0, 0.0, 9.0, 0.0, 0.0, 0.0, phone, false, "");
  Check(!invalid_zero.valid, "zero ascent produces invalid FontMetrics");
  const FontMetrics invalid_nan = ohos::BuildFontMetricsFromRawPx(
      13.0, std::numeric_limits<double>::quiet_NaN(), 9.0, 0.0, 0.0, 0.0, phone, false, "");
  Check(!invalid_nan.valid, "NaN ascent produces invalid FontMetrics");

  // Font family classification and fallback lists.
  Check(ohos::ClassifyFontFamily("") == ohos::GenericFontFamilyKind::SystemSans,
        "empty family classifies as SystemSans");
  Check(ohos::ClassifyFontFamily("system-ui") == ohos::GenericFontFamilyKind::SystemSans,
        "system-ui classifies as SystemSans");
  Check(ohos::ClassifyFontFamily("monospace") == ohos::GenericFontFamilyKind::Monospace,
        "monospace classifies as Monospace");
  Check(ohos::ClassifyFontFamily("serif") == ohos::GenericFontFamilyKind::Serif,
        "serif classifies as Serif");
  Check(ohos::ClassifyFontFamily("HarmonyOS Sans SC") == ohos::GenericFontFamilyKind::Explicit,
        "explicit family classifies as Explicit");
  Check(ohos::BuildFontFamilyList("system-ui").empty(), "SystemSans uses OS default family list");
  Check(!ohos::BuildFontFamilyList("monospace").empty() &&
            ohos::BuildFontFamilyList("monospace").front() == "HarmonyOS Sans Mono",
        "monospace maps to HarmonyOS Sans Mono");
  Check(ohos::BuildFontFamilyList("MissingFont", true).empty(),
        "forced system fallback clears explicit family list");
}

void TestLineSpacingAndHostLifecycle() {
  // Single-line layout is unchanged by inter-line spacing.
  TextLayoutMetrics single{};
  single.source = TextMeasureSource::Native;
  single.size = Size{80.0, 16.0};
  single.line_count = 1;
  single.first_baseline = 12.0;
  single.last_baseline = 12.0;
  ohos::ApplyInterLineSpacing(single, 6.0);
  Check(Near(single.size.height, 16.0) && Near(single.last_baseline, 12.0),
        "single-line height and baseline ignore inter-line spacing");

  // Explicit two-line layout shifts height and last_baseline by line_spacing.
  TextLayoutMetrics two_line{};
  two_line.source = TextMeasureSource::Native;
  two_line.size = Size{110.0, 36.0};
  two_line.line_count = 2;
  two_line.first_baseline = 13.0;
  two_line.last_baseline = 31.0;
  ohos::ApplyInterLineSpacing(two_line, 4.0);
  Check(Near(two_line.size.height, 40.0) && Near(two_line.first_baseline, 13.0) &&
            Near(two_line.last_baseline, 35.0),
        "positive line_spacing expands 2-line height and last_baseline");

  // Negative line_spacing tightens without dropping below first_baseline or 0 height.
  ohos::ApplyInterLineSpacing(two_line, -6.0);
  Check(Near(two_line.size.height, 34.0) && Near(two_line.last_baseline, 29.0),
        "negative line_spacing tightens 2-line height and last_baseline");

  // Negative spacing line-height helper for ArkUI Label.
  Check(Near(ohos::ResolveNegativeSpacingLineHeightVp(18.0, -2.0, 16.0), 18.0),
        "explicit fixed line_height takes precedence");
  Check(Near(ohos::ResolveNegativeSpacingLineHeightVp(0.0, -2.0, 16.0), 14.0),
        "negative line_spacing adjusts natural line height");
  Check(Near(ohos::ResolveNegativeSpacingLineHeightVp(0.0, -50.0, 16.0), 1.0),
        "extreme negative line_spacing clamps line height to >= 1.0");
  Check(Near(ohos::ResolveNegativeSpacingLineHeightVp(0.0, 4.0, 16.0), 0.0),
        "positive line_spacing leaves fixed line height unset");

  // UI host lifecycle transitions: Uninitialized -> Active -> Destroyed -> Active.
  ohos::UiHostLifecycleTracker tracker;
  Check(tracker.Observe(false, 0, false) == ohos::UiHostState::Uninitialized,
        "initial state is Uninitialized");
  Check(tracker.Observe(true, 1, false) == ohos::UiHostState::Uninitialized,
        "initialized without window is Uninitialized for UIContext");
  Check(tracker.Observe(true, 1, true) == ohos::UiHostState::Active,
        "initialized with window is Active");
  Check(tracker.Observe(false, 0, false) == ohos::UiHostState::Destroyed,
        "cleanup transitions host state to Destroyed");
  Check(tracker.Observe(true, 2, true) == ohos::UiHostState::Active,
        "new generation re-activates host");
}

void TestFallbackAndFixture13Pt124Pt() {
  // Invalid embedded NUL input must return TextMeasureSource::Invalid on every platform.
  TextMeasureOptions base{};
  base.font_size = 13.0;
  base.max_width = 124.0;
  const std::string with_nul("abc\0def", 7);
  const TextLayoutMetrics invalid = View::MeasureTextLayout(with_nul, base);
  Check(invalid.source == TextMeasureSource::Invalid && invalid.line_count == 0 &&
            invalid.size.width == 0.0 && invalid.size.height == 0.0,
        "embedded NUL yields TextMeasureSource::Invalid");

  // Explicit 2-line 13 pt / 124 pt fixture via deterministic fallback estimator.
  const std::string two_lines = "Line one 13pt\nLine two 124pt";
  const TextLayoutMetrics fb_two = ViewInternal::Impl::MeasureTextLayoutFallback(two_lines, base);
  Check(fb_two.source == TextMeasureSource::Fallback, "fallback reports Fallback source");
  Check(fb_two.line_count == 2 && !fb_two.truncated, "explicit 2-line fixture produces 2 lines");
  Check(fb_two.size.width > 0.0 && fb_two.size.width <= 124.0, "width stays within 124 pt");
  Check(fb_two.first_baseline > 0.0 && fb_two.last_baseline > fb_two.first_baseline,
        "first_baseline < last_baseline for 2 lines");

  // Fixed line_height + line_spacing.
  TextMeasureOptions fixed_opts = base;
  fixed_opts.line_height = 20.0;
  fixed_opts.line_spacing = 4.0;
  const TextLayoutMetrics fb_fixed =
      ViewInternal::Impl::MeasureTextLayoutFallback(two_lines, fixed_opts);
  Check(Near(fb_fixed.size.height, 44.0) &&
            Near(fb_fixed.last_baseline - fb_fixed.first_baseline, 24.0),
        "fixed line_height=20 + line_spacing=4 yields height=44 and baseline step=24");

  // Positive & negative tracking (clamped non-negative on extreme negative tracking).
  TextMeasureOptions pos_track = base;
  pos_track.max_width = 0.0;
  pos_track.tracking = 2.0;
  TextMeasureOptions neg_track = base;
  neg_track.max_width = 0.0;
  neg_track.tracking = -1.0;
  TextMeasureOptions zero_track = base;
  zero_track.max_width = 0.0;
  const TextLayoutMetrics m_zero = ViewInternal::Impl::MeasureTextLayoutFallback("Tracking", zero_track);
  const TextLayoutMetrics m_pos = ViewInternal::Impl::MeasureTextLayoutFallback("Tracking", pos_track);
  const TextLayoutMetrics m_neg = ViewInternal::Impl::MeasureTextLayoutFallback("Tracking", neg_track);
  Check(m_pos.size.width > m_zero.size.width && m_neg.size.width < m_zero.size.width &&
            m_neg.size.width >= 0.0,
        "positive tracking widens and negative tracking narrows fallback width");

  // Overflowing 13 pt / 124 pt text under Head, Middle, Tail, Clip truncation at line_limit=2.
  const std::string long_text =
      "OpenHarmony ArkUI typography parity verification text exceeding two lines at 124 pt width";
  for (TextTruncationMode mode : {TextTruncationMode::Head, TextTruncationMode::Middle,
                                  TextTruncationMode::Tail, TextTruncationMode::Clip}) {
    TextMeasureOptions trunc = base;
    trunc.line_limit = 2;
    trunc.truncation_mode = mode;
    const TextLayoutMetrics tm = ViewInternal::Impl::MeasureTextLayoutFallback(long_text, trunc);
    Check(tm.source == TextMeasureSource::Fallback && tm.line_count == 2 && tm.truncated &&
              tm.size.width <= 124.0 && tm.last_baseline > tm.first_baseline,
          "13pt/124pt line_limit=2 truncation mode reports 2 lines and truncated=true");
  }
}

}  // namespace

int main() {
  TestUnitConversions();
  TestFontMetricsNormalization();
  TestLineSpacingAndHostLifecycle();
  TestFallbackAndFixture13Pt124Pt();
  std::cout << "PASS: ohos_text_metrics_test (" << g_checks << " checks)" << std::endl;
  return 0;
}
