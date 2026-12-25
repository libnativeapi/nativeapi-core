#include "../../barcode_scanner.h"
#include "../../barcode_scanner_internal.h"

namespace nativeapi {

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
  return false;
}

void BarcodeScanner::ScanWithSystemUi(
    const BarcodeScanOptions& /*options*/,
    std::function<void(std::shared_ptr<BarcodeScanSession>)> callback) {
  detail::OnceBarcodeCallback<std::shared_ptr<BarcodeScanSession>> once(std::move(callback));
  once.Complete(detail::BarcodeAccess::CreateSession(
      BarcodeScanStatus::Unsupported, "BarcodeScanner is not supported on WASI"));
}

void BarcodeScanner::DetectInImage(
    std::shared_ptr<Image> /*image*/,
    uint32_t /*format_mask*/,
    std::function<void(std::shared_ptr<BarcodeScanSession>)> callback) {
  detail::OnceBarcodeCallback<std::shared_ptr<BarcodeScanSession>> once(std::move(callback));
  once.Complete(detail::BarcodeAccess::CreateSession(
      BarcodeScanStatus::Unsupported, "BarcodeScanner image detection is not supported on WASI"));
}

std::shared_ptr<Image> BarcodeScanner::GenerateBarcode(const std::string& /*content*/,
                                                       BarcodeFormat /*format*/,
                                                       Size /*pixel_size*/) const {
  return nullptr;
}

}  // namespace nativeapi
