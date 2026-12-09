// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "window_shadow_c.h"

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
#include "../window_shadow.h"

native_window_shadow_t native_window_shadow_create(void) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::WindowShadow>());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_shadow_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_shadow_create: unexpected exception");
    return 0;
  }
}

void native_window_shadow_set_color(native_window_shadow_t window_shadow, native_color_t color) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowShadow>(window_shadow);
  if (!self) {
    return;
  }
  try {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetColor(color_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_shadow_set_color: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_shadow_set_color: unexpected exception");
    return;
  }
}

native_color_t native_window_shadow_get_color(native_window_shadow_t window_shadow) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowShadow>(window_shadow);
  if (!self) {
    native_color_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetColor();
    return to_c_color(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_shadow_get_color: unexpected exception: " << e.what());
    native_color_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_shadow_get_color: unexpected exception");
    native_color_t result = {};
    return result;
  }
}

bool native_window_shadow_set_blur_radius(native_window_shadow_t window_shadow, double radius) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowShadow>(window_shadow);
  if (!self) {
    return false;
  }
  try {
    return self->SetBlurRadius(radius);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_shadow_set_blur_radius: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_shadow_set_blur_radius: unexpected exception");
    return false;
  }
}

double native_window_shadow_get_blur_radius(native_window_shadow_t window_shadow) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowShadow>(window_shadow);
  if (!self) {
    return 0;
  }
  try {
    return self->GetBlurRadius();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_shadow_get_blur_radius: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_shadow_get_blur_radius: unexpected exception");
    return 0;
  }
}

bool native_window_shadow_set_offset(native_window_shadow_t window_shadow, native_point_t offset) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowShadow>(window_shadow);
  if (!self) {
    return false;
  }
  try {
    nativeapi::Point offset_cpp = {};
    if (!try_to_cpp_point(offset, offset_cpp)) {
        return false;
    }
    return self->SetOffset(offset_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_shadow_set_offset: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_shadow_set_offset: unexpected exception");
    return false;
  }
}

native_point_t native_window_shadow_get_offset(native_window_shadow_t window_shadow) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowShadow>(window_shadow);
  if (!self) {
    native_point_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetOffset();
    return to_c_point(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_shadow_get_offset: unexpected exception: " << e.what());
    native_point_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_shadow_get_offset: unexpected exception");
    native_point_t result = {};
    return result;
  }
}

void native_window_shadow_free(native_window_shadow_t window_shadow) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(window_shadow);
}

