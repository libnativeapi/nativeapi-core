#include "../../background_task.h"

#include <gio/gio.h>
#if __has_include(<gio/gunixfdlist.h>)
#include <gio/gunixfdlist.h>
#define NATIVEAPI_LINUX_HAS_UNIX_FD_LIST 1
#else
#define NATIVEAPI_LINUX_HAS_UNIX_FD_LIST 0
#endif
#include <unistd.h>

#include <memory>
#include <string>
#include <utility>

#include "../../foundation/log.h"
#include "../shared/background_task_registry.h"

namespace nativeapi {
namespace {

constexpr gint kLogindCallTimeoutMs = 2000;

int AcquireSleepInhibitorFd(const std::string& reason) {
#if NATIVEAPI_LINUX_HAS_UNIX_FD_LIST
  GError* error = nullptr;
  GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &error);
  if (!bus) {
    if (error) {
      NATIVEAPI_LOG_DEBUG("BackgroundTask",
                          "System D-Bus unavailable; degrading to in-process lease: "
                              << error->message);
      g_clear_error(&error);
    }
    return -1;
  }

  const char* prgname = g_get_prgname();
  const std::string app_name = (prgname && *prgname) ? prgname : "nativeapi";
  const std::string effective_reason = reason.empty() ? "nativeapi.background_task" : reason;

  GUnixFDList* fd_list = nullptr;
  GVariant* reply = g_dbus_connection_call_with_unix_fd_list_sync(
      bus, "org.freedesktop.login1", "/org/freedesktop/login1", "org.freedesktop.login1.Manager",
      "Inhibit",
      g_variant_new("(ssss)", "sleep", app_name.c_str(), effective_reason.c_str(), "delay"),
      G_VARIANT_TYPE("(h)"), G_DBUS_CALL_FLAGS_NONE, kLogindCallTimeoutMs, nullptr, &fd_list,
      nullptr, &error);

  int inhibit_fd = -1;
  if (reply && fd_list) {
    gint32 fd_index = -1;
    g_variant_get(reply, "(h)", &fd_index);
    if (fd_index >= 0) {
      inhibit_fd = g_unix_fd_list_get(fd_list, fd_index, &error);
      if (error) {
        NATIVEAPI_LOG_DEBUG("BackgroundTask",
                            "g_unix_fd_list_get failed: " << error->message);
        g_clear_error(&error);
        inhibit_fd = -1;
      }
    }
  } else if (error) {
    NATIVEAPI_LOG_DEBUG("BackgroundTask",
                        "login1 Inhibit unavailable; degrading to in-process lease: "
                            << error->message);
    g_clear_error(&error);
  }

  if (fd_list) {
    g_object_unref(fd_list);
  }
  if (reply) {
    g_variant_unref(reply);
  }
  g_object_unref(bus);
  return inhibit_fd;
#else
  (void)reason;
  return -1;
#endif
}

void CloseInhibitorFd(int fd) {
  if (fd >= 0) {
    close(fd);
  }
}

}  // namespace

class BackgroundTaskManager::Impl {
 public:
  Impl() = default;

  ~Impl() {
    registry_.ClearAll([](int fd) { CloseInhibitorFd(fd); });
  }

  static bool IsSupported() { return true; }

  BackgroundTaskId BeginTask(const std::string& reason, std::function<void()> on_expiration) {
    const int inhibit_fd = AcquireSleepInhibitorFd(reason);
    return registry_.Insert(inhibit_fd, std::move(on_expiration));
  }

  bool EndTask(BackgroundTaskId task_id) {
    return registry_.End(task_id, [](int fd) { CloseInhibitorFd(fd); });
  }

  int64_t GetRemainingTimeMs(BackgroundTaskId task_id) const {
    return registry_.Contains(task_id) ? -1 : 0;
  }

 private:
  detail::BackgroundTaskRegistry<int> registry_;
};

BackgroundTaskManager::BackgroundTaskManager() : pimpl_(std::make_unique<Impl>()) {}

BackgroundTaskManager::~BackgroundTaskManager() = default;

bool BackgroundTaskManager::IsSupported() {
  return Impl::IsSupported();
}

BackgroundTaskId BackgroundTaskManager::BeginTask(const std::string& reason,
                                                  std::function<void()> on_expiration) {
  return pimpl_->BeginTask(reason, std::move(on_expiration));
}

bool BackgroundTaskManager::EndTask(BackgroundTaskId task_id) {
  return pimpl_->EndTask(task_id);
}

int64_t BackgroundTaskManager::GetRemainingTimeMs(BackgroundTaskId task_id) const {
  return pimpl_->GetRemainingTimeMs(task_id);
}

}  // namespace nativeapi
