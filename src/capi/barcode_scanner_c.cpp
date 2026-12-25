// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "barcode_scanner_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../image.h"
#include "image_c.h"
#include "../barcode_scanner.h"

void native_barcode_scan_options_free(native_barcode_scan_options_t* value) { (void)value; }

native_barcode_format_t native_barcode_get_format(native_barcode_t barcode) {
  return nativeapi::capi::WithHandle<nativeapi::Barcode, native_barcode_format_t>(barcode, "native_barcode_get_format", static_cast<native_barcode_format_t>(NATIVE_BARCODE_FORMAT_UNKNOWN), [&](const auto& self) -> native_barcode_format_t { return to_c_barcode_format(self->GetFormat()); });
}

char* native_barcode_get_text(native_barcode_t barcode) {
  return nativeapi::capi::WithHandle<nativeapi::Barcode, char*>(barcode, "native_barcode_get_text", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetText()); });
}

char* native_barcode_get_raw_bytes_base64(native_barcode_t barcode) {
  return nativeapi::capi::WithHandle<nativeapi::Barcode, char*>(barcode, "native_barcode_get_raw_bytes_base64", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetRawBytesBase64()); });
}

native_rectangle_t native_barcode_get_bounds(native_barcode_t barcode) {
  return nativeapi::capi::WithHandle<nativeapi::Barcode, native_rectangle_t>(barcode, "native_barcode_get_bounds", native_rectangle_t{}, [&](const auto& self) -> native_rectangle_t { return to_c_rectangle(self->GetBounds()); });
}

void native_barcode_free(native_barcode_t barcode) { nativeapi::capi::Release(barcode); }
void native_barcode_list_free(native_barcode_list_t* list) { nativeapi::capi::FreeHandleList<native_barcode_list_t, native_barcode_t, &native_barcode_list_t::barcodes>(list); }
void native_barcode_list_release(native_barcode_list_t* list) { nativeapi::capi::ReleaseHandleList<native_barcode_list_t, native_barcode_t, &native_barcode_list_t::barcodes>(list); }

native_barcode_scan_status_t native_barcode_scan_session_get_status(native_barcode_scan_session_t barcode_scan_session) {
  return nativeapi::capi::WithHandle<nativeapi::BarcodeScanSession, native_barcode_scan_status_t>(barcode_scan_session, "native_barcode_scan_session_get_status", static_cast<native_barcode_scan_status_t>(NATIVE_BARCODE_SCAN_STATUS_OK), [&](const auto& self) -> native_barcode_scan_status_t { return to_c_barcode_scan_status(self->GetStatus()); });
}

char* native_barcode_scan_session_get_error_message(native_barcode_scan_session_t barcode_scan_session) {
  return nativeapi::capi::WithHandle<nativeapi::BarcodeScanSession, char*>(barcode_scan_session, "native_barcode_scan_session_get_error_message", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetErrorMessage()); });
}

native_barcode_list_t native_barcode_scan_session_get_barcodes(native_barcode_scan_session_t barcode_scan_session) {
  return nativeapi::capi::WithHandle<nativeapi::BarcodeScanSession, native_barcode_list_t>(barcode_scan_session, "native_barcode_scan_session_get_barcodes", native_barcode_list_t{}, [&](const auto& self) -> native_barcode_list_t { return nativeapi::capi::MakeSharedHandleList<native_barcode_list_t, native_barcode_t, &native_barcode_list_t::barcodes>(self->GetBarcodes()); });
}

void native_barcode_scan_session_free(native_barcode_scan_session_t barcode_scan_session) { nativeapi::capi::Release(barcode_scan_session); }

bool native_barcode_scanner_is_system_scanner_supported(void) {
  return nativeapi::capi::Call<bool>("native_barcode_scanner_is_system_scanner_supported", false, [&]() -> bool { return nativeapi::BarcodeScanner::GetInstance().IsSystemScannerSupported(); });
}

bool native_barcode_scanner_is_image_detection_supported(void) {
  return nativeapi::capi::Call<bool>("native_barcode_scanner_is_image_detection_supported", false, [&]() -> bool { return nativeapi::BarcodeScanner::GetInstance().IsImageDetectionSupported(); });
}

void native_barcode_scanner_scan_with_system_ui(native_barcode_scan_options_t options, native_barcode_scanner_scan_with_system_ui_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_barcode_scanner_scan_with_system_ui", [&]() {
    nativeapi::BarcodeScanOptions options_cpp = {};
    if (!try_to_cpp_barcode_scan_options(options, options_cpp)) {
        return;
    }
    std::function<void(std::shared_ptr<nativeapi::BarcodeScanSession>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](std::shared_ptr<nativeapi::BarcodeScanSession> arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_barcode_scan_session_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            nativeapi::HandleTable::GetInstance().Release(value->arg0); value->arg0 = 0;
            delete value;
          });
          payload->arg0 = nativeapi::HandleTable::GetInstance().Insert(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::BarcodeScanner::GetInstance().ScanWithSystemUi(options_cpp, callback_cpp);
  });
}

void native_barcode_scanner_detect_in_image(native_image_t image, unsigned int format_mask, native_barcode_scanner_detect_in_image_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_barcode_scanner_detect_in_image", [&]() {
    auto image_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(image);
    std::function<void(std::shared_ptr<nativeapi::BarcodeScanSession>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](std::shared_ptr<nativeapi::BarcodeScanSession> arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_barcode_scan_session_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            nativeapi::HandleTable::GetInstance().Release(value->arg0); value->arg0 = 0;
            delete value;
          });
          payload->arg0 = nativeapi::HandleTable::GetInstance().Insert(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::BarcodeScanner::GetInstance().DetectInImage(image_cpp, format_mask, callback_cpp);
  });
}

native_image_t native_barcode_scanner_generate_barcode(const char* content, native_barcode_format_t format, native_size_t pixel_size) {
  return nativeapi::capi::Call<native_image_t>("native_barcode_scanner_generate_barcode", 0, [&]() -> native_image_t {
    nativeapi::Size pixel_size_cpp = {};
    if (!try_to_cpp_size(pixel_size, pixel_size_cpp)) {
        return 0;
    }
    return nativeapi::capi::Insert(nativeapi::BarcodeScanner::GetInstance().GenerateBarcode(std::string(content ? content : ""), to_cpp_barcode_format(format), pixel_size_cpp));
  });
}

