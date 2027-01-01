#include <multimedia/image_framework/image/pixelmap_native.h>
#include <napi/native_api.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../barcode_scanner.h"
#include "../../barcode_scanner_internal.h"
#include "../../foundation/log.h"
#include "ohos_image.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace nativeapi {
namespace {

using detail::BarcodeAccess;
using detail::EncodeBase64;
using detail::FormatMatchesMask;
using detail::FromOhosScanType;
using detail::GrayscaleImage;
using detail::MapOhosScanTypes;
using detail::OnceBarcodeCallback;
using detail::ToOhosScanType;

// @kit.ScanKit user cancellation error code.
constexpr int32_t kOhosScanCancelledError = 1000500002;

bool LoadScanKitSubmodule(napi_env env,
                          const char* export_name,
                          const char* fallback_module,
                          napi_value& out_obj) {
  out_obj = nullptr;
  napi_value kit = nullptr;
  if (ohos::js::Module(env, "@kit.ScanKit", kit) && kit &&
      ohos::js::Property(env, kit, export_name, out_obj) && out_obj) {
    napi_valuetype type = napi_undefined;
    if (napi_typeof(env, out_obj, &type) == napi_ok &&
        (type == napi_object || type == napi_function)) {
      return true;
    }
    ohos::js::ClearException(env);
  }
  out_obj = nullptr;
  return ohos::js::Module(env, fallback_module, out_obj) && out_obj != nullptr;
}

napi_value CreateInt32Array(napi_env env, const std::vector<int32_t>& values) {
  napi_value arr = nullptr;
  if (napi_create_array_with_length(env, values.size(), &arr) != napi_ok || !arr) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  for (size_t i = 0; i < values.size(); ++i) {
    napi_value item = nullptr;
    if (napi_create_int32(env, values[i], &item) != napi_ok || !item ||
        napi_set_element(env, arr, static_cast<uint32_t>(i), item) != napi_ok) {
      ohos::js::ClearException(env);
      return nullptr;
    }
  }
  return arr;
}

napi_value BuildOhosScanOptions(napi_env env, uint32_t format_mask, bool allow_album) {
  napi_value opts = nullptr;
  if (napi_create_object(env, &opts) != napi_ok || !opts) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  const auto scan_types = MapOhosScanTypes(format_mask);
  napi_value types_arr = CreateInt32Array(env, scan_types);
  if (types_arr) {
    napi_set_named_property(env, opts, "scanTypes", types_arr);
  }
  napi_value multi_mode = nullptr;
  if (napi_get_boolean(env, false, &multi_mode) == napi_ok && multi_mode) {
    napi_set_named_property(env, opts, "enableMultiMode", multi_mode);
  }
  napi_value album = nullptr;
  if (napi_get_boolean(env, allow_album, &album) == napi_ok && album) {
    napi_set_named_property(env, opts, "enableAlbum", album);
  }
  ohos::js::ClearException(env);
  return opts;
}

std::shared_ptr<Barcode> ParseScanResultObject(napi_env env,
                                               napi_value obj,
                                               uint32_t format_mask) {
  if (!env || !obj) return nullptr;
  int32_t scan_type = 0;
  ohos::js::Int32Property(env, obj, "scanType", scan_type);
  BarcodeFormat fmt = FromOhosScanType(scan_type);
  if (format_mask != 0 && fmt != BarcodeFormat::Unknown && !FormatMatchesMask(fmt, format_mask)) {
    return nullptr;
  }

  std::string text = ohos::js::StringProperty(env, obj, "originalValue");
  std::string raw_b64 = text.empty() ? std::string() : EncodeBase64(text);

  Rectangle bounds{0.0, 0.0, 0.0, 0.0};
  napi_value rect_val = nullptr;
  if (ohos::js::Property(env, obj, "scanCodeRect", rect_val) && rect_val) {
    double left = 0.0, top = 0.0, right = 0.0, bottom = 0.0;
    if (ohos::js::DoubleProperty(env, rect_val, "left", left) &&
        ohos::js::DoubleProperty(env, rect_val, "top", top) &&
        ohos::js::DoubleProperty(env, rect_val, "right", right) &&
        ohos::js::DoubleProperty(env, rect_val, "bottom", bottom)) {
      bounds = {left, top, std::max(0.0, right - left), std::max(0.0, bottom - top)};
    }
  }

  return BarcodeAccess::CreateBarcode(fmt, std::move(text), std::move(raw_b64), bounds);
}

bool ExtractGrayscaleFromPixelmap(OH_PixelmapNative* pixels, GrayscaleImage& out_img) {
  if (!pixels) return false;
  OH_Pixelmap_ImageInfo* info = nullptr;
  if (OH_PixelmapImageInfo_Create(&info) != IMAGE_SUCCESS || !info) {
    return false;
  }
  uint32_t w = 0, h = 0;
  const bool got_info = OH_PixelmapNative_GetImageInfo(pixels, info) == IMAGE_SUCCESS &&
                        OH_PixelmapImageInfo_GetWidth(info, &w) == IMAGE_SUCCESS &&
                        OH_PixelmapImageInfo_GetHeight(info, &h) == IMAGE_SUCCESS && w > 0 &&
                        h > 0 && w <= 8192 && h <= 8192;
  OH_PixelmapImageInfo_Release(info);
  if (!got_info) return false;

  const size_t byte_len = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
  std::vector<uint8_t> rgba(byte_len);
  size_t read_len = byte_len;
  if (OH_PixelmapNative_ReadPixels(pixels, rgba.data(), &read_len) != IMAGE_SUCCESS) {
    return false;
  }

  out_img.width = static_cast<int>(w);
  out_img.height = static_cast<int>(h);
  out_img.pixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
  for (size_t i = 0; i < static_cast<size_t>(w) * static_cast<size_t>(h); ++i) {
    const uint8_t r = rgba[i * 4 + 0];
    const uint8_t g = rgba[i * 4 + 1];
    const uint8_t b = rgba[i * 4 + 2];
    const uint8_t a = rgba[i * 4 + 3];
    const uint32_t lum = (77u * r + 150u * g + 29u * b) >> 8;
    out_img.pixels[i] = static_cast<uint8_t>((lum * a + 255u * (255u - a)) / 255u);
  }
  return true;
}

void RunPortableFallbackDecode(GrayscaleImage gray,
                               uint32_t format_mask,
                               OnceBarcodeCallback<std::shared_ptr<BarcodeScanSession>> once) {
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

std::string MakeTempImagePath() {
  static std::atomic<uint64_t> counter{0};
  const uint64_t seq = ++counter;
  return "/data/storage/el2/base/temp/nativeapi_barcode_" + std::to_string(getpid()) + "_" +
         std::to_string(seq) + ".png";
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
  return ohos::IsInitialized();
}

bool BarcodeScanner::IsImageDetectionSupported() {
  return true;
}

void BarcodeScanner::ScanWithSystemUi(
    const BarcodeScanOptions& options,
    std::function<void(std::shared_ptr<BarcodeScanSession>)> callback) {
  OnceBarcodeCallback<std::shared_ptr<BarcodeScanSession>> once(std::move(callback));
  if (!ohos::IsInitialized()) {
    once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Unsupported,
                                               "OpenHarmony runtime is not initialized"));
    return;
  }

  const bool dispatched = ohos::WithContext([options, once](napi_env env, napi_value context) {
    napi_value scan_barcode = nullptr;
    if (!LoadScanKitSubmodule(env, "scanBarcode", "@ohos.hms.core.scan.scanBarcode",
                              scan_barcode)) {
      once.Complete(BarcodeAccess::CreateSession(
          BarcodeScanStatus::Unsupported, "@kit.ScanKit scanBarcode module is unavailable"));
      return;
    }

    napi_value scan_opts =
        BuildOhosScanOptions(env, options.format_mask, options.allow_gallery_import);
    napi_value promise = nullptr;
    std::vector<napi_value> args = {context};
    if (scan_opts) {
      args.push_back(scan_opts);
    }
    if (!ohos::js::Call(env, scan_barcode, "startScanForResult", args, promise) || !promise) {
      once.Complete(BarcodeAccess::CreateSession(
          BarcodeScanStatus::Failed, "scanBarcode.startScanForResult invocation failed"));
      return;
    }

    const uint32_t mask = options.format_mask;
    if (!ohos::AttachPromiseCallbacks(
            env, promise,
            [mask, once](napi_env res_env, napi_value result) {
              std::vector<std::shared_ptr<Barcode>> barcodes;
              if (auto bc = ParseScanResultObject(res_env, result, mask)) {
                barcodes.push_back(std::move(bc));
              }
              once.Complete(
                  BarcodeAccess::CreateSession(BarcodeScanStatus::Ok, {}, std::move(barcodes)));
            },
            [once](napi_env err_env, napi_value err) {
              int32_t code = 0;
              const bool has_code = ohos::js::ErrorCode(err_env, err, code);
              const std::string msg = ohos::js::ErrorMessage(err_env, err);
              if (has_code && code == kOhosScanCancelledError) {
                once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Cancelled));
              } else {
                once.Complete(BarcodeAccess::CreateSession(
                    BarcodeScanStatus::Failed,
                    msg.empty() ? "ScanKit startScanForResult rejected" : msg));
              }
            },
            [once]() {
              once.Complete(BarcodeAccess::CreateSession(
                  BarcodeScanStatus::Cancelled, "OpenHarmony Ability context detached"));
            })) {
      once.Complete(BarcodeAccess::CreateSession(
          BarcodeScanStatus::Failed, "Failed to attach Promise callbacks to startScanForResult"));
    }
  });

  if (!dispatched) {
    once.Complete(BarcodeAccess::CreateSession(
        BarcodeScanStatus::Failed, "No active OpenHarmony UIAbilityContext available"));
  }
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

  auto* pixelmap = static_cast<OH_PixelmapNative*>(image->GetNativeObject());
  GrayscaleImage gray;
  const bool has_gray = ExtractGrayscaleFromPixelmap(pixelmap, gray);

  if (ohos::IsInitialized()) {
    const std::string temp_path = MakeTempImagePath();
    if (image->SaveToFile(temp_path)) {
      auto shared_gray = std::make_shared<GrayscaleImage>(std::move(gray));
      const bool posted = ohos::WithEnvironment([temp_path, format_mask, shared_gray, has_gray,
                                                 once](napi_env env) {
        napi_value detect_mod = nullptr;
        if (!LoadScanKitSubmodule(env, "detectBarcode", "@ohos.hms.core.scan.detectBarcode",
                                  detect_mod)) {
          unlink(temp_path.c_str());
          if (has_gray) {
            RunPortableFallbackDecode(std::move(*shared_gray), format_mask, once);
          } else {
            once.Complete(BarcodeAccess::CreateSession(
                BarcodeScanStatus::Failed, "@kit.ScanKit detectBarcode module unavailable"));
          }
          return;
        }

        napi_value input_img = nullptr;
        napi_value uri_val = ohos::js::CreateString(env, temp_path);
        if (napi_create_object(env, &input_img) != napi_ok || !input_img || !uri_val) {
          ohos::js::ClearException(env);
          unlink(temp_path.c_str());
          if (has_gray) {
            RunPortableFallbackDecode(std::move(*shared_gray), format_mask, once);
          } else {
            once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                                       "Failed to build detectBarcode input"));
          }
          return;
        }
        napi_set_named_property(env, input_img, "uri", uri_val);

        napi_value scan_opts = BuildOhosScanOptions(env, format_mask, false);
        std::vector<napi_value> args = {input_img};
        if (scan_opts) {
          args.push_back(scan_opts);
        }
        napi_value promise = nullptr;
        if (!ohos::js::Call(env, detect_mod, "decode", args, promise) || !promise) {
          unlink(temp_path.c_str());
          if (has_gray) {
            RunPortableFallbackDecode(std::move(*shared_gray), format_mask, once);
          } else {
            once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                                       "detectBarcode.decode call failed"));
          }
          return;
        }

        if (!ohos::AttachPromiseCallbacks(
                env, promise,
                [temp_path, format_mask, shared_gray, has_gray, once](napi_env res_env,
                                                                      napi_value result) {
                  unlink(temp_path.c_str());
                  std::vector<std::shared_ptr<Barcode>> barcodes;
                  bool is_array = false;
                  if (result && napi_is_array(res_env, result, &is_array) == napi_ok && is_array) {
                    uint32_t len = 0;
                    if (napi_get_array_length(res_env, result, &len) == napi_ok) {
                      for (uint32_t i = 0; i < len; ++i) {
                        napi_value elem = nullptr;
                        if (napi_get_element(res_env, result, i, &elem) == napi_ok && elem) {
                          if (auto bc = ParseScanResultObject(res_env, elem, format_mask)) {
                            barcodes.push_back(std::move(bc));
                          }
                        }
                      }
                    }
                  } else if (result) {
                    if (auto bc = ParseScanResultObject(res_env, result, format_mask)) {
                      barcodes.push_back(std::move(bc));
                    }
                  }
                  ohos::js::ClearException(res_env);
                  if (barcodes.empty() && has_gray) {
                    RunPortableFallbackDecode(std::move(*shared_gray), format_mask, once);
                    return;
                  }
                  once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Ok, {},
                                                             std::move(barcodes)));
                },
                [temp_path, format_mask, shared_gray, has_gray, once](napi_env, napi_value) {
                  unlink(temp_path.c_str());
                  if (has_gray) {
                    RunPortableFallbackDecode(std::move(*shared_gray), format_mask, once);
                  } else {
                    once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                                               "detectBarcode.decode rejected"));
                  }
                },
                [temp_path, once]() {
                  unlink(temp_path.c_str());
                  once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Cancelled));
                })) {
          unlink(temp_path.c_str());
          if (has_gray) {
            RunPortableFallbackDecode(std::move(*shared_gray), format_mask, once);
          } else {
            once.Complete(BarcodeAccess::CreateSession(
                BarcodeScanStatus::Failed, "Failed to attach callbacks to detectBarcode.decode"));
          }
        }
      });
      if (posted) {
        return;
      }
      unlink(temp_path.c_str());
      if (has_gray) {
        RunPortableFallbackDecode(std::move(*shared_gray), format_mask, once);
        return;
      }
    }
  }

  if (has_gray) {
    RunPortableFallbackDecode(std::move(gray), format_mask, once);
  } else {
    once.Complete(BarcodeAccess::CreateSession(
        BarcodeScanStatus::Failed, "Failed to extract pixels from OpenHarmony PixelMap"));
  }
}

std::shared_ptr<Image> BarcodeScanner::GenerateBarcode(const std::string& content,
                                                       BarcodeFormat format,
                                                       Size pixel_size) const {
  if (content.empty() || format == BarcodeFormat::Unknown || !(pixel_size.width > 0.0) ||
      !(pixel_size.height > 0.0)) {
    return nullptr;
  }

  // Fast, non-blocking portable C++ encoder (safe on both ArkTS UI thread and worker threads).
  GrayscaleImage gray;
  if (detail::EncodeBarcodeBitmap(content, format, pixel_size, gray)) {
    const std::string data_uri = detail::EncodeGrayscaleBitmapToPngDataUri(gray);
    if (!data_uri.empty()) {
      return Image::FromBase64(data_uri);
    }
  }

  // For symbologies handled by @kit.ScanKit generateBarcode.createBarcode (e.g. Aztec,
  // DataMatrix, PDF417, UPC-E), invoke ScanKit asynchronously from a non-UI thread so we
  // never block the ArkTS UI thread on a JS Promise.
  if (ohos::IsInitialized() && !IsMainThread()) {
    const int32_t scan_type = ToOhosScanType(format);
    const int32_t out_w = static_cast<int32_t>(std::lround(pixel_size.width));
    const int32_t out_h = static_cast<int32_t>(std::lround(pixel_size.height));
    if (scan_type <= 0 || out_w <= 0 || out_h <= 0 || out_w > 4096 || out_h > 4096) {
      return nullptr;
    }

    auto promise_box = std::make_shared<std::promise<std::string>>();
    auto settled = std::make_shared<std::atomic<bool>>(false);
    auto future = promise_box->get_future();
    auto finish = [promise_box, settled](std::string uri) {
      if (!settled->exchange(true, std::memory_order_acq_rel)) {
        promise_box->set_value(std::move(uri));
      }
    };

    const bool posted = ohos::Post([content, scan_type, out_w, out_h, finish]() {
      if (!ohos::WithEnvironment([&](napi_env env) {
            napi_value gen_mod = nullptr;
            if (!LoadScanKitSubmodule(env, "generateBarcode",
                                      "@ohos.hms.core.scan.generateBarcode", gen_mod)) {
              finish({});
              return;
            }
            napi_value content_val = ohos::js::CreateString(env, content);
            napi_value opts = nullptr;
            if (!content_val || napi_create_object(env, &opts) != napi_ok || !opts) {
              ohos::js::ClearException(env);
              finish({});
              return;
            }
            napi_value v_type = nullptr, v_w = nullptr, v_h = nullptr;
            napi_create_int32(env, scan_type, &v_type);
            napi_create_int32(env, out_w, &v_w);
            napi_create_int32(env, out_h, &v_h);
            if (v_type) napi_set_named_property(env, opts, "scanType", v_type);
            if (v_w) napi_set_named_property(env, opts, "width", v_w);
            if (v_h) napi_set_named_property(env, opts, "height", v_h);

            napi_value js_promise = nullptr;
            if (!ohos::js::Call(env, gen_mod, "createBarcode", {content_val, opts}, js_promise) ||
                !js_promise) {
              finish({});
              return;
            }
            if (!ohos::AttachPromiseCallbacks(
                    env, js_promise,
                    [finish](napi_env res_env, napi_value pixelmap_js) {
                      OH_PixelmapNative* native_pm = nullptr;
                      if (pixelmap_js &&
                          OH_PixelmapNative_ConvertPixelmapNativeFromNapi(
                              res_env, pixelmap_js, &native_pm) == IMAGE_SUCCESS &&
                          native_pm) {
                        std::string uri = ohos::EncodePixelmapPng(native_pm);
                        OH_PixelmapNative_Destroy(&native_pm);
                        finish(std::move(uri));
                        return;
                      }
                      finish({});
                    },
                    [finish](napi_env, napi_value) { finish({}); }, [finish]() { finish({}); })) {
              finish({});
            }
          })) {
        finish({});
      }
    });

    if (posted && future.wait_for(std::chrono::seconds(3)) == std::future_status::ready) {
      const std::string data_uri = future.get();
      if (!data_uri.empty()) {
        return Image::FromBase64(data_uri);
      }
    }
  }

  return nullptr;
}

}  // namespace nativeapi
