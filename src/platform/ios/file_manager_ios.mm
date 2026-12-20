#include "../../file_manager.h"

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
  FileReadTextResult ReadUtf8TextFile(const std::string& path,
                                      size_t max_bytes) const override {
    (void)path;
    (void)max_bytes;
    return {FileReadTextStatus::Unsupported, {}};
  }
  std::string GetUserConfigDirectory() const override { return {}; }
  std::string GetUserStateDirectory() const override { return {}; }
};

}  // namespace

FileManager::FileManager() : pimpl_(std::make_unique<UnsupportedFileManagerImpl>()) {}

FileManager::~FileManager() = default;

}  // namespace nativeapi
