#pragma once

// Internal helpers shared by BarcodeScanner platform implementations and
// portable host unit tests. Never added to API_HEADERS or the public C ABI.

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "barcode_scanner.h"
#include "foundation/dispatcher.h"

namespace nativeapi::detail {

struct BarcodeData {
  BarcodeFormat format = BarcodeFormat::Unknown;
  std::string text;
  std::vector<uint8_t> raw_bytes;
  Rectangle bounds{0.0, 0.0, 0.0, 0.0};
};

struct GrayscaleImage {
  int width = 0;
  int height = 0;
  // Row-major top-to-bottom grayscale pixels (0 = black, 255 = white).
  std::vector<uint8_t> pixels;

  bool IsValid() const {
    return width > 0 && height > 0 &&
           pixels.size() == static_cast<size_t>(width) * static_cast<size_t>(height);
  }
};

struct BarcodeAccess {
  static std::shared_ptr<Barcode> CreateBarcode(BarcodeFormat format,
                                                std::string text,
                                                std::string raw_bytes_base64,
                                                Rectangle bounds);

  static std::shared_ptr<Barcode> CreateBarcodeFromData(const BarcodeData& data);

  static std::shared_ptr<BarcodeScanSession> CreateSession(
      BarcodeScanStatus status,
      std::string error_message = {},
      std::vector<std::shared_ptr<Barcode>> barcodes = {});
};

// Returns true if `format` is enabled by `format_mask` (0 means all formats).
inline bool FormatMatchesMask(BarcodeFormat format, uint32_t format_mask) {
  if (format == BarcodeFormat::Unknown) {
    return false;
  }
  if (format_mask == 0) {
    return true;
  }
  return (static_cast<uint32_t>(format) & format_mask) != 0;
}

// Schedules `fn` on the platform main thread via RunOnMainThread(). If the
// platform has no active main-thread dispatch mechanism, invokes `fn` inline
// so completion callbacks always fire exactly once.
inline void DeliverBarcodeCallbackOnMainThread(std::function<void()> fn) {
  if (!fn) {
    return;
  }
  auto shared_fn = std::make_shared<std::function<void()>>(std::move(fn));
  auto fired = std::make_shared<std::atomic<bool>>(false);
  auto run_once = [shared_fn, fired]() {
    if (fired->exchange(true, std::memory_order_acq_rel)) {
      return;
    }
    auto local = std::move(*shared_fn);
    if (local) {
      local();
    }
  };
  if (!RunOnMainThread(run_once)) {
    run_once();
  }
}

template <typename... Args>
class OnceBarcodeCallback {
 public:
  OnceBarcodeCallback() = default;
  explicit OnceBarcodeCallback(std::function<void(Args...)> cb)
      : state_(std::make_shared<State>(std::move(cb))) {}

  void Complete(Args... args) const {
    if (!state_) {
      return;
    }
    if (state_->fired.exchange(true, std::memory_order_acq_rel)) {
      return;
    }
    auto cb = std::move(state_->callback);
    if (!cb) {
      return;
    }
    DeliverBarcodeCallbackOnMainThread(
        [cb = std::move(cb), tup = std::make_tuple(std::move(args)...)]() mutable {
          std::apply(cb, std::move(tup));
        });
  }

  bool HasFired() const {
    return !state_ || state_->fired.load(std::memory_order_acquire);
  }

 private:
  struct State {
    explicit State(std::function<void(Args...)> cb) : callback(std::move(cb)) {}
    std::atomic<bool> fired{false};
    std::function<void(Args...)> callback;
  };

  std::shared_ptr<State> state_;
};

// Standard RFC 4648 Base64 encoding/decoding.
std::string EncodeBase64(const uint8_t* data, size_t size);
std::string EncodeBase64(const std::string& bytes);
std::vector<uint8_t> DecodeBase64(const std::string& encoded);

// Lossless uncompressed PNG encoder (24-bit RGB) for portable Image creation.
std::vector<uint8_t> EncodeGrayscaleBitmapToPng(const GrayscaleImage& image);
std::string EncodeGrayscaleBitmapToPngDataUri(const GrayscaleImage& image);

// Portable C++ barcode encoder (zero external dependencies).
// Supports: QrCode, Code128, Ean13, Ean8, UpcA, Code39, Code93, Codabar, Itf.
bool EncodeBarcodeBitmap(const std::string& content,
                         BarcodeFormat format,
                         Size pixel_size,
                         GrayscaleImage& out_image);

// Portable C++ barcode decoder on grayscale image buffers.
// Supports: QrCode, Code128, Ean13, UpcA, Ean8, Code39, Itf, Codabar.
std::vector<BarcodeData> DecodeBarcodesFromGrayscale(const GrayscaleImage& image,
                                                     uint32_t format_mask);

// Platform format mapping helpers (tested portably on host).
// Android Google Code Scanner / ML Kit Barcode.FORMAT_* bitmask mapping.
int32_t MapAndroidGmsFormatMask(uint32_t format_mask);
BarcodeFormat FromAndroidGmsFormat(int32_t gms_format);

// OpenHarmony @kit.ScanKit scanCore.ScanType mapping.
std::vector<int32_t> MapOhosScanTypes(uint32_t format_mask);
int32_t ToOhosScanType(BarcodeFormat format);
BarcodeFormat FromOhosScanType(int32_t scan_type);

}  // namespace nativeapi::detail
