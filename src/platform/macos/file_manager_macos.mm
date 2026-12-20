#import <Cocoa/Cocoa.h>
#import <Foundation/Foundation.h>

#include "../../file_manager.h"
#include "../../foundation/log.h"

namespace nativeapi {
namespace {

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
