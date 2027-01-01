#include <sys/mount.h>

#include <cstdlib>

#include "../../file_manager.h"

namespace nativeapi {

std::vector<std::string> FileManager::EnumerateDiskMountPoints() const {
  // The reentrant variant avoids sharing getmntinfo's static buffer across callers.
  struct statfs* mounts = nullptr;
  const int count = getmntinfo_r_np(&mounts, MNT_NOWAIT);
  std::vector<std::string> paths;
  for (int i = 0; i < count; ++i) {
    const auto& mount = mounts[i];
    if ((mount.f_flags & MNT_LOCAL) && mount.f_blocks && std::string(mount.f_fstypename) != "devfs") {
      paths.emplace_back(mount.f_mntonname);
    }
  }
  std::free(mounts);
  return paths;
}

}  // namespace nativeapi
