// Android NDK compile/link & runtime contract verification target for
// android_runtime (non-ANativeActivity ComponentActivity host seam).

#include <jni.h>

#include <atomic>
#include <future>
#include <string>
#include <thread>
#include <vector>

#include "../src/foundation/dispatcher.h"
#include "../src/platform/android/android_runtime.h"

extern "C" {
JNIEXPORT jboolean JNICALL nativeapi_android_initialize(JNIEnv* env, jobject application_context);
JNIEXPORT void JNICALL nativeapi_android_attach_activity(JNIEnv* env, jobject activity);
JNIEXPORT void JNICALL nativeapi_android_detach_activity(JNIEnv* env, jobject activity);
JNIEXPORT void JNICALL nativeapi_android_dispatch_activity_lifecycle(JNIEnv* env,
                                                                     jobject activity,
                                                                     jint event);
JNIEXPORT jboolean JNICALL nativeapi_android_dispatch_new_intent(JNIEnv* env,
                                                                 jobject intent,
                                                                 jboolean is_launch);
JNIEXPORT void JNICALL nativeapi_android_dispatch_configuration_changed(JNIEnv* env,
                                                                        jobject new_config);
JNIEXPORT jboolean JNICALL nativeapi_android_dispatch_activity_result(JNIEnv* env,
                                                                      jint request_code,
                                                                      jint result_code,
                                                                      jobject data);
JNIEXPORT jboolean JNICALL nativeapi_android_dispatch_request_permissions_result(
    JNIEnv* env,
    jint request_code,
    jobjectArray permissions,
    jintArray grant_results);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_dev_nativeapi_AndroidRuntimeSmoke_nativeVerifyEarlyDispatch(JNIEnv* env,
                                                                 jclass,
                                                                 jobject app_context) {
  if (!nativeapi_android_initialize(env, app_context)) {
    return JNI_FALSE;
  }
  if (!nativeapi::android::IsInitialized() || !nativeapi::IsMainThreadDispatchSupported() ||
      !nativeapi::android::ApplicationContext()) {
    return JNI_FALSE;
  }

  // Verify pre-first-frame background std::thread -> RunOnMainThread dispatch.
  auto queued = std::make_shared<std::atomic<bool>>(false);
  std::promise<bool> posted_promise;
  auto posted_future = posted_promise.get_future();
  std::thread worker([queued, &posted_promise] {
    const bool ok = nativeapi::RunOnMainThread([queued] {
      if (nativeapi::IsMainThread()) {
        queued->store(true, std::memory_order_release);
      }
    });
    posted_promise.set_value(ok);
  });
  worker.join();
  return posted_future.get() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_dev_nativeapi_AndroidRuntimeSmoke_nativeVerifyRouterAndLifecycle(JNIEnv* env,
                                                                      jclass,
                                                                      jobject old_activity,
                                                                      jobject new_activity,
                                                                      jobject intent,
                                                                      jobject config,
                                                                      jobjectArray perms,
                                                                      jintArray grants) {
  using namespace nativeapi::android;

  // Verify rotation lifecycle & AcquireCurrentActivity local ref handling.
  DispatchActivityLifecycle(env, old_activity, ActivityLifecycle::Created);
  DispatchActivityLifecycle(env, old_activity, ActivityLifecycle::Resumed);
  DispatchActivityLifecycle(env, old_activity, ActivityLifecycle::Paused);
  DispatchActivityLifecycle(env, new_activity, ActivityLifecycle::Created);
  DispatchActivityLifecycle(env, new_activity, ActivityLifecycle::Resumed);
  DispatchActivityLifecycle(env, old_activity, ActivityLifecycle::Stopped);
  DispatchActivityLifecycle(env, old_activity, ActivityLifecycle::Destroyed);

  jobject current = AcquireCurrentActivity(env);
  const bool rotated_ok =
      current != nullptr && env->IsSameObject(current, new_activity) == JNI_TRUE;
  if (current) {
    env->DeleteLocalRef(current);
  }
  if (!rotated_ok || !IsActive()) {
    return JNI_FALSE;
  }

  // Verify NewIntent & ConfigurationChanged handlers.
  bool intent_seen = false;
  const auto token = RegisterNewIntentHandler([&intent_seen](JNIEnv*, jobject, bool is_launch) {
    intent_seen = is_launch;
    return true;
  });
  const bool dispatched = nativeapi_android_dispatch_new_intent(env, intent, JNI_TRUE);
  RemoveNewIntentHandler(token);
  if (!dispatched || !intent_seen) {
    return JNI_FALSE;
  }

  bool config_seen = false;
  const uint64_t cfg_token =
      AddConfigurationChangedHandler([&config_seen](JNIEnv*, jobject) { config_seen = true; });
  nativeapi_android_dispatch_configuration_changed(env, config);
  RemoveConfigurationChangedHandler(cfg_token);
  if (!config_seen) {
    return JNI_FALSE;
  }

  // Verify single-shot ActivityResult & Permissions routing.
  int activity_calls = 0;
  const int act_code = AllocateActivityResultRequest(
      [&activity_calls](JNIEnv*, int result_code, jobject) {
        if (result_code == -1)
          ++activity_calls;
      });
  if (act_code < 0 ||
      !nativeapi_android_dispatch_activity_result(env, act_code, -1, intent) ||
      nativeapi_android_dispatch_activity_result(env, act_code, -1, intent) ||
      activity_calls != 1) {
    return JNI_FALSE;
  }

  int perm_calls = 0;
  const int perm_code = AllocatePermissionsRequest(
      [&perm_calls](JNIEnv*, const std::vector<std::string>&, const std::vector<int>&) {
        ++perm_calls;
      });
  if (perm_code < 0 ||
      !nativeapi_android_dispatch_request_permissions_result(env, perm_code, perms, grants) ||
      nativeapi_android_dispatch_request_permissions_result(env, perm_code, perms, grants) ||
      perm_calls != 1) {
    return JNI_FALSE;
  }

  DetachActivity(env, new_activity);
  return JNI_TRUE;
}
