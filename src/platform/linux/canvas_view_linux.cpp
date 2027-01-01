// CanvasView on Linux: Cairo rendering on GtkDrawingArea (GTK 4 and GTK 3).

#include "../../canvas_view.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "view_internal_linux.h"

namespace nativeapi {

namespace {

struct CanvasLinuxHost {
  CanvasView* owner = nullptr;
  void (*draw_fn)(CanvasView*, cairo_t*, int, int) = nullptr;
#if !NATIVEAPI_GTK4
  gulong draw_handler_id = 0;
#endif
  cairo_surface_t* cached_angular_surface = nullptr;
  int cached_w = 0;
  int cached_h = 0;
  double cached_scale = 0.0;
  Point cached_center{0.0, 0.0};
  double cached_start_angle = 0.0;
  double cached_end_angle = 0.0;
  std::vector<GradientStop> cached_stops;

  ~CanvasLinuxHost() { ClearGradientCache(); }

  void ClearGradientCache() {
    if (cached_angular_surface) {
      cairo_surface_destroy(cached_angular_surface);
      cached_angular_surface = nullptr;
    }
    cached_w = 0;
    cached_h = 0;
    cached_scale = 0.0;
  }

  bool MatchesAngularCache(int w,
                           int h,
                           double scale,
                           Point center,
                           double a0,
                           double a1,
                           const std::vector<GradientStop>& stops) const {
    if (!cached_angular_surface || cached_w != w || cached_h != h ||
        std::fabs(cached_scale - scale) > 1e-4 || cached_center.x != center.x ||
        cached_center.y != center.y || cached_start_angle != a0 || cached_end_angle != a1 ||
        cached_stops.size() != stops.size()) {
      return false;
    }
    for (size_t i = 0; i < stops.size(); ++i) {
      if (cached_stops[i].location != stops[i].location ||
          cached_stops[i].color.ToRGBA() != stops[i].color.ToRGBA()) {
        return false;
      }
    }
    return true;
  }
};

double CanvasWidgetScale(GtkWidget* widget) {
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return 1.0;
  }
#if NATIVEAPI_GTK4 && GTK_CHECK_VERSION(4, 12, 0)
  if (GtkRoot* root = gtk_widget_get_root(widget); root && GTK_IS_NATIVE(root)) {
    if (GdkSurface* surface = gtk_native_get_surface(GTK_NATIVE(root))) {
      const double fractional = gdk_surface_get_scale(surface);
      if (std::isfinite(fractional) && fractional > 0.0) {
        return std::clamp(fractional, 1.0, 4.0);
      }
    }
  }
#endif
  const int integer_scale = gtk_widget_get_scale_factor(widget);
  return integer_scale > 0 ? std::clamp(static_cast<double>(integer_scale), 1.0, 4.0) : 1.0;
}

#if NATIVEAPI_GTK4
void OnDrawGtk4(GtkDrawingArea*, cairo_t* cr, int width, int height, gpointer user_data) {
  auto* host = static_cast<CanvasLinuxHost*>(user_data);
  if (host && host->owner && host->draw_fn) {
    host->draw_fn(host->owner, cr, width, height);
  }
}
#else
gboolean OnDrawGtk3(GtkWidget* widget, cairo_t* cr, gpointer user_data) {
  auto* host = static_cast<CanvasLinuxHost*>(user_data);
  if (host && host->owner && host->draw_fn) {
    const int width = gtk_widget_get_allocated_width(widget);
    const int height = gtk_widget_get_allocated_height(widget);
    host->draw_fn(host->owner, cr, width, height);
  }
  return FALSE;
}
#endif

void BuildRoundedRectCairoPath(cairo_t* cr,
                               double x,
                               double y,
                               double w,
                               double h,
                               double r) {
  cairo_new_path(cr);
  if (w <= 0.0 || h <= 0.0) {
    return;
  }
  const double radius = std::clamp(r, 0.0, std::min(w, h) * 0.5);
  if (radius <= 0.0) {
    cairo_rectangle(cr, x, y, w, h);
    return;
  }
  constexpr double kHalfPi = 1.57079632679489661923;
  constexpr double kPi = 3.14159265358979323846;
  cairo_arc(cr, x + w - radius, y + radius, radius, -kHalfPi, 0.0);
  cairo_arc(cr, x + w - radius, y + h - radius, radius, 0.0, kHalfPi);
  cairo_arc(cr, x + radius, y + h - radius, radius, kHalfPi, kPi);
  cairo_arc(cr, x + radius, y + radius, radius, kPi, kPi + kHalfPi);
  cairo_close_path(cr);
}

cairo_line_cap_t ToCairoLineCap(StrokeLineCap cap) {
  switch (cap) {
    case StrokeLineCap::Round:
      return CAIRO_LINE_CAP_ROUND;
    case StrokeLineCap::Square:
      return CAIRO_LINE_CAP_SQUARE;
    case StrokeLineCap::Butt:
    default:
      return CAIRO_LINE_CAP_BUTT;
  }
}

cairo_line_join_t ToCairoLineJoin(StrokeLineJoin join) {
  switch (join) {
    case StrokeLineJoin::Round:
      return CAIRO_LINE_JOIN_ROUND;
    case StrokeLineJoin::Bevel:
      return CAIRO_LINE_JOIN_BEVEL;
    case StrokeLineJoin::Miter:
    default:
      return CAIRO_LINE_JOIN_MITER;
  }
}

void BuildCairoPath(cairo_t* cr,
                    const std::vector<PathCommand>& commands,
                    int width,
                    int height) {
  cairo_new_path(cr);
  if (commands.empty()) {
    cairo_rectangle(cr, 0.0, 0.0, static_cast<double>(width), static_cast<double>(height));
    return;
  }
  bool has_current = false;
  for (const auto& cmd : commands) {
    switch (cmd.op) {
      case 0:  // Move
        cairo_move_to(cr, cmd.x1, cmd.y1);
        has_current = true;
        break;
      case 1:  // Line
        if (!has_current) {
          cairo_move_to(cr, cmd.x1, cmd.y1);
          has_current = true;
        } else {
          cairo_line_to(cr, cmd.x1, cmd.y1);
        }
        break;
      case 2:  // Cubic
        if (!has_current) {
          cairo_move_to(cr, 0.0, 0.0);
          has_current = true;
        }
        cairo_curve_to(cr, cmd.x1, cmd.y1, cmd.x2, cmd.y2, cmd.x3, cmd.y3);
        break;
      case 3:  // Close
        if (has_current) {
          cairo_close_path(cr);
        }
        break;
      default:
        break;
    }
  }
}

}  // namespace

View::NativeControl CanvasView::CreateNativeCanvas() {
  GtkWidget* area = gtk_drawing_area_new();
  if (area) {
    g_object_ref_sink(area);
#if !NATIVEAPI_GTK4
    gtk_widget_show(area);
#endif
  }
  return ViewInternal::NativeControl{area};
}

void CanvasView::AttachNativeCanvas() {
  auto& impl = ViewInternal::Of(*this);
  if (!impl.platform || !impl.platform->widget || !GTK_IS_DRAWING_AREA(impl.platform->widget)) {
    return;
  }
  auto* host = new CanvasLinuxHost();
  host->owner = this;
  host->draw_fn = [](CanvasView* self, cairo_t* cr, int width, int height) {
    if (!self || !self->state_ || !cr || width <= 0 || height <= 0) {
      return;
    }
    const auto& s = *self->state_;
    const auto& view_impl = ViewInternal::Of(*self);
    const double fw = static_cast<double>(width);
    const double fh = static_cast<double>(height);
    const double eff_r = std::clamp(view_impl.corner_radius, 0.0, std::min(fw, fh) * 0.5);

    if (view_impl.background_color.a > 0) {
      cairo_save(cr);
      BuildRoundedRectCairoPath(cr, 0.0, 0.0, fw, fh, eff_r);
      cairo_set_source_rgba(cr, view_impl.background_color.r / 255.0,
                            view_impl.background_color.g / 255.0,
                            view_impl.background_color.b / 255.0,
                            view_impl.background_color.a / 255.0);
      cairo_fill(cr);
      cairo_restore(cr);
    }

    cairo_save(cr);
    if (view_impl.clip_to_bounds) {
      BuildRoundedRectCairoPath(cr, 0.0, 0.0, fw, fh, eff_r);
      cairo_clip(cr);
    }
    cairo_set_antialias(cr, s.antialiased ? CAIRO_ANTIALIAS_DEFAULT : CAIRO_ANTIALIAS_NONE);

    BuildCairoPath(cr, s.commands, width, height);
    cairo_set_fill_rule(cr, s.even_odd ? CAIRO_FILL_RULE_EVEN_ODD : CAIRO_FILL_RULE_WINDING);

    if (s.fill_kind == State::kFillSolid && s.fill_color.a > 0) {
      cairo_set_source_rgba(cr, s.fill_color.r / 255.0, s.fill_color.g / 255.0,
                            s.fill_color.b / 255.0, s.fill_color.a / 255.0);
      cairo_fill_preserve(cr);
    } else if ((s.fill_kind == State::kFillLinear || s.fill_kind == State::kFillRadial) &&
               !s.gradient_stops.empty()) {
      cairo_pattern_t* pattern =
          (s.fill_kind == State::kFillLinear)
              ? cairo_pattern_create_linear(s.gradient_start.x, s.gradient_start.y,
                                            s.gradient_end.x, s.gradient_end.y)
              : cairo_pattern_create_radial(s.gradient_center.x, s.gradient_center.y,
                                            s.gradient_start_radius, s.gradient_center.x,
                                            s.gradient_center.y, s.gradient_end_radius);
      if (pattern) {
        cairo_pattern_set_extend(pattern, CAIRO_EXTEND_PAD);
        for (const auto& stop : s.gradient_stops) {
          cairo_pattern_add_color_stop_rgba(pattern, stop.location, stop.color.r / 255.0,
                                            stop.color.g / 255.0, stop.color.b / 255.0,
                                            stop.color.a / 255.0);
        }
        cairo_set_source(cr, pattern);
        cairo_fill_preserve(cr);
        cairo_pattern_destroy(pattern);
      }
    } else if (s.fill_kind == State::kFillAngular && !s.gradient_stops.empty()) {
      auto* h = static_cast<CanvasLinuxHost*>(s.platform_data);
      auto& view_impl = ViewInternal::Of(*self);
      const double scale =
          CanvasWidgetScale(view_impl.platform ? view_impl.platform->widget : nullptr);
      const int clamped_w =
          std::clamp(static_cast<int>(std::ceil(static_cast<double>(width) * scale)), 1, 2048);
      const int clamped_h =
          std::clamp(static_cast<int>(std::ceil(static_cast<double>(height) * scale)), 1, 2048);
      const double eff_scale_x = static_cast<double>(clamped_w) / static_cast<double>(width);
      const double eff_scale_y = static_cast<double>(clamped_h) / static_cast<double>(height);
      cairo_surface_t* surface = nullptr;
      bool owns_surface = false;
      if (h && h->MatchesAngularCache(clamped_w, clamped_h, scale, s.gradient_center,
                                      s.gradient_start_angle, s.gradient_end_angle,
                                      s.gradient_stops)) {
        surface = h->cached_angular_surface;
      } else {
        surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, clamped_w, clamped_h);
        if (surface && cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS) {
          cairo_surface_set_device_scale(surface, eff_scale_x, eff_scale_y);
          uint32_t lut[CanvasView::kGradientLutSize];
          BuildPremultipliedGradientLut(s.gradient_stops, 1.0, /*bgra_order=*/true, lut);
          constexpr double kLutScale = static_cast<double>(CanvasView::kGradientLutSize - 1);
          const double inv_scale_x = 1.0 / eff_scale_x;
          const double inv_scale_y = 1.0 / eff_scale_y;
          cairo_surface_flush(surface);
          uint8_t* data = cairo_image_surface_get_data(surface);
          const int stride = cairo_image_surface_get_stride(surface);
          for (int py = 0; py < clamped_h; ++py) {
            auto* row = reinterpret_cast<uint32_t*>(data + py * stride);
            const double dy = (static_cast<double>(py) + 0.5) * inv_scale_y - s.gradient_center.y;
            for (int px = 0; px < clamped_w; ++px) {
              const double dx =
                  (static_cast<double>(px) + 0.5) * inv_scale_x - s.gradient_center.x;
              const double frac =
                  AngularFraction(dx, dy, s.gradient_start_angle, s.gradient_end_angle);
              const size_t idx =
                  std::min(CanvasView::kGradientLutSize - 1,
                           static_cast<size_t>(frac * kLutScale + 0.5));
              row[px] = lut[idx];
            }
          }
          cairo_surface_mark_dirty(surface);
          if (h) {
            h->ClearGradientCache();
            h->cached_angular_surface = surface;
            h->cached_w = clamped_w;
            h->cached_h = clamped_h;
            h->cached_scale = scale;
            h->cached_center = s.gradient_center;
            h->cached_start_angle = s.gradient_start_angle;
            h->cached_end_angle = s.gradient_end_angle;
            h->cached_stops = s.gradient_stops;
          } else {
            owns_surface = true;
          }
        } else if (surface) {
          cairo_surface_destroy(surface);
          surface = nullptr;
        }
      }
      if (surface) {
        cairo_save(cr);
        cairo_clip_preserve(cr);
        cairo_set_source_surface(cr, surface, 0.0, 0.0);
        cairo_paint(cr);
        cairo_restore(cr);
        if (owns_surface) {
          cairo_surface_destroy(surface);
        }
      }
    }

    if (s.has_stroke && s.stroke_width > 0.0 && s.stroke_color.a > 0) {
      cairo_save(cr);
      cairo_set_source_rgba(cr, s.stroke_color.r / 255.0, s.stroke_color.g / 255.0,
                            s.stroke_color.b / 255.0, s.stroke_color.a / 255.0);
      cairo_set_line_width(cr, s.stroke_width);
      cairo_set_line_cap(cr, ToCairoLineCap(s.stroke_line_cap));
      cairo_set_line_join(cr, ToCairoLineJoin(s.stroke_line_join));
      cairo_set_miter_limit(cr, s.stroke_miter_limit);
      if (!s.stroke_dashes.empty()) {
        cairo_set_dash(cr, s.stroke_dashes.data(), static_cast<int>(s.stroke_dashes.size()),
                       s.stroke_dash_phase);
      } else {
        cairo_set_dash(cr, nullptr, 0, 0.0);
      }
      cairo_stroke(cr);
      cairo_restore(cr);
    } else {
      cairo_new_path(cr);
    }

    cairo_restore(cr);

    if (view_impl.border_width > 0.0 && view_impl.border_color.a > 0) {
      cairo_save(cr);
      const double bw = view_impl.border_width;
      const double half = bw * 0.5;
      const double stroke_r = std::max(0.0, eff_r - half);
      BuildRoundedRectCairoPath(cr, half, half, std::max(0.0, fw - bw), std::max(0.0, fh - bw),
                                stroke_r);
      cairo_set_source_rgba(cr, view_impl.border_color.r / 255.0, view_impl.border_color.g / 255.0,
                            view_impl.border_color.b / 255.0, view_impl.border_color.a / 255.0);
      cairo_set_line_width(cr, bw);
      cairo_stroke(cr);
      cairo_restore(cr);
    }
  };
  state_->platform_data = host;
  g_object_set_data(G_OBJECT(impl.platform->widget), "nativeapi-canvas-host", host);

#if NATIVEAPI_GTK4
  gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(impl.platform->widget), OnDrawGtk4, host,
                                 nullptr);
#else
  host->draw_handler_id =
      g_signal_connect(impl.platform->widget, "draw", G_CALLBACK(OnDrawGtk3), host);
#endif
}

void CanvasView::DetachNativeCanvas() {
  auto& impl = ViewInternal::Of(*this);
  auto* host = static_cast<CanvasLinuxHost*>(state_ ? state_->platform_data : nullptr);
  if (impl.platform && impl.platform->widget) {
    g_object_set_data(G_OBJECT(impl.platform->widget), "nativeapi-canvas-host", nullptr);
#if NATIVEAPI_GTK4
    if (GTK_IS_DRAWING_AREA(impl.platform->widget)) {
      gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(impl.platform->widget), nullptr, nullptr,
                                     nullptr);
    }
#else
    if (host && GTK_IS_WIDGET(impl.platform->widget)) {
      DisconnectSignal(impl.platform->widget, host->draw_handler_id);
    }
#endif
  }
  if (state_) {
    state_->platform_data = nullptr;
  }
  if (host) {
    host->owner = nullptr;
    host->draw_fn = nullptr;
    delete host;
  }
}

void CanvasView::InvalidateNativeCanvas() {
  auto& impl = ViewInternal::Of(*this);
  if (impl.platform && impl.platform->widget && GTK_IS_WIDGET(impl.platform->widget)) {
    gtk_widget_queue_draw(impl.platform->widget);
  }
}

bool CanvasView::IsAntialiasingControlSupported() {
  return true;
}

bool CanvasView::IsNativeAntialiasingControlSupported() const {
  const auto& impl = ViewInternal::Of(*this);
  return impl.platform && impl.platform->widget && GTK_IS_DRAWING_AREA(impl.platform->widget);
}

namespace detail {

bool RenderLinuxCanvasViewToCairoForTest(CanvasView& canvas, cairo_t* cr, int width, int height) {
  if (!cr || width <= 0 || height <= 0) {
    return false;
  }
  auto& impl = ViewInternal::Of(canvas);
  if (!impl.platform || !impl.platform->widget || !GTK_IS_DRAWING_AREA(impl.platform->widget)) {
    return false;
  }
  auto* host = static_cast<CanvasLinuxHost*>(
      g_object_get_data(G_OBJECT(impl.platform->widget), "nativeapi-canvas-host"));
  if (!host || !host->owner || !host->draw_fn) {
    return false;
  }
  host->draw_fn(host->owner, cr, width, height);
  return true;
}

}  // namespace detail

}  // namespace nativeapi
