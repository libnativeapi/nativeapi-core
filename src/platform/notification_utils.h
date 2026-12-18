#pragma once

#include <string>
#include <vector>

namespace nativeapi::detail {
inline std::vector<std::string> NotificationButtons(const std::string& label) {
  if (label.empty())
    return {};
  return {label};
}

// Keep the original single-button activation argument intact. Encode UTF-8
// bytes, including '+' and '&', so arbitrary identifiers round-trip as queries.
inline std::string NotificationArgument(const std::string& tag, int index = -1) {
  constexpr char hex[] = "0123456789ABCDEF";
  std::string value = "tag=";
  for (unsigned char c : tag) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
        c == '_' || c == '.') {
      value += c;
    } else {
      value += '%';
      value += hex[c >> 4];
      value += hex[c & 15];
    }
  }
  value += index < 0 ? "&action=open" : "&action=button";
  if (index > 0)
    value += "&index=" + std::to_string(index);
  return value;
}
}  // namespace nativeapi::detail
