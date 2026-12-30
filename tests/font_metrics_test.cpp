#include "../src/capi/view_c.h"
#include "../src/view.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <string>

using nativeapi::FontMetrics;
using nativeapi::FontMetricsOptions;
using nativeapi::Size;
using nativeapi::TextMeasureOptions;
using nativeapi::View;

int main() {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  // 1. Default system font at default size.
  {
    FontMetricsOptions opts;
    const FontMetrics m = View::MeasureFontMetrics(opts);
    check(m.valid, "system font metrics valid");
    check(!m.is_fallback, "system font is not fallback");
    check(!m.resolved_family.empty(), "system font resolved_family non-empty");
    check(m.font_size > 0.0, "system font default font_size > 0");
    check(m.ascent > 0.0, "system font ascent > 0");
    check(m.descent > 0.0, "system font descent > 0");
    check(m.leading >= 0.0, "system font leading >= 0");
    check(std::abs(m.line_height - (m.ascent + m.descent + m.leading)) < 1e-6,
          "line_height equals ascent + descent + leading");
    check(m.cap_height >= 0.0 && m.x_height >= 0.0, "cap_height and x_height non-negative");
  }

  // 2. Scaling with font_size and consistency with View::MeasureText.
  {
    FontMetricsOptions opts12;
    opts12.font_family = "system-ui";
    opts12.font_size = 12.0;
    const FontMetrics m12 = View::MeasureFontMetrics(opts12);

    FontMetricsOptions opts24;
    opts24.font_family = "system-ui";
    opts24.font_size = 24.0;
    const FontMetrics m24 = View::MeasureFontMetrics(opts24);

    check(m12.valid && m24.valid, "12pt and 24pt system-ui valid");
    check(!m12.is_fallback && !m24.is_fallback, "system-ui is not fallback");
    check(std::abs(m12.font_size - 12.0) < 1e-3, "12pt effective font_size");
    check(std::abs(m24.font_size - 24.0) < 1e-3, "24pt effective font_size");
    check(m24.ascent > m12.ascent * 1.5, "24pt ascent scales up from 12pt");
    check(m24.descent > m12.descent * 1.5, "24pt descent scales up from 12pt");
    check(m24.line_height > m12.line_height * 1.5, "24pt line_height scales up from 12pt");

    TextMeasureOptions text_opts;
    text_opts.font_family = "system-ui";
    text_opts.font_size = 16.0;
    const Size measured = View::MeasureText("Ag", text_opts);
    FontMetricsOptions m16_opts;
    m16_opts.font_family = "system-ui";
    m16_opts.font_size = 16.0;
    const FontMetrics m16 = View::MeasureFontMetrics(m16_opts);
    check(m16.valid && measured.height > 0.0, "16pt measure text and metrics valid");
    check(std::abs(measured.height - m16.line_height) <= 4.0,
          "measured single-line height aligns with natural line_height");
  }

  // 3. Monospace and serif generic families.
  {
    FontMetricsOptions mono_opts;
    mono_opts.font_family = "monospace";
    mono_opts.font_size = 14.0;
    const FontMetrics mono = View::MeasureFontMetrics(mono_opts);
    check(mono.valid && !mono.is_fallback, "monospace resolves without fallback");
    check(mono.ascent > 0.0 && mono.descent > 0.0, "monospace ascent/descent > 0");
    check(!mono.resolved_family.empty(), "monospace resolved_family non-empty");

    FontMetricsOptions serif_opts;
    serif_opts.font_family = "serif";
    serif_opts.font_size = 14.0;
    const FontMetrics serif = View::MeasureFontMetrics(serif_opts);
    check(serif.valid && !serif.is_fallback, "serif resolves without fallback");
    check(serif.ascent > 0.0 && serif.descent > 0.0, "serif ascent/descent > 0");
  }

  // 4. Explicit installed family on each desktop platform.
#if defined(__APPLE__)
  {
    FontMetricsOptions opts;
    opts.font_family = "Helvetica";
    opts.font_size = 16.0;
    opts.font_weight = 700;
    opts.italic = true;
    const FontMetrics m = View::MeasureFontMetrics(opts);
    check(m.valid, "Helvetica metrics valid on macOS");
    check(!m.is_fallback, "Helvetica is not fallback on macOS");
    check(m.resolved_family == "Helvetica", "Helvetica resolved_family matches");
    check(m.ascent > 0.0 && m.descent > 0.0 && m.cap_height > 0.0 && m.x_height > 0.0,
          "Helvetica metrics positive on macOS");
  }
#elif defined(_WIN32)
  {
    FontMetricsOptions opts;
    opts.font_family = "Segoe UI";
    opts.font_size = 16.0;
    const FontMetrics m = View::MeasureFontMetrics(opts);
    check(m.valid && !m.is_fallback, "Segoe UI resolves without fallback on Windows");
    check(m.ascent > 0.0 && m.descent > 0.0, "Segoe UI metrics positive on Windows");
  }
#endif

  // 5. Non-existent font triggers fallback with is_fallback == true and resolved_family populated.
  {
    FontMetricsOptions missing_opts;
    missing_opts.font_family = "NonExistentNativeApiTestFont_99999";
    missing_opts.font_size = 15.0;
    const FontMetrics m = View::MeasureFontMetrics(missing_opts);
    check(m.valid, "missing font still resolves fallback metrics");
    check(m.is_fallback, "missing font sets is_fallback = true");
    check(!m.resolved_family.empty() &&
              m.resolved_family != "NonExistentNativeApiTestFont_99999",
          "missing font reports actual substituted resolved_family");
    check(m.ascent > 0.0 && m.descent > 0.0, "fallback metrics have positive ascent/descent");
  }

  // 6. Sanitization of non-finite / out-of-range options.
  {
    FontMetricsOptions weird;
    weird.font_size = std::numeric_limits<double>::quiet_NaN();
    weird.font_weight = -100;
    const FontMetrics m = View::MeasureFontMetrics(weird);
    check(m.valid && m.font_size > 0.0 && m.ascent > 0.0,
          "NaN font_size and negative font_weight safely normalized");
  }

  // 7. C ABI smoke check.
  {
    native_font_metrics_options_t c_opts{};
    c_opts.font_family = const_cast<char*>("system-ui");
    c_opts.font_size = 16.0;
    c_opts.font_weight = 400;
    c_opts.italic = false;
    native_font_metrics_t c_res = native_view_measure_font_metrics(c_opts);
    check(c_res.valid, "C ABI native_view_measure_font_metrics valid");
    check(!c_res.is_fallback, "C ABI system-ui not fallback");
    check(c_res.resolved_family != nullptr && std::string(c_res.resolved_family).size() > 0,
          "C ABI resolved_family non-empty");
    check(c_res.ascent > 0.0 && c_res.descent > 0.0, "C ABI ascent/descent > 0");
    check(std::abs(c_res.line_height - (c_res.ascent + c_res.descent + c_res.leading)) < 1e-6,
          "C ABI line_height == ascent + descent + leading");
    native_font_metrics_free(&c_res);
  }

  // 8. LRU cache hit consistency for MeasureFontMetrics and MeasureText.
  {
    FontMetricsOptions cache_opts;
    cache_opts.font_family = "system-ui";
    cache_opts.font_size = 15.0;
    cache_opts.font_weight = 600;
    const FontMetrics first_m = View::MeasureFontMetrics(cache_opts);
    bool font_cache_consistent = first_m.valid;
    for (int i = 0; i < 64; ++i) {
      const FontMetrics m = View::MeasureFontMetrics(cache_opts);
      if (!m.valid || m.resolved_family != first_m.resolved_family ||
          m.is_fallback != first_m.is_fallback || m.ascent != first_m.ascent ||
          m.descent != first_m.descent || m.leading != first_m.leading ||
          m.line_height != first_m.line_height) {
        font_cache_consistent = false;
        break;
      }
    }
    check(font_cache_consistent, "MeasureFontMetrics repeated cache hits return identical metrics");

    TextMeasureOptions text_opts;
    text_opts.font_family = "system-ui";
    text_opts.font_size = 14.0;
    text_opts.max_width = 180.0;
    text_opts.line_spacing = 0.0;
    const Size first_s = View::MeasureText("Cached measurement consistency sample text", text_opts);
    TextMeasureOptions neg_zero_opts = text_opts;
    neg_zero_opts.line_spacing = -0.0;
    neg_zero_opts.tracking = -0.0;
    const Size neg_zero_s =
        View::MeasureText("Cached measurement consistency sample text", neg_zero_opts);
    bool text_cache_consistent = first_s.width > 0.0 && first_s.height > 0.0 &&
                                 first_s.width == neg_zero_s.width &&
                                 first_s.height == neg_zero_s.height;
    for (int i = 0; i < 64 && text_cache_consistent; ++i) {
      const Size s = View::MeasureText("Cached measurement consistency sample text", text_opts);
      if (s.width != first_s.width || s.height != first_s.height) {
        text_cache_consistent = false;
      }
    }
    check(text_cache_consistent, "MeasureText repeated cache hits and -0.0 canonicalization match");

    // Long strings (>4096 bytes) bypass the LRU cache and still measure consistently.
    const std::string long_text(5000, 'a');
    TextMeasureOptions long_opts;
    long_opts.font_size = 14.0;
    long_opts.max_width = 300.0;
    const Size long_a = View::MeasureText(long_text, long_opts);
    const Size long_b = View::MeasureText(long_text, long_opts);
    check(long_a.width > 0.0 && long_a.height > 0.0 && long_a.width == long_b.width &&
              long_a.height == long_b.height,
          "MeasureText long strings bypassing cache remain consistent");
  }

  if (failures == 0) {
    std::cout << "PASS: font_metrics_test" << std::endl;
    return 0;
  }
  std::cerr << "FAILED: font_metrics_test (" << failures << " failure(s))" << std::endl;
  return 1;
}
