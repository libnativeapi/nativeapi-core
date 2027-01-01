#include <jni.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

#include "../../foundation/log.h"
#include "../../web_auth_session_dispatch.h"
#include "../shared/web_auth_session_utils.h"
#include "android_runtime.h"

// Android WebAuthSession implementation:
// - Prefers Chrome Custom Tabs via the standard CustomTabsIntent Intent protocol
//   (no AndroidX compile dependency; sets android.support.customtabs.extra.SESSION
//   and Android 15+ androidx.browser.customtabs.extra.ENABLE_EPHEMERAL_BROWSING).
//   Falls back to the default system browser (Intent.ACTION_VIEW) when no Custom
//   Tabs provider is installed.
// - Supports AppAuth double-trampoline via dev.nativeapi.NativeApiWebAuthManagementActivity
//   (launchMode="singleTask", transparent no-UI Activity) when declared in the host
//   manifest: clears the Custom Tab automatically on redirect via
//   FLAG_ACTIVITY_CLEAR_TOP | FLAG_ACTIVITY_SINGLE_TOP and deterministically
//   settles UserCanceled on onResume() without redirect URI.
// - Also works seamlessly without extra manifest Activities via android_runtime V2:
//   registers a priority NewIntent handler ahead of ProtocolHandler so OAuth
//   redirects never pollute ProtocolHandler listeners, plus an ActivityLifecycle
//   onResume observer with a 150ms grace window for deterministic UserCanceled.

namespace nativeapi::detail::web_auth_platform {
namespace {

constexpr const char* kActionView = "android.intent.action.VIEW";
constexpr const char* kCategoryBrowsable = "android.intent.category.BROWSABLE";
constexpr const char* kCustomTabsServiceAction =
    "android.support.customtabs.action.CustomTabsService";
constexpr const char* kExtraCustomTabsSession = "android.support.customtabs.extra.SESSION";
constexpr const char* kExtraEnableEphemeralBrowsing =
    "androidx.browser.customtabs.extra.ENABLE_EPHEMERAL_BROWSING";
constexpr const char* kManagementActivityDotClass =
    "dev.nativeapi.NativeApiWebAuthManagementActivity";
constexpr const char* kExtraAuthIntent = "dev.nativeapi.webauth.EXTRA_AUTH_INTENT";
constexpr const char* kExtraSessionId = "dev.nativeapi.webauth.EXTRA_SESSION_ID";
constexpr jint kFlagActivityNewTask = 0x10000000;
constexpr jint kApiLevelAndroid15 = 35;

struct AndroidSessionContext {
  uint64_t session_id = 0;
  WebAuthCallbackTarget target;
  std::shared_ptr<WebAuthActiveRun> run;
  uint64_t new_intent_token = 0;
  uint64_t lifecycle_token = 0;
  bool uses_management_activity = false;
  std::atomic<bool> saw_pause{false};
  std::atomic<bool> cleaned{false};
  WebAuthCancelableGraceTimer resume_timer;
};

std::mutex g_android_session_mutex;
std::shared_ptr<AndroidSessionContext> g_active_android_session;

int GetAndroidSdkInt(JNIEnv* env) {
  if (!env) {
    return 0;
  }
  jclass version_cls = env->FindClass("android/os/Build$VERSION");
  if (android::ClearException(env) || !version_cls) {
    return 0;
  }
  jfieldID sdk_field = env->GetStaticFieldID(version_cls, "SDK_INT", "I");
  if (android::ClearException(env) || !sdk_field) {
    env->DeleteLocalRef(version_cls);
    return 0;
  }
  const jint sdk = env->GetStaticIntField(version_cls, sdk_field);
  android::ClearException(env);
  env->DeleteLocalRef(version_cls);
  return static_cast<int>(sdk);
}

std::string ResolveCustomTabsPackage(JNIEnv* env, jobject context) {
  if (!env || !context) {
    return {};
  }
  if (env->PushLocalFrame(32) != JNI_OK) {
    android::ClearException(env);
    return {};
  }

  std::string chosen;
  jclass context_cls = env->GetObjectClass(context);
  jmethodID get_pm = context_cls ? env->GetMethodID(context_cls, "getPackageManager",
                                                    "()Landroid/content/pm/PackageManager;")
                                 : nullptr;
  jobject pm = (!android::ClearException(env) && get_pm)
                   ? env->CallObjectMethod(context, get_pm)
                   : nullptr;

  jclass intent_cls = env->FindClass("android/content/Intent");
  jmethodID intent_ctor =
      intent_cls ? env->GetMethodID(intent_cls, "<init>", "(Ljava/lang/String;)V") : nullptr;
  jclass pm_cls = env->FindClass("android/content/pm/PackageManager");
  jmethodID query_services =
      pm_cls ? env->GetMethodID(pm_cls, "queryIntentServices",
                                "(Landroid/content/Intent;I)Ljava/util/List;")
             : nullptr;
  jclass list_cls = env->FindClass("java/util/List");
  jmethodID list_size = list_cls ? env->GetMethodID(list_cls, "size", "()I") : nullptr;
  jmethodID list_get =
      list_cls ? env->GetMethodID(list_cls, "get", "(I)Ljava/lang/Object;") : nullptr;
  jclass resolve_cls = env->FindClass("android/content/pm/ResolveInfo");
  jfieldID service_info_field =
      resolve_cls
          ? env->GetFieldID(resolve_cls, "serviceInfo", "Landroid/content/pm/ServiceInfo;")
          : nullptr;
  jclass pkg_item_cls = env->FindClass("android/content/pm/PackageItemInfo");
  jfieldID package_name_field =
      pkg_item_cls ? env->GetFieldID(pkg_item_cls, "packageName", "Ljava/lang/String;") : nullptr;

  if (!android::ClearException(env) && pm && intent_ctor && query_services && list_size &&
      list_get && service_info_field && package_name_field) {
    jstring action = android::ToJavaString(env, kCustomTabsServiceAction);
    jobject service_intent = action ? env->NewObject(intent_cls, intent_ctor, action) : nullptr;
    jobject services = (!android::ClearException(env) && service_intent)
                           ? env->CallObjectMethod(pm, query_services, service_intent, 0)
                           : nullptr;
    if (!android::ClearException(env) && services) {
      const jint count = env->CallIntMethod(services, list_size);
      if (!android::ClearException(env) && count > 0) {
        for (jint i = 0; i < count; ++i) {
          jobject ri = env->CallObjectMethod(services, list_get, i);
          if (android::ClearException(env) || !ri) {
            continue;
          }
          jobject si = env->GetObjectField(ri, service_info_field);
          if (android::ClearException(env) || !si) {
            continue;
          }
          auto pkg_str = static_cast<jstring>(env->GetObjectField(si, package_name_field));
          if (android::ClearException(env) || !pkg_str) {
            continue;
          }
          std::string pkg;
          try {
            pkg = android::FromJavaString(env, pkg_str);
          } catch (...) {
            pkg.clear();
          }
          if (pkg.empty()) {
            continue;
          }
          if (chosen.empty()) {
            chosen = pkg;
          }
          if (pkg == "com.android.chrome") {
            chosen = pkg;
            break;
          }
        }
      }
    }
  }

  android::ClearException(env);
  env->PopLocalFrame(nullptr);
  return chosen;
}

jobject BuildAuthBrowserIntent(JNIEnv* env,
                               jobject context,
                               const WebAuthStartRequest& request,
                               bool add_new_task,
                               bool& browser_available_out) {
  browser_available_out = false;
  jclass uri_cls = env->FindClass("android/net/Uri");
  jmethodID uri_parse = uri_cls ? env->GetStaticMethodID(uri_cls, "parse",
                                                         "(Ljava/lang/String;)Landroid/net/Uri;")
                                : nullptr;
  jclass intent_cls = env->FindClass("android/content/Intent");
  jmethodID intent_ctor =
      intent_cls ? env->GetMethodID(intent_cls, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V")
                 : nullptr;
  jmethodID add_category =
      intent_cls ? env->GetMethodID(intent_cls, "addCategory",
                                    "(Ljava/lang/String;)Landroid/content/Intent;")
                 : nullptr;
  jmethodID set_package =
      intent_cls ? env->GetMethodID(intent_cls, "setPackage",
                                    "(Ljava/lang/String;)Landroid/content/Intent;")
                 : nullptr;
  jmethodID put_extras =
      intent_cls ? env->GetMethodID(intent_cls, "putExtras",
                                    "(Landroid/os/Bundle;)Landroid/content/Intent;")
                 : nullptr;
  jmethodID put_bool_extra =
      intent_cls ? env->GetMethodID(intent_cls, "putExtra",
                                    "(Ljava/lang/String;Z)Landroid/content/Intent;")
                 : nullptr;
  jmethodID add_flags =
      intent_cls ? env->GetMethodID(intent_cls, "addFlags", "(I)Landroid/content/Intent;")
                 : nullptr;
  if (android::ClearException(env) || !uri_parse || !intent_ctor || !add_category || !set_package ||
      !put_extras || !put_bool_extra || !add_flags) {
    return nullptr;
  }

  jstring url_jstr = android::ToJavaString(env, request.auth_url);
  jstring action_jstr = android::ToJavaString(env, kActionView);
  jstring browsable_jstr = android::ToJavaString(env, kCategoryBrowsable);
  jobject uri = url_jstr ? env->CallStaticObjectMethod(uri_cls, uri_parse, url_jstr) : nullptr;
  if (android::ClearException(env) || !uri || !action_jstr || !browsable_jstr) {
    return nullptr;
  }

  jobject intent = env->NewObject(intent_cls, intent_ctor, action_jstr, uri);
  if (android::ClearException(env) || !intent) {
    return nullptr;
  }
  env->CallObjectMethod(intent, add_category, browsable_jstr);
  android::ClearException(env);

  const std::string custom_tabs_pkg = ResolveCustomTabsPackage(env, context);
  if (!custom_tabs_pkg.empty()) {
    jstring pkg_jstr = android::ToJavaString(env, custom_tabs_pkg);
    if (pkg_jstr) {
      env->CallObjectMethod(intent, set_package, pkg_jstr);
      android::ClearException(env);
    }

    jclass bundle_cls = env->FindClass("android/os/Bundle");
    jmethodID bundle_ctor = bundle_cls ? env->GetMethodID(bundle_cls, "<init>", "()V") : nullptr;
    jmethodID put_binder =
        bundle_cls
            ? env->GetMethodID(bundle_cls, "putBinder", "(Ljava/lang/String;Landroid/os/IBinder;)V")
            : nullptr;
    if (!android::ClearException(env) && bundle_ctor && put_binder) {
      jobject extras = env->NewObject(bundle_cls, bundle_ctor);
      jstring session_key = android::ToJavaString(env, kExtraCustomTabsSession);
      if (!android::ClearException(env) && extras && session_key) {
        env->CallVoidMethod(extras, put_binder, session_key, nullptr);
        if (!android::ClearException(env)) {
          env->CallObjectMethod(intent, put_extras, extras);
          android::ClearException(env);
        }
      }
    }

    if (request.prefers_ephemeral && GetAndroidSdkInt(env) >= kApiLevelAndroid15) {
      jstring ephemeral_key = android::ToJavaString(env, kExtraEnableEphemeralBrowsing);
      if (ephemeral_key) {
        env->CallObjectMethod(intent, put_bool_extra, ephemeral_key, JNI_TRUE);
        android::ClearException(env);
      }
    }
  }

  if (add_new_task) {
    env->CallObjectMethod(intent, add_flags, kFlagActivityNewTask);
    android::ClearException(env);
  }

  // Verify at least one browser Activity can handle the intent.
  jclass context_cls = env->GetObjectClass(context);
  jmethodID get_pm = context_cls ? env->GetMethodID(context_cls, "getPackageManager",
                                                    "()Landroid/content/pm/PackageManager;")
                                 : nullptr;
  jobject pm = (!android::ClearException(env) && get_pm)
                   ? env->CallObjectMethod(context, get_pm)
                   : nullptr;
  jmethodID resolve_activity =
      intent_cls ? env->GetMethodID(intent_cls, "resolveActivity",
                                    "(Landroid/content/pm/PackageManager;)Landroid/content/ComponentName;")
                 : nullptr;
  if (!android::ClearException(env) && pm && resolve_activity) {
    jobject component = env->CallObjectMethod(intent, resolve_activity, pm);
    if (!android::ClearException(env) && component != nullptr) {
      browser_available_out = true;
    }
  }
  android::ClearException(env);
  return intent;
}

jobject TryBuildManagementIntent(JNIEnv* env,
                                 jobject context,
                                 jobject browser_intent,
                                 uint64_t session_id,
                                 bool add_new_task) {
  jclass context_cls = env->GetObjectClass(context);
  jmethodID get_pkg =
      context_cls ? env->GetMethodID(context_cls, "getPackageName", "()Ljava/lang/String;")
                  : nullptr;
  jmethodID get_pm = context_cls ? env->GetMethodID(context_cls, "getPackageManager",
                                                    "()Landroid/content/pm/PackageManager;")
                                 : nullptr;
  jobject pkg_name = (!android::ClearException(env) && get_pkg)
                         ? env->CallObjectMethod(context, get_pkg)
                         : nullptr;
  jobject pm = (!android::ClearException(env) && get_pm)
                   ? env->CallObjectMethod(context, get_pm)
                   : nullptr;

  jclass intent_cls = env->FindClass("android/content/Intent");
  jmethodID intent_ctor = intent_cls ? env->GetMethodID(intent_cls, "<init>", "()V") : nullptr;
  jmethodID set_class_name =
      intent_cls ? env->GetMethodID(intent_cls, "setClassName",
                                    "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;")
                 : nullptr;
  jmethodID resolve_activity =
      intent_cls ? env->GetMethodID(intent_cls, "resolveActivity",
                                    "(Landroid/content/pm/PackageManager;)Landroid/content/ComponentName;")
                 : nullptr;
  jmethodID put_parcelable =
      intent_cls ? env->GetMethodID(intent_cls, "putExtra",
                                    "(Ljava/lang/String;Landroid/os/Parcelable;)Landroid/content/Intent;")
                 : nullptr;
  jmethodID put_long =
      intent_cls ? env->GetMethodID(intent_cls, "putExtra",
                                    "(Ljava/lang/String;J)Landroid/content/Intent;")
                 : nullptr;
  jmethodID add_flags =
      intent_cls ? env->GetMethodID(intent_cls, "addFlags", "(I)Landroid/content/Intent;")
                 : nullptr;

  if (android::ClearException(env) || !pkg_name || !pm || !intent_ctor || !set_class_name ||
      !resolve_activity || !put_parcelable || !put_long || !add_flags) {
    return nullptr;
  }

  jobject mgmt_intent = env->NewObject(intent_cls, intent_ctor);
  jstring cls_name = android::ToJavaString(env, kManagementActivityDotClass);
  if (android::ClearException(env) || !mgmt_intent || !cls_name) {
    return nullptr;
  }

  env->CallObjectMethod(mgmt_intent, set_class_name, pkg_name, cls_name);
  if (android::ClearException(env)) {
    return nullptr;
  }

  jobject resolved = env->CallObjectMethod(mgmt_intent, resolve_activity, pm);
  if (android::ClearException(env) || !resolved) {
    return nullptr;
  }

  jstring extra_intent_key = android::ToJavaString(env, kExtraAuthIntent);
  jstring extra_id_key = android::ToJavaString(env, kExtraSessionId);
  if (!extra_intent_key || !extra_id_key) {
    return nullptr;
  }

  env->CallObjectMethod(mgmt_intent, put_parcelable, extra_intent_key, browser_intent);
  env->CallObjectMethod(mgmt_intent, put_long, extra_id_key, static_cast<jlong>(session_id));
  if (add_new_task) {
    env->CallObjectMethod(mgmt_intent, add_flags, kFlagActivityNewTask);
  }
  if (android::ClearException(env)) {
    return nullptr;
  }
  return mgmt_intent;
}

jclass LoadAppClass(JNIEnv* env, const char* dot_class_name) {
  if (!env || !dot_class_name) {
    return nullptr;
  }
  jobject app_ctx = android::ApplicationContext();
  if (!app_ctx) {
    return nullptr;
  }
  jclass ctx_cls = env->GetObjectClass(app_ctx);
  jmethodID get_loader =
      ctx_cls ? env->GetMethodID(ctx_cls, "getClassLoader", "()Ljava/lang/ClassLoader;") : nullptr;
  jobject loader = (!android::ClearException(env) && get_loader)
                       ? env->CallObjectMethod(app_ctx, get_loader)
                       : nullptr;
  jclass loader_cls = loader ? env->GetObjectClass(loader) : nullptr;
  jmethodID load_class =
      loader_cls
          ? env->GetMethodID(loader_cls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;")
          : nullptr;
  jstring name_jstr =
      (!android::ClearException(env) && load_class) ? android::ToJavaString(env, dot_class_name)
                                                    : nullptr;
  jclass loaded =
      name_jstr ? static_cast<jclass>(env->CallObjectMethod(loader, load_class, name_jstr))
                : nullptr;
  if (android::ClearException(env)) {
    loaded = nullptr;
  }
  return loaded;
}

void NotifyManagementActivityFinish(uint64_t session_id) {
  android::Post([session_id]() {
    android::Environment scope;
    JNIEnv* env = scope.get();
    if (!env) {
      return;
    }
    // Native ALooper threads have no Java stack frame, so env->FindClass falls back
    // to BootClassLoader and cannot locate app DEX classes; load via ApplicationContext.
    jclass mgmt_cls = LoadAppClass(env, kManagementActivityDotClass);
    if (!mgmt_cls) {
      return;
    }
    jmethodID finish_method = env->GetStaticMethodID(mgmt_cls, "finishActiveSession", "(J)V");
    if (!android::ClearException(env) && finish_method) {
      env->CallStaticVoidMethod(mgmt_cls, finish_method, static_cast<jlong>(session_id));
      android::ClearException(env);
    }
  });
}

void CleanupAndroidSession(const std::shared_ptr<AndroidSessionContext>& ctx,
                           bool finish_management_activity) {
  if (!ctx || ctx->cleaned.exchange(true, std::memory_order_acq_rel)) {
    return;
  }
  ctx->resume_timer.Cancel();
  if (ctx->new_intent_token != 0) {
    android::RemoveNewIntentHandler(ctx->new_intent_token);
    ctx->new_intent_token = 0;
  }
  if (ctx->lifecycle_token != 0) {
    android::RemoveActivityLifecycleHandler(ctx->lifecycle_token);
    ctx->lifecycle_token = 0;
  }
  {
    std::lock_guard<std::mutex> lock(g_android_session_mutex);
    if (g_active_android_session && g_active_android_session->session_id == ctx->session_id) {
      g_active_android_session.reset();
    }
  }
  if (finish_management_activity && ctx->uses_management_activity) {
    NotifyManagementActivityFinish(ctx->session_id);
  }
}

std::string ExtractIntentViewUri(JNIEnv* env, jobject intent) {
  if (!env || !intent) {
    return {};
  }
  if (env->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(env);
    return {};
  }
  std::string url;
  jclass intent_cls = env->GetObjectClass(intent);
  jmethodID get_action =
      intent_cls ? env->GetMethodID(intent_cls, "getAction", "()Ljava/lang/String;") : nullptr;
  jmethodID get_data_string =
      intent_cls ? env->GetMethodID(intent_cls, "getDataString", "()Ljava/lang/String;") : nullptr;
  if (!android::ClearException(env) && get_action && get_data_string) {
    auto action_obj = static_cast<jstring>(env->CallObjectMethod(intent, get_action));
    auto data_obj = static_cast<jstring>(env->CallObjectMethod(intent, get_data_string));
    if (!android::ClearException(env) && data_obj) {
      std::string action;
      if (action_obj) {
        try {
          action = android::FromJavaString(env, action_obj);
        } catch (...) {
        }
      }
      if (action.empty() || action == kActionView) {
        try {
          url = TrimUri(android::FromJavaString(env, data_obj));
        } catch (...) {
          url.clear();
        }
      }
    }
  }
  android::ClearException(env);
  env->PopLocalFrame(nullptr);
  return url;
}

bool HandleRedirectUriFromJava(uint64_t session_id, const std::string& uri) {
  std::shared_ptr<AndroidSessionContext> ctx;
  {
    std::lock_guard<std::mutex> lock(g_android_session_mutex);
    if (g_active_android_session &&
        (session_id == 0 || g_active_android_session->session_id == session_id)) {
      ctx = g_active_android_session;
    }
  }
  if (!ctx || ctx->run->IsSettled()) {
    return false;
  }
  const std::string trimmed = TrimUri(uri);
  if (!MatchesWebAuthCallback(trimmed, ctx->target)) {
    return false;
  }
  CleanupAndroidSession(ctx, /*finish_management_activity=*/false);
  WebAuthResult result;
  result.status = WebAuthStatus::Completed;
  result.callback_url = trimmed;
  ctx->run->Complete(std::move(result), /*invoke_platform_cancel=*/false,
                     /*prefer_async_delivery=*/true);
  return true;
}

void HandleCancelFromJava(uint64_t session_id) {
  std::shared_ptr<AndroidSessionContext> ctx;
  {
    std::lock_guard<std::mutex> lock(g_android_session_mutex);
    if (g_active_android_session &&
        (session_id == 0 || g_active_android_session->session_id == session_id)) {
      ctx = g_active_android_session;
    }
  }
  if (!ctx || ctx->run->IsSettled()) {
    return;
  }
  CleanupAndroidSession(ctx, /*finish_management_activity=*/false);
  WebAuthResult result;
  result.status = WebAuthStatus::UserCanceled;
  result.error_message = "User canceled authentication in browser.";
  ctx->run->Complete(std::move(result), /*invoke_platform_cancel=*/false,
                     /*prefer_async_delivery=*/true);
}

}  // namespace

bool IsSupported() {
  return android::IsInitialized();
}

bool IsEphemeralSupported() {
  if (!android::IsInitialized()) {
    return false;
  }
  android::Environment scope;
  JNIEnv* env = scope.get();
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    return false;
  }
  return GetAndroidSdkInt(env) >= kApiLevelAndroid15 &&
         !ResolveCustomTabsPackage(env, context).empty();
}

bool Start(const WebAuthStartRequest& request,
           std::shared_ptr<WebAuthActiveRun> run,
           WebAuthResult& sync_failure_result) {
  if (!android::IsInitialized()) {
    sync_failure_result.status = WebAuthStatus::BrowserUnavailable;
    sync_failure_result.error_message = "Android runtime is not initialized.";
    return false;
  }

  auto ctx = std::make_shared<AndroidSessionContext>();
  ctx->session_id = request.session_id;
  ctx->target = request.callback_target;
  ctx->run = run;

  bool launched = false;
  const bool ran = android::RunSync([&] {
    android::Environment scope;
    JNIEnv* env = scope.get();
    if (!env) {
      sync_failure_result.status = WebAuthStatus::Failed;
      sync_failure_result.error_message = "Failed to acquire JNIEnv for WebAuthSession.";
      return;
    }

    jobject activity = android::AcquireCurrentActivity(env);
    jobject launch_context = activity ? activity : android::ApplicationContext();
    const bool need_new_task = (activity == nullptr);
    if (!launch_context) {
      sync_failure_result.status = WebAuthStatus::PresentationContextMissing;
      sync_failure_result.error_message = "Android Context is unavailable.";
      return;
    }

    bool browser_available = false;
    // ManagementActivity starts the browser inside its own task stack, so the
    // inner browser intent should NOT set FLAG_ACTIVITY_NEW_TASK when wrapped.
    jobject browser_intent_for_mgmt =
        BuildAuthBrowserIntent(env, launch_context, request, /*add_new_task=*/false,
                               browser_available);
    if (!browser_intent_for_mgmt || !browser_available) {
      sync_failure_result.status = WebAuthStatus::BrowserUnavailable;
      sync_failure_result.error_message =
          "No browser or Custom Tabs provider is available to handle auth_url.";
      return;
    }

    jobject mgmt_intent = TryBuildManagementIntent(env, launch_context, browser_intent_for_mgmt,
                                                   request.session_id, need_new_task);
    jobject intent_to_start = nullptr;
    if (mgmt_intent) {
      ctx->uses_management_activity = true;
      intent_to_start = mgmt_intent;
    } else {
      ctx->uses_management_activity = false;
      if (need_new_task) {
        jclass intent_cls = env->FindClass("android/content/Intent");
        jmethodID add_flags =
            intent_cls ? env->GetMethodID(intent_cls, "addFlags", "(I)Landroid/content/Intent;")
                       : nullptr;
        if (!android::ClearException(env) && add_flags) {
          env->CallObjectMethod(browser_intent_for_mgmt, add_flags, kFlagActivityNewTask);
          android::ClearException(env);
        }
      }
      intent_to_start = browser_intent_for_mgmt;
    }

    // Install priority NewIntent handler ahead of ProtocolHandler before starting
    // the browser so matching OAuth redirects are always isolated.
    ctx->new_intent_token = android::PrependNewIntentHandler(
        [ctx](JNIEnv* intent_env, jobject intent, bool) -> bool {
          if (ctx->run->IsSettled()) {
            return false;
          }
          const std::string uri = ExtractIntentViewUri(intent_env, intent);
          if (uri.empty() || !MatchesWebAuthCallback(uri, ctx->target)) {
            return false;
          }
          CleanupAndroidSession(ctx, /*finish_management_activity=*/true);
          WebAuthResult result;
          result.status = WebAuthStatus::Completed;
          result.callback_url = uri;
          ctx->run->Complete(std::move(result), /*invoke_platform_cancel=*/false,
                             /*prefer_async_delivery=*/true);
          return true;
        });

    // When ManagementActivity is not declared by the host, monitor host Activity
    // Paused -> Resumed transitions to detect browser dismissal deterministically.
    if (!ctx->uses_management_activity) {
      ctx->lifecycle_token = android::AddActivityLifecycleHandler(
          [ctx](JNIEnv*, jobject, android::ActivityLifecycle event) {
            if (ctx->run->IsSettled()) {
              return;
            }
            if (event == android::ActivityLifecycle::Paused ||
                event == android::ActivityLifecycle::Stopped) {
              ctx->saw_pause.store(true, std::memory_order_release);
            } else if (event == android::ActivityLifecycle::Resumed &&
                       ctx->saw_pause.load(std::memory_order_acquire)) {
              ctx->resume_timer.Arm(std::chrono::milliseconds(150), [ctx]() {
                if (ctx->run->IsSettled()) {
                  return;
                }
                CleanupAndroidSession(ctx, /*finish_management_activity=*/false);
                WebAuthResult canceled;
                canceled.status = WebAuthStatus::UserCanceled;
                canceled.error_message = "Authentication browser was closed before redirect.";
                ctx->run->Complete(std::move(canceled), /*invoke_platform_cancel=*/false,
                                   /*prefer_async_delivery=*/true);
              });
            }
          });
    }

    {
      std::lock_guard<std::mutex> lock(g_android_session_mutex);
      g_active_android_session = ctx;
    }

    run->SetPlatformCancel([ctx]() {
      CleanupAndroidSession(ctx, /*finish_management_activity=*/true);
    });

    jclass context_cls = env->GetObjectClass(launch_context);
    jmethodID start_activity =
        context_cls ? env->GetMethodID(context_cls, "startActivity", "(Landroid/content/Intent;)V")
                    : nullptr;
    if (android::ClearException(env) || !start_activity) {
      CleanupAndroidSession(ctx, /*finish_management_activity=*/false);
      sync_failure_result.status = WebAuthStatus::Failed;
      sync_failure_result.error_message = "Context.startActivity lookup failed.";
      return;
    }

    env->CallVoidMethod(launch_context, start_activity, intent_to_start);
    if (android::ClearException(env)) {
      CleanupAndroidSession(ctx, /*finish_management_activity=*/false);
      sync_failure_result.status = WebAuthStatus::BrowserUnavailable;
      sync_failure_result.error_message = "startActivity failed to launch authentication browser.";
      return;
    }

    launched = true;
  });

  if (!ran && !launched) {
    CleanupAndroidSession(ctx, /*finish_management_activity=*/false);
    sync_failure_result.status = WebAuthStatus::Failed;
    sync_failure_result.error_message = "Failed to execute WebAuthSession launch on Android UI thread.";
    return false;
  }
  return launched;
}

}  // namespace nativeapi::detail::web_auth_platform

extern "C" JNIEXPORT jboolean JNICALL
Java_dev_nativeapi_NativeApiWebAuthManagementActivity_nativeOnRedirect(JNIEnv* env,
                                                                       jclass,
                                                                       jlong session_id,
                                                                       jstring uri) {
  if (!uri) {
    return JNI_FALSE;
  }
  std::string url;
  try {
    url = nativeapi::android::FromJavaString(env, uri);
  } catch (...) {
    return JNI_FALSE;
  }
  return nativeapi::detail::web_auth_platform::HandleRedirectUriFromJava(
             static_cast<uint64_t>(session_id), url)
             ? JNI_TRUE
             : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiWebAuthManagementActivity_nativeOnCanceled(JNIEnv*,
                                                                       jclass,
                                                                       jlong session_id) {
  nativeapi::detail::web_auth_platform::HandleCancelFromJava(static_cast<uint64_t>(session_id));
}
