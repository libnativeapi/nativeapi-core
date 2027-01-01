#pragma once

// Portable internal helpers for DeviceInfo OS API level parsing and physical
// form-factor classification. Keeps device_info decoupled from other modules.

#include <cctype>
#include <string>
#include <vector>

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

inline bool HasTokenPrefix(const std::string& token, const std::string& prefix) {
  if (token.size() <= prefix.size() || token.compare(0, prefix.size(), prefix) != 0) {
    return false;
  }
  const char next = token[prefix.size()];
  return next == '-' || next == '_';
}

inline std::string NormalizeSessionToken(const std::string& raw) {
  std::string token = TrimDeviceString(raw);
  const size_t slash = token.find_last_of('/');
  if (slash != std::string::npos) {
    token = token.substr(slash + 1);
  }
  token = DeviceToLowerAscii(token);
  constexpr const char* kDesktopSuffix = ".desktop";
  constexpr size_t kDesktopSuffixLen = 8;
  if (token.size() > kDesktopSuffixLen &&
      token.compare(token.size() - kDesktopSuffixLen, kDesktopSuffixLen, kDesktopSuffix) == 0) {
    token.resize(token.size() - kDesktopSuffixLen);
  }
  return token;
}

inline DesktopEnvironment MatchDesktopToken(const std::string& raw_token) {
  const std::string token = NormalizeSessionToken(raw_token);
  if (token.empty()) {
    return DesktopEnvironment::Unknown;
  }
  if (token == "omarchy" || HasTokenPrefix(token, "omarchy")) {
    return DesktopEnvironment::Omarchy;
  }
  if (token == "hyprland" || HasTokenPrefix(token, "hyprland")) {
    return DesktopEnvironment::Hyprland;
  }
  if (token == "unity" || token == "unity7" || token == "unity8" ||
      HasTokenPrefix(token, "unity")) {
    return DesktopEnvironment::Unity;
  }
  if (token == "cinnamon" || token == "cinnamon2d" || token == "x-cinnamon" ||
      HasTokenPrefix(token, "cinnamon")) {
    return DesktopEnvironment::Cinnamon;
  }
  if (token == "mate" || token == "ubuntu-mate" || HasTokenPrefix(token, "mate")) {
    return DesktopEnvironment::Mate;
  }
  if (token == "xfce" || token == "xfce4" || token == "xubuntu" ||
      HasTokenPrefix(token, "xfce") || HasTokenPrefix(token, "xfce4")) {
    return DesktopEnvironment::Xfce;
  }
  if (token == "lxqt" || token == "lubuntu" || HasTokenPrefix(token, "lxqt")) {
    return DesktopEnvironment::Lxqt;
  }
  if (token == "kde" || token == "plasma" || token == "plasmawayland" || token == "plasmax11" ||
      token == "kubuntu" || HasTokenPrefix(token, "kde") || HasTokenPrefix(token, "plasma")) {
    return DesktopEnvironment::Kde;
  }
  if (token == "ubuntu" || HasTokenPrefix(token, "ubuntu")) {
    return DesktopEnvironment::Ubuntu;
  }
  if (token == "gnome" || HasTokenPrefix(token, "gnome")) {
    return DesktopEnvironment::Gnome;
  }
  return DesktopEnvironment::Unknown;
}

inline DesktopEnvironment MatchDesktopList(const std::string& value) {
  DesktopEnvironment best = DesktopEnvironment::Unknown;
  size_t start = 0;
  while (start <= value.size()) {
    size_t end = value.find(':', start);
    if (end == std::string::npos) {
      end = value.size();
    }
    const DesktopEnvironment matched = MatchDesktopToken(value.substr(start, end - start));
    if (matched != DesktopEnvironment::Unknown) {
      if (best == DesktopEnvironment::Unknown) {
        best = matched;
      } else if (best == DesktopEnvironment::Gnome &&
                 (matched == DesktopEnvironment::Ubuntu || matched == DesktopEnvironment::Unity ||
                  matched == DesktopEnvironment::Mate || matched == DesktopEnvironment::Cinnamon)) {
        best = matched;
      } else if (best == DesktopEnvironment::Ubuntu &&
                 (matched == DesktopEnvironment::Unity || matched == DesktopEnvironment::Mate)) {
        best = matched;
      } else if (best == DesktopEnvironment::Hyprland && matched == DesktopEnvironment::Omarchy) {
        best = matched;
      }
    }
    if (end == value.size()) {
      break;
    }
    start = end + 1;
  }
  return best;
}

inline DesktopEnvironment MatchOsNameFallback(const std::string& os_name) {
  const std::string lower = DeviceToLowerAscii(TrimDeviceString(os_name));
  if (lower.empty()) {
    return DesktopEnvironment::Unknown;
  }
  size_t i = 0;
  while (i < lower.size()) {
    while (i < lower.size() && std::isalnum(static_cast<unsigned char>(lower[i])) == 0) {
      ++i;
    }
    const size_t start = i;
    while (i < lower.size() && std::isalnum(static_cast<unsigned char>(lower[i])) != 0) {
      ++i;
    }
    if (i > start) {
      const std::string word = lower.substr(start, i - start);
      if (word == "omarchy") {
        return DesktopEnvironment::Omarchy;
      }
      if (word == "kubuntu") {
        return DesktopEnvironment::Kde;
      }
      if (word == "xubuntu") {
        return DesktopEnvironment::Xfce;
      }
      if (word == "lubuntu") {
        return DesktopEnvironment::Lxqt;
      }
      if (word == "ubuntu") {
        return DesktopEnvironment::Ubuntu;
      }
    }
  }
  return DesktopEnvironment::Unknown;
}

// Resolves Linux DesktopEnvironment from caller-supplied KEY=value entries and OS name.
inline DesktopEnvironment ResolveDesktopEnvironment(const std::vector<std::string>& environment,
                                                    const std::string& os_name) {
  std::string xdg_current_desktop;
  std::string xdg_session_desktop;
  std::string desktop_session;
  std::string gdmsession;
  std::string omarchy_path;
  std::string omarchy_state_dir;
  std::string hyprland_sig;
  std::string kde_full_session;

  for (const std::string& entry : environment) {
    const size_t eq = entry.find('=');
    if (eq == std::string::npos || eq == 0) {
      continue;
    }
    const std::string key = entry.substr(0, eq);
    const std::string val = TrimDeviceString(entry.substr(eq + 1));
    if (key == "XDG_CURRENT_DESKTOP") {
      xdg_current_desktop = val;
    } else if (key == "XDG_SESSION_DESKTOP") {
      xdg_session_desktop = val;
    } else if (key == "DESKTOP_SESSION") {
      desktop_session = val;
    } else if (key == "GDMSESSION") {
      gdmsession = val;
    } else if (key == "OMARCHY_PATH") {
      omarchy_path = val;
    } else if (key == "OMARCHY_STATE_DIR") {
      omarchy_state_dir = val;
    } else if (key == "HYPRLAND_INSTANCE_SIGNATURE") {
      hyprland_sig = val;
    } else if (key == "KDE_FULL_SESSION") {
      kde_full_session = val;
    }
  }

  DesktopEnvironment session_de = DesktopEnvironment::Unknown;
  if (!xdg_current_desktop.empty()) {
    session_de = MatchDesktopList(xdg_current_desktop);
  }
  if (session_de == DesktopEnvironment::Unknown && !xdg_session_desktop.empty()) {
    session_de = MatchDesktopList(xdg_session_desktop);
  }
  if (session_de == DesktopEnvironment::Unknown && !desktop_session.empty()) {
    session_de = MatchDesktopList(desktop_session);
  }
  if (session_de == DesktopEnvironment::Unknown && !gdmsession.empty()) {
    session_de = MatchDesktopList(gdmsession);
  }

  const bool has_omarchy = !omarchy_path.empty() || !omarchy_state_dir.empty();
  if (has_omarchy && (session_de == DesktopEnvironment::Unknown ||
                      session_de == DesktopEnvironment::Hyprland ||
                      session_de == DesktopEnvironment::Omarchy)) {
    return DesktopEnvironment::Omarchy;
  }

  if (session_de != DesktopEnvironment::Unknown) {
    return session_de;
  }

  if (!hyprland_sig.empty()) {
    return DesktopEnvironment::Hyprland;
  }

  const std::string kde_lower = DeviceToLowerAscii(kde_full_session);
  if (!kde_lower.empty() && kde_lower != "false" && kde_lower != "0") {
    return DesktopEnvironment::Kde;
  }

  return MatchOsNameFallback(os_name);
}

}  // namespace nativeapi::detail
