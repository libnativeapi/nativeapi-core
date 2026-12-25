#import <AVFoundation/AVFoundation.h>
#import <Cocoa/Cocoa.h>
#import <CoreMedia/CoreMedia.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#if __has_include(<UniformTypeIdentifiers/UniformTypeIdentifiers.h>)
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#define NATIVEAPI_MACOS_MEDIA_HAS_UTTYPE 1
#else
#define NATIVEAPI_MACOS_MEDIA_HAS_UTTYPE 0
#endif

asm(".linker_option \"-framework\", \"ImageIO\"");
asm(".linker_option \"-framework\", \"AVFoundation\"");
asm(".linker_option \"-framework\", \"CoreMedia\"");

#include <cmath>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../file_dialog.h"
#include "../../foundation/log.h"
#include "../../media_picker.h"
#include "../../media_picker_internal.h"
#include "../shared/file_io_common.h"
#include "image_macos.h"

namespace nativeapi {
namespace {

NSString* StdToNSString(const std::string& value) {
  NSString* str = [NSString stringWithUTF8String:value.c_str()];
  return str ? str : @"";
}

std::string NSStringToStd(NSString* value) {
  if (!value) {
    return {};
  }
  const char* utf8 = [value UTF8String];
  return utf8 ? std::string(utf8) : std::string{};
}

Size ProbeMacImagePixelSize(const std::string& path) {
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

void ProbeMacVideoMetadata(const std::string& path, Size& size_out, double& duration_out) {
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
      CGSize natural = track.naturalSize;
      CGAffineTransform transform = track.preferredTransform;
      CGSize transformed = CGSizeApplyAffineTransform(natural, transform);
      const double w = std::fabs(transformed.width);
      const double h = std::fabs(transformed.height);
      if (w > 0.0 && h > 0.0) {
        size_out = {w, h};
      }
    }
  }
}

bool DownscaleMacImage(const std::string& src_path,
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
    std::string ext = file_io::ExtractDisplayName(dst_path);
    const size_t dot = ext.rfind('.');
    std::string lower_ext = (dot != std::string::npos) ? ext.substr(dot + 1) : "";
    for (char& ch : lower_ext) {
      ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    CFStringRef uti = (lower_ext == "png") ? CFSTR("public.png") : CFSTR("public.jpeg");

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

std::string InferMacMimeType(const std::string& path, const std::string& name) {
#if NATIVEAPI_MACOS_MEDIA_HAS_UTTYPE
  @autoreleasepool {
    if (@available(macOS 11.0, *)) {
      NSString* ext = [StdToNSString(path) pathExtension];
      if (ext.length > 0) {
        UTType* type = [UTType typeWithFilenameExtension:ext];
        if (type && type.preferredMIMEType.length > 0) {
          return NSStringToStd(type.preferredMIMEType);
        }
      }
    }
  }
#endif
  return detail::InferMediaMimeType(name);
}

std::shared_ptr<MediaAsset> ImportDesktopFileOnWorker(const std::string& src_path,
                                                      const MediaPickOptions& options,
                                                      const std::string& cache_root) {
  if (src_path.empty()) {
    return nullptr;
  }
  const std::string file_name = file_io::ExtractDisplayName(src_path);
  const std::string mime_type = InferMacMimeType(src_path, file_name);
  const MediaType media_type = detail::InferMediaTypeFromMimeOrName(mime_type, file_name);

  const std::string dst_path = detail::GenerateMediaCacheFilePath(cache_root, file_name);
  if (dst_path.empty()) {
    return nullptr;
  }

  Size pixel_size{0.0, 0.0};
  double duration = 0.0;
  int64_t byte_size = 0;
  bool copied = false;

  if (media_type == MediaType::Image && options.max_dimension_px > 0) {
    const Size orig = ProbeMacImagePixelSize(src_path);
    const double max_edge = std::max(orig.width, orig.height);
    if (max_edge > static_cast<double>(options.max_dimension_px)) {
      copied = DownscaleMacImage(src_path, dst_path, options.max_dimension_px,
                                 options.image_quality, pixel_size);
      if (copied) {
        byte_size = std::max<int64_t>(0, file_io::GetPosixFileSize(dst_path));
      }
    }
  }

  if (!copied) {
    int64_t written = 0;
    if (file_io::StreamCopyPosixFile(src_path, dst_path, &written) != FileReadTextStatus::Ok) {
      return nullptr;
    }
    byte_size = written;
    if (media_type == MediaType::Image) {
      pixel_size = ProbeMacImagePixelSize(dst_path);
    } else if (media_type == MediaType::Video) {
      ProbeMacVideoMetadata(dst_path, pixel_size, duration);
    }
  }

  detail::MediaAssetData data;
  data.media_type = media_type;
  data.source_uri = "file://" + src_path;
  data.local_path = dst_path;
  data.file_name = file_name;
  data.mime_type = mime_type;
  data.byte_size = byte_size;
  data.pixel_size = pixel_size;
  data.duration = duration;
  data.owns_local_copy = true;
  return detail::MediaPickerAccess::CreateAsset(std::move(data));
}

}  // namespace

class MediaPicker::Impl {};

MediaPicker::MediaPicker() : pimpl_(std::make_unique<Impl>()) {}

MediaPicker::~MediaPicker() = default;

MediaPicker& MediaPicker::GetInstance() {
  static MediaPicker instance;
  return instance;
}

bool MediaPicker::IsSupported() {
  return true;
}

bool MediaPicker::IsCameraSupported() {
  return false;
}

void MediaPicker::PickMedia(const MediaPickOptions& options,
                            std::function<void(std::shared_ptr<MediaPickSession>)> callback) {
  detail::OnceMediaCallback<std::shared_ptr<MediaPickSession>> once(std::move(callback));

  const FileDialogMode mode =
      (options.max_selection == 1) ? FileDialogMode::OpenFile : FileDialogMode::OpenFiles;
  auto dialog = std::make_shared<FileDialog>(mode);
  dialog->SetFileTypes(detail::GetMediaExtensionsForFilter(options.filter));

  dialog->OpenAsync([dialog, options, once](bool accepted) {
    const FileDialogResult res = dialog->GetResult();
    if (!accepted || res != FileDialogResult::Accepted) {
      if (res == FileDialogResult::Cancelled) {
        once.Complete(detail::MediaPickerAccess::CreateSession(MediaPickStatus::Cancelled));
      } else if (res == FileDialogResult::PermissionDenied) {
        once.Complete(detail::MediaPickerAccess::CreateSession(
            MediaPickStatus::PermissionDenied, {}, dialog->GetLastError()));
      } else if (res == FileDialogResult::Unsupported) {
        once.Complete(detail::MediaPickerAccess::CreateSession(
            MediaPickStatus::Unsupported, {}, dialog->GetLastError()));
      } else {
        once.Complete(detail::MediaPickerAccess::CreateSession(
            MediaPickStatus::Failed, {}, dialog->GetLastError()));
      }
      return;
    }

    std::vector<std::string> paths = dialog->GetPaths();
    if (paths.empty()) {
      once.Complete(detail::MediaPickerAccess::CreateSession(MediaPickStatus::Cancelled));
      return;
    }
    if (options.max_selection > 0 &&
        paths.size() > static_cast<size_t>(options.max_selection)) {
      paths.resize(static_cast<size_t>(options.max_selection));
    }

    const std::string cache_root = detail::ResolveMediaCacheRoot();
    std::thread([paths = std::move(paths), options, cache_root, once]() {
      std::vector<std::shared_ptr<MediaAsset>> assets;
      assets.reserve(paths.size());
      for (const auto& path : paths) {
        auto asset = ImportDesktopFileOnWorker(path, options, cache_root);
        if (asset) {
          assets.push_back(std::move(asset));
        }
      }
      if (assets.empty()) {
        once.Complete(detail::MediaPickerAccess::CreateSession(
            MediaPickStatus::Failed, {}, "Failed to cache selected media files"));
        return;
      }
      once.Complete(detail::MediaPickerAccess::CreateSession(MediaPickStatus::Ok, std::move(assets)));
    }).detach();
  });
}

void MediaPicker::CaptureFromCamera(const CameraCaptureOptions& /*options*/,
                                    std::function<void(const CameraCaptureResult&)> callback) {
  detail::OnceMediaCallback<CameraCaptureResult> once(std::move(callback));
  once.Complete(CameraCaptureResult{
      MediaPickStatus::Unsupported, nullptr, "Camera capture is not supported on macOS"});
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
      auto img = CreateImageFromCGImage(cg_img, "PNG");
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
    auto img = CreateImageFromCGImage(cg_img, "PNG");
    CGImageRelease(cg_img);
    return img;
  }
}

}  // namespace detail
}  // namespace nativeapi
