#pragma once

#include <cstdint>
#include <string>

namespace nativeapi::detail {
inline std::string Base64(const unsigned char* bytes, size_t size) {
  static constexpr char alphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string result;
  result.reserve((size + 2) / 3 * 4);
  for (size_t i = 0; i < size; i += 3) {
    uint32_t value = static_cast<uint32_t>(bytes[i]) << 16;
    if (i + 1 < size)
      value |= static_cast<uint32_t>(bytes[i + 1]) << 8;
    if (i + 2 < size)
      value |= bytes[i + 2];
    result += alphabet[(value >> 18) & 63];
    result += alphabet[(value >> 12) & 63];
    result += i + 1 < size ? alphabet[(value >> 6) & 63] : '=';
    result += i + 2 < size ? alphabet[value & 63] : '=';
  }
  return result;
}

}  // namespace nativeapi::detail
