#include "../src/canvas_view.h"

#if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
#include "gtk_test_compat.h"
#endif

#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <vector>

using nativeapi::CanvasStrokeStyle;
using nativeapi::CanvasView;
using nativeapi::Color;
using nativeapi::PathCommand;
using nativeapi::StrokeDash;
using nativeapi::StrokeLineCap;
using nativeapi::StrokeLineJoin;

namespace {

bool Near(double actual, double expected, double eps = 1e-6) {
  return std::isfinite(actual) && std::fabs(actual - expected) <= eps;
}

bool SameColor(const Color& a, const Color& b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

}  // namespace

int main(int argc, char** argv) {
#if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
  if (!GtkTestInit(&argc, &argv)) {
    return 77;
  }
#else
  (void)argc;
  (void)argv;
#endif

  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  const double kNaN = std::numeric_limits<double>::quiet_NaN();
  const double kInf = std::numeric_limits<double>::infinity();
  const Color kRed = Color::FromRGBA(220, 40, 30, 255);
  const Color kBlue = Color::FromRGBA(30, 90, 220, 200);
  const Color kClear = Color{0, 0, 0, 0};

  auto canvas = std::make_shared<CanvasView>();

  // 1. Default state before any stroke is set.
  check(!canvas->HasStroke(), "initial HasStroke is false");
  check(SameColor(canvas->GetStrokeColor(), kClear), "initial stroke color is transparent black");
  {
    const CanvasStrokeStyle st = canvas->GetStrokeStyle();
    check(Near(st.width, 0.0) && st.line_cap == StrokeLineCap::Butt &&
              st.line_join == StrokeLineJoin::Miter && Near(st.miter_limit, 10.0) &&
              Near(st.dash_phase, 0.0),
          "initial GetStrokeStyle returns neutral defaults");
    check(canvas->GetStrokeDashCount() == 0, "initial dash count is 0");
    check(Near(canvas->GetStrokeDashAt(0), 0.0), "out-of-range GetStrokeDashAt returns 0");
  }

  // 2. Legacy SetStroke(color, width) compatibility and defaults.
  canvas->SetStroke(kRed, 4.0);
  check(canvas->HasStroke(), "SetStroke activates stroke");
  check(SameColor(canvas->GetStrokeColor(), kRed), "SetStroke records color");
  {
    const CanvasStrokeStyle st = canvas->GetStrokeStyle();
    check(Near(st.width, 4.0) && st.line_cap == StrokeLineCap::Butt &&
              st.line_join == StrokeLineJoin::Miter && Near(st.miter_limit, 10.0) &&
              Near(st.dash_phase, 0.0) && canvas->GetStrokeDashCount() == 0,
          "SetStroke applies legacy Butt/Miter/10.0/solid defaults");
  }

  // Non-positive and non-finite widths clear stroke on both SetStroke and SetStrokeStyle.
  for (double bad_width : {0.0, -3.5, kNaN, kInf, -kInf}) {
    canvas->SetStroke(kRed, 4.0);
    canvas->SetStroke(kBlue, bad_width);
    check(!canvas->HasStroke() && Near(canvas->GetStrokeStyle().width, 0.0),
          "SetStroke with non-positive/non-finite width clears stroke");

    CanvasStrokeStyle custom{4.0, StrokeLineCap::Round, StrokeLineJoin::Bevel, 3.0, 2.0};
    canvas->SetStrokeStyle(kRed, custom, {StrokeDash{8.0}, StrokeDash{4.0}});
    custom.width = bad_width;
    canvas->SetStrokeStyle(kBlue, custom, {StrokeDash{8.0}, StrokeDash{4.0}});
    check(!canvas->HasStroke() && canvas->GetStrokeDashCount() == 0 &&
              canvas->GetStrokeStyle().line_cap == StrokeLineCap::Butt &&
              canvas->GetStrokeStyle().line_join == StrokeLineJoin::Miter &&
              Near(canvas->GetStrokeStyle().miter_limit, 10.0) &&
              Near(canvas->GetStrokeStyle().dash_phase, 0.0),
          "SetStrokeStyle with non-positive/non-finite width clears all stroke state");
  }

  // 3. All cap and join combinations + invalid enum sanitization.
  for (StrokeLineCap cap : {StrokeLineCap::Butt, StrokeLineCap::Round, StrokeLineCap::Square}) {
    for (StrokeLineJoin join :
         {StrokeLineJoin::Miter, StrokeLineJoin::Round, StrokeLineJoin::Bevel}) {
      CanvasStrokeStyle st;
      st.width = 6.0;
      st.line_cap = cap;
      st.line_join = join;
      st.miter_limit = 4.5;
      canvas->SetStrokeStyle(kBlue, st, {});
      const CanvasStrokeStyle got = canvas->GetStrokeStyle();
      check(canvas->HasStroke() && got.line_cap == cap && got.line_join == join &&
                Near(got.width, 6.0) && Near(got.miter_limit, 4.5),
            "SetStrokeStyle preserves cap/join/miter_limit");
    }
  }
  {
    CanvasStrokeStyle bad_enum;
    bad_enum.width = 2.0;
    bad_enum.line_cap = static_cast<StrokeLineCap>(99);
    bad_enum.line_join = static_cast<StrokeLineJoin>(-7);
    canvas->SetStrokeStyle(kRed, bad_enum, {});
    const CanvasStrokeStyle got = canvas->GetStrokeStyle();
    check(got.line_cap == StrokeLineCap::Butt && got.line_join == StrokeLineJoin::Miter,
          "out-of-range enum values sanitize to Butt and Miter");
  }

  // 4. Miter limit clamping and non-finite fallback.
  {
    CanvasStrokeStyle st;
    st.width = 3.0;
    st.miter_limit = 0.25;
    canvas->SetStrokeStyle(kRed, st, {});
    check(Near(canvas->GetStrokeStyle().miter_limit, 1.0), "miter_limit < 1 clamps to 1.0");

    st.miter_limit = -5.0;
    canvas->SetStrokeStyle(kRed, st, {});
    check(Near(canvas->GetStrokeStyle().miter_limit, 1.0), "negative miter_limit clamps to 1.0");

    for (double bad_miter : {kNaN, kInf, -kInf}) {
      st.miter_limit = bad_miter;
      canvas->SetStrokeStyle(kRed, st, {});
      check(Near(canvas->GetStrokeStyle().miter_limit, 10.0),
            "non-finite miter_limit falls back to 10.0");
    }
  }

  // 5. Dash pattern normalization: even, odd doubling, dotted zero-dash, invalid/degenerate.
  {
    CanvasStrokeStyle st;
    st.width = 4.0;
    st.line_cap = StrokeLineCap::Round;
    st.dash_phase = 5.0;

    // Empty sequence -> solid, phase normalized to 0.
    canvas->SetStrokeStyle(kRed, st, {});
    check(canvas->GetStrokeDashCount() == 0 && Near(canvas->GetStrokeStyle().dash_phase, 0.0),
          "empty dash sequence yields solid stroke with phase 0");

    // Even sequence {12, 6}, phase 5 -> preserved.
    canvas->SetStrokeStyle(kRed, st, {StrokeDash{12.0}, StrokeDash{6.0}});
    check(canvas->GetStrokeDashCount() == 2 && Near(canvas->GetStrokeDashAt(0), 12.0) &&
              Near(canvas->GetStrokeDashAt(1), 6.0) && Near(canvas->GetStrokeDashAt(2), 0.0) &&
              Near(canvas->GetStrokeStyle().dash_phase, 5.0),
          "even dash sequence and phase preserved");

    // Odd sequence {8} -> doubled to {8, 8}; phase 8 wraps mod 16 -> 8 (not 0!).
    st.dash_phase = 8.0;
    canvas->SetStrokeStyle(kRed, st, {StrokeDash{8.0}});
    check(canvas->GetStrokeDashCount() == 2 && Near(canvas->GetStrokeDashAt(0), 8.0) &&
              Near(canvas->GetStrokeDashAt(1), 8.0) &&
              Near(canvas->GetStrokeStyle().dash_phase, 8.0),
          "odd 1-element dash sequence doubles and wraps phase over full 2x period");

    // Odd 3-element sequence {10, 4, 2} -> doubled to 6 elements.
    st.dash_phase = 34.0;  // period = 32 -> 2.0
    canvas->SetStrokeStyle(kRed, st, {StrokeDash{10.0}, StrokeDash{4.0}, StrokeDash{2.0}});
    check(canvas->GetStrokeDashCount() == 6 && Near(canvas->GetStrokeDashAt(0), 10.0) &&
              Near(canvas->GetStrokeDashAt(3), 10.0) && Near(canvas->GetStrokeDashAt(5), 2.0) &&
              Near(canvas->GetStrokeStyle().dash_phase, 2.0),
          "odd 3-element dash sequence doubles to 6 elements and wraps phase");

    // Negative phase wraps into [0, period).
    st.dash_phase = -3.0;  // period = 18 -> 15.0
    canvas->SetStrokeStyle(kRed, st, {StrokeDash{12.0}, StrokeDash{6.0}});
    check(Near(canvas->GetStrokeStyle().dash_phase, 15.0),
          "negative dash_phase normalizes modulo cycle length into [0, period)");

    // Non-finite phase -> 0.0 while retaining valid dashes.
    for (double bad_phase : {kNaN, kInf, -kInf}) {
      st.dash_phase = bad_phase;
      canvas->SetStrokeStyle(kRed, st, {StrokeDash{12.0}, StrokeDash{6.0}});
      check(canvas->GetStrokeDashCount() == 2 && Near(canvas->GetStrokeStyle().dash_phase, 0.0),
            "non-finite dash_phase normalizes to 0 while keeping valid dashes");
    }

    // Dotted pattern {0, 8} with positive gap is preserved.
    st.dash_phase = 2.0;
    canvas->SetStrokeStyle(kRed, st, {StrokeDash{0.0}, StrokeDash{8.0}});
    check(canvas->GetStrokeDashCount() == 2 && Near(canvas->GetStrokeDashAt(0), 0.0) &&
              Near(canvas->GetStrokeDashAt(1), 8.0) &&
              Near(canvas->GetStrokeStyle().dash_phase, 2.0),
          "zero-length dash paired with positive gap is preserved for dotted strokes");

    // All-zero, micro-cycle (< 0.05pt), negative, NaN, Inf, and sum-overflow sequences -> solid.
    const std::vector<std::vector<StrokeDash>> invalid_patterns = {
        {StrokeDash{0.0}},
        {StrokeDash{0.0}, StrokeDash{0.0}},
        {StrokeDash{0.01}, StrokeDash{0.01}},
        {StrokeDash{-4.0}, StrokeDash{8.0}},
        {StrokeDash{8.0}, StrokeDash{-1.0}},
        {StrokeDash{kNaN}, StrokeDash{8.0}},
        {StrokeDash{kInf}, StrokeDash{8.0}},
        {StrokeDash{-kInf}, StrokeDash{8.0}},
        {StrokeDash{1e308}, StrokeDash{1e308}},
    };
    st.dash_phase = 4.0;
    for (const auto& pattern : invalid_patterns) {
      canvas->SetStrokeStyle(kRed, st, pattern);
      check(canvas->HasStroke() && canvas->GetStrokeDashCount() == 0 &&
                Near(canvas->GetStrokeStyle().dash_phase, 0.0),
            "invalid/degenerate dash sequence falls back to solid stroke with phase 0");
    }
  }

  // 6. Consecutive style switching and legacy SetStroke / ClearStroke / ClearDrawing leave no
  //    residual state.
  {
    CanvasStrokeStyle fancy{5.0, StrokeLineCap::Square, StrokeLineJoin::Round, 3.0, 4.0};
    canvas->SetStrokeStyle(kRed, fancy, {StrokeDash{10.0}, StrokeDash{6.0}});
    check(canvas->GetStrokeDashCount() == 2 &&
              canvas->GetStrokeStyle().line_cap == StrokeLineCap::Square &&
              canvas->GetStrokeStyle().line_join == StrokeLineJoin::Round,
          "fancy stroke style active before legacy SetStroke");

    canvas->SetStroke(kBlue, 2.5);
    const CanvasStrokeStyle after_legacy = canvas->GetStrokeStyle();
    check(canvas->HasStroke() && SameColor(canvas->GetStrokeColor(), kBlue) &&
              Near(after_legacy.width, 2.5) && after_legacy.line_cap == StrokeLineCap::Butt &&
              after_legacy.line_join == StrokeLineJoin::Miter &&
              Near(after_legacy.miter_limit, 10.0) && Near(after_legacy.dash_phase, 0.0) &&
              canvas->GetStrokeDashCount() == 0,
          "legacy SetStroke resets cap/join/miter_limit/dashes/phase to defaults");

    canvas->SetStrokeStyle(kRed, fancy, {StrokeDash{10.0}, StrokeDash{6.0}});
    canvas->ClearStroke();
    const CanvasStrokeStyle after_clear = canvas->GetStrokeStyle();
    check(!canvas->HasStroke() && SameColor(canvas->GetStrokeColor(), kClear) &&
              Near(after_clear.width, 0.0) && after_clear.line_cap == StrokeLineCap::Butt &&
              after_clear.line_join == StrokeLineJoin::Miter &&
              Near(after_clear.miter_limit, 10.0) && Near(after_clear.dash_phase, 0.0) &&
              canvas->GetStrokeDashCount() == 0,
          "ClearStroke resets all stroke state");

    canvas->SetPath({PathCommand{0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0},
                     PathCommand{1, 50.0, 50.0, 0.0, 0.0, 0.0, 0.0}},
                    false);
    canvas->SetStrokeStyle(kRed, fancy, {StrokeDash{10.0}, StrokeDash{6.0}});
    canvas->ClearDrawing();
    check(!canvas->HasStroke() && canvas->GetStrokeDashCount() == 0 &&
              Near(canvas->GetStrokeStyle().width, 0.0) &&
              canvas->GetStrokeStyle().line_cap == StrokeLineCap::Butt,
          "ClearDrawing clears stroke style and dashes");
  }

  if (failures == 0) {
    std::cout << "canvas_stroke_style_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
