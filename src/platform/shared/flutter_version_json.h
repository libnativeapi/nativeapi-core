#pragma once

#include <cctype>
#include <fstream>
#include <sstream>
#include <string>

namespace nativeapi::detail {

struct FlutterVersionMetadata {
  std::string app_name;
  std::string package_name;
  std::string version;
  std::string build_number;
};

// Splits a Flutter/semver version string like "1.2.3+45" or "1.2.3-beta.1+45"
// into (version, build_number). If there is no '+', checks for a 4-part Windows
// numeric version "a.b.c.d" and splits into ("a.b.c", "d"). Otherwise leaves
// build_number empty.
inline void SplitVersionAndBuildNumber(const std::string& raw,
                                       std::string& out_version,
                                       std::string& out_build_number) {
  auto trim = [](const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
      ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
      --end;
    }
    return s.substr(start, end - start);
  };

  const std::string value = trim(raw);
  out_version.clear();
  out_build_number.clear();
  if (value.empty()) {
    return;
  }

  const size_t plus = value.find('+');
  if (plus != std::string::npos) {
    out_version = trim(value.substr(0, plus));
    out_build_number = trim(value.substr(plus + 1));
    return;
  }

  // Handle 4-component numeric Windows versions like "1.2.3.4" -> ("1.2.3", "4").
  int dots = 0;
  size_t last_dot = std::string::npos;
  bool numeric_dotted = true;
  for (size_t i = 0; i < value.size(); ++i) {
    const unsigned char ch = static_cast<unsigned char>(value[i]);
    if (ch == '.') {
      ++dots;
      last_dot = i;
    } else if (!std::isdigit(ch)) {
      numeric_dotted = false;
      break;
    }
  }
  if (numeric_dotted && dots == 3 && last_dot != std::string::npos && last_dot + 1 < value.size()) {
    out_version = value.substr(0, last_dot);
    out_build_number = value.substr(last_dot + 1);
    return;
  }

  out_version = value;
}

inline void AppendUtf8CodePoint(std::string& out, uint32_t cp) {
  if (cp <= 0x7F) {
    out.push_back(static_cast<char>(cp));
  } else if (cp <= 0x7FF) {
    out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp <= 0xFFFF) {
    out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp <= 0x10FFFF) {
    out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

inline bool ParseJsonStringAt(const std::string& json, size_t& pos, std::string& out) {
  if (pos >= json.size() || json[pos] != '"') {
    return false;
  }
  ++pos;
  out.clear();
  while (pos < json.size()) {
    char ch = json[pos++];
    if (ch == '"') {
      return true;
    }
    if (ch == '\\') {
      if (pos >= json.size()) {
        return false;
      }
      char esc = json[pos++];
      switch (esc) {
        case '"': out.push_back('"'); break;
        case '\\': out.push_back('\\'); break;
        case '/': out.push_back('/'); break;
        case 'b': out.push_back('\b'); break;
        case 'f': out.push_back('\f'); break;
        case 'n': out.push_back('\n'); break;
        case 'r': out.push_back('\r'); break;
        case 't': out.push_back('\t'); break;
        case 'u': {
          if (pos + 4 > json.size()) return false;
          uint32_t cp = 0;
          for (int i = 0; i < 4; ++i) {
            char h = json[pos++];
            cp <<= 4;
            if (h >= '0' && h <= '9') cp |= static_cast<uint32_t>(h - '0');
            else if (h >= 'a' && h <= 'f') cp |= static_cast<uint32_t>(10 + h - 'a');
            else if (h >= 'A' && h <= 'F') cp |= static_cast<uint32_t>(10 + h - 'A');
            else return false;
          }
          AppendUtf8CodePoint(out, cp);
          break;
        }
        default:
          out.push_back(esc);
          break;
      }
    } else {
      out.push_back(ch);
    }
  }
  return false;
}

// Parses Flutter's generated data/flutter_assets/version.json:
// {"app_name":"...","version":"...","build_number":"...","package_name":"..."}
inline bool ParseFlutterVersionJson(const std::string& json, FlutterVersionMetadata& out) {
  out = FlutterVersionMetadata{};
  size_t pos = 0;
  auto skip_ws = [&]() {
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) {
      ++pos;
    }
  };
  skip_ws();
  if (pos >= json.size() || json[pos] != '{') {
    return false;
  }
  ++pos;
  bool parsed_any = false;
  while (pos < json.size()) {
    skip_ws();
    if (pos >= json.size() || json[pos] == '}') {
      break;
    }
    std::string key;
    if (!ParseJsonStringAt(json, pos, key)) {
      return parsed_any;
    }
    skip_ws();
    if (pos >= json.size() || json[pos] != ':') {
      return parsed_any;
    }
    ++pos;
    skip_ws();
    if (pos < json.size() && json[pos] == '"') {
      std::string value;
      if (!ParseJsonStringAt(json, pos, value)) {
        return parsed_any;
      }
      parsed_any = true;
      if (key == "app_name") {
        out.app_name = value;
      } else if (key == "package_name") {
        out.package_name = value;
      } else if (key == "version") {
        out.version = value;
      } else if (key == "build_number") {
        out.build_number = value;
      }
    } else {
      // Skip non-string primitive values (null, number, bool) cleanly.
      while (pos < json.size() && json[pos] != ',' && json[pos] != '}') {
        ++pos;
      }
    }
    skip_ws();
    if (pos < json.size() && json[pos] == ',') {
      ++pos;
    }
  }

  if (!out.version.empty() && out.build_number.empty()) {
    std::string split_ver;
    std::string split_build;
    SplitVersionAndBuildNumber(out.version, split_ver, split_build);
    if (!split_build.empty()) {
      out.version = split_ver;
      out.build_number = split_build;
    }
  }
  return parsed_any;
}

inline bool LoadFlutterVersionJsonFile(const std::string& file_path, FlutterVersionMetadata& out) {
  std::ifstream file(file_path, std::ios::in | std::ios::binary);
  if (!file.is_open()) {
    return false;
  }
  std::ostringstream ss;
  ss << file.rdbuf();
  return ParseFlutterVersionJson(ss.str(), out);
}

}  // namespace nativeapi::detail
