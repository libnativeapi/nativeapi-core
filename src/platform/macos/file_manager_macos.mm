#import <Cocoa/Cocoa.h>
#import <CoreServices/CoreServices.h>
#import <Foundation/Foundation.h>

asm(".linker_option \"-framework\", \"CoreServices\"");

#include <atomic>
#include <cerrno>
#include <fcntl.h>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../file_manager.h"
#include "../../foundation/log.h"
#include "../shared/file_io_common.h"
#include "../shared/disk_mounts_apple.inl"
#include "../shared/disk_space_posix.inl"
#include "../shared/path_kind_posix.inl"
#include "../shared/atomic_write_posix.inl"

namespace nativeapi {
namespace {

const char kWatchQueueKey = 0;

std::string StripTrailingSlash(std::string path) {
  while (path.size() > 1 && path.back() == '/') {
    path.pop_back();
  }
  return path;
}

bool PathMatchesTarget(const std::string& event_path, const std::string& canonical_target) {
  if (event_path == canonical_target) {
    return true;
  }
  if (canonical_target == "/") {
    return !event_path.empty() && event_path[0] == '/';
  }
  // Event inside the watched directory.
  if (event_path.size() > canonical_target.size() &&
      event_path.compare(0, canonical_target.size(), canonical_target) == 0 &&
      event_path[canonical_target.size()] == '/') {
    return true;
  }
  // Event on an ancestor of the watched directory (e.g., ancestor recreated/renamed).
  if (canonical_target.size() > event_path.size() &&
      canonical_target.compare(0, event_path.size(), event_path) == 0 &&
      (event_path == "/" || canonical_target[event_path.size()] == '/')) {
    return true;
  }
  return false;
}

struct MacosWatchEntry {
  FileWatchId id = 0;
  std::string watched_path;
  std::string canonical_target;
  std::function<void(FileWatchId, const std::string&)> on_changed;
  std::atomic<bool> stopped{false};
  FSEventStreamRef stream = nullptr;
  dispatch_queue_t queue = nullptr;

  void TearDown() {
    stopped.store(true, std::memory_order_release);
    if (stream) {
      FSEventStreamStop(stream);
      FSEventStreamInvalidate(stream);
      FSEventStreamRelease(stream);
      stream = nullptr;
    }
    if (queue) {
      if (dispatch_get_specific(&kWatchQueueKey) != this) {
        dispatch_sync(queue, ^{
        });
      }
#if !__has_feature(objc_arc)
      dispatch_release(queue);
#endif
      queue = nullptr;
    }
  }
};

void OnFsEvents(ConstFSEventStreamRef /*stream*/,
                void* client_info,
                size_t num_events,
                void* event_paths,
                const FSEventStreamEventFlags event_flags[],
                const FSEventStreamEventId /*event_ids*/[]) {
  auto* holder = static_cast<std::shared_ptr<MacosWatchEntry>*>(client_info);
  if (!holder || !(*holder)) {
    return;
  }
  auto entry = *holder;
  if (entry->stopped.load(std::memory_order_acquire)) {
    return;
  }

  auto** paths = static_cast<char**>(event_paths);
  bool matched = false;
  for (size_t i = 0; i < num_events; ++i) {
    if ((event_flags[i] &
         (kFSEventStreamEventFlagRootChanged | kFSEventStreamEventFlagMustScanSubDirs)) != 0) {
      matched = true;
      break;
    }
    if (paths && paths[i]) {
      const std::string event_path = StripTrailingSlash(std::string(paths[i]));
      if (PathMatchesTarget(event_path, entry->canonical_target)) {
        matched = true;
        break;
      }
    }
  }

  if (matched && !entry->stopped.load(std::memory_order_acquire) && entry->on_changed) {
    entry->on_changed(entry->id, entry->watched_path);
  }
}

void ReleaseWatchContext(const void* info) {
  delete static_cast<const std::shared_ptr<MacosWatchEntry>*>(info);
}

bool ResolveWatchRoot(const std::string& raw_path,
                      std::string& watch_root_out,
                      std::string& canonical_target_out) {
  std::error_code ec;
  std::filesystem::path target = std::filesystem::absolute(std::filesystem::path(raw_path), ec);
  if (ec || target.empty()) {
    return false;
  }
  target = target.lexically_normal();

  // Watch the parent directory (or nearest existing ancestor) so atomic
  // directory replacements, symlink swaps, and deletion/recreation of the
  // target directory are all observed without locking the target.
  std::filesystem::path probe = target.has_parent_path() ? target.parent_path() : target;
  if (probe.empty()) {
    probe = "/";
  }
  while (!std::filesystem::is_directory(probe, ec)) {
    ec.clear();
    std::filesystem::path parent = probe.parent_path();
    if (parent.empty() || parent == probe) {
      return false;
    }
    probe = std::move(parent);
  }

  std::filesystem::path canonical_root = std::filesystem::canonical(probe, ec);
  if (ec || canonical_root.empty()) {
    return false;
  }
  std::filesystem::path rel = target.lexically_relative(probe);
  std::filesystem::path canonical_target =
      (rel.empty() || rel == ".") ? canonical_root : (canonical_root / rel);

  watch_root_out = StripTrailingSlash(canonical_root.string());
  canonical_target_out = StripTrailingSlash(canonical_target.lexically_normal().string());
  return !watch_root_out.empty() && !canonical_target_out.empty();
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

class MacosFileManagerImpl final : public FileManager::Impl {
 public:
  ~MacosFileManagerImpl() override {
    std::vector<std::shared_ptr<MacosWatchEntry>> active;
    {
      std::lock_guard<std::mutex> lock(watches_mutex_);
      for (auto& kv : watches_) {
        active.push_back(std::move(kv.second));
      }
      watches_.clear();
    }
    for (auto& entry : active) {
      entry->TearDown();
    }
  }

  bool IsSupported() const override { return true; }

  bool Reveal(const std::string& path) const override {
    @autoreleasepool {
      NSString* ns_path = [NSString stringWithUTF8String:path.c_str()];
      if (!ns_path) {
        return false;
      }
      NSURL* url = [NSURL fileURLWithPath:ns_path];
      if (!url) {
        return false;
      }
      [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[ url ]];
      return true;
    }
  }

  bool OpenPath(const std::string& path) const override {
    @autoreleasepool {
      NSString* ns_path = [NSString stringWithUTF8String:path.c_str()];
      if (!ns_path) {
        return false;
      }
      NSURL* url = [NSURL fileURLWithPath:ns_path];
      if (!url) {
        return false;
      }
      if (![[NSWorkspace sharedWorkspace] openURL:url]) {
        NATIVEAPI_LOG_WARN("FileManager", "NSWorkspace openURL failed for path: " << path);
        return false;
      }
      return true;
    }
  }

  bool MoveToTrash(const std::string& path) const override {
    @autoreleasepool {
      NSString* ns_path = [NSString stringWithUTF8String:path.c_str()];
      if (!ns_path) {
        return false;
      }
      NSURL* url = [NSURL fileURLWithPath:ns_path];
      if (!url) {
        return false;
      }
      NSError* error = nil;
      if (![[NSFileManager defaultManager] trashItemAtURL:url
                                         resultingItemURL:nullptr
                                                    error:&error]) {
        NATIVEAPI_LOG_WARN("FileManager",
                           "NSFileManager trashItemAtURL failed (code="
                               << (error ? static_cast<long>([error code]) : 0) << ")");
        return false;
      }
      return true;
    }
  }

  bool OpenPathWithApplication(const std::string& path,
                               const std::string& application_path) const override {
    @autoreleasepool {
      NSString* ns_path = [NSString stringWithUTF8String:path.c_str()];
      NSString* ns_app_path = [NSString stringWithUTF8String:application_path.c_str()];
      if (!ns_path || !ns_app_path) {
        return false;
      }
      NSFileManager* fm = [NSFileManager defaultManager];
      if (![fm fileExistsAtPath:ns_path]) {
        return false;
      }
      BOOL app_is_dir = NO;
      if (![fm fileExistsAtPath:ns_app_path isDirectory:&app_is_dir] || !app_is_dir) {
        return false;
      }
      NSURL* target_url = [NSURL fileURLWithPath:ns_path];
      NSURL* app_url = [NSURL fileURLWithPath:ns_app_path isDirectory:YES];
      if (!target_url || !app_url) {
        return false;
      }
      NSBundle* app_bundle = [NSBundle bundleWithURL:app_url];
      if (!app_bundle || !app_bundle.executableURL) {
        return false;
      }
      if (@available(macOS 10.15, *)) {
        NSWorkspaceOpenConfiguration* config = [NSWorkspaceOpenConfiguration configuration];
        [[NSWorkspace sharedWorkspace] openURLs:@[ target_url ]
                           withApplicationAtURL:app_url
                                  configuration:config
                              completionHandler:nil];
        return true;
      }
      return false;
    }
  }

  bool StartDirectoryWatch(
      FileWatchId watch_id,
      const std::string& path,
      std::function<void(FileWatchId, const std::string&)> on_changed) override {
    std::string watch_root;
    std::string canonical_target;
    if (!ResolveWatchRoot(path, watch_root, canonical_target)) {
      return false;
    }

    auto entry = std::make_shared<MacosWatchEntry>();
    entry->id = watch_id;
    entry->watched_path = path;
    entry->canonical_target = std::move(canonical_target);
    entry->on_changed = std::move(on_changed);
    entry->queue =
        dispatch_queue_create("com.libnativeapi.file_manager.watch", DISPATCH_QUEUE_SERIAL);
    if (!entry->queue) {
      return false;
    }
    dispatch_queue_set_specific(entry->queue, &kWatchQueueKey, entry.get(), nullptr);

    CFStringRef cf_root = CFStringCreateWithCString(
        kCFAllocatorDefault, watch_root.c_str(), kCFStringEncodingUTF8);
    if (!cf_root) {
      entry->TearDown();
      return false;
    }
    CFArrayRef paths_to_watch =
        CFArrayCreate(kCFAllocatorDefault, reinterpret_cast<const void**>(&cf_root), 1,
                      &kCFTypeArrayCallBacks);
    CFRelease(cf_root);
    if (!paths_to_watch) {
      entry->TearDown();
      return false;
    }

    auto* holder = new std::shared_ptr<MacosWatchEntry>(entry);
    FSEventStreamContext context{};
    context.info = holder;
    context.release = ReleaseWatchContext;

    const FSEventStreamCreateFlags flags =
        kFSEventStreamCreateFlagFileEvents | kFSEventStreamCreateFlagNoDefer;
    FSEventStreamRef stream = FSEventStreamCreate(
        kCFAllocatorDefault, OnFsEvents, &context, paths_to_watch,
        kFSEventStreamEventIdSinceNow, 0.05, flags);
    CFRelease(paths_to_watch);
    if (!stream) {
      delete holder;
      entry->TearDown();
      return false;
    }

    entry->stream = stream;
    FSEventStreamSetDispatchQueue(stream, entry->queue);
    if (!FSEventStreamStart(stream)) {
      entry->TearDown();
      return false;
    }

    std::lock_guard<std::mutex> lock(watches_mutex_);
    watches_.emplace(watch_id, std::move(entry));
    return true;
  }

  bool StopDirectoryWatch(FileWatchId watch_id) override {
    std::shared_ptr<MacosWatchEntry> entry;
    {
      std::lock_guard<std::mutex> lock(watches_mutex_);
      auto it = watches_.find(watch_id);
      if (it == watches_.end()) {
        return false;
      }
      entry = std::move(it->second);
      watches_.erase(it);
    }
    entry->TearDown();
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
    return QuerySearchPathDirectory(NSApplicationSupportDirectory);
  }

  std::string GetUserStateDirectory() const override {
    return QuerySearchPathDirectory(NSApplicationSupportDirectory);
  }

  std::string GetDocumentsDirectory() const override {
    return QuerySearchPathDirectory(NSDocumentDirectory);
  }

  std::string GetCacheDirectory() const override {
    return QuerySearchPathDirectory(NSCachesDirectory);
  }

  std::string GetTempDirectory() const override {
    @autoreleasepool {
      NSString* temp = NSTemporaryDirectory();
      if (!temp || [temp length] == 0) {
        return {};
      }
      const char* utf8 = [temp UTF8String];
      return utf8 ? StripTrailingSlash(std::string(utf8)) : std::string{};
    }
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
  static std::string QuerySearchPathDirectory(NSSearchPathDirectory dir) {
    @autoreleasepool {
      NSArray<NSURL*>* urls =
          [[NSFileManager defaultManager] URLsForDirectory:dir inDomains:NSUserDomainMask];
      NSURL* first = [urls firstObject];
      NSString* path = [first path];
      if (!path || [path length] == 0) {
        return {};
      }
      const char* utf8 = [path UTF8String];
      return utf8 ? StripTrailingSlash(std::string(utf8)) : std::string{};
    }
  }

  mutable std::mutex watches_mutex_;
  std::unordered_map<FileWatchId, std::shared_ptr<MacosWatchEntry>> watches_;
};

}  // namespace

bool FileManager::IsDirectoryWatchingSupported() {
  return true;
}

FileManager::FileManager() : pimpl_(std::make_unique<MacosFileManagerImpl>()) {}

FileManager::~FileManager() {
  pimpl_.reset();
  ShutdownEmitter();
}

}  // namespace nativeapi
