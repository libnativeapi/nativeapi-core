#include "../../biometric_auth.h"
#include "../../biometric_auth_request_table.h"
#include "../../foundation/log.h"
#include "android_runtime.h"

#include <sys/system_properties.h>

#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace nativeapi {
namespace {

constexpr int kApiLevelP = 28;
constexpr int kApiLevelQ = 29;
constexpr int kApiLevelR = 30;

// android.hardware.biometrics.BiometricManager constants.
constexpr jint kBiometricSuccess = 0;
constexpr jint kBiometricErrorHwUnavailable = 1;
constexpr jint kBiometricErrorNoneEnrolled = 11;
constexpr jint kBiometricErrorNoHardware = 12;
constexpr jint kBiometricErrorSecurityUpdateRequired = 15;
constexpr jint kBiometricErrorUnsupported = -2;
constexpr jint kAuthenticatorBiometricStrong = 0x0000000F;

int DeviceApiLevel() {
  char sdk_str[PROP_VALUE_MAX] = {};
  if (__system_property_get("ro.build.version.sdk", sdk_str) > 0) {
    const int parsed = std::atoi(sdk_str);
    if (parsed > 0) {
      return parsed;
    }
  }
  android::Environment env;
  if (!env) {
    return 0;
  }
  jclass cls = env.get()->FindClass("android/os/Build$VERSION");
  if (android::ClearException(env.get()) || !cls) {
    return 0;
  }
  jfieldID field = env.get()->GetStaticFieldID(cls, "SDK_INT", "I");
  if (android::ClearException(env.get()) || !field) {
    return 0;
  }
  const int level = env.get()->GetStaticIntField(cls, field);
  android::ClearException(env.get());
  return level;
}

BiometricAvailability MapBiometricManagerStatus(jint status) {
  switch (status) {
    case kBiometricSuccess:
      return BiometricAvailability::Available;
    case kBiometricErrorNoHardware:
    case kBiometricErrorUnsupported:
      return BiometricAvailability::NoHardware;
    case kBiometricErrorHwUnavailable:
      return BiometricAvailability::HardwareUnavailable;
    case kBiometricErrorNoneEnrolled:
      return BiometricAvailability::NotEnrolled;
    case kBiometricErrorSecurityUpdateRequired:
      return BiometricAvailability::SecurityUpdateRequired;
    default:
      return BiometricAvailability::Unknown;
  }
}

BiometricAuthStatus MapStatusInt(jint status) {
  switch (status) {
    case 0:
      return BiometricAuthStatus::Authenticated;
    case 1:
      return BiometricAuthStatus::UserCanceled;
    case 2:
      return BiometricAuthStatus::SystemCanceled;
    case 3:
      return BiometricAuthStatus::FallbackRequested;
    case 4:
      return BiometricAuthStatus::NotAvailable;
    case 5:
      return BiometricAuthStatus::NotEnrolled;
    case 6:
      return BiometricAuthStatus::PasscodeNotSet;
    case 7:
      return BiometricAuthStatus::Lockout;
    case 8:
      return BiometricAuthStatus::LockoutPermanent;
    default:
      return BiometricAuthStatus::Failed;
  }
}

jobject GetSystemService(JNIEnv* env, jobject context, const char* service_name) {
  if (!env || !context || !service_name) {
    return nullptr;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) {
    return nullptr;
  }
  jmethodID get_service =
      env->GetMethodID(ctx_cls, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !get_service) {
    return nullptr;
  }
  jstring name = android::ToJavaString(env, service_name);
  if (!name) {
    return nullptr;
  }
  jobject service = env->CallObjectMethod(context, get_service, name);
  env->DeleteLocalRef(name);
  if (android::ClearException(env)) {
    return nullptr;
  }
  return service;
}

bool HasSystemFeature(JNIEnv* env, jobject package_manager, const char* feature_name) {
  if (!env || !package_manager || !feature_name) {
    return false;
  }
  jclass pm_cls = env->GetObjectClass(package_manager);
  if (android::ClearException(env) || !pm_cls) {
    return false;
  }
  jmethodID has_feature = env->GetMethodID(pm_cls, "hasSystemFeature", "(Ljava/lang/String;)Z");
  env->DeleteLocalRef(pm_cls);
  if (android::ClearException(env) || !has_feature) {
    return false;
  }
  jstring feature = android::ToJavaString(env, feature_name);
  if (!feature) {
    return false;
  }
  const jboolean result = env->CallBooleanMethod(package_manager, has_feature, feature);
  env->DeleteLocalRef(feature);
  if (android::ClearException(env)) {
    return false;
  }
  return result == JNI_TRUE;
}

// Loads dev.nativeapi.NativeApiBiometricPrompt via the ApplicationContext's
// ClassLoader so it succeeds even when called from attached native threads.
jclass LoadBiometricHelperClass(JNIEnv* env) {
  if (!env) {
    return nullptr;
  }
  jobject app_context = android::ApplicationContext();
  if (app_context) {
    jclass ctx_cls = env->GetObjectClass(app_context);
    if (!android::ClearException(env) && ctx_cls) {
      jmethodID get_loader =
          env->GetMethodID(ctx_cls, "getClassLoader", "()Ljava/lang/ClassLoader;");
      env->DeleteLocalRef(ctx_cls);
      if (!android::ClearException(env) && get_loader) {
        jobject loader = env->CallObjectMethod(app_context, get_loader);
        if (!android::ClearException(env) && loader) {
          jclass loader_cls = env->GetObjectClass(loader);
          if (!android::ClearException(env) && loader_cls) {
            jmethodID load_class = env->GetMethodID(
                loader_cls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
            env->DeleteLocalRef(loader_cls);
            if (!android::ClearException(env) && load_class) {
              jstring class_name =
                  android::ToJavaString(env, "dev.nativeapi.NativeApiBiometricPrompt");
              if (class_name) {
                jclass loaded =
                    static_cast<jclass>(env->CallObjectMethod(loader, load_class, class_name));
                env->DeleteLocalRef(class_name);
                if (!android::ClearException(env) && loaded) {
                  env->DeleteLocalRef(loader);
                  return loaded;
                }
              }
            }
          }
          env->DeleteLocalRef(loader);
        }
      }
    }
  }

  jclass found = env->FindClass("dev/nativeapi/NativeApiBiometricPrompt");
  if (android::ClearException(env)) {
    return nullptr;
  }
  return found;
}

// Holds a GlobalRef to android.os.CancellationSignal and guarantees safe
// cancellation and GlobalRef release across threads.
class GlobalCancellationSignal {
 public:
  explicit GlobalCancellationSignal(jobject global_ref) : ref_(global_ref) {}

  ~GlobalCancellationSignal() { Release(); }

  GlobalCancellationSignal(const GlobalCancellationSignal&) = delete;
  GlobalCancellationSignal& operator=(const GlobalCancellationSignal&) = delete;

  void CancelAndRelease() {
    jobject local_global = nullptr;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      local_global = ref_;
      ref_ = nullptr;
    }
    if (!local_global) {
      return;
    }
    android::Environment env;
    if (env) {
      jclass cls = env.get()->GetObjectClass(local_global);
      if (!android::ClearException(env.get()) && cls) {
        jmethodID cancel_mid = env.get()->GetMethodID(cls, "cancel", "()V");
        env.get()->DeleteLocalRef(cls);
        if (!android::ClearException(env.get()) && cancel_mid) {
          env.get()->CallVoidMethod(local_global, cancel_mid);
          android::ClearException(env.get());
        }
      }
      env.get()->DeleteGlobalRef(local_global);
      android::ClearException(env.get());
    }
  }

  void Release() {
    jobject local_global = nullptr;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      local_global = ref_;
      ref_ = nullptr;
    }
    if (!local_global) {
      return;
    }
    android::Environment env;
    if (env) {
      env.get()->DeleteGlobalRef(local_global);
      android::ClearException(env.get());
    }
  }

 private:
  std::mutex mutex_;
  jobject ref_ = nullptr;
};

// Shared process-lifetime table accessible from the JNI callback trampoline.
std::shared_ptr<detail::BiometricAuthRequestTable>& SharedRequestTable() {
  static auto* table = new std::shared_ptr<detail::BiometricAuthRequestTable>(
      std::make_shared<detail::BiometricAuthRequestTable>());
  return *table;
}

}  // namespace

class BiometricAuth::Impl {
 public:
  std::shared_ptr<detail::BiometricAuthRequestTable> requests = SharedRequestTable();
};

BiometricAuth::BiometricAuth() : pimpl_(std::make_unique<Impl>()) {}

BiometricAuth::~BiometricAuth() {
  if (pimpl_ && pimpl_->requests) {
    pimpl_->requests->CancelAll();
  }
}

BiometricAuth& BiometricAuth::GetInstance() {
  static BiometricAuth instance;
  return instance;
}

bool BiometricAuth::IsSupported() {
  return DeviceApiLevel() >= kApiLevelP;
}

BiometricAvailability BiometricAuth::GetAvailability() const {
  const int api = DeviceApiLevel();
  if (api < kApiLevelP || !android::IsInitialized()) {
    return BiometricAvailability::Unknown;
  }

  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    return BiometricAvailability::Unknown;
  }

  if (api >= kApiLevelQ) {
    jobject manager = GetSystemService(env.get(), context, "biometric");
    if (!manager) {
      return BiometricAvailability::NoHardware;
    }
    jclass mgr_cls = env.get()->GetObjectClass(manager);
    if (android::ClearException(env.get()) || !mgr_cls) {
      return BiometricAvailability::Unknown;
    }
    jint status = -1;
    if (api >= kApiLevelR) {
      jmethodID can_auth = env.get()->GetMethodID(mgr_cls, "canAuthenticate", "(I)I");
      if (!android::ClearException(env.get()) && can_auth) {
        status = env.get()->CallIntMethod(manager, can_auth, kAuthenticatorBiometricStrong);
      }
    } else {
      jmethodID can_auth = env.get()->GetMethodID(mgr_cls, "canAuthenticate", "()I");
      if (!android::ClearException(env.get()) && can_auth) {
        status = env.get()->CallIntMethod(manager, can_auth);
      }
    }
    if (android::ClearException(env.get())) {
      return BiometricAvailability::Unknown;
    }
    return MapBiometricManagerStatus(status);
  }

  // API 28 fallback: BiometricManager was introduced in API 29.
  jobject fp_manager = GetSystemService(env.get(), context, "fingerprint");
  if (!fp_manager) {
    return BiometricAvailability::NoHardware;
  }
  jclass fp_cls = env.get()->GetObjectClass(fp_manager);
  if (android::ClearException(env.get()) || !fp_cls) {
    return BiometricAvailability::Unknown;
  }
  jmethodID is_hw = env.get()->GetMethodID(fp_cls, "isHardwareDetected", "()Z");
  jmethodID has_enrolled = env.get()->GetMethodID(fp_cls, "hasEnrolledFingerprints", "()Z");
  if (android::ClearException(env.get()) || !is_hw || !has_enrolled) {
    return BiometricAvailability::Unknown;
  }
  const jboolean hw = env.get()->CallBooleanMethod(fp_manager, is_hw);
  if (android::ClearException(env.get())) {
    return BiometricAvailability::Unknown;
  }
  if (hw != JNI_TRUE) {
    return BiometricAvailability::NoHardware;
  }
  const jboolean enrolled = env.get()->CallBooleanMethod(fp_manager, has_enrolled);
  if (android::ClearException(env.get())) {
    return BiometricAvailability::Unknown;
  }
  return enrolled == JNI_TRUE ? BiometricAvailability::Available
                              : BiometricAvailability::NotEnrolled;
}

bool BiometricAuth::IsDeviceCredentialAvailable() const {
  if (!android::IsInitialized()) {
    return false;
  }
  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    return false;
  }
  jobject keyguard = GetSystemService(env.get(), context, "keyguard");
  if (!keyguard) {
    return false;
  }
  jclass kg_cls = env.get()->GetObjectClass(keyguard);
  if (android::ClearException(env.get()) || !kg_cls) {
    return false;
  }
  jmethodID is_secure = env.get()->GetMethodID(kg_cls, "isDeviceSecure", "()Z");
  if (android::ClearException(env.get()) || !is_secure) {
    return false;
  }
  const jboolean secure = env.get()->CallBooleanMethod(keyguard, is_secure);
  if (android::ClearException(env.get())) {
    return false;
  }
  return secure == JNI_TRUE;
}

std::vector<BiometricType> BiometricAuth::GetAvailableTypes() const {
  std::vector<BiometricType> types;
  if (DeviceApiLevel() < kApiLevelP || !android::IsInitialized()) {
    return types;
  }
  if (GetAvailability() == BiometricAvailability::NoHardware) {
    return types;
  }

  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    return types;
  }
  jclass ctx_cls = env.get()->GetObjectClass(context);
  if (android::ClearException(env.get()) || !ctx_cls) {
    return types;
  }
  jmethodID get_pm =
      env.get()->GetMethodID(ctx_cls, "getPackageManager", "()Landroid/content/pm/PackageManager;");
  if (android::ClearException(env.get()) || !get_pm) {
    return types;
  }
  jobject pm = env.get()->CallObjectMethod(context, get_pm);
  if (android::ClearException(env.get()) || !pm) {
    return types;
  }

  if (HasSystemFeature(env.get(), pm, "android.hardware.fingerprint")) {
    types.push_back(BiometricType::Fingerprint);
  }
  if (HasSystemFeature(env.get(), pm, "android.hardware.biometrics.face")) {
    types.push_back(BiometricType::Face);
  }
  if (HasSystemFeature(env.get(), pm, "android.hardware.biometrics.iris")) {
    types.push_back(BiometricType::Iris);
  }
  return types;
}

BiometricAuthRequestId BiometricAuth::Authenticate(
    const std::string& reason,
    const BiometricAuthOptions& options,
    std::function<void(const BiometricAuthResult&)> callback) {
  if (DeviceApiLevel() < kApiLevelP) {
    BiometricAuthResult result;
    result.status = BiometricAuthStatus::NotAvailable;
    result.is_authenticated = false;
    result.error_message = "BiometricPrompt requires Android 9 (API 28) or higher.";
    detail::DeliverBiometricAuthResult(std::move(callback), std::move(result));
    return 0;
  }
  if (!android::IsInitialized()) {
    BiometricAuthResult result;
    result.status = BiometricAuthStatus::NotAvailable;
    result.is_authenticated = false;
    result.error_message = "Android runtime is not initialized.";
    detail::DeliverBiometricAuthResult(std::move(callback), std::move(result));
    return 0;
  }

  auto requests = pimpl_->requests;
  const BiometricAuthRequestId request_id = requests->Register(std::move(callback));

  auto launch = [requests, request_id, reason, options]() {
    if (!requests->IsPending(request_id)) {
      return;
    }

    android::Environment env;
    if (!env) {
      requests->Complete(
          request_id,
          BiometricAuthResult{BiometricAuthStatus::NotAvailable, false,
                              "Failed to attach JNI environment."});
      return;
    }

    jobject activity = android::AcquireCurrentActivity(env.get());
    if (!activity) {
      requests->Complete(
          request_id,
          BiometricAuthResult{BiometricAuthStatus::NotAvailable, false,
                              "No active Android Activity is attached."});
      return;
    }

    jclass helper_cls = LoadBiometricHelperClass(env.get());
    if (!helper_cls) {
      NATIVEAPI_LOG_ERROR(
          "BiometricAuth",
          "dev.nativeapi.NativeApiBiometricPrompt class not found; include "
          "core/src/platform/android/java in the Android app source set.");
      requests->Complete(
          request_id,
          BiometricAuthResult{BiometricAuthStatus::NotAvailable, false,
                              "dev.nativeapi.NativeApiBiometricPrompt helper class is missing."});
      return;
    }

    jmethodID auth_mid = env.get()->GetStaticMethodID(
        helper_cls, "authenticate",
        "(Landroid/app/Activity;JLjava/lang/String;Ljava/lang/String;Ljava/lang/String;"
        "Ljava/lang/String;ZZ)Landroid/os/CancellationSignal;");
    if (android::ClearException(env.get()) || !auth_mid) {
      requests->Complete(
          request_id,
          BiometricAuthResult{BiometricAuthStatus::NotAvailable, false,
                              "NativeApiBiometricPrompt.authenticate method not found."});
      return;
    }

    jstring j_title =
        options.title.has_value() ? android::ToJavaString(env.get(), *options.title) : nullptr;
    jstring j_subtitle = options.subtitle.has_value()
                             ? android::ToJavaString(env.get(), *options.subtitle)
                             : nullptr;
    jstring j_description = android::ToJavaString(env.get(), reason);
    jstring j_fallback = options.fallback_button_title.has_value()
                             ? android::ToJavaString(env.get(), *options.fallback_button_title)
                             : nullptr;

    jobject signal = env.get()->CallStaticObjectMethod(
        helper_cls, auth_mid, activity, static_cast<jlong>(request_id), j_title, j_subtitle,
        j_description, j_fallback,
        options.allow_device_credential ? JNI_TRUE : JNI_FALSE,
        options.is_confirmation_required ? JNI_TRUE : JNI_FALSE);

    if (android::ClearException(env.get())) {
      requests->Complete(
          request_id,
          BiometricAuthResult{BiometricAuthStatus::Failed, false,
                              "Exception raised while launching BiometricPrompt."});
      return;
    }

    if (!signal) {
      // Java helper already called nativeOnAuthResult on immediate failure;
      // guard against any unexpected null return without completion.
      if (requests->IsPending(request_id)) {
        requests->Complete(
            request_id,
            BiometricAuthResult{BiometricAuthStatus::NotAvailable, false,
                                "BiometricPrompt failed to start."});
      }
      return;
    }

    jobject global_signal = env.get()->NewGlobalRef(signal);
    if (android::ClearException(env.get()) || !global_signal) {
      requests->Complete(
          request_id,
          BiometricAuthResult{BiometricAuthStatus::Failed, false,
                              "Failed to retain CancellationSignal."});
      return;
    }

    auto holder = std::make_shared<GlobalCancellationSignal>(global_signal);
    requests->SetCancelAction(request_id, [holder]() { holder->CancelAndRelease(); });
  };

  if (android::IsMainLooperThread()) {
    launch();
    return requests->IsPending(request_id) ? request_id : 0;
  } else if (!android::Post(std::move(launch))) {
    requests->Complete(
        request_id,
        BiometricAuthResult{BiometricAuthStatus::NotAvailable, false,
                            "Failed to post biometric prompt to Android main looper."});
    return 0;
  }

  return request_id;
}

bool BiometricAuth::CancelAuthentication(BiometricAuthRequestId request_id) {
  return pimpl_->requests->Cancel(request_id);
}

bool BiometricAuth::IsAuthenticationPending(BiometricAuthRequestId request_id) const {
  return pimpl_->requests->IsPending(request_id);
}

}  // namespace nativeapi

extern "C" __attribute__((visibility("default"))) JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiBiometricPrompt_nativeOnAuthResult(JNIEnv* env,
                                                               jclass,
                                                               jlong request_id,
                                                               jint status,
                                                               jboolean is_authenticated,
                                                               jstring error_message) {
  nativeapi::BiometricAuthResult result;
  result.status = nativeapi::MapStatusInt(status);
  result.is_authenticated = (is_authenticated == JNI_TRUE) &&
                            (result.status == nativeapi::BiometricAuthStatus::Authenticated);
  if (env && error_message) {
    result.error_message = nativeapi::android::FromJavaString(env, error_message);
  }
  nativeapi::SharedRequestTable()->Complete(
      static_cast<nativeapi::BiometricAuthRequestId>(request_id), std::move(result));
}
