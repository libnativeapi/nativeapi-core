#import <Cocoa/Cocoa.h>
#import <Foundation/Foundation.h>

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../../file_manager.h"
#include "../../foundation/log.h"

namespace nativeapi {
namespace {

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

  FileReadTextResult ReadUtf8TextFile(const std::string& path,
                                      size_t max_bytes) const override {
    return ReadPosixRegularFile(path, max_bytes);
  }

  std::string GetUserConfigDirectory() const override {
    return QueryApplicationSupportDirectory();
  }

  std::string GetUserStateDirectory() const override {
    return QueryApplicationSupportDirectory();
  }

 private:
  static std::string QueryApplicationSupportDirectory() {
    @autoreleasepool {
      NSArray<NSURL*>* urls =
          [[NSFileManager defaultManager] URLsForDirectory:NSApplicationSupportDirectory
                                                 inDomains:NSUserDomainMask];
      NSURL* first = [urls firstObject];
      NSString* path = [first path];
      if (!path || [path length] == 0) {
        return {};
      }
      const char* utf8 = [path UTF8String];
      return utf8 ? std::string(utf8) : std::string{};
    }
  }
};

}  // namespace

FileManager::FileManager() : pimpl_(std::make_unique<MacosFileManagerImpl>()) {}

FileManager::~FileManager() = default;

}  // namespace nativeapi
