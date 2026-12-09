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
};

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
      const int clamped_w = std::clamp(width, 1, 2048);
      const int clamped_h = std::clamp(height, 1, 2048);
      cairo_surface_t* surface =
          cairo_image_surface_create(CAIRO_FORMAT_ARGB32, clamped_w, clamped_h);
      if (surface && cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS) {
        cairo_surface_flush(surface);
        uint8_t* data = cairo_image_surface_get_data(surface);
        const int stride = cairo_image_surface_get_stride(surface);
        for (int py = 0; py < clamped_h; ++py) {
          auto* row = reinterpret_cast<uint32_t*>(data + py * stride);
          const double dy = (static_cast<double>(py) + 0.5) - s.gradient_center.y;
          for (int px = 0; px < clamped_w; ++px) {
            const double dx = (static_cast<double>(px) + 0.5) - s.gradient_center.x;
            const double frac =
                AngularFraction(dx, dy, s.gradient_start_angle, s.gradient_end_angle);
            const Color c = SampleGradientColor(s.gradient_stops, frac);
            const double a = static_cast<double>(c.a) / 255.0;
            const uint32_t pr = static_cast<uint32_t>(std::round(c.r * a));
            const uint32_t pg = static_cast<uint32_t>(std::round(c.g * a));
            const uint32_t pb = static_cast<uint32_t>(std::round(c.b * a));
            row[px] = (static_cast<uint32_t>(c.a) << 24) | (pr << 16) | (pg << 8) | pb;
          }
        }
        cairo_surface_mark_dirty(surface);
        cairo_save(cr);
        cairo_clip_preserve(cr);
        cairo_set_source_surface(cr, surface, 0.0, 0.0);
        cairo_paint(cr);
        cairo_restore(cr);
      }
      if (surface) {
        cairo_surface_destroy(surface);
      }
    }

    if (s.has_stroke && s.stroke_width > 0.0 && s.stroke_color.a > 0) {
      cairo_set_source_rgba(cr, s.stroke_color.r / 255.0, s.stroke_color.g / 255.0,
                            s.stroke_color.b / 255.0, s.stroke_color.a / 255.0);
      cairo_set_line_width(cr, s.stroke_width);
      cairo_stroke(cr);
    } else {
      cairo_new_path(cr);
    }
  };
  state_->platform_data = host;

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

}  // namespace nativeapi
