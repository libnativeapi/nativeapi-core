#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "foundation/geometry.h"
#include "image.h"

namespace nativeapi {

namespace detail {
struct BarcodeAccess;
}  // namespace detail

/**
 * @brief Single-bit barcode format flags (pass OR-combined mask as uint32_t; 0 = all formats).
 *
 * No combined constant is declared inside this enum so Swift codegen emits an
 * OptionSet and Python codegen emits an IntFlag.
 */
enum class BarcodeFormat : uint32_t {
  /** Sentinel / unrecognized barcode format. */
  Unknown = 0,
  /** QR Code (ISO/IEC 18004) 2D matrix barcode. */
  QrCode = 1u << 0,
  /** Aztec 2D matrix barcode. */
  Aztec = 1u << 1,
  /** Data Matrix 2D barcode. */
  DataMatrix = 1u << 2,
  /** PDF417 stacked linear 2D barcode. */
  Pdf417 = 1u << 3,
  /** Code 128 linear barcode. */
  Code128 = 1u << 4,
  /** Code 39 linear barcode. */
  Code39 = 1u << 5,
  /** Code 93 linear barcode. */
  Code93 = 1u << 6,
  /** Codabar linear barcode. */
  Codabar = 1u << 7,
  /** EAN-13 linear barcode. */
  Ean13 = 1u << 8,
  /** EAN-8 linear barcode. */
  Ean8 = 1u << 9,
  /** Interleaved 2 of 5 (ITF) linear barcode. */
  Itf = 1u << 10,
  /** UPC-A linear barcode. */
  UpcA = 1u << 11,
  /** UPC-E linear barcode. */
  UpcE = 1u << 12
};

/**
 * @brief Outcome status of a barcode scan or static image detection session.
 */
enum class BarcodeScanStatus {
  /** Operation succeeded (check GetBarcodes() for detected results). */
  Ok,
  /** User cancelled the interactive scanner UI before capturing a code. */
  Cancelled,
  /** Camera permission was denied or required privacy declaration is missing. */
  PermissionDenied,
  /** Operation failed due to invalid input, runtime error, or decode failure. */
  Failed,
  /** Operation is not supported on the current platform or device. */
  Unsupported
};

/**
 * @brief Configuration options for launching the interactive system barcode scanner UI.
 */
struct BarcodeScanOptions {
  /** Bitwise OR of BarcodeFormat values; 0 means detect all supported formats. */
  uint32_t format_mask = 0;
  /** Whether to allow selecting an image from the photo gallery inside the scanner UI. */
  bool allow_gallery_import = true;
  /** Whether to enable automatic camera zoom when the OS scanner supports it. */
  bool enable_auto_zoom = true;
};

/**
 * @brief Single decoded barcode result (IdTypeTag = 49).
 *
 * Represents one barcode decoded either from an interactive camera scan or
 * from static image detection. Instances are immutable and created by
 * BarcodeScanner.
 *
 * @code
 * auto& scanner = nativeapi::BarcodeScanner::GetInstance();
 * auto img = scanner.GenerateBarcode("https://example.com", nativeapi::BarcodeFormat::QrCode,
 *                                    {256, 256});
 * scanner.DetectInImage(img, 0, [](std::shared_ptr<nativeapi::BarcodeScanSession> session) {
 *   if (session && session->GetStatus() == nativeapi::BarcodeScanStatus::Ok) {
 *     for (const auto& code : session->GetBarcodes()) {
 *       auto text = code->GetText();
 *       auto fmt = code->GetFormat();
 *     }
 *   }
 * });
 * @endcode
 */
class Barcode {
 public:
  ~Barcode();
  Barcode(const Barcode&) = delete;
  Barcode& operator=(const Barcode&) = delete;
  Barcode(Barcode&&) = delete;
  Barcode& operator=(Barcode&&) = delete;

  /** @brief Returns the symbology format of this decoded barcode. */
  BarcodeFormat GetFormat() const;

  /** @brief Returns the decoded UTF-8 text payload, or empty string if unavailable. */
  std::string GetText() const;

  /** @brief Returns the raw payload bytes encoded as standard Base64, or empty string if unavailable. */
  std::string GetRawBytesBase64() const;

  /**
   * @brief Returns the bounding rectangle of the barcode in image pixel coordinates
   *        with top-left origin, or `{0, 0, 0, 0}` if bounds are unavailable.
   */
  Rectangle GetBounds() const;

 private:
  class Impl;
  explicit Barcode(std::unique_ptr<Impl> impl);
  friend class BarcodeScanner;
  friend struct detail::BarcodeAccess;
  std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief Immutable snapshot of a barcode scan or image detection operation (IdTypeTag = 50).
 *
 * Delivered asynchronously to callbacks passed to BarcodeScanner::ScanWithSystemUi()
 * and BarcodeScanner::DetectInImage().
 *
 * @code
 * auto& scanner = nativeapi::BarcodeScanner::GetInstance();
 * nativeapi::BarcodeScanOptions options;
 * options.format_mask = static_cast<uint32_t>(nativeapi::BarcodeFormat::QrCode);
 * scanner.ScanWithSystemUi(options, [](std::shared_ptr<nativeapi::BarcodeScanSession> session) {
 *   if (session && session->GetStatus() == nativeapi::BarcodeScanStatus::Ok) {
 *     auto barcodes = session->GetBarcodes();
 *   }
 * });
 * @endcode
 */
class BarcodeScanSession {
 public:
  ~BarcodeScanSession();
  BarcodeScanSession(const BarcodeScanSession&) = delete;
  BarcodeScanSession& operator=(const BarcodeScanSession&) = delete;
  BarcodeScanSession(BarcodeScanSession&&) = delete;
  BarcodeScanSession& operator=(BarcodeScanSession&&) = delete;

  /** @brief Returns the terminal status of this scan or detection session. */
  BarcodeScanStatus GetStatus() const;

  /** @brief Returns a diagnostic error message when status is not Ok, or empty string otherwise. */
  std::string GetErrorMessage() const;

  /** @brief Returns all barcodes detected during this session (may be empty). */
  std::vector<std::shared_ptr<Barcode>> GetBarcodes() const;

 private:
  class Impl;
  explicit BarcodeScanSession(std::unique_ptr<Impl> impl);
  friend class BarcodeScanner;
  friend struct detail::BarcodeAccess;
  std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief Unified cross-platform system barcode scanner, static image barcode detector,
 *        and local barcode image generator.
 *
 * Combines three barcode capabilities in a single singleton without requiring
 * applications to build a custom camera preview pipeline:
 * - Interactive system/modal camera scanning on mobile platforms (`ScanWithSystemUi`)
 * - Offline barcode detection from an existing `Image` (`DetectInImage`)
 * - Local 2D/1D barcode rendering into an `Image` (`GenerateBarcode`)
 *
 * Asynchronous completion callbacks are always delivered once on the main thread
 * via RunOnMainThread().
 *
 * @code
 * auto& scanner = nativeapi::BarcodeScanner::GetInstance();
 * auto qr = scanner.GenerateBarcode("hello", nativeapi::BarcodeFormat::QrCode, {256, 256});
 * if (qr && nativeapi::BarcodeScanner::IsImageDetectionSupported()) {
 *   scanner.DetectInImage(qr, 0, [](std::shared_ptr<nativeapi::BarcodeScanSession> session) {
 *     if (session && session->GetStatus() == nativeapi::BarcodeScanStatus::Ok) {
 *       auto results = session->GetBarcodes();
 *     }
 *   });
 * }
 * @endcode
 *
 * @note Platform availability:
 * - macOS: ⚠️ Image detection (Vision) and generation (CoreImage + built-in 1D) supported; system camera scanner unsupported
 * - Windows: ⚠️ Offline image detection and generation via built-in portable C++ codec; system camera scanner unsupported
 * - Linux: ⚠️ Offline image detection and generation via built-in portable C++ codec; system camera scanner unsupported
 * - Android: ✅ Fully supported - Reflection-based Google Code Scanner (zero GMS hard dep) with no-GMS camera fallback and built-in C++ codec
 * - iOS: ✅ Fully supported - AVFoundation modal camera scanner (with NSCameraUsageDescription guard), Vision image detection, CoreImage + built-in 1D generation
 * - OpenHarmony: ✅ Fully supported - @kit.ScanKit system scanner (zero camera permission), image detection, and barcode generation with portable C++ fallback
 */
class BarcodeScanner {
 public:
  /** @brief Returns the process-wide BarcodeScanner singleton. */
  static BarcodeScanner& GetInstance();

  /**
   * @brief Checks whether interactive camera-based scanning via ScanWithSystemUi()
   *        is supported on the current platform and device.
   * @return true when interactive scanning can be presented; false on desktop platforms
   *         (macOS, Windows, Linux), WASI, or mobile devices without scanner support.
   * @note Platform availability:
   * - macOS: ❌ Not supported - Always returns false
   * - Windows: ❌ Not supported - Always returns false
   * - Linux: ❌ Not supported - Always returns false
   * - Android: ✅ Supported when Android runtime is initialized and GMS scanner or camera hardware is available
   * - iOS: ✅ Supported on devices with a video capture camera
   * - OpenHarmony: ✅ Supported when OpenHarmony runtime is initialized with ScanKit
   */
  static bool IsSystemScannerSupported();

  /**
   * @brief Checks whether static image barcode detection via DetectInImage() is
   *        supported on the current platform.
   * @return true on macOS, iOS, Android, OpenHarmony, Windows, and Linux; false on WASI.
   */
  static bool IsImageDetectionSupported();

  virtual ~BarcodeScanner();
  BarcodeScanner(const BarcodeScanner&) = delete;
  BarcodeScanner& operator=(const BarcodeScanner&) = delete;
  BarcodeScanner(BarcodeScanner&&) = delete;
  BarcodeScanner& operator=(BarcodeScanner&&) = delete;

  /**
   * @brief Presents the platform's system or modal barcode scanner UI.
   *
   * The @p callback is always invoked once on the main thread with a non-null
   * BarcodeScanSession describing the outcome (Ok, Cancelled, PermissionDenied,
   * Failed, or Unsupported).
   *
   * @param options Scanner configuration including format filter mask, gallery import,
   *                and auto-zoom preferences.
   * @param callback Completion callback invoked once on the main thread.
   * @note Platform availability:
   * - macOS: ❌ Not supported - Delivers BarcodeScanStatus::Unsupported
   * - Windows: ❌ Not supported - Delivers BarcodeScanStatus::Unsupported
   * - Linux: ❌ Not supported - Delivers BarcodeScanStatus::Unsupported
   * - Android: ✅ Prefers reflection-loaded Google Code Scanner (zero camera permission), falling back to camera capture + built-in C++ decoder on no-GMS devices
   * - iOS: ✅ Presents AVFoundation modal scanner controller (checks NSCameraUsageDescription and camera permission)
   * - OpenHarmony: ✅ Invokes @kit.ScanKit scanBarcode.startScanForResult (zero camera permission)
   */
  void ScanWithSystemUi(const BarcodeScanOptions& options,
                        std::function<void(std::shared_ptr<BarcodeScanSession>)> callback);

  /**
   * @brief Asynchronously detects barcodes in a static @p image without blocking the UI thread.
   *
   * The @p callback is always invoked once on the main thread with a non-null
   * BarcodeScanSession. Passing a null @p image delivers BarcodeScanStatus::Failed.
   *
   * @param image Source image to inspect for barcodes.
   * @param format_mask Bitwise OR of BarcodeFormat values to detect; 0 detects all supported formats.
   * @param callback Completion callback invoked once on the main thread.
   * @note Platform availability:
   * - macOS: ✅ Uses Vision VNDetectBarcodesRequest with built-in C++ codec fallback
   * - Windows: ✅ Uses built-in portable C++ barcode decoder on a background thread
   * - Linux: ✅ Uses built-in portable C++ barcode decoder on a background thread
   * - Android: ✅ Uses built-in portable C++ barcode decoder on a background thread
   * - iOS: ✅ Uses Vision VNDetectBarcodesRequest with built-in C++ codec fallback
   * - OpenHarmony: ✅ Uses @kit.ScanKit detectBarcode.decode with built-in C++ codec fallback
   */
  void DetectInImage(std::shared_ptr<Image> image,
                     uint32_t format_mask,
                     std::function<void(std::shared_ptr<BarcodeScanSession>)> callback);

  /**
   * @brief Synchronously generates a barcode image for @p content in @p format.
   *
   * @param content Text payload to encode; must be non-empty and valid for @p format.
   * @param format Target barcode symbology (must not be BarcodeFormat::Unknown).
   * @param pixel_size Requested output dimensions in pixels (width and height must be > 0).
   * @return A newly generated Image, or nullptr if parameters are invalid, @p content
   *         cannot be encoded in @p format, or generation is unsupported on this platform.
   * @note Platform availability:
   * - macOS: ✅ CoreImage CIFilter (QR, Code128, PDF417, Aztec) + built-in C++ encoder for 1D formats
   * - Windows: ✅ Built-in portable C++ encoder (QR, Code128, EAN-13, EAN-8, UPC-A, Code39, Code93, Codabar, ITF)
   * - Linux: ✅ Built-in portable C++ encoder (QR, Code128, EAN-13, EAN-8, UPC-A, Code39, Code93, Codabar, ITF)
   * - Android: ✅ Built-in portable C++ encoder (zero GMS dependency)
   * - iOS: ✅ CoreImage CIFilter (QR, Code128, PDF417, Aztec) + built-in C++ encoder for 1D formats
   * - OpenHarmony: ✅ @kit.ScanKit generateBarcode.createBarcode (off UI thread) with built-in C++ encoder fallback
   */
  std::shared_ptr<Image> GenerateBarcode(const std::string& content,
                                         BarcodeFormat format,
                                         Size pixel_size) const;

 private:
  BarcodeScanner();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
