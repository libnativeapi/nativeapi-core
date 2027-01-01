#include <sys/statvfs.h>

#if defined(__APPLE__)
#include <sys/attr.h>
#include <unistd.h>
#endif

#include <limits>

#include "../../file_manager.h"

namespace nativeapi {

bool FileManager::IsDiskSpaceSupported() {
  return true;
}

DiskSpace FileManager::QueryDiskSpace(const std::string& path) const {
  // A trailing slash makes the kernel require a directory and follow symlinks.
  const auto directory = path.back() == '/' ? path : path + "/";
#if defined(__APPLE__)
  // APFS volumes share a pool. Capacity minus free counts data belonging to
  // other volumes too. Read this volume's allocation in the same snapshot.
  constexpr auto fields = ATTR_VOL_SIZE | ATTR_VOL_SPACEAVAIL | ATTR_VOL_SPACEUSED;
  struct attrlist request {};
  request.bitmapcount = ATTR_BIT_MAP_COUNT;
  request.commonattr = ATTR_CMN_RETURNED_ATTRS;
  request.volattr = ATTR_VOL_INFO | fields;
  struct {
    uint32_t length;
    attribute_set_t returned;
    off_t total;
    off_t available;
    off_t used;
  } volume{};
  if (getattrlist(directory.c_str(), &request, &volume, sizeof(volume), 0) == 0 &&
      (volume.returned.volattr & fields) == fields && volume.total >= 0 && volume.used >= 0 &&
      volume.used <= volume.total && volume.available >= 0 && volume.available <= volume.total) {
    return {true, static_cast<uint64_t>(volume.total), static_cast<uint64_t>(volume.used),
            static_cast<uint64_t>(volume.available)};
  }
#endif

  struct statvfs info {};
  if (statvfs(directory.c_str(), &info) != 0) {
    return {};
  }
  const uint64_t unit = info.f_frsize ? info.f_frsize : info.f_bsize;
  const uint64_t blocks = info.f_blocks;
  const uint64_t free = info.f_bfree;
  // A negative available count on a full filesystem can wrap in fsblkcnt_t.
  const uint64_t available = info.f_bavail;
  if (!unit || blocks > std::numeric_limits<uint64_t>::max() / unit || free > blocks) {
    return {};
  }
  return {true, blocks * unit, (blocks - free) * unit, available <= free ? available * unit : 0};
}

}  // namespace nativeapi
