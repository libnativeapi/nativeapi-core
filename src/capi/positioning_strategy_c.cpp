// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "positioning_strategy_c.h"
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../placement.h"
#include "placement_c.h"
#include "../window.h"
#include "window_c.h"
#include "../positioning_strategy.h"

void native_popup_layout_result_free(native_popup_layout_result_t* value) {
  if (!value) return;
  native_rectangle_free(&value->bounds);
}

native_positioning_strategy_t native_positioning_strategy_absolute(native_point_t point) {
  return nativeapi::capi::Call<native_positioning_strategy_t>("native_positioning_strategy_absolute", 0, [&]() -> native_positioning_strategy_t {
    nativeapi::Point point_cpp = {};
    if (!try_to_cpp_point(point, point_cpp)) {
        return 0;
    }
    return nativeapi::capi::InsertValue<nativeapi::PositioningStrategy>(nativeapi::PositioningStrategy::Absolute(point_cpp));
  });
}

native_positioning_strategy_t native_positioning_strategy_cursor_position(void) {
  return nativeapi::capi::Call<native_positioning_strategy_t>("native_positioning_strategy_cursor_position", 0, [&]() -> native_positioning_strategy_t { return nativeapi::capi::InsertValue<nativeapi::PositioningStrategy>(nativeapi::PositioningStrategy::CursorPosition()); });
}

native_positioning_strategy_t native_positioning_strategy_relative_with_rect_and_offset(native_rectangle_t rect, native_point_t offset) {
  return nativeapi::capi::Call<native_positioning_strategy_t>("native_positioning_strategy_relative_with_rect_and_offset", 0, [&]() -> native_positioning_strategy_t {
    nativeapi::Rectangle rect_cpp = {};
    if (!try_to_cpp_rectangle(rect, rect_cpp)) {
        return 0;
    }
    nativeapi::Point offset_cpp = {};
    if (!try_to_cpp_point(offset, offset_cpp)) {
        return 0;
    }
    return nativeapi::capi::InsertValue<nativeapi::PositioningStrategy>(nativeapi::PositioningStrategy::Relative(rect_cpp, offset_cpp));
  });
}

native_positioning_strategy_t native_positioning_strategy_relative_with_window_and_offset(native_window_t window, native_point_t offset) {
  return nativeapi::capi::Call<native_positioning_strategy_t>("native_positioning_strategy_relative_with_window_and_offset", 0, [&]() -> native_positioning_strategy_t {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    nativeapi::Point offset_cpp = {};
    if (!try_to_cpp_point(offset, offset_cpp)) {
        return 0;
    }
    return nativeapi::capi::InsertValue<nativeapi::PositioningStrategy>(nativeapi::PositioningStrategy::Relative(window_cpp, offset_cpp));
  });
}

native_popup_layout_result_t native_positioning_strategy_compute_anchored_popup_layout(native_rectangle_t anchor_screen_rect, native_size_t popup_size, native_placement_t preferred_placement, native_rectangle_t work_area, double margin, double gap) {
  return nativeapi::capi::Call<native_popup_layout_result_t>("native_positioning_strategy_compute_anchored_popup_layout", native_popup_layout_result_t{}, [&]() -> native_popup_layout_result_t {
    nativeapi::Rectangle anchor_screen_rect_cpp = {};
    if (!try_to_cpp_rectangle(anchor_screen_rect, anchor_screen_rect_cpp)) {
        return native_popup_layout_result_t{};
    }
    nativeapi::Size popup_size_cpp = {};
    if (!try_to_cpp_size(popup_size, popup_size_cpp)) {
        return native_popup_layout_result_t{};
    }
    nativeapi::Rectangle work_area_cpp = {};
    if (!try_to_cpp_rectangle(work_area, work_area_cpp)) {
        return native_popup_layout_result_t{};
    }
    return to_c_popup_layout_result(nativeapi::PositioningStrategy::ComputeAnchoredPopupLayout(anchor_screen_rect_cpp, popup_size_cpp, to_cpp_placement(preferred_placement), work_area_cpp, margin, gap));
  });
}

native_positioning_strategy_type_t native_positioning_strategy_get_type(native_positioning_strategy_t positioning_strategy) {
  return nativeapi::capi::WithHandle<nativeapi::PositioningStrategy, native_positioning_strategy_type_t>(positioning_strategy, "native_positioning_strategy_get_type", static_cast<native_positioning_strategy_type_t>(NATIVE_POSITIONING_STRATEGY_TYPE_ABSOLUTE), [&](const auto& self) -> native_positioning_strategy_type_t { return to_c_positioning_strategy_type(self->GetType()); });
}

native_point_t native_positioning_strategy_get_absolute_position(native_positioning_strategy_t positioning_strategy) {
  return nativeapi::capi::WithHandle<nativeapi::PositioningStrategy, native_point_t>(positioning_strategy, "native_positioning_strategy_get_absolute_position", native_point_t{}, [&](const auto& self) -> native_point_t { return to_c_point(self->GetAbsolutePosition()); });
}

native_rectangle_t native_positioning_strategy_get_relative_rectangle(native_positioning_strategy_t positioning_strategy) {
  return nativeapi::capi::WithHandle<nativeapi::PositioningStrategy, native_rectangle_t>(positioning_strategy, "native_positioning_strategy_get_relative_rectangle", native_rectangle_t{}, [&](const auto& self) -> native_rectangle_t { return to_c_rectangle(self->GetRelativeRectangle()); });
}

native_point_t native_positioning_strategy_get_relative_offset(native_positioning_strategy_t positioning_strategy) {
  return nativeapi::capi::WithHandle<nativeapi::PositioningStrategy, native_point_t>(positioning_strategy, "native_positioning_strategy_get_relative_offset", native_point_t{}, [&](const auto& self) -> native_point_t { return to_c_point(self->GetRelativeOffset()); });
}

native_window_t native_positioning_strategy_get_relative_window(native_positioning_strategy_t positioning_strategy) {
  return nativeapi::capi::WithHandle<nativeapi::PositioningStrategy, native_window_t>(positioning_strategy, "native_positioning_strategy_get_relative_window", 0, [&](const auto& self) -> native_window_t { return nativeapi::capi::Insert(self->GetRelativeWindow()); });
}

void native_positioning_strategy_free(native_positioning_strategy_t positioning_strategy) { nativeapi::capi::Release(positioning_strategy); }

