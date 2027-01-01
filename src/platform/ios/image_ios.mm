#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <UIKit/UIKit.h>
#include <algorithm>
#include <memory>
#include <string>
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../image_utils.h"

asm(".linker_option \"-framework\", \"ImageIO\"");

namespace nativeapi {

namespace {

std::string FormatFromCGImageSourceIOS(CGImageSourceRef source,
                                       const uint8_t* fallback_bytes,
                                       size_t fallback_size) {
  if (source) {
    CFStringRef uti = CGImageSourceGetType(source);
    if (uti) {
      NSString* str = (__bridge NSString*)uti;
      if ([str isEqualToString:@"public.png"]) return "PNG";
      if ([str isEqualToString:@"public.jpeg"]) return "JPEG";
      if ([str isEqualToString:@"org.webmproject.webp"]) return "WEBP";
      if ([str isEqualToString:@"public.tiff"]) return "TIFF";
      if ([str isEqualToString:@"com.compuserve.gif"]) return "GIF";
      if ([str isEqualToString:@"com.microsoft.bmp"]) return "BMP";
      if ([str isEqualToString:@"com.microsoft.ico"]) return "ICO";
      if ([str isEqualToString:@"public.heic"] || [str isEqualToString:@"public.heif"]) {
        return "HEIC";
      }
    }
  }
  return detail::DetectImageFormatFromBytes(fallback_bytes, fallback_size);
}

CGImageRef CreateOrientedCGImageFromSourceIOS(CGImageSourceRef source, int max_dimension) {
  if (!source || CGImageSourceGetCount(source) == 0) {
    return nullptr;
  }
  int pixel_w = 0;
  int pixel_h = 0;
  CFDictionaryRef props = CGImageSourceCopyPropertiesAtIndex(source, 0, nullptr);
  if (props) {
    NSNumber* w_num = ((__bridge NSDictionary*)props)[(__bridge NSString*)kCGImagePropertyPixelWidth];
    NSNumber* h_num = ((__bridge NSDictionary*)props)[(__bridge NSString*)kCGImagePropertyPixelHeight];
    if (w_num) pixel_w = [w_num intValue];
    if (h_num) pixel_h = [h_num intValue];
    CFRelease(props);
  }
  int max_edge = std::max(pixel_w, pixel_h);
  if (max_edge <= 0) {
    CGImageRef raw = CGImageSourceCreateImageAtIndex(source, 0, nullptr);
    if (raw) {
      max_edge = static_cast<int>(std::max(CGImageGetWidth(raw), CGImageGetHeight(raw)));
      CFRelease(raw);
    }
  }
  if (max_edge <= 0) {
    return nullptr;
  }
  const int target_max = max_dimension > 0 ? std::min(max_dimension, max_edge) : max_edge;
  NSDictionary* opts = @{
    (__bridge NSString*)kCGImageSourceCreateThumbnailFromImageAlways : @YES,
    (__bridge NSString*)kCGImageSourceCreateThumbnailWithTransform : @YES,
    (__bridge NSString*)kCGImageSourceShouldCacheImmediately : @YES,
    (__bridge NSString*)kCGImageSourceThumbnailMaxPixelSize : @(target_max),
  };
  return CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)opts);
}

ImageRGBABuffer ExtractRgbaFromCGImageIOS(CGImageRef cg_image, int max_dimension) {
  ImageRGBABuffer result;
  if (!cg_image) {
    return result;
  }
  const int src_w = static_cast<int>(CGImageGetWidth(cg_image));
  const int src_h = static_cast<int>(CGImageGetHeight(cg_image));
  int dst_w = 0;
  int dst_h = 0;
  detail::ComputeScaledDimensions(src_w, src_h, max_dimension, dst_w, dst_h);
  if (dst_w <= 0 || dst_h <= 0) {
    return result;
  }
  std::vector<uint8_t> pixels(static_cast<size_t>(dst_w) * static_cast<size_t>(dst_h) * 4, 0);
  CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  if (!cs) {
    cs = CGColorSpaceCreateDeviceRGB();
  }
  const CGBitmapInfo info =
      static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big;
  CGContextRef ctx =
      CGBitmapContextCreate(pixels.data(), static_cast<size_t>(dst_w), static_cast<size_t>(dst_h),
                            8, static_cast<size_t>(dst_w) * 4, cs, info);
  CGColorSpaceRelease(cs);
  if (!ctx) {
    return result;
  }
  CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
  CGContextDrawImage(ctx, CGRectMake(0, 0, dst_w, dst_h), cg_image);
  CGContextRelease(ctx);

  for (size_t i = 0; i + 3 < pixels.size(); i += 4) {
    const uint8_t a = pixels[i + 3];
    if (a > 0 && a < 255) {
      pixels[i] = static_cast<uint8_t>(std::min<int>(255, (pixels[i] * 255 + a / 2) / a));
      pixels[i + 1] = static_cast<uint8_t>(std::min<int>(255, (pixels[i + 1] * 255 + a / 2) / a));
      pixels[i + 2] = static_cast<uint8_t>(std::min<int>(255, (pixels[i + 2] * 255 + a / 2) / a));
    }
  }
  result.width = dst_w;
  result.height = dst_h;
  result.pixels = std::move(pixels);
  return result;
}

CGImageRef CreateScaledCGImageIOS(CGImageRef src, int target_w, int target_h) {
  if (!src || target_w <= 0 || target_h <= 0) {
    return nullptr;
  }
  CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  if (!cs) {
    cs = CGColorSpaceCreateDeviceRGB();
  }
  const CGBitmapInfo info =
      static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big;
  CGContextRef ctx = CGBitmapContextCreate(nullptr, static_cast<size_t>(target_w),
                                           static_cast<size_t>(target_h), 8,
                                           static_cast<size_t>(target_w) * 4, cs, info);
  CGColorSpaceRelease(cs);
  if (!ctx) {
    return nullptr;
  }
  CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
  CGContextDrawImage(ctx, CGRectMake(0, 0, target_w, target_h), src);
  CGImageRef out = CGBitmapContextCreateImage(ctx);
  CGContextRelease(ctx);
  return out;
}

}  // namespace

class Image::Impl {
 public:
  Impl() : ui_image_(nil), source_data_(nil), source_is_file_(false), size_({0, 0}), format_("Unknown") {}

  ~Impl() {
#if !__has_feature(objc_arc)
    [ui_image_ release];
    [source_data_ release];
#endif
  }
  void Set(UIImage* image) {
#if !__has_feature(objc_arc)
    [image retain];
    [ui_image_ release];
#endif
    ui_image_ = image;
  }
  void SetSourceData(NSData* data) {
#if !__has_feature(objc_arc)
    [data retain];
    [source_data_ release];
#endif
    source_data_ = data;
  }
  CGImageSourceRef CreateImageSource() const {
    if (source_data_) {
      return CGImageSourceCreateWithData((__bridge CFDataRef)source_data_, nullptr);
    }
    if (source_is_file_ && !source_.empty()) {
      NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:source_.c_str()]];
      if (url) {
        return CGImageSourceCreateWithURL((__bridge CFURLRef)url, nullptr);
      }
    }
    return nullptr;
  }

  UIImage* ui_image_;
  NSData* source_data_;
  std::string source_;
  bool source_is_file_;
  Size size_;
  std::string format_;
};

Image::Image() : pimpl_(std::make_unique<Impl>()) {}
Image::~Image() {}

Image::Image(const Image& other) : pimpl_(std::make_unique<Impl>()) {
  if (other.pimpl_ && other.pimpl_->ui_image_) {
    pimpl_->Set(other.pimpl_->ui_image_);
    pimpl_->SetSourceData(other.pimpl_->source_data_);
    pimpl_->source_ = other.pimpl_->source_;
    pimpl_->source_is_file_ = other.pimpl_->source_is_file_;
    pimpl_->size_ = other.pimpl_->size_;
    pimpl_->format_ = other.pimpl_->format_;
  }
}

Image::Image(Image&& other) noexcept : pimpl_(std::move(other.pimpl_)) {}

std::shared_ptr<Image> Image::FromFile(const std::string& file_path) {
  auto image = std::shared_ptr<Image>(new Image());
  NSString* nsPath = [NSString stringWithUTF8String:file_path.c_str()];
  UIImage* uiImage = [UIImage imageWithContentsOfFile:nsPath];

  if (uiImage) {
    image->pimpl_->Set(uiImage);
    image->pimpl_->source_ = file_path;
    image->pimpl_->source_is_file_ = true;

    // Get actual image size
    CGSize size = CGSizeMake(CGImageGetWidth(uiImage.CGImage), CGImageGetHeight(uiImage.CGImage));
    image->pimpl_->size_ = {static_cast<double>(size.width), static_cast<double>(size.height)};

    // Determine format from file extension
    NSString* extension = [[nsPath pathExtension] lowercaseString];
    if ([extension isEqualToString:@"png"]) {
      image->pimpl_->format_ = "PNG";
    } else if ([extension isEqualToString:@"jpg"] || [extension isEqualToString:@"jpeg"]) {
      image->pimpl_->format_ = "JPEG";
    } else if ([extension isEqualToString:@"gif"]) {
      image->pimpl_->format_ = "GIF";
    } else {
      image->pimpl_->format_ = "Unknown";
    }
  } else {
    NATIVEAPI_LOG_WARN("Image", "UIImage imageWithContentsOfFile failed for: " << file_path);
    return nullptr;
  }

  return image;
}

std::shared_ptr<Image> Image::FromBase64(const std::string& base64_data) {
  auto image = std::shared_ptr<Image>(new Image());
  // Parse data URI if present
  std::string data = base64_data;
  size_t pos = data.find(",");
  if (pos != std::string::npos) {
    data = data.substr(pos + 1);
  }

  NSData* nsData =
      [[NSData alloc] initWithBase64EncodedString:[NSString stringWithUTF8String:data.c_str()]
                                          options:0];
  UIImage* uiImage = [UIImage imageWithData:nsData];

  if (uiImage) {
    image->pimpl_->Set(uiImage);
    image->pimpl_->SetSourceData(nsData);

    // Get actual image size
    CGSize size = CGSizeMake(CGImageGetWidth(uiImage.CGImage), CGImageGetHeight(uiImage.CGImage));
    image->pimpl_->size_ = {static_cast<double>(size.width), static_cast<double>(size.height)};

    // Default assumption for base64 images
    image->pimpl_->format_ = "PNG";
  } else {
#if !__has_feature(objc_arc)
    [nsData release];
#endif
    NATIVEAPI_LOG_WARN("Image", "UIImage imageWithData failed for base64 image");
    return nullptr;
  }
#if !__has_feature(objc_arc)
  [nsData release];
#endif

  return image;
}

std::shared_ptr<Image> Image::FromBytes(const std::vector<uint8_t>& data) {
  if (data.empty()) {
    return nullptr;
  }
  @autoreleasepool {
    NSData* nsData = [NSData dataWithBytes:data.data() length:data.size()];
    if (!nsData) {
      return nullptr;
    }
    CGImageSourceRef source = CGImageSourceCreateWithData((__bridge CFDataRef)nsData, nullptr);
    UIImage* uiImage = [UIImage imageWithData:nsData];
    if (!uiImage) {
      if (source) {
        CFRelease(source);
      }
      NATIVEAPI_LOG_WARN("Image", "UIImage imageWithData failed for raw bytes");
      return nullptr;
    }
    auto image = std::shared_ptr<Image>(new Image());
    image->pimpl_->Set(uiImage);
    image->pimpl_->SetSourceData(nsData);
    CGSize size = CGSizeMake(CGImageGetWidth(uiImage.CGImage), CGImageGetHeight(uiImage.CGImage));
    image->pimpl_->size_ = {static_cast<double>(size.width), static_cast<double>(size.height)};
    image->pimpl_->format_ = FormatFromCGImageSourceIOS(source, data.data(), data.size());
    if (source) {
      CFRelease(source);
    }
    return image;
  }
}

Size Image::GetSize() const {
  return pimpl_->size_;
}

std::string Image::GetFormat() const {
  return pimpl_->format_;
}

std::string Image::ToBase64() const {
  if (!pimpl_->ui_image_) {
    return "";
  }

  NSData* pngData = UIImagePNGRepresentation(pimpl_->ui_image_);
  NSString* base64String = [pngData base64EncodedStringWithOptions:0];
  const char* bytes = base64String.UTF8String;
  return bytes ? std::string("data:image/png;base64,") + bytes : "";
}

std::vector<uint8_t> Image::ToPngData() const {
  if (!pimpl_->ui_image_) {
    return {};
  }
  @autoreleasepool {
    NSData* pngData = UIImagePNGRepresentation(pimpl_->ui_image_);
    if (!pngData || pngData.length == 0) {
      return {};
    }
    const auto* bytes = static_cast<const uint8_t*>(pngData.bytes);
    return std::vector<uint8_t>(bytes, bytes + pngData.length);
  }
}

std::shared_ptr<Image> Image::MakeThumbnail(int max_pixel_size) const {
  if (max_pixel_size <= 0 || !pimpl_->ui_image_) {
    return nullptr;
  }
  @autoreleasepool {
    CGImageRef thumb = nullptr;
    if (CGImageSourceRef source = pimpl_->CreateImageSource()) {
      thumb = CreateOrientedCGImageFromSourceIOS(source, max_pixel_size);
      CFRelease(source);
    }
    if (!thumb && pimpl_->ui_image_.CGImage) {
      CGImageRef cg = pimpl_->ui_image_.CGImage;
      int dst_w = 0;
      int dst_h = 0;
      detail::ComputeScaledDimensions(static_cast<int>(CGImageGetWidth(cg)),
                                      static_cast<int>(CGImageGetHeight(cg)), max_pixel_size, dst_w,
                                      dst_h);
      thumb = CreateScaledCGImageIOS(cg, dst_w, dst_h);
    }
    if (!thumb) {
      return nullptr;
    }
    UIImage* uiThumb = [UIImage imageWithCGImage:thumb];
    const double w = static_cast<double>(CGImageGetWidth(thumb));
    const double h = static_cast<double>(CGImageGetHeight(thumb));
    CFRelease(thumb);
    if (!uiThumb) {
      return nullptr;
    }
    auto image = std::shared_ptr<Image>(new Image());
    image->pimpl_->Set(uiThumb);
    image->pimpl_->size_ = {w, h};
    image->pimpl_->format_ = pimpl_->format_;
    return image;
  }
}

ImageRGBABuffer Image::DecodeOrientedRGBA(int max_dimension) const {
  if (max_dimension < 0 || !pimpl_->ui_image_) {
    return {};
  }
  @autoreleasepool {
    if (CGImageSourceRef source = pimpl_->CreateImageSource()) {
      CGImageRef oriented = CreateOrientedCGImageFromSourceIOS(source, max_dimension);
      CFRelease(source);
      if (oriented) {
        ImageRGBABuffer buffer = ExtractRgbaFromCGImageIOS(oriented, max_dimension);
        CFRelease(oriented);
        return buffer;
      }
    }
    return ExtractRgbaFromCGImageIOS(pimpl_->ui_image_.CGImage, max_dimension);
  }
}

bool Image::SaveToFile(const std::string& file_path) const {
  if (!pimpl_->ui_image_) {
    return false;
  }

  NSData* pngData = UIImagePNGRepresentation(pimpl_->ui_image_);
  NSString* nsPath = [NSString stringWithUTF8String:file_path.c_str()];
  BOOL success = [pngData writeToFile:nsPath atomically:YES];
  if (!success) {
    NATIVEAPI_LOG_ERROR("Image", "Failed to write image to file: " << file_path);
  }
  return success == YES;
}

void* Image::GetNativeObjectInternal() const {
  return (__bridge void*)pimpl_->ui_image_;
}

}  // namespace nativeapi
