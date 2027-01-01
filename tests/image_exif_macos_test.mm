#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "../src/image.h"

namespace {

// Encodes a 40x20 JPEG whose left half (raw x < 20) is bright red and right
// half (raw x >= 20) is bright blue, tagged with EXIF Orientation=6 (90° CW).
// Once EXIF orientation 6 is applied, the upright image is 20x40 with the top
// half (y < 20) bright red and the bottom half (y >= 20) bright blue.
std::vector<uint8_t> CreateOrientation6Jpeg() {
  const size_t kW = 40;
  const size_t kH = 20;
  std::vector<uint8_t> rgba(kW * kH * 4, 255);
  for (size_t y = 0; y < kH; ++y) {
    for (size_t x = 0; x < kW; ++x) {
      size_t idx = (y * kW + x) * 4;
      if (x < kW / 2) {
        rgba[idx + 0] = 250;
        rgba[idx + 1] = 10;
        rgba[idx + 2] = 10;
      } else {
        rgba[idx + 0] = 10;
        rgba[idx + 1] = 20;
        rgba[idx + 2] = 250;
      }
      rgba[idx + 3] = 255;
    }
  }

  CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CGContextRef ctx = CGBitmapContextCreate(
      rgba.data(), kW, kH, 8, kW * 4, cs,
      kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
  CGColorSpaceRelease(cs);
  assert(ctx != nullptr);
  CGImageRef cg = CGBitmapContextCreateImage(ctx);
  CGContextRelease(ctx);
  assert(cg != nullptr);

  NSMutableData* out = [NSMutableData data];
  CGImageDestinationRef dest =
      CGImageDestinationCreateWithData((__bridge CFMutableDataRef)out, CFSTR("public.jpeg"), 1,
                                       nullptr);
  assert(dest != nullptr);
  NSDictionary* props = @{
    (__bridge NSString*)kCGImagePropertyOrientation : @(6),
    (__bridge NSString*)kCGImageDestinationLossyCompressionQuality : @(0.98),
  };
  CGImageDestinationAddImage(dest, cg, (__bridge CFDictionaryRef)props);
  bool finalized = CGImageDestinationFinalize(dest);
  CFRelease(dest);
  CGImageRelease(cg);
  assert(finalized);

  const uint8_t* ptr = static_cast<const uint8_t*>(out.bytes);
  return std::vector<uint8_t>(ptr, ptr + out.length);
}

void VerifyUprightDecoded(const nativeapi::ImageRGBABuffer& buf, int expected_w, int expected_h) {
  assert(buf.width == expected_w);
  assert(buf.height == expected_h);
  assert(buf.pixels.size() == static_cast<size_t>(expected_w) * expected_h * 4);

  // Top half (e.g. y = expected_h / 4) should be red.
  size_t top_idx =
      (static_cast<size_t>(expected_h / 4) * expected_w + static_cast<size_t>(expected_w / 2)) * 4;
  assert(buf.pixels[top_idx + 0] > 200);
  assert(buf.pixels[top_idx + 2] < 60);
  assert(buf.pixels[top_idx + 3] == 255);

  // Bottom half (e.g. y = 3 * expected_h / 4) should be blue.
  size_t bot_idx =
      (static_cast<size_t>(3 * expected_h / 4) * expected_w + static_cast<size_t>(expected_w / 2)) *
      4;
  assert(buf.pixels[bot_idx + 0] < 60);
  assert(buf.pixels[bot_idx + 2] > 200);
  assert(buf.pixels[bot_idx + 3] == 255);
}

}  // namespace

int main() {
  @autoreleasepool {
    auto jpeg = CreateOrientation6Jpeg();

    // 1. FromBytes path
    auto img_bytes = nativeapi::Image::FromBytes(jpeg);
    assert(img_bytes != nullptr);
    assert(img_bytes->GetFormat() == "JPEG");

    auto full = img_bytes->DecodeOrientedRGBA(0);
    VerifyUprightDecoded(full, 20, 40);

    auto scaled = img_bytes->DecodeOrientedRGBA(16);
    VerifyUprightDecoded(scaled, 8, 16);

    auto thumb = img_bytes->MakeThumbnail(16);
    assert(thumb != nullptr);
    auto thumb_size = thumb->GetSize();
    assert(std::abs(thumb_size.width - 8.0) < 0.5);
    assert(std::abs(thumb_size.height - 16.0) < 0.5);

    // 2. FromFile path
    std::string tmp_path = "/tmp/nativeapi_image_exif_test.jpg";
    {
      std::ofstream ofs(tmp_path, std::ios::binary);
      ofs.write(reinterpret_cast<const char*>(jpeg.data()),
                static_cast<std::streamsize>(jpeg.size()));
    }
    auto img_file = nativeapi::Image::FromFile(tmp_path);
    assert(img_file != nullptr);
    auto file_decoded = img_file->DecodeOrientedRGBA(0);
    VerifyUprightDecoded(file_decoded, 20, 40);
    std::remove(tmp_path.c_str());
  }

  std::cout << "image_exif_macos_test passed" << std::endl;
  return 0;
}
