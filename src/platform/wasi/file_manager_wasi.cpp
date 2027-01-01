#include "../shared/stubs/file_manager_stub.inl"

namespace nativeapi {

bool FileManager::IsDiskSpaceSupported() {
  return false;
}

std::vector<std::string> FileManager::EnumerateDiskMountPoints() const {
  return {};
}

DiskSpace FileManager::QueryDiskSpace(const std::string&) const {
  return {};
}

FilePathKind FileManager::QueryPathKind(const std::string&) const {
  return FilePathKind::Unknown;
}

bool FileManager::WritePrivateFileAtomically(const std::string&,
                                             const std::string&) const {
  return false;
}

}  // namespace nativeapi
