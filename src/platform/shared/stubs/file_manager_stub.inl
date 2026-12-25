#include "../../../file_manager.h"

namespace nativeapi {
namespace {

class UnsupportedFileManagerImpl final : public FileManager::Impl {
 public:
  bool IsSupported() const override { return false; }
  bool Reveal(const std::string& path) const override {
    (void)path;
    return false;
  }
  bool OpenPath(const std::string& path) const override {
    (void)path;
    return false;
  }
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
    (void)path;
    (void)max_bytes;
    return {FileReadTextStatus::Unsupported, {}};
  }
  std::string GetUserConfigDirectory() const override { return {}; }
  std::string GetUserStateDirectory() const override { return {}; }
  std::string GetDocumentsDirectory() const override { return {}; }
  std::string GetCacheDirectory() const override { return {}; }
  std::string GetTempDirectory() const override { return {}; }
  void ImportUriToCacheAsync(
      const std::string&,
      std::function<void(const FileImportResult&)> callback) const override {
    if (callback) {
      FileImportResult unsupported;
      unsupported.status = FileReadTextStatus::Unsupported;
      callback(unsupported);
    }
  }
  void ExportFileToUriAsync(const std::string&,
                            const std::string&,
                            std::function<void(bool)> callback) const override {
    if (callback) {
      callback(false);
    }
  }
};

}  // namespace

bool FileManager::IsDirectoryWatchingSupported() {
  return false;
}

FileManager::FileManager() : pimpl_(std::make_unique<UnsupportedFileManagerImpl>()) {}

FileManager::~FileManager() {
  pimpl_.reset();
  ShutdownEmitter();
}

}  // namespace nativeapi
