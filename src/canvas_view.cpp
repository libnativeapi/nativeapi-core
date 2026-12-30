#include "canvas_view.h"

#include <algorithm>
#include <cmath>

#include "view_impl.h"

namespace nativeapi {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDefaultMiterLimit = 10.0;
constexpr double kMinDashCycleLength = 0.05;

double SanitizeDouble(double value, double fallback = 0.0) {
  return std::isfinite(value) ? value : fallback;
}

StrokeLineCap SanitizeLineCap(StrokeLineCap cap) {
  switch (cap) {
    case StrokeLineCap::Butt:
    case StrokeLineCap::Round:
    case StrokeLineCap::Square:
      return cap;
    default:
      return StrokeLineCap::Butt;
  }
}

StrokeLineJoin SanitizeLineJoin(StrokeLineJoin join) {
  switch (join) {
    case StrokeLineJoin::Miter:
    case StrokeLineJoin::Round:
    case StrokeLineJoin::Bevel:
      return join;
    default:
      return StrokeLineJoin::Miter;
  }
}

double SanitizeMiterLimit(double value) {
  if (!std::isfinite(value)) {
    return kDefaultMiterLimit;
  }
  return std::max(1.0, value);
}

void NormalizeDashPattern(const std::vector<StrokeDash>& dashes,
                          double raw_phase,
                          std::vector<double>& out_dashes,
                          double& out_phase) {
  out_dashes.clear();
  out_phase = 0.0;
  if (dashes.empty()) {
    return;
  }

  std::vector<double> normalized;
  normalized.reserve(dashes.size() % 2 == 0 ? dashes.size() : dashes.size() * 2);
  double cycle_sum = 0.0;
  for (const auto& segment : dashes) {
    if (!std::isfinite(segment.length) || segment.length < 0.0) {
      return;
    }
    cycle_sum += segment.length;
    if (!std::isfinite(cycle_sum)) {
      return;
    }
    normalized.push_back(segment.length);
  }

  if (normalized.size() % 2 != 0) {
    const size_t base_count = normalized.size();
    for (size_t i = 0; i < base_count; ++i) {
      normalized.push_back(normalized[i]);
    }
    cycle_sum *= 2.0;
    if (!std::isfinite(cycle_sum)) {
      return;
    }
  }

  if (cycle_sum < kMinDashCycleLength) {
    return;
  }

  double phase = std::isfinite(raw_phase) ? std::fmod(raw_phase, cycle_sum) : 0.0;
  if (phase < 0.0) {
    phase += cycle_sum;
  }
  if (!std::isfinite(phase) || phase >= cycle_sum) {
    phase = 0.0;
  }

  out_dashes = std::move(normalized);
  out_phase = phase;
}

std::vector<GradientStop> NormalizeStops(const std::vector<GradientStop>& stops) {
  std::vector<GradientStop> normalized;
  normalized.reserve(stops.size());
  for (const auto& stop : stops) {
    GradientStop copy = stop;
    copy.location = std::clamp(SanitizeDouble(stop.location, 0.0), 0.0, 1.0);
    normalized.push_back(copy);
  }
  std::stable_sort(normalized.begin(), normalized.end(),
                   [](const GradientStop& a, const GradientStop& b) {
                     return a.location < b.location;
                   });
  return normalized;
}

unsigned char LerpChannel(unsigned char a, unsigned char b, double t) {
  const double v = static_cast<double>(a) + (static_cast<double>(b) - static_cast<double>(a)) * t;
  return static_cast<unsigned char>(std::clamp(std::round(v), 0.0, 255.0));
}

}  // namespace

CanvasView::CanvasView() : View(CreateNativeCanvas()), state_(std::make_unique<State>()) {
  ViewInternal::Of(*this).is_canvas = true;
  AttachNativeCanvas();
}

CanvasView::~CanvasView() {
  DetachNativeCanvas();
}

void CanvasView::SetPath(const std::vector<PathCommand>& commands, bool even_odd) {
  state_->commands.clear();
  state_->commands.reserve(commands.size());
  for (const auto& cmd : commands) {
    PathCommand sanitized;
    sanitized.op = cmd.op;
    sanitized.x1 = SanitizeDouble(cmd.x1);
    sanitized.y1 = SanitizeDouble(cmd.y1);
    sanitized.x2 = SanitizeDouble(cmd.x2);
    sanitized.y2 = SanitizeDouble(cmd.y2);
    sanitized.x3 = SanitizeDouble(cmd.x3);
    sanitized.y3 = SanitizeDouble(cmd.y3);
    state_->commands.push_back(sanitized);
  }
  state_->even_odd = even_odd;
  InvalidateNativeCanvas();
}

void CanvasView::SetFillColor(const Color& color) {
  state_->fill_kind = State::kFillSolid;
  state_->fill_color = color;
  state_->gradient_stops.clear();
  InvalidateNativeCanvas();
}

void CanvasView::ClearFill() {
  state_->fill_kind = State::kFillNone;
  state_->fill_color = Color{0, 0, 0, 0};
  state_->gradient_stops.clear();
  InvalidateNativeCanvas();
}

void CanvasView::SetStroke(const Color& color, double width) {
  CanvasStrokeStyle style;
  style.width = width;
  SetStrokeStyle(color, style, {});
}

void CanvasView::SetStrokeStyle(const Color& color,
                                const CanvasStrokeStyle& style,
                                const std::vector<StrokeDash>& dashes) {
  const double safe_width = SanitizeDouble(style.width, 0.0);
  if (safe_width <= 0.0) {
    ClearStroke();
    return;
  }
  state_->has_stroke = true;
  state_->stroke_color = color;
  state_->stroke_width = safe_width;
  state_->stroke_line_cap = SanitizeLineCap(style.line_cap);
  state_->stroke_line_join = SanitizeLineJoin(style.line_join);
  state_->stroke_miter_limit = SanitizeMiterLimit(style.miter_limit);
  NormalizeDashPattern(dashes, style.dash_phase, state_->stroke_dashes,
                       state_->stroke_dash_phase);
  InvalidateNativeCanvas();
}

CanvasStrokeStyle CanvasView::GetStrokeStyle() const {
  CanvasStrokeStyle style;
  if (!state_ || !state_->has_stroke) {
    return style;
  }
  style.width = state_->stroke_width;
  style.line_cap = state_->stroke_line_cap;
  style.line_join = state_->stroke_line_join;
  style.miter_limit = state_->stroke_miter_limit;
  style.dash_phase = state_->stroke_dash_phase;
  return style;
}

Color CanvasView::GetStrokeColor() const {
  if (!state_ || !state_->has_stroke) {
    return Color{0, 0, 0, 0};
  }
  return state_->stroke_color;
}

bool CanvasView::HasStroke() const {
  return state_ && state_->has_stroke;
}

size_t CanvasView::GetStrokeDashCount() const {
  if (!state_ || !state_->has_stroke) {
    return 0;
  }
  return state_->stroke_dashes.size();
}

double CanvasView::GetStrokeDashAt(size_t index) const {
  if (!state_ || !state_->has_stroke || index >= state_->stroke_dashes.size()) {
    return 0.0;
  }
  return state_->stroke_dashes[index];
}

void CanvasView::ClearStroke() {
  state_->has_stroke = false;
  state_->stroke_color = Color{0, 0, 0, 0};
  state_->stroke_width = 0.0;
  state_->stroke_line_cap = StrokeLineCap::Butt;
  state_->stroke_line_join = StrokeLineJoin::Miter;
  state_->stroke_miter_limit = kDefaultMiterLimit;
  state_->stroke_dash_phase = 0.0;
  state_->stroke_dashes.clear();
  InvalidateNativeCanvas();
}

void CanvasView::SetLinearGradient(Point start,
                                   Point end,
                                   const std::vector<GradientStop>& stops) {
  state_->gradient_stops = NormalizeStops(stops);
  if (state_->gradient_stops.empty()) {
    ClearFill();
    return;
  }
  state_->fill_kind = State::kFillLinear;
  state_->gradient_start = Point{SanitizeDouble(start.x), SanitizeDouble(start.y)};
  state_->gradient_end = Point{SanitizeDouble(end.x), SanitizeDouble(end.y)};
  InvalidateNativeCanvas();
}

void CanvasView::SetRadialGradient(Point center,
                                   double start_radius,
                                   double end_radius,
                                   const std::vector<GradientStop>& stops) {
  state_->gradient_stops = NormalizeStops(stops);
  if (state_->gradient_stops.empty()) {
    ClearFill();
    return;
  }
  state_->fill_kind = State::kFillRadial;
  state_->gradient_center = Point{SanitizeDouble(center.x), SanitizeDouble(center.y)};
  state_->gradient_start_radius = std::max(0.0, SanitizeDouble(start_radius));
  state_->gradient_end_radius = std::max(0.0, SanitizeDouble(end_radius));
  InvalidateNativeCanvas();
}

void CanvasView::SetAngularGradient(Point center,
                                    double start_angle_degrees,
                                    double end_angle_degrees,
                                    const std::vector<GradientStop>& stops) {
  state_->gradient_stops = NormalizeStops(stops);
  if (state_->gradient_stops.empty()) {
    ClearFill();
    return;
  }
  state_->fill_kind = State::kFillAngular;
  state_->gradient_center = Point{SanitizeDouble(center.x), SanitizeDouble(center.y)};
  state_->gradient_start_angle = SanitizeDouble(start_angle_degrees, 0.0);
  state_->gradient_end_angle = SanitizeDouble(end_angle_degrees, 360.0);
  InvalidateNativeCanvas();
}

bool CanvasView::SetAntialiased(bool is_antialiased) {
  if (!state_ || !IsNativeAntialiasingControlSupported()) {
    return false;
  }
  if (state_->antialiased == is_antialiased) {
    return true;
  }
  state_->antialiased = is_antialiased;
  InvalidateNativeCanvas();
  return true;
}

bool CanvasView::IsAntialiased() const {
  return state_ ? state_->antialiased : true;
}

void CanvasView::ClearDrawing() {
  state_->commands.clear();
  state_->even_odd = false;
  state_->fill_kind = State::kFillNone;
  state_->fill_color = Color{0, 0, 0, 0};
  state_->gradient_stops.clear();
  state_->has_stroke = false;
  state_->stroke_color = Color{0, 0, 0, 0};
  state_->stroke_width = 0.0;
  state_->stroke_line_cap = StrokeLineCap::Butt;
  state_->stroke_line_join = StrokeLineJoin::Miter;
  state_->stroke_miter_limit = kDefaultMiterLimit;
  state_->stroke_dash_phase = 0.0;
  state_->stroke_dashes.clear();
  InvalidateNativeCanvas();
}

Color CanvasView::SampleGradientColor(const std::vector<GradientStop>& stops, double t) {
  if (stops.empty()) {
    return Color{0, 0, 0, 0};
  }
  const double clamped = std::clamp(SanitizeDouble(t, 0.0), 0.0, 1.0);
  if (clamped <= stops.front().location) {
    return stops.front().color;
  }
  if (clamped >= stops.back().location) {
    return stops.back().color;
  }
  for (size_t i = 1; i < stops.size(); ++i) {
    const auto& prev = stops[i - 1];
    const auto& next = stops[i];
    if (clamped <= next.location) {
      const double span = next.location - prev.location;
      if (span <= 1e-12) {
        return next.color;
      }
      const double local_t = std::clamp((clamped - prev.location) / span, 0.0, 1.0);
      return Color{
          LerpChannel(prev.color.r, next.color.r, local_t),
          LerpChannel(prev.color.g, next.color.g, local_t),
          LerpChannel(prev.color.b, next.color.b, local_t),
          LerpChannel(prev.color.a, next.color.a, local_t),
      };
    }
  }
  return stops.back().color;
}

void CanvasView::BuildPremultipliedGradientLut(const std::vector<GradientStop>& stops,
                                               double opacity,
                                               bool bgra_order,
                                               uint32_t* out_lut) {
  if (!out_lut) {
    return;
  }
  const double op = std::clamp(SanitizeDouble(opacity, 1.0), 0.0, 1.0);
  const double inv_last = 1.0 / static_cast<double>(kGradientLutSize - 1);
  for (size_t i = 0; i < kGradientLutSize; ++i) {
    const Color c = SampleGradientColor(stops, static_cast<double>(i) * inv_last);
    const uint32_t eff_a = static_cast<uint32_t>(
        std::clamp(std::lround(static_cast<double>(c.a) * op), 0L, 255L));
    const uint32_t pr = (static_cast<uint32_t>(c.r) * eff_a + 127u) / 255u;
    const uint32_t pg = (static_cast<uint32_t>(c.g) * eff_a + 127u) / 255u;
    const uint32_t pb = (static_cast<uint32_t>(c.b) * eff_a + 127u) / 255u;
    if (bgra_order) {
      // Little-endian BGRA / Cairo ARGB32 / GDI+ PARGB / WinUI WriteableBitmap:
      // byte[0]=B, byte[1]=G, byte[2]=R, byte[3]=A.
      out_lut[i] = (eff_a << 24) | (pr << 16) | (pg << 8) | pb;
    } else {
      // RGBA byte order (e.g. CoreGraphics premultiplied-last big-endian 32-bit):
      // byte[0]=R, byte[1]=G, byte[2]=B, byte[3]=A.
      out_lut[i] = (eff_a << 24) | (pb << 16) | (pg << 8) | pr;
    }
  }
}

double CanvasView::AngularFraction(double dx, double dy, double start_deg, double end_deg) {
  const double span = end_deg - start_deg;
  if (std::fabs(span) <= 1e-9) {
    return 0.0;
  }
  double angle = std::atan2(dy, dx) * (180.0 / kPi);
  double delta = std::fmod(angle - start_deg, 360.0);
  if (span > 0.0) {
    if (delta < 0.0) {
      delta += 360.0;
    }
    return std::clamp(delta / span, 0.0, 1.0);
  }
  if (delta > 0.0) {
    delta -= 360.0;
  }
  return std::clamp(delta / span, 0.0, 1.0);
}

double CanvasView::RadialFraction(double dx, double dy, double start_radius, double end_radius) {
  const double dist = std::sqrt(dx * dx + dy * dy);
  const double span = end_radius - start_radius;
  if (std::fabs(span) <= 1e-9) {
    return dist >= end_radius ? 1.0 : 0.0;
  }
  return std::clamp((dist - start_radius) / span, 0.0, 1.0);
}

}  // namespace nativeapi
