#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <unordered_map>
#include <vector>

#include "shortcut_native_key.h"

namespace nativeapi::detail {

inline std::string ShortcutToLowerAscii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return value;
}

inline std::string ShortcutTrimAscii(const std::string& value) {
  size_t begin = 0;
  while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin]))) {
    ++begin;
  }
  size_t end = value.size();
  while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) {
    --end;
  }
  return value.substr(begin, end - begin);
}

// Normalizes a lowercased modifier token to its canonical short form:
// "ctrl", "alt", "shift", "cmd", "super", "cmdorctrl", "capslock", or "fn".
// Returns an empty string if the token is not a recognized modifier.
inline std::string CanonicalizeShortcutModifier(const std::string& token) {
  if (token == "ctrl" || token == "control") return "ctrl";
  if (token == "alt" || token == "option" || token == "opt") return "alt";
  if (token == "shift") return "shift";
  if (token == "cmd" || token == "command") return "cmd";
  if (token == "super" || token == "meta" || token == "win" || token == "windows") return "super";
  if (token == "cmdorctrl" || token == "commandorcontrol") return "cmdorctrl";
  if (token == "capslock") return "capslock";
  if (token == "fn") return "fn";
  return {};
}

// Normalizes a lowercased key token so common aliases resolve to the canonical
// key names understood by every platform table.
inline std::string CanonicalizeShortcutKey(const std::string& token) {
  static const std::unordered_map<std::string, std::string> kKeyAliases = {
      {"uparrow", "up"},
      {"downarrow", "down"},
      {"leftarrow", "left"},
      {"rightarrow", "right"},
      {"deleteforward", "forwarddelete"},
      {"keypad0", "num0"},
      {"keypad1", "num1"},
      {"keypad2", "num2"},
      {"keypad3", "num3"},
      {"keypad4", "num4"},
      {"keypad5", "num5"},
      {"keypad6", "num6"},
      {"keypad7", "num7"},
      {"keypad8", "num8"},
      {"keypad9", "num9"},
      {"keypaddecimal", "numdec"},
      {"keypadplus", "numadd"},
      {"keypadminus", "numsub"},
      {"keypadmultiply", "nummult"},
      {"keypaddivide", "numdiv"},
      {"keypadenter", "numenter"},
  };
  auto it = kKeyAliases.find(token);
  if (it != kKeyAliases.end()) {
    return it->second;
  }
  return token;
}

// Splits an accelerator string on '+', trimming optional ASCII whitespace around
// separators while rejecting empty tokens (e.g. "Ctrl+", "Ctrl++") and tokens
// containing internal whitespace (e.g. "Ctrl Shift A").
inline bool SplitShortcutAcceleratorStrict(const std::string& accelerator,
                                           std::vector<std::string>& parts) {
  parts.clear();
  if (accelerator.empty()) {
    return false;
  }
  size_t start = 0;
  while (true) {
    const size_t plus = accelerator.find('+', start);
    const std::string raw =
        accelerator.substr(start, plus == std::string::npos ? std::string::npos : plus - start);
    std::string trimmed = ShortcutTrimAscii(raw);
    if (trimmed.empty()) {
      parts.clear();
      return false;
    }
    for (unsigned char ch : trimmed) {
      if (std::isspace(ch)) {
        parts.clear();
        return false;
      }
    }
    parts.push_back(ShortcutToLowerAscii(std::move(trimmed)));
    if (plus == std::string::npos) {
      break;
    }
    start = plus + 1;
  }
  return !parts.empty();
}

// Parses an accelerator into canonical modifier tokens and a canonical key token.
// Modifiers must appear before the final key token.
inline bool ParseCanonicalShortcutAccelerator(const std::string& accelerator,
                                              std::vector<std::string>& modifiers,
                                              std::string& key_token,
                                              bool allow_capslock = true,
                                              bool allow_fn = true) {
  modifiers.clear();
  key_token.clear();

  std::vector<std::string> parts;
  if (!SplitShortcutAcceleratorStrict(accelerator, parts)) {
    return false;
  }

  for (size_t i = 0; i + 1 < parts.size(); ++i) {
    const std::string mod = CanonicalizeShortcutModifier(parts[i]);
    if (mod.empty()) {
      modifiers.clear();
      return false;
    }
    if ((mod == "capslock" && !allow_capslock) || (mod == "fn" && !allow_fn)) {
      modifiers.clear();
      return false;
    }
    modifiers.push_back(mod);
  }

  // The final segment must be a key, not a lone modifier.
  if (!CanonicalizeShortcutModifier(parts.back()).empty()) {
    modifiers.clear();
    return false;
  }

  key_token = CanonicalizeShortcutKey(parts.back());
  return !key_token.empty();
}

inline bool IsValidCanonicalShortcutKey(const std::string& key_token) {
  if (key_token.empty()) {
    return false;
  }
  if (key_token.size() == 1) {
    const unsigned char ch = static_cast<unsigned char>(key_token[0]);
    if (std::isalnum(ch)) {
      return true;
    }
    switch (ch) {
      case ',':
      case '.':
      case '/':
      case '\\':
      case ';':
      case '\'':
      case '[':
      case ']':
      case '`':
      case '=':
      case '-':
        return true;
      default:
        return false;
    }
  }
  if (key_token[0] == 'f' && key_token.size() >= 2 && key_token.size() <= 3 &&
      key_token[1] != '0' &&
      std::all_of(key_token.begin() + 1, key_token.end(),
                  [](unsigned char ch) { return std::isdigit(ch); })) {
    const int num = std::stoi(key_token.substr(1));
    return num >= 1 && num <= 24;
  }
  if (key_token.size() == 4 && key_token.compare(0, 3, "num") == 0 &&
      key_token[3] >= '0' && key_token[3] <= '9') {
    return true;
  }
  if (key_token.compare(0, 9, "nativekey") == 0) {
    uint32_t keycode = 0;
    return ParseNativeShortcutKey(key_token, keycode);
  }
  if (key_token.compare(0, 14, "nativemediakey") == 0) {
    const size_t digits = key_token.size() - 14;
    return digits >= 1 && digits <= 10 &&
           std::all_of(key_token.begin() + 14, key_token.end(),
                       [](unsigned char ch) { return std::isdigit(ch); });
  }
  static const std::unordered_map<std::string, bool> kNamedKeys = {
      {"numdec", true},           {"numadd", true},
      {"numsub", true},           {"nummult", true},
      {"numdiv", true},           {"numenter", true},
      {"space", true},            {"tab", true},
      {"enter", true},            {"return", true},
      {"escape", true},           {"esc", true},
      {"backspace", true},        {"forwarddelete", true},
      {"delete", true},           {"insert", true},
      {"help", true},             {"home", true},
      {"end", true},              {"pageup", true},
      {"pagedown", true},         {"up", true},
      {"down", true},             {"left", true},
      {"right", true},            {"plus", true},
      {"minus", true},            {"equal", true},
      {"comma", true},            {"period", true},
      {"slash", true},            {"backslash", true},
      {"semicolon", true},        {"quote", true},
      {"leftbracket", true},      {"rightbracket", true},
      {"grave", true},            {"backquote", true},
      {"mediaplaypause", true},   {"medianexttrack", true},
      {"mediaprevioustrack", true}, {"mediafastforward", true},
      {"mediarewind", true},      {"volumeup", true},
      {"volumedown", true},       {"volumemute", true},
      {"brightnessup", true},     {"brightnessdown", true},
      {"eject", true},
  };
  return kNamedKeys.find(key_token) != kNamedKeys.end();
}

}  // namespace nativeapi::detail
