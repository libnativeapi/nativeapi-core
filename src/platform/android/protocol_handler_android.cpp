#include <jni.h>

#include <cstdint>
#include <mutex>
#include <string>

#include "../../foundation/log.h"
#include "../../protocol_handler_dispatch.h"
#include "../shared/protocol_link_utils.h"
#include "android_runtime.h"

// Android delivers deep links and App Links as ACTION_VIEW intents to an
// activity the host owns. Two inbound paths are supported and idempotently
// deduplicated:
//
// 1. android_runtime V2 (NativeApiHost / nativeapi_android_dispatch_new_intent),
//    registered via android::AddNewIntentHandler(). Captures both custom
//    schemes (myapp://...) and HTTPS App Links (https://...) automatically on
//    cold launch and onNewIntent.
// 2. Legacy host bridge Java class dev.libnativeapi.nativeapi.ProtocolHandlerBridge
//    (shipped by the Flutter protocol_handler plugin):
//      static native void nativeAttach(Context context);
//      static native void nativeDeliver(String url, boolean isLaunch);

namespace nativeapi::detail::protocol_platform {

namespace {

constexpr jint kFlagActivityLaunchedFromHistory = 0x00100000;
constexpr const char* kActionView = "android.intent.action.VIEW";

std::mutex g_mutex;
JavaVM* g_vm = nullptr;
jobject g_context = nullptr;

class BridgeEnvironment {
 public:
  explicit BridgeEnvironment(JavaVM* vm) : vm_(vm) {
    if (!vm_)
      return;
    const jint result = vm_->GetEnv(reinterpret_cast<void**>(&env_), JNI_VERSION_1_6);
    if (result == JNI_EDETACHED) {
      const jint attach_result = vm_->AttachCurrentThread(&env_, nullptr);
      if (attach_result != JNI_OK) {
        NATIVEAPI_LOG_ERROR("ProtocolHandler",
                            "AttachCurrentThread failed, status=" << attach_result);
        env_ = nullptr;
        return;
      }
      attached_ = true;
    } else if (result != JNI_OK) {
      NATIVEAPI_LOG_ERROR("ProtocolHandler", "GetEnv failed, status=" << result);
      env_ = nullptr;
      return;
    }
    const jint frame_result = env_->PushLocalFrame(32);
    if (frame_result != JNI_OK) {
      NATIVEAPI_LOG_ERROR("ProtocolHandler", "PushLocalFrame failed, status=" << frame_result);
      android::ClearException(env_);
      if (attached_)
        vm_->DetachCurrentThread();
      env_ = nullptr;
      attached_ = false;
      return;
    }
    frame_ = true;
  }
  ~BridgeEnvironment() {
    if (frame_)
      env_->PopLocalFrame(nullptr);
    if (attached_)
      vm_->DetachCurrentThread();
  }
  BridgeEnvironment(const BridgeEnvironment&) = delete;
  BridgeEnvironment& operator=(const BridgeEnvironment&) = delete;
  JNIEnv* get() const { return env_; }

 private:
  JavaVM* vm_;
  JNIEnv* env_ = nullptr;
  bool attached_ = false;
  bool frame_ = false;
};

bool HandleInboundIntent(JNIEnv* env, jobject intent, bool is_launch) {
  if (!env || !intent)
    return false;
  if (env->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(env);
    return false;
  }

  std::string delivered_url;
  bool matched = false;
  jclass intent_class = env->GetObjectClass(intent);
  if (!android::ClearException(env) && intent_class) {
    jmethodID get_flags = env->GetMethodID(intent_class, "getFlags", "()I");
    jmethodID get_action = env->GetMethodID(intent_class, "getAction", "()Ljava/lang/String;");
    jmethodID get_data_string =
        env->GetMethodID(intent_class, "getDataString", "()Ljava/lang/String;");

    if (!android::ClearException(env) && get_flags && get_action && get_data_string) {
      const jint flags = env->CallIntMethod(intent, get_flags);
      const bool launched_from_history =
          is_launch && ((flags & kFlagActivityLaunchedFromHistory) != 0);
      if (!android::ClearException(env) && !launched_from_history) {
        auto action_obj = static_cast<jstring>(env->CallObjectMethod(intent, get_action));
        if (!android::ClearException(env) && action_obj) {
          std::string action;
          try {
            action = android::FromJavaString(env, action_obj);
          } catch (...) {
            action.clear();
          }
          if (action == kActionView) {
            auto data_obj = static_cast<jstring>(env->CallObjectMethod(intent, get_data_string));
            if (!android::ClearException(env) && data_obj) {
              try {
                const std::string trimmed = TrimUri(android::FromJavaString(env, data_obj));
                if (IsValidInboundUri(trimmed)) {
                  delivered_url = trimmed;
                  matched = true;
                }
              } catch (...) {
                NATIVEAPI_LOG_WARN("ProtocolHandler",
                                   "Failed to decode Intent.getDataString() UTF-16 string");
              }
            }
          }
        }
      }
    }
  }

  android::ClearException(env);
  env->PopLocalFrame(nullptr);

  if (!matched)
    return false;

  ProtocolHandlerDispatch::MarkHostAttached();
  ProtocolHandlerDispatch::DeliverFromRuntime(delivered_url, is_launch);
  return true;
}

void RegisterNewIntentHandlerOnce() {
  static std::once_flag once;
  std::call_once(once, [] {
    android::AddNewIntentHandler([](JNIEnv* env, jobject intent, bool is_launch) {
      return HandleInboundIntent(env, intent, is_launch);
    });
  });
}

const bool kAndroidProtocolNewIntentRegistered = [] {
  RegisterNewIntentHandlerOnce();
  return true;
}();

bool HasViewActivity(JNIEnv* env, jobject context, const std::string& scheme) {
  jclass context_class = env->GetObjectClass(context);
  jmethodID get_package_manager = env->GetMethodID(context_class, "getPackageManager",
                                                   "()Landroid/content/pm/PackageManager;");
  jmethodID get_package_name =
      env->GetMethodID(context_class, "getPackageName", "()Ljava/lang/String;");
  jclass uri_class = env->FindClass("android/net/Uri");
  jmethodID uri_parse = uri_class ? env->GetStaticMethodID(uri_class, "parse",
                                                           "(Ljava/lang/String;)Landroid/net/Uri;")
                                  : nullptr;
  jclass intent_class = env->FindClass("android/content/Intent");
  jmethodID intent_init =
      intent_class
          ? env->GetMethodID(intent_class, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V")
          : nullptr;
  jmethodID set_package =
      intent_class ? env->GetMethodID(intent_class, "setPackage",
                                      "(Ljava/lang/String;)Landroid/content/Intent;")
                   : nullptr;
  jclass manager_class = env->FindClass("android/content/pm/PackageManager");
  jmethodID query = manager_class ? env->GetMethodID(manager_class, "queryIntentActivities",
                                                     "(Landroid/content/Intent;I)Ljava/util/List;")
                                  : nullptr;
  jclass list_class = env->FindClass("java/util/List");
  jmethodID list_size = list_class ? env->GetMethodID(list_class, "size", "()I") : nullptr;
  if (android::ClearException(env) || !get_package_manager || !get_package_name || !uri_parse ||
      !intent_init || !set_package || !query || !list_size) {
    NATIVEAPI_LOG_WARN("ProtocolHandler",
                       "JNI lookup failed while querying PackageManager for scheme: " << scheme);
    return false;
  }

  jobject manager = env->CallObjectMethod(context, get_package_manager);
  jobject package_name = env->CallObjectMethod(context, get_package_name);
  jstring uri_text = android::ToJavaString(env, scheme + "://");
  jobject uri = uri_text ? env->CallStaticObjectMethod(uri_class, uri_parse, uri_text) : nullptr;
  jstring action = android::ToJavaString(env, kActionView);
  if (android::ClearException(env) || !manager || !package_name || !uri || !action) {
    NATIVEAPI_LOG_WARN("ProtocolHandler",
                       "JNI call failed preparing VIEW intent for scheme: " << scheme);
    return false;
  }
  jobject intent = env->NewObject(intent_class, intent_init, action, uri);
  if (android::ClearException(env) || !intent) {
    NATIVEAPI_LOG_WARN("ProtocolHandler",
                       "Failed to construct android.content.Intent for scheme: " << scheme);
    return false;
  }
  env->CallObjectMethod(intent, set_package, package_name);
  jobject matches = env->CallObjectMethod(manager, query, intent, 0);
  if (android::ClearException(env) || !matches) {
    NATIVEAPI_LOG_WARN("ProtocolHandler",
                       "PackageManager.queryIntentActivities failed for scheme: " << scheme);
    return false;
  }
  const jint count = env->CallIntMethod(matches, list_size);
  if (android::ClearException(env)) {
    NATIVEAPI_LOG_WARN("ProtocolHandler",
                       "List.size failed while querying PackageManager for scheme: " << scheme);
    return false;
  }
  return count > 0;
}

}  // namespace

bool IsSupported() {
  (void)kAndroidProtocolNewIntentRegistered;
  return ProtocolHandlerDispatch::IsHostAttached() || android::IsInitialized();
}

void StartCapture() {
  RegisterNewIntentHandlerOnce();
}

bool Register(const std::string& scheme) {
  JavaVM* vm = nullptr;
  jobject context = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    vm = g_vm;
    context = g_context;
  }
  if (vm && context) {
    BridgeEnvironment env(vm);
    return env.get() && HasViewActivity(env.get(), context, scheme);
  }
  android::Environment env;
  jobject runtime_context = android::ApplicationContext();
  return env && runtime_context && HasViewActivity(env.get(), runtime_context, scheme);
}

std::optional<std::string> ReadLaunchUrl() {
  return std::nullopt;
}

}  // namespace nativeapi::detail::protocol_platform

extern "C" JNIEXPORT void JNICALL
Java_dev_libnativeapi_nativeapi_ProtocolHandlerBridge_nativeAttach(JNIEnv* env,
                                                                   jclass,
                                                                   jobject context) {
  using namespace nativeapi::detail::protocol_platform;
  JavaVM* vm = nullptr;
  if (context && env->GetJavaVM(&vm) == JNI_OK) {
    jobject retained = env->NewGlobalRef(context);
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_context)
      env->DeleteGlobalRef(g_context);
    g_vm = vm;
    g_context = retained;
  }
  nativeapi_protocol_handler_host_attach();
}

extern "C" JNIEXPORT void JNICALL
Java_dev_libnativeapi_nativeapi_ProtocolHandlerBridge_nativeDeliver(JNIEnv* env,
                                                                    jclass,
                                                                    jstring url,
                                                                    jboolean is_launch) {
  if (!url)
    return;
  std::string value;
  try {
    value = nativeapi::android::FromJavaString(env, url);
  } catch (...) {
    return;
  }
  nativeapi_protocol_handler_host_deliver(value.c_str(), is_launch ? 1 : 0);
}
