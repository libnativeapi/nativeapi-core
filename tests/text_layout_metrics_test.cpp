#include "../src/application.h"
#include "../src/view.h"
#include "../src/window.h"

#ifdef NATIVEAPI_TEST_WINUI3
#include "../src/platform/windows/winui3_runtime_windows.h"
#endif

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#endif

#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using nativeapi::Application;
using nativeapi::Color;
using nativeapi::FontMetrics;
using nativeapi::FontMetricsOptions;
using nativeapi::Label;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::TextAlignment;
using nativeapi::TextLayoutMetrics;
using nativeapi::TextLayoutOptions;
using nativeapi::TextRun;
using nativeapi::TextVerticalAlignment;
using nativeapi::View;
using nativeapi::ViewBackend;

namespace {

bool Near(double a, double b, double tol) {
  return std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= tol;
}

const char* BackendName(ViewBackend backend) {
  return backend == ViewBackend::WinUI3 ? "WinUI3" : "Native";
}

void PrintMetrics(const char* tag, const TextLayoutMetrics& m) {
  std::cout << std::fixed << std::setprecision(2) << "  [" << tag << "] backend="
            << BackendName(m.backend) << " scale=" << m.scale_factor
            << " lines=" << m.line_count << " size=(" << m.size.width << "x" << m.size.height
            << ") firstBL=" << m.first_baseline << " lastBL=" << m.last_baseline << " logical=("
            << m.logical_bounds.x << "," << m.logical_bounds.y << "," << m.logical_bounds.width
            << "," << m.logical_bounds.height << ") ink=(" << m.ink_bounds.x << ","
            << m.ink_bounds.y << "," << m.ink_bounds.width << "," << m.ink_bounds.height
            << ") insets=(" << m.content_insets.top << "," << m.content_insets.right << ","
            << m.content_insets.bottom << "," << m.content_insets.left << ") clip=("
            << m.clip_margins.top << "," << m.clip_margins.right << "," << m.clip_margins.bottom
            << "," << m.clip_margins.left << ")" << std::endl;
}

void RunBackendSuite(const char* suite_name, ViewBackend expected_backend, int& failures) {
  auto check = [&](bool ok, const std::string& what) {
    if (!ok) {
      std::cerr << "FAIL [" << suite_name << "]: " << what << std::endl;
      ++failures;
    }
  };

  std::cout << "=== TextLayoutMetrics suite: " << suite_name << " ===" << std::endl;

  // 1. Preserve existing MeasureFontMetrics semantics.
  {
    FontMetricsOptions fm_opts;
    fm_opts.font_family = "system-ui";
    fm_opts.font_size = 13.0;
    const FontMetrics fm = View::MeasureFontMetrics(fm_opts);
    check(fm.valid, "MeasureFontMetrics(13pt) remains valid");
    check(fm.ascent > 0.0 && fm.descent > 0.0, "MeasureFontMetrics ascent/descent > 0");
    check(Near(fm.line_height, fm.ascent + fm.descent + fm.leading, 1e-6),
          "MeasureFontMetrics line_height == ascent + descent + leading");
    std::cout << std::fixed << std::setprecision(2) << "  [FontMetrics 13pt] family=\""
              << fm.resolved_family << "\" ascent=" << fm.ascent << " descent=" << fm.descent
              << " leading=" << fm.leading << " lineHeight=" << fm.line_height << std::endl;
  }

  // 2. Empty inputs and sanitization.
  {
    TextLayoutOptions opts;
    opts.font_size = 13.0;
    const TextLayoutMetrics empty_text = View::MeasureTextLayout("", opts);
    check(empty_text.valid && empty_text.backend == expected_backend && empty_text.line_count == 0 &&
              empty_text.size.width == 0.0 && empty_text.size.height == 0.0 &&
              empty_text.first_baseline == 0.0 && empty_text.last_baseline == 0.0,
          "MeasureTextLayout empty string");

    const TextLayoutMetrics empty_runs = View::MeasureTextRunsLayout({}, opts);
    check(empty_runs.valid && empty_runs.backend == expected_backend && empty_runs.line_count == 0 &&
              empty_runs.size.width == 0.0 && empty_runs.size.height == 0.0,
          "MeasureTextRunsLayout empty vector");

    TextLayoutOptions weird;
    weird.font_size = std::numeric_limits<double>::quiet_NaN();
    weird.font_weight = -50;
    weird.max_width = -100.0;
    weird.line_limit = -3;
    weird.line_height = std::numeric_limits<double>::infinity();
    weird.line_spacing = std::numeric_limits<double>::quiet_NaN();
    weird.tracking = std::numeric_limits<double>::quiet_NaN();
    weird.scale_factor = -2.0;
    const TextLayoutMetrics sanitized = View::MeasureTextLayout("Hgx 18", weird);
    check(sanitized.valid && sanitized.line_count == 1 && sanitized.size.width > 0.0 &&
              sanitized.size.height > 0.0 && sanitized.first_baseline > 0.0 &&
              sanitized.scale_factor > 0.0,
          "MeasureTextLayout sanitizes NaN / negative inputs");
  }

  // 3. Minimal verification 1: fixed-height Label with 13pt "Hgx 18" at Top / Center / Bottom.
  {
    TextLayoutOptions static_opts;
    static_opts.font_family = "system-ui";
    static_opts.font_size = 13.0;
    const TextLayoutMetrics static_m = View::MeasureTextLayout("Hgx 18", static_opts);
    PrintMetrics("Static Hgx 18 13pt", static_m);
    check(static_m.valid && static_m.backend == expected_backend, "static Hgx 18 valid & backend");
    check(static_m.line_count == 1, "static Hgx 18 single line");
    check(static_m.size.width > 0.0 && static_m.size.height > 0.0, "static Hgx 18 positive size");
    check(static_m.first_baseline > 0.0 && static_m.first_baseline < static_m.size.height,
          "static Hgx 18 baseline inside logical line box");
    check(Near(static_m.first_baseline, static_m.last_baseline, 1e-6),
          "single-line first_baseline == last_baseline");
    check(static_m.ink_bounds.width > 0.0 && static_m.ink_bounds.height > 0.0,
          "static Hgx 18 positive glyph ink bounds");
    check(static_m.clip_margins.top >= 0.0 && static_m.clip_margins.right >= 0.0 &&
              static_m.clip_margins.bottom >= 0.0 && static_m.clip_margins.left >= 0.0,
          "clip_margins non-negative");

    auto label = std::make_shared<Label>("Hgx 18");
    check(label->GetBackend() == expected_backend, "Label created on expected backend");
    check(label->GetTextVerticalAlignment() == TextVerticalAlignment::Top,
          "Label vertical alignment defaults to Top");
    label->SetFontSize(13.0);
    label->SetFrame(nativeapi::Rectangle{0.0, 0.0, 200.0, 48.0});

    label->SetTextVerticalAlignment(TextVerticalAlignment::Top);
    const TextLayoutMetrics m_top = label->GetTextLayoutMetrics();
    PrintMetrics("Label Hgx 18 Top (h=48)", m_top);

    label->SetTextVerticalAlignment(TextVerticalAlignment::Center);
    check(label->GetTextVerticalAlignment() == TextVerticalAlignment::Center,
          "Label GetTextVerticalAlignment == Center");
    const TextLayoutMetrics m_center = label->GetTextLayoutMetrics();
    PrintMetrics("Label Hgx 18 Center (h=48)", m_center);

    label->SetTextVerticalAlignment(TextVerticalAlignment::Bottom);
    check(label->GetTextVerticalAlignment() == TextVerticalAlignment::Bottom,
          "Label GetTextVerticalAlignment == Bottom");
    const TextLayoutMetrics m_bottom = label->GetTextLayoutMetrics();
    PrintMetrics("Label Hgx 18 Bottom (h=48)", m_bottom);

    check(m_top.valid && m_center.valid && m_bottom.valid, "Label metrics valid across alignments");
    check(m_top.backend == expected_backend && m_center.backend == expected_backend &&
              m_bottom.backend == expected_backend,
          "Label metrics report actual backend");
    check(m_top.line_count == 1 && m_center.line_count == 1 && m_bottom.line_count == 1,
          "Label Hgx 18 line_count == 1 across alignments");
    check(m_top.first_baseline < m_center.first_baseline &&
              m_center.first_baseline < m_bottom.first_baseline,
          "vertical alignment ordering: Top < Center < Bottom");

    // Baseline relative to logical_bounds.y must be invariant across vertical alignments.
    const double rel_top = m_top.first_baseline - m_top.logical_bounds.y;
    const double rel_center = m_center.first_baseline - m_center.logical_bounds.y;
    const double rel_bottom = m_bottom.first_baseline - m_bottom.logical_bounds.y;
    check(Near(rel_top, rel_center, 0.05) && Near(rel_top, rel_bottom, 0.05),
          "baseline offset relative to logical box invariant across Top/Center/Bottom");
    check(Near(rel_top, static_m.first_baseline, 1.0),
          "Label relative first_baseline agrees with static MeasureTextLayout");

    // Symmetric vertical spacing (within 1 device pixel) and no descender clipping.
    const double d1 = m_center.first_baseline - m_top.first_baseline;
    const double d2 = m_bottom.first_baseline - m_center.first_baseline;
    check(Near(d1, d2, 1.0), "Center sits midway between Top and Bottom without drift");
    check(Near(m_top.logical_bounds.y, m_top.content_insets.top, 0.5),
          "Top aligns logical top with content box top");
    check(Near(m_bottom.logical_bounds.y + m_bottom.logical_bounds.height,
               48.0 - m_bottom.content_insets.bottom, 1.0),
          "Bottom aligns logical bottom with content box bottom");
    check(m_top.ink_bounds.y + m_top.ink_bounds.height <= 48.0 + 1.0 &&
              m_center.ink_bounds.y + m_center.ink_bounds.height <= 48.0 + 1.0 &&
              m_bottom.ink_bounds.y + m_bottom.ink_bounds.height <= 48.0 + 1.0,
          "normal height does not clip descenders in Top/Center/Bottom");

    // Varying container height and font weight: verify exact shift without cumulative drift.
    label->SetFontWeight(700);
    label->SetFrame(nativeapi::Rectangle{0.0, 0.0, 200.0, 48.0});
    label->SetTextVerticalAlignment(TextVerticalAlignment::Center);
    const TextLayoutMetrics c48 = label->GetTextLayoutMetrics();
    label->SetTextVerticalAlignment(TextVerticalAlignment::Bottom);
    const TextLayoutMetrics b48 = label->GetTextLayoutMetrics();

    label->SetFrame(nativeapi::Rectangle{0.0, 0.0, 200.0, 80.0});
    label->SetTextVerticalAlignment(TextVerticalAlignment::Center);
    const TextLayoutMetrics c80 = label->GetTextLayoutMetrics();
    label->SetTextVerticalAlignment(TextVerticalAlignment::Bottom);
    const TextLayoutMetrics b80 = label->GetTextLayoutMetrics();

    check(Near(c80.first_baseline - c48.first_baseline, 16.0, 1.0),
          "Center baseline shifts by +16pt when height grows +32pt (bold 700)");
    check(Near(b80.first_baseline - b48.first_baseline, 32.0, 1.0),
          "Bottom baseline shifts by +32pt when height grows +32pt (bold 700)");
  }

  // 4. Minimal verification 2: Two-line mixed TextRun (11pt regular + 17pt bold + CJK + italic/tracking).
  {
    TextRun r1;
    r1.text = "11pt regular ";
    r1.font_size = 11.0;
    r1.font_weight = 400;

    TextRun r2;
    r2.text = "17pt Bold \xE4\xB8\xAD\xE6\x96\x87\xE6\xB7\xB7\xE6\x8E\x92\n";
    r2.font_size = 17.0;
    r2.font_weight = 700;

    TextRun r3;
    r3.text = "\xE7\xAC\xAC\xE4\xBA\x8C\xE8\xA1\x8C 11pt italic ";
    r3.font_size = 11.0;
    r3.font_weight = 400;
    r3.italic = true;
    r3.tracking = 1.2;

    TextRun r4;
    r4.text = "17pt \xE7\xB2\x97\xE4\xBD\x93 End";
    r4.font_size = 17.0;
    r4.font_weight = 700;

    const std::vector<TextRun> runs = {r1, r2, r3, r4};
    const std::string plain_concat = r1.text + r2.text + r3.text + r4.text;

    TextLayoutOptions wide_opts;
    wide_opts.font_family = "system-ui";
    wide_opts.font_size = 11.0;
    wide_opts.font_weight = 400;
    wide_opts.max_width = 420.0;
    const TextLayoutMetrics rich_wide = View::MeasureTextRunsLayout(runs, wide_opts);
    const TextLayoutMetrics plain_11 = View::MeasureTextLayout(plain_concat, wide_opts);
    PrintMetrics("Rich TextRuns wide (w=420)", rich_wide);
    PrintMetrics("Plain 11pt wide (w=420)", plain_11);

    check(rich_wide.valid && rich_wide.backend == expected_backend, "rich wide valid & backend");
    check(rich_wide.line_count == 2, "rich wide has exactly 2 lines");
    check(rich_wide.first_baseline > 0.0 && rich_wide.last_baseline > rich_wide.first_baseline,
          "rich wide first_baseline < last_baseline");
    check(rich_wide.first_baseline > plain_11.first_baseline + 1.0 &&
              rich_wide.size.height > plain_11.size.height + 2.0,
          "rich TextRun measurement reflects 17pt bold runs rather than 11pt base font");
    check(rich_wide.size.width > plain_11.size.width,
          "rich TextRun width exceeds single 11pt font estimate");

    // Narrow width triggers wrapping (> 2 lines, taller height, lower last_baseline).
    TextLayoutOptions narrow_opts = wide_opts;
    narrow_opts.max_width = 130.0;
    const TextLayoutMetrics rich_narrow = View::MeasureTextRunsLayout(runs, narrow_opts);
    PrintMetrics("Rich TextRuns narrow (w=130)", rich_narrow);
    check(rich_narrow.valid && rich_narrow.line_count > rich_wide.line_count,
          "narrow max_width increases rich TextRun line_count");
    check(rich_narrow.size.height > rich_wide.size.height &&
              rich_narrow.last_baseline > rich_wide.last_baseline,
          "narrow max_width increases rich TextRun height and last_baseline");
    check(rich_narrow.size.width <= 132.0,
          "narrow max_width constrains rich TextRun logical width");

    // Increasing line_spacing widens baseline-to-baseline distance without moving first_baseline.
    TextLayoutOptions spaced_opts = wide_opts;
    spaced_opts.line_spacing = 8.0;
    const TextLayoutMetrics rich_spaced = View::MeasureTextRunsLayout(runs, spaced_opts);
    PrintMetrics("Rich TextRuns spaced (+8pt)", rich_spaced);
    check(rich_spaced.valid && rich_spaced.line_count == 2, "spaced rich runs still 2 lines");
    check(Near(rich_spaced.first_baseline, rich_wide.first_baseline, 1.0),
          "line_spacing preserves first_baseline");
    const double base_span = rich_wide.last_baseline - rich_wide.first_baseline;
    const double spaced_span = rich_spaced.last_baseline - rich_spaced.first_baseline;
    check(spaced_span > base_span + 4.0 && rich_spaced.size.height > rich_wide.size.height + 4.0,
          "line_spacing increases baseline span and total height");

    // line_limit = 1 caps rich layout to 1 line.
    TextLayoutOptions limit1_opts = wide_opts;
    limit1_opts.line_limit = 1;
    const TextLayoutMetrics rich_limit1 = View::MeasureTextRunsLayout(runs, limit1_opts);
    check(rich_limit1.valid && rich_limit1.line_count == 1 &&
              Near(rich_limit1.first_baseline, rich_limit1.last_baseline, 1e-6),
          "rich TextRun line_limit=1 clamps to 1 line");

    // Live Label::SetTextRuns parity with MeasureTextRunsLayout across vertical alignments.
    auto rich_label = std::make_shared<Label>();
    rich_label->SetFontSize(11.0);
    rich_label->SetFontWeight(400);
    rich_label->SetTextRuns(runs);
    rich_label->SetFrame(nativeapi::Rectangle{0.0, 0.0, 420.0, 120.0});

    rich_label->SetTextVerticalAlignment(TextVerticalAlignment::Top);
    const TextLayoutMetrics rl_top = rich_label->GetTextLayoutMetrics();
    rich_label->SetTextVerticalAlignment(TextVerticalAlignment::Center);
    const TextLayoutMetrics rl_center = rich_label->GetTextLayoutMetrics();
    rich_label->SetTextVerticalAlignment(TextVerticalAlignment::Bottom);
    const TextLayoutMetrics rl_bottom = rich_label->GetTextLayoutMetrics();
    PrintMetrics("Rich Label Top (h=120)", rl_top);
    PrintMetrics("Rich Label Bottom (h=120)", rl_bottom);

    check(rl_top.valid && rl_top.line_count == rich_wide.line_count,
          "Rich Label line_count matches MeasureTextRunsLayout");
    check(Near(rl_top.first_baseline - rl_top.logical_bounds.y, rich_wide.first_baseline, 1.0) &&
              Near(rl_top.last_baseline - rl_top.logical_bounds.y, rich_wide.last_baseline, 1.0),
          "Rich Label first/last baselines match MeasureTextRunsLayout");
    check(Near(rl_top.last_baseline - rl_top.first_baseline,
               rl_center.last_baseline - rl_center.first_baseline, 0.5) &&
              Near(rl_top.last_baseline - rl_top.first_baseline,
                   rl_bottom.last_baseline - rl_bottom.first_baseline, 0.5),
          "Rich Label baseline span invariant across Top/Center/Bottom");
    check(rl_top.first_baseline < rl_center.first_baseline &&
              rl_center.first_baseline < rl_bottom.first_baseline,
          "Rich Label vertical alignment ordering Top < Center < Bottom");
  }

  // 5. Border / content_insets awareness on backends that draw label borders.
  {
    auto bordered = std::make_shared<Label>("Hgx 18");
    bordered->SetFontSize(13.0);
    bordered->SetFrame(nativeapi::Rectangle{0.0, 0.0, 180.0, 44.0});
    const TextLayoutMetrics no_border = bordered->GetTextLayoutMetrics();
    bordered->SetBorder(Color::FromRGBA(40, 40, 40, 255), 3.0);
    const TextLayoutMetrics with_border = bordered->GetTextLayoutMetrics();
    check(with_border.valid, "bordered label metrics valid");
    if (with_border.content_insets.top > no_border.content_insets.top) {
      check(Near(with_border.first_baseline - no_border.first_baseline,
                 with_border.content_insets.top - no_border.content_insets.top, 0.5),
            "content_insets shifts first_baseline consistently");
    }
  }

  // 6. Scale factor invariance (no cumulative drift across 1.0 / 1.25 / 1.5 / 2.0).
  {
    TextLayoutOptions s10;
    s10.font_family = "system-ui";
    s10.font_size = 13.0;
    s10.scale_factor = 1.0;
    const TextLayoutMetrics m10 = View::MeasureTextLayout("Hgx 18", s10);
    for (double sc : {1.25, 1.5, 2.0}) {
      TextLayoutOptions sc_opts = s10;
      sc_opts.scale_factor = sc;
      const TextLayoutMetrics ms = View::MeasureTextLayout("Hgx 18", sc_opts);
      check(ms.valid && Near(ms.scale_factor, sc, 1e-6), "scale_factor propagated in metrics");
      check(Near(ms.first_baseline, m10.first_baseline, 2.0) &&
                Near(ms.size.height, m10.size.height, 2.5),
            "logical baseline and line height stay stable across display scale factors");
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  int failures = 0;

#if defined(__linux__) && !defined(__ANDROID__)
  if (!GtkTestInit(&argc, &argv)) {
    return 77;
  }
#else
  (void)argc;
  (void)argv;
#endif

  Application::GetInstance();

  if (!View::IsSupported()) {
    TextLayoutOptions opts;
    opts.font_size = 13.0;
    const TextLayoutMetrics m = View::MeasureTextLayout("Hgx 18", opts);
    if (m.valid) {
      std::cerr << "FAIL: unsupported platform must return valid == false" << std::endl;
      return 1;
    }
    std::cout << "PASS: text_layout_metrics_test (unsupported platform explicitly reports invalid)"
              << std::endl;
    return 0;
  }

#if defined(_WIN32)
  const ViewBackend original_backend = View::GetDefaultBackend();
  // Always test Classic Win32/GDI independently.
  if (View::SetDefaultBackend(ViewBackend::Native)) {
    RunBackendSuite("Windows Classic Win32/GDI", ViewBackend::Native, failures);
  } else {
    std::cerr << "FAIL: could not select ViewBackend::Native on Windows" << std::endl;
    ++failures;
  }
#ifdef NATIVEAPI_TEST_WINUI3
  // Independently test WinUI 3 when enabled in this build.
  if (View::IsBackendSupported(ViewBackend::WinUI3) &&
      View::SetDefaultBackend(ViewBackend::WinUI3)) {
    auto probe = std::make_shared<Label>("probe");
    if (probe->GetBackend() == ViewBackend::WinUI3) {
      RunBackendSuite("Windows WinUI 3", ViewBackend::WinUI3, failures);
    } else {
      std::cout << "SKIP: WinUI 3 runtime unavailable on this host; Win32/GDI suite passed"
                << std::endl;
    }
  }
#endif
  View::SetDefaultBackend(original_backend);
#ifdef NATIVEAPI_TEST_WINUI3
  nativeapi::ShutdownWinUI3();
#endif
#elif defined(__APPLE__)
  RunBackendSuite("macOS AppKit/CoreText", ViewBackend::Native, failures);
#elif defined(__linux__)
  RunBackendSuite("Linux GTK/Pango", ViewBackend::Native, failures);
#else
  RunBackendSuite("Native", ViewBackend::Native, failures);
#endif

  if (failures == 0) {
    std::cout << "PASS: text_layout_metrics_test" << std::endl;
    return 0;
  }
  std::cerr << "FAILED: text_layout_metrics_test (" << failures << " failure(s))" << std::endl;
  return 1;
}
