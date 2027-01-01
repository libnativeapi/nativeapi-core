#pragma once

// Portable internal helpers for DeviceInfo OS API level parsing and physical
// form-factor classification. Keeps device_info decoupled from other modules.

#include <cctype>
#include <string>

#include "../../device_info.h"

namespace nativeapi::detail {

inline std::string TrimDeviceString(const std::string& input) {
  size_t start = 0;
  while (start < input.size() &&
         std::isspace(static_cast<unsigned char>(input[start])) != 0) {
    ++start;
  }
  size_t end = input.size();
  while (end > start &&
         std::isspace(static_cast<unsigned char>(input[end - 1])) != 0) {
    --end;
  }
  return input.substr(start, end - start);
}

inline std::string DeviceToLowerAscii(std::string value) {
  for (char& ch : value) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return value;
}

// Parses a leading non-negative integer from a version string (e.g. "24.04" -> 24).
inline int ParseMajorVersionNumber(const std::string& version) {
  size_t i = 0;
  while (i < version.size() &&
         std::isdigit(static_cast<unsigned char>(version[i])) == 0) {
    ++i;
  }
  if (i >= version.size()) {
    return 0;
  }
  int result = 0;
  while (i < version.size() &&
         std::isdigit(static_cast<unsigned char>(version[i])) != 0) {
    const int digit = version[i] - '0';
    if (result > (1000000 - digit) / 10) {
      break;
    }
    result = result * 10 + digit;
    ++i;
  }
  return result;
}

// Classifies Android hardware features, smallest screen width (dp), and
// ro.build.characteristics into DeviceFormFactor.
inline DeviceFormFactor ClassifyAndroidFormFactor(bool is_watch,
                                                  bool is_tv,
                                                  bool is_foldable,
                                                  bool is_pc,
                                                  int smallest_screen_width_dp,
                                                  const std::string& build_characteristics,
                                                  bool has_context) {
  if (is_watch) {
    return DeviceFormFactor::Wearable;
  }
  if (is_tv) {
    return DeviceFormFactor::Tv;
  }
  if (is_foldable) {
    return DeviceFormFactor::Foldable;
  }
  if (is_pc) {
    return DeviceFormFactor::Desktop;
  }
  if (smallest_screen_width_dp >= 600) {
    return DeviceFormFactor::Tablet;
  }

  const std::string lower = DeviceToLowerAscii(build_characteristics);
  if (lower.find("watch") != std::string::npos) {
    return DeviceFormFactor::Wearable;
  }
  if (lower.find("tv") != std::string::npos) {
    return DeviceFormFactor::Tv;
  }
  if (lower.find("tablet") != std::string::npos) {
    return DeviceFormFactor::Tablet;
  }
  if (has_context || smallest_screen_width_dp > 0 || !lower.empty()) {
    return DeviceFormFactor::Phone;
  }
  return DeviceFormFactor::Unknown;
}

// Classifies OpenHarmony OH_GetDeviceType() + foldable state into DeviceFormFactor.
inline DeviceFormFactor ClassifyOhosFormFactor(const std::string& device_type, bool is_foldable) {
  const std::string lower = DeviceToLowerAscii(TrimDeviceString(device_type));
  if (lower == "2in1" || lower == "pc" || lower == "desktop") {
    return DeviceFormFactor::Desktop;
  }
  if (lower == "wearable" || lower == "litewearable") {
    return DeviceFormFactor::Wearable;
  }
  if (lower == "tv") {
    return DeviceFormFactor::Tv;
  }
  if (is_foldable || lower == "foldable") {
    return DeviceFormFactor::Foldable;
  }
  if (lower == "tablet") {
    return DeviceFormFactor::Tablet;
  }
  if (lower == "phone" || lower == "default") {
    return DeviceFormFactor::Phone;
  }
  return DeviceFormFactor::Unknown;
}

}  // namespace nativeapi::detail
