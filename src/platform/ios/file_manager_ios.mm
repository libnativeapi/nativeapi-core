#import <Foundation/Foundation.h>
#if __has_include(<UniformTypeIdentifiers/UniformTypeIdentifiers.h>)
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#define NATIVEAPI_IOS_FM_HAS_UTTYPE 1
#else
#define NATIVEAPI_IOS_FM_HAS_UTTYPE 0
#endif

#include <memory>
#include <string>
#include <thread>
#include <utility>

#include "../../file_manager.h"
#include "../shared/file_io_common.h"

namespace nativeapi {
namespace {

std::string NSStringToStd(NSString* str) {
  if (!str) {
    return {};
  }
  const char* utf8 = [str UTF8String];
  return utf8 ? std::string(utf8) : std::string{};
}

NSString* StdToNSString(const std::string& str) {
  NSString* s = [NSString stringWithUTF8String:str.c_str()];
  return s ? s : @"";
}

std::string TrimTrailingSlash(std::string path) {
  while (path.size() > 1 && path.back() == '/') {
    path.pop_back();
  }
  return path;
}

std::string QuerySearchPathDirectory(NSSearchPathDirectory dir) {
  @autoreleasepool {
    NSArray<NSURL*>* urls =
        [[NSFileManager defaultManager] URLsForDirectory:dir inDomains:NSUserDomainMask];
    NSURL* first = [urls firstObject];
    NSString* path = [first path];
    if (!path || path.length == 0) {
      return {};
    }
    return TrimTrailingSlash(NSStringToStd(path));
  }
}

NSURL* ResolveIosUrl(const std::string& path_or_uri) {
  if (file_io::StartsWithCaseInsensitive(path_or_uri, "file://")) {
    NSURL* parsed = [NSURL URLWithString:StdToNSString(path_or_uri)];
    if (parsed && parsed.isFileURL) {
      return parsed;
    }
    const std::string local = file_io::UriToLocalPathIfFileScheme(path_or_uri);
    return [NSURL fileURLWithPath:StdToNSString(local)];
  }
  return [NSURL fileURLWithPath:StdToNSString(path_or_uri)];
}

std::string QueryIosMimeType(NSURL* url, const std::string& display_name) {
#if NATIVEAPI_IOS_FM_HAS_UTTYPE
  if (@available(iOS 14.0, *)) {
    UTType* content_type = nil;
    if (url && [url getResourceValue:&content_type forKey:NSURLContentTypeKey error:nil] &&
        content_type && content_type.preferredMIMEType.length > 0) {
      return NSStringToStd(content_type.preferredMIMEType);
    }
  }
#endif
  return file_io::InferMimeTypeFromName(display_name);
}

class IosFileManagerImpl final : public FileManager::Impl {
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
      if (!temp || temp.length == 0) {
        return {};
      }
      return TrimTrailingSlash(NSStringToStd(temp));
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
      @autoreleasepool {
        NSURL* url = ResolveIosUrl(uri);
        if (!url || cache_dir.empty()) {
          result.status = FileReadTextStatus::InvalidPath;
        } else {
          const BOOL accessed = [url startAccessingSecurityScopedResource];
          std::string display_name = NSStringToStd(url.lastPathComponent);
          if (display_name.empty()) {
            display_name = file_io::ExtractDisplayName(uri);
          }
          const std::string dst_path = file_io::GenerateUniqueCacheFilePath(cache_dir, display_name);
          if (dst_path.empty()) {
            result.status = FileReadTextStatus::IoError;
          } else {
            NSFileCoordinator* coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
            NSError* coord_error = nil;
            __block FileReadTextStatus copy_status = FileReadTextStatus::IoError;
            __block int64_t bytes_written = -1;
            const std::string dst_copy = dst_path;
            [coordinator coordinateReadingItemAtURL:url
                                            options:0
                                              error:&coord_error
                                         byAccessor:^(NSURL* newURL) {
                                           NSString* p = [newURL path];
                                           if (p && p.length > 0) {
                                             copy_status = file_io::StreamCopyPosixFile(
                                                 NSStringToStd(p), dst_copy, &bytes_written);
                                           }
                                         }];
#if !__has_feature(objc_arc)
            [coordinator release];
#endif
            if (coord_error == nil && copy_status == FileReadTextStatus::Ok) {
              result.status = FileReadTextStatus::Ok;
              result.local_path = dst_path;
              result.display_name = display_name;
              result.mime_type = QueryIosMimeType(url, display_name);
              result.byte_size = bytes_written;
            } else {
              result.status = (copy_status != FileReadTextStatus::Ok)
                                  ? copy_status
                                  : FileReadTextStatus::IoError;
            }
          }
          if (accessed) {
            [url stopAccessingSecurityScopedResource];
          }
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
      @autoreleasepool {
        NSURL* url = ResolveIosUrl(destination_uri);
        if (url) {
          const BOOL accessed = [url startAccessingSecurityScopedResource];
          NSFileCoordinator* coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
          NSError* coord_error = nil;
          __block bool written = false;
          const std::string src_copy = source_path;
          [coordinator coordinateWritingItemAtURL:url
                                          options:NSFileCoordinatorWritingForReplacing
                                            error:&coord_error
                                       byAccessor:^(NSURL* newURL) {
                                         NSString* p = [newURL path];
                                         if (p && p.length > 0) {
                                           written = (file_io::StreamCopyPosixFile(
                                                          src_copy, NSStringToStd(p)) ==
                                                      FileReadTextStatus::Ok);
                                         }
                                       }];
#if !__has_feature(objc_arc)
          [coordinator release];
#endif
          ok = (coord_error == nil) && written;
          if (accessed) {
            [url stopAccessingSecurityScopedResource];
          }
        }
      }
      file_io::DeliverOnMainOrInline([cb = std::move(cb), ok]() {
        if (cb) cb(ok);
      });
    }).detach();
  }
};

}  // namespace

bool FileManager::IsDirectoryWatchingSupported() { return false; }

FileManager::FileManager() : pimpl_(std::make_unique<IosFileManagerImpl>()) {}

FileManager::~FileManager() {
  pimpl_.reset();
  ShutdownEmitter();
}

}  // namespace nativeapi
#include "../shared/disk_mounts_apple.inl"
#include "../shared/disk_space_posix.inl"
#include "../shared/path_kind_posix.inl"
#include "../shared/atomic_write_posix.inl"
