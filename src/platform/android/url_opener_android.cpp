#include <jni.h>

#include <exception>
#include <memory>
#include <string>
#include <utility>

#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../url_opener.h"
#include "../shared/protocol_link_utils.h"
#include "android_runtime.h"

namespace nativeapi {
namespace {

constexpr jint kFlagActivityNewTask = 0x10000000;
constexpr jint kMatchDefaultOnly = 0x00010000;
constexpr const char* kActionView = "android.intent.action.VIEW";

UrlOpenResult Failure(const std::string& message) {
  UrlOpenResult result;
  result.success = false;
  result.error_code = UrlOpenErrorCode::kInvocationFailed;
  result.error_message = message;
  return result;
}

void InvokeCallbackSafely(const std::function<void(const UrlOpenResult&)>& callback,
                          const UrlOpenResult& result) {
  if (!callback)
    return;
  try {
    callback(result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("UrlOpener", "OpenAsync callback threw: " << e.what());
  } catch (...) {
    NATIVEAPI_LOG_ERROR("UrlOpener", "OpenAsync callback threw an unknown exception");
  }
}

std::string ConsumeJavaExceptionMessage(JNIEnv* env, const char* fallback) {
  if (!env || !env->ExceptionCheck())
    return fallback;
  jthrowable throwable = env->ExceptionOccurred();
  env->ExceptionClear();
  if (!throwable)
    return fallback;

  std::string message = fallback;
  jclass throwable_class = env->GetObjectClass(throwable);
  jmethodID to_string = throwable_class
                            ? env->GetMethodID(throwable_class, "toString", "()Ljava/lang/String;")
                            : nullptr;
  if (!android::ClearException(env) && to_string) {
    auto str_obj = static_cast<jstring>(env->CallObjectMethod(throwable, to_string));
    if (!android::ClearException(env) && str_obj) {
      try {
        std::string extracted = android::FromJavaString(env, str_obj);
        if (!extracted.empty())
          message = std::move(extracted);
      } catch (...) {
      }
      env->DeleteLocalRef(str_obj);
    }
  }
  if (throwable_class)
    env->DeleteLocalRef(throwable_class);
  env->DeleteLocalRef(throwable);
  android::ClearException(env);
  return message;
}

jobject BuildViewIntent(JNIEnv* env,
                        const std::string& raw_url,
                        bool add_new_task,
                        std::string& error_out) {
  if (env->PushLocalFrame(16) != JNI_OK) {
    error_out = ConsumeJavaExceptionMessage(env, "PushLocalFrame failed while building Intent.");
    return nullptr;
  }
  const std::string trimmed = detail::TrimUri(raw_url);
  jobject intent = nullptr;
  jclass uri_class = env->FindClass("android/net/Uri");
  jmethodID uri_parse = uri_class ? env->GetStaticMethodID(uri_class, "parse",
                                                           "(Ljava/lang/String;)Landroid/net/Uri;")
                                  : nullptr;
  jclass intent_class = env->FindClass("android/content/Intent");
  jmethodID intent_init =
      intent_class
          ? env->GetMethodID(intent_class, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V")
          : nullptr;
  jmethodID add_flags =
      intent_class
          ? env->GetMethodID(intent_class, "addFlags", "(I)Landroid/content/Intent;")
          : nullptr;
  if (env->ExceptionCheck() || !uri_parse || !intent_init || !add_flags) {
    error_out = ConsumeJavaExceptionMessage(env, "Failed to resolve Android Intent/Uri classes.");
    return env->PopLocalFrame(nullptr);
  }

  jstring url_str = android::ToJavaString(env, trimmed);
  jstring action_str = android::ToJavaString(env, kActionView);
  if (!url_str || !action_str) {
    error_out = "Failed to encode URL string for Android Intent.";
    return env->PopLocalFrame(nullptr);
  }

  jobject uri = env->CallStaticObjectMethod(uri_class, uri_parse, url_str);
  if (env->ExceptionCheck() || !uri) {
    error_out = ConsumeJavaExceptionMessage(env, "Uri.parse failed for URL.");
    return env->PopLocalFrame(nullptr);
  }

  intent = env->NewObject(intent_class, intent_init, action_str, uri);
  if (env->ExceptionCheck() || !intent) {
    error_out = ConsumeJavaExceptionMessage(env, "Failed to construct ACTION_VIEW Intent.");
    return env->PopLocalFrame(nullptr);
  }

  if (add_new_task) {
    env->CallObjectMethod(intent, add_flags, kFlagActivityNewTask);
    if (env->ExceptionCheck()) {
      error_out = ConsumeJavaExceptionMessage(env, "Intent.addFlags(FLAG_ACTIVITY_NEW_TASK) failed.");
      return env->PopLocalFrame(nullptr);
    }
  }
  return env->PopLocalFrame(intent);
}

UrlOpenResult LaunchUrlOnCurrentThread(const std::string& url) {
  if (!android::IsInitialized()) {
    return Failure("Android runtime is not initialized.");
  }

  android::Environment scope;
  JNIEnv* env = scope.get();
  if (!env) {
    return Failure("Failed to attach JNI environment for URL dispatch.");
  }

  jobject activity = android::AcquireCurrentActivity(env);
  jobject launch_context = activity ? activity : android::ApplicationContext();
  const bool need_new_task = (activity == nullptr);
  if (!launch_context) {
    return Failure("Android Context is unavailable for URL dispatch.");
  }

  std::string build_error;
  jobject intent = BuildViewIntent(env, url, need_new_task, build_error);
  if (!intent) {
    NATIVEAPI_LOG_WARN("UrlOpener", build_error);
    return Failure(build_error);
  }

  jclass context_class = env->GetObjectClass(launch_context);
  jmethodID start_activity =
      context_class
          ? env->GetMethodID(context_class, "startActivity", "(Landroid/content/Intent;)V")
          : nullptr;
  if (env->ExceptionCheck() || !start_activity) {
    const std::string err =
        ConsumeJavaExceptionMessage(env, "Context.startActivity method lookup failed.");
    NATIVEAPI_LOG_WARN("UrlOpener", err);
    return Failure(err);
  }

  env->CallVoidMethod(launch_context, start_activity, intent);
  if (env->ExceptionCheck()) {
    const std::string err =
        ConsumeJavaExceptionMessage(env, "Android startActivity failed to open URL.");
    NATIVEAPI_LOG_WARN("UrlOpener", err);
    return Failure(err);
  }

  UrlOpenResult ok;
  ok.success = true;
  ok.error_code = UrlOpenErrorCode::kNone;
  return ok;
}

class AndroidUrlOpenerImpl final : public UrlOpener::Impl {
 public:
  bool IsSupported() const override { return android::IsInitialized(); }

  bool CanOpen(const std::string& url) const override {
    if (!android::IsInitialized())
      return false;

    android::Environment scope;
    JNIEnv* env = scope.get();
    jobject context = android::ApplicationContext();
    if (!env || !context)
      return false;

    std::string build_error;
    jobject intent = BuildViewIntent(env, url, false, build_error);
    if (!intent) {
      NATIVEAPI_LOG_WARN("UrlOpener", "CanOpen: " << build_error);
      return false;
    }

    jclass context_class = env->GetObjectClass(context);
    jmethodID get_pm = context_class
                           ? env->GetMethodID(context_class, "getPackageManager",
                                              "()Landroid/content/pm/PackageManager;")
                           : nullptr;
    jclass pm_class = env->FindClass("android/content/pm/PackageManager");
    jmethodID query = pm_class ? env->GetMethodID(pm_class, "queryIntentActivities",
                                                  "(Landroid/content/Intent;I)Ljava/util/List;")
                               : nullptr;
    jclass list_class = env->FindClass("java/util/List");
    jmethodID list_size = list_class ? env->GetMethodID(list_class, "size", "()I") : nullptr;
    if (android::ClearException(env) || !get_pm || !query || !list_size) {
      NATIVEAPI_LOG_WARN("UrlOpener", "JNI lookup failed in CanOpen");
      return false;
    }

    jobject pm = env->CallObjectMethod(context, get_pm);
    if (android::ClearException(env) || !pm)
      return false;

    // On Android 11+ (API 30+), PackageManager.queryIntentActivities respects
    // package visibility (<queries> in AndroidManifest.xml).
    jobject matches = env->CallObjectMethod(pm, query, intent, kMatchDefaultOnly);
    if (android::ClearException(env) || !matches)
      return false;

    const jint count = env->CallIntMethod(matches, list_size);
    if (android::ClearException(env))
      return false;
    return count > 0;
  }

  UrlOpenResult Open(const std::string& url) const override {
    if (!android::IsInitialized()) {
      return Failure("Android runtime is not initialized.");
    }
    UrlOpenResult outcome = Failure("Failed to dispatch URL on Android main thread.");
    if (!android::RunSync([&] { outcome = LaunchUrlOnCurrentThread(url); })) {
      return Failure("Failed to run URL dispatch on Android main thread.");
    }
    return outcome;
  }

  void OpenAsync(const std::string& url,
                 std::function<void(const UrlOpenResult&)> callback) const override {
    auto shared_cb =
        std::make_shared<std::function<void(const UrlOpenResult&)>>(std::move(callback));
    if (!android::IsInitialized()) {
      UrlOpenResult err = Failure("Android runtime is not initialized.");
      if (!RunOnMainThread([shared_cb, err] { InvokeCallbackSafely(*shared_cb, err); })) {
        InvokeCallbackSafely(*shared_cb, err);
      }
      return;
    }

    auto dispatch = [url, shared_cb] {
      UrlOpenResult result = LaunchUrlOnCurrentThread(url);
      InvokeCallbackSafely(*shared_cb, result);
    };
    if (!RunOnMainThread(dispatch) && !android::Post(dispatch)) {
      InvokeCallbackSafely(*shared_cb, Failure("Failed to post URL dispatch to main thread."));
    }
  }
};

}  // namespace

UrlOpener::UrlOpener() : pimpl_(std::make_unique<AndroidUrlOpenerImpl>()) {}

UrlOpener::~UrlOpener() = default;

}  // namespace nativeapi
