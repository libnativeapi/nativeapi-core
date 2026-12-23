// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "window_shape_c.h"
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../window_shape.h"

native_window_shape_t native_window_shape_create(void) {
  return nativeapi::capi::Call<native_window_shape_t>("native_window_shape_create", 0, [&]() -> native_window_shape_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::WindowShape>()); });
}

bool native_window_shape_add_point(native_window_shape_t window_shape, native_point_t point) {
  return nativeapi::capi::WithHandle<nativeapi::WindowShape, bool>(window_shape, "native_window_shape_add_point", false, [&](const auto& self) -> bool {
    nativeapi::Point point_cpp = {};
    if (!try_to_cpp_point(point, point_cpp)) {
        return false;
    }
    return self->AddPoint(point_cpp);
  });
}

void native_window_shape_clear(native_window_shape_t window_shape) {
  nativeapi::capi::WithHandleVoid<nativeapi::WindowShape>(window_shape, "native_window_shape_clear", [&](const auto& self) { self->Clear(); });
}

unsigned long native_window_shape_get_point_count(native_window_shape_t window_shape) {
  return nativeapi::capi::WithHandle<nativeapi::WindowShape, unsigned long>(window_shape, "native_window_shape_get_point_count", 0, [&](const auto& self) -> unsigned long { return self->GetPointCount(); });
}

native_point_t native_window_shape_get_point_at(native_window_shape_t window_shape, unsigned long index) {
  return nativeapi::capi::WithHandle<nativeapi::WindowShape, native_point_t>(window_shape, "native_window_shape_get_point_at", native_point_t{}, [&](const auto& self) -> native_point_t { return to_c_point(self->GetPointAt(index)); });
}

void native_window_shape_free(native_window_shape_t window_shape) { nativeapi::capi::Release(window_shape); }

