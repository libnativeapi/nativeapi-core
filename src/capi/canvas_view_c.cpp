// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "canvas_view_c.h"
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../foundation/color.h"
#include "color_c.h"
#include "../view.h"
#include "view_c.h"
#include "../canvas_view.h"

void native_path_command_free(native_path_command_t* value) { (void)value; }

void native_gradient_stop_free(native_gradient_stop_t* value) {
  if (!value) return;
  native_color_free(&value->color);
}

void native_stroke_dash_free(native_stroke_dash_t* value) { (void)value; }

void native_canvas_stroke_style_free(native_canvas_stroke_style_t* value) { (void)value; }

native_canvas_view_t native_canvas_view_create(void) {
  return nativeapi::capi::Call<native_canvas_view_t>("native_canvas_view_create", 0, [&]() -> native_canvas_view_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::CanvasView>()); });
}

bool native_canvas_view_is_antialiasing_control_supported(void) {
  return nativeapi::capi::Call<bool>("native_canvas_view_is_antialiasing_control_supported", false, [&]() -> bool { return nativeapi::CanvasView::IsAntialiasingControlSupported(); });
}

void native_canvas_view_set_path(native_canvas_view_t canvas_view, const native_path_command_t* commands, size_t commands_count, bool even_odd) {
  nativeapi::capi::WithHandleVoid<nativeapi::CanvasView>(canvas_view, "native_canvas_view_set_path", [&](const auto& self) {
    if (commands_count > 0 && !commands) {
        return;
    }
    std::vector<nativeapi::PathCommand> commands_cpp;
    commands_cpp.reserve(commands_count);
    for (size_t i = 0; i < commands_count; ++i) {
      commands_cpp.emplace_back();
      if (!try_to_cpp_path_command(commands[i], commands_cpp.back())) {
          return;
      }
    }
    self->SetPath(commands_cpp, even_odd);
  });
}

void native_canvas_view_set_fill_color(native_canvas_view_t canvas_view, native_color_t color) {
  nativeapi::capi::WithHandleVoid<nativeapi::CanvasView>(canvas_view, "native_canvas_view_set_fill_color", [&](const auto& self) {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetFillColor(color_cpp);
  });
}

void native_canvas_view_clear_fill(native_canvas_view_t canvas_view) {
  nativeapi::capi::WithHandleVoid<nativeapi::CanvasView>(canvas_view, "native_canvas_view_clear_fill", [&](const auto& self) { self->ClearFill(); });
}

void native_canvas_view_set_stroke(native_canvas_view_t canvas_view, native_color_t color, double width) {
  nativeapi::capi::WithHandleVoid<nativeapi::CanvasView>(canvas_view, "native_canvas_view_set_stroke", [&](const auto& self) {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetStroke(color_cpp, width);
  });
}

void native_canvas_view_set_stroke_style(native_canvas_view_t canvas_view, native_color_t color, native_canvas_stroke_style_t style, const native_stroke_dash_t* dashes, size_t dashes_count) {
  nativeapi::capi::WithHandleVoid<nativeapi::CanvasView>(canvas_view, "native_canvas_view_set_stroke_style", [&](const auto& self) {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    nativeapi::CanvasStrokeStyle style_cpp = {};
    if (!try_to_cpp_canvas_stroke_style(style, style_cpp)) {
        return;
    }
    if (dashes_count > 0 && !dashes) {
        return;
    }
    std::vector<nativeapi::StrokeDash> dashes_cpp;
    dashes_cpp.reserve(dashes_count);
    for (size_t i = 0; i < dashes_count; ++i) {
      dashes_cpp.emplace_back();
      if (!try_to_cpp_stroke_dash(dashes[i], dashes_cpp.back())) {
          return;
      }
    }
    self->SetStrokeStyle(color_cpp, style_cpp, dashes_cpp);
  });
}

native_canvas_stroke_style_t native_canvas_view_get_stroke_style(native_canvas_view_t canvas_view) {
  return nativeapi::capi::WithHandle<nativeapi::CanvasView, native_canvas_stroke_style_t>(canvas_view, "native_canvas_view_get_stroke_style", native_canvas_stroke_style_t{}, [&](const auto& self) -> native_canvas_stroke_style_t { return to_c_canvas_stroke_style(self->GetStrokeStyle()); });
}

native_color_t native_canvas_view_get_stroke_color(native_canvas_view_t canvas_view) {
  return nativeapi::capi::WithHandle<nativeapi::CanvasView, native_color_t>(canvas_view, "native_canvas_view_get_stroke_color", native_color_t{}, [&](const auto& self) -> native_color_t { return to_c_color(self->GetStrokeColor()); });
}

bool native_canvas_view_has_stroke(native_canvas_view_t canvas_view) {
  return nativeapi::capi::WithHandle<nativeapi::CanvasView, bool>(canvas_view, "native_canvas_view_has_stroke", false, [&](const auto& self) -> bool { return self->HasStroke(); });
}

unsigned long native_canvas_view_get_stroke_dash_count(native_canvas_view_t canvas_view) {
  return nativeapi::capi::WithHandle<nativeapi::CanvasView, unsigned long>(canvas_view, "native_canvas_view_get_stroke_dash_count", 0, [&](const auto& self) -> unsigned long { return self->GetStrokeDashCount(); });
}

double native_canvas_view_get_stroke_dash_at(native_canvas_view_t canvas_view, unsigned long index) {
  return nativeapi::capi::WithHandle<nativeapi::CanvasView, double>(canvas_view, "native_canvas_view_get_stroke_dash_at", 0, [&](const auto& self) -> double { return self->GetStrokeDashAt(index); });
}

void native_canvas_view_clear_stroke(native_canvas_view_t canvas_view) {
  nativeapi::capi::WithHandleVoid<nativeapi::CanvasView>(canvas_view, "native_canvas_view_clear_stroke", [&](const auto& self) { self->ClearStroke(); });
}

void native_canvas_view_set_linear_gradient(native_canvas_view_t canvas_view, native_point_t start, native_point_t end, const native_gradient_stop_t* stops, size_t stops_count) {
  nativeapi::capi::WithHandleVoid<nativeapi::CanvasView>(canvas_view, "native_canvas_view_set_linear_gradient", [&](const auto& self) {
    nativeapi::Point start_cpp = {};
    if (!try_to_cpp_point(start, start_cpp)) {
        return;
    }
    nativeapi::Point end_cpp = {};
    if (!try_to_cpp_point(end, end_cpp)) {
        return;
    }
    if (stops_count > 0 && !stops) {
        return;
    }
    std::vector<nativeapi::GradientStop> stops_cpp;
    stops_cpp.reserve(stops_count);
    for (size_t i = 0; i < stops_count; ++i) {
      stops_cpp.emplace_back();
      if (!try_to_cpp_gradient_stop(stops[i], stops_cpp.back())) {
          return;
      }
    }
    self->SetLinearGradient(start_cpp, end_cpp, stops_cpp);
  });
}

void native_canvas_view_set_radial_gradient(native_canvas_view_t canvas_view, native_point_t center, double start_radius, double end_radius, const native_gradient_stop_t* stops, size_t stops_count) {
  nativeapi::capi::WithHandleVoid<nativeapi::CanvasView>(canvas_view, "native_canvas_view_set_radial_gradient", [&](const auto& self) {
    nativeapi::Point center_cpp = {};
    if (!try_to_cpp_point(center, center_cpp)) {
        return;
    }
    if (stops_count > 0 && !stops) {
        return;
    }
    std::vector<nativeapi::GradientStop> stops_cpp;
    stops_cpp.reserve(stops_count);
    for (size_t i = 0; i < stops_count; ++i) {
      stops_cpp.emplace_back();
      if (!try_to_cpp_gradient_stop(stops[i], stops_cpp.back())) {
          return;
      }
    }
    self->SetRadialGradient(center_cpp, start_radius, end_radius, stops_cpp);
  });
}

void native_canvas_view_set_angular_gradient(native_canvas_view_t canvas_view, native_point_t center, double start_angle_degrees, double end_angle_degrees, const native_gradient_stop_t* stops, size_t stops_count) {
  nativeapi::capi::WithHandleVoid<nativeapi::CanvasView>(canvas_view, "native_canvas_view_set_angular_gradient", [&](const auto& self) {
    nativeapi::Point center_cpp = {};
    if (!try_to_cpp_point(center, center_cpp)) {
        return;
    }
    if (stops_count > 0 && !stops) {
        return;
    }
    std::vector<nativeapi::GradientStop> stops_cpp;
    stops_cpp.reserve(stops_count);
    for (size_t i = 0; i < stops_count; ++i) {
      stops_cpp.emplace_back();
      if (!try_to_cpp_gradient_stop(stops[i], stops_cpp.back())) {
          return;
      }
    }
    self->SetAngularGradient(center_cpp, start_angle_degrees, end_angle_degrees, stops_cpp);
  });
}

bool native_canvas_view_set_antialiased(native_canvas_view_t canvas_view, bool is_antialiased) {
  return nativeapi::capi::WithHandle<nativeapi::CanvasView, bool>(canvas_view, "native_canvas_view_set_antialiased", false, [&](const auto& self) -> bool { return self->SetAntialiased(is_antialiased); });
}

bool native_canvas_view_is_antialiased(native_canvas_view_t canvas_view) {
  return nativeapi::capi::WithHandle<nativeapi::CanvasView, bool>(canvas_view, "native_canvas_view_is_antialiased", false, [&](const auto& self) -> bool { return self->IsAntialiased(); });
}

void native_canvas_view_clear_drawing(native_canvas_view_t canvas_view) {
  nativeapi::capi::WithHandleVoid<nativeapi::CanvasView>(canvas_view, "native_canvas_view_clear_drawing", [&](const auto& self) { self->ClearDrawing(); });
}

void native_canvas_view_free(native_canvas_view_t canvas_view) { nativeapi::capi::Release(canvas_view); }

