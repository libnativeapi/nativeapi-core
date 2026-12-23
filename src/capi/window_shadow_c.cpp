// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "window_shadow_c.h"
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../foundation/color.h"
#include "color_c.h"
#include "../window_shadow.h"

native_window_shadow_t native_window_shadow_create(void) {
  return nativeapi::capi::Call<native_window_shadow_t>("native_window_shadow_create", 0, [&]() -> native_window_shadow_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::WindowShadow>()); });
}

void native_window_shadow_set_color(native_window_shadow_t window_shadow, native_color_t color) {
  nativeapi::capi::WithHandleVoid<nativeapi::WindowShadow>(window_shadow, "native_window_shadow_set_color", [&](const auto& self) {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetColor(color_cpp);
  });
}

native_color_t native_window_shadow_get_color(native_window_shadow_t window_shadow) {
  return nativeapi::capi::WithHandle<nativeapi::WindowShadow, native_color_t>(window_shadow, "native_window_shadow_get_color", native_color_t{}, [&](const auto& self) -> native_color_t { return to_c_color(self->GetColor()); });
}

bool native_window_shadow_set_blur_radius(native_window_shadow_t window_shadow, double radius) {
  return nativeapi::capi::WithHandle<nativeapi::WindowShadow, bool>(window_shadow, "native_window_shadow_set_blur_radius", false, [&](const auto& self) -> bool { return self->SetBlurRadius(radius); });
}

double native_window_shadow_get_blur_radius(native_window_shadow_t window_shadow) {
  return nativeapi::capi::WithHandle<nativeapi::WindowShadow, double>(window_shadow, "native_window_shadow_get_blur_radius", 0, [&](const auto& self) -> double { return self->GetBlurRadius(); });
}

bool native_window_shadow_set_offset(native_window_shadow_t window_shadow, native_point_t offset) {
  return nativeapi::capi::WithHandle<nativeapi::WindowShadow, bool>(window_shadow, "native_window_shadow_set_offset", false, [&](const auto& self) -> bool {
    nativeapi::Point offset_cpp = {};
    if (!try_to_cpp_point(offset, offset_cpp)) {
        return false;
    }
    return self->SetOffset(offset_cpp);
  });
}

native_point_t native_window_shadow_get_offset(native_window_shadow_t window_shadow) {
  return nativeapi::capi::WithHandle<nativeapi::WindowShadow, native_point_t>(window_shadow, "native_window_shadow_get_offset", native_point_t{}, [&](const auto& self) -> native_point_t { return to_c_point(self->GetOffset()); });
}

void native_window_shadow_free(native_window_shadow_t window_shadow) { nativeapi::capi::Release(window_shadow); }

