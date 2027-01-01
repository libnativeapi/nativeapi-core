#include <sys/stat.h>

#include "../../file_manager.h"

namespace nativeapi {

FilePathKind FileManager::QueryPathKind(const std::string& path) const {
  struct stat info {};
  if (::stat(path.c_str(), &info) != 0) {
    return FilePathKind::Unknown;
  }
  if (S_ISREG(info.st_mode)) {
    return FilePathKind::File;
  }
  if (S_ISDIR(info.st_mode)) {
    return FilePathKind::Directory;
  }
  return FilePathKind::Unknown;
}

}  // namespace nativeapi
