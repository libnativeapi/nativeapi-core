#import <Cocoa/Cocoa.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include "../../foundation/geometry.h"
#include "../../foundation/log.h"
#include "../../image.h"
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
  std::string source_;
  Size size_;
  std::string format_;

  Impl() : ns_image_(nil), size_({0, 0}), format_("Unknown") {}

  ~Impl() {
#if !__has_feature(objc_arc)
    [ns_image_ release];
#endif
  }

  Impl(const Impl& other)
      : ns_image_(nil), source_(other.source_), size_(other.size_), format_(other.format_) {
    if (other.ns_image_) {
      ns_image_ = [other.ns_image_ copy];
    }
  }

  Impl& operator=(const Impl& other) {
    if (this != &other) {
#if !__has_feature(objc_arc)
      [ns_image_ release];
#endif
      ns_image_ = nil;
      source_ = other.source_;
      size_ = other.size_;
      format_ = other.format_;
      if (other.ns_image_) {
        ns_image_ = [other.ns_image_ copy];
      }
    }
    return *this;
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
#if !__has_feature(objc_arc)
    [imageData release];
#endif
    if (nsImage) {
      image->pimpl_->ns_image_ = nsImage;
      image->pimpl_->source_ = base64_data;

      // Get actual image size
      NSSize nsSize = [nsImage size];
      image->pimpl_->size_ = {static_cast<double>(nsSize.width),
                              static_cast<double>(nsSize.height)};

      // Default assumption for base64 images
      image->pimpl_->format_ = "PNG";
    } else {
      NATIVEAPI_LOG_WARN("Image", "NSImage initWithData failed for base64 image");
      return nullptr;
    }
  } else {
    NATIVEAPI_LOG_WARN("Image", "Failed to decode base64 image data");
    return nullptr;
  }

  return image;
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
