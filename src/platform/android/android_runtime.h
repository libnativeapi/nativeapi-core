#pragma once

// Private Android runtime seam. Not part of API_HEADERS or the public C ABI.
//
// Supports both standard Java/Kotlin hosts (ComponentActivity / Jetpack Compose /
// FlutterActivity / SwiftMainActivity via Application.onCreate or NativeApiHost)
// and pure-C++ ANativeActivity hosts.

#include <jni.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "android_runtime_router.h"

struct ANativeActivity;

namespace nativeapi::android {

// Process-level early initialization: call on the Android UI main thread (e.g.
// from Application.onCreate or NativeApiHost.initialize) to bind JavaVM*, a
// GlobalRef to the ApplicationContext, and the main-thread ALooper + eventfd
// before any Activity or first frame is created. Idempotent once initialized.
bool Initialize(JNIEnv* env, jobject application_context);

// Initialize pure-C++ ANativeActivity hosts. Call from
// ANativeActivity_onCreate on the activity/UI thread. Existing focus/destroy
// callbacks are forwarded; install them first.
bool Initialize(ANativeActivity* activity);

// Optional early JavaVM* capture (called automatically by the weak JNI_OnLoad
// hook when not overridden by the host). Allows Environment to attach worker
// threads even before Initialize() completes, without marking the runtime
// initialized.
void SetJavaVM(JavaVM* vm);
JavaVM* GetJavaVM();

bool IsInitialized();
bool IsActive();
bool IsMainLooperThread();

// Activity top-of-stack tracking. Internally retains only jweak references so
// destroyed Activities are never leaked across configuration changes / rotation.
void AttachActivity(JNIEnv* env, jobject activity);
void DetachActivity(JNIEnv* env, jobject activity);

// Returns the process-wide ApplicationContext GlobalRef (nullptr if uninitialized).
// Caller does NOT delete this reference.
jobject ApplicationContext();

// Returns a new local strong reference to the top-most live Activity, or nullptr
// if none is attached or all tracked Activities have been GC'd. Caller must
// release the returned reference with env->DeleteLocalRef (or PopLocalFrame).
jobject AcquireCurrentActivity(JNIEnv* env);

// Returns a local reference to dev.nativeapi.NativeApiHost using the cached
// GlobalRef or ApplicationContext.getClassLoader().loadClass(...) so it works
// safely from native worker threads. Caller owns the returned local ref.
jclass AcquireHostClass(JNIEnv* env);

// Loads an application or library class using ApplicationContext's ClassLoader
// (safe on native threads where JNIEnv::FindClass only searches boot classes),
// falling back to FindClass. Class name uses dot notation (e.g.
// "androidx.appcompat.app.AppCompatDelegate"). Caller owns the local ref.
jclass LoadAppClass(JNIEnv* env, const char* binary_class_name);

// Returns a new local reference to dev.nativeapi.NativeApiHost using the cached
// GlobalRef (captured at initialize) or falling back to FindClass /
// ApplicationContext.getClassLoader().loadClass(...) so native ALooper threads
// without a Java stack frame can still resolve app DEX classes.
// Caller must delete the returned local ref (or rely on PopLocalFrame).
jclass AcquireHostClass(JNIEnv* env);

// Main-thread ALooper task queue and foreground clipboard polling timer.
bool Post(std::function<void()> work);
bool RunSync(std::function<void()> work);
bool SetClipboardPoll(std::function<void()> callback);

// Lifecycle, NewIntent, ConfigurationChanged, TrimMemory, and DisplayEvent
// chains of responsibility (multi-module subscription).
using ActivityLifecycleHandler =
    std::function<void(JNIEnv* env, jobject activity, ActivityLifecycle event)>;
using NewIntentHandler = std::function<bool(JNIEnv* env, jobject intent, bool is_launch)>;
using ConfigurationChangedHandler = std::function<void(JNIEnv* env, jobject new_config)>;
using TrimMemoryHandler = std::function<void(JNIEnv* env, int level)>;
// event_type: 0 = added, 1 = removed, 2 = changed
using DisplayEventHandler = std::function<void(JNIEnv* env, int event_type, int display_id)>;

using WindowInsetsHandler = std::function<void(JNIEnv* env,
                                               jobject activity,
                                               double safe_top,
                                               double safe_right,
                                               double safe_bottom,
                                               double safe_left,
                                               double kb_top,
                                               double kb_right,
                                               double kb_bottom,
                                               double kb_left)>;

void AddNewIntentHandler(NewIntentHandler handler);
uint64_t RegisterNewIntentHandler(NewIntentHandler handler);
uint64_t PrependNewIntentHandler(NewIntentHandler handler);
void RemoveNewIntentHandler(uint64_t token);

uint64_t AddActivityLifecycleHandler(ActivityLifecycleHandler handler);
void RemoveActivityLifecycleHandler(uint64_t token);

uint64_t AddConfigurationChangedHandler(ConfigurationChangedHandler handler);
void RemoveConfigurationChangedHandler(uint64_t token);

uint64_t AddTrimMemoryHandler(TrimMemoryHandler handler);
void RemoveTrimMemoryHandler(uint64_t token);

uint64_t AddDisplayEventHandler(DisplayEventHandler handler);
void RemoveDisplayEventHandler(uint64_t token);


uint64_t AddWindowInsetsHandler(WindowInsetsHandler handler);
void RemoveWindowInsetsHandler(uint64_t token);

void DispatchActivityLifecycle(JNIEnv* env, jobject activity, ActivityLifecycle event);
bool DispatchNewIntent(JNIEnv* env, jobject intent, bool is_launch);
void DispatchConfigurationChanged(JNIEnv* env, jobject new_config);
void DispatchTrimMemory(JNIEnv* env, int level);
void DispatchDisplayEvent(JNIEnv* env, int event_type, int display_id);


void DispatchWindowInsets(JNIEnv* env,
                          jobject activity,
                          double safe_top,
                          double safe_right,
                          double safe_bottom,
                          double safe_left,
                          double kb_top,
                          double kb_right,
                          double kb_bottom,
                          double kb_left);

// Dynamic requestCode allocation & single-shot callback consumption routing tables.
// Allocated codes are 16-bit safe (0x7000..0x77FF for ActivityResult and
// 0x7800..0x7FFF for Permissions). Returns -1 on empty callback or exhaustion.
using ActivityResultCallback = std::function<void(JNIEnv* env, int result_code, jobject data)>;
using PermissionsResultCallback =
    std::function<void(JNIEnv* env,
                       const std::vector<std::string>& permissions,
                       const std::vector<int>& grant_results)>;

int AllocateActivityResultRequest(ActivityResultCallback callback);
bool CancelActivityResultRequest(int request_code);
bool DispatchActivityResult(JNIEnv* env, int request_code, int result_code, jobject data);

int AllocatePermissionsRequest(PermissionsResultCallback callback);
bool CancelPermissionsRequest(int request_code);
bool DispatchRequestPermissionsResult(JNIEnv* env,
                                      int request_code,
                                      jobjectArray permissions,
                                      jintArray grant_results);

// Launches an Intent / runtime permission request through dev.nativeapi.NativeApiHost's
// headless proxy Fragment when available, falling back to the current Activity.
bool StartActivityForResult(JNIEnv* env, jobject intent, int request_code);
bool RequestPermissions(JNIEnv* env,
                        const std::vector<std::string>& permissions,
                        int request_code);

// Scoped JNIEnv attachment with a 64-slot local reference frame.
class Environment {
 public:
  Environment();
  ~Environment();
  Environment(const Environment&) = delete;
  Environment& operator=(const Environment&) = delete;
  JNIEnv* get() const { return env_; }
  explicit operator bool() const { return env_ != nullptr; }

 private:
  JavaVM* vm_ = nullptr;
  JNIEnv* env_ = nullptr;
  bool attached_ = false;
  bool frame_ = false;
};

bool ClearException(JNIEnv* env);
jstring ToJavaString(JNIEnv* env, const std::string& value);
std::string FromJavaString(JNIEnv* env, jstring value);
jbyteArray ToJavaBytes(JNIEnv* env, const std::vector<unsigned char>& value);
std::vector<unsigned char> FromJavaBytes(JNIEnv* env, jbyteArray value);

}  // namespace nativeapi::android
