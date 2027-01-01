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

}  // namespace nativeapi
