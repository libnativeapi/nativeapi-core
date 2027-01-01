#pragma once

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "../../file_manager.h"
#include "../../foundation/dispatcher.h"

#if !defined(_WIN32) && !defined(__wasi__)
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace nativeapi::file_io {

constexpr size_t kStreamChunkSize = 65536;  // 64 KiB

inline void DeliverOnMainOrInline(std::function<void()> fn) {
  if (!fn) {
    return;
  }
  if (!IsMainThreadDispatchSupported()) {
    fn();
    return;
  }
  auto shared = std::make_shared<std::function<void()>>(std::move(fn));
  if (!RunOnMainThread([shared]() {
        if (*shared) {
          (*shared)();
        }
      })) {
    if (*shared) {
      (*shared)();
    }
  }
}

inline int HexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

inline std::string PercentDecode(const std::string& input) {
  std::string out;
  out.reserve(input.size());
  for (size_t i = 0; i < input.size(); ++i) {
    if (input[i] == '%' && i + 2 < input.size()) {
      const int hi = HexValue(input[i + 1]);
      const int lo = HexValue(input[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
        continue;
      }
    }
    out.push_back(input[i]);
  }
  return out;
}

inline bool StartsWithCaseInsensitive(const std::string& value, const char* prefix) {
  size_t i = 0;
  while (prefix[i] != '\0') {
    if (i >= value.size()) return false;
    if (std::tolower(static_cast<unsigned char>(value[i])) !=
        std::tolower(static_cast<unsigned char>(prefix[i]))) {
      return false;
    }
    ++i;
  }
  return true;
}

inline std::string UriToLocalPathIfFileScheme(const std::string& uri) {
  if (!StartsWithCaseInsensitive(uri, "file://")) {
    return uri;
  }
  std::string rest = uri.substr(7);
  if (StartsWithCaseInsensitive(rest, "localhost/")) {
    rest = rest.substr(9);
  }
  const size_t cut = rest.find_first_of("?#");
  if (cut != std::string::npos) {
    rest.resize(cut);
  }
  std::string decoded = PercentDecode(rest);
#if defined(_WIN32)
  // file:///C:/foo -> C:/foo
  if (decoded.size() >= 3 && decoded[0] == '/' &&
      std::isalpha(static_cast<unsigned char>(decoded[1])) && decoded[2] == ':') {
    decoded.erase(decoded.begin());
  }
#endif
  return decoded;
}

inline std::string ExtractDisplayName(const std::string& path_or_uri) {
  std::string trimmed = path_or_uri;
  const size_t cut = trimmed.find_first_of("?#");
  if (cut != std::string::npos) {
    trimmed.resize(cut);
  }
  while (trimmed.size() > 1 && (trimmed.back() == '/' || trimmed.back() == '\\')) {
    trimmed.pop_back();
  }
  const size_t slash = trimmed.find_last_of("/\\");
  std::string name = (slash == std::string::npos) ? trimmed : trimmed.substr(slash + 1);
  if (path_or_uri.find("://") != std::string::npos) {
    name = PercentDecode(name);
    const size_t inner_slash = name.find_last_of("/\\");
    if (inner_slash != std::string::npos) {
      name = name.substr(inner_slash + 1);
    }
  }
  if (name.empty() || name == "." || name == "..") {
    return "imported_file";
  }
  return name;
}

inline std::string SanitizeFilename(const std::string& raw_name) {
  std::string base = ExtractDisplayName(raw_name);
  std::string clean;
  clean.reserve(base.size());
  for (unsigned char ch : base) {
    if (ch < 0x20 || ch == '/' || ch == '\\' || ch == ':' || ch == '*' || ch == '?' ||
        ch == '"' || ch == '<' || ch == '>' || ch == '|') {
      clean.push_back('_');
    } else {
      clean.push_back(static_cast<char>(ch));
    }
  }
  if (clean.empty() || clean == "." || clean == "..") {
    return "imported_file";
  }
  if (clean.size() > 160) {
    const size_t dot = clean.rfind('.');
    if (dot != std::string::npos && clean.size() - dot <= 16) {
      const std::string ext = clean.substr(dot);
      clean = clean.substr(0, 160 - ext.size()) + ext;
    } else {
      clean.resize(160);
    }
  }
  return clean;
}

inline std::string InferMimeTypeFromName(const std::string& name) {
  const size_t dot = name.rfind('.');
  if (dot == std::string::npos || dot + 1 >= name.size()) {
    return "application/octet-stream";
  }
  std::string ext = name.substr(dot + 1);
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (ext == "txt" || ext == "log") return "text/plain";
  if (ext == "json") return "application/json";
  if (ext == "xml") return "application/xml";
  if (ext == "html" || ext == "htm") return "text/html";
  if (ext == "css") return "text/css";
  if (ext == "js" || ext == "mjs") return "text/javascript";
  if (ext == "csv") return "text/csv";
  if (ext == "md" || ext == "markdown") return "text/markdown";
  if (ext == "pdf") return "application/pdf";
  if (ext == "png") return "image/png";
  if (ext == "jpg" || ext == "jpeg") return "image/jpeg";
  if (ext == "gif") return "image/gif";
  if (ext == "webp") return "image/webp";
  if (ext == "svg") return "image/svg+xml";
  if (ext == "heic") return "image/heic";
  if (ext == "mp3") return "audio/mpeg";
  if (ext == "wav") return "audio/wav";
  if (ext == "m4a") return "audio/mp4";
  if (ext == "aac") return "audio/aac";
  if (ext == "ogg") return "audio/ogg";
  if (ext == "flac") return "audio/flac";
  if (ext == "mp4") return "video/mp4";
  if (ext == "mov") return "video/quicktime";
  if (ext == "webm") return "video/webm";
  if (ext == "mkv") return "video/x-matroska";
  if (ext == "zip") return "application/zip";
  if (ext == "gz") return "application/gzip";
  if (ext == "tar") return "application/x-tar";
  if (ext == "doc") return "application/msword";
  if (ext == "docx")
    return "application/vnd.openxmlformats-officedocument.wordprocessingml.document";
  if (ext == "xls") return "application/vnd.ms-excel";
  if (ext == "xlsx") return "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet";
  if (ext == "ppt") return "application/vnd.ms-powerpoint";
  if (ext == "pptx")
    return "application/vnd.openxmlformats-officedocument.presentationml.presentation";
  return "application/octet-stream";
}

inline std::string GenerateUniqueCacheFilePath(const std::string& cache_dir,
                                               const std::string& display_name) {
  if (cache_dir.empty()) {
    return {};
  }
  std::error_code ec;
  const std::filesystem::path import_dir =
      std::filesystem::u8path(cache_dir) / "nativeapi_import";
  std::filesystem::create_directories(import_dir, ec);
  if (ec) {
    return {};
  }
  static std::atomic<uint64_t> counter{0};
  const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  const uint64_t seq = counter.fetch_add(1, std::memory_order_relaxed);
  const std::string safe_name = SanitizeFilename(display_name);
  const std::string filename =
      std::to_string(now_ms) + "_" + std::to_string(seq) + "_" + safe_name;
  const auto utf8 = (import_dir / std::filesystem::u8path(filename)).u8string();
  return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}

inline int64_t Base64DecodedSize(const std::string& b64) {
  size_t non_ws = 0;
  size_t padding = 0;
  for (unsigned char c : b64) {
    if (std::isspace(c)) continue;
    ++non_ws;
    if (c == '=') ++padding;
  }
  if (non_ws == 0) return 0;
  if (non_ws % 4 != 0 || padding > 2) return -1;
  return static_cast<int64_t>((non_ws / 4) * 3 - padding);
}

#if !defined(_WIN32) && !defined(__wasi__)

inline FileReadTextStatus ErrnoToReadStatus(int err) {
  switch (err) {
    case ENOENT:
    case ENOTDIR:
      return FileReadTextStatus::NotFound;
    case EACCES:
    case EPERM:
      return FileReadTextStatus::PermissionDenied;
    case EISDIR:
      return FileReadTextStatus::NotAFile;
    default:
      return FileReadTextStatus::IoError;
  }
}

inline FileReadTextResult ReadPosixRegularFile(const std::string& path, size_t max_bytes) {
  int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    return {ErrnoToReadStatus(errno), {}};
  }

  struct FdGuard {
    int fd;
    ~FdGuard() {
      if (fd >= 0) {
        ::close(fd);
      }
    }
  } guard{fd};

  struct stat st {};
  if (::fstat(fd, &st) != 0) {
    return {FileReadTextStatus::IoError, {}};
  }
  if (!S_ISREG(st.st_mode)) {
    return {FileReadTextStatus::NotAFile, {}};
  }
  if (st.st_size > 0 && static_cast<uint64_t>(st.st_size) > static_cast<uint64_t>(max_bytes)) {
    return {FileReadTextStatus::TooLarge, {}};
  }

  std::string content;
  if (st.st_size > 0) {
    content.reserve(static_cast<size_t>(st.st_size));
  }
  char buffer[8192];
  while (true) {
    const ssize_t n = ::read(fd, buffer, sizeof(buffer));
    if (n == 0) {
      break;
    }
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      if (errno == EACCES || errno == EPERM) {
        return {FileReadTextStatus::PermissionDenied, {}};
      }
      return {FileReadTextStatus::IoError, {}};
    }
    if (static_cast<size_t>(n) > max_bytes - content.size()) {
      return {FileReadTextStatus::TooLarge, {}};
    }
    content.append(buffer, static_cast<size_t>(n));
  }
  return {FileReadTextStatus::Ok, std::move(content)};
}

inline int64_t GetPosixFileSize(const std::string& path) {
  if (path.empty()) {
    return -1;
  }
  struct stat st {};
  if (::stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
    return -1;
  }
  return static_cast<int64_t>(st.st_size);
}

inline bool WriteAllPosixFd(int fd, const char* data, size_t len) {
  size_t written = 0;
  while (written < len) {
    const ssize_t n = ::write(fd, data + written, len - written);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    if (n == 0) {
      return false;
    }
    written += static_cast<size_t>(n);
  }
  return true;
}

inline FileReadTextStatus StreamCopyPosixFdToFd(int src_fd,
                                                int dst_fd,
                                                int64_t* bytes_written_out = nullptr) {
  char buffer[kStreamChunkSize];
  int64_t total = 0;
  while (true) {
    const ssize_t n = ::read(src_fd, buffer, sizeof(buffer));
    if (n == 0) {
      break;
    }
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      return ErrnoToReadStatus(errno);
    }
    if (!WriteAllPosixFd(dst_fd, buffer, static_cast<size_t>(n))) {
      return ErrnoToReadStatus(errno);
    }
    total += static_cast<int64_t>(n);
  }
  if (bytes_written_out) {
    *bytes_written_out = total;
  }
  return FileReadTextStatus::Ok;
}

inline FileReadTextStatus StreamCopyPosixFdToPath(int src_fd,
                                                  const std::string& dst_path,
                                                  int64_t* bytes_written_out = nullptr) {
  if (src_fd < 0 || dst_path.empty()) {
    return FileReadTextStatus::InvalidPath;
  }
  int dst_fd = ::open(dst_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (dst_fd < 0) {
    return ErrnoToReadStatus(errno);
  }
  const FileReadTextStatus status = StreamCopyPosixFdToFd(src_fd, dst_fd, bytes_written_out);
  const int close_rc = ::close(dst_fd);
  if (status != FileReadTextStatus::Ok || close_rc != 0) {
    ::unlink(dst_path.c_str());
    return status != FileReadTextStatus::Ok ? status : FileReadTextStatus::IoError;
  }
  return FileReadTextStatus::Ok;
}

inline FileReadTextStatus StreamCopyPosixPathToFd(const std::string& src_path,
                                                  int dst_fd,
                                                  int64_t* bytes_written_out = nullptr) {
  if (src_path.empty() || dst_fd < 0) {
    return FileReadTextStatus::InvalidPath;
  }
  int src_fd = ::open(src_path.c_str(), O_RDONLY | O_CLOEXEC);
  if (src_fd < 0) {
    return ErrnoToReadStatus(errno);
  }
  struct stat st {};
  if (::fstat(src_fd, &st) != 0) {
    const int err = errno;
    ::close(src_fd);
    return ErrnoToReadStatus(err);
  }
  if (!S_ISREG(st.st_mode)) {
    ::close(src_fd);
    return FileReadTextStatus::NotAFile;
  }
  const FileReadTextStatus status = StreamCopyPosixFdToFd(src_fd, dst_fd, bytes_written_out);
  ::close(src_fd);
  return status;
}

inline FileReadTextStatus StreamCopyPosixFile(const std::string& src_path,
                                              const std::string& dst_path,
                                              int64_t* bytes_written_out = nullptr) {
  if (src_path.empty() || dst_path.empty()) {
    return FileReadTextStatus::InvalidPath;
  }
  int src_fd = ::open(src_path.c_str(), O_RDONLY | O_CLOEXEC);
  if (src_fd < 0) {
    return ErrnoToReadStatus(errno);
  }
  struct stat src_st {};
  if (::fstat(src_fd, &src_st) != 0) {
    const int err = errno;
    ::close(src_fd);
    return ErrnoToReadStatus(err);
  }
  if (!S_ISREG(src_st.st_mode)) {
    ::close(src_fd);
    return FileReadTextStatus::NotAFile;
  }
  struct stat dst_st {};
  if (::stat(dst_path.c_str(), &dst_st) == 0 && src_st.st_dev == dst_st.st_dev &&
      src_st.st_ino == dst_st.st_ino) {
    if (bytes_written_out) {
      *bytes_written_out = static_cast<int64_t>(src_st.st_size);
    }
    ::close(src_fd);
    return FileReadTextStatus::Ok;
  }
  const FileReadTextStatus status = StreamCopyPosixFdToPath(src_fd, dst_path, bytes_written_out);
  ::close(src_fd);
  return status;
}

#endif  // !defined(_WIN32) && !defined(__wasi__)

}  // namespace nativeapi::file_io
