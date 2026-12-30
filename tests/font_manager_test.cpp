#include "../src/font_manager.h"
#include "../src/view.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

using nativeapi::FontFaceInfo;
using nativeapi::FontFallbackGranularity;
using nativeapi::FontFamilyCapabilities;
using nativeapi::FontFamilyInfo;
using nativeapi::FontListChangedEvent;
using nativeapi::FontManager;
using nativeapi::FontMatchOptions;
using nativeapi::FontMatchResult;
using nativeapi::FontMatchStatus;
using nativeapi::FontMetrics;
using nativeapi::FontMetricsOptions;
using nativeapi::FontWeightMatchingMode;
using nativeapi::Label;
using nativeapi::Size;
using nativeapi::TextMeasureOptions;
using nativeapi::View;
using nativeapi::ViewBackend;

namespace {

std::string ToLower(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (unsigned char c : s) {
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

const char* GranularityName(FontFallbackGranularity g) {
  switch (g) {
    case FontFallbackGranularity::Family:
      return "Family";
    case FontFallbackGranularity::Face:
      return "Face";
    case FontFallbackGranularity::GlyphRun:
      return "GlyphRun";
    case FontFallbackGranularity::Unavailable:
    default:
      return "Unavailable";
  }
}

const char* WeightModeName(FontWeightMatchingMode m) {
  switch (m) {
    case FontWeightMatchingMode::DiscreteFaces:
      return "DiscreteFaces";
    case FontWeightMatchingMode::VariableAxis:
      return "VariableAxis";
    case FontWeightMatchingMode::Unavailable:
    default:
      return "Unavailable";
  }
}

void VerifyBackendFontMatching(FontManager& fm,
                               const std::string& label,
                               const std::string& expected_backend_prefix,
                               bool check_gdi_monotonic_and_faces,
                               int& failures) {
  auto check = [&](bool ok, const std::string& what) {
    if (!ok) {
      std::cerr << "FAIL [" << label << "]: " << what << std::endl;
      ++failures;
    }
  };

  constexpr int kWeights[9] = {100, 200, 300, 400, 500, 600, 700, 800, 900};
  const std::string sample_ascii = "Sample";

  std::cout << "\n=== 9-Weight Font Match Table (" << label << ", 13 pt, \"system-ui\") ===\n";
  std::cout << "req_w | backend | resolved_family | resolved_face | ps_name | res_w | var | "
               "approx | fb | w13 | w14\n";

  for (int w : kWeights) {
    FontMatchOptions req;
    req.font_family = "system-ui";
    req.font_size = 13.0;
    req.font_weight = w;
    req.italic = false;
    req.sample_text = sample_ascii;

    const FontMatchResult match = fm.ResolveFont(req);
    FontMetricsOptions mopts;
    mopts.font_family = "system-ui";
    mopts.font_size = 13.0;
    mopts.font_weight = w;
    mopts.italic = false;
    const FontMetrics metrics = View::MeasureFontMetrics(mopts);

    TextMeasureOptions t13;
    t13.font_family = "system-ui";
    t13.font_size = 13.0;
    t13.font_weight = w;
    const Size s13 = View::MeasureText(sample_ascii, t13);

    TextMeasureOptions t14 = t13;
    t14.font_size = 14.0;
    const Size s14 = View::MeasureText(sample_ascii, t14);

    std::cout << w << " | " << match.backend << " | " << match.resolved_family << " | "
              << match.resolved_face << " | " << match.postscript_name << " | "
              << match.resolved_weight << " | " << (match.is_variable_font ? "Y" : "N") << " | "
              << (match.is_weight_approximated ? "Y" : "N") << " | "
              << (match.is_fallback ? "Y" : "N") << " | " << s13.width << " | " << s14.width
              << "\n";

    check(match.status == FontMatchStatus::Resolved && match.is_available,
          "system-ui weight " + std::to_string(w) + " resolves natively");
    check(match.backend.rfind(expected_backend_prefix, 0) == 0,
          "backend prefix matches expected (" + match.backend + ")");
    check(match.requested_family == "system-ui", "requested_family preserved");
    check(match.requested_weight == w, "requested_weight preserved");
    check(!match.requested_italic && !match.resolved_italic, "upright italic flags false");
    check(!match.resolved_family.empty(), "resolved_family non-empty");
    check(!match.resolved_face.empty(), "resolved_face non-empty");
    // The OpenType wght axis spans 1..1000. SF UltraLight can resolve below 100.
    check(match.resolved_weight >= 1 && match.resolved_weight <= 1000,
          "resolved_weight in valid OpenType range");
    check(std::abs(match.font_size - 13.0) < 1e-3, "effective font_size is 13pt");
    check(!match.is_family_fallback, "system-ui is not family fallback");
    check(!match.is_glyph_fallback, "ASCII sample triggers no missing-glyph fallback");
    check(match.fallback_granularity != FontFallbackGranularity::Unavailable,
          "fallback_granularity reported");

    // Cross-check consistency with View::MeasureFontMetrics().
    check(metrics.valid, "MeasureFontMetrics valid for weight " + std::to_string(w));
    check(ToLower(metrics.resolved_family) == ToLower(match.resolved_family),
          "ResolveFont and MeasureFontMetrics resolve identical family (" +
              match.resolved_family + " vs " + metrics.resolved_family + ")");
    check(metrics.is_fallback == match.is_family_fallback,
          "MeasureFontMetrics.is_fallback matches ResolveFont.is_family_fallback");

    // Verify measurement produces positive sizes and no 13 -> 14 pt width inversion.
    check(s13.width > 0.0 && s13.height > 0.0 && s14.width > 0.0 && s14.height > 0.0,
          "MeasureText 13pt/14pt positive for weight " + std::to_string(w));
    if (check_gdi_monotonic_and_faces) {
      check(s14.width >= s13.width,
            "Win32/GDI 13 -> 14 pt width must not invert (weight " + std::to_string(w) + ": " +
                std::to_string(s13.width) + " -> " + std::to_string(s14.width) + ")");
      check(s14.height >= s13.height,
            "Win32/GDI 13 -> 14 pt height must not invert (weight " + std::to_string(w) + ")");
    }
  }

  // Capabilities & face enumeration for system-ui and monospace.
  const FontFamilyCapabilities sys_caps = fm.GetFamilyCapabilities("system-ui");
  std::cout << "Capabilities(system-ui): resolved=" << sys_caps.resolved_family
            << ", mode=" << WeightModeName(sys_caps.weight_matching_mode)
            << ", variable=" << (sys_caps.is_variable_weight ? "true" : "false")
            << ", range=[" << sys_caps.min_weight << ", " << sys_caps.max_weight << "]"
            << ", italic=" << (sys_caps.supports_italic ? "true" : "false")
            << ", granularity=" << GranularityName(sys_caps.fallback_granularity)
            << ", faces=" << sys_caps.face_count << "\n";

  check(sys_caps.is_available, "GetFamilyCapabilities(system-ui) is available");
  check(!sys_caps.resolved_family.empty(), "sys_caps.resolved_family non-empty");
  check(sys_caps.weight_matching_mode != FontWeightMatchingMode::Unavailable,
        "sys_caps.weight_matching_mode reported");
  check(sys_caps.min_weight >= 1 && sys_caps.max_weight >= sys_caps.min_weight &&
            sys_caps.max_weight <= 1000,
        "sys_caps weight range valid");
  check(sys_caps.face_count > 0 && sys_caps.face_names.size() == sys_caps.face_count,
        "sys_caps face_count matches face_names");
  check(sys_caps.fallback_granularity != FontFallbackGranularity::Unavailable,
        "sys_caps fallback_granularity reported");

  for (size_t i = 0; i < sys_caps.face_count; ++i) {
    const FontFaceInfo face = fm.GetFamilyFaceAt("system-ui", i);
    check(face.is_available, "GetFamilyFaceAt valid for index " + std::to_string(i));
    check(!face.family_name.empty() && !face.face_name.empty(), "face family/name non-empty");
    check(face.weight > 0 && face.min_weight <= face.max_weight, "face weight range valid");
  }
  const FontFaceInfo oob_face = fm.GetFamilyFaceAt("system-ui", sys_caps.face_count + 5);
  check(!oob_face.is_available, "GetFamilyFaceAt out-of-range returns unavailable");

  // Missing explicit font: ResolveFont falls back cleanly and matches View::MeasureFontMetrics &
  // View::MeasureText; GetFamilyCapabilities reports unavailable.
  const std::string missing_name = "NonExistentNativeApiFontFamily_99999";
  FontMatchOptions missing_req;
  missing_req.font_family = missing_name;
  missing_req.font_size = 14.0;
  missing_req.font_weight = 400;
  const FontMatchResult missing_match = fm.ResolveFont(missing_req);
  FontMetricsOptions missing_mopts;
  missing_mopts.font_family = missing_name;
  missing_mopts.font_size = 14.0;
  missing_mopts.font_weight = 400;
  const FontMetrics missing_metrics = View::MeasureFontMetrics(missing_mopts);

  check(missing_match.is_available, "missing font still resolves to fallback face");
  check(missing_match.is_family_fallback && missing_match.is_fallback,
        "missing font sets is_family_fallback and is_fallback");
  check(ToLower(missing_match.resolved_family) != ToLower(missing_name),
        "missing font resolved_family differs from missing request");
  check(missing_metrics.valid && missing_metrics.is_fallback,
        "MeasureFontMetrics reports fallback for missing font");
  check(ToLower(missing_metrics.resolved_family) == ToLower(missing_match.resolved_family),
        "missing font resolves identical fallback family across ResolveFont and MeasureFontMetrics");

  TextMeasureOptions missing_text_opts;
  missing_text_opts.font_family = missing_name;
  missing_text_opts.font_size = 14.0;
  missing_text_opts.font_weight = 400;
  TextMeasureOptions default_text_opts;
  default_text_opts.font_family = "";
  default_text_opts.font_size = 14.0;
  default_text_opts.font_weight = 400;
  const Size missing_measured = View::MeasureText("Fallback Parity Check", missing_text_opts);
  const Size default_measured = View::MeasureText("Fallback Parity Check", default_text_opts);
  check(std::abs(missing_measured.width - default_measured.width) <= 1.0 &&
            std::abs(missing_measured.height - default_measured.height) <= 1.0,
        "missing font MeasureText matches default system font fallback measurement");

  const FontFamilyCapabilities missing_caps = fm.GetFamilyCapabilities(missing_name);
  check(!missing_caps.is_available && missing_caps.face_count == 0,
        "GetFamilyCapabilities returns unavailable for missing explicit family");
  check(!fm.GetFamilyFaceAt(missing_name, 0).is_available,
        "GetFamilyFaceAt returns unavailable for missing explicit family");

  // Regular vs italic consistency across ResolveFont, MeasureFontMetrics, and MeasureText.
  {
    FontMatchOptions reg_req;
    reg_req.font_family = "system-ui";
    reg_req.font_size = 14.0;
    reg_req.font_weight = 400;
    reg_req.italic = false;
    FontMatchOptions ital_req = reg_req;
    ital_req.italic = true;

    const FontMatchResult reg_match = fm.ResolveFont(reg_req);
    const FontMatchResult ital_match = fm.ResolveFont(ital_req);
    check(reg_match.is_available && !reg_match.resolved_italic, "regular resolves upright");
    check(ital_match.is_available && ital_match.requested_italic && ital_match.resolved_italic,
          "italic request resolves italic (native or synthetic)");

    FontMetricsOptions ital_mopts;
    ital_mopts.font_family = "system-ui";
    ital_mopts.font_size = 14.0;
    ital_mopts.font_weight = 400;
    ital_mopts.italic = true;
    const FontMetrics ital_metrics = View::MeasureFontMetrics(ital_mopts);
    check(ital_metrics.valid &&
              ToLower(ital_metrics.resolved_family) == ToLower(ital_match.resolved_family),
          "italic MeasureFontMetrics matches ResolveFont family");
  }

  // Truncation (line_limit = 1) vs multi-line measurement consistency for system, custom, missing,
  // and italic requests.
  {
    const std::string multiline = "First line of typography text\nSecond line\nThird line";
    const std::vector<std::pair<std::string, bool>> cases = {
        {"system-ui", false},
        {"monospace", false},
        {"system-ui", true},
        {missing_name, false},
    };
    for (const auto& [fam, is_italic] : cases) {
      TextMeasureOptions full_opts;
      full_opts.font_family = fam;
      full_opts.font_size = 13.0;
      full_opts.font_weight = 400;
      full_opts.italic = is_italic;
      full_opts.max_width = 240.0;
      const Size full_sz = View::MeasureText(multiline, full_opts);

      TextMeasureOptions trunc_opts = full_opts;
      trunc_opts.line_limit = 1;
      const Size trunc_sz = View::MeasureText(multiline, trunc_opts);

      check(full_sz.width > 0.0 && trunc_sz.width > 0.0 && trunc_sz.height > 0.0 &&
                trunc_sz.height < full_sz.height,
            "line_limit=1 truncates height below unconstrained multiline for family=" + fam);
    }
  }

  // Missing-glyph fallback detection on monospace font with mixed Latin + CJK + Emoji text.
  {
    FontMatchOptions glyph_req;
    glyph_req.font_family = "monospace";
    glyph_req.font_size = 13.0;
    glyph_req.font_weight = 400;
    // UTF-8: "Hello 世界 😀"
    glyph_req.sample_text = "Hello \xE4\xB8\x96\xE7\x95\x8C \xF0\x9F\x98\x80";
    const FontMatchResult glyph_match = fm.ResolveFont(glyph_req);
    check(glyph_match.is_available, "monospace mixed-script ResolveFont succeeds");
    if (glyph_match.fallback_granularity == FontFallbackGranularity::GlyphRun) {
      check(glyph_match.is_glyph_fallback && glyph_match.is_fallback,
            "mixed Latin/CJK/Emoji on monospace reports is_glyph_fallback=true");
      check(!glyph_match.glyph_fallback_families.empty(),
            "glyph_fallback_families populated for missing glyphs");
    }
  }

#if defined(__APPLE__)
  {
    // Custom installed font: Helvetica and Menlo.
    FontMatchOptions helv_req;
    helv_req.font_family = "Helvetica";
    helv_req.font_size = 14.0;
    helv_req.font_weight = 700;
    helv_req.italic = true;
    const FontMatchResult helv = fm.ResolveFont(helv_req);
    check(helv.is_available && !helv.is_family_fallback, "Helvetica resolves without family fallback");
    check(helv.resolved_family == "Helvetica", "Helvetica resolved_family matches");
    check(helv.resolved_weight == 700 && helv.resolved_italic && !helv.is_synthetic_italic,
          "Helvetica Bold Oblique resolves natively on macOS");

    FontMatchOptions menlo_mid;
    menlo_mid.font_family = "Menlo";
    menlo_mid.font_size = 13.0;
    menlo_mid.font_weight = 500;
    const FontMatchResult menlo = fm.ResolveFont(menlo_mid);
    check(menlo.is_available && !menlo.is_family_fallback && menlo.resolved_family == "Menlo",
          "Menlo resolves natively on macOS");
    check(menlo.is_weight_approximated && menlo.resolved_weight != 500,
          "Menlo weight 500 explicitly reports weight approximation");
  }
#elif defined(_WIN32)
  {
    // Custom installed font: Segoe UI and Consolas.
    const FontFamilyCapabilities segoe_caps = fm.GetFamilyCapabilities("Segoe UI");
    check(segoe_caps.is_available, "Segoe UI capabilities available on Windows");

    std::set<std::pair<std::string, int>> distinct_segoe_faces;
    for (int w : kWeights) {
      FontMatchOptions req;
      req.font_family = "Segoe UI";
      req.font_size = 13.0;
      req.font_weight = w;
      const FontMatchResult r = fm.ResolveFont(req);
      check(r.is_available && !r.is_family_fallback,
            "Segoe UI weight " + std::to_string(w) + " resolves without family fallback");
      distinct_segoe_faces.emplace(r.resolved_face, r.resolved_weight);

      if (check_gdi_monotonic_and_faces) {
        TextMeasureOptions t13;
        t13.font_family = "Segoe UI";
        t13.font_size = 13.0;
        t13.font_weight = w;
        TextMeasureOptions t14 = t13;
        t14.font_size = 14.0;
        const Size s13 = View::MeasureText("Typography 123", t13);
        const Size s14 = View::MeasureText("Typography 123", t14);
        check(s14.width >= s13.width,
              "Win32/GDI Segoe UI 13 -> 14 pt width non-inverting at weight " +
                  std::to_string(w));
      }
    }
    if (check_gdi_monotonic_and_faces) {
      // Standard Windows installs Light (300), Regular (400), Semibold (600),
      // Bold (700), and Black (900) for Segoe UI; DirectWrite->GDI ConvertFontToLOGFONT
      // must expose at least 4 distinct faces rather than collapsing to 400/700.
      std::set<int> installed_upright_weights;
      for (size_t i = 0; i < segoe_caps.face_count; ++i) {
        const FontFaceInfo f = fm.GetFamilyFaceAt("Segoe UI", i);
        if (f.is_available && !f.italic && f.weight >= 100 && f.weight <= 900) {
          installed_upright_weights.insert(f.weight);
        }
      }
      const size_t expected_min = std::min<size_t>(installed_upright_weights.size(), 4);
      check(distinct_segoe_faces.size() >= expected_min,
            "Win32/GDI Segoe UI hits distinct typographic weight faces (got " +
                std::to_string(distinct_segoe_faces.size()) + ", expected >= " +
                std::to_string(expected_min) + ")");
    }

    // Consolas only has Regular (400) and Bold (700): weight 600 should flag approximation.
    FontMatchOptions consolas_req;
    consolas_req.font_family = "Consolas";
    consolas_req.font_size = 13.0;
    consolas_req.font_weight = 600;
    const FontMatchResult consolas = fm.ResolveFont(consolas_req);
    check(consolas.is_available && !consolas.is_family_fallback &&
              ToLower(consolas.resolved_family) == "consolas",
          "Consolas resolves natively on Windows");
    check(consolas.is_weight_approximated,
          "Consolas weight 600 reports weight approximation");
  }
#endif

  // Sanitization of non-finite / out-of-range FontMatchOptions.
  {
    FontMatchOptions weird;
    weird.font_family = "system-ui";
    weird.font_size = std::numeric_limits<double>::quiet_NaN();
    weird.font_weight = -250;
    const FontMatchResult r = fm.ResolveFont(weird);
    check(r.is_available && r.font_size > 0.0 && r.requested_weight == 400,
          "NaN font_size and negative font_weight safely normalized in ResolveFont");
  }
}

}  // namespace

int main() {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  check(FontManager::IsSupported(), "FontManager::IsSupported() is true on desktop");
  check(FontManager::IsFontMatchingSupported(),
        "FontManager::IsFontMatchingSupported() is true on desktop");

  FontManager& fm = FontManager::GetInstance();
  const std::vector<std::string> families = fm.GetFamilies();
  check(!families.empty(), "enumerated font families list is non-empty");

  // Deduplication check: no case-insensitive duplicate family names across weights.
  std::unordered_set<std::string> seen;
  bool has_duplicates = false;
  for (const auto& name : families) {
    check(!name.empty(), "family name is non-empty");
    const std::string key = ToLower(name);
    if (!seen.insert(key).second) {
      has_duplicates = true;
    }
  }
  check(!has_duplicates, "no duplicate font families across weights/styles");

  // Display names map aligns 1:1 with GetFamilies().
  const std::map<std::string, std::string> display_map = fm.GetFamilyDisplayNames();
  check(display_map.size() == families.size(),
        "GetFamilyDisplayNames() has one entry per enumerated family");

  // Look up a known family and confirm it can be passed directly to View::MeasureText().
  const std::string& first_family = families.front();
  check(fm.HasFamily(first_family), "HasFamily returns true for enumerated family");
  const FontFamilyInfo info = fm.GetFamilyInfo(first_family);
  check(info.is_available, "GetFamilyInfo.is_available is true");
  check(info.name == first_family, "GetFamilyInfo.name matches canonical renderable name");
  check(!info.display_name.empty(), "GetFamilyInfo.display_name is non-empty");

  // Case-insensitive lookup works.
  check(fm.HasFamily(ToLower(first_family)), "HasFamily supports case-insensitive lookup");

  TextMeasureOptions measure_opts;
  measure_opts.font_family = info.name;
  measure_opts.font_size = 14.0;
  const Size measured = View::MeasureText("Hello Typography", measure_opts);
  check(measured.width > 0.0 && measured.height > 0.0,
        "canonical family name renders/measures via View::MeasureText");

#if defined(__APPLE__)
  check(fm.HasFamily("Helvetica"), "macOS enumerates Helvetica");
  const FontFamilyInfo menlo = fm.GetFamilyInfo("Menlo");
  check(menlo.is_available && menlo.is_monospace, "macOS marks Menlo as available monospace");
#endif

  // Missing / removed font family semantics.
  check(!fm.HasFamily("NonExistentNativeApiFontFamily_99999"),
        "HasFamily returns false for missing/removed family");
  const FontFamilyInfo missing = fm.GetFamilyInfo("NonExistentNativeApiFontFamily_99999");
  check(!missing.is_available && missing.name.empty() && missing.display_name.empty(),
        "GetFamilyInfo returns unavailable info for missing/removed family");
  check(!fm.HasFamily(""), "HasFamily returns false for empty string");

  // Per-backend font matching, capabilities, fallback, and measurement parity regressions.
#if defined(_WIN32)
  {
    const ViewBackend initial_backend = View::GetDefaultBackend();
    // Always verify classic Win32/GDI independently (including 13 -> 14 pt monotonicity
    // and multi-weight face selection).
    check(View::SetDefaultBackend(ViewBackend::Native),
          "switch to ViewBackend::Native for classic Win32/GDI verification");
    VerifyBackendFontMatching(fm, "Classic Win32/GDI", "Win32/GDI",
                              /*check_gdi_monotonic_and_faces=*/true, failures);

    // Control rendering parity check on Win32 Label.
    {
      auto lbl = std::make_shared<Label>("Typography 123");
      lbl->SetFontFamily(std::string("Segoe UI"));
      lbl->SetFontSize(13.0);
      lbl->SetFontWeight(600);
      const Size intrinsic13 = lbl->GetIntrinsicSize();
      lbl->SetFontSize(14.0);
      const Size intrinsic14 = lbl->GetIntrinsicSize();
      check(intrinsic13.width > 0.0 && intrinsic13.height > 0.0,
            "Win32 Label intrinsic size positive at 13pt");
      check(intrinsic14.width >= intrinsic13.width,
            "Win32 Label intrinsic width non-inverting from 13pt to 14pt");
    }

    // Independently verify WinUI 3 when compiled with NATIVEAPI_ENABLE_WINUI3.
    if (View::IsBackendSupported(ViewBackend::WinUI3)) {
      check(View::SetDefaultBackend(ViewBackend::WinUI3),
            "switch to ViewBackend::WinUI3 for independent WinUI 3 verification");
      VerifyBackendFontMatching(fm, "WinUI 3", "DirectWrite/WinUI3",
                                /*check_gdi_monotonic_and_faces=*/false, failures);
    }

    View::SetDefaultBackend(initial_backend);
  }
#elif defined(__APPLE__)
  VerifyBackendFontMatching(fm, "macOS CoreText", "CoreText",
                            /*check_gdi_monotonic_and_faces=*/false, failures);
#else
  VerifyBackendFontMatching(fm, "Linux Pango/GTK", "Pango/",
                            /*check_gdi_monotonic_and_faces=*/false, failures);
  // Query an intermediate instance, not just the named faces. On older
  // PangoFc this would abort in pango_fc_font_map_get_face.
  for (const char* family : {"Ubuntu Sans", "Ubuntu", "Inter", "Roboto Flex"}) {
    const auto caps = fm.GetFamilyCapabilities(family);
    if (!caps.is_available || !caps.is_variable_weight ||
        caps.min_weight > 750 || caps.max_weight < 750) continue;
    FontMatchOptions request;
    request.font_family = family;
    request.font_size = 13;
    request.font_weight = 750;
    const auto match = fm.ResolveFont(request);
    check(match.is_available && match.is_variable_font && !match.is_family_fallback &&
              std::abs(match.resolved_weight - request.font_weight) <= 1,
          "Non-named variable font instance resolves without a static face");
    break;
  }
#endif

  // Listener subscribe/unsubscribe lifecycle + Refresh() cache invalidation.
  std::atomic<int> change_events{0};
  const size_t listener_id =
      fm.AddListener<FontListChangedEvent>([&](const FontListChangedEvent&) {
        change_events.fetch_add(1);
      });
  check(listener_id != 0, "AddListener returns non-zero id");
  check(fm.Refresh(), "Refresh succeeds while listening");
  {
    FontMatchOptions post_refresh;
    post_refresh.font_family = "system-ui";
    post_refresh.font_size = 13.0;
    post_refresh.font_weight = 600;
    const FontMatchResult r = fm.ResolveFont(post_refresh);
    const FontFamilyCapabilities caps = fm.GetFamilyCapabilities("system-ui");
    check(r.is_available && caps.is_available,
          "ResolveFont and GetFamilyCapabilities succeed after Refresh cache invalidation");
  }
  fm.RemoveListener(listener_id);
  check(fm.GetTotalListenerCount() == 0, "listener removed cleanly");
  check(fm.Refresh(), "Refresh succeeds after unsubscribing");
  check(change_events.load() == 0, "no spurious FontListChangedEvent when font list unchanged");

  if (failures == 0) {
    std::cout << "PASS: font_manager_test" << std::endl;
    return 0;
  }
  std::cerr << "FAILED: font_manager_test (" << failures << " failure(s))" << std::endl;
  return 1;
}
