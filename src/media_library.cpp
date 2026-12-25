#include "media_library.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#elif !defined(__wasi__)
#include <cerrno>
#include <unistd.h>
#endif

#include "foundation/log.h"
#include "image.h"
#include "media_library_internal.h"

namespace nativeapi {

MediaLibrary& MediaLibrary::GetInstance() {
  static MediaLibrary instance;
  return instance;
}

namespace detail {

namespace {

std::atomic<uint64_t> g_unique_counter{1};

std::string ToLowerAscii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return value;
}

std::string TrimAsciiWhitespace(const std::string& input) {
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

bool IsSafeFilenameChar(unsigned char c) {
  if (c < 0x20 || c == 0x7f) {
    return false;
  }
  switch (c) {
    case '/':
    case '\\':
    case ':':
    case '*':
    case '?':
    case '"':
    case '<':
    case '>':
    case '|':
      return false;
    default:
      return true;
  }
}

std::string SanitizeSingleNameComponent(const std::string& raw) {
  std::string trimmed = TrimAsciiWhitespace(raw);
  if (trimmed.empty()) {
    return {};
  }
  // Reject explicit traversal components before character filtering.
  if (trimmed == "." || trimmed == "..") {
    return {};
  }
  std::string out;
  out.reserve(trimmed.size());
  for (unsigned char c : trimmed) {
    if (c == '\0') {
      continue;
    }
    if (IsSafeFilenameChar(c)) {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('_');
    }
  }
  out = TrimAsciiWhitespace(out);
  while (!out.empty() && (out.back() == '.' || out.back() == ' ')) {
    out.pop_back();
  }
  while (!out.empty() && (out.front() == '.' || out.front() == ' ')) {
    out.erase(out.begin());
  }
  // Collapse if the result became empty or purely underscores from traversal like "../..".
  bool has_non_underscore = false;
  for (char c : out) {
    if (c != '_') {
      has_non_underscore = true;
      break;
    }
  }
  if (!has_non_underscore) {
    return {};
  }
  return out;
}

std::string GenerateTimestampStem(bool is_video) {
  const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  const uint64_t seq = g_unique_counter.fetch_add(1, std::memory_order_relaxed);
  return std::string(is_video ? "VID_" : "IMG_") + std::to_string(now_ms) + "_" +
         std::to_string(seq);
}

bool IsUnreservedUriPathByte(unsigned char c) {
  if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
    return true;
  }
  switch (c) {
    case '-':
    case '.':
    case '_':
    case '~':
    case '/':
      return true;
    default:
      return false;
  }
}

std::filesystem::path PathFromUtf8(const std::string& utf8) {
#if defined(__cpp_char8_t)
  std::u8string u8(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size());
  return std::filesystem::path(u8);
#else
  return std::filesystem::u8path(utf8);
#endif
}

std::string PathToUtf8(const std::filesystem::path& p) {
#if defined(__cpp_char8_t)
  auto u8 = p.u8string();
  return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
#else
  return p.u8string();
#endif
}

bool TryAtomicMoveNoClobber(const std::filesystem::path& temp_path,
                            const std::filesystem::path& dest_path,
                            bool& already_exists,
                            std::string& error_message) {
  already_exists = false;
#if defined(_WIN32)
  const std::wstring src_w = temp_path.wstring();
  const std::wstring dst_w = dest_path.wstring();
  if (MoveFileExW(src_w.c_str(), dst_w.c_str(), MOVEFILE_WRITE_THROUGH)) {
    return true;
  }
  const DWORD err = GetLastError();
  if (err == ERROR_ALREADY_EXISTS || err == ERROR_FILE_EXISTS) {
    already_exists = true;
    return false;
  }
  error_message = "MoveFileExW failed with error " + std::to_string(err);
  return false;
#elif defined(__wasi__)
  std::error_code ec;
  if (std::filesystem::exists(dest_path, ec)) {
    already_exists = true;
    return false;
  }
  std::filesystem::rename(temp_path, dest_path, ec);
  if (ec) {
    error_message = ec.message();
    return false;
  }
  return true;
#else
  // Prefer POSIX link()+unlink() so we never overwrite an existing file created concurrently.
  const std::string src_s = temp_path.string();
  const std::string dst_s = dest_path.string();
  if (::link(src_s.c_str(), dst_s.c_str()) == 0) {
    ::unlink(src_s.c_str());
    return true;
  }
  const int link_err = errno;
  if (link_err == EEXIST) {
    already_exists = true;
    return false;
  }
  // Filesystems without hard-link support (e.g. FAT32/exFAT/FUSE): fall back to rename.
  if (link_err == EPERM || link_err == EOPNOTSUPP || link_err == EXDEV || link_err == EMLINK) {
    std::error_code ec;
    if (std::filesystem::exists(dest_path, ec)) {
      already_exists = true;
      return false;
    }
    std::filesystem::rename(temp_path, dest_path, ec);
    if (!ec) {
      return true;
    }
    error_message = ec.message();
    return false;
  }
  error_message = "Failed to link staged media file, errno=" + std::to_string(link_err);
  return false;
#endif
}

}  // namespace

std::string SanitizeAlbumName(const std::string& album_name) {
  if (album_name.empty()) {
    return {};
  }
  // Reject any input containing path traversal sequences like ".." as a path segment.
  if (album_name.find("..") != std::string::npos) {
    // Strip path traversal segments while preserving harmless names only if valid.
    // Specifically check if any slash-separated segment is ".." or ".".
    std::string cleaned;
    size_t pos = 0;
    while (pos <= album_name.size()) {
      size_t sep = album_name.find_first_of("/\\", pos);
      std::string seg =
          (sep == std::string::npos) ? album_name.substr(pos) : album_name.substr(pos, sep - pos);
      std::string trimmed = TrimAsciiWhitespace(seg);
      if (!trimmed.empty() && trimmed != "." && trimmed != "..") {
        if (!cleaned.empty()) {
          cleaned.push_back('_');
        }
        cleaned += trimmed;
      }
      if (sep == std::string::npos) {
        break;
      }
      pos = sep + 1;
    }
    return SanitizeSingleNameComponent(cleaned);
  }
  return SanitizeSingleNameComponent(album_name);
}

std::string InferMediaExtension(const std::string& file_path, bool is_video) {
  const std::string fallback = is_video ? "mp4" : "png";
  if (file_path.empty()) {
    return fallback;
  }
  const size_t slash = file_path.find_last_of("/\\");
  const size_t dot = file_path.find_last_of('.');
  if (dot == std::string::npos || (slash != std::string::npos && dot <= slash) ||
      dot + 1 >= file_path.size()) {
    return fallback;
  }
  std::string ext = ToLowerAscii(file_path.substr(dot + 1));
  if (ext.empty() || ext.size() > 10) {
    return fallback;
  }
  for (unsigned char c : ext) {
    if (!std::isalnum(c)) {
      return fallback;
    }
  }
  return ext;
}

std::string InferMimeType(const std::string& file_path, bool is_video) {
  const std::string ext = InferMediaExtension(file_path, is_video);
  if (!is_video) {
    if (ext == "jpg" || ext == "jpeg") return "image/jpeg";
    if (ext == "png") return "image/png";
    if (ext == "webp") return "image/webp";
    if (ext == "gif") return "image/gif";
    if (ext == "bmp") return "image/bmp";
    if (ext == "heic") return "image/heic";
    if (ext == "heif") return "image/heif";
    if (ext == "avif") return "image/avif";
    if (ext == "tif" || ext == "tiff") return "image/tiff";
    return "image/png";
  }
  if (ext == "mp4" || ext == "m4v") return "video/mp4";
  if (ext == "mov") return "video/quicktime";
  if (ext == "webm") return "video/webm";
  if (ext == "mkv") return "video/x-matroska";
  if (ext == "avi") return "video/x-msvideo";
  if (ext == "3gp" || ext == "3gpp") return "video/3gpp";
  if (ext == "ts" || ext == "m2ts") return "video/mp2t";
  return "video/mp4";
}

std::string ExtractTitleStem(const std::string& file_path, bool is_video) {
  if (file_path.empty()) {
    return GenerateTimestampStem(is_video);
  }
  const size_t slash = file_path.find_last_of("/\\");
  std::string filename =
      (slash == std::string::npos) ? file_path : file_path.substr(slash + 1);
  const size_t dot = filename.find_last_of('.');
  std::string stem = (dot != std::string::npos && dot > 0) ? filename.substr(0, dot) : filename;
  std::string safe = SanitizeSingleNameComponent(stem);
  return safe.empty() ? GenerateTimestampStem(is_video) : safe;
}

std::string ExtractDisplayName(const std::string& file_path, bool is_video) {
  return ExtractTitleStem(file_path, is_video) + "." + InferMediaExtension(file_path, is_video);
}

std::string EncodeFileUri(const std::string& abs_path) {
  if (abs_path.empty()) {
    return {};
  }
  std::string normalized = abs_path;
  std::replace(normalized.begin(), normalized.end(), '\\', '/');

  std::string out = "file://";
  // Windows drive path (e.g. C:/Users/...) needs a leading slash: file:///C:/Users/...
  const bool is_windows_drive =
      normalized.size() >= 2 &&
      std::isalpha(static_cast<unsigned char>(normalized[0])) != 0 &&
      normalized[1] == ':';
  if (is_windows_drive) {
    out.push_back('/');
  } else if (normalized.front() != '/') {
    out.push_back('/');
  }

  static constexpr char kHex[] = "0123456789ABCDEF";
  for (size_t i = 0; i < normalized.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(normalized[i]);
    if (is_windows_drive && i == 1 && c == ':') {
      out.push_back(':');
      continue;
    }
    if (IsUnreservedUriPathByte(c)) {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('%');
      out.push_back(kHex[(c >> 4) & 0x0F]);
      out.push_back(kHex[c & 0x0F]);
    }
  }
  return out;
}

std::string DecodeFileUriPath(const std::string& file_uri) {
  if (file_uri.rfind("file://", 0) != 0) {
    return {};
  }
  const std::string raw = file_uri.substr(7);
  std::string decoded;
  decoded.reserve(raw.size());
  auto hex_value = [](char ch) -> int {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
    return -1;
  };
  for (size_t i = 0; i < raw.size(); ++i) {
    if (raw[i] == '%' && i + 2 < raw.size()) {
      const int hi = hex_value(raw[i + 1]);
      const int lo = hex_value(raw[i + 2]);
      if (hi >= 0 && lo >= 0) {
        decoded.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
        continue;
      }
    }
    decoded.push_back(raw[i]);
  }
  // Convert Windows URI form "/C:/..." back to "C:/...".
  if (decoded.size() >= 3 && decoded[0] == '/' &&
      std::isalpha(static_cast<unsigned char>(decoded[1])) != 0 && decoded[2] == ':') {
    decoded.erase(decoded.begin());
  }
  return decoded;
}

std::string BuildAndroidRelativePath(bool is_video, const std::string& album_name) {
  const std::string root = is_video ? "Movies" : "Pictures";
  const std::string safe_album = SanitizeAlbumName(album_name);
  if (safe_album.empty()) {
    return root;
  }
  return root + "/" + safe_album;
}

MediaSaveStatus MapOhosErrorToStatus(int32_t code, const std::string& message) {
  const std::string lower = ToLowerAscii(message);
  // OHOS user cancellation or dialog dismiss error codes / messages.
  if (code == 13900042 || code == 14000011 || lower.find("cancel") != std::string::npos) {
    return MediaSaveStatus::Cancelled;
  }
  // OHOS permission denied error codes (201 = permission verification failed, 13900012 = EACCES).
  if (code == 201 || code == 13900012 || lower.find("permission") != std::string::npos ||
      lower.find("denied") != std::string::npos) {
    return MediaSaveStatus::PermissionDenied;
  }
  return MediaSaveStatus::IoError;
}

std::string ParseXdgUserDirsContent(const std::string& content,
                                    const std::string& key,
                                    const std::string& home_dir) {
  if (content.empty() || key.empty()) {
    return {};
  }
  std::istringstream stream(content);
  std::string line;
  std::string resolved;
  while (std::getline(stream, line)) {
    std::string trimmed = TrimAsciiWhitespace(line);
    if (trimmed.empty() || trimmed[0] == '#') {
      continue;
    }
    if (trimmed.rfind(key + "=", 0) != 0) {
      continue;
    }
    std::string val = TrimAsciiWhitespace(trimmed.substr(key.size() + 1));
    if (val.size() >= 2 && val.front() == '"' && val.back() == '"') {
      val = val.substr(1, val.size() - 2);
    }
    // Unescape simple backslash escapes used by xdg-user-dirs.
    std::string unescaped;
    unescaped.reserve(val.size());
    for (size_t i = 0; i < val.size(); ++i) {
      if (val[i] == '\\' && i + 1 < val.size()) {
        ++i;
      }
      unescaped.push_back(val[i]);
    }
    if (unescaped == "$HOME" || unescaped == "${HOME}") {
      if (!home_dir.empty()) {
        resolved = home_dir;
      }
    } else if (unescaped.rfind("$HOME/", 0) == 0) {
      if (!home_dir.empty()) {
        resolved = home_dir + unescaped.substr(5);
      }
    } else if (unescaped.rfind("${HOME}/", 0) == 0) {
      if (!home_dir.empty()) {
        resolved = home_dir + unescaped.substr(7);
      }
    } else if (!unescaped.empty() && unescaped.front() == '/') {
      resolved = unescaped;
    }
  }
  while (resolved.size() > 1 && resolved.back() == '/') {
    resolved.pop_back();
  }
  return resolved;
}

bool ValidateReadableRegularFile(const std::string& file_path, std::string& error_message) {
  if (file_path.empty()) {
    error_message = "File path is empty";
    return false;
  }
  if (file_path.find('\0') != std::string::npos) {
    error_message = "File path contains NUL character";
    return false;
  }
  const std::filesystem::path p = PathFromUtf8(file_path);
  std::error_code ec;
  if (!std::filesystem::exists(p, ec) || ec) {
    error_message = "Source file does not exist: " + file_path;
    return false;
  }
  if (!std::filesystem::is_regular_file(p, ec) || ec) {
    error_message = "Source path is not a regular file: " + file_path;
    return false;
  }
  std::ifstream probe(p, std::ios::binary);
  if (!probe.is_open()) {
    error_message = "Source file is not readable: " + file_path;
    return false;
  }
  return true;
}

std::filesystem::path ResolveUniqueDestinationPath(const std::filesystem::path& target_dir,
                                                   const std::string& base_stem,
                                                   const std::string& ext) {
  const std::string stem = base_stem.empty() ? "media" : base_stem;
  const std::string dot_ext = ext.empty() ? std::string() : ("." + ext);
  std::error_code ec;
  std::filesystem::path candidate = target_dir / PathFromUtf8(stem + dot_ext);
  if (!std::filesystem::exists(candidate, ec) && !ec) {
    return candidate;
  }
  for (int i = 1; i <= 10000; ++i) {
    ec.clear();
    candidate = target_dir / PathFromUtf8(stem + " (" + std::to_string(i) + ")" + dot_ext);
    if (!std::filesystem::exists(candidate, ec) && !ec) {
      return candidate;
    }
  }
  const uint64_t seq = g_unique_counter.fetch_add(1, std::memory_order_relaxed);
  return target_dir / PathFromUtf8(stem + "_" + std::to_string(seq) + dot_ext);
}

std::filesystem::path MakeStagingTempPath(const std::filesystem::path& target_dir,
                                          const std::string& ext) {
  const auto now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                          std::chrono::steady_clock::now().time_since_epoch())
                          .count();
  const uint64_t seq = g_unique_counter.fetch_add(1, std::memory_order_relaxed);
  const std::string suffix = ext.empty() ? std::string(".tmp") : ("." + ext);
  return target_dir /
         PathFromUtf8(".nativeapi_tmp_" + std::to_string(now_ns) + "_" + std::to_string(seq) +
                      suffix);
}

bool CommitStagedFileAtomically(const std::filesystem::path& temp_path,
                                const std::filesystem::path& target_dir,
                                const std::string& base_stem,
                                const std::string& ext,
                                std::filesystem::path& out_dest_path,
                                std::string& error_message) {
  const std::string stem = base_stem.empty() ? "media" : base_stem;
  const std::string dot_ext = ext.empty() ? std::string() : ("." + ext);

  for (int attempt = 0; attempt <= 1000; ++attempt) {
    const std::string name =
        (attempt == 0) ? (stem + dot_ext) : (stem + " (" + std::to_string(attempt) + ")" + dot_ext);
    const std::filesystem::path candidate = target_dir / PathFromUtf8(name);
    bool exists = false;
    std::string move_err;
    if (TryAtomicMoveNoClobber(temp_path, candidate, exists, move_err)) {
      out_dest_path = candidate;
      return true;
    }
    if (!exists) {
      error_message = move_err.empty() ? "Failed to commit staged media file" : move_err;
      std::error_code rm_ec;
      std::filesystem::remove(temp_path, rm_ec);
      return false;
    }
  }

  // Fallback with monotonic counter if 1000 numbered collisions occurred.
  const uint64_t seq = g_unique_counter.fetch_add(1, std::memory_order_relaxed);
  const std::filesystem::path candidate =
      target_dir / PathFromUtf8(stem + "_" + std::to_string(seq) + dot_ext);
  bool exists = false;
  std::string move_err;
  if (TryAtomicMoveNoClobber(temp_path, candidate, exists, move_err)) {
    out_dest_path = candidate;
    return true;
  }
  error_message = move_err.empty() ? "Failed to find unique destination filename" : move_err;
  std::error_code rm_ec;
  std::filesystem::remove(temp_path, rm_ec);
  return false;
}

MediaSaveResult SaveMediaFileToDesktopDirectory(const std::string& file_path,
                                                const std::string& base_dir,
                                                const std::string& album_name,
                                                bool is_video) {
  MediaSaveResult result;
  std::string validation_error;
  if (!ValidateReadableRegularFile(file_path, validation_error)) {
    result.status = MediaSaveStatus::IoError;
    result.error_message = std::move(validation_error);
    return result;
  }
  if (base_dir.empty()) {
    result.status = MediaSaveStatus::IoError;
    result.error_message = "Could not resolve user media directory";
    return result;
  }

  std::filesystem::path target_dir = PathFromUtf8(base_dir);
  const std::string safe_album = SanitizeAlbumName(album_name);
  if (!safe_album.empty()) {
    target_dir /= PathFromUtf8(safe_album);
  }

  std::error_code ec;
  std::filesystem::create_directories(target_dir, ec);
  if (ec) {
    result.status = MediaSaveStatus::IoError;
    result.error_message = "Failed to create destination directory: " + ec.message();
    return result;
  }

  const std::string ext = InferMediaExtension(file_path, is_video);
  const std::string stem = ExtractTitleStem(file_path, is_video);
  const std::filesystem::path temp_path = MakeStagingTempPath(target_dir, ext);

  {
    std::ifstream in(PathFromUtf8(file_path), std::ios::binary);
    if (!in.is_open()) {
      result.status = MediaSaveStatus::IoError;
      result.error_message = "Failed to open source file for reading";
      return result;
    }
    std::ofstream out(temp_path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
      result.status = MediaSaveStatus::IoError;
      result.error_message = "Failed to open staging file for writing";
      return result;
    }
    std::vector<char> buffer(kMediaStreamBufferSize);
    while (in) {
      in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
      const std::streamsize count = in.gcount();
      if (count > 0) {
        out.write(buffer.data(), count);
        if (!out.good()) {
          out.close();
          std::error_code rm_ec;
          std::filesystem::remove(temp_path, rm_ec);
          result.status = MediaSaveStatus::IoError;
          result.error_message = "Failed while streaming media data to destination";
          return result;
        }
      }
    }
    if (in.bad()) {
      out.close();
      std::error_code rm_ec;
      std::filesystem::remove(temp_path, rm_ec);
      result.status = MediaSaveStatus::IoError;
      result.error_message = "Failed while reading source media file";
      return result;
    }
    out.flush();
    if (!out.good()) {
      out.close();
      std::error_code rm_ec;
      std::filesystem::remove(temp_path, rm_ec);
      result.status = MediaSaveStatus::IoError;
      result.error_message = "Failed to flush staged media file";
      return result;
    }
  }

  std::filesystem::path final_path;
  std::string commit_err;
  if (!CommitStagedFileAtomically(temp_path, target_dir, stem, ext, final_path, commit_err)) {
    result.status = MediaSaveStatus::IoError;
    result.error_message = std::move(commit_err);
    return result;
  }

  std::filesystem::path abs_path = std::filesystem::absolute(final_path, ec);
  const std::string resolved_utf8 = PathToUtf8(ec ? final_path : abs_path);
  result.status = MediaSaveStatus::Ok;
  result.asset_uri = EncodeFileUri(resolved_utf8);
  return result;
}

MediaSaveResult SaveMediaImageToDesktopDirectory(const std::shared_ptr<Image>& image,
                                                 const std::string& base_dir,
                                                 const std::string& album_name) {
  MediaSaveResult result;
  if (!image) {
    result.status = MediaSaveStatus::IoError;
    result.error_message = "Image is null";
    return result;
  }
  if (base_dir.empty()) {
    result.status = MediaSaveStatus::IoError;
    result.error_message = "Could not resolve user Pictures directory";
    return result;
  }

  std::filesystem::path target_dir = PathFromUtf8(base_dir);
  const std::string safe_album = SanitizeAlbumName(album_name);
  if (!safe_album.empty()) {
    target_dir /= PathFromUtf8(safe_album);
  }

  std::error_code ec;
  std::filesystem::create_directories(target_dir, ec);
  if (ec) {
    result.status = MediaSaveStatus::IoError;
    result.error_message = "Failed to create destination directory: " + ec.message();
    return result;
  }

  // Use .png extension on temp file so Image::SaveToFile selects the PNG encoder.
  const std::filesystem::path temp_path = MakeStagingTempPath(target_dir, "png");
  if (!image->SaveToFile(PathToUtf8(temp_path))) {
    std::error_code rm_ec;
    std::filesystem::remove(temp_path, rm_ec);
    result.status = MediaSaveStatus::IoError;
    result.error_message = "Failed to encode Image to PNG file";
    return result;
  }

  const std::string stem = GenerateTimestampStem(/*is_video=*/false);
  std::filesystem::path final_path;
  std::string commit_err;
  if (!CommitStagedFileAtomically(temp_path, target_dir, stem, "png", final_path, commit_err)) {
    result.status = MediaSaveStatus::IoError;
    result.error_message = std::move(commit_err);
    return result;
  }

  std::filesystem::path abs_path = std::filesystem::absolute(final_path, ec);
  const std::string resolved_utf8 = PathToUtf8(ec ? final_path : abs_path);
  result.status = MediaSaveStatus::Ok;
  result.asset_uri = EncodeFileUri(resolved_utf8);
  return result;
}

}  // namespace detail
}  // namespace nativeapi
