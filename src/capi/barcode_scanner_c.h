// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
typedef uint64_t native_image_t;

#include "geometry_c.h"
#include "image_c.h"

#if _WIN32
#define FFI_PLUGIN_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#define FFI_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define FFI_PLUGIN_EXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  NATIVE_BARCODE_FORMAT_UNKNOWN = 0,
  NATIVE_BARCODE_FORMAT_QR_CODE = 1,
  NATIVE_BARCODE_FORMAT_AZTEC = 2,
  NATIVE_BARCODE_FORMAT_DATA_MATRIX = 4,
  NATIVE_BARCODE_FORMAT_PDF417 = 8,
  NATIVE_BARCODE_FORMAT_CODE128 = 16,
  NATIVE_BARCODE_FORMAT_CODE39 = 32,
  NATIVE_BARCODE_FORMAT_CODE93 = 64,
  NATIVE_BARCODE_FORMAT_CODABAR = 128,
  NATIVE_BARCODE_FORMAT_EAN13 = 256,
  NATIVE_BARCODE_FORMAT_EAN8 = 512,
  NATIVE_BARCODE_FORMAT_ITF = 1024,
  NATIVE_BARCODE_FORMAT_UPC_A = 2048,
  NATIVE_BARCODE_FORMAT_UPC_E = 4096,
} native_barcode_format_t;

typedef enum {
  NATIVE_BARCODE_SCAN_STATUS_OK = 0,
  NATIVE_BARCODE_SCAN_STATUS_CANCELLED = 1,
  NATIVE_BARCODE_SCAN_STATUS_PERMISSION_DENIED = 2,
  NATIVE_BARCODE_SCAN_STATUS_FAILED = 3,
  NATIVE_BARCODE_SCAN_STATUS_UNSUPPORTED = 4,
} native_barcode_scan_status_t;

/// Opaque BarcodeScanSession handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_BARCODE_SCAN_SESSION rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_barcode_scan_session_t;

/// Never refers to a live BarcodeScanSession.
#define NATIVE_INVALID_BARCODE_SCAN_SESSION ((native_barcode_scan_session_t)0)

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_barcode_scanner_scan_with_system_ui_callback_t)(native_barcode_scan_session_t arg0, native_event_delivery_t delivery, void* user_data);

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_barcode_scanner_detect_in_image_callback_t)(native_barcode_scan_session_t arg0, native_event_delivery_t delivery, void* user_data);

typedef struct {
  unsigned int format_mask;
  bool allow_gallery_import;
  bool enable_auto_zoom;
} native_barcode_scan_options_t;

/// Opaque Barcode handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_BARCODE rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_barcode_t;

/// Never refers to a live Barcode.
#define NATIVE_INVALID_BARCODE ((native_barcode_t)0)

/// Owning list of Barcode handles.
typedef struct {
  native_barcode_t* barcodes;
  long count;
} native_barcode_list_t;

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_barcode_scan_options_free(native_barcode_scan_options_t* value);

FFI_PLUGIN_EXPORT
native_barcode_format_t native_barcode_get_format(native_barcode_t barcode);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_barcode_get_text(native_barcode_t barcode);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_barcode_get_raw_bytes_base64(native_barcode_t barcode);

FFI_PLUGIN_EXPORT
native_rectangle_t native_barcode_get_bounds(native_barcode_t barcode);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_barcode_free(native_barcode_t barcode);

/// Frees the array and releases every handle it contains.
FFI_PLUGIN_EXPORT
void native_barcode_list_free(native_barcode_list_t* list);

/// Frees only the array; the caller takes over the handles.
FFI_PLUGIN_EXPORT
void native_barcode_list_release(native_barcode_list_t* list);

FFI_PLUGIN_EXPORT
native_barcode_scan_status_t native_barcode_scan_session_get_status(native_barcode_scan_session_t barcode_scan_session);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_barcode_scan_session_get_error_message(native_barcode_scan_session_t barcode_scan_session);

FFI_PLUGIN_EXPORT
native_barcode_list_t native_barcode_scan_session_get_barcodes(native_barcode_scan_session_t barcode_scan_session);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_barcode_scan_session_free(native_barcode_scan_session_t barcode_scan_session);

FFI_PLUGIN_EXPORT
bool native_barcode_scanner_is_system_scanner_supported(void);

FFI_PLUGIN_EXPORT
bool native_barcode_scanner_is_image_detection_supported(void);

FFI_PLUGIN_EXPORT
void native_barcode_scanner_scan_with_system_ui(native_barcode_scan_options_t options, native_barcode_scanner_scan_with_system_ui_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_barcode_scanner_detect_in_image(native_image_t image, unsigned int format_mask, native_barcode_scanner_detect_in_image_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

/// Caller owns the returned handle; release it with native_image_free().
FFI_PLUGIN_EXPORT
native_image_t native_barcode_scanner_generate_barcode(const char* content, native_barcode_format_t format, native_size_t pixel_size);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../barcode_scanner.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_barcode_format_t to_c_barcode_format(nativeapi::BarcodeFormat value);
inline nativeapi::BarcodeFormat to_cpp_barcode_format(native_barcode_format_t value);
inline native_barcode_scan_status_t to_c_barcode_scan_status(nativeapi::BarcodeScanStatus value);
inline nativeapi::BarcodeScanStatus to_cpp_barcode_scan_status(native_barcode_scan_status_t value);
inline native_barcode_scan_options_t to_c_barcode_scan_options(const nativeapi::BarcodeScanOptions& value);
inline nativeapi::BarcodeScanOptions to_cpp_barcode_scan_options(const native_barcode_scan_options_t& value);

inline native_barcode_format_t to_c_barcode_format(nativeapi::BarcodeFormat value) {
  switch (value) {
    case nativeapi::BarcodeFormat::Unknown:
      return NATIVE_BARCODE_FORMAT_UNKNOWN;
    case nativeapi::BarcodeFormat::QrCode:
      return NATIVE_BARCODE_FORMAT_QR_CODE;
    case nativeapi::BarcodeFormat::Aztec:
      return NATIVE_BARCODE_FORMAT_AZTEC;
    case nativeapi::BarcodeFormat::DataMatrix:
      return NATIVE_BARCODE_FORMAT_DATA_MATRIX;
    case nativeapi::BarcodeFormat::Pdf417:
      return NATIVE_BARCODE_FORMAT_PDF417;
    case nativeapi::BarcodeFormat::Code128:
      return NATIVE_BARCODE_FORMAT_CODE128;
    case nativeapi::BarcodeFormat::Code39:
      return NATIVE_BARCODE_FORMAT_CODE39;
    case nativeapi::BarcodeFormat::Code93:
      return NATIVE_BARCODE_FORMAT_CODE93;
    case nativeapi::BarcodeFormat::Codabar:
      return NATIVE_BARCODE_FORMAT_CODABAR;
    case nativeapi::BarcodeFormat::Ean13:
      return NATIVE_BARCODE_FORMAT_EAN13;
    case nativeapi::BarcodeFormat::Ean8:
      return NATIVE_BARCODE_FORMAT_EAN8;
    case nativeapi::BarcodeFormat::Itf:
      return NATIVE_BARCODE_FORMAT_ITF;
    case nativeapi::BarcodeFormat::UpcA:
      return NATIVE_BARCODE_FORMAT_UPC_A;
    case nativeapi::BarcodeFormat::UpcE:
      return NATIVE_BARCODE_FORMAT_UPC_E;
    default:
      return static_cast<native_barcode_format_t>(value);
  }
}

inline nativeapi::BarcodeFormat to_cpp_barcode_format(native_barcode_format_t value) {
  switch (value) {
    case NATIVE_BARCODE_FORMAT_UNKNOWN:
      return nativeapi::BarcodeFormat::Unknown;
    case NATIVE_BARCODE_FORMAT_QR_CODE:
      return nativeapi::BarcodeFormat::QrCode;
    case NATIVE_BARCODE_FORMAT_AZTEC:
      return nativeapi::BarcodeFormat::Aztec;
    case NATIVE_BARCODE_FORMAT_DATA_MATRIX:
      return nativeapi::BarcodeFormat::DataMatrix;
    case NATIVE_BARCODE_FORMAT_PDF417:
      return nativeapi::BarcodeFormat::Pdf417;
    case NATIVE_BARCODE_FORMAT_CODE128:
      return nativeapi::BarcodeFormat::Code128;
    case NATIVE_BARCODE_FORMAT_CODE39:
      return nativeapi::BarcodeFormat::Code39;
    case NATIVE_BARCODE_FORMAT_CODE93:
      return nativeapi::BarcodeFormat::Code93;
    case NATIVE_BARCODE_FORMAT_CODABAR:
      return nativeapi::BarcodeFormat::Codabar;
    case NATIVE_BARCODE_FORMAT_EAN13:
      return nativeapi::BarcodeFormat::Ean13;
    case NATIVE_BARCODE_FORMAT_EAN8:
      return nativeapi::BarcodeFormat::Ean8;
    case NATIVE_BARCODE_FORMAT_ITF:
      return nativeapi::BarcodeFormat::Itf;
    case NATIVE_BARCODE_FORMAT_UPC_A:
      return nativeapi::BarcodeFormat::UpcA;
    case NATIVE_BARCODE_FORMAT_UPC_E:
      return nativeapi::BarcodeFormat::UpcE;
    default:
      return static_cast<nativeapi::BarcodeFormat>(value);
  }
}

inline native_barcode_scan_status_t to_c_barcode_scan_status(nativeapi::BarcodeScanStatus value) {
  switch (value) {
    case nativeapi::BarcodeScanStatus::Ok:
      return NATIVE_BARCODE_SCAN_STATUS_OK;
    case nativeapi::BarcodeScanStatus::Cancelled:
      return NATIVE_BARCODE_SCAN_STATUS_CANCELLED;
    case nativeapi::BarcodeScanStatus::PermissionDenied:
      return NATIVE_BARCODE_SCAN_STATUS_PERMISSION_DENIED;
    case nativeapi::BarcodeScanStatus::Failed:
      return NATIVE_BARCODE_SCAN_STATUS_FAILED;
    case nativeapi::BarcodeScanStatus::Unsupported:
      return NATIVE_BARCODE_SCAN_STATUS_UNSUPPORTED;
    default:
      return NATIVE_BARCODE_SCAN_STATUS_OK;
  }
}

inline nativeapi::BarcodeScanStatus to_cpp_barcode_scan_status(native_barcode_scan_status_t value) {
  switch (value) {
    case NATIVE_BARCODE_SCAN_STATUS_OK:
      return nativeapi::BarcodeScanStatus::Ok;
    case NATIVE_BARCODE_SCAN_STATUS_CANCELLED:
      return nativeapi::BarcodeScanStatus::Cancelled;
    case NATIVE_BARCODE_SCAN_STATUS_PERMISSION_DENIED:
      return nativeapi::BarcodeScanStatus::PermissionDenied;
    case NATIVE_BARCODE_SCAN_STATUS_FAILED:
      return nativeapi::BarcodeScanStatus::Failed;
    case NATIVE_BARCODE_SCAN_STATUS_UNSUPPORTED:
      return nativeapi::BarcodeScanStatus::Unsupported;
    default:
      return static_cast<nativeapi::BarcodeScanStatus>(value);
  }
}

inline native_barcode_scan_options_t to_c_barcode_scan_options(const nativeapi::BarcodeScanOptions& value) {
  native_barcode_scan_options_t result = {};
  result.format_mask = value.format_mask;
  result.allow_gallery_import = value.allow_gallery_import;
  result.enable_auto_zoom = value.enable_auto_zoom;
  return result;
}

inline bool try_to_cpp_barcode_scan_options(const native_barcode_scan_options_t& value, nativeapi::BarcodeScanOptions& result) {
  result = {};
  result.format_mask = value.format_mask;
  result.allow_gallery_import = value.allow_gallery_import;
  result.enable_auto_zoom = value.enable_auto_zoom;
  return true;
}

inline nativeapi::BarcodeScanOptions to_cpp_barcode_scan_options(const native_barcode_scan_options_t& value) {
  nativeapi::BarcodeScanOptions result = {};
  (void)try_to_cpp_barcode_scan_options(value, result);
  return result;
}

#endif  // __cplusplus
