#include "file_manager.h"

namespace nativeapi {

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

std::string FileManager::GetUserConfigDirectory() const {
  return pimpl_->GetUserConfigDirectory();
}

std::string FileManager::GetUserStateDirectory() const {
  return pimpl_->GetUserStateDirectory();
}

}  // namespace nativeapi
