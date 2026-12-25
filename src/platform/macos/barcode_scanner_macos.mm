#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreImage/CoreImage.h>
#import <Foundation/Foundation.h>
#import <Vision/Vision.h>

#include <dispatch/dispatch.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../barcode_scanner.h"
#include "../../barcode_scanner_internal.h"
#include "../../foundation/log.h"
#include "image_macos.h"

asm(".linker_option \"-framework\", \"CoreImage\"");
asm(".linker_option \"-framework\", \"Vision\"");

namespace nativeapi {
namespace {

using detail::BarcodeAccess;
using detail::BarcodeData;
using detail::EncodeBase64;
using detail::FormatMatchesMask;
using detail::GrayscaleImage;
using detail::OnceBarcodeCallback;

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
  if (!str) return {};
  const char* utf8 = [str UTF8String];
  return utf8 ? std::string(utf8) : std::string();
}

CGImageRef CopyCGImageFromNativeImage(const std::shared_ptr<Image>& image) {
  if (!image) return nullptr;
  NSImage* ns_image = (__bridge NSImage*)image->GetNativeObject();
  if (!ns_image) return nullptr;
  NSRect proposed = NSMakeRect(0, 0, ns_image.size.width, ns_image.size.height);
  CGImageRef cg = [ns_image CGImageForProposedRect:&proposed context:nil hints:nil];
  if (!cg) {
    cg = [ns_image CGImageForProposedRect:nil context:nil hints:nil];
  }
  if (!cg) return nullptr;
  CGImageRetain(cg);
  return cg;
}

bool ExtractGrayscaleFromCGImage(CGImageRef cg_image, GrayscaleImage& out_img) {
  if (!cg_image) return false;
  const size_t w = CGImageGetWidth(cg_image);
  const size_t h = CGImageGetHeight(cg_image);
  if (w == 0 || h == 0 || w > 8192 || h > 8192) return false;

  out_img.width = static_cast<int>(w);
  out_img.height = static_cast<int>(h);
  out_img.pixels.assign(w * h, 255u);

  CGColorSpaceRef cs = CGColorSpaceCreateDeviceGray();
  if (!cs) return false;
  CGContextRef ctx = CGBitmapContextCreate(out_img.pixels.data(), w, h, 8, w, cs, kCGImageAlphaNone);
  CGColorSpaceRelease(cs);
  if (!ctx) return false;

  CGContextSetFillColorWithColor(ctx, CGColorGetConstantColor(kCGColorWhite));
  CGContextFillRect(ctx, CGRectMake(0, 0, static_cast<CGFloat>(w), static_cast<CGFloat>(h)));
  CGContextDrawImage(ctx, CGRectMake(0, 0, static_cast<CGFloat>(w), static_cast<CGFloat>(h)),
                     cg_image);
  CGContextRelease(ctx);
  return true;
}

std::shared_ptr<Image> CreateImageFromGrayscale(const GrayscaleImage& gray) {
  if (!gray.IsValid()) return nullptr;
  const size_t w = static_cast<size_t>(gray.width);
  const size_t h = static_cast<size_t>(gray.height);
  std::vector<uint8_t> rgba(w * h * 4u);
  for (size_t i = 0; i < w * h; ++i) {
    const uint8_t v = gray.pixels[i];
    rgba[i * 4 + 0] = v;
    rgba[i * 4 + 1] = v;
    rgba[i * 4 + 2] = v;
    rgba[i * 4 + 3] = 255u;
  }
  CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
  if (!cs) return nullptr;
  CGContextRef ctx = CGBitmapContextCreate(
      rgba.data(), w, h, 8, w * 4u, cs, kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
  CGColorSpaceRelease(cs);
  if (!ctx) return nullptr;
  CGImageRef cg = CGBitmapContextCreateImage(ctx);
  CGContextRelease(ctx);
  if (!cg) return nullptr;
  auto result = CreateImageFromCGImage(cg, "PNG");
  CGImageRelease(cg);
  return result;
}

NSArray<VNBarcodeSymbology>* MapMaskToVisionSymbologies(uint32_t format_mask) {
  if (format_mask == 0) {
    return nil;  // Detect all symbologies supported by Vision.
  }
  NSMutableArray<VNBarcodeSymbology>* list = [NSMutableArray array];
  if (FormatMatchesMask(BarcodeFormat::QrCode, format_mask)) {
    [list addObject:VNBarcodeSymbologyQR];
  }
  if (FormatMatchesMask(BarcodeFormat::Aztec, format_mask)) {
    [list addObject:VNBarcodeSymbologyAztec];
  }
  if (FormatMatchesMask(BarcodeFormat::DataMatrix, format_mask)) {
    [list addObject:VNBarcodeSymbologyDataMatrix];
  }
  if (FormatMatchesMask(BarcodeFormat::Pdf417, format_mask)) {
    [list addObject:VNBarcodeSymbologyPDF417];
  }
  if (FormatMatchesMask(BarcodeFormat::Code128, format_mask)) {
    [list addObject:VNBarcodeSymbologyCode128];
  }
  if (FormatMatchesMask(BarcodeFormat::Code39, format_mask)) {
    [list addObject:VNBarcodeSymbologyCode39];
    [list addObject:VNBarcodeSymbologyCode39Checksum];
    [list addObject:VNBarcodeSymbologyCode39FullASCII];
    [list addObject:VNBarcodeSymbologyCode39FullASCIIChecksum];
  }
  if (FormatMatchesMask(BarcodeFormat::Code93, format_mask)) {
    [list addObject:VNBarcodeSymbologyCode93];
    [list addObject:VNBarcodeSymbologyCode93i];
  }
  if (FormatMatchesMask(BarcodeFormat::Codabar, format_mask)) {
    if (@available(macOS 12.0, *)) {
      [list addObject:VNBarcodeSymbologyCodabar];
    }
  }
  if (FormatMatchesMask(BarcodeFormat::Ean13, format_mask) ||
      FormatMatchesMask(BarcodeFormat::UpcA, format_mask)) {
    [list addObject:VNBarcodeSymbologyEAN13];
  }
  if (FormatMatchesMask(BarcodeFormat::Ean8, format_mask)) {
    [list addObject:VNBarcodeSymbologyEAN8];
  }
  if (FormatMatchesMask(BarcodeFormat::Itf, format_mask)) {
    [list addObject:VNBarcodeSymbologyITF14];
    [list addObject:VNBarcodeSymbologyI2of5];
    [list addObject:VNBarcodeSymbologyI2of5Checksum];
  }
  if (FormatMatchesMask(BarcodeFormat::UpcE, format_mask)) {
    [list addObject:VNBarcodeSymbologyUPCE];
  }
  return list;
}

BarcodeFormat MapVisionSymbology(VNBarcodeSymbology sym,
                                 uint32_t format_mask,
                                 std::string& io_text) {
  if (!sym) return BarcodeFormat::Unknown;
  if ([sym isEqualToString:VNBarcodeSymbologyQR]) return BarcodeFormat::QrCode;
  if ([sym isEqualToString:VNBarcodeSymbologyAztec]) return BarcodeFormat::Aztec;
  if ([sym isEqualToString:VNBarcodeSymbologyDataMatrix]) return BarcodeFormat::DataMatrix;
  if ([sym isEqualToString:VNBarcodeSymbologyPDF417]) return BarcodeFormat::Pdf417;
  if ([sym isEqualToString:VNBarcodeSymbologyCode128]) return BarcodeFormat::Code128;
  if ([sym isEqualToString:VNBarcodeSymbologyCode39] ||
      [sym isEqualToString:VNBarcodeSymbologyCode39Checksum] ||
      [sym isEqualToString:VNBarcodeSymbologyCode39FullASCII] ||
      [sym isEqualToString:VNBarcodeSymbologyCode39FullASCIIChecksum]) {
    return BarcodeFormat::Code39;
  }
  if ([sym isEqualToString:VNBarcodeSymbologyCode93] ||
      [sym isEqualToString:VNBarcodeSymbologyCode93i]) {
    return BarcodeFormat::Code93;
  }
  if (@available(macOS 12.0, *)) {
    if ([sym isEqualToString:VNBarcodeSymbologyCodabar]) return BarcodeFormat::Codabar;
  }
  if ([sym isEqualToString:VNBarcodeSymbologyEAN13]) {
    if (FormatMatchesMask(BarcodeFormat::UpcA, format_mask) &&
        !FormatMatchesMask(BarcodeFormat::Ean13, format_mask) && io_text.size() == 13 &&
        io_text[0] == '0') {
      io_text = io_text.substr(1);
      return BarcodeFormat::UpcA;
    }
    return BarcodeFormat::Ean13;
  }
  if ([sym isEqualToString:VNBarcodeSymbologyEAN8]) return BarcodeFormat::Ean8;
  if ([sym isEqualToString:VNBarcodeSymbologyITF14] ||
      [sym isEqualToString:VNBarcodeSymbologyI2of5] ||
      [sym isEqualToString:VNBarcodeSymbologyI2of5Checksum]) {
    return BarcodeFormat::Itf;
  }
  if ([sym isEqualToString:VNBarcodeSymbologyUPCE]) return BarcodeFormat::UpcE;
  return BarcodeFormat::Unknown;
}

std::shared_ptr<Image> GenerateWithCoreImage(const std::string& content,
                                             BarcodeFormat format,
                                             int out_w,
                                             int out_h) {
  NSString* filter_name = nil;
  switch (format) {
    case BarcodeFormat::QrCode:
      filter_name = @"CIQRCodeGenerator";
      break;
    case BarcodeFormat::Code128:
      filter_name = @"CICode128BarcodeGenerator";
      break;
    case BarcodeFormat::Pdf417:
      filter_name = @"CIPDF417BarcodeGenerator";
      break;
    case BarcodeFormat::Aztec:
      filter_name = @"CIAztecCodeGenerator";
      break;
    default:
      return nullptr;
  }

  @autoreleasepool {
    CIFilter* filter = [CIFilter filterWithName:filter_name];
    if (!filter) return nullptr;
    [filter setDefaults];

    NSData* payload = [NSData dataWithBytes:content.data() length:content.size()];
    if (!payload) return nullptr;
    [filter setValue:payload forKey:@"inputMessage"];
    if (format == BarcodeFormat::QrCode) {
      [filter setValue:@"M" forKey:@"inputCorrectionLevel"];
    } else if (format == BarcodeFormat::Code128) {
      [filter setValue:@(10.0) forKey:@"inputQuietSpace"];
    }

    CIImage* ci_img = filter.outputImage;
    if (!ci_img || CGRectIsEmpty(ci_img.extent)) return nullptr;

    CIContext* ci_ctx = [CIContext contextWithOptions:nil];
    CGImageRef raw_cg = [ci_ctx createCGImage:ci_img fromRect:ci_img.extent];
    if (!raw_cg) return nullptr;

    const size_t raw_w = CGImageGetWidth(raw_cg);
    const size_t raw_h = CGImageGetHeight(raw_cg);
    if (raw_w == 0 || raw_h == 0) {
      CGImageRelease(raw_cg);
      return nullptr;
    }

    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    if (!cs) {
      CGImageRelease(raw_cg);
      return nullptr;
    }
    CGContextRef ctx = CGBitmapContextCreate(
        nullptr, static_cast<size_t>(out_w), static_cast<size_t>(out_h), 8,
        static_cast<size_t>(out_w) * 4u, cs,
        kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(cs);
    if (!ctx) {
      CGImageRelease(raw_cg);
      return nullptr;
    }

    // White background with crisp nearest-neighbor barcode rendering + quiet margin.
    CGContextSetRGBFillColor(ctx, 1.0, 1.0, 1.0, 1.0);
    CGContextFillRect(ctx, CGRectMake(0, 0, out_w, out_h));
    CGContextSetInterpolationQuality(ctx, kCGInterpolationNone);

    const bool is_square = (format == BarcodeFormat::QrCode || format == BarcodeFormat::Aztec);
    CGRect dest_rect;
    if (is_square) {
      const double margin = std::max(8.0, std::min(out_w, out_h) * 0.08);
      const double avail_w = std::max(1.0, out_w - 2.0 * margin);
      const double avail_h = std::max(1.0, out_h - 2.0 * margin);
      const double side = std::min(avail_w, avail_h);
      const double scale = std::floor(side / std::max<double>(raw_w, raw_h));
      const double draw_w = (scale >= 1.0) ? (raw_w * scale) : side;
      const double draw_h = (scale >= 1.0) ? (raw_h * scale) : side;
      dest_rect = CGRectMake(std::floor((out_w - draw_w) * 0.5),
                             std::floor((out_h - draw_h) * 0.5), draw_w, draw_h);
    } else {
      const double pad_x = std::max(4.0, out_w * 0.04);
      const double pad_y = std::max(4.0, out_h * 0.10);
      const double avail_w = std::max(1.0, out_w - 2.0 * pad_x);
      const double avail_h = std::max(1.0, out_h - 2.0 * pad_y);
      const double scale_x = std::floor(avail_w / static_cast<double>(raw_w));
      const double draw_w = (scale_x >= 1.0) ? (raw_w * scale_x) : avail_w;
      dest_rect = CGRectMake(std::floor((out_w - draw_w) * 0.5), std::floor(pad_y), draw_w,
                             avail_h);
    }

    CGContextDrawImage(ctx, dest_rect, raw_cg);
    CGImageRelease(raw_cg);

    CGImageRef final_cg = CGBitmapContextCreateImage(ctx);
    CGContextRelease(ctx);
    if (!final_cg) return nullptr;

    auto result = CreateImageFromCGImage(final_cg, "PNG");
    CGImageRelease(final_cg);
    return result;
  }
}

}  // namespace

class BarcodeScanner::Impl {};

BarcodeScanner::BarcodeScanner() : pimpl_(std::make_unique<Impl>()) {}
BarcodeScanner::~BarcodeScanner() = default;

BarcodeScanner& BarcodeScanner::GetInstance() {
  static BarcodeScanner instance;
  return instance;
}

bool BarcodeScanner::IsSystemScannerSupported() {
  return false;
}

bool BarcodeScanner::IsImageDetectionSupported() {
  return true;
}

void BarcodeScanner::ScanWithSystemUi(
    const BarcodeScanOptions& /*options*/,
    std::function<void(std::shared_ptr<BarcodeScanSession>)> callback) {
  OnceBarcodeCallback<std::shared_ptr<BarcodeScanSession>> once(std::move(callback));
  once.Complete(BarcodeAccess::CreateSession(
      BarcodeScanStatus::Unsupported,
      "System camera barcode scanner UI is not supported on macOS"));
}

void BarcodeScanner::DetectInImage(
    std::shared_ptr<Image> image,
    uint32_t format_mask,
    std::function<void(std::shared_ptr<BarcodeScanSession>)> callback) {
  OnceBarcodeCallback<std::shared_ptr<BarcodeScanSession>> once(std::move(callback));
  if (!image) {
    once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed, "Input image is null"));
    return;
  }

  CGImageRef cg_image = CopyCGImageFromNativeImage(image);
  if (!cg_image) {
    once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                               "Failed to extract CGImage from input Image"));
    return;
  }

  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    @autoreleasepool {
      const double img_w = static_cast<double>(CGImageGetWidth(cg_image));
      const double img_h = static_cast<double>(CGImageGetHeight(cg_image));
      std::vector<std::shared_ptr<Barcode>> barcodes;

      VNDetectBarcodesRequest* request = [[VNDetectBarcodesRequest alloc] init];
      NSArray<VNBarcodeSymbology>* symbologies = MapMaskToVisionSymbologies(format_mask);
      if (symbologies && symbologies.count > 0) {
        request.symbologies = symbologies;
      }

      VNImageRequestHandler* handler =
          [[VNImageRequestHandler alloc] initWithCGImage:cg_image options:@{}];
      NSError* error = nil;
      BOOL performed = [handler performRequests:@[ request ] error:&error];
      if (performed && request.results.count > 0) {
        for (VNBarcodeObservation* obs in request.results) {
          if (![obs isKindOfClass:[VNBarcodeObservation class]]) continue;
          std::string text = NSStringToStd(obs.payloadStringValue);
          BarcodeFormat fmt = MapVisionSymbology(obs.symbology, format_mask, text);
          if (!FormatMatchesMask(fmt, format_mask)) continue;

          std::string raw_b64;
          if (@available(macOS 14.0, *)) {
            if (obs.payloadData && obs.payloadData.length > 0) {
              raw_b64 = EncodeBase64(static_cast<const uint8_t*>(obs.payloadData.bytes),
                                     obs.payloadData.length);
            }
          }
          if (raw_b64.empty() && !text.empty()) {
            raw_b64 = EncodeBase64(text);
          }
          const CGRect bb = obs.boundingBox;
          const Rectangle bounds{
              bb.origin.x * img_w,
              (1.0 - bb.origin.y - bb.size.height) * img_h,
              bb.size.width * img_w,
              bb.size.height * img_h,
          };
          barcodes.push_back(BarcodeAccess::CreateBarcode(fmt, std::move(text), std::move(raw_b64),
                                                          bounds));
        }
      } else if (error) {
        NATIVEAPI_LOG_WARN("BarcodeScanner",
                           "VNDetectBarcodesRequest error: " << NSStringToStd(error.localizedDescription));
      }

      ObjcRelease(handler);
      ObjcRelease(request);

      // Portable C++ codec fallback when Vision finds nothing (e.g., symbology gaps on older macOS).
      if (barcodes.empty()) {
        GrayscaleImage gray;
        if (ExtractGrayscaleFromCGImage(cg_image, gray)) {
          auto decoded = detail::DecodeBarcodesFromGrayscale(gray, format_mask);
          for (const auto& item : decoded) {
            barcodes.push_back(BarcodeAccess::CreateBarcodeFromData(item));
          }
        }
      }

      CGImageRelease(cg_image);
      once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Ok, {}, std::move(barcodes)));
    }
  });
}

std::shared_ptr<Image> BarcodeScanner::GenerateBarcode(const std::string& content,
                                                       BarcodeFormat format,
                                                       Size pixel_size) const {
  if (content.empty() || format == BarcodeFormat::Unknown || !(pixel_size.width > 0.0) ||
      !(pixel_size.height > 0.0)) {
    return nullptr;
  }
  const int out_w = static_cast<int>(std::lround(pixel_size.width));
  const int out_h = static_cast<int>(std::lround(pixel_size.height));
  if (out_w <= 0 || out_h <= 0 || out_w > 4096 || out_h > 4096) {
    return nullptr;
  }

  // Primary CoreImage generator for QR, Code128, PDF417, Aztec.
  if (format == BarcodeFormat::QrCode || format == BarcodeFormat::Code128 ||
      format == BarcodeFormat::Pdf417 || format == BarcodeFormat::Aztec) {
    if (auto ci_img = GenerateWithCoreImage(content, format, out_w, out_h)) {
      return ci_img;
    }
  }

  // Fallback to portable C++ encoder (EAN-13, EAN-8, UPC-A, Code39, Code93, Codabar, ITF, etc.).
  GrayscaleImage gray;
  if (!detail::EncodeBarcodeBitmap(content, format, pixel_size, gray)) {
    return nullptr;
  }
  return CreateImageFromGrayscale(gray);
}

}  // namespace nativeapi
