#include <jni.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../barcode_scanner.h"
#include "../../barcode_scanner_internal.h"
#include "../../foundation/log.h"
#include "../../permission_manager.h"
#include "android_runtime.h"

namespace nativeapi {
namespace {

using detail::BarcodeAccess;
using detail::BarcodeData;
using detail::EncodeBase64;
using detail::FormatMatchesMask;
using detail::FromAndroidGmsFormat;
using detail::GrayscaleImage;
using detail::MapAndroidGmsFormatMask;
using detail::OnceBarcodeCallback;

constexpr jint kActivityResultOk = -1;
constexpr jint kActivityResultCanceled = 0;

jmethodID CheckedGetMethodID(JNIEnv* env, jclass cls, const char* name, const char* sig) {
  if (!env || !cls) return nullptr;
  jmethodID mid = env->GetMethodID(cls, name, sig);
  if (android::ClearException(env)) {
    return nullptr;
  }
  return mid;
}

jfieldID CheckedGetFieldID(JNIEnv* env, jclass cls, const char* name, const char* sig) {
  if (!env || !cls) return nullptr;
  jfieldID fid = env->GetFieldID(cls, name, sig);
  if (android::ClearException(env)) {
    return nullptr;
  }
  return fid;
}

bool CheckedCallIntMethod(JNIEnv* env, jobject obj, jmethodID mid, jint& out) {
  if (!env || !obj || !mid) return false;
  out = env->CallIntMethod(obj, mid);
  return !android::ClearException(env);
}

bool CheckedGetIntField(JNIEnv* env, jobject obj, jfieldID fid, jint& out) {
  if (!env || !obj || !fid) return false;
  out = env->GetIntField(obj, fid);
  return !android::ClearException(env);
}

jclass LoadAppClass(JNIEnv* env, jobject context, const char* dot_class_name) {
  if (!env || !context || !dot_class_name) {
    return nullptr;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) {
    return nullptr;
  }
  jmethodID get_cl = env->GetMethodID(ctx_cls, "getClassLoader", "()Ljava/lang/ClassLoader;");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !get_cl) {
    return nullptr;
  }
  jobject loader = env->CallObjectMethod(context, get_cl);
  if (android::ClearException(env) || !loader) {
    return nullptr;
  }
  jclass cl_cls = env->GetObjectClass(loader);
  jmethodID load_class =
      cl_cls ? env->GetMethodID(cl_cls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;")
             : nullptr;
  jclass result = nullptr;
  if (!android::ClearException(env) && load_class) {
    jstring jname = android::ToJavaString(env, dot_class_name);
    if (jname) {
      result = static_cast<jclass>(env->CallObjectMethod(loader, load_class, jname));
      if (android::ClearException(env)) {
        result = nullptr;
      }
      env->DeleteLocalRef(jname);
    }
  }
  if (cl_cls) env->DeleteLocalRef(cl_cls);
  env->DeleteLocalRef(loader);
  return result;
}

bool HasCameraHardware(JNIEnv* env, jobject context) {
  if (!env || !context) return false;
  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) return false;
  jmethodID get_pm =
      env->GetMethodID(ctx_cls, "getPackageManager", "()Landroid/content/pm/PackageManager;");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !get_pm) return false;

  jobject pm = env->CallObjectMethod(context, get_pm);
  if (android::ClearException(env) || !pm) return false;

  bool has_cam = false;
  jclass pm_cls = env->GetObjectClass(pm);
  jmethodID has_feat =
      pm_cls ? env->GetMethodID(pm_cls, "hasSystemFeature", "(Ljava/lang/String;)Z") : nullptr;
  if (!android::ClearException(env) && has_feat) {
    jstring feat = android::ToJavaString(env, "android.hardware.camera.any");
    if (feat) {
      has_cam = env->CallBooleanMethod(pm, has_feat, feat) == JNI_TRUE;
      if (android::ClearException(env)) {
        has_cam = false;
      }
      env->DeleteLocalRef(feat);
    }
  }
  if (pm_cls) env->DeleteLocalRef(pm_cls);
  env->DeleteLocalRef(pm);
  return has_cam;
}

bool IsPlayServicesAvailable(JNIEnv* env, jobject context) {
  jclass avail_cls =
      LoadAppClass(env, context, "com.google.android.gms.common.GoogleApiAvailability");
  if (!avail_cls) {
    return false;
  }
  bool ok = false;
  jmethodID get_inst = env->GetStaticMethodID(
      avail_cls, "getInstance", "()Lcom/google/android/gms/common/GoogleApiAvailability;");
  if (!android::ClearException(env) && get_inst) {
    jobject inst = env->CallStaticObjectMethod(avail_cls, get_inst);
    if (!android::ClearException(env) && inst) {
      jmethodID check = env->GetMethodID(avail_cls, "isGooglePlayServicesAvailable",
                                         "(Landroid/content/Context;)I");
      if (!android::ClearException(env) && check) {
        jint status = env->CallIntMethod(inst, check, context);
        if (!android::ClearException(env) && status == 0) {
          ok = true;
        }
      }
      env->DeleteLocalRef(inst);
    }
  }
  env->DeleteLocalRef(avail_cls);
  return ok;
}

bool IsGmsCodeScannerPresent(JNIEnv* env, jobject context) {
  jclass gms_cls = LoadAppClass(env, context, "com.google.mlkit.vision.codescanner.GmsBarcodeScanning");
  if (!gms_cls) {
    return false;
  }
  env->DeleteLocalRef(gms_cls);
  return IsPlayServicesAvailable(env, context);
}

bool ExtractGrayscaleFromAndroidBitmap(JNIEnv* env, jobject bitmap, GrayscaleImage& out_img) {
  if (!env || !bitmap) return false;
  jclass bmp_cls = env->GetObjectClass(bitmap);
  if (android::ClearException(env) || !bmp_cls) return false;

  jmethodID get_w = CheckedGetMethodID(env, bmp_cls, "getWidth", "()I");
  jmethodID get_h = get_w ? CheckedGetMethodID(env, bmp_cls, "getHeight", "()I") : nullptr;
  jmethodID get_pixels =
      get_h ? CheckedGetMethodID(env, bmp_cls, "getPixels", "([IIIIIII)V") : nullptr;
  if (!get_w || !get_h || !get_pixels) {
    env->DeleteLocalRef(bmp_cls);
    return false;
  }
  jint w = 0;
  jint h = 0;
  if (!CheckedCallIntMethod(env, bitmap, get_w, w) ||
      !CheckedCallIntMethod(env, bitmap, get_h, h) || w <= 0 || h <= 0 || w > 8192 || h > 8192) {
    env->DeleteLocalRef(bmp_cls);
    return false;
  }

  const jsize total = w * h;
  jintArray arr = env->NewIntArray(total);
  if (android::ClearException(env) || !arr) {
    env->DeleteLocalRef(bmp_cls);
    return false;
  }
  env->CallVoidMethod(bitmap, get_pixels, arr, 0, w, 0, 0, w, h);
  if (android::ClearException(env)) {
    env->DeleteLocalRef(arr);
    env->DeleteLocalRef(bmp_cls);
    return false;
  }

  std::vector<jint> argb(static_cast<size_t>(total));
  env->GetIntArrayRegion(arr, 0, total, argb.data());
  const bool exc = android::ClearException(env);
  env->DeleteLocalRef(arr);
  env->DeleteLocalRef(bmp_cls);
  if (exc) return false;

  out_img.width = static_cast<int>(w);
  out_img.height = static_cast<int>(h);
  out_img.pixels.resize(static_cast<size_t>(total));
  for (size_t i = 0; i < static_cast<size_t>(total); ++i) {
    const uint32_t px = static_cast<uint32_t>(argb[i]);
    const uint32_t a = (px >> 24) & 0xFFu;
    const uint32_t r = (px >> 16) & 0xFFu;
    const uint32_t g = (px >> 8) & 0xFFu;
    const uint32_t b = px & 0xFFu;
    const uint32_t lum = (77u * r + 150u * g + 29u * b) >> 8;
    out_img.pixels[i] = static_cast<uint8_t>((lum * a + 255u * (255u - a)) / 255u);
  }
  return true;
}

void LaunchNoGmsCameraFallback(const BarcodeScanOptions& options,
                               OnceBarcodeCallback<std::shared_ptr<BarcodeScanSession>> once) {
  PermissionManager::GetInstance().Request(
      Permission::Camera, [options, once](const PermissionResult& perm) {
        if (perm.status != PermissionStatus::Granted) {
          once.Complete(BarcodeAccess::CreateSession(
              BarcodeScanStatus::PermissionDenied,
              perm.error_message.empty() ? "Camera permission denied for barcode scanning"
                                         : perm.error_message));
          return;
        }

        android::Environment scope;
        if (!scope || !android::IsInitialized()) {
          once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                                     "Android runtime is not initialized"));
          return;
        }
        JNIEnv* env = scope.get();

        jclass intent_cls = env->FindClass("android/content/Intent");
        if (android::ClearException(env) || !intent_cls) {
          once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                                     "Failed to look up android.content.Intent"));
          return;
        }
        jmethodID intent_ctor = CheckedGetMethodID(env, intent_cls, "<init>", "(Ljava/lang/String;)V");
        if (!intent_ctor) {
          env->DeleteLocalRef(intent_cls);
          once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                                     "Failed to construct Android capture Intent"));
          return;
        }

        // Launch standard camera capture intent (no GMS or AndroidX dependency).
        jstring action = android::ToJavaString(env, "android.media.action.IMAGE_CAPTURE");
        jobject intent = action ? env->NewObject(intent_cls, intent_ctor, action) : nullptr;
        if (action) env->DeleteLocalRef(action);
        env->DeleteLocalRef(intent_cls);
        if (android::ClearException(env) || !intent) {
          once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                                     "Failed to create IMAGE_CAPTURE Intent"));
          return;
        }

        const uint32_t mask = options.format_mask;
        const int request_code = android::AllocateActivityResultRequest(
            [mask, once](JNIEnv* cb_env, int result_code, jobject data) {
              if (result_code == kActivityResultCanceled) {
                once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Cancelled));
                return;
              }
              if (result_code != kActivityResultOk || !cb_env || !data) {
                once.Complete(BarcodeAccess::CreateSession(
                    BarcodeScanStatus::Failed, "Camera capture did not return an image"));
                return;
              }

              jclass data_cls = cb_env->GetObjectClass(data);
              jmethodID get_extras =
                  data_cls ? cb_env->GetMethodID(data_cls, "getExtras", "()Landroid/os/Bundle;")
                           : nullptr;
              jobject extras = (!android::ClearException(cb_env) && get_extras)
                                   ? cb_env->CallObjectMethod(data, get_extras)
                                   : nullptr;
              if (data_cls) cb_env->DeleteLocalRef(data_cls);
              if (android::ClearException(cb_env) || !extras) {
                once.Complete(BarcodeAccess::CreateSession(
                    BarcodeScanStatus::Failed, "Captured camera result contains no extras"));
                return;
              }

              jclass bundle_cls = cb_env->GetObjectClass(extras);
              jmethodID get_obj =
                  bundle_cls ? cb_env->GetMethodID(bundle_cls, "get",
                                                   "(Ljava/lang/String;)Ljava/lang/Object;")
                             : nullptr;
              jstring key = android::ToJavaString(cb_env, "data");
              jobject bmp = (!android::ClearException(cb_env) && get_obj && key)
                                ? cb_env->CallObjectMethod(extras, get_obj, key)
                                : nullptr;
              if (key) cb_env->DeleteLocalRef(key);
              if (bundle_cls) cb_env->DeleteLocalRef(bundle_cls);
              cb_env->DeleteLocalRef(extras);
              if (android::ClearException(cb_env) || !bmp) {
                once.Complete(BarcodeAccess::CreateSession(
                    BarcodeScanStatus::Failed, "Camera result did not contain a Bitmap"));
                return;
              }

              GrayscaleImage gray;
              const bool extracted = ExtractGrayscaleFromAndroidBitmap(cb_env, bmp, gray);
              cb_env->DeleteLocalRef(bmp);
              if (!extracted) {
                once.Complete(BarcodeAccess::CreateSession(
                    BarcodeScanStatus::Failed, "Failed to extract pixels from captured Bitmap"));
                return;
              }

              std::thread([gray = std::move(gray), mask, once]() mutable {
                auto decoded = detail::DecodeBarcodesFromGrayscale(gray, mask);
                std::vector<std::shared_ptr<Barcode>> barcodes;
                barcodes.reserve(decoded.size());
                for (const auto& item : decoded) {
                  barcodes.push_back(BarcodeAccess::CreateBarcodeFromData(item));
                }
                once.Complete(
                    BarcodeAccess::CreateSession(BarcodeScanStatus::Ok, {}, std::move(barcodes)));
              }).detach();
            });

        if (request_code < 0) {
          env->DeleteLocalRef(intent);
          once.Complete(BarcodeAccess::CreateSession(
              BarcodeScanStatus::Failed, "Failed to allocate Android ActivityResult request code"));
          return;
        }

        if (!android::StartActivityForResult(env, intent, request_code)) {
          android::CancelActivityResultRequest(request_code);
          env->DeleteLocalRef(intent);
          once.Complete(BarcodeAccess::CreateSession(
              BarcodeScanStatus::Failed, "Failed to start camera capture activity"));
          return;
        }
        env->DeleteLocalRef(intent);
      });
}

// Attempts reflection-based Google Code Scanner (zero camera permission, zero GMS hard dep).
// Returns true if the GMS scan task was started; returns false to signal fallback to Path B.
bool TryStartGmsBarcodeScan(const BarcodeScanOptions& options,
                            OnceBarcodeCallback<std::shared_ptr<BarcodeScanSession>> once) {
  android::Environment scope;
  if (!scope || !android::IsInitialized()) {
    return false;
  }
  JNIEnv* env = scope.get();
  jobject app_ctx = android::ApplicationContext();
  if (!app_ctx || !IsGmsCodeScannerPresent(env, app_ctx)) {
    return false;
  }

  jobject target_ctx = android::AcquireCurrentActivity(env);
  const bool owns_target_ctx = (target_ctx != nullptr);
  if (!target_ctx) {
    target_ctx = app_ctx;
  }

  jclass scanning_cls =
      LoadAppClass(env, app_ctx, "com.google.mlkit.vision.codescanner.GmsBarcodeScanning");
  jclass options_cls =
      LoadAppClass(env, app_ctx, "com.google.mlkit.vision.codescanner.GmsBarcodeScannerOptions");
  jclass builder_cls = LoadAppClass(
      env, app_ctx, "com.google.mlkit.vision.codescanner.GmsBarcodeScannerOptions$Builder");
  if (!scanning_cls || !options_cls || !builder_cls) {
    if (scanning_cls) env->DeleteLocalRef(scanning_cls);
    if (options_cls) env->DeleteLocalRef(options_cls);
    if (builder_cls) env->DeleteLocalRef(builder_cls);
    if (owns_target_ctx) env->DeleteLocalRef(target_ctx);
    return false;
  }

  jobject gms_options = nullptr;
  jmethodID builder_ctor = env->GetMethodID(builder_cls, "<init>", "()V");
  jobject builder = (!android::ClearException(env) && builder_ctor)
                        ? env->NewObject(builder_cls, builder_ctor)
                        : nullptr;
  if (!android::ClearException(env) && builder) {
    const int32_t gms_mask = MapAndroidGmsFormatMask(options.format_mask);
    if (gms_mask != 0) {
      jmethodID set_formats = env->GetMethodID(
          builder_cls, "setBarcodeFormats",
          "(I[I)Lcom/google/mlkit/vision/codescanner/GmsBarcodeScannerOptions$Builder;");
      if (!android::ClearException(env) && set_formats) {
        jintArray empty_more = env->NewIntArray(0);
        if (!android::ClearException(env) && empty_more) {
          jobject ret = env->CallObjectMethod(builder, set_formats, gms_mask, empty_more);
          if (ret) env->DeleteLocalRef(ret);
          android::ClearException(env);
          env->DeleteLocalRef(empty_more);
        }
      }
    }
    if (options.enable_auto_zoom) {
      jmethodID auto_zoom = env->GetMethodID(
          builder_cls, "enableAutoZoom",
          "()Lcom/google/mlkit/vision/codescanner/GmsBarcodeScannerOptions$Builder;");
      if (!android::ClearException(env) && auto_zoom) {
        jobject ret = env->CallObjectMethod(builder, auto_zoom);
        if (ret) env->DeleteLocalRef(ret);
        android::ClearException(env);
      }
    }
    jmethodID build_mid = env->GetMethodID(
        builder_cls, "build",
        "()Lcom/google/mlkit/vision/codescanner/GmsBarcodeScannerOptions;");
    if (!android::ClearException(env) && build_mid) {
      gms_options = env->CallObjectMethod(builder, build_mid);
      if (android::ClearException(env)) {
        gms_options = nullptr;
      }
    }
    env->DeleteLocalRef(builder);
  }

  jobject client = nullptr;
  if (gms_options) {
    jmethodID get_client = env->GetStaticMethodID(
        scanning_cls, "getClient",
        "(Landroid/content/Context;Lcom/google/mlkit/vision/codescanner/"
        "GmsBarcodeScannerOptions;)Lcom/google/mlkit/vision/codescanner/GmsBarcodeScanner;");
    if (!android::ClearException(env) && get_client) {
      client = env->CallStaticObjectMethod(scanning_cls, get_client, target_ctx, gms_options);
      if (android::ClearException(env)) {
        client = nullptr;
      }
    }
    env->DeleteLocalRef(gms_options);
  }

  jobject task_global = nullptr;
  if (client) {
    jclass client_cls = env->GetObjectClass(client);
    jmethodID start_scan = client_cls ? env->GetMethodID(
                                            client_cls, "startScan",
                                            "()Lcom/google/android/gms/tasks/Task;")
                                      : nullptr;
    if (!android::ClearException(env) && start_scan) {
      jobject task = env->CallObjectMethod(client, start_scan);
      if (!android::ClearException(env) && task) {
        task_global = env->NewGlobalRef(task);
        android::ClearException(env);
        env->DeleteLocalRef(task);
      }
    }
    if (client_cls) env->DeleteLocalRef(client_cls);
    env->DeleteLocalRef(client);
  }

  env->DeleteLocalRef(scanning_cls);
  env->DeleteLocalRef(options_cls);
  env->DeleteLocalRef(builder_cls);
  if (owns_target_ctx) env->DeleteLocalRef(target_ctx);

  if (!task_global) {
    return false;
  }

  // Await the GMS Task on a detached worker thread without blocking the UI thread.
  std::thread([task_global, options, once]() {
    android::Environment worker_scope;
    if (!worker_scope) {
      once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                                 "Failed to attach JNI thread for GMS scan task"));
      return;
    }
    JNIEnv* wenv = worker_scope.get();
    jclass task_cls = wenv->GetObjectClass(task_global);
    if (android::ClearException(wenv) || !task_cls) {
      wenv->DeleteGlobalRef(task_global);
      LaunchNoGmsCameraFallback(options, once);
      return;
    }
    jmethodID is_complete = CheckedGetMethodID(wenv, task_cls, "isComplete", "()Z");
    jmethodID is_canceled =
        is_complete ? CheckedGetMethodID(wenv, task_cls, "isCanceled", "()Z") : nullptr;
    jmethodID is_success =
        is_canceled ? CheckedGetMethodID(wenv, task_cls, "isSuccessful", "()Z") : nullptr;
    jmethodID get_result =
        is_success ? CheckedGetMethodID(wenv, task_cls, "getResult", "()Ljava/lang/Object;")
                   : nullptr;
    jmethodID get_exc =
        get_result ? CheckedGetMethodID(wenv, task_cls, "getException", "()Ljava/lang/Exception;")
                   : nullptr;

    if (!is_complete || !is_canceled || !is_success || !get_result) {
      wenv->DeleteLocalRef(task_cls);
      wenv->DeleteGlobalRef(task_global);
      LaunchNoGmsCameraFallback(options, once);
      return;
    }

    while (wenv->CallBooleanMethod(task_global, is_complete) != JNI_TRUE) {
      if (android::ClearException(wenv)) {
        wenv->DeleteLocalRef(task_cls);
        wenv->DeleteGlobalRef(task_global);
        LaunchNoGmsCameraFallback(options, once);
        return;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }

    const bool canceled = (wenv->CallBooleanMethod(task_global, is_canceled) == JNI_TRUE);
    android::ClearException(wenv);
    if (canceled) {
      wenv->DeleteLocalRef(task_cls);
      wenv->DeleteGlobalRef(task_global);
      once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Cancelled));
      return;
    }

    const bool succeeded = (wenv->CallBooleanMethod(task_global, is_success) == JNI_TRUE);
    android::ClearException(wenv);
    if (!succeeded) {
      std::string err_msg = "GMS barcode scan failed";
      bool should_fallback = true;
      if (get_exc) {
        jobject exc = wenv->CallObjectMethod(task_global, get_exc);
        if (!android::ClearException(wenv) && exc) {
          jclass exc_cls = wenv->GetObjectClass(exc);
          jmethodID get_msg =
              exc_cls ? wenv->GetMethodID(exc_cls, "getMessage", "()Ljava/lang/String;") : nullptr;
          if (!android::ClearException(wenv) && get_msg) {
            jstring jmsg = static_cast<jstring>(wenv->CallObjectMethod(exc, get_msg));
            if (!android::ClearException(wenv) && jmsg) {
              err_msg = android::FromJavaString(wenv, jmsg);
              wenv->DeleteLocalRef(jmsg);
            }
          }
          jmethodID get_code =
              exc_cls ? wenv->GetMethodID(exc_cls, "getErrorCode", "()I") : nullptr;
          if (!android::ClearException(wenv) && get_code) {
            const jint code = wenv->CallIntMethod(exc, get_code);
            if (!android::ClearException(wenv) && code == 201) {
              // MlKitException.CODE_SCANNER_CANCELLED (201)
              if (exc_cls) wenv->DeleteLocalRef(exc_cls);
              wenv->DeleteLocalRef(exc);
              wenv->DeleteLocalRef(task_cls);
              wenv->DeleteGlobalRef(task_global);
              once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Cancelled));
              return;
            }
          }
          if (exc_cls) wenv->DeleteLocalRef(exc_cls);
          wenv->DeleteLocalRef(exc);
        }
      }
      wenv->DeleteLocalRef(task_cls);
      wenv->DeleteGlobalRef(task_global);
      if (should_fallback) {
        NATIVEAPI_LOG_WARN("BarcodeScanner",
                           "GMS scanner failed (" << err_msg << "); falling back to built-in camera");
        LaunchNoGmsCameraFallback(options, once);
      } else {
        once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed, err_msg));
      }
      return;
    }

    jobject barcode_obj = wenv->CallObjectMethod(task_global, get_result);
    wenv->DeleteLocalRef(task_cls);
    wenv->DeleteGlobalRef(task_global);
    if (android::ClearException(wenv) || !barcode_obj) {
      once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Cancelled));
      return;
    }

    std::vector<std::shared_ptr<Barcode>> results;
    jclass bc_cls = wenv->GetObjectClass(barcode_obj);
    if (!android::ClearException(wenv) && bc_cls) {
      BarcodeFormat fmt = BarcodeFormat::Unknown;
      std::string text;
      std::string raw_b64;
      Rectangle bounds{0.0, 0.0, 0.0, 0.0};

      jmethodID get_fmt = wenv->GetMethodID(bc_cls, "getFormat", "()I");
      if (!android::ClearException(wenv) && get_fmt) {
        fmt = FromAndroidGmsFormat(wenv->CallIntMethod(barcode_obj, get_fmt));
        android::ClearException(wenv);
      }

      jmethodID get_raw_val = wenv->GetMethodID(bc_cls, "getRawValue", "()Ljava/lang/String;");
      if (!android::ClearException(wenv) && get_raw_val) {
        jstring jtxt = static_cast<jstring>(wenv->CallObjectMethod(barcode_obj, get_raw_val));
        if (!android::ClearException(wenv) && jtxt) {
          text = android::FromJavaString(wenv, jtxt);
          wenv->DeleteLocalRef(jtxt);
        }
      }
      if (text.empty()) {
        jmethodID get_disp = wenv->GetMethodID(bc_cls, "getDisplayValue", "()Ljava/lang/String;");
        if (!android::ClearException(wenv) && get_disp) {
          jstring jtxt = static_cast<jstring>(wenv->CallObjectMethod(barcode_obj, get_disp));
          if (!android::ClearException(wenv) && jtxt) {
            text = android::FromJavaString(wenv, jtxt);
            wenv->DeleteLocalRef(jtxt);
          }
        }
      }

      jmethodID get_raw_bytes = wenv->GetMethodID(bc_cls, "getRawBytes", "()[B");
      if (!android::ClearException(wenv) && get_raw_bytes) {
        jbyteArray jbytes =
            static_cast<jbyteArray>(wenv->CallObjectMethod(barcode_obj, get_raw_bytes));
        if (!android::ClearException(wenv) && jbytes) {
          auto bytes = android::FromJavaBytes(wenv, jbytes);
          if (!bytes.empty()) {
            raw_b64 = EncodeBase64(bytes.data(), bytes.size());
          }
          wenv->DeleteLocalRef(jbytes);
        }
      }
      if (raw_b64.empty() && !text.empty()) {
        raw_b64 = EncodeBase64(text);
      }

      jmethodID get_bbox = wenv->GetMethodID(bc_cls, "getBoundingBox", "()Landroid/graphics/Rect;");
      if (!android::ClearException(wenv) && get_bbox) {
        jobject rect_obj = wenv->CallObjectMethod(barcode_obj, get_bbox);
        if (!android::ClearException(wenv) && rect_obj) {
          jclass rect_cls = wenv->GetObjectClass(rect_obj);
          if (!android::ClearException(wenv) && rect_cls) {
            jfieldID f_left = CheckedGetFieldID(wenv, rect_cls, "left", "I");
            jfieldID f_top = f_left ? CheckedGetFieldID(wenv, rect_cls, "top", "I") : nullptr;
            jfieldID f_right = f_top ? CheckedGetFieldID(wenv, rect_cls, "right", "I") : nullptr;
            jfieldID f_bottom =
                f_right ? CheckedGetFieldID(wenv, rect_cls, "bottom", "I") : nullptr;
            if (f_left && f_top && f_right && f_bottom) {
              jint l = 0, t = 0, r = 0, b = 0;
              if (CheckedGetIntField(wenv, rect_obj, f_left, l) &&
                  CheckedGetIntField(wenv, rect_obj, f_top, t) &&
                  CheckedGetIntField(wenv, rect_obj, f_right, r) &&
                  CheckedGetIntField(wenv, rect_obj, f_bottom, b)) {
                bounds = {static_cast<double>(l), static_cast<double>(t),
                          static_cast<double>(r - l), static_cast<double>(b - t)};
              }
            }
            wenv->DeleteLocalRef(rect_cls);
          }
          wenv->DeleteLocalRef(rect_obj);
        }
      }

      if (FormatMatchesMask(fmt, options.format_mask) || fmt == BarcodeFormat::Unknown) {
        results.push_back(
            BarcodeAccess::CreateBarcode(fmt, std::move(text), std::move(raw_b64), bounds));
      }
      wenv->DeleteLocalRef(bc_cls);
    }
    wenv->DeleteLocalRef(barcode_obj);

    once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Ok, {}, std::move(results)));
  }).detach();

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
  android::Environment scope;
  if (!scope || !android::IsInitialized()) {
    return false;
  }
  JNIEnv* env = scope.get();
  jobject ctx = android::ApplicationContext();
  if (!ctx) return false;
  return IsGmsCodeScannerPresent(env, ctx) || HasCameraHardware(env, ctx);
}

bool BarcodeScanner::IsImageDetectionSupported() {
  return true;
}

void BarcodeScanner::ScanWithSystemUi(
    const BarcodeScanOptions& options,
    std::function<void(std::shared_ptr<BarcodeScanSession>)> callback) {
  OnceBarcodeCallback<std::shared_ptr<BarcodeScanSession>> once(std::move(callback));
  if (!android::IsInitialized()) {
    once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                               "Android runtime is not initialized"));
    return;
  }

  // Dual path: prefer reflection-loaded Google Code Scanner (zero camera permission),
  // automatically falling back to no-GMS camera + built-in C++ codec when unavailable.
  if (TryStartGmsBarcodeScan(options, once)) {
    return;
  }
  LaunchNoGmsCameraFallback(options, once);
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

  android::Environment scope;
  jobject bitmap = static_cast<jobject>(image->GetNativeObject());
  GrayscaleImage gray;
  if (!scope || !bitmap || !ExtractGrayscaleFromAndroidBitmap(scope.get(), bitmap, gray)) {
    once.Complete(BarcodeAccess::CreateSession(BarcodeScanStatus::Failed,
                                               "Failed to extract pixels from Android Bitmap"));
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
  const std::string data_uri = detail::EncodeGrayscaleBitmapToPngDataUri(gray);
  return data_uri.empty() ? nullptr : Image::FromBase64(data_uri);
}

}  // namespace nativeapi
