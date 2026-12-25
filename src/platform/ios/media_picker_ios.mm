#import <AVFoundation/AVFoundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreMedia/CoreMedia.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <UIKit/UIKit.h>

#ifndef NATIVEAPI_APPLE_PERMISSION_CAMERA
#define NATIVEAPI_APPLE_PERMISSION_CAMERA 1
#endif

#if __has_include(<PhotosUI/PhotosUI.h>)
#import <PhotosUI/PhotosUI.h>
#define NATIVEAPI_IOS_HAS_PHOTOS_UI 1
#else
#define NATIVEAPI_IOS_HAS_PHOTOS_UI 0
#endif

#if __has_include(<UniformTypeIdentifiers/UniformTypeIdentifiers.h>)
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#define NATIVEAPI_IOS_HAS_UTTYPE 1
#else
#define NATIVEAPI_IOS_HAS_UTTYPE 0
#endif

asm(".linker_option \"-framework\", \"AVFoundation\"");
asm(".linker_option \"-framework\", \"CoreMedia\"");
asm(".linker_option \"-framework\", \"ImageIO\"");

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../foundation/base64.h"
#include "../../foundation/log.h"
#include "../../media_picker.h"
#include "../../media_picker_internal.h"
#include "../shared/file_io_common.h"
#include "ios_runtime.h"

namespace nativeapi {
namespace {

std::string NSStringToStd(NSString* value) {
  if (!value) {
    return {};
  }
  const char* utf8 = [value UTF8String];
  return utf8 ? std::string(utf8) : std::string{};
}

NSString* StdToNSString(const std::string& value) {
  NSString* str = [NSString stringWithUTF8String:value.c_str()];
  return str ? str : @"";
}

std::string ResolveIosMediaCacheRoot() {
  @autoreleasepool {
    NSString* temp_dir = NSTemporaryDirectory();
    if (temp_dir && temp_dir.length > 0) {
      std::string root = NSStringToStd(temp_dir);
      while (root.size() > 1 && root.back() == '/') {
        root.pop_back();
      }
      if (!root.empty()) {
        return root;
      }
    }
    return detail::ResolveMediaCacheRoot();
  }
}

#if NATIVEAPI_APPLE_PERMISSION_CAMERA
bool HasNonEmptyInfoPlistKey(NSString* key) {
  id value = [[NSBundle mainBundle] objectForInfoDictionaryKey:key];
  if (![value isKindOfClass:[NSString class]]) {
    return false;
  }
  NSString* trimmed =
      [(NSString*)value stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
  return trimmed.length > 0;
}
#endif

Size ProbeIosImagePixelSize(const std::string& path) {
  @autoreleasepool {
    NSURL* url = [NSURL fileURLWithPath:StdToNSString(path)];
    if (!url) {
      return detail::ProbeImagePixelSizeFromFile(path);
    }
    CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)url, nullptr);
    if (!source) {
      return detail::ProbeImagePixelSizeFromFile(path);
    }
    Size result{0.0, 0.0};
    CFDictionaryRef props = CGImageSourceCopyPropertiesAtIndex(source, 0, nullptr);
    if (props) {
      CFNumberRef width_num =
          static_cast<CFNumberRef>(CFDictionaryGetValue(props, kCGImagePropertyPixelWidth));
      CFNumberRef height_num =
          static_cast<CFNumberRef>(CFDictionaryGetValue(props, kCGImagePropertyPixelHeight));
      CFNumberRef orient_num =
          static_cast<CFNumberRef>(CFDictionaryGetValue(props, kCGImagePropertyOrientation));
      double w = 0.0;
      double h = 0.0;
      int orient = 1;
      if (width_num) {
        CFNumberGetValue(width_num, kCFNumberDoubleType, &w);
      }
      if (height_num) {
        CFNumberGetValue(height_num, kCFNumberDoubleType, &h);
      }
      if (orient_num) {
        CFNumberGetValue(orient_num, kCFNumberIntType, &orient);
      }
      if (orient >= 5 && orient <= 8) {
        std::swap(w, h);
      }
      if (w > 0.0 && h > 0.0) {
        result = {w, h};
      }
      CFRelease(props);
    }
    CFRelease(source);
    if (result.width > 0.0 && result.height > 0.0) {
      return result;
    }
    return detail::ProbeImagePixelSizeFromFile(path);
  }
}

void ProbeIosVideoMetadata(const std::string& path, Size& size_out, double& duration_out) {
  size_out = {0.0, 0.0};
  duration_out = 0.0;
  @autoreleasepool {
    NSURL* url = [NSURL fileURLWithPath:StdToNSString(path)];
    if (!url) {
      return;
    }
    AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:nil];
    if (!asset) {
      return;
    }
    const double seconds = CMTimeGetSeconds(asset.duration);
    if (std::isfinite(seconds) && seconds > 0.0) {
      duration_out = seconds;
    }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    NSArray<AVAssetTrack*>* tracks = [asset tracksWithMediaType:AVMediaTypeVideo];
#pragma clang diagnostic pop
    if (tracks.count > 0) {
      AVAssetTrack* track = tracks.firstObject;
      CGSize transformed = CGSizeApplyAffineTransform(track.naturalSize, track.preferredTransform);
      const double w = std::fabs(transformed.width);
      const double h = std::fabs(transformed.height);
      if (w > 0.0 && h > 0.0) {
        size_out = {w, h};
      }
    }
  }
}

bool DownscaleIosImage(const std::string& src_path,
                       const std::string& dst_path,
                       int max_dimension_px,
                       double quality,
                       Size& out_size) {
  @autoreleasepool {
    NSURL* src_url = [NSURL fileURLWithPath:StdToNSString(src_path)];
    NSURL* dst_url = [NSURL fileURLWithPath:StdToNSString(dst_path)];
    if (!src_url || !dst_url) {
      return false;
    }
    CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)src_url, nullptr);
    if (!source) {
      return false;
    }
    NSDictionary* opts = @{
      (__bridge NSString*)kCGImageSourceCreateThumbnailFromImageAlways : @YES,
      (__bridge NSString*)kCGImageSourceCreateThumbnailWithTransform : @YES,
      (__bridge NSString*)kCGImageSourceShouldCacheImmediately : @YES,
      (__bridge NSString*)kCGImageSourceThumbnailMaxPixelSize : @(max_dimension_px),
    };
    CGImageRef thumb = CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)opts);
    CFRelease(source);
    if (!thumb) {
      return false;
    }

    const size_t w = CGImageGetWidth(thumb);
    const size_t h = CGImageGetHeight(thumb);
    const std::string mime = detail::InferMediaMimeType(dst_path);
    CFStringRef uti = (mime == "image/png") ? CFSTR("public.png") : CFSTR("public.jpeg");

    CGImageDestinationRef dest =
        CGImageDestinationCreateWithURL((__bridge CFURLRef)dst_url, uti, 1, nullptr);
    bool ok = false;
    if (dest) {
      NSDictionary* dest_props = nil;
      if (CFStringCompare(uti, CFSTR("public.jpeg"), 0) == kCFCompareEqualTo) {
        dest_props = @{
          (__bridge NSString*)kCGImageDestinationLossyCompressionQuality :
              @(detail::ClampImageQuality(quality)),
        };
      }
      CGImageDestinationAddImage(dest, thumb, (__bridge CFDictionaryRef)dest_props);
      ok = CGImageDestinationFinalize(dest);
      CFRelease(dest);
    }
    CGImageRelease(thumb);
    if (ok && w > 0 && h > 0) {
      out_size = {static_cast<double>(w), static_cast<double>(h)};
    }
    return ok;
  }
}

std::shared_ptr<Image> CreateIosImageFromCGImage(CGImageRef cg_img) {
  if (!cg_img) {
    return nullptr;
  }
  @autoreleasepool {
    NSMutableData* png_data = [NSMutableData data];
    CGImageDestinationRef dest = CGImageDestinationCreateWithData(
        (__bridge CFMutableDataRef)png_data, CFSTR("public.png"), 1, nullptr);
    if (!dest) {
      return nullptr;
    }
    CGImageDestinationAddImage(dest, cg_img, nullptr);
    const bool ok = CGImageDestinationFinalize(dest);
    CFRelease(dest);
    if (!ok || png_data.length == 0) {
      return nullptr;
    }
    const auto* bytes = static_cast<const unsigned char*>(png_data.bytes);
    const std::string b64 =
        "data:image/png;base64," + detail::Base64(bytes, static_cast<size_t>(png_data.length));
    return Image::FromBase64(b64);
  }
}

std::string InferIosMimeTypeForUrl(NSURL* url, const std::string& fallback_name) {
#if NATIVEAPI_IOS_HAS_UTTYPE
  if (@available(iOS 14.0, *)) {
    if (url) {
      UTType* content_type = nil;
      if ([url getResourceValue:&content_type forKey:NSURLContentTypeKey error:nil] &&
          content_type && content_type.preferredMIMEType.length > 0) {
        return NSStringToStd(content_type.preferredMIMEType);
      }
      NSString* ext = [url pathExtension];
      if (ext.length > 0) {
        UTType* ext_type = [UTType typeWithFilenameExtension:ext];
        if (ext_type && ext_type.preferredMIMEType.length > 0) {
          return NSStringToStd(ext_type.preferredMIMEType);
        }
      }
    }
  }
#endif
  return detail::InferMediaMimeType(fallback_name);
}

std::string ResolveSuggestedName(NSItemProvider* provider,
                                 NSURL* file_url,
                                 const std::string& fallback_ext) {
  std::string url_name = file_url ? NSStringToStd(file_url.lastPathComponent) : std::string{};
  std::string suggested = (provider && provider.suggestedName.length > 0)
                              ? NSStringToStd(provider.suggestedName)
                              : std::string{};
  if (!suggested.empty()) {
    if (suggested.find('.') == std::string::npos) {
      NSString* ext = file_url ? [file_url pathExtension] : nil;
      if (ext && ext.length > 0) {
        suggested += "." + NSStringToStd(ext);
      } else if (!fallback_ext.empty()) {
        suggested += fallback_ext;
      }
    }
    return suggested;
  }
  if (!url_name.empty()) {
    return url_name;
  }
  return "media" + fallback_ext;
}

// Holds strong references to active ObjC picker delegates & controllers without
// creating Objective-C retain cycles. Cleaned up automatically upon dismissal.
struct ActiveUiSession {
  id delegate = nil;
  UIViewController* controller = nil;

  ~ActiveUiSession() {
    if (controller) {
#if NATIVEAPI_APPLE_PERMISSION_CAMERA
      if ([controller isKindOfClass:[UIImagePickerController class]]) {
        ((UIImagePickerController*)controller).delegate = nil;
      }
#endif
#if NATIVEAPI_IOS_HAS_PHOTOS_UI
      if (@available(iOS 14.0, *)) {
        if ([controller isKindOfClass:[PHPickerViewController class]]) {
          ((PHPickerViewController*)controller).delegate = nil;
        }
      }
#endif
      if (@available(iOS 13.0, *)) {
        if (controller.presentationController.delegate == delegate) {
          controller.presentationController.delegate = nil;
        }
      }
#if !__has_feature(objc_arc)
      [controller release];
#endif
      controller = nil;
    }
    if (delegate) {
#if !__has_feature(objc_arc)
      [delegate release];
#endif
      delegate = nil;
    }
  }
};

std::mutex g_active_sessions_mutex;
std::atomic<uint64_t> g_next_session_id{1};
std::unordered_map<uint64_t, std::shared_ptr<ActiveUiSession>> g_active_sessions;

uint64_t RetainActiveSession(std::shared_ptr<ActiveUiSession> session) {
  const uint64_t id_val = g_next_session_id.fetch_add(1, std::memory_order_relaxed);
  std::lock_guard<std::mutex> lock(g_active_sessions_mutex);
  g_active_sessions.emplace(id_val, std::move(session));
  return id_val;
}

void ReleaseActiveSession(uint64_t session_id) {
  std::shared_ptr<ActiveUiSession> removed;
  {
    std::lock_guard<std::mutex> lock(g_active_sessions_mutex);
    auto it = g_active_sessions.find(session_id);
    if (it != g_active_sessions.end()) {
      removed = std::move(it->second);
      g_active_sessions.erase(it);
    }
  }
  if (!removed) {
    return;
  }
  if ([NSThread isMainThread]) {
    removed.reset();
  } else {
    ios::DispatchToMain([removed = std::move(removed)]() mutable { removed.reset(); });
  }
}

#if NATIVEAPI_IOS_HAS_PHOTOS_UI
struct PHPickerState {
  std::atomic<bool> finished{false};
  uint64_t session_id = 0;
  MediaPickOptions options;
  detail::OnceMediaCallback<std::shared_ptr<MediaPickSession>> callback;
};
#endif

#if NATIVEAPI_APPLE_PERMISSION_CAMERA
struct CameraPickerState {
  std::atomic<bool> finished{false};
  uint64_t session_id = 0;
  CameraCaptureOptions options;
  detail::OnceMediaCallback<CameraCaptureResult> callback;
};
#endif

#if NATIVEAPI_IOS_HAS_PHOTOS_UI
API_AVAILABLE(ios(14.0))
void ExtractPHPickerResults(NSArray<PHPickerResult*>* results,
                            const MediaPickOptions& options,
                            detail::OnceMediaCallback<std::shared_ptr<MediaPickSession>> once) {
  const NSUInteger total_count = results ? results.count : 0;
  if (total_count == 0) {
    once.Complete(detail::MediaPickerAccess::CreateSession(MediaPickStatus::Cancelled));
    return;
  }

  const std::string cache_root = ResolveIosMediaCacheRoot();
  auto slots = std::make_shared<std::vector<std::shared_ptr<MediaAsset>>>(total_count);
  auto slots_mutex = std::make_shared<std::mutex>();
  dispatch_group_t group = dispatch_group_create();

  for (NSUInteger idx = 0; idx < total_count; ++idx) {
    PHPickerResult* result = results[idx];
    NSItemProvider* provider = result.itemProvider;
    if (!provider) {
      continue;
    }

    const bool has_live_bundle =
        options.include_live_photo &&
        [provider hasItemConformingToTypeIdentifier:@"com.apple.live-photo-bundle"];
    const bool has_image = [provider hasItemConformingToTypeIdentifier:@"public.image"];
    const bool has_movie = [provider hasItemConformingToTypeIdentifier:@"public.movie"];
    const bool treat_as_video =
        (options.filter == MediaFilter::Videos) || (has_movie && !has_image && !has_live_bundle);

    if (has_live_bundle) {
      dispatch_group_enter(group);
      [provider loadFileRepresentationForTypeIdentifier:@"com.apple.live-photo-bundle"
                                      completionHandler:^(NSURL* url, NSError* error) {
        if (!error && url && url.path.length > 0) {
          @autoreleasepool {
            std::string bundle_dir = NSStringToStd(url.path);
            std::string img_src;
            std::string mov_src;
            std::error_code ec;
            if (std::filesystem::is_directory(bundle_dir, ec)) {
              for (const auto& entry : std::filesystem::directory_iterator(bundle_dir, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                const std::string p = entry.path().string();
                const MediaType t = detail::InferMediaTypeFromMimeOrName({}, p);
                if (t == MediaType::Image && img_src.empty()) {
                  img_src = p;
                } else if (t == MediaType::Video && mov_src.empty()) {
                  mov_src = p;
                }
              }
            }
            if (!img_src.empty()) {
              const std::string img_name = file_io::ExtractDisplayName(img_src);
              const std::string dst_img =
                  detail::GenerateMediaCacheFilePath(cache_root, img_name, ".jpg");
              int64_t written = 0;
              Size px{0.0, 0.0};
              bool ok = false;
              if (options.max_dimension_px > 0) {
                const Size orig = ProbeIosImagePixelSize(img_src);
                if (std::max(orig.width, orig.height) >
                    static_cast<double>(options.max_dimension_px)) {
                  ok = DownscaleIosImage(img_src, dst_img, options.max_dimension_px,
                                         options.image_quality, px);
                  if (ok) {
                    written = std::max<int64_t>(0, file_io::GetPosixFileSize(dst_img));
                  }
                }
              }
              if (!ok &&
                  file_io::StreamCopyPosixFile(img_src, dst_img, &written) ==
                      FileReadTextStatus::Ok) {
                ok = true;
                px = ProbeIosImagePixelSize(dst_img);
              }
              if (ok) {
                std::optional<std::string> paired_mov;
                if (!mov_src.empty()) {
                  const std::string mov_name = file_io::ExtractDisplayName(mov_src);
                  const std::string dst_mov =
                      detail::GenerateMediaCacheFilePath(cache_root, mov_name, ".mov");
                  if (!dst_mov.empty() &&
                      file_io::StreamCopyPosixFile(mov_src, dst_mov) == FileReadTextStatus::Ok) {
                    paired_mov = dst_mov;
                  }
                }
                detail::MediaAssetData data;
                data.media_type = paired_mov.has_value() ? MediaType::LivePhoto : MediaType::Image;
                data.source_uri = result.assetIdentifier.length > 0
                                      ? ("ph://" + NSStringToStd(result.assetIdentifier))
                                      : NSStringToStd(url.absoluteString);
                data.local_path = dst_img;
                data.file_name = img_name;
                data.mime_type = detail::InferMediaMimeType(img_name);
                data.byte_size = written;
                data.pixel_size = px;
                data.duration = 0.0;
                data.paired_video_local_path = std::move(paired_mov);
                data.owns_local_copy = true;
                auto asset = detail::MediaPickerAccess::CreateAsset(std::move(data));
                std::lock_guard<std::mutex> lock(*slots_mutex);
                (*slots)[idx] = std::move(asset);
              }
            }
          }
        }
        dispatch_group_leave(group);
      }];
      continue;
    }

    NSString* primary_type = treat_as_video ? @"public.movie" : @"public.image";
    if (![provider hasItemConformingToTypeIdentifier:primary_type]) {
      NSArray<NSString*>* registered = provider.registeredTypeIdentifiers;
      if (registered.count > 0) {
        primary_type = registered.firstObject;
      }
    }

    const std::string asset_id_uri =
        (result.assetIdentifier && result.assetIdentifier.length > 0)
            ? ("ph://" + NSStringToStd(result.assetIdentifier))
            : std::string{};
    const bool also_load_paired_movie =
        !treat_as_video && options.include_live_photo && has_image && has_movie;

    auto paired_mov_holder = std::make_shared<std::optional<std::string>>();
    dispatch_group_t item_group = dispatch_group_create();
    auto data_holder = std::make_shared<detail::MediaAssetData>();
    auto data_ok = std::make_shared<std::atomic<bool>>(false);

    dispatch_group_enter(item_group);
    [provider loadFileRepresentationForTypeIdentifier:primary_type
                                    completionHandler:^(NSURL* url, NSError* error) {
      if (!error && url && url.path.length > 0) {
        @autoreleasepool {
          const std::string src_path = NSStringToStd(url.path);
          const std::string fallback_ext = treat_as_video ? ".mp4" : ".jpg";
          const std::string file_name = ResolveSuggestedName(provider, url, fallback_ext);
          const std::string mime = InferIosMimeTypeForUrl(url, file_name);
          const std::string dst_path =
              detail::GenerateMediaCacheFilePath(cache_root, file_name, fallback_ext);

          int64_t written = 0;
          Size px{0.0, 0.0};
          double duration = 0.0;
          bool copied = false;

          if (!treat_as_video && options.max_dimension_px > 0) {
            const Size orig = ProbeIosImagePixelSize(src_path);
            if (std::max(orig.width, orig.height) >
                static_cast<double>(options.max_dimension_px)) {
              copied = DownscaleIosImage(src_path, dst_path, options.max_dimension_px,
                                         options.image_quality, px);
              if (copied) {
                written = std::max<int64_t>(0, file_io::GetPosixFileSize(dst_path));
              }
            }
          }

          if (!copied && !dst_path.empty() &&
              file_io::StreamCopyPosixFile(src_path, dst_path, &written) ==
                  FileReadTextStatus::Ok) {
            copied = true;
            if (treat_as_video) {
              ProbeIosVideoMetadata(dst_path, px, duration);
            } else {
              px = ProbeIosImagePixelSize(dst_path);
            }
          }

          if (copied) {
            data_holder->media_type = treat_as_video ? MediaType::Video : MediaType::Image;
            data_holder->source_uri =
                !asset_id_uri.empty() ? asset_id_uri : NSStringToStd(url.absoluteString);
            data_holder->local_path = dst_path;
            data_holder->file_name = file_name;
            data_holder->mime_type = mime;
            data_holder->byte_size = written;
            data_holder->pixel_size = px;
            data_holder->duration = duration;
            data_holder->owns_local_copy = true;
            data_ok->store(true, std::memory_order_release);
          }
        }
      }
      dispatch_group_leave(item_group);
    }];

    if (also_load_paired_movie) {
      dispatch_group_enter(item_group);
      [provider loadFileRepresentationForTypeIdentifier:@"public.movie"
                                      completionHandler:^(NSURL* mov_url, NSError* mov_err) {
        if (!mov_err && mov_url && mov_url.path.length > 0) {
          @autoreleasepool {
            const std::string mov_src = NSStringToStd(mov_url.path);
            const std::string mov_name = ResolveSuggestedName(provider, mov_url, ".mov");
            const std::string mov_dst =
                detail::GenerateMediaCacheFilePath(cache_root, mov_name, ".mov");
            if (!mov_dst.empty() &&
                file_io::StreamCopyPosixFile(mov_src, mov_dst) == FileReadTextStatus::Ok) {
              *paired_mov_holder = mov_dst;
            }
          }
        }
        dispatch_group_leave(item_group);
      }];
    }

    dispatch_group_enter(group);
    dispatch_group_notify(item_group, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      if (data_ok->load(std::memory_order_acquire)) {
        if (paired_mov_holder->has_value()) {
          data_holder->media_type = MediaType::LivePhoto;
          data_holder->paired_video_local_path = *paired_mov_holder;
        }
        auto asset = detail::MediaPickerAccess::CreateAsset(std::move(*data_holder));
        std::lock_guard<std::mutex> lock(*slots_mutex);
        (*slots)[idx] = std::move(asset);
      }
      dispatch_group_leave(group);
    });
#if !__has_feature(objc_arc)
    dispatch_release(item_group);
#endif
  }

  dispatch_group_notify(group, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    std::vector<std::shared_ptr<MediaAsset>> assets;
    {
      std::lock_guard<std::mutex> lock(*slots_mutex);
      for (auto& a : *slots) {
        if (a) {
          assets.push_back(std::move(a));
        }
      }
    }
    if (assets.empty()) {
      once.Complete(detail::MediaPickerAccess::CreateSession(
          MediaPickStatus::Failed, {}, "Failed to import selected media assets"));
    } else {
      once.Complete(
          detail::MediaPickerAccess::CreateSession(MediaPickStatus::Ok, std::move(assets)));
    }
  });
#if !__has_feature(objc_arc)
  dispatch_release(group);
#endif
}
#endif  // NATIVEAPI_IOS_HAS_PHOTOS_UI

}  // namespace
}  // namespace nativeapi

#if NATIVEAPI_IOS_HAS_PHOTOS_UI
API_AVAILABLE(ios(14.0))
@interface NativeApiPHPickerDelegate
    : NSObject <PHPickerViewControllerDelegate, UIAdaptivePresentationControllerDelegate> {
 @public
  std::shared_ptr<nativeapi::PHPickerState> _state;
}
@end

@implementation NativeApiPHPickerDelegate

- (void)completeWithResults:(NSArray<PHPickerResult*>*)results cancelled:(BOOL)cancelled {
  auto state = _state;
  if (!state) {
    return;
  }
  bool expected = false;
  if (!state->finished.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
    return;
  }
#if !__has_feature(objc_arc)
  [[self retain] autorelease];
#endif
  _state.reset();
  const uint64_t sid = state->session_id;
  nativeapi::ReleaseActiveSession(sid);

  if (cancelled || !results || results.count == 0) {
    state->callback.Complete(
        nativeapi::detail::MediaPickerAccess::CreateSession(nativeapi::MediaPickStatus::Cancelled));
    return;
  }
  nativeapi::ExtractPHPickerResults(results, state->options, state->callback);
}

- (void)picker:(PHPickerViewController*)picker
    didFinishPicking:(NSArray<PHPickerResult*>*)results {
  [picker dismissViewControllerAnimated:YES completion:nil];
  [self completeWithResults:results cancelled:(results.count == 0)];
}

- (void)presentationControllerDidDismiss:(UIPresentationController*)presentationController {
  (void)presentationController;
  [self completeWithResults:nil cancelled:YES];
}

@end
#endif  // NATIVEAPI_IOS_HAS_PHOTOS_UI

#if NATIVEAPI_APPLE_PERMISSION_CAMERA
@interface NativeApiCameraPickerDelegate
    : NSObject <UIImagePickerControllerDelegate,
                UINavigationControllerDelegate,
                UIAdaptivePresentationControllerDelegate> {
 @public
  std::shared_ptr<nativeapi::CameraPickerState> _state;
}
@end

@implementation NativeApiCameraPickerDelegate

- (void)finishCancelled {
  auto state = _state;
  if (!state) {
    return;
  }
  bool expected = false;
  if (!state->finished.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
    return;
  }
#if !__has_feature(objc_arc)
  [[self retain] autorelease];
#endif
  _state.reset();
  nativeapi::ReleaseActiveSession(state->session_id);
  state->callback.Complete(
      nativeapi::CameraCaptureResult{nativeapi::MediaPickStatus::Cancelled, nullptr, {}});
}

- (void)imagePickerControllerDidCancel:(UIImagePickerController*)picker {
  [picker dismissViewControllerAnimated:YES completion:nil];
  [self finishCancelled];
}

- (void)presentationControllerDidDismiss:(UIPresentationController*)presentationController {
  (void)presentationController;
  [self finishCancelled];
}

- (void)imagePickerController:(UIImagePickerController*)picker
    didFinishPickingMediaWithInfo:(NSDictionary<UIImagePickerControllerInfoKey, id>*)info {
  [picker dismissViewControllerAnimated:YES completion:nil];

  auto state = _state;
  if (!state) {
    return;
  }
  bool expected = false;
  if (!state->finished.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
    return;
  }
#if !__has_feature(objc_arc)
  [[self retain] autorelease];
#endif
  _state.reset();
  nativeapi::ReleaseActiveSession(state->session_id);

  NSURL* media_url = [info objectForKey:UIImagePickerControllerMediaURL];
  UIImage* captured_image = [info objectForKey:UIImagePickerControllerOriginalImage];
  const nativeapi::CameraCaptureOptions opts = state->options;
  auto callback = state->callback;

#if !__has_feature(objc_arc)
  [media_url retain];
  [captured_image retain];
#endif

  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    @autoreleasepool {
      const std::string cache_root = nativeapi::ResolveIosMediaCacheRoot();
      if (media_url && media_url.path.length > 0) {
        const std::string src_path = nativeapi::NSStringToStd(media_url.path);
        const std::string name = nativeapi::file_io::ExtractDisplayName(src_path);
        const std::string dst_path =
            nativeapi::detail::GenerateMediaCacheFilePath(cache_root, name, ".mov");
        int64_t written = 0;
        if (!dst_path.empty() &&
            nativeapi::file_io::StreamCopyPosixFile(src_path, dst_path, &written) ==
                nativeapi::FileReadTextStatus::Ok) {
          nativeapi::Size px{0.0, 0.0};
          double duration = 0.0;
          nativeapi::ProbeIosVideoMetadata(dst_path, px, duration);

          nativeapi::detail::MediaAssetData data;
          data.media_type = nativeapi::MediaType::Video;
          data.source_uri = nativeapi::NSStringToStd(media_url.absoluteString);
          data.local_path = dst_path;
          data.file_name = name;
          data.mime_type = nativeapi::InferIosMimeTypeForUrl(media_url, name);
          data.byte_size = written;
          data.pixel_size = px;
          data.duration = duration;
          data.owns_local_copy = true;
          auto asset = nativeapi::detail::MediaPickerAccess::CreateAsset(std::move(data));
          callback.Complete(nativeapi::CameraCaptureResult{nativeapi::MediaPickStatus::Ok,
                                                           std::move(asset), {}});
        } else {
          callback.Complete(nativeapi::CameraCaptureResult{
              nativeapi::MediaPickStatus::Failed, nullptr, "Failed to cache captured video"});
        }
      } else if (captured_image) {
        const double q = nativeapi::detail::ClampImageQuality(opts.image_quality);
        NSData* jpeg_data = UIImageJPEGRepresentation(captured_image, static_cast<CGFloat>(q));
        const std::string dst_path =
            nativeapi::detail::GenerateMediaCacheFilePath(cache_root, "capture.jpg", ".jpg");
        if (jpeg_data && jpeg_data.length > 0 && !dst_path.empty() &&
            [jpeg_data writeToFile:nativeapi::StdToNSString(dst_path) atomically:YES]) {
          const nativeapi::Size px = nativeapi::ProbeIosImagePixelSize(dst_path);
          nativeapi::detail::MediaAssetData data;
          data.media_type = nativeapi::MediaType::Image;
          data.source_uri = "file://" + dst_path;
          data.local_path = dst_path;
          data.file_name = nativeapi::file_io::ExtractDisplayName(dst_path);
          data.mime_type = "image/jpeg";
          data.byte_size = static_cast<int64_t>(jpeg_data.length);
          data.pixel_size = px;
          data.duration = 0.0;
          data.owns_local_copy = true;
          auto asset = nativeapi::detail::MediaPickerAccess::CreateAsset(std::move(data));
          callback.Complete(nativeapi::CameraCaptureResult{nativeapi::MediaPickStatus::Ok,
                                                           std::move(asset), {}});
        } else {
          callback.Complete(nativeapi::CameraCaptureResult{
              nativeapi::MediaPickStatus::Failed, nullptr, "Failed to save captured image"});
        }
      } else {
        callback.Complete(nativeapi::CameraCaptureResult{
            nativeapi::MediaPickStatus::Failed, nullptr, "Camera returned no media payload"});
      }
    }
#if !__has_feature(objc_arc)
    [media_url release];
    [captured_image release];
#endif
  });
}

@end
#endif  // NATIVEAPI_APPLE_PERMISSION_CAMERA

namespace nativeapi {

class MediaPicker::Impl {};

MediaPicker::MediaPicker() : pimpl_(std::make_unique<Impl>()) {}

MediaPicker::~MediaPicker() = default;

MediaPicker& MediaPicker::GetInstance() {
  static MediaPicker instance;
  return instance;
}

bool MediaPicker::IsSupported() {
#if NATIVEAPI_IOS_HAS_PHOTOS_UI
  if (@available(iOS 14.0, *)) {
    return NSClassFromString(@"PHPickerViewController") != nil;
  }
#endif
  return false;
}

bool MediaPicker::IsCameraSupported() {
#if NATIVEAPI_APPLE_PERMISSION_CAMERA
  return [UIImagePickerController isSourceTypeAvailable:UIImagePickerControllerSourceTypeCamera] ==
         YES;
#else
  return false;
#endif
}

void MediaPicker::PickMedia(const MediaPickOptions& options,
                            std::function<void(std::shared_ptr<MediaPickSession>)> callback) {
  detail::OnceMediaCallback<std::shared_ptr<MediaPickSession>> once(std::move(callback));

#if !NATIVEAPI_IOS_HAS_PHOTOS_UI
  once.Complete(detail::MediaPickerAccess::CreateSession(
      MediaPickStatus::Unsupported, {}, "PhotosUI PHPickerViewController is unavailable"));
  return;
#else
  if (@available(iOS 14.0, *)) {
    auto launch = [options, once]() {
      @autoreleasepool {
        UIViewController* presenter = ios::GetTopPresentingViewController();
        if (!presenter) {
          once.Complete(detail::MediaPickerAccess::CreateSession(
              MediaPickStatus::Failed, {},
              "No active UIViewController available to present media picker"));
          return;
        }

        // Zero-permission configuration: NEVER pass PHPhotoLibrary.sharedPhotoLibrary.
        PHPickerConfiguration* config = [[PHPickerConfiguration alloc] init];
        config.selectionLimit = (options.max_selection <= 0) ? 0 : options.max_selection;
        config.preferredAssetRepresentationMode =
            PHPickerConfigurationAssetRepresentationModeCurrent;

        if (options.filter == MediaFilter::Images) {
          if (options.include_live_photo) {
            config.filter = [PHPickerFilter anyFilterMatchingSubfilters:@[
              [PHPickerFilter imagesFilter],
              [PHPickerFilter livePhotosFilter],
            ]];
          } else {
            config.filter = [PHPickerFilter imagesFilter];
          }
        } else if (options.filter == MediaFilter::Videos) {
          config.filter = [PHPickerFilter videosFilter];
        } else {
          if (options.include_live_photo) {
            config.filter = [PHPickerFilter anyFilterMatchingSubfilters:@[
              [PHPickerFilter imagesFilter],
              [PHPickerFilter videosFilter],
              [PHPickerFilter livePhotosFilter],
            ]];
          } else {
            config.filter = [PHPickerFilter anyFilterMatchingSubfilters:@[
              [PHPickerFilter imagesFilter],
              [PHPickerFilter videosFilter],
            ]];
          }
        }

        PHPickerViewController* picker =
            [[PHPickerViewController alloc] initWithConfiguration:config];
#if !__has_feature(objc_arc)
        [config release];
#endif
        if (!picker) {
          once.Complete(detail::MediaPickerAccess::CreateSession(
              MediaPickStatus::Failed, {}, "Failed to create PHPickerViewController"));
          return;
        }

        NativeApiPHPickerDelegate* delegate = [[NativeApiPHPickerDelegate alloc] init];
        auto session = std::make_shared<ActiveUiSession>();
        session->delegate = delegate;
        session->controller = picker;
        const uint64_t sid = RetainActiveSession(session);

        auto state = std::make_shared<PHPickerState>();
        state->session_id = sid;
        state->options = options;
        state->callback = once;
        delegate->_state = state;

        picker.delegate = delegate;
        picker.presentationController.delegate = delegate;
        [presenter presentViewController:picker animated:YES completion:nil];
      }
    };

    if ([NSThread isMainThread]) {
      launch();
    } else {
      ios::DispatchToMain(std::move(launch));
    }
  } else {
    once.Complete(detail::MediaPickerAccess::CreateSession(
        MediaPickStatus::Unsupported, {}, "PHPickerViewController requires iOS 14.0 or later"));
  }
#endif
}

void MediaPicker::CaptureFromCamera(const CameraCaptureOptions& options,
                                    std::function<void(const CameraCaptureResult&)> callback) {
  detail::OnceMediaCallback<CameraCaptureResult> once(std::move(callback));

#if !NATIVEAPI_APPLE_PERMISSION_CAMERA
  (void)options;
  once.Complete(CameraCaptureResult{
      MediaPickStatus::Unsupported, nullptr,
      "Camera capture is disabled (NATIVEAPI_APPLE_PERMISSION_CAMERA=0)"});
  return;
#else
  auto launch = [options, once]() {
    @autoreleasepool {
      if (![UIImagePickerController
              isSourceTypeAvailable:UIImagePickerControllerSourceTypeCamera]) {
        once.Complete(CameraCaptureResult{
            MediaPickStatus::Unsupported, nullptr, "Camera hardware is not available on this device"});
        return;
      }

      if (!HasNonEmptyInfoPlistKey(@"NSCameraUsageDescription")) {
        once.Complete(CameraCaptureResult{
            MediaPickStatus::PermissionDenied, nullptr,
            "Missing NSCameraUsageDescription in Info.plist"});
        return;
      }

      const AVAuthorizationStatus auth =
          [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
      if (auth == AVAuthorizationStatusDenied || auth == AVAuthorizationStatusRestricted) {
        once.Complete(CameraCaptureResult{
            MediaPickStatus::PermissionDenied, nullptr, "Camera permission is denied or restricted"});
        return;
      }

      UIViewController* presenter = ios::GetTopPresentingViewController();
      if (!presenter) {
        once.Complete(CameraCaptureResult{
            MediaPickStatus::Failed, nullptr,
            "No active UIViewController available to present camera"});
        return;
      }

      UIImagePickerController* picker = [[UIImagePickerController alloc] init];
      picker.sourceType = UIImagePickerControllerSourceTypeCamera;
      picker.allowsEditing = NO;

      const bool is_video = (options.capture_type == MediaType::Video);
      if (is_video) {
#if NATIVEAPI_IOS_HAS_UTTYPE
        if (@available(iOS 14.0, *)) {
          picker.mediaTypes = @[ UTTypeMovie.identifier ];
        } else {
          picker.mediaTypes = @[ @"public.movie" ];
        }
#else
        picker.mediaTypes = @[ @"public.movie" ];
#endif
        picker.cameraCaptureMode = UIImagePickerControllerCameraCaptureModeVideo;
        if (options.max_video_duration_seconds > 0.0) {
          picker.videoMaximumDuration = options.max_video_duration_seconds;
        }
      } else {
#if NATIVEAPI_IOS_HAS_UTTYPE
        if (@available(iOS 14.0, *)) {
          picker.mediaTypes = @[ UTTypeImage.identifier ];
        } else {
          picker.mediaTypes = @[ @"public.image" ];
        }
#else
        picker.mediaTypes = @[ @"public.image" ];
#endif
        picker.cameraCaptureMode = UIImagePickerControllerCameraCaptureModePhoto;
      }

      const UIImagePickerControllerCameraDevice desired =
          (options.preferred_camera == CameraDevice::Front)
              ? UIImagePickerControllerCameraDeviceFront
              : UIImagePickerControllerCameraDeviceRear;
      if ([UIImagePickerController isCameraDeviceAvailable:desired]) {
        picker.cameraDevice = desired;
      }

      NativeApiCameraPickerDelegate* delegate = [[NativeApiCameraPickerDelegate alloc] init];
      auto session = std::make_shared<ActiveUiSession>();
      session->delegate = delegate;
      session->controller = picker;
      const uint64_t sid = RetainActiveSession(session);

      auto state = std::make_shared<CameraPickerState>();
      state->session_id = sid;
      state->options = options;
      state->callback = once;
      delegate->_state = state;

      picker.delegate = delegate;
      if (@available(iOS 13.0, *)) {
        picker.presentationController.delegate = delegate;
      }
      [presenter presentViewController:picker animated:YES completion:nil];
    }
  };

  if ([NSThread isMainThread]) {
    launch();
  } else {
    ios::DispatchToMain(std::move(launch));
  }
#endif  // NATIVEAPI_APPLE_PERMISSION_CAMERA
}

namespace detail {

std::shared_ptr<Image> LoadMediaThumbnailPlatform(const MediaAssetData& data,
                                                  int max_dimension_px) {
  if (data.local_path.empty()) {
    return nullptr;
  }
  @autoreleasepool {
    NSURL* url = [NSURL fileURLWithPath:StdToNSString(data.local_path)];
    if (!url) {
      return nullptr;
    }

    if (data.media_type == MediaType::Video) {
      AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:nil];
      if (!asset) {
        return nullptr;
      }
      AVAssetImageGenerator* gen = [AVAssetImageGenerator assetImageGeneratorWithAsset:asset];
      gen.appliesPreferredTrackTransform = YES;
      gen.maximumSize = CGSizeMake(max_dimension_px, max_dimension_px);
      NSError* err = nil;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      CGImageRef cg_img = [gen copyCGImageAtTime:kCMTimeZero actualTime:nullptr error:&err];
#pragma clang diagnostic pop
      if (!cg_img) {
        return nullptr;
      }
      auto img = CreateIosImageFromCGImage(cg_img);
      CGImageRelease(cg_img);
      return img;
    }

    CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)url, nullptr);
    if (!source) {
      return Image::FromFile(data.local_path);
    }
    NSDictionary* opts = @{
      (__bridge NSString*)kCGImageSourceCreateThumbnailFromImageAlways : @YES,
      (__bridge NSString*)kCGImageSourceCreateThumbnailWithTransform : @YES,
      (__bridge NSString*)kCGImageSourceShouldCacheImmediately : @YES,
      (__bridge NSString*)kCGImageSourceThumbnailMaxPixelSize : @(max_dimension_px),
    };
    CGImageRef cg_img =
        CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)opts);
    CFRelease(source);
    if (!cg_img) {
      return Image::FromFile(data.local_path);
    }
    auto img = CreateIosImageFromCGImage(cg_img);
    CGImageRelease(cg_img);
    return img;
  }
}

}  // namespace detail
}  // namespace nativeapi
