#pragma once

#include <cstdint>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace nativeapi::detail {

constexpr uint32_t kSingleInstanceMagic = 0x4E415349u;  // "NASI"
constexpr uint32_t kSingleInstanceVersion = 1u;
constexpr size_t kSingleInstanceMaxPayloadBytes = 1024 * 1024;  // 1 MiB
constexpr uint32_t kSingleInstanceMaxArgCount = 4096u;

// Derives a deterministic, filesystem- and kernel-object-safe key from an
// arbitrary UTF-8 identifier (keeping a short sanitized ASCII prefix for
// readability plus a 64-bit FNV-1a hex digest to avoid collisions and path
// length limits such as sockaddr_un::sun_path).
inline std::string MakeSingleInstanceKey(const std::string& identifier) {
  std::string prefix;
  prefix.reserve(24);
  for (unsigned char ch : identifier) {
    if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
        ch == '_' || ch == '-') {
      prefix.push_back(static_cast<char>(ch));
    } else if (!prefix.empty() && prefix.back() != '_') {
      prefix.push_back('_');
    }
    if (prefix.size() >= 24) {
      break;
    }
  }
  while (!prefix.empty() && prefix.back() == '_') {
    prefix.pop_back();
  }
  if (prefix.empty()) {
    prefix = "app";
  }

  uint64_t hash = 14695981039346656037ULL;
  for (unsigned char ch : identifier) {
    hash ^= static_cast<uint64_t>(ch);
    hash *= 1099511628211ULL;
  }

  std::ostringstream oss;
  oss << prefix << '_' << std::hex << std::setfill('0') << std::setw(16) << hash;
  return oss.str();
}

inline void AppendU32LE(std::vector<uint8_t>& out, uint32_t value) {
  out.push_back(static_cast<uint8_t>(value & 0xFFu));
  out.push_back(static_cast<uint8_t>((value >> 8) & 0xFFu));
  out.push_back(static_cast<uint8_t>((value >> 16) & 0xFFu));
  out.push_back(static_cast<uint8_t>((value >> 24) & 0xFFu));
}

inline bool ReadU32LE(const std::vector<uint8_t>& data, size_t& offset, uint32_t& out) {
  if (offset + 4 > data.size()) {
    return false;
  }
  out = static_cast<uint32_t>(data[offset]) | (static_cast<uint32_t>(data[offset + 1]) << 8) |
        (static_cast<uint32_t>(data[offset + 2]) << 16) |
        (static_cast<uint32_t>(data[offset + 3]) << 24);
  offset += 4;
  return true;
}

inline bool EncodeSingleInstancePayload(const std::vector<std::string>& arguments,
                                        const std::string& working_directory,
                                        std::vector<uint8_t>& out) {
  out.clear();
  const size_t arg_count =
      arguments.size() > kSingleInstanceMaxArgCount ? kSingleInstanceMaxArgCount : arguments.size();
  size_t total = 16 + working_directory.size();
  for (size_t i = 0; i < arg_count; ++i) {
    total += 4 + arguments[i].size();
    if (total > kSingleInstanceMaxPayloadBytes) {
      return false;
    }
  }
  if (total > kSingleInstanceMaxPayloadBytes) {
    return false;
  }

  out.reserve(total);
  AppendU32LE(out, kSingleInstanceMagic);
  AppendU32LE(out, kSingleInstanceVersion);
  AppendU32LE(out, static_cast<uint32_t>(working_directory.size()));
  out.insert(out.end(), working_directory.begin(), working_directory.end());
  AppendU32LE(out, static_cast<uint32_t>(arg_count));
  for (size_t i = 0; i < arg_count; ++i) {
    AppendU32LE(out, static_cast<uint32_t>(arguments[i].size()));
    out.insert(out.end(), arguments[i].begin(), arguments[i].end());
  }
  return true;
}

inline bool DecodeSingleInstancePayload(const std::vector<uint8_t>& data,
                                        std::vector<std::string>& arguments,
                                        std::string& working_directory) {
  arguments.clear();
  working_directory.clear();
  size_t offset = 0;
  uint32_t magic = 0;
  uint32_t version = 0;
  uint32_t cwd_len = 0;
  if (!ReadU32LE(data, offset, magic) || !ReadU32LE(data, offset, version) ||
      magic != kSingleInstanceMagic || version != kSingleInstanceVersion ||
      !ReadU32LE(data, offset, cwd_len) || offset + cwd_len > data.size()) {
    return false;
  }
  working_directory.assign(reinterpret_cast<const char*>(data.data() + offset), cwd_len);
  offset += cwd_len;

  uint32_t arg_count = 0;
  if (!ReadU32LE(data, offset, arg_count) || arg_count > kSingleInstanceMaxArgCount) {
    return false;
  }
  arguments.reserve(arg_count);
  for (uint32_t i = 0; i < arg_count; ++i) {
    uint32_t arg_len = 0;
    if (!ReadU32LE(data, offset, arg_len) || offset + arg_len > data.size()) {
      return false;
    }
    arguments.emplace_back(reinterpret_cast<const char*>(data.data() + offset), arg_len);
    offset += arg_len;
  }
  return true;
}

}  // namespace nativeapi::detail
