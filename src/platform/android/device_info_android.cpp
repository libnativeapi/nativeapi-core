#include "../../device_info.h"
#include "../shared/device_info_utils.h"
#include "android_runtime.h"

#include <android/api-level.h>
#include <jni.h>
#include <sys/system_properties.h>
#include <sys/utsname.h>

#include <string>

namespace nativeapi {
namespace {

std::string SystemProperty(const char* name) {
  char value[PROP_VALUE_MAX] = {0};
  int length = __system_property_get(name, value);
  return length > 0 ? std::string(value, static_cast<size_t>(length)) : "";
}

std::string UnameRelease() {
  utsname info{};
  return uname(&info) == 0 ? info.release : "";
}

std::string UnameMachine() {
  utsname info{};
  return uname(&info) == 0 ? info.machine : "";
}

std::string SafeFromJavaString(JNIEnv* env, jstring value) {
  if (!env || !value) {
    return "";
  }
  try {
    return android::FromJavaString(env, value);
  } catch (...) {
    android::ClearException(env);
    return "";
  }
}

std::string ReadSettingsString(JNIEnv* env,
                               jobject content_resolver,
                               const char* settings_class_name,
                               const char* key_name) {
  if (!env || !content_resolver) {
    return "";
  }
  jclass cls = env->FindClass(settings_class_name);
  if (android::ClearException(env) || !cls) {
    return "";
  }
  jmethodID get_string = env->GetStaticMethodID(
      cls, "getString", "(Landroid/content/ContentResolver;Ljava/lang/String;)Ljava/lang/String;");
  if (android::ClearException(env) || !get_string) {
    env->DeleteLocalRef(cls);
    return "";
  }
  jstring jkey = env->NewStringUTF(key_name);
  if (android::ClearException(env) || !jkey) {
    env->DeleteLocalRef(cls);
    return "";
  }
  auto jval = static_cast<jstring>(env->CallStaticObjectMethod(cls, get_string, content_resolver, jkey));
  env->DeleteLocalRef(jkey);
  env->DeleteLocalRef(cls);
  if (android::ClearException(env) || !jval) {
    return "";
  }
  std::string result = SafeFromJavaString(env, jval);
  env->DeleteLocalRef(jval);
  return result;
}

bool HasSystemFeature(JNIEnv* env, jobject pm, jmethodID has_feature, const char* feature_name) {
  if (!env || !pm || !has_feature || !feature_name) {
    return false;
  }
  jstring jfeature = env->NewStringUTF(feature_name);
  if (android::ClearException(env) || !jfeature) {
    return false;
  }
  const jboolean present = env->CallBooleanMethod(pm, has_feature, jfeature);
  env->DeleteLocalRef(jfeature);
  if (android::ClearException(env)) {
    return false;
  }
  return present == JNI_TRUE;
}

class AndroidDeviceInfoImpl final : public DeviceInfo::Impl {
 public:
  std::string GetName() const override {
    android::Environment env;
    if (env) {
      if (jobject context = android::ApplicationContext()) {
        jclass ctx_cls = env.get()->GetObjectClass(context);
        jmethodID get_cr =
            ctx_cls
                ? env.get()->GetMethodID(ctx_cls, "getContentResolver",
                                         "()Landroid/content/ContentResolver;")
                : nullptr;
        if (ctx_cls) {
          env.get()->DeleteLocalRef(ctx_cls);
        }
        if (!android::ClearException(env.get()) && get_cr) {
          jobject cr = env.get()->CallObjectMethod(context, get_cr);
          if (!android::ClearException(env.get()) && cr) {
            std::string name =
                ReadSettingsString(env.get(), cr, "android/provider/Settings$Global", "device_name");
            if (name.empty()) {
              name = ReadSettingsString(env.get(), cr, "android/provider/Settings$Secure",
                                        "bluetooth_name");
            }
            env.get()->DeleteLocalRef(cr);
            if (!name.empty()) {
              return name;
            }
          }
        }
      }
    }
    return SystemProperty("ro.product.model");
  }

  std::string GetModel() const override { return SystemProperty("ro.product.model"); }

  std::string GetManufacturer() const override {
    return SystemProperty("ro.product.manufacturer");
  }

  std::string GetOsName() const override { return "Android"; }

  std::string GetOsVersion() const override {
    return SystemProperty("ro.build.version.release");
  }

  int GetOsApiLevel() const override {
    const int api = android_get_device_api_level();
    if (api > 0) {
      return api;
    }
    return detail::ParseMajorVersionNumber(SystemProperty("ro.build.version.sdk"));
  }

  DeviceFormFactor GetFormFactor() const override {
    bool is_watch = false;
    bool is_tv = false;
    bool is_foldable = false;
    bool is_pc = false;
    int smallest_screen_width_dp = 0;
    bool has_context = false;

    android::Environment env;
    if (env) {
      if (jobject context = android::ApplicationContext()) {
        has_context = true;
        jclass ctx_cls = env.get()->GetObjectClass(context);
        jmethodID get_pm =
            ctx_cls ? env.get()->GetMethodID(ctx_cls, "getPackageManager",
                                             "()Landroid/content/pm/PackageManager;")
                    : nullptr;
        jmethodID get_res =
            ctx_cls ? env.get()->GetMethodID(ctx_cls, "getResources",
                                             "()Landroid/content/res/Resources;")
                    : nullptr;
        if (ctx_cls) {
          env.get()->DeleteLocalRef(ctx_cls);
        }

        if (!android::ClearException(env.get()) && get_pm) {
          jobject pm = env.get()->CallObjectMethod(context, get_pm);
          if (!android::ClearException(env.get()) && pm) {
            jclass pm_cls = env.get()->GetObjectClass(pm);
            jmethodID has_feature =
                pm_cls ? env.get()->GetMethodID(pm_cls, "hasSystemFeature", "(Ljava/lang/String;)Z")
                       : nullptr;
            if (pm_cls) {
              env.get()->DeleteLocalRef(pm_cls);
            }
            if (!android::ClearException(env.get()) && has_feature) {
              is_watch = HasSystemFeature(env.get(), pm, has_feature, "android.hardware.type.watch");
              is_tv =
                  HasSystemFeature(env.get(), pm, has_feature, "android.hardware.type.television") ||
                  HasSystemFeature(env.get(), pm, has_feature, "android.software.leanback");
              is_foldable = HasSystemFeature(env.get(), pm, has_feature,
                                             "android.hardware.sensor.hinge_angle");
              is_pc = HasSystemFeature(env.get(), pm, has_feature, "android.hardware.type.pc");
            }
            env.get()->DeleteLocalRef(pm);
          }
        }

        if (!android::ClearException(env.get()) && get_res) {
          jobject res = env.get()->CallObjectMethod(context, get_res);
          if (!android::ClearException(env.get()) && res) {
            jclass res_cls = env.get()->GetObjectClass(res);
            jmethodID get_cfg =
                res_cls ? env.get()->GetMethodID(res_cls, "getConfiguration",
                                                 "()Landroid/content/res/Configuration;")
                        : nullptr;
            if (res_cls) {
              env.get()->DeleteLocalRef(res_cls);
            }
            if (!android::ClearException(env.get()) && get_cfg) {
              jobject cfg = env.get()->CallObjectMethod(res, get_cfg);
              if (!android::ClearException(env.get()) && cfg) {
                jclass cfg_cls = env.get()->GetObjectClass(cfg);
                jfieldID sw_field =
                    cfg_cls ? env.get()->GetFieldID(cfg_cls, "smallestScreenWidthDp", "I")
                            : nullptr;
                if (cfg_cls) {
                  env.get()->DeleteLocalRef(cfg_cls);
                }
                if (!android::ClearException(env.get()) && sw_field) {
                  const jint sw = env.get()->GetIntField(cfg, sw_field);
                  if (!android::ClearException(env.get()) && sw > 0) {
                    smallest_screen_width_dp = static_cast<int>(sw);
                  }
                }
                env.get()->DeleteLocalRef(cfg);
              }
            }
            env.get()->DeleteLocalRef(res);
          }
        }
      }
    }

    return detail::ClassifyAndroidFormFactor(is_watch, is_tv, is_foldable, is_pc,
                                             smallest_screen_width_dp,
                                             SystemProperty("ro.build.characteristics"),
                                             has_context);
  }

  std::string GetKernelVersion() const override { return UnameRelease(); }

  std::string GetArchitecture() const override { return UnameMachine(); }
};

}  // namespace

DeviceInfo::DeviceInfo() : pimpl_(std::make_unique<AndroidDeviceInfoImpl>()) {}

DeviceInfo::~DeviceInfo() = default;

bool DeviceInfo::IsTouchInputDetectionSupported() {
  return android::ApplicationContext() != nullptr;
}

bool DeviceInfo::HasTouchInput() const {
  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) return false;
  auto* jni = env.get();
  if (jni->PushLocalFrame(8) != 0) {
    android::ClearException(jni);
    return false;
  }
  jclass cls = jni->GetObjectClass(context);
  jmethodID get_pm = cls ? jni->GetMethodID(cls, "getPackageManager",
                                              "()Landroid/content/pm/PackageManager;") : nullptr;
  jobject pm = get_pm ? jni->CallObjectMethod(context, get_pm) : nullptr;
  jclass pm_cls = !android::ClearException(jni) && pm ? jni->GetObjectClass(pm) : nullptr;
  jmethodID has = pm_cls ? jni->GetMethodID(pm_cls, "hasSystemFeature",
                                              "(Ljava/lang/String;)Z") : nullptr;
  const bool found = !android::ClearException(jni) &&
                     HasSystemFeature(jni, pm, has, "android.hardware.touchscreen");
  jni->PopLocalFrame(nullptr);
  return found;
}

}  // namespace nativeapi
