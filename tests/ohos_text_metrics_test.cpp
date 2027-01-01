#include "../src/platform/ohos/ohos_text_metrics.h"
#include "../src/view.h"
#include "../src/view_impl.h"
#include "../src/view_layout.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>

using namespace nativeapi;

namespace {

constexpr const char* kEllipsis = "\xE2\x80\xA6";
int g_checks = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << std::endl;
    std::exit(1);
  }
  ++g_checks;
}

bool Near(double a, double b, double eps = 1e-6) {
  return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= eps;
}

bool StartsWith(const std::string& s, const std::string& prefix) {
  return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

bool EndsWith(const std::string& s, const std::string& suffix) {
  return s.size() >= suffix.size() &&
         s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

int CountLines(const std::string& s) {
  if (s.empty()) {
    return 0;
  }
  int lines = 1;
  for (char c : s) {
    if (c == '\n') {
      ++lines;
    }
  }
  return lines;
}

std::string LastLine(const std::string& s) {
  const size_t pos = s.rfind('\n');
  return pos == std::string::npos ? s : s.substr(pos + 1);
}

void TestUnitConversions() {
  // Phone (3x density, 130% font scale) and PC (2x density, 100% font scale).
  const ohos::UnitScale phone = ohos::DeriveUnitScaleFromUiContextRatios(3.0, 3.9);
  Check(Near(phone.density, 3.0) && Near(phone.font_scale, 1.3),
        "phone density=3.0 and font_scale=1.3 derived from vp2px/fp2px");

  const ohos::UnitScale pc = ohos::DeriveUnitScaleFromUiContextRatios(2.0, 2.0);
  Check(Near(pc.density, 2.0) && Near(pc.font_scale, 1.0),
        "PC density=2.0 and font_scale=1.0 derived from vp2px/fp2px");

  // Explicit requested scale_factor overrides density while preserving system font_scale.
  const ohos::UnitScale overridden = ohos::ResolveEffectiveUnitScale(2.5, phone);
  Check(Near(overridden.density, 2.5) && Near(overridden.font_scale, 1.3),
        "valid requested scale_factor overrides density and keeps font_scale");
  const ohos::UnitScale kept = ohos::ResolveEffectiveUnitScale(0.0, phone);
  Check(Near(kept.density, 3.0) && Near(kept.font_scale, 1.3),
        "non-positive requested scale_factor keeps host density");
  const ohos::UnitScale kept_nan =
      ohos::ResolveEffectiveUnitScale(std::numeric_limits<double>::quiet_NaN(), phone);
  Check(Near(kept_nan.density, 3.0) && Near(kept_nan.font_scale, 1.3),
        "NaN requested scale_factor keeps host density");

  // 1 logical pt == 1 vp; px = vp * density; fp = vp / font_scale.
  Check(Near(ohos::LogicalPtToVp(13.0), 13.0) && Near(ohos::VpToLogicalPt(124.0), 124.0),
        "logical pt maps 1:1 to vp");
  Check(Near(ohos::LogicalPtToVp(std::numeric_limits<double>::quiet_NaN()), 0.0) &&
            Near(ohos::VpToLogicalPt(std::numeric_limits<double>::infinity()), 0.0),
        "non-finite pt/vp map safely to 0");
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
  const ohos::UnitScale bad =
      ohos::SanitizeUnitScale(std::numeric_limits<double>::quiet_NaN(), -2.0);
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

  // Positive raw ascender (from OH_Drawing_LineMetrics::ascender) normalizes identically.
  const FontMetrics m_pos = ohos::BuildFontMetricsFromRawPx(
      13.0, /*raw_ascent_px=*/36.0, /*raw_descent_px=*/9.0, /*raw_leading_px=*/3.0,
      /*raw_cap_height_px=*/27.0, /*raw_x_height_px=*/21.0, phone, true, "HarmonyOS Sans");
  Check(m_pos.valid && m_pos.is_fallback && Near(m_pos.ascent, 12.0) &&
            Near(m_pos.line_height, 16.0),
        "positive ascender and explicit fallback flag preserved");

  // Missing/invalid raw metrics must report valid == false (never fabricate metrics).
  const FontMetrics invalid_zero =
      ohos::BuildFontMetricsFromRawPx(13.0, 0.0, 9.0, 0.0, 0.0, 0.0, phone, false, "");
  Check(!invalid_zero.valid && Near(invalid_zero.ascent, 0.0) &&
            Near(invalid_zero.line_height, 0.0),
        "zero ascent produces invalid FontMetrics");
  const FontMetrics invalid_nan = ohos::BuildFontMetricsFromRawPx(
      13.0, std::numeric_limits<double>::quiet_NaN(), 9.0, 0.0, 0.0, 0.0, phone, false, "");
  Check(!invalid_nan.valid, "NaN ascent produces invalid FontMetrics");
  const FontMetrics invalid_size =
      ohos::BuildFontMetricsFromRawPx(0.0, -36.0, 9.0, 0.0, 0.0, 0.0, phone, false, "");
  Check(!invalid_size.valid, "non-positive font_size produces invalid FontMetrics");

  // Font family classification and fallback lists.
  Check(ohos::ClassifyFontFamily("") == ohos::GenericFontFamilyKind::SystemSans,
        "empty family classifies as SystemSans");
  Check(ohos::ClassifyFontFamily("system-ui") == ohos::GenericFontFamilyKind::SystemSans,
        "system-ui classifies as SystemSans");
  Check(ohos::ClassifyFontFamily("sans-serif") == ohos::GenericFontFamilyKind::SystemSans,
        "sans-serif classifies as SystemSans");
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
  Check(!ohos::BuildFontFamilyList("serif").empty() &&
            ohos::BuildFontFamilyList("serif").front() == "HarmonyOS Sans Serif",
        "serif maps to HarmonyOS Sans Serif");
  Check(ohos::BuildFontFamilyList("MissingFont", true).empty(),
        "forced system fallback clears explicit family list");
  Check(ohos::DefaultResolvedFamilyName(ohos::GenericFontFamilyKind::SystemSans) ==
            "HarmonyOS Sans",
        "default system sans family name");
}

void TestHostLifecycleAndProvenance() {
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

  // Explicit distinction of Native vs Fallback vs Invalid across UI host states.
  const std::string with_nul("abc\0def", 7);
  Check(ohos::HasEmbeddedNul(with_nul) && !ohos::HasEmbeddedNul("abc"),
        "HasEmbeddedNul detects embedded NUL");

  for (ohos::UiHostState state :
       {ohos::UiHostState::Uninitialized, ohos::UiHostState::Active,
        ohos::UiHostState::Destroyed}) {
    // Embedded NUL is always Invalid regardless of host state or fallback flag.
    Check(ohos::ClassifyTextMeasureSource(false, true, state, true, true) ==
              ohos::TextMeasureSource::Invalid,
          "invalid input yields Invalid across all host states");
    // OH_Drawing succeeds independently of ArkTS UIContext lifecycle.
    Check(ohos::ClassifyTextMeasureSource(true, true, state, false, true) ==
              ohos::TextMeasureSource::Native,
          "OH_Drawing yields Native across Active/Uninitialized/Destroyed");
    // When both native engines fail: MeasureText allows Fallback; strictly-native APIs yield Invalid.
    Check(ohos::ClassifyTextMeasureSource(true, false, state, false, true) ==
              ohos::TextMeasureSource::Fallback,
          "unavailable native engines yield Fallback when fallback_allowed=true");
    Check(ohos::ClassifyTextMeasureSource(true, false, state, false, false) ==
              ohos::TextMeasureSource::Invalid,
          "unavailable native engines yield Invalid when fallback_allowed=false");
  }

  // ArkUI UIContext MeasureUtils only counts as Native when UI host is Active.
  Check(ohos::ClassifyTextMeasureSource(true, false, ohos::UiHostState::Active, true, true) ==
            ohos::TextMeasureSource::Native,
        "MeasureUtils yields Native when UI host is Active");
  Check(ohos::ClassifyTextMeasureSource(true, false, ohos::UiHostState::Uninitialized, true,
                                        true) == ohos::TextMeasureSource::Fallback,
        "MeasureUtils is ineligible when UI host is Uninitialized (falls back)");
  Check(ohos::ClassifyTextMeasureSource(true, false, ohos::UiHostState::Destroyed, true, false) ==
            ohos::TextMeasureSource::Invalid,
        "MeasureUtils is ineligible when UI host is Destroyed (strict API returns Invalid)");

  // Projections into integration/232 TextLayoutMetrics & TextMetrics never promote Fallback/Invalid.
  ohos::TextLayoutResult native_res{};
  native_res.source = ohos::TextMeasureSource::Native;
  native_res.size = Size{110.0, 36.0};
  native_res.line_count = 2;
  native_res.first_baseline = 13.0;
  native_res.last_baseline = 31.0;
  native_res.is_truncated = true;
  native_res.scale_factor = 3.0;

  const TextLayoutMetrics lm_native = ohos::ToTextLayoutMetrics(native_res);
  Check(lm_native.valid && lm_native.backend == ViewBackend::Native &&
            Near(lm_native.scale_factor, 3.0) && lm_native.line_count == 2 &&
            Near(lm_native.size.width, 110.0) && Near(lm_native.size.height, 36.0) &&
            Near(lm_native.first_baseline, 13.0) && Near(lm_native.last_baseline, 31.0) &&
            Near(lm_native.logical_bounds.x, 0.0) && Near(lm_native.logical_bounds.y, 0.0) &&
            Near(lm_native.logical_bounds.width, 110.0) &&
            Near(lm_native.logical_bounds.height, 36.0),
        "ToTextLayoutMetrics projects Native result cleanly");

  // Container frame horizontal/vertical alignment preserves relative baseline offset.
  const Rectangle box{0.0, 0.0, 124.0, 60.0};
  const TextLayoutMetrics lm_center =
      ohos::ToTextLayoutMetrics(native_res, box, TextAlignment::Center, TextVerticalAlignment::Center);
  Check(lm_center.valid && Near(lm_center.logical_bounds.x, 7.0) &&
            Near(lm_center.logical_bounds.y, 12.0) && Near(lm_center.first_baseline, 25.0) &&
            Near(lm_center.last_baseline, 43.0),
        "ToTextLayoutMetrics centers logical_bounds and baselines inside frame");

  const TextMetrics tm_native = ohos::ToTextMetrics(native_res, 100.0);
  Check(tm_native.valid && tm_native.backend == ViewBackend::Native &&
            tm_native.ink_source == TextInkMetricsSource::Unavailable && !tm_native.has_ink &&
            tm_native.is_truncated && tm_native.line_count == 2 &&
            Near(tm_native.layout_bounds.width, 110.0) &&
            Near(tm_native.layout_bounds.height, 36.0) &&
            Near(tm_native.measured_size.width, 100.0) &&
            Near(tm_native.measured_size.height, 36.0) && Near(tm_native.first_baseline, 13.0) &&
            Near(tm_native.last_baseline, 31.0),
        "ToTextMetrics projects Native result with max_width clamping and Unavailable ink_source");

  ohos::TextLayoutResult fallback_res = native_res;
  fallback_res.source = ohos::TextMeasureSource::Fallback;
  Check(!ohos::ToTextLayoutMetrics(fallback_res).valid && !ohos::ToTextMetrics(fallback_res).valid,
        "Fallback provenance never fabricates valid=true TextLayoutMetrics or TextMetrics");

  ohos::TextLayoutResult invalid_res = native_res;
  invalid_res.source = ohos::TextMeasureSource::Invalid;
  Check(!ohos::ToTextLayoutMetrics(invalid_res).valid && !ohos::ToTextMetrics(invalid_res).valid,
        "Invalid provenance yields valid=false TextLayoutMetrics and TextMetrics");

#if defined(__OHOS__)
  // Live OHOS seam rejects embedded NUL across both strictly-native APIs.
  TextLayoutOptions nul_layout_opts{};
  nul_layout_opts.font_size = 13.0;
  nul_layout_opts.max_width = 124.0;
  Check(!View::MeasureTextLayout(with_nul, nul_layout_opts).valid,
        "OHOS MeasureTextLayout rejects embedded NUL with valid=false");

  TextMeasureOptions nul_measure_opts{};
  nul_measure_opts.font_size = 13.0;
  nul_measure_opts.max_width = 124.0;
  Check(!View::MeasureTextMetrics(with_nul, nul_measure_opts).valid,
        "OHOS MeasureTextMetrics rejects embedded NUL with valid=false");
#endif
}

void TestTrailingCharacterSpacingAndTracking() {
  // Cluster counting ignores CR/LF and keeps combining/CJK clusters intact.
  Check(ohos::CountVisibleClusters("") == 0, "empty string has 0 clusters");
  Check(ohos::CountVisibleClusters("A") == 1, "single char has 1 cluster");
  Check(ohos::CountVisibleClusters("A\nB\r\nC") == 3, "CR/LF excluded from cluster count");
  Check(ohos::CountVisibleClusters("\xE4\xB8\xAD\xE6\x96\x87" "e\xCC\x81") == 3,
        "CJK and combining mark counted as 3 grapheme clusters");

  // Trailing character spacing (末字符间距) math for per-glyph vs inter-character tracking.
  Check(Near(ohos::TrailingCharacterSpacingDeltaVp(2.0, 0), 0.0),
        "empty line has 0 trailing spacing delta");
  Check(Near(ohos::TrailingCharacterSpacingDeltaVp(2.0, 1), 2.0),
        "positive tracking adds +tracking trailing spacing on 1-cluster line");
  Check(Near(ohos::TrailingCharacterSpacingDeltaVp(-1.5, 4), -1.5),
        "negative tracking subtracts |tracking| trailing spacing on multi-cluster line");

  // Stripping trailing spacing recovers pure inter-character width.
  Check(Near(ohos::StripTrailingTrackingFromLineWidthVp(12.0, 2.0, 1), 10.0),
        "stripping +2.0 trailing spacing on 1-char line recovers natural glyph width");
  Check(Near(ohos::StripTrailingTrackingFromLineWidthVp(40.0, 2.0, 4), 38.0),
        "stripping +2.0 trailing spacing on 4-char line keeps 3 inter-char gaps");
  Check(Near(ohos::StripTrailingTrackingFromLineWidthVp(8.5, -1.5, 1), 10.0),
        "stripping -1.5 trailing spacing on 1-char line restores clipped glyph advance");
  Check(Near(ohos::StripTrailingTrackingFromLineWidthVp(26.0, -1.5, 4), 27.5),
        "stripping -1.5 trailing spacing on 4-char line keeps 3 negative inter-char gaps");

  // NormalizeOhDrawingLineWidthVp: preserves +tracking when matching ArkUI Text, always restores -tracking.
  Check(Near(ohos::NormalizeOhDrawingLineWidthVp(40.0, 2.0, 4, true), 40.0),
        "positive tracking preserves ArkUI trailing advance by default");
  Check(Near(ohos::NormalizeOhDrawingLineWidthVp(40.0, 2.0, 4, false), 38.0),
        "positive tracking strips trailing advance when requested");
  Check(Near(ohos::NormalizeOhDrawingLineWidthVp(8.5, -1.5, 1, true), 10.0),
        "negative tracking always restores trailing deduction on 1-char line");
  Check(Near(ohos::NormalizeOhDrawingLineWidthVp(26.0, -1.5, 4, true), 27.5),
        "negative tracking always restores trailing deduction on multi-char line");

  // MeasureTextFallback applies tracking strictly between adjacent characters (0 trailing spacing).
  TextMeasureOptions base{};
  base.font_size = 13.0;
  base.max_width = 0.0;

  TextMeasureOptions pos = base;
  pos.tracking = 2.0;
  TextMeasureOptions neg = base;
  neg.tracking = -1.0;
  TextMeasureOptions extreme_neg = base;
  extreme_neg.tracking = -100.0;

  const Size s1_zero = ViewInternal::Impl::MeasureTextFallback("A", base);
  const Size s1_pos = ViewInternal::Impl::MeasureTextFallback("A", pos);
  const Size s1_neg = ViewInternal::Impl::MeasureTextFallback("A", neg);
  Check(Near(s1_pos.width, s1_zero.width) && Near(s1_neg.width, s1_zero.width),
        "1-char MeasureTextFallback width has zero trailing character spacing under +/- tracking");

  // 8-char "Tracking" has exactly 7 inter-character gaps.
  const Size m_zero = ViewInternal::Impl::MeasureTextFallback("Tracking", base);
  const Size m_pos = ViewInternal::Impl::MeasureTextFallback("Tracking", pos);
  const Size m_neg = ViewInternal::Impl::MeasureTextFallback("Tracking", neg);
  const Size m_ext = ViewInternal::Impl::MeasureTextFallback("Tracking", extreme_neg);
  Check(Near(m_pos.width - m_zero.width, 14.0),
        "positive tracking adds (n-1)*tracking with zero trailing spacing");
  Check(Near(m_zero.width - m_neg.width, 7.0),
        "negative tracking subtracts (n-1)*|tracking| with zero trailing spacing");
  Check(m_ext.width >= 0.0, "extreme negative tracking clamps fallback width >= 0");
}

void TestLineSpacingLineHeightAndRequests() {
  // MakeTextLayoutRequest bridges TextMeasureOptions and TextLayoutOptions cleanly.
  TextMeasureOptions mo{};
  mo.font_family = "monospace";
  mo.font_size = 13.0;
  mo.font_weight = 700;
  mo.italic = true;
  mo.max_width = 124.0;
  mo.line_limit = 2;
  mo.line_spacing = 3.0;
  mo.tracking = -0.5;
  mo.truncation_mode = TextTruncationMode::Middle;
  const ohos::TextLayoutRequest req_from_m = ohos::MakeTextLayoutRequest(mo);
  Check(req_from_m.font_family == "monospace" && Near(req_from_m.font_size, 13.0) &&
            req_from_m.font_weight == 700 && req_from_m.italic &&
            Near(req_from_m.max_width, 124.0) && req_from_m.line_limit == 2 &&
            Near(req_from_m.line_height, 0.0) && Near(req_from_m.line_spacing, 3.0) &&
            Near(req_from_m.tracking, -0.5) &&
            req_from_m.truncation_mode == TextTruncationMode::Middle,
        "MakeTextLayoutRequest(TextMeasureOptions) preserves fields");

  TextLayoutOptions lo{};
  lo.font_size = 13.0;
  lo.max_width = 124.0;
  lo.line_limit = 2;
  lo.line_height = 20.0;
  lo.line_spacing = 4.0;
  lo.scale_factor = 3.0;
  lo.text_alignment = TextAlignment::Center;
  const ohos::TextLayoutRequest req_from_l =
      ohos::MakeTextLayoutRequest(lo, TextTruncationMode::Head);
  Check(Near(req_from_l.line_height, 20.0) && Near(req_from_l.line_spacing, 4.0) &&
            Near(req_from_l.scale_factor, 3.0) &&
            req_from_l.text_alignment == TextAlignment::Center &&
            req_from_l.truncation_mode == TextTruncationMode::Head,
        "MakeTextLayoutRequest(TextLayoutOptions) preserves line_height, scale_factor, alignment");

  const TextMeasureOptions roundtrip = ohos::ToTextMeasureOptions(req_from_m);
  Check(roundtrip.truncation_mode == TextTruncationMode::Middle &&
            Near(roundtrip.tracking, -0.5) && Near(roundtrip.line_spacing, 3.0),
        "ToTextMeasureOptions round-trips request fields");

  // Single-line layout is unchanged by inter-line spacing.
  ohos::TextLayoutResult single{};
  single.source = ohos::TextMeasureSource::Native;
  single.size = Size{80.0, 16.0};
  single.line_count = 1;
  single.first_baseline = 12.0;
  single.last_baseline = 12.0;
  ohos::ApplyInterLineSpacing(single, 6.0);
  Check(Near(single.size.height, 16.0) && Near(single.last_baseline, 12.0),
        "single-line height and baseline ignore inter-line spacing");

  // Explicit two-line layout shifts height and last_baseline by line_spacing on TextLayoutResult.
  ohos::TextLayoutResult two_line{};
  two_line.source = ohos::TextMeasureSource::Native;
  two_line.size = Size{110.0, 36.0};
  two_line.line_count = 2;
  two_line.first_baseline = 13.0;
  two_line.last_baseline = 31.0;
  ohos::ApplyInterLineSpacing(two_line, 4.0);
  Check(Near(two_line.size.height, 40.0) && Near(two_line.first_baseline, 13.0) &&
            Near(two_line.last_baseline, 35.0),
        "positive line_spacing expands 2-line height and last_baseline");

  ohos::ApplyInterLineSpacing(two_line, -6.0);
  Check(Near(two_line.size.height, 34.0) && Near(two_line.last_baseline, 29.0),
        "negative line_spacing tightens 2-line height and last_baseline");

  // ApplyInterLineSpacing on public TextLayoutMetrics updates logical_bounds.height too.
  TextLayoutMetrics pub_lm = ohos::ToTextLayoutMetrics(two_line);
  ohos::ApplyInterLineSpacing(pub_lm, 5.0);
  Check(Near(pub_lm.size.height, 39.0) && Near(pub_lm.logical_bounds.height, 39.0) &&
            Near(pub_lm.last_baseline, 34.0),
        "ApplyInterLineSpacing(TextLayoutMetrics) updates size, logical_bounds, and last_baseline");

  // ApplyInterLineSpacing on public TextMetrics updates layout_bounds, measured_size, last_baseline.
  TextMetrics pub_tm = ohos::ToTextMetrics(two_line);
  ohos::ApplyInterLineSpacing(pub_tm, 5.0);
  Check(Near(pub_tm.layout_bounds.height, 39.0) && Near(pub_tm.measured_size.height, 39.0) &&
            Near(pub_tm.last_baseline, 34.0),
        "ApplyInterLineSpacing(TextMetrics) updates layout_bounds, measured_size, last_baseline");

  // Negative spacing line-height helper for ArkUI Label.
  Check(Near(ohos::ResolveNegativeSpacingLineHeightVp(18.0, -2.0, 16.0), 18.0),
        "explicit fixed line_height takes precedence");
  Check(Near(ohos::ResolveNegativeSpacingLineHeightVp(0.0, -2.0, 16.0), 14.0),
        "negative line_spacing adjusts natural line height");
  Check(Near(ohos::ResolveNegativeSpacingLineHeightVp(0.0, -50.0, 16.0), 1.0),
        "extreme negative line_spacing clamps line height to >= 1.0");
  Check(Near(ohos::ResolveNegativeSpacingLineHeightVp(0.0, 4.0, 16.0), 0.0),
        "positive line_spacing leaves fixed line height unset");
}

void TestFixture13Pt124PtTwoLineAndTruncation() {
  TextMeasureOptions base{};
  base.font_size = 13.0;
  base.max_width = 124.0;

  auto measure_single_13pt = [&](const std::string& line) -> double {
    TextMeasureOptions single = base;
    single.max_width = 0.0;
    single.line_limit = 0;
    return ViewInternal::Impl::MeasureTextFallback(line, single).width;
  };

  // Explicit 2-line 13 pt / 124 pt fixture: exact fit, no spurious ellipsis.
  const std::string two_lines = "Line one 13pt\nLine two 124pt";
  const Size fb_two = ViewInternal::Impl::MeasureTextFallback(two_lines, base);
  Check(fb_two.width > 0.0 && fb_two.width <= 124.0, "explicit 2-line width stays within 124 pt");
  Check(Near(fb_two.height, 2.0 * 13.0 * 1.25),
        "explicit 2-line height equals 2 * natural fallback line height");

  for (TextTruncationMode mode : {TextTruncationMode::Tail, TextTruncationMode::Head,
                                  TextTruncationMode::Middle, TextTruncationMode::None}) {
    const auto fit = TruncateMultilineUtf8(two_lines, 124.0, 2, mode, measure_single_13pt);
    Check(!fit.truncated && fit.text == two_lines,
          "explicit 2-line 13pt/124pt exact fit produces no ellipsis");
  }

  // Positive and negative line_spacing on explicit 2-line 13pt/124pt fixture.
  TextMeasureOptions spaced = base;
  spaced.line_spacing = 4.0;
  const Size fb_spaced = ViewInternal::Impl::MeasureTextFallback(two_lines, spaced);
  Check(Near(fb_spaced.height - fb_two.height, 4.0),
        "2-line positive line_spacing expands height by +4 pt");

  TextMeasureOptions tight = base;
  tight.line_spacing = -2.0;
  const Size fb_tight = ViewInternal::Impl::MeasureTextFallback(two_lines, tight);
  Check(Near(fb_two.height - fb_tight.height, 2.0),
        "2-line negative line_spacing tightens height by -2 pt");

  // Fixed line_height=20 + line_spacing=4 yields height=44 and baseline step=24.
  ohos::TextLayoutResult fixed_two{};
  fixed_two.source = ohos::TextMeasureSource::Native;
  fixed_two.size = Size{fb_two.width, 40.0};
  fixed_two.line_count = 2;
  fixed_two.first_baseline = 15.0;
  fixed_two.last_baseline = 35.0;
  ohos::ApplyInterLineSpacing(fixed_two, 4.0);
  const TextLayoutMetrics lm_fixed = ohos::ToTextLayoutMetrics(fixed_two);
  Check(lm_fixed.valid && Near(lm_fixed.size.height, 44.0) &&
            Near(lm_fixed.last_baseline - lm_fixed.first_baseline, 24.0),
        "fixed line_height=20 + line_spacing=4 yields height=44 and baseline step=24");

  // Overflowing 13 pt / 124 pt text under Tail, Head, Middle, None truncation at line_limit=2.
  const std::string long_text =
      "OpenHarmony ArkUI typography parity verification text exceeding two lines at 124 pt width";
  const Size fb_unbounded = ViewInternal::Impl::MeasureTextFallback(long_text, base);
  Check(fb_unbounded.height > fb_two.height,
        "overflowing 13pt/124pt fixture wraps past 2 lines when unlimited");

  for (TextTruncationMode mode : {TextTruncationMode::Tail, TextTruncationMode::Head,
                                  TextTruncationMode::Middle, TextTruncationMode::None}) {
    TextMeasureOptions trunc = base;
    trunc.line_limit = 2;
    trunc.truncation_mode = mode;
    const Size fb_trunc = ViewInternal::Impl::MeasureTextFallback(long_text, trunc);
    Check(fb_trunc.width > 0.0 && fb_trunc.width <= 124.001 && Near(fb_trunc.height, fb_two.height),
          "13pt/124pt line_limit=2 fallback stays bounded to 2 lines within 124 pt");

    const auto tr = TruncateMultilineUtf8(long_text, 124.0, 2, mode, measure_single_13pt);
    const std::string last = LastLine(tr.text);
    Check(tr.truncated && CountLines(tr.text) == 2 && measure_single_13pt(last) <= 124.001,
          "13pt/124pt line_limit=2 produces 2 truncated lines within 124 pt");
    if (mode == TextTruncationMode::Tail) {
      Check(EndsWith(last, kEllipsis), "Tail truncation places ellipsis at end of line 2");
    } else if (mode == TextTruncationMode::Head) {
      Check(StartsWith(last, kEllipsis), "Head truncation places ellipsis at start of line 2");
    } else if (mode == TextTruncationMode::Middle) {
      const size_t ell = last.find(kEllipsis);
      Check(ell != std::string::npos && ell > 0 && ell + std::string(kEllipsis).size() < last.size(),
            "Middle truncation places ellipsis inside line 2");
    } else {
      Check(tr.text.find(kEllipsis) == std::string::npos,
            "None truncation clips at line 2 without ellipsis");
    }
  }
}

}  // namespace

int main() {
  TestUnitConversions();
  TestFontMetricsNormalization();
  TestHostLifecycleAndProvenance();
  TestTrailingCharacterSpacingAndTracking();
  TestLineSpacingLineHeightAndRequests();
  TestFixture13Pt124PtTwoLineAndTruncation();
  std::cout << "PASS: ohos_text_metrics_test (" << g_checks << " checks)" << std::endl;
  return 0;
}
