#include <algorithm>
#include <filesystem>
#include <iostream>
#include <string>

#if defined(__APPLE__)
#include <sys/attr.h>
#include <sys/mount.h>
#include <unistd.h>
#endif

#include "../src/capi/file_manager_c.h"
#include "../src/file_manager.h"

namespace fs = std::filesystem;

namespace {

int failures = 0;

void Check(bool ok, const char* message) {
  if (!ok) {
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
  }
}

void CheckDirectory(const fs::path& directory) {
  const auto& fm = nativeapi::FileManager::GetInstance();
  const auto path = directory.u8string();
  std::error_code error;
  const auto before = fs::space(directory, error);
  const auto space = fm.GetDiskSpaceForPath(path);
  const auto expected = fs::space(directory, error);
  Check(space.success, "directory query succeeds");
  Check(!error && space.total_bytes == expected.capacity, "capacity matches filesystem in bytes");
  Check(space.used_bytes <= space.total_bytes, "used fits capacity");
  Check(space.available_bytes <= space.total_bytes - space.used_bytes,
        "available excludes reserved blocks");
  // Other processes can allocate blocks during the test.
  if (before.available == expected.available) {
    Check(space.available_bytes == expected.available, "available bytes match the OS");
  }
#if defined(__linux__)
  if (before.free == expected.free) {
    Check(space.used_bytes == expected.capacity - expected.free, "reserved blocks are not used");
  }
#endif
  const auto raw = native_file_manager_get_disk_space_for_path(path.c_str());
  Check(raw.success && raw.total_bytes == space.total_bytes, "C ABI preserves capacity");
}

#if defined(__APPLE__)
void CheckReadOnlyVolume() {
  // APFS shares its free space across volumes. The read-only system volume
  // has a stable allocation even while the data volume is changing.
  struct statfs root {};
  if (statfs("/", &root) != 0 || !(root.f_flags & MNT_RDONLY)) {
    return;
  }
  struct attrlist request {};
  request.bitmapcount = ATTR_BIT_MAP_COUNT;
  request.commonattr = ATTR_CMN_RETURNED_ATTRS;
  request.volattr = ATTR_VOL_INFO | ATTR_VOL_SPACEUSED;
  struct {
    uint32_t length;
    attribute_set_t returned;
    off_t used;
  } volume{};
  if (getattrlist("/", &request, &volume, sizeof(volume), 0) == 0 &&
      (volume.returned.volattr & ATTR_VOL_SPACEUSED)) {
    const auto space = nativeapi::FileManager::GetInstance().GetDiskSpaceForPath("/");
    Check(space.success && space.used_bytes == static_cast<uint64_t>(volume.used),
          "system volume usage excludes other APFS volumes");
  }
}
#endif

}  // namespace

int main() {
  const auto& fm = nativeapi::FileManager::GetInstance();
  Check(fm.IsDiskSpaceSupported() && native_file_manager_is_disk_space_supported(),
        "disk queries supported");
#if defined(__APPLE__)
  CheckReadOnlyVolume();
#endif
  CheckDirectory(".");
  CheckDirectory(fs::temp_directory_path());
  Check(!fm.GetDiskSpaceForPath("").success, "empty path fails");
  Check(!fm.GetDiskSpaceForPath(std::string(".\0x", 3)).success, "embedded NUL fails");
  Check(!fm.GetDiskSpaceForPath("nativeapi_nonexistent_directory_218/missing").success,
        "missing directory fails");
  Check(!fm.GetDiskSpaceForPath(__FILE__).success, "regular file fails");
  const auto invalid = native_file_manager_get_disk_space_for_path(nullptr);
  Check(!invalid.success && !invalid.total_bytes && !invalid.used_bytes && !invalid.available_bytes,
        "invalid C path produces an empty failed snapshot");

  const auto paths = fm.GetDiskMountPoints();
  Check(std::is_sorted(paths.begin(), paths.end()) &&
            std::adjacent_find(paths.begin(), paths.end()) == paths.end(),
        "sorted, unique mount paths");
  for (const auto& path : paths) {
    Check(fs::u8path(path).is_absolute(), "absolute mount path");
    CheckDirectory(fs::u8path(path));
  }
#if defined(__APPLE__) || defined(_WIN32) || defined(__linux__)
  Check(!paths.empty(), "at least one visible disk");
#endif
  auto list = native_file_manager_get_disk_mount_points();
  // Removable disks can appear or disappear between calls.
  Check(paths.empty() || list.count > 0, "C ABI enumerates mounts");
  for (long i = 0; i < list.count; ++i) {
    Check(fs::u8path(list.items[i]).is_absolute(), "absolute C ABI mount path");
  }
  native_string_list_free(&list);
  return failures == 0 ? 0 : 1;
}
