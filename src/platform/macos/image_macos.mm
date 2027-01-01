#import <Cocoa/Cocoa.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include "../../foundation/geometry.h"
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../image_utils.h"
#include "image_macos.h"

asm(".linker_option \"-framework\", \"ImageIO\"");

namespace nativeapi {

namespace {

// Encodes an NSImage directly via ImageIO without routing through TIFFRepresentation.
NSData* EncodeNSImageWithUTI(NSImage* ns_image,
                             CFStringRef uti,
                             double compression_quality = -1.0) {
  if (!ns_image || !uti) {
    return nil;
  }
  NSRect proposed = NSMakeRect(0, 0, ns_image.size.width, ns_image.size.height);
  CGImageRef cg_image = [ns_image CGImageForProposedRect:&proposed context:nil hints:nil];
  if (!cg_image) {
    cg_image = [ns_image CGImageForProposedRect:nil context:nil hints:nil];
  }
  if (!cg_image) {
    return nil;
  }
  NSMutableData* out_data = [NSMutableData data];
  CGImageDestinationRef dest =
      CGImageDestinationCreateWithData((__bridge CFMutableDataRef)out_data, uti, 1, nullptr);
  if (!dest) {
    return nil;
  }
  NSDictionary* properties = nil;
  if (compression_quality >= 0.0) {
    properties = @{
      (__bridge NSString*)kCGImageDestinationLossyCompressionQuality : @(compression_quality),
    };
  }
  CGImageDestinationAddImage(dest, cg_image, (__bridge CFDictionaryRef)properties);
  const bool ok = CGImageDestinationFinalize(dest);
  CFRelease(dest);
  return ok ? out_data : nil;
}

std::string FormatFromCGImageSource(CGImageSourceRef source,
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
      if ([str isEqualToString:@"com.adobe.pdf"]) return "PDF";
    }
  }
  return detail::DetectImageFormatFromBytes(fallback_bytes, fallback_size);
}

CGImageRef CreateOrientedCGImageFromSource(CGImageSourceRef source, int max_dimension) {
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

CGImageRef CreateScaledCGImage(CGImageRef src, int target_w, int target_h) {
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

ImageRGBABuffer ExtractRgbaFromCGImage(CGImageRef cg_image, int max_dimension) {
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

  // Unpremultiply alpha to straight RGBA8888.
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

struct PendingMacImageCreate {
  NSImage* ns_image = nil;
  CGImageRef cg_image = nullptr;
  const std::string* format = nullptr;
};

thread_local PendingMacImageCreate* t_pending_mac_image = nullptr;

}  // namespace

// macOS-specific implementation of Image class
class Image::Impl {
 public:
  NSImage* ns_image_;
  NSData* source_data_;
  std::string source_;
  bool source_is_file_;
  Size size_;
  std::string format_;

  Impl()
      : ns_image_(nil),
        source_data_(nil),
        source_is_file_(false),
        size_({0, 0}),
        format_("Unknown") {}

  ~Impl() {
#if !__has_feature(objc_arc)
    [ns_image_ release];
    [source_data_ release];
#endif
  }

  Impl(const Impl& other)
      : ns_image_(nil),
        source_data_(nil),
        source_(other.source_),
        source_is_file_(other.source_is_file_),
        size_(other.size_),
        format_(other.format_) {
    if (other.ns_image_) {
      ns_image_ = [other.ns_image_ copy];
    }
    if (other.source_data_) {
      source_data_ = [other.source_data_ copy];
    }
  }

  Impl& operator=(const Impl& other) {
    if (this != &other) {
#if !__has_feature(objc_arc)
      [ns_image_ release];
      [source_data_ release];
#endif
      ns_image_ = nil;
      source_data_ = nil;
      source_ = other.source_;
      source_is_file_ = other.source_is_file_;
      size_ = other.size_;
      format_ = other.format_;
      if (other.ns_image_) {
        ns_image_ = [other.ns_image_ copy];
      }
      if (other.source_data_) {
        source_data_ = [other.source_data_ copy];
      }
    }
    return *this;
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
};

Image::Image() : pimpl_(std::make_unique<Impl>()) {}

Image::~Image() = default;

Image::Image(const Image& other) : pimpl_(std::make_unique<Impl>(*other.pimpl_)) {}

Image::Image(Image&& other) noexcept : pimpl_(std::move(other.pimpl_)) {}

std::shared_ptr<Image> Image::FromFile(const std::string& file_path) {
  auto image = std::shared_ptr<Image>(new Image());

  NSString* nsFilePath = [NSString stringWithUTF8String:file_path.c_str()];
  NSImage* nsImage = [[NSImage alloc] initWithContentsOfFile:nsFilePath];

  if (nsImage) {
    image->pimpl_->ns_image_ = nsImage;
    image->pimpl_->source_ = file_path;
    image->pimpl_->source_is_file_ = true;

    // Get actual image size
    NSSize nsSize = [nsImage size];
    image->pimpl_->size_ = {static_cast<double>(nsSize.width), static_cast<double>(nsSize.height)};

    // Determine format from file extension
    NSString* extension = [[nsFilePath pathExtension] lowercaseString];
    if ([extension isEqualToString:@"png"]) {
      image->pimpl_->format_ = "PNG";
    } else if ([extension isEqualToString:@"jpg"] || [extension isEqualToString:@"jpeg"]) {
      image->pimpl_->format_ = "JPEG";
    } else if ([extension isEqualToString:@"gif"]) {
      image->pimpl_->format_ = "GIF";
    } else if ([extension isEqualToString:@"tiff"] || [extension isEqualToString:@"tif"]) {
      image->pimpl_->format_ = "TIFF";
    } else if ([extension isEqualToString:@"bmp"]) {
      image->pimpl_->format_ = "BMP";
    } else if ([extension isEqualToString:@"ico"]) {
      image->pimpl_->format_ = "ICO";
    } else if ([extension isEqualToString:@"pdf"]) {
      image->pimpl_->format_ = "PDF";
    } else {
      image->pimpl_->format_ = "Unknown";
    }
  } else {
    NATIVEAPI_LOG_WARN("Image", "NSImage initWithContentsOfFile failed for: " << file_path);
    return nullptr;
  }

  return image;
}

std::shared_ptr<Image> Image::FromBase64(const std::string& base64_data) {
  if (t_pending_mac_image) {
    auto* pending = t_pending_mac_image;
    t_pending_mac_image = nullptr;
    const std::string format = pending->format ? *pending->format : "PNG";
    if (pending->cg_image) {
      const size_t width = CGImageGetWidth(pending->cg_image);
      const size_t height = CGImageGetHeight(pending->cg_image);
      if (width == 0 || height == 0) {
        return nullptr;
      }
      NSImage* ns_image =
          [[NSImage alloc] initWithCGImage:pending->cg_image size:NSMakeSize(width, height)];
      if (!ns_image) {
        return nullptr;
      }
      auto image = std::shared_ptr<Image>(new Image());
      image->pimpl_->ns_image_ = ns_image;
      image->pimpl_->size_ = {static_cast<double>(width), static_cast<double>(height)};
      image->pimpl_->format_ = format;
      return image;
    }
    if (pending->ns_image && [pending->ns_image isValid]) {
      NSSize ns_size = [pending->ns_image size];
      if (ns_size.width <= 0 || ns_size.height <= 0) {
        CGImageRef cg = [pending->ns_image CGImageForProposedRect:nil context:nil hints:nil];
        if (!cg) {
          return nullptr;
        }
        ns_size = NSMakeSize(CGImageGetWidth(cg), CGImageGetHeight(cg));
        if (ns_size.width <= 0 || ns_size.height <= 0) {
          return nullptr;
        }
      }
      auto image = std::shared_ptr<Image>(new Image());
#if !__has_feature(objc_arc)
      [pending->ns_image retain];
#endif
      image->pimpl_->ns_image_ = pending->ns_image;
      image->pimpl_->size_ = {static_cast<double>(ns_size.width),
                              static_cast<double>(ns_size.height)};
      image->pimpl_->format_ = format;
      return image;
    }
    return nullptr;
  }

  auto image = std::shared_ptr<Image>(new Image());

  // Remove data URI prefix if present
  std::string cleanBase64 = base64_data;
  size_t commaPos = base64_data.find(',');
  if (commaPos != std::string::npos) {
    cleanBase64 = base64_data.substr(commaPos + 1);
  }

  // Decode base64
  NSString* base64String = [NSString stringWithUTF8String:cleanBase64.c_str()];
  NSData* imageData = [[NSData alloc] initWithBase64EncodedString:base64String options:0];

  if (imageData) {
    NSImage* nsImage = [[NSImage alloc] initWithData:imageData];
    if (nsImage) {
      image->pimpl_->ns_image_ = nsImage;
      image->pimpl_->source_data_ = imageData;
      image->pimpl_->source_ = base64_data;

      // Get actual image size
      NSSize nsSize = [nsImage size];
      image->pimpl_->size_ = {static_cast<double>(nsSize.width),
                              static_cast<double>(nsSize.height)};

      // Default assumption for base64 images
      image->pimpl_->format_ = "PNG";
    } else {
#if !__has_feature(objc_arc)
      [imageData release];
#endif
      NATIVEAPI_LOG_WARN("Image", "NSImage initWithData failed for base64 image");
      return nullptr;
    }
  } else {
    NATIVEAPI_LOG_WARN("Image", "Failed to decode base64 image data");
    return nullptr;
  }

  return image;
}

std::shared_ptr<Image> Image::FromBytes(const std::vector<uint8_t>& data) {
  if (data.empty()) {
    return nullptr;
  }
  @autoreleasepool {
    NSData* nsData = [[NSData alloc] initWithBytes:data.data() length:data.size()];
    if (!nsData) {
      return nullptr;
    }
    CGImageSourceRef source = CGImageSourceCreateWithData((__bridge CFDataRef)nsData, nullptr);
    NSImage* nsImage = [[NSImage alloc] initWithData:nsData];
    if (!nsImage) {
      if (source) {
        CFRelease(source);
      }
#if !__has_feature(objc_arc)
      [nsData release];
#endif
      NATIVEAPI_LOG_WARN("Image", "NSImage initWithData failed for raw bytes");
      return nullptr;
    }

    auto image = std::shared_ptr<Image>(new Image());
    image->pimpl_->ns_image_ = nsImage;
    image->pimpl_->source_data_ = nsData;

    NSSize nsSize = [nsImage size];
    if (nsSize.width <= 0 || nsSize.height <= 0) {
      CGImageRef cg = [nsImage CGImageForProposedRect:nil context:nil hints:nil];
      if (cg) {
        nsSize = NSMakeSize(CGImageGetWidth(cg), CGImageGetHeight(cg));
      }
    }
    image->pimpl_->size_ = {static_cast<double>(nsSize.width), static_cast<double>(nsSize.height)};
    image->pimpl_->format_ = FormatFromCGImageSource(source, data.data(), data.size());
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
  if (!pimpl_->ns_image_) {
    return "";
  }

  @autoreleasepool {
    NSData* pngData = EncodeNSImageWithUTI(pimpl_->ns_image_, CFSTR("public.png"));
    if (!pngData) {
      return "";
    }

    NSString* base64String = [pngData base64EncodedStringWithOptions:0];
    if (!base64String) {
      return "";
    }
    return "data:image/png;base64," + std::string([base64String UTF8String]);
  }
}

std::vector<uint8_t> Image::ToPngData() const {
  if (!pimpl_->ns_image_) {
    return {};
  }
  @autoreleasepool {
    NSData* pngData = EncodeNSImageWithUTI(pimpl_->ns_image_, CFSTR("public.png"));
    if (!pngData || pngData.length == 0) {
      return {};
    }
    const auto* bytes = static_cast<const uint8_t*>(pngData.bytes);
    return std::vector<uint8_t>(bytes, bytes + pngData.length);
  }
}

std::shared_ptr<Image> Image::MakeThumbnail(int max_pixel_size) const {
  if (max_pixel_size <= 0 || !pimpl_->ns_image_) {
    return nullptr;
  }
  @autoreleasepool {
    CGImageRef thumb = nullptr;
    if (CGImageSourceRef source = pimpl_->CreateImageSource()) {
      thumb = CreateOrientedCGImageFromSource(source, max_pixel_size);
      CFRelease(source);
    }
    if (!thumb) {
      NSRect proposed = NSMakeRect(0, 0, pimpl_->ns_image_.size.width, pimpl_->ns_image_.size.height);
      CGImageRef cg = [pimpl_->ns_image_ CGImageForProposedRect:&proposed context:nil hints:nil];
      if (!cg) {
        cg = [pimpl_->ns_image_ CGImageForProposedRect:nil context:nil hints:nil];
      }
      if (!cg) {
        return nullptr;
      }
      int dst_w = 0;
      int dst_h = 0;
      detail::ComputeScaledDimensions(static_cast<int>(CGImageGetWidth(cg)),
                                      static_cast<int>(CGImageGetHeight(cg)), max_pixel_size, dst_w,
                                      dst_h);
      thumb = CreateScaledCGImage(cg, dst_w, dst_h);
    }
    if (!thumb) {
      return nullptr;
    }
    auto result = CreateImageFromCGImage(thumb, pimpl_->format_);
    CFRelease(thumb);
    return result;
  }
}

ImageRGBABuffer Image::DecodeOrientedRGBA(int max_dimension) const {
  if (max_dimension < 0 || !pimpl_->ns_image_) {
    return {};
  }
  @autoreleasepool {
    if (CGImageSourceRef source = pimpl_->CreateImageSource()) {
      CGImageRef oriented = CreateOrientedCGImageFromSource(source, max_dimension);
      CFRelease(source);
      if (oriented) {
        ImageRGBABuffer buffer = ExtractRgbaFromCGImage(oriented, max_dimension);
        CFRelease(oriented);
        return buffer;
      }
    }
    NSRect proposed = NSMakeRect(0, 0, pimpl_->ns_image_.size.width, pimpl_->ns_image_.size.height);
    CGImageRef cg = [pimpl_->ns_image_ CGImageForProposedRect:&proposed context:nil hints:nil];
    if (!cg) {
      cg = [pimpl_->ns_image_ CGImageForProposedRect:nil context:nil hints:nil];
    }
    return ExtractRgbaFromCGImage(cg, max_dimension);
  }
}

bool Image::SaveToFile(const std::string& file_path) const {
  if (!pimpl_->ns_image_) {
    return false;
  }

  @autoreleasepool {
    NSString* nsFilePath = [NSString stringWithUTF8String:file_path.c_str()];
    NSString* extension = [[nsFilePath pathExtension] lowercaseString];

    CFStringRef uti = CFSTR("public.png");
    double compression_quality = -1.0;

    if ([extension isEqualToString:@"png"]) {
      uti = CFSTR("public.png");
    } else if ([extension isEqualToString:@"jpg"] || [extension isEqualToString:@"jpeg"]) {
      uti = CFSTR("public.jpeg");
      compression_quality = 0.9;
    } else if ([extension isEqualToString:@"gif"]) {
      uti = CFSTR("com.compuserve.gif");
    } else if ([extension isEqualToString:@"tiff"] || [extension isEqualToString:@"tif"]) {
      uti = CFSTR("public.tiff");
    } else if ([extension isEqualToString:@"bmp"]) {
      uti = CFSTR("com.microsoft.bmp");
    }

    NSData* imageData = EncodeNSImageWithUTI(pimpl_->ns_image_, uti, compression_quality);
    if (!imageData) {
      NATIVEAPI_LOG_ERROR("Image", "Failed to encode image representation for: " << file_path);
      return false;
    }

    BOOL success = [imageData writeToFile:nsFilePath atomically:YES];
    if (!success) {
      NATIVEAPI_LOG_ERROR("Image", "Failed to write image to file: " << file_path);
    }
    return success == YES;
  }
}

void* Image::GetNativeObjectInternal() const {
  return (__bridge void*)pimpl_->ns_image_;
}

std::shared_ptr<Image> CreateImageFromNSImage(NSImage* ns_image, const std::string& format) {
  if (!ns_image) {
    return nullptr;
  }
  PendingMacImageCreate pending{ns_image, nullptr, &format};
  t_pending_mac_image = &pending;
  auto result = Image::FromBase64(std::string());
  t_pending_mac_image = nullptr;
  return result;
}

std::shared_ptr<Image> CreateImageFromCGImage(CGImageRef cg_image, const std::string& format) {
  if (!cg_image) {
    return nullptr;
  }
  PendingMacImageCreate pending{nil, cg_image, &format};
  t_pending_mac_image = &pending;
  auto result = Image::FromBase64(std::string());
  t_pending_mac_image = nullptr;
  return result;
}

NSData* EncodeImageToPngData(const Image& image) {
  NSImage* ns_image = (__bridge NSImage*)image.GetNativeObject();
  if (!ns_image) {
    return nil;
  }
  return EncodeNSImageWithUTI(ns_image, CFSTR("public.png"));
}

}  // namespace nativeapi
