#import <Cocoa/Cocoa.h>
#import <Foundation/Foundation.h>

#ifndef NATIVEAPI_APPLE_PERMISSION_PHOTOS
#define NATIVEAPI_APPLE_PERMISSION_PHOTOS 1
#endif

#if NATIVEAPI_APPLE_PERMISSION_PHOTOS
#import <Photos/Photos.h>
asm(".linker_option \"-framework\", \"Photos\"");
#endif

#include <dispatch/dispatch.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>

#include "../../foundation/log.h"
#include "../../image.h"
#include "../../media_library.h"
#include "../../media_library_internal.h"

namespace nativeapi {
namespace {

using detail::OnceMediaSaveCallback;

#if !__has_feature(objc_arc)
template <typename T>
void ObjcRelease(T obj) {
  [obj release];
}
#else
template <typename T>
void ObjcRelease(T) {}
#endif

std::string NSStringToStd(NSString* str) {
  if (!str) {
    return {};
  }
  const char* utf8 = [str UTF8String];
  return utf8 ? std::string(utf8) : std::string();
}

std::string ResolveMacMediaDirectory(bool is_video) {
  @autoreleasepool {
    const NSSearchPathDirectory dir_type = is_video ? NSMoviesDirectory : NSPicturesDirectory;
    NSArray<NSString*>* dirs =
        NSSearchPathForDirectoriesInDomains(dir_type, NSUserDomainMask, YES);
    if (dirs.count > 0 && dirs.firstObject.length > 0) {
      return NSStringToStd(dirs.firstObject);
    }
    if (const char* home = std::getenv("HOME"); home && home[0] == '/') {
      std::string base(home);
      while (base.size() > 1 && base.back() == '/') {
        base.pop_back();
      }
      return base + (is_video ? "/Movies" : "/Pictures");
    }
    return {};
  }
}

#if NATIVEAPI_APPLE_PERMISSION_PHOTOS

bool HasMacAppBundle() {
  NSBundle* bundle = [NSBundle mainBundle];
  return bundle.bundleIdentifier.length > 0 &&
         [bundle.bundleURL.pathExtension isEqualToString:@"app"];
}

bool HasInfoPlistUsageKey(NSString* key) {
  if (!key) {
    return false;
  }
  id value = [[NSBundle mainBundle] objectForInfoDictionaryKey:key];
  return [value isKindOfClass:[NSString class]] && [(NSString*)value length] > 0;
}

bool ShouldUsePhotosFramework() {
  @autoreleasepool {
    if (!HasMacAppBundle()) {
      return false;
    }
    if (!HasInfoPlistUsageKey(@"NSPhotoLibraryAddUsageDescription") &&
        !HasInfoPlistUsageKey(@"NSPhotoLibraryUsageDescription")) {
      return false;
    }
    return NSClassFromString(@"PHPhotoLibrary") != Nil;
  }
}

bool IsAddAuthorized(PHAuthorizationStatus status) {
  if (status == PHAuthorizationStatusAuthorized) {
    return true;
  }
#if defined(__MAC_11_0) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 110000
  if (@available(macOS 11.0, *)) {
    if (status == PHAuthorizationStatusLimited) {
      return true;
    }
  }
#endif
  return false;
}

bool HasReadWriteAuthorized() {
  if (@available(macOS 11.0, *)) {
    return [PHPhotoLibrary authorizationStatusForAccessLevel:PHAccessLevelReadWrite] ==
           PHAuthorizationStatusAuthorized;
  }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  return [PHPhotoLibrary authorizationStatus] == PHAuthorizationStatusAuthorized;
#pragma clang diagnostic pop
}

MediaSaveStatus MapPhotosError(NSError* error) {
  if (!error) {
    return MediaSaveStatus::IoError;
  }
  if ([error.domain isEqualToString:PHPhotosErrorDomain]) {
    if (error.code == 3311 || error.code == 3310) {
      return MediaSaveStatus::PermissionDenied;
    }
    if (error.code == 3072) {
      return MediaSaveStatus::Cancelled;
    }
  }
  return MediaSaveStatus::IoError;
}

void CleanupTempFile(const std::string& path, bool should_delete) {
  if (!should_delete || path.empty()) {
    return;
  }
  std::error_code ec;
  std::filesystem::remove(std::filesystem::path(path), ec);
}

void PerformPhotoLibrarySave(const std::string& file_path,
                             const std::string& album_name,
                             bool is_video,
                             bool delete_source_after,
                             OnceMediaSaveCallback once) {
  const std::string safe_album = detail::SanitizeAlbumName(album_name);
  const bool can_group_album = !safe_album.empty() && HasReadWriteAuthorized();

  auto local_id = std::make_shared<std::string>();
  const std::string path_copy = file_path;

  @autoreleasepool {
    [[PHPhotoLibrary sharedPhotoLibrary]
        performChanges:^{
          @autoreleasepool {
            NSString* ns_path = [NSString stringWithUTF8String:path_copy.c_str()];
            if (!ns_path) {
              return;
            }
            NSURL* file_url = [NSURL fileURLWithPath:ns_path];
            if (!file_url) {
              return;
            }

            PHAssetCreationRequest* request = [PHAssetCreationRequest creationRequestForAsset];
            PHAssetResourceCreationOptions* options =
                [[PHAssetResourceCreationOptions alloc] init];
            options.shouldMoveFile = NO;
            const PHAssetResourceType resource_type =
                is_video ? PHAssetResourceTypeVideo : PHAssetResourceTypePhoto;
            [request addResourceWithType:resource_type fileURL:file_url options:options];
            ObjcRelease(options);

            PHObjectPlaceholder* placeholder = request.placeholderForCreatedAsset;
            if (placeholder && placeholder.localIdentifier) {
              *local_id = NSStringToStd(placeholder.localIdentifier);
            }

            if (can_group_album && placeholder) {
              NSString* ns_album = [NSString stringWithUTF8String:safe_album.c_str()];
              if (ns_album.length > 0) {
                PHFetchOptions* fetch_opts = [[PHFetchOptions alloc] init];
                fetch_opts.predicate =
                    [NSPredicate predicateWithFormat:@"localizedTitle = %@", ns_album];
                PHFetchResult<PHAssetCollection*>* collections =
                    [PHAssetCollection fetchAssetCollectionsWithType:PHAssetCollectionTypeAlbum
                                                             subtype:PHAssetCollectionSubtypeAny
                                                             options:fetch_opts];
                ObjcRelease(fetch_opts);

                PHAssetCollection* existing = collections.firstObject;
                if (existing) {
                  PHAssetCollectionChangeRequest* album_req =
                      [PHAssetCollectionChangeRequest changeRequestForAssetCollection:existing];
                  [album_req addAssets:@[ placeholder ]];
                } else {
                  PHAssetCollectionChangeRequest* album_req = [PHAssetCollectionChangeRequest
                      creationRequestForAssetCollectionWithTitle:ns_album];
                  [album_req addAssets:@[ placeholder ]];
                }
              }
            }
          }
        }
        completionHandler:^(BOOL success, NSError* error) {
          @autoreleasepool {
            CleanupTempFile(path_copy, delete_source_after);
            if (success) {
              const std::string uri = local_id->empty() ? std::string() : ("ph://" + *local_id);
              once.Complete(MediaSaveStatus::Ok, uri, {});
            } else {
              const MediaSaveStatus status = MapPhotosError(error);
              const std::string err_msg =
                  error ? NSStringToStd(error.localizedDescription) : "PHPhotoLibrary save failed";
              once.Complete(status, {}, err_msg);
            }
          }
        }];
  }
}

void AuthorizeAndSaveToPhotos(const std::string& file_path,
                              const std::string& album_name,
                              bool is_video,
                              bool delete_source_after,
                              OnceMediaSaveCallback once) {
  @autoreleasepool {
    auto proceed_with_status = [file_path, album_name, is_video, delete_source_after,
                                once](PHAuthorizationStatus status) {
      if (!IsAddAuthorized(status)) {
        CleanupTempFile(file_path, delete_source_after);
        once.Complete(MediaSaveStatus::PermissionDenied, {},
                      "Photo library add permission denied");
        return;
      }
      PerformPhotoLibrarySave(file_path, album_name, is_video, delete_source_after, once);
    };

    if (@available(macOS 11.0, *)) {
      const PHAuthorizationStatus current =
          [PHPhotoLibrary authorizationStatusForAccessLevel:PHAccessLevelAddOnly];
      if (current == PHAuthorizationStatusNotDetermined) {
        [PHPhotoLibrary requestAuthorizationForAccessLevel:PHAccessLevelAddOnly
                                                   handler:^(PHAuthorizationStatus new_status) {
                                                     proceed_with_status(new_status);
                                                   }];
      } else {
        proceed_with_status(current);
      }
    } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      const PHAuthorizationStatus current = [PHPhotoLibrary authorizationStatus];
      if (current == PHAuthorizationStatusNotDetermined) {
        [PHPhotoLibrary requestAuthorization:^(PHAuthorizationStatus new_status) {
          proceed_with_status(new_status);
        }];
      } else {
        proceed_with_status(current);
      }
#pragma clang diagnostic pop
    }
  }
}

std::string MakeMacTempPngPath() {
  static std::atomic<uint64_t> counter{1};
  @autoreleasepool {
    NSString* tmp_dir = NSTemporaryDirectory();
    std::string dir = NSStringToStd(tmp_dir);
    if (dir.empty()) {
      dir = "/tmp/";
    }
    if (dir.back() != '/') {
      dir.push_back('/');
    }
    const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
    const uint64_t seq = counter.fetch_add(1, std::memory_order_relaxed);
    return dir + "nativeapi_media_" + std::to_string(now_ms) + "_" + std::to_string(seq) + ".png";
  }
}

#endif  // NATIVEAPI_APPLE_PERMISSION_PHOTOS

}  // namespace

class MediaLibrary::Impl {};

MediaLibrary::MediaLibrary() : pimpl_(std::make_unique<Impl>()) {}
MediaLibrary::~MediaLibrary() = default;

bool MediaLibrary::IsSupported() {
  return true;
}

void MediaLibrary::SaveImage(std::shared_ptr<Image> image,
                             const std::string& album_name,
                             std::function<void(const MediaSaveResult&)> callback) {
  OnceMediaSaveCallback once(std::move(callback));
  if (!image) {
    once.Complete(MediaSaveStatus::IoError, {}, "Image is null");
    return;
  }
  const std::string album_copy = album_name;
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    @autoreleasepool {
#if NATIVEAPI_APPLE_PERMISSION_PHOTOS
      if (ShouldUsePhotosFramework()) {
        const std::string temp_path = MakeMacTempPngPath();
        if (!image->SaveToFile(temp_path)) {
          CleanupTempFile(temp_path, true);
          once.Complete(MediaSaveStatus::IoError, {}, "Failed to encode Image to temporary PNG");
          return;
        }
        AuthorizeAndSaveToPhotos(temp_path, album_copy, /*is_video=*/false,
                                 /*delete_source_after=*/true, once);
        return;
      }
#endif
      const std::string base_dir = ResolveMacMediaDirectory(/*is_video=*/false);
      once.Complete(detail::SaveMediaImageToDesktopDirectory(image, base_dir, album_copy));
    }
  });
}

void MediaLibrary::SaveImageFile(const std::string& file_path,
                                 const std::string& album_name,
                                 std::function<void(const MediaSaveResult&)> callback) {
  OnceMediaSaveCallback once(std::move(callback));
  const std::string path_copy = file_path;
  const std::string album_copy = album_name;
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    @autoreleasepool {
      std::string err;
      if (!detail::ValidateReadableRegularFile(path_copy, err)) {
        once.Complete(MediaSaveStatus::IoError, {}, err);
        return;
      }
#if NATIVEAPI_APPLE_PERMISSION_PHOTOS
      if (ShouldUsePhotosFramework()) {
        AuthorizeAndSaveToPhotos(path_copy, album_copy, /*is_video=*/false,
                                 /*delete_source_after=*/false, once);
        return;
      }
#endif
      const std::string base_dir = ResolveMacMediaDirectory(/*is_video=*/false);
      once.Complete(
          detail::SaveMediaFileToDesktopDirectory(path_copy, base_dir, album_copy, false));
    }
  });
}

void MediaLibrary::SaveVideoFile(const std::string& file_path,
                                 const std::string& album_name,
                                 std::function<void(const MediaSaveResult&)> callback) {
  OnceMediaSaveCallback once(std::move(callback));
  const std::string path_copy = file_path;
  const std::string album_copy = album_name;
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    @autoreleasepool {
      std::string err;
      if (!detail::ValidateReadableRegularFile(path_copy, err)) {
        once.Complete(MediaSaveStatus::IoError, {}, err);
        return;
      }
#if NATIVEAPI_APPLE_PERMISSION_PHOTOS
      if (ShouldUsePhotosFramework()) {
        AuthorizeAndSaveToPhotos(path_copy, album_copy, /*is_video=*/true,
                                 /*delete_source_after=*/false, once);
        return;
      }
#endif
      const std::string base_dir = ResolveMacMediaDirectory(/*is_video=*/true);
      once.Complete(
          detail::SaveMediaFileToDesktopDirectory(path_copy, base_dir, album_copy, true));
    }
  });
}

}  // namespace nativeapi
