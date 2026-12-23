// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "color_c.h"
#include "capi_helpers.h"
#include "../foundation/color.h"

const native_color_t NATIVE_COLOR_TRANSPARENT = to_c_color(nativeapi::Color::Transparent);
const native_color_t NATIVE_COLOR_BLACK = to_c_color(nativeapi::Color::Black);
const native_color_t NATIVE_COLOR_WHITE = to_c_color(nativeapi::Color::White);
const native_color_t NATIVE_COLOR_RED = to_c_color(nativeapi::Color::Red);
const native_color_t NATIVE_COLOR_GREEN = to_c_color(nativeapi::Color::Green);
const native_color_t NATIVE_COLOR_BLUE = to_c_color(nativeapi::Color::Blue);
const native_color_t NATIVE_COLOR_YELLOW = to_c_color(nativeapi::Color::Yellow);
const native_color_t NATIVE_COLOR_CYAN = to_c_color(nativeapi::Color::Cyan);
const native_color_t NATIVE_COLOR_MAGENTA = to_c_color(nativeapi::Color::Magenta);

native_color_t native_color_from_rgba(unsigned char red, unsigned char green, unsigned char blue, unsigned char alpha) {
  return nativeapi::capi::Call<native_color_t>("native_color_from_rgba", native_color_t{}, [&]() -> native_color_t { return to_c_color(nativeapi::Color::FromRGBA(red, green, blue, alpha)); });
}

native_color_t native_color_from_hex(const char* hex) {
  return nativeapi::capi::Call<native_color_t>("native_color_from_hex", native_color_t{}, [&]() -> native_color_t { return to_c_color(nativeapi::Color::FromHex(hex)); });
}

unsigned int native_color_to_rgba(native_color_t color) {
  return nativeapi::capi::Call<unsigned int>("native_color_to_rgba", 0, [&]() -> unsigned int {
    const auto self = to_cpp_color(color);
    return self.ToRGBA();
  });
}

unsigned int native_color_to_argb(native_color_t color) {
  return nativeapi::capi::Call<unsigned int>("native_color_to_argb", 0, [&]() -> unsigned int {
    const auto self = to_cpp_color(color);
    return self.ToARGB();
  });
}

void native_color_free(native_color_t* value) { (void)value; }

