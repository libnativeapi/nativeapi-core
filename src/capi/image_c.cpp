// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "image_c.h"
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../image.h"

void native_image_rgba_buffer_free(native_image_rgba_buffer_t* value) {
  if (!value) return;
  free_native_bytes(value->pixels);
  value->pixels = {nullptr, 0};
}

native_image_t native_image_from_file(const char* file_path) {
  return nativeapi::capi::Call<native_image_t>("native_image_from_file", 0, [&]() -> native_image_t { return nativeapi::capi::Insert(nativeapi::Image::FromFile(std::string(file_path ? file_path : ""))); });
}

native_image_t native_image_from_base64(const char* base64_data) {
  return nativeapi::capi::Call<native_image_t>("native_image_from_base64", 0, [&]() -> native_image_t { return nativeapi::capi::Insert(nativeapi::Image::FromBase64(std::string(base64_data ? base64_data : ""))); });
}

native_image_t native_image_from_bytes(native_bytes_view_t data) {
  return nativeapi::capi::Call<native_image_t>("native_image_from_bytes", 0, [&]() -> native_image_t {
    std::vector<uint8_t> data_cpp;
    if (!try_to_cpp_bytes(data, data_cpp)) {
        return 0;
    }
    return nativeapi::capi::Insert(nativeapi::Image::FromBytes(data_cpp));
  });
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

native_bytes_t native_image_to_png_data(native_image_t image) {
  return nativeapi::capi::WithHandle<nativeapi::Image, native_bytes_t>(image, "native_image_to_png_data", native_bytes_t{}, [&](const auto& self) -> native_bytes_t { return to_c_bytes(self->ToPngData()); });
}

native_image_t native_image_make_thumbnail(native_image_t image, int max_pixel_size) {
  return nativeapi::capi::WithHandle<nativeapi::Image, native_image_t>(image, "native_image_make_thumbnail", 0, [&](const auto& self) -> native_image_t { return nativeapi::capi::Insert(self->MakeThumbnail(max_pixel_size)); });
}

native_image_rgba_buffer_t native_image_decode_oriented_rgba(native_image_t image, int max_dimension) {
  return nativeapi::capi::WithHandle<nativeapi::Image, native_image_rgba_buffer_t>(image, "native_image_decode_oriented_rgba", native_image_rgba_buffer_t{}, [&](const auto& self) -> native_image_rgba_buffer_t { return to_c_image_rgba_buffer(self->DecodeOrientedRGBA(max_dimension)); });
}

bool native_image_save_to_file(native_image_t image, const char* file_path) {
  return nativeapi::capi::WithHandle<nativeapi::Image, bool>(image, "native_image_save_to_file", false, [&](const auto& self) -> bool { return self->SaveToFile(std::string(file_path ? file_path : "")); });
}

void* native_image_get_native_object(native_image_t image) { return nativeapi::capi::GetNativeObject<nativeapi::Image>(image); }
void native_image_free(native_image_t image) { nativeapi::capi::Release(image); }

