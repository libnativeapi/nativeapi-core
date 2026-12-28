#include <mntent.h>

#include <string_view>

#include "../../file_manager.h"

namespace nativeapi {

std::vector<std::string> FileManager::EnumerateDiskMountPoints() const {
  FILE* table = setmntent("/proc/self/mounts", "r");
  if (!table) {
    return {};
  }
  std::vector<std::string> paths;
  struct mntent mount {};
  char buffer[8192];
  while (getmntent_r(table, &mount, buffer, sizeof(buffer))) {
    const std::string_view source(mount.mnt_fsname);
    const std::string_view type(mount.mnt_type);
    const std::string_view path(mount.mnt_dir);
    // Include block devices, ZFS datasets, container roots and Android's
    // emulated/removable storage. Avoid probing network and pseudo filesystems.
    if (source.substr(0, 5) == "/dev/" || type == "zfs" ||
        (type == "overlay" && path == "/") ||
        ((type == "fuse" || type == "sdcardfs") && path.substr(0, 9) == "/storage/")) {
      paths.emplace_back(path);
    }
  }
  endmntent(table);
  return paths;
}

}  // namespace nativeapi
