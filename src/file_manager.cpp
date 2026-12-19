#include "file_manager.h"

#include <atomic>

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

}  // namespace

FileManager& FileManager::GetInstance() {
  static FileManager instance;
  return instance;
}

bool FileManager::IsSupported() const {
  return pimpl_->IsSupported();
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

}  // namespace nativeapi
