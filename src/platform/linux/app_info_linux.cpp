#include "../../app_info.h"

#include <glib.h>
#include <limits.h>
#include <unistd.h>

#include "../shared/flutter_version_json.h"

namespace nativeapi {
namespace {

std::string ExecutablePath() {
  char buffer[PATH_MAX];
  ssize_t length = ::readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
  if (length <= 0) {
    return "";
  }
  buffer[length] = '\0';
  return std::string(buffer);
}

std::string ExecutableDirectory(const std::string& path) {
  size_t separator = path.find_last_of('/');
  return separator == std::string::npos ? "" : path.substr(0, separator);
}

std::string ExecutableBaseName(const std::string& path) {
  size_t separator = path.find_last_of('/');
  return separator == std::string::npos ? path : path.substr(separator + 1);
}

class LinuxAppInfoImpl final : public AppInfo::Impl {
 public:
  LinuxAppInfoImpl() { Load(); }

  std::string GetName() const override {
    if (!name_.empty()) {
      return name_;
    }
    // g_get_application_name() returns the name set via
    // g_set_application_name(), falling back to the program name that
    // gtk_init()/g_set_prgname() recorded, or NULL if neither happened.
    const gchar* name = g_get_application_name();
    if (name && *name) {
      return name;
    }
    return exe_base_name_;
  }

  std::string GetIdentifier() const override { return identifier_; }

  std::string GetVersion() const override { return version_; }

  std::string GetBuildNumber() const override { return build_number_; }

 private:
  void Load() {
    const std::string exe_path = ExecutablePath();
    exe_base_name_ = ExecutableBaseName(exe_path);
    const std::string dir = ExecutableDirectory(exe_path);
    if (dir.empty()) {
      return;
    }
    // Match package_info_plus on Linux: Flutter generates
    // <bundle>/data/flutter_assets/version.json from pubspec.yaml.
    detail::FlutterVersionMetadata meta;
    if (detail::LoadFlutterVersionJsonFile(dir + "/data/flutter_assets/version.json", meta)) {
      if (!meta.app_name.empty()) {
        name_ = meta.app_name;
      }
      if (!meta.package_name.empty()) {
        identifier_ = meta.package_name;
      }
      version_ = meta.version;
      build_number_ = meta.build_number;
    }
  }

  std::string exe_base_name_;
  std::string name_;
  std::string identifier_;
  std::string version_;
  std::string build_number_;
};

}  // namespace

AppInfo::AppInfo() : pimpl_(std::make_unique<LinuxAppInfoImpl>()) {}

AppInfo::~AppInfo() = default;

}  // namespace nativeapi
