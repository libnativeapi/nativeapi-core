#include "../../in_app_review.h"

#include <jni.h>

#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include "../../foundation/log.h"
#include "../in_app_review_utils.h"
#include "android_runtime.h"

namespace nativeapi {
namespace {

constexpr jint kFlagActivityNewTask = 0x10000000;
constexpr jlong kRequestFlowTimeoutSeconds = 15;
constexpr jlong kLaunchFlowTimeoutSeconds = 60;

// RAII wrapper for a JNI global reference safely released across threads.
class GlobalRef {
 public:
  GlobalRef() = default;
  GlobalRef(JNIEnv* env, jobject local_ref) {
    if (env && local_ref) {
      ref_ = env->NewGlobalRef(local_ref);
    }
  }
  ~GlobalRef() {
    if (!ref_) {
      return;
    }
    android::Environment env;
    if (env) {
      env.get()->DeleteGlobalRef(ref_);
    }
    ref_ = nullptr;
  }

  GlobalRef(const GlobalRef&) = delete;
  GlobalRef& operator=(const GlobalRef&) = delete;

  jobject get() const { return ref_; }
  explicit operator bool() const { return ref_ != nullptr; }

 private:
  jobject ref_ = nullptr;
};

void ResolveOnMainThread(std::shared_ptr<detail::in_app_review::OnceCallback> once, bool success) {
  if (!once) {
    return;
  }
  if (android::IsMainLooperThread()) {
    once->Resolve(success);
    return;
  }
  if (!android::Post([once, success]() { once->Resolve(success); })) {
    once->Resolve(success);
  }
}

// Loads an application class through Context.getClassLoader().loadClass(name)
// so dynamic reflection works from both UI and worker threads without relying
// on the boot ClassLoader.
jclass LoadAppClass(JNIEnv* env, jobject context, const char* dot_class_name) {
  if (!env || !context || !dot_class_name) {
    return nullptr;
  }
  if (env->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(env);
    return nullptr;
  }
  jobject loaded = nullptr;
  jclass context_class = env->GetObjectClass(context);
  if (context_class && !android::ClearException(env)) {
    jmethodID get_loader =
        env->GetMethodID(context_class, "getClassLoader", "()Ljava/lang/ClassLoader;");
    if (get_loader && !android::ClearException(env)) {
      jobject class_loader = env->CallObjectMethod(context, get_loader);
      if (class_loader && !android::ClearException(env)) {
        jclass loader_class = env->GetObjectClass(class_loader);
        if (loader_class && !android::ClearException(env)) {
          jmethodID load_class = env->GetMethodID(loader_class, "loadClass",
                                                  "(Ljava/lang/String;)Ljava/lang/Class;");
          if (load_class && !android::ClearException(env)) {
            jstring name_str = android::ToJavaString(env, dot_class_name);
            if (name_str && !android::ClearException(env)) {
              loaded = env->CallObjectMethod(class_loader, load_class, name_str);
              if (android::ClearException(env)) {
                loaded = nullptr;
              }
            }
          }
        }
      }
    }
  }
  return reinterpret_cast<jclass>(env->PopLocalFrame(loaded));
}

std::string ReadPackageNameFromCmdline() {
  FILE* file = std::fopen("/proc/self/cmdline", "r");
  if (!file) {
    return {};
  }
  char buffer[256] = {0};
  const size_t length = std::fread(buffer, 1, sizeof(buffer) - 1, file);
  std::fclose(file);
  if (length == 0) {
    return {};
  }
  std::string name(buffer);
  const size_t colon = name.find(':');
  if (colon != std::string::npos) {
    name.resize(colon);
  }
  return name;
}

std::string ResolveCurrentPackageName(JNIEnv* env, jobject context) {
  if (env && context) {
    jclass context_class = env->GetObjectClass(context);
    jmethodID get_pkg =
        context_class ? env->GetMethodID(context_class, "getPackageName", "()Ljava/lang/String;")
                      : nullptr;
    if (!android::ClearException(env) && get_pkg) {
      jobject pkg_obj = env->CallObjectMethod(context, get_pkg);
      if (!android::ClearException(env) && pkg_obj) {
        std::string pkg = android::FromJavaString(env, static_cast<jstring>(pkg_obj));
        if (!pkg.empty()) {
          return pkg;
        }
      }
    }
  }
  return ReadPackageNameFromCmdline();
}

bool LaunchViewIntent(JNIEnv* env, jobject starter, const std::string& url, bool add_new_task) {
  if (!env || !starter || url.empty()) {
    return false;
  }
  if (env->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(env);
    return false;
  }
  bool ok = false;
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
      intent_class ? env->GetMethodID(intent_class, "addFlags", "(I)Landroid/content/Intent;")
                   : nullptr;
  jclass starter_class = env->GetObjectClass(starter);
  jmethodID start_activity =
      starter_class ? env->GetMethodID(starter_class, "startActivity",
                                       "(Landroid/content/Intent;)V")
                    : nullptr;
  if (!android::ClearException(env) && uri_parse && intent_init && start_activity) {
    jstring uri_str = android::ToJavaString(env, url);
    jobject uri = uri_str ? env->CallStaticObjectMethod(uri_class, uri_parse, uri_str) : nullptr;
    jstring action = android::ToJavaString(env, "android.intent.action.VIEW");
    if (!android::ClearException(env) && uri && action) {
      jobject intent = env->NewObject(intent_class, intent_init, action, uri);
      if (!android::ClearException(env) && intent) {
        bool flags_ok = true;
        if (add_new_task && add_flags) {
          env->CallObjectMethod(intent, add_flags, kFlagActivityNewTask);
          flags_ok = !android::ClearException(env);
        }
        if (flags_ok) {
          env->CallVoidMethod(starter, start_activity, intent);
          ok = !android::ClearException(env);
        }
      }
    }
  }
  env->PopLocalFrame(nullptr);
  return ok;
}

// Awaits a Google Play Services or Play Core Task on a worker thread via
// Tasks.await(task, timeout, TimeUnit.SECONDS) (with fallback to Tasks.await(task)).
// On success returns true and optionally sets `out_result` (may be nullptr for Task<Void>).
bool AwaitTask(JNIEnv* env,
               jobject app_context,
               jobject task,
               bool use_gms_tasks,
               jlong timeout_seconds,
               jobject* out_result) {
  if (out_result) {
    *out_result = nullptr;
  }
  if (!env || !app_context || !task) {
    return false;
  }
  if (env->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(env);
    return false;
  }

  const char* tasks_class_name = use_gms_tasks ? "com.google.android.gms.tasks.Tasks"
                                               : "com.google.android.play.core.tasks.Tasks";
  const char* task_sig = use_gms_tasks ? "Lcom/google/android/gms/tasks/Task;"
                                       : "Lcom/google/android/play/core/tasks/Task;";
  jclass tasks_class = LoadAppClass(env, app_context, tasks_class_name);
  if (!tasks_class) {
    env->PopLocalFrame(nullptr);
    return false;
  }

  bool ok = false;
  jobject result = nullptr;
  const std::string timed_sig =
      std::string("(") + task_sig + "JLjava/util/concurrent/TimeUnit;)Ljava/lang/Object;";
  jmethodID await_timed = env->GetStaticMethodID(tasks_class, "await", timed_sig.c_str());
  bool attempted_timed = false;
  if (!android::ClearException(env) && await_timed) {
    jclass time_unit_class = env->FindClass("java/util/concurrent/TimeUnit");
    jfieldID seconds_field =
        time_unit_class
            ? env->GetStaticFieldID(time_unit_class, "SECONDS", "Ljava/util/concurrent/TimeUnit;")
            : nullptr;
    jobject seconds_unit = (!android::ClearException(env) && seconds_field)
                               ? env->GetStaticObjectField(time_unit_class, seconds_field)
                               : nullptr;
    if (!android::ClearException(env) && seconds_unit) {
      attempted_timed = true;
      result =
          env->CallStaticObjectMethod(tasks_class, await_timed, task, timeout_seconds, seconds_unit);
      if (android::ClearException(env)) {
        result = nullptr;
      } else {
        ok = true;
      }
    }
  }

  if (!attempted_timed) {
    const std::string untimed_sig = std::string("(") + task_sig + ")Ljava/lang/Object;";
    jmethodID await_untimed = env->GetStaticMethodID(tasks_class, "await", untimed_sig.c_str());
    if (!android::ClearException(env) && await_untimed) {
      result = env->CallStaticObjectMethod(tasks_class, await_untimed, task);
      if (android::ClearException(env)) {
        result = nullptr;
      } else {
        ok = true;
      }
    }
  }

  jobject popped = env->PopLocalFrame(ok && out_result ? result : nullptr);
  if (ok && out_result) {
    *out_result = popped;
  }
  return ok;
}

bool IsTaskSuccessful(JNIEnv* env, jobject task) {
  if (!env || !task) {
    return false;
  }
  jclass task_class = env->GetObjectClass(task);
  jmethodID is_successful =
      task_class ? env->GetMethodID(task_class, "isSuccessful", "()Z") : nullptr;
  if (android::ClearException(env) || !is_successful) {
    return false;
  }
  const jboolean ok = env->CallBooleanMethod(task, is_successful);
  return !android::ClearException(env) && ok == JNI_TRUE;
}

}  // namespace

class InAppReview::Impl {
 public:
  void RequestReview(std::function<void(bool)> callback) {
    auto once = std::make_shared<detail::in_app_review::OnceCallback>(std::move(callback));
    if (!android::IsInitialized()) {
      NATIVEAPI_LOG_WARN("InAppReview", "Android runtime is not initialized");
      once->Resolve(false);
      return;
    }

    const bool posted = android::Post([once]() {
      android::Environment env;
      jobject app_context = android::ApplicationContext();
      jobject activity = env ? android::AcquireCurrentActivity(env.get()) : nullptr;
      if (!env || !app_context || !activity) {
        NATIVEAPI_LOG_WARN("InAppReview",
                           "RequestReview requires an initialized Android context and active Activity");
        once->Resolve(false);
        return;
      }

      // Dynamically probe Google Play In-App Review. On devices/APKs without
      // Play Core Review (e.g. non-GMS distributions), gracefully return false
      // so callers can direct the user to OpenStoreListing().
      jclass factory_class = LoadAppClass(
          env.get(), app_context, "com.google.android.play.core.review.ReviewManagerFactory");
      if (!factory_class) {
        NATIVEAPI_LOG_INFO(
            "InAppReview",
            "Play In-App Review library not found; falling back to false for RequestReview");
        once->Resolve(false);
        return;
      }

      jmethodID create_method = env.get()->GetStaticMethodID(
          factory_class, "create",
          "(Landroid/content/Context;)Lcom/google/android/play/core/review/ReviewManager;");
      if (android::ClearException(env.get()) || !create_method) {
        once->Resolve(false);
        return;
      }

      jobject manager = env.get()->CallStaticObjectMethod(factory_class, create_method, app_context);
      if (android::ClearException(env.get()) || !manager) {
        once->Resolve(false);
        return;
      }

      jclass manager_class = env.get()->GetObjectClass(manager);
      if (android::ClearException(env.get()) || !manager_class) {
        once->Resolve(false);
        return;
      }

      bool use_gms_tasks = true;
      jmethodID request_method = env.get()->GetMethodID(
          manager_class, "requestReviewFlow", "()Lcom/google/android/gms/tasks/Task;");
      if (android::ClearException(env.get()) || !request_method) {
        use_gms_tasks = false;
        request_method = env.get()->GetMethodID(
            manager_class, "requestReviewFlow", "()Lcom/google/android/play/core/tasks/Task;");
        if (android::ClearException(env.get()) || !request_method) {
          once->Resolve(false);
          return;
        }
      }

      jobject request_task = env.get()->CallObjectMethod(manager, request_method);
      if (android::ClearException(env.get()) || !request_task) {
        once->Resolve(false);
        return;
      }

      auto manager_ref = std::make_shared<GlobalRef>(env.get(), manager);
      auto request_task_ref = std::make_shared<GlobalRef>(env.get(), request_task);
      if (!*manager_ref || !*request_task_ref) {
        once->Resolve(false);
        return;
      }

      std::thread([once, manager_ref, request_task_ref, use_gms_tasks]() {
        android::Environment worker_env;
        jobject worker_context = android::ApplicationContext();
        if (!worker_env || !worker_context) {
          ResolveOnMainThread(once, false);
          return;
        }

        jobject review_info = nullptr;
        if (!AwaitTask(worker_env.get(), worker_context, request_task_ref->get(), use_gms_tasks,
                       kRequestFlowTimeoutSeconds, &review_info) ||
            !review_info || !IsTaskSuccessful(worker_env.get(), request_task_ref->get())) {
          NATIVEAPI_LOG_INFO("InAppReview",
                             "Play requestReviewFlow did not succeed (GMS unavailable or quota)");
          ResolveOnMainThread(once, false);
          return;
        }

        auto review_info_ref = std::make_shared<GlobalRef>(worker_env.get(), review_info);
        if (!*review_info_ref) {
          ResolveOnMainThread(once, false);
          return;
        }

        const bool launch_posted = android::Post([once, manager_ref, review_info_ref,
                                                  use_gms_tasks]() {
          android::Environment ui_env;
          jobject ui_activity = ui_env ? android::AcquireCurrentActivity(ui_env.get()) : nullptr;
          if (!ui_env || !ui_activity) {
            once->Resolve(false);
            return;
          }

          jclass mgr_class = ui_env.get()->GetObjectClass(manager_ref->get());
          const char* launch_sig =
              use_gms_tasks
                  ? "(Landroid/app/Activity;Lcom/google/android/play/core/review/ReviewInfo;)"
                    "Lcom/google/android/gms/tasks/Task;"
                  : "(Landroid/app/Activity;Lcom/google/android/play/core/review/ReviewInfo;)"
                    "Lcom/google/android/play/core/tasks/Task;";
          jmethodID launch_method =
              mgr_class ? ui_env.get()->GetMethodID(mgr_class, "launchReviewFlow", launch_sig)
                        : nullptr;
          if (android::ClearException(ui_env.get()) || !launch_method) {
            once->Resolve(false);
            return;
          }

          jobject flow_task = ui_env.get()->CallObjectMethod(
              manager_ref->get(), launch_method, ui_activity, review_info_ref->get());
          if (android::ClearException(ui_env.get()) || !flow_task) {
            once->Resolve(false);
            return;
          }

          auto flow_task_ref = std::make_shared<GlobalRef>(ui_env.get(), flow_task);
          if (!*flow_task_ref) {
            once->Resolve(false);
            return;
          }

          std::thread([once, flow_task_ref, use_gms_tasks]() {
            android::Environment flow_env;
            jobject flow_context = android::ApplicationContext();
            if (!flow_env || !flow_context) {
              ResolveOnMainThread(once, false);
              return;
            }
            const bool awaited =
                AwaitTask(flow_env.get(), flow_context, flow_task_ref->get(), use_gms_tasks,
                          kLaunchFlowTimeoutSeconds, nullptr);
            const bool ok = awaited && IsTaskSuccessful(flow_env.get(), flow_task_ref->get());
            ResolveOnMainThread(once, ok);
          }).detach();
        });

        if (!launch_posted) {
          ResolveOnMainThread(once, false);
        }
      }).detach();
    });

    if (!posted) {
      once->Resolve(false);
    }
  }

  void OpenStoreListing(const std::string& app_id, std::function<void(bool)> callback) {
    auto once = std::make_shared<detail::in_app_review::OnceCallback>(std::move(callback));
    if (!android::IsInitialized()) {
      NATIVEAPI_LOG_WARN("InAppReview", "Android runtime is not initialized");
      once->Resolve(false);
      return;
    }

    const std::string trimmed = detail::in_app_review::TrimWhitespace(app_id);
    if (!trimmed.empty() && !detail::in_app_review::IsValidAndroidPackageId(trimmed)) {
      NATIVEAPI_LOG_WARN("InAppReview", "Invalid Android package name for OpenStoreListing");
      once->Resolve(false);
      return;
    }

    const bool posted = android::Post([trimmed, once]() {
      android::Environment env;
      jobject app_context = android::ApplicationContext();
      if (!env || !app_context) {
        once->Resolve(false);
        return;
      }

      const std::string pkg =
          trimmed.empty() ? ResolveCurrentPackageName(env.get(), app_context) : trimmed;
      const std::string market_url = detail::in_app_review::BuildAndroidMarketUrl(pkg);
      const std::string web_url = detail::in_app_review::BuildAndroidWebStoreUrl(pkg);
      if (market_url.empty() || web_url.empty()) {
        NATIVEAPI_LOG_WARN("InAppReview", "Unable to resolve valid Android package name");
        once->Resolve(false);
        return;
      }

      jobject activity = android::AcquireCurrentActivity(env.get());
      jobject starter = activity ? activity : app_context;
      const bool add_new_task = (activity == nullptr);

      if (LaunchViewIntent(env.get(), starter, market_url, add_new_task)) {
        once->Resolve(true);
        return;
      }

      NATIVEAPI_LOG_INFO("InAppReview",
                         "No market:// handler available; falling back to HTTPS Play Store page");
      const bool web_opened = LaunchViewIntent(env.get(), starter, web_url, add_new_task);
      once->Resolve(web_opened);
    });

    if (!posted) {
      once->Resolve(false);
    }
  }
};

InAppReview::InAppReview() : pimpl_(std::make_unique<Impl>()) {}

InAppReview::~InAppReview() = default;

bool InAppReview::IsSupported() {
  return true;
}

void InAppReview::RequestReview(std::function<void(bool)> callback) {
  pimpl_->RequestReview(std::move(callback));
}

void InAppReview::OpenStoreListing(const std::string& app_id, std::function<void(bool)> callback) {
  pimpl_->OpenStoreListing(app_id, std::move(callback));
}

}  // namespace nativeapi
