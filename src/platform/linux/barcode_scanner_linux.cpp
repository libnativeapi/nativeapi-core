#include <gdk-pixbuf/gdk-pixbuf.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../barcode_scanner.h"
#include "../../barcode_scanner_internal.h"
#include "image_linux.h"

namespace nativeapi {
namespace {

using detail::BarcodeAccess;
using detail::GrayscaleImage;
using detail::OnceBarcodeCallback;

bool ExtractGrayscaleFromPixbuf(GdkPixbuf* pixbuf, GrayscaleImage& out_img) {
  if (!pixbuf) return false;
  const int w = gdk_pixbuf_get_width(pixbuf);
  const int h = gdk_pixbuf_get_height(pixbuf);
  const int channels = gdk_pixbuf_get_n_channels(pixbuf);
  const int stride = gdk_pixbuf_get_rowstride(pixbuf);
  const guchar* pixels = gdk_pixbuf_read_pixels(pixbuf);
  if (!pixels || w <= 0 || h <= 0 || w > 8192 || h > 8192 || channels < 3) {
    return false;
  }

  out_img.width = w;
  out_img.height = h;
  out_img.pixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h));

  for (int y = 0; y < h; ++y) {
    const guchar* row = pixels + static_cast<size_t>(y) * static_cast<size_t>(stride);
    uint8_t* dst = out_img.pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(w);
    for (int x = 0; x < w; ++x) {
      const uint8_t r = row[x * channels + 0];
      const uint8_t g = row[x * channels + 1];
      const uint8_t b = row[x * channels + 2];
      const uint8_t a = (channels >= 4) ? row[x * channels + 3] : 255u;
      const uint32_t lum = (77u * r + 150u * g + 29u * b) >> 8;
      dst[x] = static_cast<uint8_t>((lum * a + 255u * (255u - a)) / 255u);
    }
  }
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
      "System camera barcode scanner UI is not supported on Linux"));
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

  auto* pixbuf = static_cast<GdkPixbuf*>(image->GetNativeObject());
  GrayscaleImage gray;
  if (!ExtractGrayscaleFromPixbuf(pixbuf, gray)) {
    once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                               "Failed to extract pixels from input Image"));
    return;
  }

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
  GdkPixbuf* pixbuf = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, gray.width, gray.height);
  if (!pixbuf) {
    return nullptr;
  }
  const int stride = gdk_pixbuf_get_rowstride(pixbuf);
  guchar* pixels = gdk_pixbuf_get_pixels(pixbuf);
  for (int y = 0; y < gray.height; ++y) {
    guchar* dst = pixels + static_cast<size_t>(y) * static_cast<size_t>(stride);
    const uint8_t* src = gray.pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(gray.width);
    for (int x = 0; x < gray.width; ++x) {
      const uint8_t v = src[x];
      dst[x * 3 + 0] = v;
      dst[x * 3 + 1] = v;
      dst[x * 3 + 2] = v;
    }
  }
  return CreateImageFromGdkPixbuf(pixbuf, /*adopt_ref=*/true, "PNG");
}

}  // namespace nativeapi
