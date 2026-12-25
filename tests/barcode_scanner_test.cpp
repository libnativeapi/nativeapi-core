#include "../src/barcode_scanner.h"
#include "../src/barcode_scanner_internal.h"
#include "../src/capi/barcode_scanner_c.h"
#include "../src/capi/image_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/foundation/handle_table.h"
#include "../src/foundation/id_allocator.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace nativeapi;

int g_checks = 0;

void Check(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << std::endl;
    std::exit(1);
  }
  ++g_checks;
}

class FakeMainThread {
 public:
  FakeMainThread() : main_id_(std::this_thread::get_id()) {
    SetMainThreadDispatcher(
        [this](std::function<void()> fn) {
          std::lock_guard<std::mutex> lock(mutex_);
          queue_.push_back(std::move(fn));
          return true;
        },
        [this]() { return std::this_thread::get_id() == main_id_; });
  }

  ~FakeMainThread() { SetMainThreadDispatcher(nullptr, nullptr); }

  size_t Drain() {
    size_t ran = 0;
    while (true) {
      std::deque<std::function<void()>> batch;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty()) break;
        batch.swap(queue_);
      }
      for (auto& fn : batch) {
        if (fn) {
          fn();
          ++ran;
        }
      }
    }
    return ran;
  }

  bool WaitAndDrain(const std::atomic<bool>& flag, int timeout_ms = 5000) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (!flag.load(std::memory_order_acquire)) {
      Drain();
      if (flag.load(std::memory_order_acquire)) return true;
      if (std::chrono::steady_clock::now() >= deadline) return false;
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    Drain();
    return true;
  }

 private:
  std::thread::id main_id_;
  mutable std::mutex mutex_;
  std::deque<std::function<void()>> queue_;
};

void TestIdTypeTags49And50() {
  static_assert(IdTypeTag<Barcode>::value == 49, "Barcode IdTypeTag must be slot 49");
  static_assert(IdTypeTag<BarcodeScanSession>::value == 50,
                "BarcodeScanSession IdTypeTag must be slot 50");
  Check(IdTypeTag<Barcode>::value == 49u, "IdTypeTag<Barcode> == 49");
  Check(IdTypeTag<BarcodeScanSession>::value == 50u, "IdTypeTag<BarcodeScanSession> == 50");

  auto bc = detail::BarcodeAccess::CreateBarcode(BarcodeFormat::QrCode, "hello",
                                                 detail::EncodeBase64("hello"), {1, 2, 30, 40});
  auto sess = detail::BarcodeAccess::CreateSession(BarcodeScanStatus::Ok, {}, {bc});

  const HandleValue h_bc = HandleTable::GetInstance().Insert(bc);
  const HandleValue h_sess = HandleTable::GetInstance().Insert(sess);
  Check(h_bc != kInvalidHandle && h_sess != kInvalidHandle, "Handles insert cleanly");
  Check(HandleTable::GetInstance().GetTypeTag(h_bc) == 49u, "Barcode handle tag is 49");
  Check(HandleTable::GetInstance().GetTypeTag(h_sess) == 50u,
        "BarcodeScanSession handle tag is 50");
  Check(HandleTable::GetInstance().Resolve<Barcode>(h_sess) == nullptr,
        "Type-confused Barcode resolve rejected");
  Check(HandleTable::GetInstance().Resolve<BarcodeScanSession>(h_bc) == nullptr,
        "Type-confused BarcodeScanSession resolve rejected");
  Check(HandleTable::GetInstance().Release(h_bc), "Release Barcode handle");
  Check(HandleTable::GetInstance().Release(h_sess), "Release BarcodeScanSession handle");
}

void TestPortableCodecRoundTrips() {
  // QR Code V1 (short ASCII)
  {
    detail::GrayscaleImage img;
    const std::string payload = "https://libnativeapi.dev";
    Check(detail::EncodeBarcodeBitmap(payload, BarcodeFormat::QrCode, {256, 256}, img),
          "Encode QR ASCII");
    auto decoded = detail::DecodeBarcodesFromGrayscale(img, 0);
    Check(decoded.size() == 1, "Decode QR ASCII finds 1 barcode");
    Check(decoded[0].format == BarcodeFormat::QrCode, "Decode QR ASCII format");
    Check(decoded[0].text == payload, "Decode QR ASCII exact text");
    Check(decoded[0].bounds.width > 50.0 && decoded[0].bounds.height > 50.0,
          "Decode QR ASCII valid bounds");
  }

  // QR Code UTF-8 (Chinese + emoji/punctuation)
  {
    detail::GrayscaleImage img;
    const std::string payload = "你好，libnativeapi 扫码测试 #165!";
    Check(detail::EncodeBarcodeBitmap(payload, BarcodeFormat::QrCode, {320, 320}, img),
          "Encode QR UTF-8");
    auto decoded = detail::DecodeBarcodesFromGrayscale(
        img, static_cast<uint32_t>(BarcodeFormat::QrCode));
    Check(decoded.size() == 1 && decoded[0].text == payload, "Decode QR UTF-8 exact text");
  }

  // QR Code Version 7+ (multi-block Reed-Solomon + version info bits)
  {
    detail::GrayscaleImage img;
    const std::string payload(130, 'A');
    Check(detail::EncodeBarcodeBitmap(payload, BarcodeFormat::QrCode, {420, 420}, img),
          "Encode QR V7+ multi-block");
    auto decoded = detail::DecodeBarcodesFromGrayscale(img, 0);
    Check(decoded.size() == 1 && decoded[0].text == payload,
          "Decode QR V7+ multi-block exact text");
  }

  // Code 128 (Code B alphanumeric)
  {
    detail::GrayscaleImage img;
    const std::string payload = "NativeAPI-165";
    Check(detail::EncodeBarcodeBitmap(payload, BarcodeFormat::Code128, {440, 140}, img),
          "Encode Code128B");
    auto decoded = detail::DecodeBarcodesFromGrayscale(img, 0);
    Check(decoded.size() == 1 && decoded[0].format == BarcodeFormat::Code128 &&
              decoded[0].text == payload,
          "Decode Code128B exact text");
  }

  // Code 128 (Code C numeric pairs)
  {
    detail::GrayscaleImage img;
    const std::string payload = "202612259988";
    Check(detail::EncodeBarcodeBitmap(payload, BarcodeFormat::Code128, {400, 140}, img),
          "Encode Code128C");
    auto decoded = detail::DecodeBarcodesFromGrayscale(
        img, static_cast<uint32_t>(BarcodeFormat::Code128));
    Check(decoded.size() == 1 && decoded[0].text == payload, "Decode Code128C exact text");
  }

  // EAN-13 (12 digits -> auto check digit, and 13 digits)
  {
    detail::GrayscaleImage img;
    Check(detail::EncodeBarcodeBitmap("4006381333931", BarcodeFormat::Ean13, {360, 160}, img),
          "Encode EAN-13 (13 digits)");
    auto decoded = detail::DecodeBarcodesFromGrayscale(img, 0);
    Check(decoded.size() == 1 && decoded[0].format == BarcodeFormat::Ean13 &&
              decoded[0].text == "4006381333931",
          "Decode EAN-13 exact text");

    detail::GrayscaleImage img12;
    Check(detail::EncodeBarcodeBitmap("590123412345", BarcodeFormat::Ean13, {360, 160}, img12),
          "Encode EAN-13 (12 digits auto-checksum)");
    auto decoded12 = detail::DecodeBarcodesFromGrayscale(img12, 0);
    Check(decoded12.size() == 1 && decoded12[0].text == "5901234123457",
          "Decode EAN-13 auto-checksum produces 5901234123457");
  }

  // UPC-A
  {
    detail::GrayscaleImage img;
    Check(detail::EncodeBarcodeBitmap("036000291452", BarcodeFormat::UpcA, {360, 160}, img),
          "Encode UPC-A");
    auto decoded =
        detail::DecodeBarcodesFromGrayscale(img, static_cast<uint32_t>(BarcodeFormat::UpcA));
    Check(decoded.size() == 1 && decoded[0].format == BarcodeFormat::UpcA &&
              decoded[0].text == "036000291452",
          "Decode UPC-A exact text");
  }

  // EAN-8
  {
    detail::GrayscaleImage img;
    Check(detail::EncodeBarcodeBitmap("96385074", BarcodeFormat::Ean8, {320, 140}, img),
          "Encode EAN-8");
    auto decoded =
        detail::DecodeBarcodesFromGrayscale(img, static_cast<uint32_t>(BarcodeFormat::Ean8));
    Check(decoded.size() == 1 && decoded[0].format == BarcodeFormat::Ean8 &&
              decoded[0].text == "96385074",
          "Decode EAN-8 exact text");
  }

  // Code 39, ITF, Codabar
  {
    detail::GrayscaleImage img;
    Check(detail::EncodeBarcodeBitmap("NATIVE-39", BarcodeFormat::Code39, {480, 140}, img),
          "Encode Code39");
    auto decoded =
        detail::DecodeBarcodesFromGrayscale(img, static_cast<uint32_t>(BarcodeFormat::Code39));
    Check(decoded.size() == 1 && decoded[0].text == "NATIVE-39", "Decode Code39 exact text");
  }
  {
    detail::GrayscaleImage img;
    Check(detail::EncodeBarcodeBitmap("1234567890", BarcodeFormat::Itf, {420, 140}, img),
          "Encode ITF");
    auto decoded =
        detail::DecodeBarcodesFromGrayscale(img, static_cast<uint32_t>(BarcodeFormat::Itf));
    Check(decoded.size() == 1 && decoded[0].text == "1234567890", "Decode ITF exact text");
  }
  {
    detail::GrayscaleImage img;
    Check(detail::EncodeBarcodeBitmap("12345-67", BarcodeFormat::Codabar, {440, 140}, img),
          "Encode Codabar");
    auto decoded =
        detail::DecodeBarcodesFromGrayscale(img, static_cast<uint32_t>(BarcodeFormat::Codabar));
    Check(decoded.size() == 1 && decoded[0].text == "12345-67", "Decode Codabar exact text");
  }

  // Mask exclusion + invalid input checks
  {
    detail::GrayscaleImage qr;
    Check(detail::EncodeBarcodeBitmap("mask-test", BarcodeFormat::QrCode, {220, 220}, qr),
          "Encode QR for mask test");
    auto filtered =
        detail::DecodeBarcodesFromGrayscale(qr, static_cast<uint32_t>(BarcodeFormat::Code128));
    Check(filtered.empty(), "Format mask excludes mismatched symbology");

    detail::GrayscaleImage bad;
    Check(!detail::EncodeBarcodeBitmap("", BarcodeFormat::QrCode, {200, 200}, bad),
          "Empty content rejected");
    Check(!detail::EncodeBarcodeBitmap("abc", BarcodeFormat::QrCode, {0, 200}, bad),
          "Zero width rejected");
    Check(!detail::EncodeBarcodeBitmap("4006381333930", BarcodeFormat::Ean13, {300, 120}, bad),
          "Invalid EAN-13 check digit rejected");
  }
}

void TestPlatformMappingsAndOnceCallback() {
  static constexpr BarcodeFormat kFormats[] = {
      BarcodeFormat::QrCode,  BarcodeFormat::Aztec,   BarcodeFormat::DataMatrix,
      BarcodeFormat::Pdf417,  BarcodeFormat::Code128, BarcodeFormat::Code39,
      BarcodeFormat::Code93,  BarcodeFormat::Codabar, BarcodeFormat::Ean13,
      BarcodeFormat::Ean8,    BarcodeFormat::Itf,     BarcodeFormat::UpcA,
      BarcodeFormat::UpcE,
  };
  Check(detail::MapAndroidGmsFormatMask(0) == 0, "Android GMS mask 0 -> ALL");
  for (BarcodeFormat fmt : kFormats) {
    const int32_t gms = detail::MapAndroidGmsFormatMask(static_cast<uint32_t>(fmt));
    Check(gms > 0 && detail::FromAndroidGmsFormat(gms) == fmt,
          "Android GMS format round-trip");
    const int32_t ohos = detail::ToOhosScanType(fmt);
    Check(ohos > 0 && detail::FromOhosScanType(ohos) == fmt,
          "OHOS ScanKit format round-trip");
  }
  const auto all_ohos = detail::MapOhosScanTypes(0);
  Check(all_ohos.size() == 1 && all_ohos[0] == 1001, "OHOS mask 0 -> ALL (1001)");

  FakeMainThread main_thread;
  std::atomic<int> calls{0};
  detail::OnceBarcodeCallback<int> once([&calls](int) { calls.fetch_add(1); });
  once.Complete(1);
  once.Complete(2);
  once.Complete(3);
  main_thread.Drain();
  Check(calls.load() == 1, "OnceBarcodeCallback invokes exactly once");
}

void TestHostBarcodeScannerApi() {
  FakeMainThread main_thread;
  auto& scanner = BarcodeScanner::GetInstance();

  Check(!BarcodeScanner::IsSystemScannerSupported(),
        "Desktop IsSystemScannerSupported() == false");
  Check(BarcodeScanner::IsImageDetectionSupported(),
        "Host IsImageDetectionSupported() == true");

  // ScanWithSystemUi -> Unsupported
  {
    std::atomic<bool> done{false};
    std::shared_ptr<BarcodeScanSession> got;
    BarcodeScanOptions opts;
    scanner.ScanWithSystemUi(opts, [&](std::shared_ptr<BarcodeScanSession> session) {
      got = std::move(session);
      done.store(true, std::memory_order_release);
    });
    Check(main_thread.WaitAndDrain(done), "ScanWithSystemUi callback delivered");
    Check(got && got->GetStatus() == BarcodeScanStatus::Unsupported,
          "ScanWithSystemUi returns Unsupported on desktop");
  }

  // DetectInImage(nullptr) -> Failed
  {
    std::atomic<bool> done{false};
    std::shared_ptr<BarcodeScanSession> got;
    scanner.DetectInImage(nullptr, 0, [&](std::shared_ptr<BarcodeScanSession> session) {
      got = std::move(session);
      done.store(true, std::memory_order_release);
    });
    Check(main_thread.WaitAndDrain(done), "DetectInImage(nullptr) callback delivered");
    Check(got && got->GetStatus() == BarcodeScanStatus::Failed,
          "DetectInImage(nullptr) returns Failed");
  }

  // Invalid GenerateBarcode inputs -> nullptr
  Check(scanner.GenerateBarcode("", BarcodeFormat::QrCode, {256, 256}) == nullptr,
        "GenerateBarcode empty content returns nullptr");
  Check(scanner.GenerateBarcode("hello", BarcodeFormat::Unknown, {256, 256}) == nullptr,
        "GenerateBarcode Unknown format returns nullptr");
  Check(scanner.GenerateBarcode("hello", BarcodeFormat::QrCode, {0, 256}) == nullptr,
        "GenerateBarcode zero width returns nullptr");

  // End-to-end GenerateBarcode -> DetectInImage round-trips (DoD requirement!)
  auto verify_roundtrip = [&](const std::string& content, BarcodeFormat format, Size size,
                              uint32_t detect_mask, const std::string& label) {
    auto img = scanner.GenerateBarcode(content, format, size);
    Check(img != nullptr, label + ": GenerateBarcode returned non-null Image");
    const Size actual = img->GetSize();
    Check(actual.width > 0 && actual.height > 0, label + ": Image has valid dimensions");

    std::atomic<bool> done{false};
    std::shared_ptr<BarcodeScanSession> session;
    scanner.DetectInImage(img, detect_mask, [&](std::shared_ptr<BarcodeScanSession> s) {
      session = std::move(s);
      done.store(true, std::memory_order_release);
    });
    Check(main_thread.WaitAndDrain(done), label + ": DetectInImage callback fired");
    Check(session && session->GetStatus() == BarcodeScanStatus::Ok, label + ": status == Ok");
    const auto codes = session->GetBarcodes();
    Check(!codes.empty(), label + ": detected at least 1 barcode");
    Check(codes[0]->GetFormat() == format, label + ": format matches");
    Check(codes[0]->GetText() == content, label + ": text matches exactly (" + codes[0]->GetText() + ")");
    Check(!codes[0]->GetRawBytesBase64().empty(), label + ": raw_bytes_base64 non-empty");
    const auto b = codes[0]->GetBounds();
    Check(b.width > 0.0 && b.height > 0.0, label + ": bounds non-empty");
  };

  verify_roundtrip("https://github.com/libnativeapi/nativeapi/issues/165", BarcodeFormat::QrCode,
                   {300, 300}, 0, "E2E QR");
  verify_roundtrip("NATIVEAPI-165", BarcodeFormat::Code128, {440, 150}, 0, "E2E Code128");
  verify_roundtrip("4006381333931", BarcodeFormat::Ean13, {400, 160}, 0, "E2E EAN-13");

#ifdef __APPLE__
  // CoreImage-backed 2D formats on macOS verified through Apple Vision.
  verify_roundtrip("PDF417-NATIVEAPI-165", BarcodeFormat::Pdf417, {440, 180},
                   static_cast<uint32_t>(BarcodeFormat::Pdf417), "E2E PDF417 (macOS CoreImage+Vision)");
  verify_roundtrip("AZTEC-165", BarcodeFormat::Aztec, {300, 300},
                   static_cast<uint32_t>(BarcodeFormat::Aztec), "E2E Aztec (macOS CoreImage+Vision)");

  // Cross-verify our pure-C++ QR encoder output against Apple Vision!
  {
    detail::GrayscaleImage gray;
    const std::string payload = "Portable C++ QR -> Apple Vision ISO 18004 verification #165";
    Check(detail::EncodeBarcodeBitmap(payload, BarcodeFormat::QrCode, {320, 320}, gray),
          "Portable QR encode for Vision cross-check");
    const std::string uri = detail::EncodeGrayscaleBitmapToPngDataUri(gray);
    auto img = Image::FromBase64(uri);
    Check(img != nullptr, "Image::FromBase64 loads portable PNG");
    std::atomic<bool> done{false};
    std::shared_ptr<BarcodeScanSession> session;
    scanner.DetectInImage(img, static_cast<uint32_t>(BarcodeFormat::QrCode),
                          [&](std::shared_ptr<BarcodeScanSession> s) {
                            session = std::move(s);
                            done.store(true, std::memory_order_release);
                          });
    Check(main_thread.WaitAndDrain(done), "Vision cross-check callback fired");
    Check(session && session->GetStatus() == BarcodeScanStatus::Ok &&
              !session->GetBarcodes().empty() && session->GetBarcodes()[0]->GetText() == payload,
          "Apple Vision decoded pure-C++ generated QR code 100%");
  }
#endif
}

struct CAbiContext {
  std::atomic<bool> done{false};
  std::atomic<bool> released{false};
  native_barcode_scan_status_t status = NATIVE_BARCODE_SCAN_STATUS_FAILED;
  native_barcode_format_t format = NATIVE_BARCODE_FORMAT_UNKNOWN;
  std::string text;
};

void CAbiDetectCallback(native_barcode_scan_session_t session,
                        native_event_delivery_t delivery,
                        void* user_data) {
  auto* ctx = static_cast<CAbiContext*>(user_data);
  if (ctx && session != NATIVE_INVALID_BARCODE_SCAN_SESSION) {
    ctx->status = native_barcode_scan_session_get_status(session);
    native_barcode_list_t list = native_barcode_scan_session_get_barcodes(session);
    if (list.count > 0 && list.barcodes && list.barcodes[0] != NATIVE_INVALID_BARCODE) {
      ctx->format = native_barcode_get_format(list.barcodes[0]);
      char* str = native_barcode_get_text(list.barcodes[0]);
      if (str) {
        ctx->text = str;
        free_c_str(str);
      }
    }
    native_barcode_list_free(&list);
  }
  native_event_delivery_complete(delivery, true);
  if (ctx) {
    ctx->done.store(true, std::memory_order_release);
  }
}

void CAbiReleaseUserData(void* user_data) {
  auto* ctx = static_cast<CAbiContext*>(user_data);
  if (ctx) {
    ctx->released.store(true, std::memory_order_release);
  }
}

void TestCAbiRoundTrip() {
  FakeMainThread main_thread;
  Check(!native_barcode_scanner_is_system_scanner_supported(),
        "C ABI is_system_scanner_supported == false");
  Check(native_barcode_scanner_is_image_detection_supported(),
        "C ABI is_image_detection_supported == true");

  native_size_t sz{280.0, 280.0};
  native_image_t img =
      native_barcode_scanner_generate_barcode("CABI-QR-165", NATIVE_BARCODE_FORMAT_QR_CODE, sz);
  Check(img != NATIVE_INVALID_IMAGE, "C ABI generate_barcode succeeded");

  CAbiContext ctx;
  native_barcode_scanner_detect_in_image(img, NATIVE_BARCODE_FORMAT_QR_CODE, &CAbiDetectCallback,
                                         &ctx, &CAbiReleaseUserData);
  Check(main_thread.WaitAndDrain(ctx.done), "C ABI detect_in_image callback fired");
  Check(main_thread.WaitAndDrain(ctx.released), "C ABI user_data released");
  Check(ctx.status == NATIVE_BARCODE_SCAN_STATUS_OK, "C ABI status == OK");
  Check(ctx.format == NATIVE_BARCODE_FORMAT_QR_CODE, "C ABI format == QR_CODE");
  Check(ctx.text == "CABI-QR-165", "C ABI text == CABI-QR-165");
  native_image_free(img);
}

}  // namespace

int main() {
  TestIdTypeTags49And50();
  TestPortableCodecRoundTrips();
  TestPlatformMappingsAndOnceCallback();
  TestHostBarcodeScannerApi();
  TestCAbiRoundTrip();
  std::cout << "PASS: barcode_scanner_test (" << g_checks << " checks)" << std::endl;
  return 0;
}
