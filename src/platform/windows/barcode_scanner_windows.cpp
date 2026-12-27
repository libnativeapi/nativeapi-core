// clang-format off
#include <windows.h>
#include <comdef.h>
#include "gdiplus_compat.h"
// clang-format on

#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../barcode_scanner.h"
#include "../../barcode_scanner_internal.h"
#include "image_windows.h"

namespace nativeapi {
namespace {

using detail::BarcodeAccess;
using detail::GrayscaleImage;
using detail::OnceBarcodeCallback;

bool ExtractGrayscaleFromGdiplusBitmap(Gdiplus::Bitmap* bitmap, GrayscaleImage& out_img) {
  if (!bitmap) return false;
  const UINT w = bitmap->GetWidth();
  const UINT h = bitmap->GetHeight();
  if (w == 0 || h == 0 || w > 8192 || h > 8192) return false;

  Gdiplus::Rect rect(0, 0, static_cast<INT>(w), static_cast<INT>(h));
  Gdiplus::BitmapData data{};
  if (bitmap->LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) !=
      Gdiplus::Ok) {
    return false;
  }

  out_img.width = static_cast<int>(w);
  out_img.height = static_cast<int>(h);
  out_img.pixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h));

  const auto* base = static_cast<const uint8_t*>(data.Scan0);
  for (UINT y = 0; y < h; ++y) {
    const uint8_t* row = base + static_cast<ptrdiff_t>(y) * data.Stride;
    uint8_t* dst = out_img.pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(w);
    for (UINT x = 0; x < w; ++x) {
      const uint8_t b = row[x * 4 + 0];
      const uint8_t g = row[x * 4 + 1];
      const uint8_t r = row[x * 4 + 2];
      const uint8_t a = row[x * 4 + 3];
      // Composite over white so transparent backgrounds stay light.
      const uint32_t lum = (77u * r + 150u * g + 29u * b) >> 8;
      dst[x] = static_cast<uint8_t>((lum * a + 255u * (255u - a)) / 255u);
    }
  }
  bitmap->UnlockBits(&data);
  return true;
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
      "System camera barcode scanner UI is not supported on Windows"));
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

  auto* bitmap = static_cast<Gdiplus::Bitmap*>(image->GetNativeObject());
  GrayscaleImage gray;
  if (!ExtractGrayscaleFromGdiplusBitmap(bitmap, gray)) {
    once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                               "Failed to extract pixels from input Image"));
    return;
  }

  (void)IsMainThread();
  std::thread([gray = std::move(gray), format_mask, once]() mutable {
    auto decoded = detail::DecodeBarcodesFromGrayscale(gray, format_mask);
    std::vector<std::shared_ptr<Barcode>> barcodes;
    barcodes.reserve(decoded.size());
    for (const auto& item : decoded) {
      barcodes.push_back(BarcodeAccess::CreateBarcodeFromData(item));
    }
    once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Ok, {}, std::move(barcodes)));
  }).detach();
}

std::shared_ptr<Image> BarcodeScanner::GenerateBarcode(const std::string& content,
                                                       BarcodeFormat format,
                                                       Size pixel_size) const {
  GrayscaleImage gray;
  if (!detail::EncodeBarcodeBitmap(content, format, pixel_size, gray)) {
    return nullptr;
  }
  const size_t count = static_cast<size_t>(gray.width) * static_cast<size_t>(gray.height);
  std::vector<uint8_t> bgra(count * 4u);
  for (size_t i = 0; i < count; ++i) {
    const uint8_t v = gray.pixels[i];
    bgra[i * 4 + 0] = v;
    bgra[i * 4 + 1] = v;
    bgra[i * 4 + 2] = v;
    bgra[i * 4 + 3] = 255u;
  }
  return detail::CreateImageFromBgraPixels(bgra.data(), gray.width, gray.height, gray.width * 4,
                                           "PNG");
}

}  // namespace nativeapi
