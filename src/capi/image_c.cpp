// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "image_c.h"
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../image.h"

native_image_t native_image_from_file(const char* file_path) {
  return nativeapi::capi::Call<native_image_t>("native_image_from_file", 0, [&]() -> native_image_t { return nativeapi::capi::Insert(nativeapi::Image::FromFile(std::string(file_path ? file_path : ""))); });
}

native_image_t native_image_from_base64(const char* base64_data) {
  return nativeapi::capi::Call<native_image_t>("native_image_from_base64", 0, [&]() -> native_image_t { return nativeapi::capi::Insert(nativeapi::Image::FromBase64(std::string(base64_data ? base64_data : ""))); });
}

native_size_t native_image_get_size(native_image_t image) {
  return nativeapi::capi::WithHandle<nativeapi::Image, native_size_t>(image, "native_image_get_size", native_size_t{}, [&](const auto& self) -> native_size_t { return to_c_size(self->GetSize()); });
}

char* native_image_get_format(native_image_t image) {
  return nativeapi::capi::WithHandle<nativeapi::Image, char*>(image, "native_image_get_format", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetFormat()); });
}

char* native_image_to_base64(native_image_t image) {
  return nativeapi::capi::WithHandle<nativeapi::Image, char*>(image, "native_image_to_base64", nullptr, [&](const auto& self) -> char* { return to_c_str(self->ToBase64()); });
}

bool native_image_save_to_file(native_image_t image, const char* file_path) {
  return nativeapi::capi::WithHandle<nativeapi::Image, bool>(image, "native_image_save_to_file", false, [&](const auto& self) -> bool { return self->SaveToFile(std::string(file_path ? file_path : "")); });
}

void* native_image_get_native_object(native_image_t image) { return nativeapi::capi::GetNativeObject<nativeapi::Image>(image); }
void native_image_free(native_image_t image) { nativeapi::capi::Release(image); }

