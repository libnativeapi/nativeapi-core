#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

#include "../../file_manager.h"

namespace nativeapi {
namespace {

std::string UnescapeMountField(const std::string& raw) {
  std::string out;
  out.reserve(raw.size());
  for (size_t i = 0; i < raw.size(); ++i) {
    if (raw[i] == '\\' && i + 3 < raw.size() && raw[i + 1] >= '0' && raw[i + 1] <= '7' &&
        raw[i + 2] >= '0' && raw[i + 2] <= '7' && raw[i + 3] >= '0' && raw[i + 3] <= '7') {
      const int code =
          (raw[i + 1] - '0') * 64 + (raw[i + 2] - '0') * 8 + (raw[i + 3] - '0');
      out.push_back(static_cast<char>(code));
      i += 3;
    } else {
      out.push_back(raw[i]);
    }
  }
  return out;
}

}  // namespace

std::vector<std::string> FileManager::EnumerateDiskMountPoints() const {
  std::ifstream table("/proc/self/mounts");
  if (!table.is_open()) {
    return {};
  }
  std::vector<std::string> paths;
  std::string line;
  while (std::getline(table, line)) {
    std::istringstream iss(line);
    std::string raw_source;
    std::string raw_path;
    std::string raw_type;
    if (!(iss >> raw_source >> raw_path >> raw_type)) {
      continue;
    }
    const std::string source = UnescapeMountField(raw_source);
    const std::string path = UnescapeMountField(raw_path);
    const std::string_view type(raw_type);
    // Include block devices, ZFS datasets, container roots and Android's
    // emulated/removable storage. Avoid probing network and pseudo filesystems.
    if (source.rfind("/dev/", 0) == 0 || type == "zfs" ||
        (type == "overlay" && path == "/") ||
        ((type == "fuse" || type == "sdcardfs") && path.rfind("/storage/", 0) == 0)) {
      paths.emplace_back(path);
    }
  }
  return paths;
}

}  // namespace nativeapi
