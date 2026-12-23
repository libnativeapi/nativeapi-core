#pragma once

#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>
#include <memory>
#include <string>

#include "../../image.h"

namespace nativeapi {

// Internal macOS factories to wrap an existing NSImage / CGImage directly
// without TIFF/PNG/Base64 round-trips.
std::shared_ptr<Image> CreateImageFromNSImage(NSImage* ns_image,
                                              const std::string& format = "PNG");
std::shared_ptr<Image> CreateImageFromCGImage(CGImageRef cg_image,
                                              const std::string& format = "PNG");

// Internal macOS helper to encode an Image directly to PNG NSData (autoreleased)
// via ImageIO (CGImageDestinationCreateWithData), avoiding TIFF/Base64 round-trips.
NSData* EncodeImageToPngData(const Image& image);

}  // namespace nativeapi
