#import <CoreGraphics/CoreGraphics.h>
#import <CoreImage/CoreImage.h>
#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <Vision/Vision.h>

#ifndef NATIVEAPI_APPLE_PERMISSION_CAMERA
#define NATIVEAPI_APPLE_PERMISSION_CAMERA 1
#endif

#if NATIVEAPI_APPLE_PERMISSION_CAMERA
#import <AVFoundation/AVFoundation.h>
asm(".linker_option \"-framework\", \"AVFoundation\"");
#endif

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
#if NATIVEAPI_APPLE_PERMISSION_CAMERA
#include "ios_runtime.h"
#endif

asm(".linker_option \"-framework\", \"CoreImage\"");
asm(".linker_option \"-framework\", \"Vision\"");

namespace {

using nativeapi::Barcode;
using nativeapi::BarcodeFormat;
using nativeapi::BarcodeScanOptions;
using nativeapi::BarcodeScanSession;
using nativeapi::BarcodeScanStatus;
using nativeapi::Image;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::detail::BarcodeAccess;
using nativeapi::detail::EncodeBase64;
using nativeapi::detail::FormatMatchesMask;
using nativeapi::detail::GrayscaleImage;
using nativeapi::detail::OnceBarcodeCallback;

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

#if NATIVEAPI_APPLE_PERMISSION_CAMERA
bool HasCameraUsageDescription() {
  id value = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"NSCameraUsageDescription"];
  return [value isKindOfClass:[NSString class]] && [(NSString*)value length] > 0;
}
#endif

CGImageRef CopyCGImageFromUIImage(UIImage* ui_image) {
  if (!ui_image) return nullptr;
  if (ui_image.CGImage) {
    CGImageRetain(ui_image.CGImage);
    return ui_image.CGImage;
  }
  if (ui_image.CIImage) {
    CIContext* ctx = [CIContext contextWithOptions:nil];
    return [ctx createCGImage:ui_image.CIImage fromRect:ui_image.CIImage.extent];
  }
  return nullptr;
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

  CGContextSetFillColorWithColor(ctx, [UIColor whiteColor].CGColor);
  CGContextFillRect(ctx, CGRectMake(0, 0, static_cast<CGFloat>(w), static_cast<CGFloat>(h)));
  CGContextDrawImage(ctx, CGRectMake(0, 0, static_cast<CGFloat>(w), static_cast<CGFloat>(h)),
                     cg_image);
  CGContextRelease(ctx);
  return true;
}

NSArray<VNBarcodeSymbology>* MapMaskToVisionSymbologies(uint32_t format_mask) {
  if (format_mask == 0) {
    return nil;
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
    if (@available(iOS 15.0, *)) {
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
  if (@available(iOS 15.0, *)) {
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

#if NATIVEAPI_APPLE_PERMISSION_CAMERA
NSArray<AVMetadataObjectType>* MapMaskToAVMetadataTypes(uint32_t format_mask,
                                                        NSArray<AVMetadataObjectType>* available) {
  NSMutableArray<AVMetadataObjectType>* desired = [NSMutableArray array];
  auto add_if = [&](BarcodeFormat fmt, AVMetadataObjectType type) {
    if (type && FormatMatchesMask(fmt, format_mask) && [available containsObject:type]) {
      [desired addObject:type];
    }
  };
  add_if(BarcodeFormat::QrCode, AVMetadataObjectTypeQRCode);
  add_if(BarcodeFormat::Aztec, AVMetadataObjectTypeAztecCode);
  add_if(BarcodeFormat::DataMatrix, AVMetadataObjectTypeDataMatrixCode);
  add_if(BarcodeFormat::Pdf417, AVMetadataObjectTypePDF417Code);
  add_if(BarcodeFormat::Code128, AVMetadataObjectTypeCode128Code);
  add_if(BarcodeFormat::Code39, AVMetadataObjectTypeCode39Code);
  add_if(BarcodeFormat::Code39, AVMetadataObjectTypeCode39Mod43Code);
  add_if(BarcodeFormat::Code93, AVMetadataObjectTypeCode93Code);
  if (@available(iOS 15.4, *)) {
    add_if(BarcodeFormat::Codabar, AVMetadataObjectTypeCodabarCode);
  }
  if (FormatMatchesMask(BarcodeFormat::Ean13, format_mask) ||
      FormatMatchesMask(BarcodeFormat::UpcA, format_mask)) {
    if ([available containsObject:AVMetadataObjectTypeEAN13Code]) {
      [desired addObject:AVMetadataObjectTypeEAN13Code];
    }
  }
  add_if(BarcodeFormat::Ean8, AVMetadataObjectTypeEAN8Code);
  add_if(BarcodeFormat::Itf, AVMetadataObjectTypeITF14Code);
  add_if(BarcodeFormat::Itf, AVMetadataObjectTypeInterleaved2of5Code);
  add_if(BarcodeFormat::UpcE, AVMetadataObjectTypeUPCECode);
  return desired;
}

BarcodeFormat MapAVMetadataType(AVMetadataObjectType type,
                                uint32_t format_mask,
                                std::string& io_text) {
  if (!type) return BarcodeFormat::Unknown;
  if ([type isEqualToString:AVMetadataObjectTypeQRCode]) return BarcodeFormat::QrCode;
  if ([type isEqualToString:AVMetadataObjectTypeAztecCode]) return BarcodeFormat::Aztec;
  if ([type isEqualToString:AVMetadataObjectTypeDataMatrixCode]) return BarcodeFormat::DataMatrix;
  if ([type isEqualToString:AVMetadataObjectTypePDF417Code]) return BarcodeFormat::Pdf417;
  if ([type isEqualToString:AVMetadataObjectTypeCode128Code]) return BarcodeFormat::Code128;
  if ([type isEqualToString:AVMetadataObjectTypeCode39Code] ||
      [type isEqualToString:AVMetadataObjectTypeCode39Mod43Code]) {
    return BarcodeFormat::Code39;
  }
  if ([type isEqualToString:AVMetadataObjectTypeCode93Code]) return BarcodeFormat::Code93;
  if (@available(iOS 15.4, *)) {
    if ([type isEqualToString:AVMetadataObjectTypeCodabarCode]) return BarcodeFormat::Codabar;
  }
  if ([type isEqualToString:AVMetadataObjectTypeEAN13Code]) {
    if (FormatMatchesMask(BarcodeFormat::UpcA, format_mask) &&
        !FormatMatchesMask(BarcodeFormat::Ean13, format_mask) && io_text.size() == 13 &&
        io_text[0] == '0') {
      io_text = io_text.substr(1);
      return BarcodeFormat::UpcA;
    }
    return BarcodeFormat::Ean13;
  }
  if ([type isEqualToString:AVMetadataObjectTypeEAN8Code]) return BarcodeFormat::Ean8;
  if ([type isEqualToString:AVMetadataObjectTypeITF14Code] ||
      [type isEqualToString:AVMetadataObjectTypeInterleaved2of5Code]) {
    return BarcodeFormat::Itf;
  }
  if ([type isEqualToString:AVMetadataObjectTypeUPCECode]) return BarcodeFormat::UpcE;
  return BarcodeFormat::Unknown;
}
#endif  // NATIVEAPI_APPLE_PERMISSION_CAMERA

std::vector<std::shared_ptr<Barcode>> DetectBarcodesInCGImageSync(CGImageRef cg_image,
                                                                  uint32_t format_mask) {
  std::vector<std::shared_ptr<Barcode>> barcodes;
  if (!cg_image) return barcodes;

  const double img_w = static_cast<double>(CGImageGetWidth(cg_image));
  const double img_h = static_cast<double>(CGImageGetHeight(cg_image));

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
      if (@available(iOS 17.0, *)) {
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
      barcodes.push_back(
          BarcodeAccess::CreateBarcode(fmt, std::move(text), std::move(raw_b64), bounds));
    }
  }
  ObjcRelease(handler);
  ObjcRelease(request);

  if (barcodes.empty()) {
    GrayscaleImage gray;
    if (ExtractGrayscaleFromCGImage(cg_image, gray)) {
      auto decoded = nativeapi::detail::DecodeBarcodesFromGrayscale(gray, format_mask);
      for (const auto& item : decoded) {
        barcodes.push_back(BarcodeAccess::CreateBarcodeFromData(item));
      }
    }
  }
  return barcodes;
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

    UIImage* ui_img = [UIImage imageWithCGImage:final_cg];
    CGImageRelease(final_cg);
    if (!ui_img) return nullptr;

    NSData* png_data = UIImagePNGRepresentation(ui_img);
    if (!png_data || png_data.length == 0) return nullptr;

    const std::string data_uri =
        "data:image/png;base64," +
        EncodeBase64(static_cast<const uint8_t*>(png_data.bytes), png_data.length);
    return Image::FromBase64(data_uri);
  }
}

}  // namespace

#if NATIVEAPI_APPLE_PERMISSION_CAMERA
@interface NativeApiBarcodeScannerViewController
    : UIViewController <AVCaptureMetadataOutputObjectsDelegate,
                        UINavigationControllerDelegate,
                        UIImagePickerControllerDelegate> {
 @public
  BarcodeScanOptions _options;
  OnceBarcodeCallback<std::shared_ptr<BarcodeScanSession>> _callback;
  AVCaptureSession* _session;
  AVCaptureVideoPreviewLayer* _previewLayer;
  AVCaptureDevice* _captureDevice;
  BOOL _completed;
  BOOL _torchOn;
}
- (instancetype)initWithOptions:(BarcodeScanOptions)options
                       callback:(OnceBarcodeCallback<std::shared_ptr<BarcodeScanSession>>)callback;
@end

@implementation NativeApiBarcodeScannerViewController

- (instancetype)initWithOptions:(BarcodeScanOptions)options
                       callback:(OnceBarcodeCallback<std::shared_ptr<BarcodeScanSession>>)callback {
  self = [super initWithNibName:nil bundle:nil];
  if (self) {
    _options = options;
    _callback = std::move(callback);
    _completed = NO;
    _torchOn = NO;
    self.modalPresentationStyle = UIModalPresentationFullScreen;
  }
  return self;
}

- (void)dealloc {
  if (_session && _session.isRunning) {
    [_session stopRunning];
  }
  if (!_completed) {
    _completed = YES;
    _callback.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Cancelled));
  }
#if !__has_feature(objc_arc)
  [_previewLayer release];
  [_session release];
  [_captureDevice release];
  [super dealloc];
#endif
}

- (void)finishWithSession:(std::shared_ptr<BarcodeScanSession>)session {
  if (_completed) return;
  _completed = YES;
  if (_session && _session.isRunning) {
    AVCaptureSession* sessionToStop = _session;
#if !__has_feature(objc_arc)
    [sessionToStop retain];
#endif
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      [sessionToStop stopRunning];
      ObjcRelease(sessionToStop);
    });
  }
  auto cb = _callback;
  if (self.presentingViewController) {
    [self dismissViewControllerAnimated:YES
                             completion:^{
                               cb.Complete(session);
                             }];
  } else {
    cb.Complete(session);
  }
}

- (void)viewDidLoad {
  [super viewDidLoad];
  self.view.backgroundColor = [UIColor blackColor];

  AVCaptureDevice* device = [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo];
  if (!device) {
    [self finishWithSession:BarcodeAccess::CreateSession(
                                BarcodeScanStatus::Unsupported,
                                "No video capture camera available on this device")];
    return;
  }
  _captureDevice = device;
#if !__has_feature(objc_arc)
  [_captureDevice retain];
#endif

  NSError* inputError = nil;
  AVCaptureDeviceInput* input = [AVCaptureDeviceInput deviceInputWithDevice:device
                                                                      error:&inputError];
  if (!input) {
    [self finishWithSession:BarcodeAccess::CreateSession(
                                BarcodeScanStatus::Failed,
                                inputError ? NSStringToStd(inputError.localizedDescription)
                                           : "Failed to initialize camera input")];
    return;
  }

  _session = [[AVCaptureSession alloc] init];
  if (![_session canAddInput:input]) {
    [self finishWithSession:BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                                         "Cannot add camera input to session")];
    return;
  }
  [_session addInput:input];

  AVCaptureMetadataOutput* output = [[AVCaptureMetadataOutput alloc] init];
  if (![_session canAddOutput:output]) {
    ObjcRelease(output);
    [self finishWithSession:BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                                         "Cannot add metadata output to session")];
    return;
  }
  [_session addOutput:output];
  [output setMetadataObjectsDelegate:self queue:dispatch_get_main_queue()];
  NSArray<AVMetadataObjectType>* types =
      MapMaskToAVMetadataTypes(_options.format_mask, output.availableMetadataObjectTypes);
  if (types.count > 0) {
    output.metadataObjectTypes = types;
  }
  ObjcRelease(output);

  _previewLayer = [AVCaptureVideoPreviewLayer layerWithSession:_session];
#if !__has_feature(objc_arc)
  [_previewLayer retain];
#endif
  _previewLayer.videoGravity = AVLayerVideoGravityResizeAspectFill;
  _previewLayer.frame = self.view.bounds;
  [self.view.layer addSublayer:_previewLayer];

  // Top overlay controls (Cancel, optional Gallery, optional Torch).
  UIButton* cancelBtn = [UIButton buttonWithType:UIButtonTypeSystem];
  [cancelBtn setTitle:@"Cancel" forState:UIControlStateNormal];
  [cancelBtn setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
  cancelBtn.backgroundColor = [[UIColor blackColor] colorWithAlphaComponent:0.5];
  cancelBtn.layer.cornerRadius = 8.0;
  cancelBtn.translatesAutoresizingMaskIntoConstraints = NO;
  [cancelBtn addTarget:self
                action:@selector(handleCancel:)
      forControlEvents:UIControlEventTouchUpInside];
  [self.view addSubview:cancelBtn];

  [NSLayoutConstraint activateConstraints:@[
    [cancelBtn.topAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.topAnchor
                                        constant:16.0],
    [cancelBtn.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor constant:16.0],
    [cancelBtn.widthAnchor constraintGreaterThanOrEqualToConstant:76.0],
    [cancelBtn.heightAnchor constraintEqualToConstant:38.0],
  ]];

  if (_options.allow_gallery_import) {
    UIButton* galleryBtn = [UIButton buttonWithType:UIButtonTypeSystem];
    [galleryBtn setTitle:@"Photos" forState:UIControlStateNormal];
    [galleryBtn setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
    galleryBtn.backgroundColor = [[UIColor blackColor] colorWithAlphaComponent:0.5];
    galleryBtn.layer.cornerRadius = 8.0;
    galleryBtn.translatesAutoresizingMaskIntoConstraints = NO;
    [galleryBtn addTarget:self
                   action:@selector(handleGallery:)
         forControlEvents:UIControlEventTouchUpInside];
    [self.view addSubview:galleryBtn];
    [NSLayoutConstraint activateConstraints:@[
      [galleryBtn.topAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.topAnchor
                                           constant:16.0],
      [galleryBtn.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor constant:-16.0],
      [galleryBtn.widthAnchor constraintGreaterThanOrEqualToConstant:76.0],
      [galleryBtn.heightAnchor constraintEqualToConstant:38.0],
    ]];
  }

  if (device.hasTorch) {
    UIButton* torchBtn = [UIButton buttonWithType:UIButtonTypeSystem];
    [torchBtn setTitle:@"Torch" forState:UIControlStateNormal];
    [torchBtn setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
    torchBtn.backgroundColor = [[UIColor blackColor] colorWithAlphaComponent:0.5];
    torchBtn.layer.cornerRadius = 8.0;
    torchBtn.translatesAutoresizingMaskIntoConstraints = NO;
    [torchBtn addTarget:self
                 action:@selector(handleTorch:)
       forControlEvents:UIControlEventTouchUpInside];
    [self.view addSubview:torchBtn];
    [NSLayoutConstraint activateConstraints:@[
      [torchBtn.bottomAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.bottomAnchor
                                            constant:-24.0],
      [torchBtn.centerXAnchor constraintEqualToAnchor:self.view.centerXAnchor],
      [torchBtn.widthAnchor constraintGreaterThanOrEqualToConstant:84.0],
      [torchBtn.heightAnchor constraintEqualToConstant:40.0],
    ]];
  }

  AVCaptureSession* sessionToStart = _session;
#if !__has_feature(objc_arc)
  [sessionToStart retain];
#endif
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    [sessionToStart startRunning];
    ObjcRelease(sessionToStart);
  });
}

- (void)viewDidLayoutSubviews {
  [super viewDidLayoutSubviews];
  if (_previewLayer) {
    _previewLayer.frame = self.view.bounds;
  }
}

- (void)handleCancel:(id)sender {
  (void)sender;
  [self finishWithSession:BarcodeAccess::CreateSession(BarcodeScanStatus::Cancelled)];
}

- (void)handleTorch:(id)sender {
  (void)sender;
  if (!_captureDevice || !_captureDevice.hasTorch) return;
  if ([_captureDevice lockForConfiguration:nil]) {
    _torchOn = !_torchOn;
    _captureDevice.torchMode = _torchOn ? AVCaptureTorchModeOn : AVCaptureTorchModeOff;
    [_captureDevice unlockForConfiguration];
  }
}

- (void)handleGallery:(id)sender {
  (void)sender;
  if (![UIImagePickerController
          isSourceTypeAvailable:UIImagePickerControllerSourceTypePhotoLibrary]) {
    return;
  }
  UIImagePickerController* picker = [[UIImagePickerController alloc] init];
  picker.sourceType = UIImagePickerControllerSourceTypePhotoLibrary;
  picker.delegate = self;
  [self presentViewController:picker animated:YES completion:nil];
  ObjcRelease(picker);
}

- (void)imagePickerControllerDidCancel:(UIImagePickerController*)picker {
  [picker dismissViewControllerAnimated:YES completion:nil];
}

- (void)imagePickerController:(UIImagePickerController*)picker
    didFinishPickingMediaWithInfo:(NSDictionary<UIImagePickerControllerInfoKey, id>*)info {
  UIImage* picked = info[UIImagePickerControllerOriginalImage];
  CGImageRef cg = CopyCGImageFromUIImage(picked);
  const uint32_t mask = _options.format_mask;
  [picker dismissViewControllerAnimated:YES
                             completion:^{
                               if (!cg) return;
                               auto results = DetectBarcodesInCGImageSync(cg, mask);
                               CGImageRelease(cg);
                               if (!results.empty()) {
                                 [self finishWithSession:BarcodeAccess::CreateSession(
                                                             BarcodeScanStatus::Ok, {},
                                                             std::move(results))];
                               }
                             }];
}

- (void)captureOutput:(AVCaptureOutput*)output
    didOutputMetadataObjects:(NSArray<__kindof AVMetadataObject*>*)metadataObjects
              fromConnection:(AVCaptureConnection*)connection {
  (void)output;
  (void)connection;
  if (_completed || metadataObjects.count == 0) return;

  std::vector<std::shared_ptr<Barcode>> results;
  for (AVMetadataObject* obj in metadataObjects) {
    if (![obj isKindOfClass:[AVMetadataMachineReadableCodeObject class]]) continue;
    AVMetadataMachineReadableCodeObject* codeObj = (AVMetadataMachineReadableCodeObject*)obj;
    std::string text = NSStringToStd(codeObj.stringValue);
    BarcodeFormat fmt = MapAVMetadataType(codeObj.type, _options.format_mask, text);
    if (!FormatMatchesMask(fmt, _options.format_mask)) continue;

    CGRect boundsRect = CGRectZero;
    if (_previewLayer) {
      AVMetadataObject* transformed = [_previewLayer transformedMetadataObjectForMetadataObject:obj];
      if (transformed) {
        boundsRect = transformed.bounds;
      }
    }
    Rectangle bounds{boundsRect.origin.x, boundsRect.origin.y, boundsRect.size.width,
                     boundsRect.size.height};
    std::string raw_b64 = text.empty() ? std::string() : EncodeBase64(text);
    results.push_back(
        BarcodeAccess::CreateBarcode(fmt, std::move(text), std::move(raw_b64), bounds));
  }
  if (!results.empty()) {
    [self finishWithSession:BarcodeAccess::CreateSession(BarcodeScanStatus::Ok, {},
                                                         std::move(results))];
  }
}

@end
#endif  // NATIVEAPI_APPLE_PERMISSION_CAMERA

namespace nativeapi {

class BarcodeScanner::Impl {};

BarcodeScanner::BarcodeScanner() : pimpl_(std::make_unique<Impl>()) {}
BarcodeScanner::~BarcodeScanner() = default;

BarcodeScanner& BarcodeScanner::GetInstance() {
  static BarcodeScanner instance;
  return instance;
}

bool BarcodeScanner::IsSystemScannerSupported() {
#if NATIVEAPI_APPLE_PERMISSION_CAMERA
  return [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo] != nil;
#else
  return false;
#endif
}

bool BarcodeScanner::IsImageDetectionSupported() {
  return true;
}

void BarcodeScanner::ScanWithSystemUi(
    const BarcodeScanOptions& options,
    std::function<void(std::shared_ptr<BarcodeScanSession>)> callback) {
  OnceBarcodeCallback<std::shared_ptr<BarcodeScanSession>> once(std::move(callback));

#if !NATIVEAPI_APPLE_PERMISSION_CAMERA
  (void)options;
  once.Complete(BarcodeAccess::CreateSession(
      BarcodeScanStatus::Unsupported,
      "Camera barcode scanner is disabled in this build (NATIVEAPI_APPLE_PERMISSION_CAMERA=0)"));
  return;
#else
  if (!HasCameraUsageDescription()) {
    NATIVEAPI_LOG_ERROR("BarcodeScanner",
                        "Missing required Info.plist key: NSCameraUsageDescription");
    once.Complete(BarcodeAccess::CreateSession(
        BarcodeScanStatus::PermissionDenied,
        "Missing required Info.plist key: NSCameraUsageDescription"));
    return;
  }

  if (![AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo]) {
    once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Unsupported,
                                               "No video capture camera available on this device"));
    return;
  }

  auto present_scanner = [options, once]() {
    ios::DispatchToMain([options, once]() {
      UIViewController* presenter = ios::GetTopPresentingViewController();
      if (!presenter) {
        once.Complete(BarcodeAccess::CreateSession(
            BarcodeScanStatus::Failed, "No active UIViewController available to present scanner"));
        return;
      }
      NativeApiBarcodeScannerViewController* vc =
          [[NativeApiBarcodeScannerViewController alloc] initWithOptions:options callback:once];
      [presenter presentViewController:vc animated:YES completion:nil];
      ObjcRelease(vc);
    });
  };

  AVAuthorizationStatus auth = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
  if (auth == AVAuthorizationStatusAuthorized) {
    present_scanner();
  } else if (auth == AVAuthorizationStatusNotDetermined) {
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo
                             completionHandler:^(BOOL granted) {
                               if (granted) {
                                 present_scanner();
                               } else {
                                 once.Complete(BarcodeAccess::CreateSession(
                                     BarcodeScanStatus::PermissionDenied,
                                     "Camera permission denied by user"));
                               }
                             }];
  } else {
    once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::PermissionDenied,
                                               "Camera permission denied or restricted"));
  }
#endif  // NATIVEAPI_APPLE_PERMISSION_CAMERA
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

  UIImage* ui_image = (__bridge UIImage*)image->GetNativeObject();
  CGImageRef cg_image = CopyCGImageFromUIImage(ui_image);
  if (!cg_image) {
    once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                               "Failed to extract CGImage from input Image"));
    return;
  }

  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    @autoreleasepool {
      auto barcodes = DetectBarcodesInCGImageSync(cg_image, format_mask);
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

  if (format == BarcodeFormat::QrCode || format == BarcodeFormat::Code128 ||
      format == BarcodeFormat::Pdf417 || format == BarcodeFormat::Aztec) {
    if (auto ci_img = GenerateWithCoreImage(content, format, out_w, out_h)) {
      return ci_img;
    }
  }

  GrayscaleImage gray;
  if (!detail::EncodeBarcodeBitmap(content, format, pixel_size, gray)) {
    return nullptr;
  }
  const std::string data_uri = detail::EncodeGrayscaleBitmapToPngDataUri(gray);
  return data_uri.empty() ? nullptr : Image::FromBase64(data_uri);
}

}  // namespace nativeapi
