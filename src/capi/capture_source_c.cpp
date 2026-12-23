// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "capture_source_c.h"
#include "capi_helpers.h"
#include "../display.h"
#include "display_c.h"
#include "../window.h"
#include "window_c.h"
#include "../capture_source.h"

native_capture_source_t native_capture_source_from_display(native_display_t display) {
  return nativeapi::capi::Call<native_capture_source_t>("native_capture_source_from_display", 0, [&]() -> native_capture_source_t {
    auto display_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Display>(display);
    return nativeapi::capi::Insert(nativeapi::CaptureSource::FromDisplay(display_cpp));
  });
}

native_capture_source_t native_capture_source_from_window(native_window_t window) {
  return nativeapi::capi::Call<native_capture_source_t>("native_capture_source_from_window", 0, [&]() -> native_capture_source_t {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    return nativeapi::capi::Insert(nativeapi::CaptureSource::FromWindow(window_cpp));
  });
}

native_capture_source_type_t native_capture_source_get_type(native_capture_source_t capture_source) {
  return nativeapi::capi::WithHandle<nativeapi::CaptureSource, native_capture_source_type_t>(capture_source, "native_capture_source_get_type", static_cast<native_capture_source_type_t>(NATIVE_CAPTURE_SOURCE_TYPE_NONE), [&](const auto& self) -> native_capture_source_type_t { return to_c_capture_source_type(self->GetType()); });
}

char* native_capture_source_get_name(native_capture_source_t capture_source) {
  return nativeapi::capi::WithHandle<nativeapi::CaptureSource, char*>(capture_source, "native_capture_source_get_name", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetName()); });
}

void native_capture_source_free(native_capture_source_t capture_source) { nativeapi::capi::Release(capture_source); }

