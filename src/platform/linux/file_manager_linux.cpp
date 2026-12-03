#include <gio/gio.h>

#include <string>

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
};

}  // namespace

FileManager::FileManager() : pimpl_(std::make_unique<LinuxFileManagerImpl>()) {}

FileManager::~FileManager() = default;

}  // namespace nativeapi
