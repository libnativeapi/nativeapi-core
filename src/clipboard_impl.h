#pragma once

// Internal platform seam; not part of the exported API.
#include "clipboard.h"
#include "foundation/base64.h"
#include "foundation/dispatcher.h"
#include "image.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace nativeapi {

enum class ClipboardReadFormat { None, Text, Html, Rtf, Image, FilePaths, ImageFile };

class Clipboard::Impl {
 public:
  explicit Impl(Clipboard* owner);
  ~Impl();
  void Read(unsigned mask, std::function<void(bool, ClipboardData)> callback);
  void ReadCustomFormatBase64(const std::string& format,
                              std::function<void(bool, std::optional<std::string>)> callback);
  bool Write(const ClipboardData& data);
#if defined(__wasi__)
  void WriteAsync(const ClipboardData& data, std::function<void(bool)> callback);
#endif
  bool WriteCustomFormatBase64(const std::string& format, const std::string& base64_data);
  int64_t GetChangeCount() const;
  bool IsConcealed() const;
  bool HasFormat(ClipboardReadFormat format) const;
  bool HasCustomFormat(const std::string& format) const;
  bool Start();
  void Stop();
  void Changed() { owner->EmitAsync<ClipboardChangedEvent>(); }

  static constexpr unsigned Bit(ClipboardReadFormat format) {
    return 1u << static_cast<unsigned>(format);
  }
  static constexpr unsigned All = 62;
  Clipboard* owner;
  bool monitoring = false;
  struct Platform;
  std::unique_ptr<Platform> platform;
};

class ClipboardScope::Impl {
 public:
  Impl();
  ~Impl();
  static std::unique_ptr<Impl> CreateUnique();
  static std::unique_ptr<Impl> FromName(const std::string& name);

  void AttachOwner(ClipboardScope* scope) { owner = scope; }
  std::string GetName() const;
  bool IsUnique() const;
  bool IsReleased() const;
  void Release();

  void Read(unsigned mask, std::function<void(bool, ClipboardData)> callback);
  void ReadCustomFormatBase64(const std::string& format,
                              std::function<void(bool, std::optional<std::string>)> callback);
  bool Write(const ClipboardData& data);
  bool WriteCustomFormatBase64(const std::string& format, const std::string& base64_data);
  int64_t GetChangeCount() const;
  bool IsConcealed() const;
  bool HasFormat(ClipboardReadFormat format) const;
  bool HasCustomFormat(const std::string& format) const;
  bool Start();
  void Stop();
  void Changed() {
    if (owner)
      owner->EmitAsync<ClipboardChangedEvent>();
  }

  ClipboardScope* owner = nullptr;
  bool monitoring = false;
  struct Platform;
  std::unique_ptr<Platform> platform;
};

namespace clipboard_internal {

constexpr unsigned FormatBit(ClipboardReadFormat format) {
  return 1u << static_cast<unsigned>(format);
}
constexpr unsigned kAllFormats = 62;

// Validate Unicode scalar values, rejecting overlong encodings and embedded NUL.
inline bool ValidString(const std::string& text) {
  size_t i = 0;
  while (i < text.size()) {
    unsigned char c = static_cast<unsigned char>(text[i++]);
    if (c == 0)
      return false;
    if (c < 0x80)
      continue;
    uint32_t value;
    unsigned count;
    uint32_t minimum;
    if (c >= 0xc2 && c <= 0xdf) {
      value = c & 31;
      count = 1;
      minimum = 0x80;
    } else if (c >= 0xe0 && c <= 0xef) {
      value = c & 15;
      count = 2;
      minimum = 0x800;
    } else if (c >= 0xf0 && c <= 0xf4) {
      value = c & 7;
      count = 3;
      minimum = 0x10000;
    } else
      return false;
    if (text.size() - i < count)
      return false;
    while (count--) {
      c = static_cast<unsigned char>(text[i++]);
      if ((c & 0xc0) != 0x80)
        return false;
      value = (value << 6) | (c & 63);
    }
    if (value < minimum || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff))
      return false;
  }
  return true;
}

inline bool ValidData(const ClipboardData& data) {
  if ((data.text && !ValidString(*data.text)) || (data.html && !ValidString(*data.html)) ||
      (data.rtf && !ValidString(*data.rtf)))
    return false;
  for (const auto& path : data.file_paths) {
    if (!ValidString(path) || !std::filesystem::u8path(path).is_absolute())
      return false;
  }
  if (data.image) {
    const auto size = data.image->GetSize();
    if (size.width <= 0 || size.height <= 0 || !data.image->GetNativeObject())
      return false;
  }
  return true;
}

// Lightweight extension-only image file check (never reads or decodes file contents).
inline bool IsImageFilePath(const std::string& path) {
  const size_t slash = path.find_last_of("/\\");
  const size_t dot = path.find_last_of('.');
  if (dot == std::string::npos || (slash != std::string::npos && dot <= slash + 1) ||
      dot + 1 >= path.size()) {
    return false;
  }
  std::string ext;
  ext.reserve(path.size() - dot - 1);
  for (size_t i = dot + 1; i < path.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(path[i]);
    if (c >= 'A' && c <= 'Z') {
      ext.push_back(static_cast<char>(c - 'A' + 'a'));
    } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
      ext.push_back(static_cast<char>(c));
    } else {
      return false;
    }
  }
  static constexpr std::array<const char*, 16> kImageExtensions = {
      "png",  "jpg",  "jpeg", "webp", "gif",  "bmp",  "tif", "tiff",
      "heic", "heif", "ico",  "avif", "svg",  "icns", "jp2", "jxl",
  };
  for (const char* candidate : kImageExtensions) {
    if (ext == candidate) {
      return true;
    }
  }
  return false;
}

using detail::Base64;

inline std::vector<unsigned char> DecodeBase64(const std::string& input) {
  static constexpr std::array<int8_t, 256> kDecodeLut = []() {
    std::array<int8_t, 256> lut{};
    for (auto& v : lut)
      v = -1;
    for (int c = 'A'; c <= 'Z'; ++c)
      lut[static_cast<size_t>(c)] = static_cast<int8_t>(c - 'A');
    for (int c = 'a'; c <= 'z'; ++c)
      lut[static_cast<size_t>(c)] = static_cast<int8_t>(c - 'a' + 26);
    for (int c = '0'; c <= '9'; ++c)
      lut[static_cast<size_t>(c)] = static_cast<int8_t>(c - '0' + 52);
    lut[static_cast<size_t>('+')] = 62;
    lut[static_cast<size_t>('/')] = 63;
    return lut;
  }();
  const size_t comma = input.find(',');
  const size_t start = comma == std::string::npos ? 0 : comma + 1;
  const size_t encoded_len = input.size() - start;
  std::vector<unsigned char> result;
  result.reserve((encoded_len / 4) * 3 + ((encoded_len % 4) * 3) / 4);
  uint32_t value = 0;
  unsigned bits = 0;
  for (size_t i = start; i < input.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(input[i]);
    if (c == '=')
      break;
    const int8_t digit = kDecodeLut[c];
    if (digit < 0)
      return {};
    value = (value << 6) | static_cast<uint32_t>(digit);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      result.push_back(static_cast<unsigned char>(value >> bits));
    }
  }
  return result;
}

// Maps an OS metadata revision (presence + timestamp, e.g. Android API 26+
// ClipDescription.getTimestamp()) into a process-local strictly monotonic
// int64_t change count. Clock regressions still advance the sequence whenever
// presence or timestamp changes.
class TimestampChangeTracker {
 public:
  int64_t Observe(bool has_clip, int64_t timestamp) {
    std::lock_guard<std::mutex> lock(mutex_);
    const int64_t normalized = has_clip ? timestamp : 0;
    if (!initialized_) {
      initialized_ = true;
      last_has_clip_ = has_clip;
      last_timestamp_ = normalized;
      sequence_ = has_clip ? 1 : 0;
      return sequence_;
    }
    if (has_clip != last_has_clip_ || (has_clip && normalized != last_timestamp_)) {
      last_has_clip_ = has_clip;
      last_timestamp_ = normalized;
      ++sequence_;
    }
    return sequence_;
  }

  int64_t RecordLocalChange(bool has_clip, int64_t timestamp) {
    std::lock_guard<std::mutex> lock(mutex_);
    const int64_t normalized = has_clip ? timestamp : 0;
    initialized_ = true;
    last_has_clip_ = has_clip;
    last_timestamp_ = normalized;
    ++sequence_;
    return sequence_;
  }

  int64_t Current() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return sequence_;
  }

  void Reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    initialized_ = false;
    last_has_clip_ = false;
    last_timestamp_ = 0;
    sequence_ = 0;
  }

 private:
  mutable std::mutex mutex_;
  bool initialized_ = false;
  bool last_has_clip_ = false;
  int64_t last_timestamp_ = 0;
  int64_t sequence_ = 0;
};

// In-process isolated clipboard store used by desktop platforms (Windows, Linux)
// whose native clipboard API does not expose named system pasteboards.
struct MemoryScopeStore {
  mutable std::mutex mutex;
  ClipboardData data;
  std::map<std::string, std::string> custom_formats;
  int64_t change_count = 0;
  std::vector<std::pair<void*, std::function<void()>>> listeners;
};

struct MemoryScopeState {
  std::string name;
  bool is_unique = false;
  bool released = false;
  std::shared_ptr<MemoryScopeStore> store;
};

std::unique_ptr<MemoryScopeState> CreateUniqueMemoryScope();
std::unique_ptr<MemoryScopeState> OpenNamedMemoryScope(const std::string& name);
void ReleaseMemoryScope(MemoryScopeState* state, void* listener_token);
void ReadMemoryScope(MemoryScopeState* state,
                     unsigned mask,
                     std::function<void(bool, ClipboardData)> callback);
void ReadMemoryScopeCustomFormatBase64(
    MemoryScopeState* state,
    const std::string& format,
    std::function<void(bool, std::optional<std::string>)> callback);
bool WriteMemoryScope(MemoryScopeState* state, const ClipboardData& data);
bool WriteMemoryScopeCustomFormatBase64(MemoryScopeState* state,
                                        const std::string& format,
                                        const std::string& base64_data);
int64_t GetMemoryScopeChangeCount(const MemoryScopeState* state);
bool IsMemoryScopeConcealed(const MemoryScopeState* state);
bool HasMemoryScopeFormat(const MemoryScopeState* state, ClipboardReadFormat format);
bool HasMemoryScopeCustomFormat(const MemoryScopeState* state, const std::string& format);
bool StartMemoryScopeMonitoring(MemoryScopeState* state,
                                void* listener_token,
                                std::function<void()> on_changed);
void StopMemoryScopeMonitoring(MemoryScopeState* state, void* listener_token);

}  // namespace clipboard_internal
}  // namespace nativeapi
