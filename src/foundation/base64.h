#pragma once

#include <cstdint>
#include <string>

namespace nativeapi::detail {
inline std::string Base64(const unsigned char* bytes, size_t size) {
  if (!bytes || size == 0) {
    return {};
  }
  static constexpr char alphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const size_t full_groups = size / 3;
  const size_t rem = size % 3;
  std::string result((full_groups + (rem ? 1 : 0)) * 4, '\0');
  char* out = result.data();
  const unsigned char* in = bytes;
  for (size_t g = 0; g < full_groups; ++g) {
    const uint32_t value = (static_cast<uint32_t>(in[0]) << 16) |
                           (static_cast<uint32_t>(in[1]) << 8) |
                           static_cast<uint32_t>(in[2]);
    out[0] = alphabet[(value >> 18) & 63];
    out[1] = alphabet[(value >> 12) & 63];
    out[2] = alphabet[(value >> 6) & 63];
    out[3] = alphabet[value & 63];
    in += 3;
    out += 4;
  }
  if (rem == 1) {
    const uint32_t value = static_cast<uint32_t>(in[0]) << 16;
    out[0] = alphabet[(value >> 18) & 63];
    out[1] = alphabet[(value >> 12) & 63];
    out[2] = '=';
    out[3] = '=';
  } else if (rem == 2) {
    const uint32_t value =
        (static_cast<uint32_t>(in[0]) << 16) | (static_cast<uint32_t>(in[1]) << 8);
    out[0] = alphabet[(value >> 18) & 63];
    out[1] = alphabet[(value >> 12) & 63];
    out[2] = alphabet[(value >> 6) & 63];
    out[3] = '=';
  }
  return result;
}

}  // namespace nativeapi::detail
