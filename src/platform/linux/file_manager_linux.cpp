#include <gio/gio.h>

#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include "../../file_manager.h"
#include "../../foundation/log.h"

namespace nativeapi {
namespace {

bool LaunchPathUri(const std::string& path) {
  gchar* uri = g_filename_to_uri(path.c_str(), nullptr, nullptr);
  if (!uri) {
    return false;
  }
  GError* error = nullptr;
  const gboolean ok = g_app_info_launch_default_for_uri(uri, nullptr, &error);
  g_free(uri);
  if (!ok) {
    NATIVEAPI_LOG_WARN("FileManager",
                       "g_app_info_launch_default_for_uri failed for '"
                           << path << "': " << (error ? error->message : "unknown"));
  }
  if (error) {
    g_error_free(error);
  }
  return ok == TRUE;
}

FileReadTextResult ReadPosixRegularFile(const std::string& path, size_t max_bytes) {
  int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    switch (errno) {
      case ENOENT:
      case ENOTDIR:
        return {FileReadTextStatus::NotFound, {}};
      case EACCES:
      case EPERM:
        return {FileReadTextStatus::PermissionDenied, {}};
      case EISDIR:
        return {FileReadTextStatus::NotAFile, {}};
      default:
        return {FileReadTextStatus::IoError, {}};
    }
  }

  struct FdGuard {
    int fd;
    ~FdGuard() {
      if (fd >= 0) {
        ::close(fd);
      }
    }
  } guard{fd};

  struct stat st {};
  if (::fstat(fd, &st) != 0) {
    return {FileReadTextStatus::IoError, {}};
  }
  if (!S_ISREG(st.st_mode)) {
    return {FileReadTextStatus::NotAFile, {}};
  }
  if (st.st_size > 0 && static_cast<uint64_t>(st.st_size) > static_cast<uint64_t>(max_bytes)) {
    return {FileReadTextStatus::TooLarge, {}};
  }

  std::string content;
  if (st.st_size > 0) {
    content.reserve(static_cast<size_t>(st.st_size));
  }
  char buffer[8192];
  while (true) {
    const ssize_t n = ::read(fd, buffer, sizeof(buffer));
    if (n == 0) {
      break;
    }
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      if (errno == EACCES || errno == EPERM) {
        return {FileReadTextStatus::PermissionDenied, {}};
      }
      return {FileReadTextStatus::IoError, {}};
    }
    if (static_cast<size_t>(n) > max_bytes - content.size()) {
      return {FileReadTextStatus::TooLarge, {}};
    }
    content.append(buffer, static_cast<size_t>(n));
  }
  return {FileReadTextStatus::Ok, std::move(content)};
}

class LinuxFileManagerImpl final : public FileManager::Impl {
 public:
  bool IsSupported() const override { return true; }

  bool Reveal(const std::string& path) const override {
    gchar* uri = g_filename_to_uri(path.c_str(), nullptr, nullptr);
    if (uri) {
      GError* error = nullptr;
      GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
      if (error) {
        g_error_free(error);
        error = nullptr;
      }
      if (bus) {
        const gchar* uris[] = {uri, nullptr};
        GVariant* params = g_variant_new("(^ass)", uris, "");
        GVariant* reply = g_dbus_connection_call_sync(
            bus,
            "org.freedesktop.FileManager1",
            "/org/freedesktop/FileManager1",
            "org.freedesktop.FileManager1",
            "ShowItems",
            params,
            nullptr,
            G_DBUS_CALL_FLAGS_NONE,
            3000,
            nullptr,
            &error);
        if (error) {
          NATIVEAPI_LOG_WARN("FileManager",
                             "org.freedesktop.FileManager1.ShowItems failed: " << error->message);
          g_error_free(error);
        }
        g_object_unref(bus);
        if (reply) {
          g_variant_unref(reply);
          g_free(uri);
          return true;
        }
      }
      g_free(uri);
    }

    if (g_file_test(path.c_str(), G_FILE_TEST_IS_DIR)) {
      return LaunchPathUri(path);
    }
    gchar* parent = g_path_get_dirname(path.c_str());
    const bool ok = parent ? LaunchPathUri(parent) : false;
    g_free(parent);
    return ok;
  }

  bool OpenPath(const std::string& path) const override {
    return LaunchPathUri(path);
  }

  FileReadTextResult ReadUtf8TextFile(const std::string& path,
                                      size_t max_bytes) const override {
    return ReadPosixRegularFile(path, max_bytes);
  }
};

}  // namespace

FileManager::FileManager() : pimpl_(std::make_unique<LinuxFileManagerImpl>()) {}

FileManager::~FileManager() = default;

}  // namespace nativeapi
