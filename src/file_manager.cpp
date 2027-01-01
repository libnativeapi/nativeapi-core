#include "file_manager.h"

#include <algorithm>
#include <atomic>
#include <cstdint>

namespace nativeapi {
namespace {

std::atomic<FileWatchId> g_next_watch_id{1};

std::string NormalizeWatchPath(std::string path) {
  while (path.size() > 1 && (path.back() == '/' || path.back() == '\\')) {
#if defined(_WIN32)
    if (path.size() == 3 && path[1] == ':') {
      break;
    }
#endif
    path.pop_back();
  }
  return path;
}

constexpr size_t kDefaultMaxUtf8TextBytes = 1024 * 1024;       // 1 MiB
constexpr size_t kHardMaxUtf8TextBytes = 16 * 1024 * 1024;     // 16 MiB

bool IsValidUtf8(const std::string& text) {
  const auto* bytes = reinterpret_cast<const uint8_t*>(text.data());
  const size_t len = text.size();
  size_t i = 0;
  while (i < len) {
    const uint8_t b0 = bytes[i];
    if (b0 <= 0x7F) {
      ++i;
      continue;
    }
    if (b0 >= 0xC2 && b0 <= 0xDF) {
      if (i + 1 >= len) {
        return false;
      }
      const uint8_t b1 = bytes[i + 1];
      if ((b1 & 0xC0) != 0x80) {
        return false;
      }
      i += 2;
      continue;
    }
    if (b0 >= 0xE0 && b0 <= 0xEF) {
      if (i + 2 >= len) {
        return false;
      }
      const uint8_t b1 = bytes[i + 1];
      const uint8_t b2 = bytes[i + 2];
      if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80) {
        return false;
      }
      if (b0 == 0xE0 && b1 < 0xA0) {
        return false;  // overlong
      }
      if (b0 == 0xED && b1 >= 0xA0) {
        return false;  // UTF-16 surrogate
      }
      i += 3;
      continue;
    }
    if (b0 >= 0xF0 && b0 <= 0xF4) {
      if (i + 3 >= len) {
        return false;
      }
      const uint8_t b1 = bytes[i + 1];
      const uint8_t b2 = bytes[i + 2];
      const uint8_t b3 = bytes[i + 3];
      if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80 || (b3 & 0xC0) != 0x80) {
        return false;
      }
      if (b0 == 0xF0 && b1 < 0x90) {
        return false;  // overlong
      }
      if (b0 == 0xF4 && b1 > 0x8F) {
        return false;  // > U+10FFFF
      }
      i += 4;
      continue;
    }
    return false;
  }
  return true;
}

#if defined(_WIN32)
bool IsAsciiAlpha(char ch) {
  return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z');
}
#endif

bool IsPathSeparator(char ch) {
#if defined(_WIN32)
  return ch == '/' || ch == '\\';
#else
  return ch == '/';
#endif
}

bool IsSafeAbsoluteLocalPath(const std::string& path, bool reject_root_and_dot) {
  if (path.empty() || path.find('\0') != std::string::npos || !IsValidUtf8(path)) {
    return false;
  }

#if defined(_WIN32)
  // Require a drive-letter absolute path (e.g. C:\... or C:/...).
  // Rejects relative paths, drive-relative paths (C:foo), root-relative paths
  // (\foo), UNC paths (\\server\share, //server/share), and device namespace
  // paths (\\?\..., \\.\..., \??\...).
  if (path.size() < 3 || !IsAsciiAlpha(path[0]) || path[1] != ':' ||
      !IsPathSeparator(path[2])) {
    return false;
  }
  const size_t root_len = 2;
#else
  if (path[0] != '/') {
    return false;
  }
  const size_t root_len = 0;
#endif

  if (!reject_root_and_dot) {
    return true;
  }

#if defined(_WIN32)
  // Reject alternate data streams (any ':' after the drive letter).
  if (path.find(':', root_len) != std::string::npos) {
    return false;
  }
#endif

  size_t end = path.size();
  while (end > root_len && IsPathSeparator(path[end - 1])) {
    --end;
  }
  if (end <= root_len) {
    return false;
  }

#if defined(_WIN32)
  // Reject any "." or ".." component and any component ending in '.' or ' '
  // (Windows dot/space-normalized aliases).
  size_t pos = root_len;
  while (pos < end) {
    while (pos < end && IsPathSeparator(path[pos])) {
      ++pos;
    }
    if (pos >= end) {
      break;
    }
    size_t comp_end = pos;
    while (comp_end < end && !IsPathSeparator(path[comp_end])) {
      ++comp_end;
    }
    const size_t comp_len = comp_end - pos;
    if ((comp_len == 1 && path[pos] == '.') ||
        (comp_len == 2 && path[pos] == '.' && path[pos + 1] == '.') ||
        path[comp_end - 1] == '.' || path[comp_end - 1] == ' ') {
      return false;
    }
    pos = comp_end;
  }
#else
  size_t sep = end;
  while (sep > root_len && !IsPathSeparator(path[sep - 1])) {
    --sep;
  }
  const size_t comp_len = end - sep;
  if ((comp_len == 1 && path[sep] == '.') ||
      (comp_len == 2 && path[sep] == '.' && path[sep + 1] == '.')) {
    return false;
  }
#endif

  return true;
}

}  // namespace

FileManager& FileManager::GetInstance() {
  static FileManager instance;
  return instance;
}

bool FileManager::IsSupported() const {
  return pimpl_->IsSupported();
}

std::vector<std::string> FileManager::GetDiskMountPoints() const {
  auto paths = EnumerateDiskMountPoints();
  std::sort(paths.begin(), paths.end());
  paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
  paths.erase(std::remove_if(paths.begin(), paths.end(), [this](const std::string& path) {
                return !GetDiskSpaceForPath(path).success;
              }),
              paths.end());
  return paths;
}

DiskSpace FileManager::GetDiskSpaceForPath(const std::string& path) const {
  if (path.empty() || path.find('\0') != std::string::npos || !IsValidUtf8(path)) {
    return {};
  }
  return QueryDiskSpace(path);
}

FilePathKind FileManager::GetPathKind(const std::string& path) const {
  if (path.empty() || path.find('\0') != std::string::npos || !IsValidUtf8(path)) {
    return FilePathKind::Unknown;
  }
  return QueryPathKind(path);
}

bool FileManager::Reveal(const std::string& path) const {
  if (path.empty()) {
    return false;
  }
  return pimpl_->Reveal(path);
}

bool FileManager::OpenPath(const std::string& path) const {
  if (path.empty()) {
    return false;
  }
  return pimpl_->OpenPath(path);
}

bool FileManager::MoveToTrash(const std::string& path) const {
  if (!IsSafeAbsoluteLocalPath(path, true)) {
    return false;
  }
  return pimpl_->MoveToTrash(path);
}

bool FileManager::OpenPathWithApplication(const std::string& path,
                                          const std::string& application_path) const {
  if (!IsSafeAbsoluteLocalPath(path, false) ||
      !IsSafeAbsoluteLocalPath(application_path, true)) {
    return false;
  }
  return pimpl_->OpenPathWithApplication(path, application_path);
}

FileWatchId FileManager::WatchDirectory(const std::string& path) {
  if (path.empty() || path.find('\0') != std::string::npos || !IsDirectoryWatchingSupported()) {
    return IdAllocator::kInvalidId;
  }
  const std::string normalized = NormalizeWatchPath(path);
  const FileWatchId watch_id = g_next_watch_id.fetch_add(1, std::memory_order_relaxed);
  auto callback = [this](FileWatchId id, const std::string& watched_path) {
    this->Emit<FileWatchChangedEvent>(id, watched_path);
  };
  if (!pimpl_->StartDirectoryWatch(watch_id, normalized, std::move(callback))) {
    return IdAllocator::kInvalidId;
  }
  return watch_id;
}

bool FileManager::UnwatchDirectory(FileWatchId watch_id) {
  if (watch_id == IdAllocator::kInvalidId) {
    return false;
  }
  return pimpl_->StopDirectoryWatch(watch_id);
}

bool FileManager::IsWatchingDirectory(FileWatchId watch_id) const {
  if (watch_id == IdAllocator::kInvalidId) {
    return false;
  }
  return pimpl_->IsWatchingDirectory(watch_id);
}

FileReadTextResult FileManager::ReadUtf8TextFile(const std::string& path,
                                                 size_t max_bytes) const {
  if (path.empty() || path.find('\0') != std::string::npos) {
    return {FileReadTextStatus::InvalidPath, {}};
  }
  const size_t effective_max =
      max_bytes == 0 ? kDefaultMaxUtf8TextBytes : std::min(max_bytes, kHardMaxUtf8TextBytes);
  FileReadTextResult result = pimpl_->ReadUtf8TextFile(path, effective_max);
  if (result.status == FileReadTextStatus::Ok && !IsValidUtf8(result.content)) {
    result.content.clear();
    result.status = FileReadTextStatus::InvalidUtf8;
  }
  return result;
}

bool FileManager::WritePrivateUtf8TextFileAtomically(const std::string& path,
                                                     const std::string& text) const {
  if (path.empty() || path.find('\0') != std::string::npos || !IsValidUtf8(path)) {
    return false;
  }
  if (text.find('\0') != std::string::npos || !IsValidUtf8(text)) {
    return false;
  }
  return WritePrivateFileAtomically(path, text);
}

std::string FileManager::GetUserConfigDirectory() const {
  return pimpl_->GetUserConfigDirectory();
}

std::string FileManager::GetUserStateDirectory() const {
  return pimpl_->GetUserStateDirectory();
}

std::string FileManager::GetDocumentsDirectory() const {
  return pimpl_->GetDocumentsDirectory();
}

std::string FileManager::GetCacheDirectory() const {
  return pimpl_->GetCacheDirectory();
}

std::string FileManager::GetTempDirectory() const {
  return pimpl_->GetTempDirectory();
}

void FileManager::ImportUriToCacheAsync(
    const std::string& uri,
    std::function<void(const FileImportResult&)> callback) const {
  if (uri.empty() || uri.find('\0') != std::string::npos) {
    if (callback) {
      FileImportResult invalid;
      invalid.status = FileReadTextStatus::InvalidPath;
      callback(invalid);
    }
    return;
  }
  pimpl_->ImportUriToCacheAsync(uri, std::move(callback));
}

void FileManager::ExportFileToUriAsync(const std::string& source_path,
                                       const std::string& destination_uri,
                                       std::function<void(bool)> callback) const {
  if (source_path.empty() || source_path.find('\0') != std::string::npos ||
      destination_uri.empty() || destination_uri.find('\0') != std::string::npos) {
    if (callback) {
      callback(false);
    }
    return;
  }
  pimpl_->ExportFileToUriAsync(source_path, destination_uri, std::move(callback));
}

}  // namespace nativeapi
