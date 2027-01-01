#include <unistd.h>

#include <memory>
#include <string>
#include <thread>
#include <utility>

#include "../../file_manager.h"
#include "../shared/file_io_common.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"
#include "ohos_uri_stream.h"

namespace nativeapi {
namespace {

std::string TrimTrailingSlash(std::string path) {
  while (path.size() > 1 && path.back() == '/') {
    path.pop_back();
  }
  return path;
}

std::string QueryContextStringProperty(const char* name) {
  std::string result;
  ohos::WithContext([&](napi_env env, napi_value context) {
    result = TrimTrailingSlash(ohos::js::StringProperty(env, context, name));
  });
  return result;
}

class OhosFileManagerImpl final : public FileManager::Impl {
 public:
  bool IsSupported() const override { return true; }

  bool Reveal(const std::string&) const override { return false; }

  bool OpenPath(const std::string&) const override { return false; }

  bool StartDirectoryWatch(
      FileWatchId,
      const std::string&,
      std::function<void(FileWatchId, const std::string&)>) override {
    return false;
  }

  bool StopDirectoryWatch(FileWatchId) override { return false; }

  bool IsWatchingDirectory(FileWatchId) const override { return false; }

  FileReadTextResult ReadUtf8TextFile(const std::string& path,
                                      size_t max_bytes) const override {
    return file_io::ReadPosixRegularFile(path, max_bytes);
  }

  std::string GetUserConfigDirectory() const override {
    std::string dir = QueryContextStringProperty("preferencesDir");
    if (!dir.empty()) {
      return dir;
    }
    return QueryContextStringProperty("filesDir");
  }

  std::string GetUserStateDirectory() const override {
    return QueryContextStringProperty("filesDir");
  }

  std::string GetDocumentsDirectory() const override {
    return QueryContextStringProperty("filesDir");
  }

  std::string GetCacheDirectory() const override {
    return QueryContextStringProperty("cacheDir");
  }

  std::string GetTempDirectory() const override {
    std::string dir = QueryContextStringProperty("tempDir");
    if (!dir.empty()) {
      return dir;
    }
    return QueryContextStringProperty("cacheDir");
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
      const std::string display_name = file_io::ExtractDisplayName(uri);
      const std::string dst_path = file_io::GenerateUniqueCacheFilePath(cache_dir, display_name);
      if (dst_path.empty()) {
        result.status = FileReadTextStatus::IoError;
      } else if (ohos::IsVirtualDocumentUri(uri)) {
        int dup_fd = -1;
        if (!ohos::OpenUriAsDupFd(uri, false, dup_fd)) {
          result.status = FileReadTextStatus::NotFound;
        } else {
          int64_t written = -1;
          const FileReadTextStatus st =
              file_io::StreamCopyPosixFdToPath(dup_fd, dst_path, &written);
          ::close(dup_fd);
          result.status = st;
          if (st == FileReadTextStatus::Ok) {
            result.local_path = dst_path;
            result.display_name = display_name;
            result.mime_type = file_io::InferMimeTypeFromName(display_name);
            result.byte_size = written;
          }
        }
      } else {
        int64_t written = -1;
        const FileReadTextStatus st = file_io::StreamCopyPosixFile(uri, dst_path, &written);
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
      bool ok = false;
      if (ohos::IsVirtualDocumentUri(destination_uri)) {
        int dup_fd = -1;
        if (ohos::OpenUriAsDupFd(destination_uri, true, dup_fd)) {
          ok = (file_io::StreamCopyPosixPathToFd(source_path, dup_fd) == FileReadTextStatus::Ok);
          ::close(dup_fd);
        }
      } else {
        ok = (file_io::StreamCopyPosixFile(source_path, destination_uri) == FileReadTextStatus::Ok);
      }
      file_io::DeliverOnMainOrInline([cb = std::move(cb), ok]() {
        if (cb) cb(ok);
      });
    }).detach();
  }
};

}  // namespace

bool FileManager::IsDirectoryWatchingSupported() { return false; }

FileManager::FileManager() : pimpl_(std::make_unique<OhosFileManagerImpl>()) {}

FileManager::~FileManager() {
  pimpl_.reset();
  ShutdownEmitter();
}

}  // namespace nativeapi
#include "../shared/disk_mounts_linux.inl"
#include "../shared/disk_space_posix.inl"
#include "../shared/path_kind_posix.inl"
#include "../shared/atomic_write_posix.inl"
