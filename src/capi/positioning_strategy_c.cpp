// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "positioning_strategy_c.h"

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
#include "../placement.h"
#include "placement_c.h"
#include "../window.h"
#include "window_c.h"
#include "../positioning_strategy.h"

void native_popup_layout_result_free(native_popup_layout_result_t* value) {
  if (!value) {
    return;
  }
  native_rectangle_free(&value->bounds);
}

native_positioning_strategy_t native_positioning_strategy_absolute(native_point_t point) {
  try {
    nativeapi::Point point_cpp = {};
    if (!try_to_cpp_point(point, point_cpp)) {
        return 0;
    }
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::PositioningStrategy>(nativeapi::PositioningStrategy::Absolute(point_cpp)));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_absolute: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_absolute: unexpected exception");
    return 0;
  }
}

native_positioning_strategy_t native_positioning_strategy_cursor_position(void) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::PositioningStrategy>(nativeapi::PositioningStrategy::CursorPosition()));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_cursor_position: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_cursor_position: unexpected exception");
    return 0;
  }
}

native_positioning_strategy_t native_positioning_strategy_relative_with_rect_and_offset(native_rectangle_t rect, native_point_t offset) {
  try {
    nativeapi::Rectangle rect_cpp = {};
    if (!try_to_cpp_rectangle(rect, rect_cpp)) {
        return 0;
    }
    nativeapi::Point offset_cpp = {};
    if (!try_to_cpp_point(offset, offset_cpp)) {
        return 0;
    }
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::PositioningStrategy>(nativeapi::PositioningStrategy::Relative(rect_cpp, offset_cpp)));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_relative_with_rect_and_offset: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_relative_with_rect_and_offset: unexpected exception");
    return 0;
  }
}

native_positioning_strategy_t native_positioning_strategy_relative_with_window_and_offset(native_window_t window, native_point_t offset) {
  try {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    nativeapi::Point offset_cpp = {};
    if (!try_to_cpp_point(offset, offset_cpp)) {
        return 0;
    }
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::PositioningStrategy>(nativeapi::PositioningStrategy::Relative(window_cpp, offset_cpp)));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_relative_with_window_and_offset: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_relative_with_window_and_offset: unexpected exception");
    return 0;
  }
}

native_popup_layout_result_t native_positioning_strategy_compute_anchored_popup_layout(native_rectangle_t anchor_screen_rect, native_size_t popup_size, native_placement_t preferred_placement, native_rectangle_t work_area, double margin, double gap) {
  try {
    nativeapi::Rectangle anchor_screen_rect_cpp = {};
    if (!try_to_cpp_rectangle(anchor_screen_rect, anchor_screen_rect_cpp)) {
        native_popup_layout_result_t result = {};
        return result;
    }
    nativeapi::Size popup_size_cpp = {};
    if (!try_to_cpp_size(popup_size, popup_size_cpp)) {
        native_popup_layout_result_t result = {};
        return result;
    }
    nativeapi::Rectangle work_area_cpp = {};
    if (!try_to_cpp_rectangle(work_area, work_area_cpp)) {
        native_popup_layout_result_t result = {};
        return result;
    }
    const auto cpp_result = nativeapi::PositioningStrategy::ComputeAnchoredPopupLayout(anchor_screen_rect_cpp, popup_size_cpp, to_cpp_placement(preferred_placement), work_area_cpp, margin, gap);
    return to_c_popup_layout_result(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_compute_anchored_popup_layout: unexpected exception: " << e.what());
    native_popup_layout_result_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_compute_anchored_popup_layout: unexpected exception");
    native_popup_layout_result_t result = {};
    return result;
  }
}

native_positioning_strategy_type_t native_positioning_strategy_get_type(native_positioning_strategy_t positioning_strategy) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::PositioningStrategy>(positioning_strategy);
  if (!self) {
    return (native_positioning_strategy_type_t)NATIVE_POSITIONING_STRATEGY_TYPE_ABSOLUTE;
  }
  try {
    return to_c_positioning_strategy_type(self->GetType());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_get_type: unexpected exception: " << e.what());
    return (native_positioning_strategy_type_t)NATIVE_POSITIONING_STRATEGY_TYPE_ABSOLUTE;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_get_type: unexpected exception");
    return (native_positioning_strategy_type_t)NATIVE_POSITIONING_STRATEGY_TYPE_ABSOLUTE;
  }
}

native_point_t native_positioning_strategy_get_absolute_position(native_positioning_strategy_t positioning_strategy) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::PositioningStrategy>(positioning_strategy);
  if (!self) {
    native_point_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetAbsolutePosition();
    return to_c_point(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_get_absolute_position: unexpected exception: " << e.what());
    native_point_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_get_absolute_position: unexpected exception");
    native_point_t result = {};
    return result;
  }
}

native_rectangle_t native_positioning_strategy_get_relative_rectangle(native_positioning_strategy_t positioning_strategy) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::PositioningStrategy>(positioning_strategy);
  if (!self) {
    native_rectangle_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetRelativeRectangle();
    return to_c_rectangle(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_get_relative_rectangle: unexpected exception: " << e.what());
    native_rectangle_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_get_relative_rectangle: unexpected exception");
    native_rectangle_t result = {};
    return result;
  }
}

native_point_t native_positioning_strategy_get_relative_offset(native_positioning_strategy_t positioning_strategy) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::PositioningStrategy>(positioning_strategy);
  if (!self) {
    native_point_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetRelativeOffset();
    return to_c_point(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_get_relative_offset: unexpected exception: " << e.what());
    native_point_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_get_relative_offset: unexpected exception");
    native_point_t result = {};
    return result;
  }
}

native_window_t native_positioning_strategy_get_relative_window(native_positioning_strategy_t positioning_strategy) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::PositioningStrategy>(positioning_strategy);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetRelativeWindow());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_get_relative_window: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_positioning_strategy_get_relative_window: unexpected exception");
    return 0;
  }
}

void native_positioning_strategy_free(native_positioning_strategy_t positioning_strategy) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(positioning_strategy);
}

