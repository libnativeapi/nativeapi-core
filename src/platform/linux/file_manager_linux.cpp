#include <gio/gio.h>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../file_manager.h"
#include "../../foundation/log.h"
#include "../shared/file_io_common.h"
#include "../shared/disk_mounts_linux.inl"
#include "../shared/disk_space_posix.inl"
#include "../shared/path_kind_posix.inl"
#include "../shared/atomic_write_posix.inl"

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

constexpr uint32_t kParentWatchMask = IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO |
                                      IN_DELETE_SELF | IN_MOVE_SELF | IN_ATTRIB;
constexpr uint32_t kTargetWatchMask = IN_MODIFY | IN_CLOSE_WRITE | IN_CREATE | IN_DELETE |
                                      IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE_SELF |
                                      IN_MOVE_SELF | IN_ATTRIB;

struct LinuxWatchEntry {
  FileWatchId id = 0;
  std::string watched_path;
  std::filesystem::path abs_target;
  std::function<void(FileWatchId, const std::string&)> on_changed;
  std::atomic<bool> stopped{false};
  int inotify_fd = -1;
  int wake_fd = -1;
  std::thread worker;

  void Stop() {
    stopped.store(true, std::memory_order_release);
    if (wake_fd >= 0) {
      const uint64_t one = 1;
      (void)::write(wake_fd, &one, sizeof(one));
    }
    if (worker.joinable()) {
      if (worker.get_id() == std::this_thread::get_id()) {
        worker.detach();
      } else {
        worker.join();
      }
    }
    if (inotify_fd >= 0) {
      ::close(inotify_fd);
      inotify_fd = -1;
    }
    if (wake_fd >= 0) {
      ::close(wake_fd);
      wake_fd = -1;
    }
  }
};

void RearmInotifyWatches(int inotify_fd,
                         const std::filesystem::path& abs_target,
                         int& ancestor_wd,
                         std::string& watched_child_name,
                         int& target_wd) {
  if (target_wd >= 0) {
    inotify_rm_watch(inotify_fd, target_wd);
    target_wd = -1;
  }
  if (ancestor_wd >= 0) {
    inotify_rm_watch(inotify_fd, ancestor_wd);
    ancestor_wd = -1;
  }
  watched_child_name.clear();

  // Find the nearest existing ancestor (starting at parent of abs_target).
  std::error_code ec;
  std::filesystem::path child = abs_target;
  std::filesystem::path ancestor =
      abs_target.has_parent_path() ? abs_target.parent_path() : abs_target;
  while (!ancestor.empty() && !std::filesystem::is_directory(ancestor, ec)) {
    ec.clear();
    child = ancestor;
    std::filesystem::path next = ancestor.parent_path();
    if (next.empty() || next == ancestor) {
      break;
    }
    ancestor = std::move(next);
  }
  if (!ancestor.empty() && std::filesystem::is_directory(ancestor, ec)) {
    ancestor_wd = inotify_add_watch(inotify_fd, ancestor.c_str(), kParentWatchMask);
    if (child != ancestor) {
      watched_child_name = child.filename().string();
    }
  }
  ec.clear();
  if (std::filesystem::is_directory(abs_target, ec)) {
    target_wd = inotify_add_watch(inotify_fd, abs_target.c_str(), kTargetWatchMask);
  }
}

void RunLinuxWatchLoop(const std::shared_ptr<LinuxWatchEntry>& entry) {
  int ancestor_wd = -1;
  int target_wd = -1;
  std::string watched_child_name;
  RearmInotifyWatches(entry->inotify_fd, entry->abs_target, ancestor_wd, watched_child_name,
                      target_wd);

  alignas(struct inotify_event) char buffer[4096];
  bool pending_notify = false;
  auto notify_deadline = std::chrono::steady_clock::time_point{};

  while (!entry->stopped.load(std::memory_order_acquire)) {
    int timeout_ms = -1;
    if (pending_notify) {
      const auto now = std::chrono::steady_clock::now();
      if (now >= notify_deadline) {
        pending_notify = false;
        if (!entry->stopped.load(std::memory_order_acquire) && entry->on_changed) {
          entry->on_changed(entry->id, entry->watched_path);
        }
        continue;
      }
      timeout_ms = static_cast<int>(
          std::chrono::duration_cast<std::chrono::milliseconds>(notify_deadline - now).count());
      if (timeout_ms < 1) {
        timeout_ms = 1;
      }
    }

    struct pollfd fds[2];
    fds[0].fd = entry->inotify_fd;
    fds[0].events = POLLIN;
    fds[0].revents = 0;
    fds[1].fd = entry->wake_fd;
    fds[1].events = POLLIN;
    fds[1].revents = 0;

    const int ready = ::poll(fds, 2, timeout_ms);
    if (entry->stopped.load(std::memory_order_acquire)) {
      break;
    }
    if (ready < 0) {
      if (errno == EINTR) {
        continue;
      }
      break;
    }
    if (ready == 0) {
      if (pending_notify) {
        pending_notify = false;
        if (!entry->stopped.load(std::memory_order_acquire) && entry->on_changed) {
          entry->on_changed(entry->id, entry->watched_path);
        }
      }
      continue;
    }
    if ((fds[1].revents & POLLIN) != 0) {
      break;
    }
    if ((fds[0].revents & POLLIN) == 0) {
      continue;
    }

    bool relevant = false;
    bool need_rearm = false;
    while (true) {
      const ssize_t len = ::read(entry->inotify_fd, buffer, sizeof(buffer));
      if (len <= 0) {
        break;
      }
      ssize_t offset = 0;
      while (offset < len) {
        const auto* ev = reinterpret_cast<const struct inotify_event*>(buffer + offset);
        offset += static_cast<ssize_t>(sizeof(struct inotify_event) + ev->len);
        const std::string name = (ev->len > 0) ? std::string(ev->name) : std::string{};

        if (ev->wd == target_wd) {
          relevant = true;
          if ((ev->mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_IGNORED)) != 0) {
            need_rearm = true;
          }
        } else if (ev->wd == ancestor_wd) {
          if ((ev->mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_IGNORED)) != 0) {
            relevant = true;
            need_rearm = true;
          } else if (watched_child_name.empty() || name == watched_child_name) {
            relevant = true;
            need_rearm = true;
          }
        } else if ((ev->mask & IN_Q_OVERFLOW) != 0) {
          relevant = true;
          need_rearm = true;
        }
      }
    }

    if (need_rearm) {
      RearmInotifyWatches(entry->inotify_fd, entry->abs_target, ancestor_wd, watched_child_name,
                          target_wd);
    }
    if (relevant && !pending_notify) {
      pending_notify = true;
      notify_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(50);
    }
  }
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

std::string TrimTrailingSlashes(std::string path) {
  while (path.size() > 1 && path.back() == '/') {
    path.pop_back();
  }
  return path;
}

std::string ResolveHomeDirectory() {
  if (const char* home = std::getenv("HOME"); home && home[0] == '/') {
    return TrimTrailingSlashes(std::string(home));
  }
  if (struct passwd* pw = getpwuid(getuid()); pw && pw->pw_dir && pw->pw_dir[0] == '/') {
    return TrimTrailingSlashes(std::string(pw->pw_dir));
  }
  return {};
}

std::string ResolveXdgDirectory(const char* env_var, const char* home_suffix) {
  // Per the XDG Base Directory Specification, relative paths in XDG_*_HOME
  // must be ignored in favor of the default location.
  if (const char* override_dir = std::getenv(env_var);
      override_dir && override_dir[0] == '/') {
    return TrimTrailingSlashes(std::string(override_dir));
  }
  const std::string home = ResolveHomeDirectory();
  if (home.empty()) {
    return {};
  }
  return home + home_suffix;
}

class LinuxFileManagerImpl final : public FileManager::Impl {
 public:
  ~LinuxFileManagerImpl() override {
    std::vector<std::shared_ptr<LinuxWatchEntry>> active;
    {
      std::lock_guard<std::mutex> lock(watches_mutex_);
      for (auto& kv : watches_) {
        active.push_back(std::move(kv.second));
      }
      watches_.clear();
    }
    for (auto& entry : active) {
      entry->Stop();
    }
  }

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

  bool MoveToTrash(const std::string& path) const override {
    GFile* file = g_file_new_for_path(path.c_str());
    if (!file) {
      return false;
    }
    GError* error = nullptr;
    const gboolean ok = g_file_trash(file, nullptr, &error);
    g_object_unref(file);
    if (!ok) {
      NATIVEAPI_LOG_WARN("FileManager",
                         "g_file_trash failed (code=" << (error ? error->code : 0) << ")");
    }
    if (error) {
      g_error_free(error);
    }
    return ok == TRUE;
  }

  bool OpenPathWithApplication(const std::string& path,
                               const std::string& application_path) const override {
    struct stat app_st {};
    if (::stat(application_path.c_str(), &app_st) != 0 || !S_ISREG(app_st.st_mode) ||
        ::access(application_path.c_str(), X_OK) != 0) {
      return false;
    }
    struct stat target_st {};
    if (::stat(path.c_str(), &target_st) != 0) {
      return false;
    }

    std::string app_copy = application_path;
    std::string path_copy = path;
    gchar* argv[] = {app_copy.data(), path_copy.data(), nullptr};
    GError* error = nullptr;
    const gboolean ok = g_spawn_async(nullptr, argv, nullptr, G_SPAWN_DEFAULT, nullptr, nullptr,
                                      nullptr, &error);
    if (!ok) {
      NATIVEAPI_LOG_WARN("FileManager",
                         "g_spawn_async failed (code=" << (error ? error->code : 0) << ")");
    }
    if (error) {
      g_error_free(error);
    }
    return ok == TRUE;
  }

  bool StartDirectoryWatch(
      FileWatchId watch_id,
      const std::string& path,
      std::function<void(FileWatchId, const std::string&)> on_changed) override {
    std::error_code ec;
    std::filesystem::path abs_target =
        std::filesystem::absolute(std::filesystem::path(path), ec).lexically_normal();
    if (ec || abs_target.empty()) {
      return false;
    }

    int inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (inotify_fd < 0) {
      return false;
    }
    int wake_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (wake_fd < 0) {
      ::close(inotify_fd);
      return false;
    }

    auto entry = std::make_shared<LinuxWatchEntry>();
    entry->id = watch_id;
    entry->watched_path = path;
    entry->abs_target = std::move(abs_target);
    entry->on_changed = std::move(on_changed);
    entry->inotify_fd = inotify_fd;
    entry->wake_fd = wake_fd;
    entry->worker = std::thread([entry] { RunLinuxWatchLoop(entry); });

    std::lock_guard<std::mutex> lock(watches_mutex_);
    watches_.emplace(watch_id, std::move(entry));
    return true;
  }

  bool StopDirectoryWatch(FileWatchId watch_id) override {
    std::shared_ptr<LinuxWatchEntry> entry;
    {
      std::lock_guard<std::mutex> lock(watches_mutex_);
      auto it = watches_.find(watch_id);
      if (it == watches_.end()) {
        return false;
      }
      entry = std::move(it->second);
      watches_.erase(it);
    }
    entry->Stop();
    return true;
  }

  bool IsWatchingDirectory(FileWatchId watch_id) const override {
    std::lock_guard<std::mutex> lock(watches_mutex_);
    return watches_.find(watch_id) != watches_.end();
  }

  FileReadTextResult ReadUtf8TextFile(const std::string& path,
                                      size_t max_bytes) const override {
    return ReadPosixRegularFile(path, max_bytes);
  }

  std::string GetUserConfigDirectory() const override {
    return ResolveXdgDirectory("XDG_CONFIG_HOME", "/.config");
  }

  std::string GetUserStateDirectory() const override {
    return ResolveXdgDirectory("XDG_STATE_HOME", "/.local/state");
  }

  std::string GetDocumentsDirectory() const override {
    if (const char* override_dir = std::getenv("XDG_DOCUMENTS_DIR");
        override_dir && override_dir[0] == '/') {
      return TrimTrailingSlashes(std::string(override_dir));
    }
    if (const char* glib_docs = g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS);
        glib_docs && glib_docs[0] == '/') {
      return TrimTrailingSlashes(std::string(glib_docs));
    }
    const std::string home = ResolveHomeDirectory();
    return home.empty() ? std::string{} : (home + "/Documents");
  }

  std::string GetCacheDirectory() const override {
    return ResolveXdgDirectory("XDG_CACHE_HOME", "/.cache");
  }

  std::string GetTempDirectory() const override {
    if (const char* tmp_env = std::getenv("TMPDIR"); tmp_env && tmp_env[0] == '/') {
      return TrimTrailingSlashes(std::string(tmp_env));
    }
    if (const char* glib_tmp = g_get_tmp_dir(); glib_tmp && glib_tmp[0] == '/') {
      return TrimTrailingSlashes(std::string(glib_tmp));
    }
    return "/tmp";
  }

  void ImportUriToCacheAsync(
      const std::string& uri,
      std::function<void(const FileImportResult&)> callback) const override {
    std::string cache_dir = GetCacheDirectory();
    if (cache_dir.empty()) {
      cache_dir = GetTempDirectory();
    }
    std::thread([uri, cache_dir, cb = std::move(callback)]() mutable {
      FileImportResult result;
      const std::string local_src = file_io::UriToLocalPathIfFileScheme(uri);
      const std::string display_name = file_io::ExtractDisplayName(local_src);
      const std::string dst_path = file_io::GenerateUniqueCacheFilePath(cache_dir, display_name);
      if (dst_path.empty()) {
        result.status = FileReadTextStatus::IoError;
      } else {
        int64_t written = -1;
        const FileReadTextStatus st = file_io::StreamCopyPosixFile(local_src, dst_path, &written);
        result.status = st;
        if (st == FileReadTextStatus::Ok) {
          result.local_path = dst_path;
          result.display_name = display_name;
          result.mime_type = file_io::InferMimeTypeFromName(display_name);
          result.byte_size = written;
        }
      }
      file_io::DeliverOnMainOrInline([cb = std::move(cb), result = std::move(result)]() {
        if (cb) cb(result);
      });
    }).detach();
  }

  void ExportFileToUriAsync(const std::string& source_path,
                            const std::string& destination_uri,
                            std::function<void(bool)> callback) const override {
    std::thread([source_path, destination_uri, cb = std::move(callback)]() mutable {
      const std::string local_dst = file_io::UriToLocalPathIfFileScheme(destination_uri);
      const bool ok =
          (file_io::StreamCopyPosixFile(source_path, local_dst) == FileReadTextStatus::Ok);
      file_io::DeliverOnMainOrInline([cb = std::move(cb), ok]() {
        if (cb) cb(ok);
      });
    }).detach();
  }

 private:
  mutable std::mutex watches_mutex_;
  std::unordered_map<FileWatchId, std::shared_ptr<LinuxWatchEntry>> watches_;
};

}  // namespace

bool FileManager::IsDirectoryWatchingSupported() {
  return true;
}

FileManager::FileManager() : pimpl_(std::make_unique<LinuxFileManagerImpl>()) {}

FileManager::~FileManager() {
  pimpl_.reset();
  ShutdownEmitter();
}

}  // namespace nativeapi
