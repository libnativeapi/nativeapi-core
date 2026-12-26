#include "../../app_info.h"
#include "android_runtime.h"

#include <android/api-level.h>
#include <jni.h>

#include <cstdio>
#include <string>

namespace nativeapi {
namespace {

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

std::string ReadPackageNameFromCmdline() {
  // Android names the app process after its package
  // ("com.example.app" or "com.example.app:service").
  FILE* file = std::fopen("/proc/self/cmdline", "r");
  if (!file) {
    return "";
  }
  char buffer[256] = {0};
  size_t length = std::fread(buffer, 1, sizeof(buffer) - 1, file);
  std::fclose(file);
  if (length == 0) {
    return "";
  }
  std::string name(buffer);  // cmdline is NUL-separated; take argv[0]
  size_t colon = name.find(':');
  if (colon != std::string::npos) {
    name.resize(colon);
  }
  return name;
}

struct AndroidPackageSnapshot {
  std::string name;
  std::string identifier;
  std::string version;
  std::string build_number;
};

AndroidPackageSnapshot QueryAndroidPackageInfo() {
  AndroidPackageSnapshot snap;
  android::Environment env;
  if (!env) {
    snap.identifier = ReadPackageNameFromCmdline();
    return snap;
  }
  jobject context = android::ApplicationContext();
  if (!context) {
    snap.identifier = ReadPackageNameFromCmdline();
    return snap;
  }

  jclass ctx_cls = env.get()->GetObjectClass(context);
  if (android::ClearException(env.get()) || !ctx_cls) {
    snap.identifier = ReadPackageNameFromCmdline();
    return snap;
  }

  jmethodID get_pkg_name = env.get()->GetMethodID(ctx_cls, "getPackageName", "()Ljava/lang/String;");
  jmethodID get_pm =
      env.get()->GetMethodID(ctx_cls, "getPackageManager", "()Landroid/content/pm/PackageManager;");
  jmethodID get_app_info = env.get()->GetMethodID(
      ctx_cls, "getApplicationInfo", "()Landroid/content/pm/ApplicationInfo;");
  env.get()->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env.get()) || !get_pkg_name || !get_pm) {
    snap.identifier = ReadPackageNameFromCmdline();
    return snap;
  }

  auto jpkg = static_cast<jstring>(env.get()->CallObjectMethod(context, get_pkg_name));
  if (!android::ClearException(env.get()) && jpkg) {
    snap.identifier = SafeFromJavaString(env.get(), jpkg);
  }
  if (snap.identifier.empty()) {
    snap.identifier = ReadPackageNameFromCmdline();
  }

  jobject pm = env.get()->CallObjectMethod(context, get_pm);
  if (android::ClearException(env.get()) || !pm) {
    if (jpkg) env.get()->DeleteLocalRef(jpkg);
    return snap;
  }

  jclass pm_cls = env.get()->GetObjectClass(pm);
  if (android::ClearException(env.get()) || !pm_cls) {
    if (jpkg) env.get()->DeleteLocalRef(jpkg);
    env.get()->DeleteLocalRef(pm);
    return snap;
  }

  jmethodID get_pkg_info = env.get()->GetMethodID(
      pm_cls, "getPackageInfo", "(Ljava/lang/String;I)Landroid/content/pm/PackageInfo;");
  jmethodID get_app_label = env.get()->GetMethodID(
      pm_cls, "getApplicationLabel", "(Landroid/content/pm/ApplicationInfo;)Ljava/lang/CharSequence;");
  env.get()->DeleteLocalRef(pm_cls);

  if (!android::ClearException(env.get()) && get_pkg_info && jpkg) {
    jobject pkg_info = env.get()->CallObjectMethod(pm, get_pkg_info, jpkg, static_cast<jint>(0));
    if (!android::ClearException(env.get()) && pkg_info) {
      jclass pi_cls = env.get()->GetObjectClass(pkg_info);
      if (!android::ClearException(env.get()) && pi_cls) {
        // versionName
        jfieldID ver_name_field = env.get()->GetFieldID(pi_cls, "versionName", "Ljava/lang/String;");
        if (!android::ClearException(env.get()) && ver_name_field) {
          auto jver = static_cast<jstring>(env.get()->GetObjectField(pkg_info, ver_name_field));
          if (!android::ClearException(env.get()) && jver) {
            snap.version = SafeFromJavaString(env.get(), jver);
            env.get()->DeleteLocalRef(jver);
          }
        }

        // longVersionCode (API 28+) or versionCode
        if (android_get_device_api_level() >= 28) {
          jmethodID get_long_ver = env.get()->GetMethodID(pi_cls, "getLongVersionCode", "()J");
          if (!android::ClearException(env.get()) && get_long_ver) {
            const jlong code = env.get()->CallLongMethod(pkg_info, get_long_ver);
            if (!android::ClearException(env.get())) {
              snap.build_number = std::to_string(static_cast<long long>(code));
            }
          }
        }
        if (snap.build_number.empty()) {
          jfieldID ver_code_field = env.get()->GetFieldID(pi_cls, "versionCode", "I");
          if (!android::ClearException(env.get()) && ver_code_field) {
            const jint code = env.get()->GetIntField(pkg_info, ver_code_field);
            if (!android::ClearException(env.get())) {
              snap.build_number = std::to_string(static_cast<int>(code));
            }
          }
        }

        // applicationInfo -> label
        if (get_app_label) {
          jfieldID app_info_field =
              env.get()->GetFieldID(pi_cls, "applicationInfo", "Landroid/content/pm/ApplicationInfo;");
          if (!android::ClearException(env.get()) && app_info_field) {
            jobject app_info = env.get()->GetObjectField(pkg_info, app_info_field);
            if (!android::ClearException(env.get()) && app_info) {
              jobject label_cs = env.get()->CallObjectMethod(pm, get_app_label, app_info);
              if (!android::ClearException(env.get()) && label_cs) {
                jclass cs_cls = env.get()->GetObjectClass(label_cs);
                jmethodID to_str =
                    cs_cls ? env.get()->GetMethodID(cs_cls, "toString", "()Ljava/lang/String;")
                           : nullptr;
                if (cs_cls) env.get()->DeleteLocalRef(cs_cls);
                if (!android::ClearException(env.get()) && to_str) {
                  auto jlabel = static_cast<jstring>(env.get()->CallObjectMethod(label_cs, to_str));
                  if (!android::ClearException(env.get()) && jlabel) {
                    snap.name = SafeFromJavaString(env.get(), jlabel);
                    env.get()->DeleteLocalRef(jlabel);
                  }
                }
                env.get()->DeleteLocalRef(label_cs);
              }
              env.get()->DeleteLocalRef(app_info);
            }
          }
        }
        env.get()->DeleteLocalRef(pi_cls);
      }
      env.get()->DeleteLocalRef(pkg_info);
    }
  }

  // Fallback for app name via context.getApplicationInfo()
  if (snap.name.empty() && get_app_info && get_app_label) {
    jobject app_info = env.get()->CallObjectMethod(context, get_app_info);
    if (!android::ClearException(env.get()) && app_info) {
      jobject label_cs = env.get()->CallObjectMethod(pm, get_app_label, app_info);
      if (!android::ClearException(env.get()) && label_cs) {
        jclass cs_cls = env.get()->GetObjectClass(label_cs);
        jmethodID to_str =
            cs_cls ? env.get()->GetMethodID(cs_cls, "toString", "()Ljava/lang/String;") : nullptr;
        if (cs_cls) env.get()->DeleteLocalRef(cs_cls);
        if (!android::ClearException(env.get()) && to_str) {
          auto jlabel = static_cast<jstring>(env.get()->CallObjectMethod(label_cs, to_str));
          if (!android::ClearException(env.get()) && jlabel) {
            snap.name = SafeFromJavaString(env.get(), jlabel);
            env.get()->DeleteLocalRef(jlabel);
          }
        }
        env.get()->DeleteLocalRef(label_cs);
      }
      env.get()->DeleteLocalRef(app_info);
    }
  }

  if (jpkg) env.get()->DeleteLocalRef(jpkg);
  env.get()->DeleteLocalRef(pm);
  return snap;
}

class AndroidAppInfoImpl final : public AppInfo::Impl {
 public:
  std::string GetName() const override { return QueryAndroidPackageInfo().name; }

  std::string GetIdentifier() const override { return QueryAndroidPackageInfo().identifier; }

  std::string GetVersion() const override { return QueryAndroidPackageInfo().version; }

  std::string GetBuildNumber() const override { return QueryAndroidPackageInfo().build_number; }
};

}  // namespace

AppInfo::AppInfo() : pimpl_(std::make_unique<AndroidAppInfoImpl>()) {}

AppInfo::~AppInfo() = default;

}  // namespace nativeapi
