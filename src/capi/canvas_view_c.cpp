// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "canvas_view_c.h"

#include <cstdio>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "string_utils_c.h"
#include "user_data.h"
#include "../foundation/log.h"
#include "../foundation/handle_table.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../foundation/color.h"
#include "color_c.h"
#include "../view.h"
#include "view_c.h"
#include "../canvas_view.h"

void native_path_command_free(native_path_command_t* value) {
  if (!value) {
    return;
  }
}

void native_gradient_stop_free(native_gradient_stop_t* value) {
  if (!value) {
    return;
  }
  native_color_free(&value->color);
}

native_canvas_view_t native_canvas_view_create(void) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::CanvasView>());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_create: unexpected exception");
    return 0;
  }
}

void native_canvas_view_set_path(native_canvas_view_t canvas_view, const native_path_command_t* commands, size_t commands_count, bool even_odd) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::CanvasView>(canvas_view);
  if (!self) {
    return;
  }
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_set_path: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_set_path: unexpected exception");
    return;
  }
}

void native_canvas_view_set_fill_color(native_canvas_view_t canvas_view, native_color_t color) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::CanvasView>(canvas_view);
  if (!self) {
    return;
  }
  try {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetFillColor(color_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_set_fill_color: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_set_fill_color: unexpected exception");
    return;
  }
}

void native_canvas_view_clear_fill(native_canvas_view_t canvas_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::CanvasView>(canvas_view);
  if (!self) {
    return;
  }
  try {
    self->ClearFill();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_clear_fill: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_clear_fill: unexpected exception");
    return;
  }
}

void native_canvas_view_set_stroke(native_canvas_view_t canvas_view, native_color_t color, double width) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::CanvasView>(canvas_view);
  if (!self) {
    return;
  }
  try {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetStroke(color_cpp, width);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_set_stroke: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_set_stroke: unexpected exception");
    return;
  }
}

void native_canvas_view_clear_stroke(native_canvas_view_t canvas_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::CanvasView>(canvas_view);
  if (!self) {
    return;
  }
  try {
    self->ClearStroke();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_clear_stroke: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_clear_stroke: unexpected exception");
    return;
  }
}

void native_canvas_view_set_linear_gradient(native_canvas_view_t canvas_view, native_point_t start, native_point_t end, const native_gradient_stop_t* stops, size_t stops_count) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::CanvasView>(canvas_view);
  if (!self) {
    return;
  }
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_set_linear_gradient: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_set_linear_gradient: unexpected exception");
    return;
  }
}

void native_canvas_view_set_radial_gradient(native_canvas_view_t canvas_view, native_point_t center, double start_radius, double end_radius, const native_gradient_stop_t* stops, size_t stops_count) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::CanvasView>(canvas_view);
  if (!self) {
    return;
  }
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_set_radial_gradient: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_set_radial_gradient: unexpected exception");
    return;
  }
}

void native_canvas_view_set_angular_gradient(native_canvas_view_t canvas_view, native_point_t center, double start_angle_degrees, double end_angle_degrees, const native_gradient_stop_t* stops, size_t stops_count) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::CanvasView>(canvas_view);
  if (!self) {
    return;
  }
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_set_angular_gradient: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_set_angular_gradient: unexpected exception");
    return;
  }
}

void native_canvas_view_clear_drawing(native_canvas_view_t canvas_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::CanvasView>(canvas_view);
  if (!self) {
    return;
  }
  try {
    self->ClearDrawing();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_clear_drawing: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_canvas_view_clear_drawing: unexpected exception");
    return;
  }
}

void native_canvas_view_free(native_canvas_view_t canvas_view) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(canvas_view);
}

