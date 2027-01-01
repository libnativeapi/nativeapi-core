#include "android_runtime.h"

#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"

#include <android/looper.h>
#include <android/native_activity.h>
#include <sys/eventfd.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <deque>
#include <future>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>
#include <vector>

namespace nativeapi::android {
namespace {

struct JniActivityOps {
  static jobject NullStrong() { return nullptr; }
  static bool IsNull(jobject ref) { return ref == nullptr; }
  static jweak NewWeak(JNIEnv* env, jobject ref) {
    if (!env || !ref)
      return nullptr;
    jweak weak = env->NewWeakGlobalRef(ref);
    if (ClearException(env))
      return nullptr;
    return weak;
  }
  static bool IsWeakNull(jweak ref) { return ref == nullptr; }
  static void DeleteWeak(JNIEnv* env, jweak ref) {
    if (env && ref) {
      env->DeleteWeakGlobalRef(ref);
      ClearException(env);
    }
  }
  static jobject LockWeak(JNIEnv* env, jweak ref) {
    if (!env || !ref)
      return nullptr;
    jobject local = env->NewLocalRef(ref);
    if (ClearException(env) || !local)
      return nullptr;
    if (env->IsSameObject(local, nullptr)) {
      env->DeleteLocalRef(local);
      ClearException(env);
      return nullptr;
    }
    return local;
  }
  static bool IsWeakCleared(JNIEnv* env, jweak ref) {
    if (!env || !ref)
      return true;
    const jboolean cleared = env->IsSameObject(ref, nullptr);
    ClearException(env);
    return cleared == JNI_TRUE;
  }
  static bool IsSameObject(JNIEnv* env, jweak weak, jobject strong) {
    if (!env || !weak || !strong)
      return false;
    const jboolean same = env->IsSameObject(weak, strong);
    ClearException(env);
    return same == JNI_TRUE;
  }
};

std::mutex init_mutex;
std::atomic<JavaVM*> g_vm{nullptr};
jobject g_application_context = nullptr;
jclass g_host_class = nullptr;
ALooper* g_looper = nullptr;
int g_wake_fd = -1;
int g_timer_fd = -1;
std::atomic<bool> g_initialized{false};
std::atomic<bool> g_active{false};

std::mutex g_queue_mutex;
std::deque<std::function<void()>> g_tasks;

std::mutex g_clipboard_mutex;
std::function<void()> g_clipboard_poll;

void (*g_previous_focus)(ANativeActivity*, int) = nullptr;
void (*g_previous_destroy)(ANativeActivity*) = nullptr;

detail::ActivityStack<JNIEnv*, jobject, jweak, JniActivityOps>& GetActivityStack() {
  static auto* stack = new detail::ActivityStack<JNIEnv*, jobject, jweak, JniActivityOps>();
  return *stack;
}

detail::HandlerChain<ActivityLifecycleHandler>& GetLifecycleHandlers() {
  static auto* chain = new detail::HandlerChain<ActivityLifecycleHandler>();
  return *chain;
}

detail::HandlerChain<NewIntentHandler>& GetNewIntentHandlers() {
  static auto* chain = new detail::HandlerChain<NewIntentHandler>();
  return *chain;
}

detail::HandlerChain<ConfigurationChangedHandler>& GetConfigurationHandlers() {
  static auto* chain = new detail::HandlerChain<ConfigurationChangedHandler>();
  return *chain;
}

detail::HandlerChain<TrimMemoryHandler>& GetTrimMemoryHandlers() {
  static auto* chain = new detail::HandlerChain<TrimMemoryHandler>();
  return *chain;
}

detail::HandlerChain<DisplayEventHandler>& GetDisplayEventHandlers() {
  static auto* chain = new detail::HandlerChain<DisplayEventHandler>();
}

detail::HandlerChain<WindowInsetsHandler>& GetWindowInsetsHandlers() {
  static auto* chain = new detail::HandlerChain<WindowInsetsHandler>();
  return *chain;
}

detail::RequestRouter<ActivityResultCallback>& GetActivityResultRouter() {
  static auto* router = new detail::RequestRouter<ActivityResultCallback>(
      detail::kActivityResultRequestCodeMin, detail::kActivityResultRequestCodeMax);
  return *router;
}

detail::RequestRouter<PermissionsResultCallback>& GetPermissionsResultRouter() {
  static auto* router = new detail::RequestRouter<PermissionsResultCallback>(
      detail::kPermissionsRequestCodeMin, detail::kPermissionsRequestCodeMax);
  return *router;
}

int DrainTasks(int fd, int, void*) {
  uint64_t count = 0;
  while (read(fd, &count, sizeof(count)) > 0) {
  }
  std::deque<std::function<void()>> ready;
  {
    std::lock_guard<std::mutex> lock(g_queue_mutex);
    ready.swap(g_tasks);
  }
  while (!ready.empty()) {
    try {
      ready.front()();
    } catch (...) {
      NATIVEAPI_LOG_ERROR("Android", "UI task threw an exception");
    }
    ready.pop_front();
  }
  return 1;
}

bool RefreshClipboardTimerLocked(bool has_callback, bool is_active) {
  if (!g_initialized.load(std::memory_order_acquire) || g_timer_fd < 0)
    return false;
  itimerspec interval{};
  if (has_callback && is_active) {
    interval.it_value.tv_nsec = 100000000;
    interval.it_interval = interval.it_value;
  }
  if (timerfd_settime(g_timer_fd, 0, &interval, nullptr) != 0) {
    const int err = errno;
    NATIVEAPI_LOG_WARN("Android", "timerfd_settime failed, errno=" << err);
    return false;
  }
  return true;
}

void UpdateActiveState(bool now_active, bool trigger_poll_on_activate) {
  g_active.store(now_active, std::memory_order_release);
  std::function<void()> poll_copy;
  {
    std::lock_guard<std::mutex> lock(g_clipboard_mutex);
    RefreshClipboardTimerLocked(static_cast<bool>(g_clipboard_poll), now_active);
    if (now_active && trigger_poll_on_activate && g_clipboard_poll) {
      poll_copy = g_clipboard_poll;
    }
  }
  if (poll_copy) {
    try {
      poll_copy();
    } catch (...) {
      NATIVEAPI_LOG_WARN("Android", "Clipboard poll callback threw an exception");
    }
  }
}

int PollClipboard(int fd, int, void*) {
  uint64_t count = 0;
  if (read(fd, &count, sizeof(count)) <= 0)
    return 1;
  if (!g_active.load(std::memory_order_acquire))
    return 1;
  std::function<void()> poll_copy;
  {
    std::lock_guard<std::mutex> lock(g_clipboard_mutex);
    poll_copy = g_clipboard_poll;
  }
  if (poll_copy) {
    try {
      poll_copy();
    } catch (...) {
      NATIVEAPI_LOG_WARN("Android", "Clipboard poll callback threw an exception");
    }
  }
  return 1;
}

void FocusChanged(ANativeActivity* activity, int focused) {
  UpdateActiveState(focused != 0, true);
  if (g_previous_focus)
    g_previous_focus(activity, focused);
}

void Destroyed(ANativeActivity* activity) {
  if (activity && activity->env && activity->clazz) {
    DetachActivity(activity->env, activity->clazz);
  }
  UpdateActiveState(false, false);
  if (g_previous_destroy)
    g_previous_destroy(activity);
}

bool IsCurrentThreadAndroidMainLooper(JNIEnv* env) {
  if (!env)
    return false;
  jclass looper_class = env->FindClass("android/os/Looper");
  if (ClearException(env) || !looper_class) {
    // If android.os.Looper is unavailable in a non-standard test JVM, rely on
    // ALooper_forThread() alone.
    return true;
  }
  jmethodID get_main =
      env->GetStaticMethodID(looper_class, "getMainLooper", "()Landroid/os/Looper;");
  jmethodID my_looper =
      env->GetStaticMethodID(looper_class, "myLooper", "()Landroid/os/Looper;");
  if (ClearException(env) || !get_main || !my_looper) {
    env->DeleteLocalRef(looper_class);
    return true;
  }
  jobject main_obj = env->CallStaticObjectMethod(looper_class, get_main);
  jobject my_obj = env->CallStaticObjectMethod(looper_class, my_looper);
  const bool exception = ClearException(env);
  bool is_main = true;
  if (!exception && main_obj) {
    is_main = (my_obj != nullptr && env->IsSameObject(main_obj, my_obj) == JNI_TRUE);
    ClearException(env);
  }
  if (main_obj)
    env->DeleteLocalRef(main_obj);
  if (my_obj)
    env->DeleteLocalRef(my_obj);
  env->DeleteLocalRef(looper_class);
  return is_main;
}

jobject RetainApplicationContext(JNIEnv* env, jobject context) {
  if (!env || !context)
    return nullptr;
  jobject resolved = nullptr;
  jclass cls = env->GetObjectClass(context);
  if (!ClearException(env) && cls) {
    jmethodID method =
        env->GetMethodID(cls, "getApplicationContext", "()Landroid/content/Context;");
    if (!ClearException(env) && method) {
      resolved = env->CallObjectMethod(context, method);
      if (ClearException(env)) {
        resolved = nullptr;
      }
    }
    env->DeleteLocalRef(cls);
  }
  jobject target = resolved ? resolved : context;
  jobject retained = env->NewGlobalRef(target);
  if (resolved) {
    env->DeleteLocalRef(resolved);
  }
  if (ClearException(env) || !retained) {
    return nullptr;
  }
  return retained;
}

void CacheHostClass(JNIEnv* env, jclass host_class) {
  if (!env || !host_class)
    return;
  std::lock_guard<std::mutex> lock(init_mutex);
  if (g_host_class)
    return;
  jclass global_cls = static_cast<jclass>(env->NewGlobalRef(host_class));
  if (!ClearException(env) && global_cls) {
    g_host_class = global_cls;
  }
}

jclass LoadClassViaAppClassLoader(JNIEnv* env, const char* binary_class_name) {
  if (!env || !binary_class_name || !binary_class_name[0]) {
    return nullptr;
  }
  jobject app_context = ApplicationContext();
  if (!app_context) {
    return nullptr;
  }
  jclass ctx_cls = env->GetObjectClass(app_context);
  if (ClearException(env) || !ctx_cls) {
    return nullptr;
  }
  jmethodID get_loader =
      env->GetMethodID(ctx_cls, "getClassLoader", "()Ljava/lang/ClassLoader;");
  env->DeleteLocalRef(ctx_cls);
  if (ClearException(env) || !get_loader) {
    return nullptr;
  }
  jobject loader = env->CallObjectMethod(app_context, get_loader);
  if (ClearException(env) || !loader) {
    return nullptr;
  }
  jclass loader_cls = env->GetObjectClass(loader);
  jmethodID load_class =
      loader_cls ? env->GetMethodID(loader_cls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;")
                 : nullptr;
  if (loader_cls) {
    env->DeleteLocalRef(loader_cls);
  }
  if (ClearException(env) || !load_class) {
    env->DeleteLocalRef(loader);
    return nullptr;
  }
  jstring name_str = env->NewStringUTF(binary_class_name);
  if (ClearException(env) || !name_str) {
    env->DeleteLocalRef(loader);
    return nullptr;
  }
  jclass loaded = static_cast<jclass>(env->CallObjectMethod(loader, load_class, name_str));
  env->DeleteLocalRef(name_str);
  env->DeleteLocalRef(loader);
  if (ClearException(env) || !loaded) {
    return nullptr;
  }

  return loaded;
}

jclass LoadClassFromContext(JNIEnv* env, jobject context, const char* class_name) {
  if (!env || !context || !class_name)
    return nullptr;
  jclass ctx_cls = env->GetObjectClass(context);
  if (ClearException(env) || !ctx_cls)
    return nullptr;
  jmethodID get_loader =
      env->GetMethodID(ctx_cls, "getClassLoader", "()Ljava/lang/ClassLoader;");
  env->DeleteLocalRef(ctx_cls);
  if (ClearException(env) || !get_loader)
    return nullptr;
  jobject loader = env->CallObjectMethod(context, get_loader);
  if (ClearException(env) || !loader)
    return nullptr;
  jclass loader_cls = env->GetObjectClass(loader);
  jmethodID load_class =
      loader_cls ? env->GetMethodID(loader_cls, "loadClass",
                                    "(Ljava/lang/String;)Ljava/lang/Class;")
                 : nullptr;
  if (loader_cls)
    env->DeleteLocalRef(loader_cls);
  jstring name_str = (!ClearException(env) && load_class) ? env->NewStringUTF(class_name) : nullptr;
  jclass loaded = nullptr;
  if (!ClearException(env) && name_str) {
    loaded = static_cast<jclass>(env->CallObjectMethod(loader, load_class, name_str));
    if (ClearException(env)) {
      loaded = nullptr;
    }
  }
  if (name_str)
    env->DeleteLocalRef(name_str);
  env->DeleteLocalRef(loader);
  return loaded;
}

bool IsValidLifecycleEvent(jint event) {
  return event >= static_cast<jint>(ActivityLifecycle::Created) &&
         event <= static_cast<jint>(ActivityLifecycle::Destroyed);
}

}  // namespace

void SetJavaVM(JavaVM* vm) {
  if (!vm)
    return;
  JavaVM* expected = nullptr;
  g_vm.compare_exchange_strong(expected, vm, std::memory_order_acq_rel);
}

JavaVM* GetJavaVM() {
  return g_vm.load(std::memory_order_acquire);
}

bool Initialize(JNIEnv* env, jobject application_context) {
  if (!env || !application_context) {
    NATIVEAPI_LOG_ERROR("Android", "Initialize requires non-null JNIEnv and application Context");
    return false;
  }

  std::lock_guard<std::mutex> lock(init_mutex);
  if (g_initialized.load(std::memory_order_acquire)) {
    return true;
  }

  JavaVM* vm = nullptr;
  if (env->GetJavaVM(&vm) != JNI_OK || !vm) {
    NATIVEAPI_LOG_ERROR("Android", "Initialize failed to acquire JavaVM");
    return false;
  }
  SetJavaVM(vm);

  ALooper* current_looper = ALooper_forThread();
  if (!current_looper) {
    NATIVEAPI_LOG_ERROR("Android",
                        "ALooper_forThread returned null during Initialize; call on UI main thread");
    return false;
  }
  if (!IsCurrentThreadAndroidMainLooper(env)) {
    NATIVEAPI_LOG_ERROR("Android", "Initialize must be called on Android's main Looper thread");
    return false;
  }

  jobject retained = RetainApplicationContext(env, application_context);
  if (!retained) {
    NATIVEAPI_LOG_ERROR("Android", "Initialize failed to retain ApplicationContext GlobalRef");
    return false;
  }

  const int wake = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
  const int timer = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
  if (wake < 0 || timer < 0 ||
      ALooper_addFd(current_looper, wake, ALOOPER_POLL_CALLBACK, ALOOPER_EVENT_INPUT, DrainTasks,
                    nullptr) != 1 ||
      ALooper_addFd(current_looper, timer, ALOOPER_POLL_CALLBACK, ALOOPER_EVENT_INPUT,
                    PollClipboard, nullptr) != 1) {
    const int err = errno;
    NATIVEAPI_LOG_ERROR("Android",
                        "Initialize failed to set up eventfd/timerfd on ALooper (wake="
                            << wake << ", timer=" << timer << ", errno=" << err << ")");
    if (wake >= 0) {
      ALooper_removeFd(current_looper, wake);
      close(wake);
    }
    if (timer >= 0) {
      ALooper_removeFd(current_looper, timer);
      close(timer);
    }
    env->DeleteGlobalRef(retained);
    return false;
  }

  g_application_context = retained;
  g_looper = current_looper;
  ALooper_acquire(g_looper);
  g_wake_fd = wake;
  g_timer_fd = timer;
  SetMainThread();
  g_initialized.store(true, std::memory_order_release);
  return true;
}

bool Initialize(ANativeActivity* activity) {
  if (!activity || !activity->env || !activity->clazz || !activity->callbacks) {
    return false;
  }

  if (IsInitialized()) {
    if (ALooper_forThread() != g_looper) {
      return false;
    }
  } else {
    if (!Initialize(activity->env, activity->clazz)) {
      return false;
    }
  }

  AttachActivity(activity->env, activity->clazz);
  UpdateActiveState(false, false);

  std::lock_guard<std::mutex> lock(init_mutex);
  if (activity->callbacks->onWindowFocusChanged != FocusChanged) {
    g_previous_focus = activity->callbacks->onWindowFocusChanged;
    activity->callbacks->onWindowFocusChanged = FocusChanged;
  }
  if (activity->callbacks->onDestroy != Destroyed) {
    g_previous_destroy = activity->callbacks->onDestroy;
    activity->callbacks->onDestroy = Destroyed;
  }
  return true;
}

bool IsInitialized() {
  return g_initialized.load(std::memory_order_acquire);
}

bool IsActive() {
  return g_active.load(std::memory_order_acquire);
}

bool IsMainLooperThread() {
  if (!IsInitialized())
    return false;
  return ALooper_forThread() == g_looper;
}

jobject ApplicationContext() {
  return IsInitialized() ? g_application_context : nullptr;
}

void AttachActivity(JNIEnv* env, jobject activity) {
  if (!env || !activity)
    return;
  GetActivityStack().Attach(env, activity);
}

void DetachActivity(JNIEnv* env, jobject activity) {
  if (!env || !activity)
    return;
  GetActivityStack().Detach(env, activity);
}

jobject AcquireCurrentActivity(JNIEnv* env) {
  if (!env)
    return nullptr;
  return GetActivityStack().AcquireTop(env);
}

jclass LoadAppClass(JNIEnv* env, const char* binary_class_name) {
  if (!env || !binary_class_name || !binary_class_name[0]) {
    return nullptr;
  }
  if (jclass loaded = LoadClassViaAppClassLoader(env, binary_class_name)) {
    return loaded;
  }
  std::string slash_name(binary_class_name);
  for (char& ch : slash_name) {
    if (ch == '.') {
      ch = '/';
    }
  }
  jclass found = env->FindClass(slash_name.c_str());
  if (ClearException(env) || !found) {
    return nullptr;
  }
  return found;
}

jclass AcquireHostClass(JNIEnv* env) {
  if (!env) {
    return nullptr;
  }
  {
    std::lock_guard<std::mutex> lock(init_mutex);
    if (g_host_class) {
      jclass local = static_cast<jclass>(env->NewLocalRef(g_host_class));
      if (!ClearException(env) && local) {
        return local;
      }
    }
  }
  jclass found = LoadAppClass(env, "dev.nativeapi.NativeApiHost");
  if (!found) {
    return nullptr;
  }
  CacheHostClass(env, found);
  return found;
}

void AddNewIntentHandler(NewIntentHandler handler) {
  (void)RegisterNewIntentHandler(std::move(handler));
}

uint64_t RegisterNewIntentHandler(NewIntentHandler handler) {
  return GetNewIntentHandlers().Add(std::move(handler));
}

uint64_t PrependNewIntentHandler(NewIntentHandler handler) {
  return GetNewIntentHandlers().Prepend(std::move(handler));
}

void RemoveNewIntentHandler(uint64_t token) {
  (void)GetNewIntentHandlers().Remove(token);
}

uint64_t AddActivityLifecycleHandler(ActivityLifecycleHandler handler) {
  return GetLifecycleHandlers().Add(std::move(handler));
}

void RemoveActivityLifecycleHandler(uint64_t token) {
  (void)GetLifecycleHandlers().Remove(token);
}

uint64_t AddConfigurationChangedHandler(ConfigurationChangedHandler handler) {
  return GetConfigurationHandlers().Add(std::move(handler));
}

void RemoveConfigurationChangedHandler(uint64_t token) {
  (void)GetConfigurationHandlers().Remove(token);
}

uint64_t AddTrimMemoryHandler(TrimMemoryHandler handler) {
  return GetTrimMemoryHandlers().Add(std::move(handler));
}

void RemoveTrimMemoryHandler(uint64_t token) {
  (void)GetTrimMemoryHandlers().Remove(token);
}

uint64_t AddDisplayEventHandler(DisplayEventHandler handler) {
  return GetDisplayEventHandlers().Add(std::move(handler));
}

void RemoveDisplayEventHandler(uint64_t token) {
  (void)GetDisplayEventHandlers().Remove(token);
}

uint64_t AddWindowInsetsHandler(WindowInsetsHandler handler) {
  return GetWindowInsetsHandlers().Add(std::move(handler));
}

void RemoveWindowInsetsHandler(uint64_t token) {
  (void)GetWindowInsetsHandlers().Remove(token);
}

void DispatchActivityLifecycle(JNIEnv* env, jobject activity, ActivityLifecycle event) {
  const bool was_active = g_active.load(std::memory_order_acquire);
  const bool next_active =
      env ? GetActivityStack().ApplyLifecycle(env, activity, event, was_active) : was_active;
  if (event == ActivityLifecycle::Resumed || next_active != was_active) {
    UpdateActiveState(next_active, event == ActivityLifecycle::Resumed);
  }

  auto handlers = GetLifecycleHandlers().Snapshot();
  for (auto& handler : handlers) {
    if (!handler)
      continue;
    try {
      handler(env, activity, event);
    } catch (...) {
      NATIVEAPI_LOG_ERROR("Android", "ActivityLifecycleHandler threw an exception");
    }
    ClearException(env);
  }
}

bool DispatchNewIntent(JNIEnv* env, jobject intent, bool is_launch) {
  if (!env || !intent)
    return false;
  auto handlers = GetNewIntentHandlers().Snapshot();
  for (auto& handler : handlers) {
    if (!handler)
      continue;
    bool handled = false;
    try {
      handled = handler(env, intent, is_launch);
    } catch (...) {
      NATIVEAPI_LOG_ERROR("Android", "NewIntentHandler threw an exception");
    }
    ClearException(env);
    if (handled)
      return true;
  }
  return false;
}

void DispatchConfigurationChanged(JNIEnv* env, jobject new_config) {
  if (!env || !new_config)
    return;
  auto handlers = GetConfigurationHandlers().Snapshot();
  for (auto& handler : handlers) {
    if (!handler)
      continue;
    try {
      handler(env, new_config);
    } catch (...) {
      NATIVEAPI_LOG_ERROR("Android", "ConfigurationChangedHandler threw an exception");
    }
    ClearException(env);
  }
}

void DispatchWindowInsets(JNIEnv* env,
                          jobject activity,
                          double safe_top,
                          double safe_right,
                          double safe_bottom,
                          double safe_left,
                          double kb_top,
                          double kb_right,
                          double kb_bottom,
                          double kb_left) {
  auto handlers = GetWindowInsetsHandlers().Snapshot();
  for (auto& handler : handlers) {
    if (!handler)
      continue;
    try {
      handler(env, activity, safe_top, safe_right, safe_bottom, safe_left, kb_top, kb_right,
              kb_bottom, kb_left);
    } catch (...) {
      NATIVEAPI_LOG_ERROR("Android", "WindowInsetsHandler threw an exception");
    }
    ClearException(env);
  }
}

void DispatchTrimMemory(JNIEnv* env, int level) {
  auto handlers = GetTrimMemoryHandlers().Snapshot();
  for (auto& handler : handlers) {
    if (!handler)
      continue;
    try {
      handler(env, level);
    } catch (...) {
      NATIVEAPI_LOG_ERROR("Android", "TrimMemoryHandler threw an exception");
    }
    if (env) {
      ClearException(env);
    }
  }
}

void DispatchDisplayEvent(JNIEnv* env, int event_type, int display_id) {
  auto handlers = GetDisplayEventHandlers().Snapshot();
  for (auto& handler : handlers) {
    if (!handler)
      continue;
    try {
      handler(env, event_type, display_id);
    } catch (...) {
      NATIVEAPI_LOG_ERROR("Android", "DisplayEventHandler threw an exception");
    }
    if (env) {
      ClearException(env);
    }
  }
}

int AllocateActivityResultRequest(ActivityResultCallback callback) {
  return GetActivityResultRouter().Allocate(std::move(callback));
}

bool CancelActivityResultRequest(int request_code) {
  return GetActivityResultRouter().Cancel(request_code);
}

bool DispatchActivityResult(JNIEnv* env, int request_code, int result_code, jobject data) {
  ActivityResultCallback callback = GetActivityResultRouter().Take(request_code);
  if (!callback)
    return false;
  try {
    callback(env, result_code, data);
  } catch (...) {
    NATIVEAPI_LOG_ERROR("Android", "ActivityResultCallback threw an exception");
  }
  ClearException(env);
  callback = nullptr;
  return true;
}

int AllocatePermissionsRequest(PermissionsResultCallback callback) {
  return GetPermissionsResultRouter().Allocate(std::move(callback));
}

bool CancelPermissionsRequest(int request_code) {
  return GetPermissionsResultRouter().Cancel(request_code);
}

bool DispatchRequestPermissionsResult(JNIEnv* env,
                                      int request_code,
                                      jobjectArray permissions,
                                      jintArray grant_results) {
  PermissionsResultCallback callback = GetPermissionsResultRouter().Take(request_code);
  if (!callback)
    return false;

  std::vector<std::string> permission_names;
  std::vector<int> grants;

  if (env && permissions) {
    const jsize count = env->GetArrayLength(permissions);
    if (!ClearException(env) && count > 0) {
      permission_names.reserve(static_cast<size_t>(count));
      for (jsize i = 0; i < count; ++i) {
        auto elem = static_cast<jstring>(env->GetObjectArrayElement(permissions, i));
        if (ClearException(env)) {
          permission_names.emplace_back();
          continue;
        }
        if (!elem) {
          permission_names.emplace_back();
          continue;
        }
        try {
          permission_names.push_back(FromJavaString(env, elem));
        } catch (...) {
          NATIVEAPI_LOG_WARN("Android", "Failed to decode permission string at index " << i);
          permission_names.emplace_back();
        }
        env->DeleteLocalRef(elem);
      }
    }
  }

  if (env && grant_results) {
    const jsize count = env->GetArrayLength(grant_results);
    if (!ClearException(env) && count > 0) {
      std::vector<jint> raw(static_cast<size_t>(count));
      env->GetIntArrayRegion(grant_results, 0, count, raw.data());
      if (!ClearException(env)) {
        grants.reserve(raw.size());
        for (jint value : raw) {
          grants.push_back(static_cast<int>(value));
        }
      }
    }
  }

  try {
    callback(env, permission_names, grants);
  } catch (...) {
    NATIVEAPI_LOG_ERROR("Android", "PermissionsResultCallback threw an exception");
  }
  ClearException(env);
  callback = nullptr;
  return true;
}

bool StartActivityForResult(JNIEnv* env, jobject intent, int request_code) {
  if (!env || !intent || request_code < 0)
    return false;
  if (env->PushLocalFrame(32) != JNI_OK) {
    ClearException(env);
    return false;
  }
  bool ok = false;
  jobject activity = AcquireCurrentActivity(env);
  if (activity) {
    jclass host_class = AcquireHostClass(env);
    if (host_class) {
      jmethodID launch = env->GetStaticMethodID(
          host_class, "launchActivityForResult",
          "(Landroid/app/Activity;Landroid/content/Intent;I)Z");
      if (!ClearException(env) && launch) {
        const jboolean launched = env->CallStaticBooleanMethod(
            host_class, launch, activity, intent, static_cast<jint>(request_code));
        if (!ClearException(env)) {
          ok = (launched == JNI_TRUE);
        }
      }
    } else {
      auto invoke_fallback = [&](JNIEnv* call_env, jobject call_activity, jobject call_intent) {
        jclass activity_class = call_env->GetObjectClass(call_activity);
        jmethodID start_method =
            activity_class ? call_env->GetMethodID(activity_class, "startActivityForResult",
                                                   "(Landroid/content/Intent;I)V")
                           : nullptr;
        if (!ClearException(call_env) && start_method) {
          call_env->CallVoidMethod(call_activity, start_method, call_intent,
                                   static_cast<jint>(request_code));
          return !ClearException(call_env);
        }
        return false;
      };
      if (IsMainThread() || !IsInitialized()) {
        ok = invoke_fallback(env, activity, intent);
      } else {
        jobject intent_global = env->NewGlobalRef(intent);
        if (intent_global) {
          RunSync([intent_global, &ok, &invoke_fallback]() {
            Environment main_env;
            if (!main_env) {
              return;
            }
            jobject main_activity = AcquireCurrentActivity(main_env.get());
            if (main_activity) {
              ok = invoke_fallback(main_env.get(), main_activity, intent_global);
            }
          });
          env->DeleteGlobalRef(intent_global);
        }
      }
    }
  }
  env->PopLocalFrame(nullptr);
  return ok;
}

bool RequestPermissions(JNIEnv* env,
                        const std::vector<std::string>& permissions,
                        int request_code) {
  if (!env || permissions.empty() || request_code < 0)
    return false;
  if (env->PushLocalFrame(static_cast<jint>(permissions.size()) + 32) != JNI_OK) {
    ClearException(env);
    return false;
  }
  bool ok = false;
  jobject activity = AcquireCurrentActivity(env);
  jclass string_class = activity ? env->FindClass("java/lang/String") : nullptr;
  if (activity && !ClearException(env) && string_class) {
    jobjectArray perm_array =
        env->NewObjectArray(static_cast<jsize>(permissions.size()), string_class, nullptr);
    bool array_ok = !ClearException(env) && perm_array != nullptr;
    for (size_t i = 0; array_ok && i < permissions.size(); ++i) {
      jstring str = ToJavaString(env, permissions[i]);
      if (!str) {
        array_ok = false;
        break;
      }
      env->SetObjectArrayElement(perm_array, static_cast<jsize>(i), str);
      if (ClearException(env)) {
        array_ok = false;
      }
    }
    if (array_ok) {
      jclass host_class = AcquireHostClass(env);
      if (host_class) {
        jmethodID launch = env->GetStaticMethodID(
            host_class, "launchRequestPermissions",
            "(Landroid/app/Activity;[Ljava/lang/String;I)Z");
        if (!ClearException(env) && launch) {
          const jboolean launched = env->CallStaticBooleanMethod(
              host_class, launch, activity, perm_array, static_cast<jint>(request_code));
          if (!ClearException(env)) {
            ok = (launched == JNI_TRUE);
          }
        }
      } else {
        auto invoke_fallback = [&](JNIEnv* call_env, jobject call_activity,
                                   jobjectArray call_perms) {
          jclass activity_class = call_env->GetObjectClass(call_activity);
          jmethodID req_method =
              activity_class
                  ? call_env->GetMethodID(activity_class, "requestPermissions",
                                          "([Ljava/lang/String;I)V")
                  : nullptr;
          if (!ClearException(call_env) && req_method) {
            call_env->CallVoidMethod(call_activity, req_method, call_perms,
                                     static_cast<jint>(request_code));
            return !ClearException(call_env);
          }
          return false;
        };
        if (IsMainThread() || !IsInitialized()) {
          ok = invoke_fallback(env, activity, perm_array);
        } else {
          auto perms_global = static_cast<jobjectArray>(env->NewGlobalRef(perm_array));
          if (perms_global) {
            RunSync([perms_global, &ok, &invoke_fallback]() {
              Environment main_env;
              if (!main_env) {
                return;
              }
              jobject main_activity = AcquireCurrentActivity(main_env.get());
              if (main_activity) {
                ok = invoke_fallback(main_env.get(), main_activity, perms_global);
              }
            });
            env->DeleteGlobalRef(perms_global);
          }
        }
      }
    }
  }
  env->PopLocalFrame(nullptr);
  return ok;
}

Environment::Environment() : vm_(GetJavaVM()) {
  if (!vm_)
    return;
  const jint result = vm_->GetEnv(reinterpret_cast<void**>(&env_), JNI_VERSION_1_6);
  if (result == JNI_EDETACHED) {
    const jint attach_result = vm_->AttachCurrentThread(&env_, nullptr);
    if (attach_result != JNI_OK) {
      NATIVEAPI_LOG_ERROR("Android", "AttachCurrentThread failed, status=" << attach_result);
      env_ = nullptr;
      return;
    }
    attached_ = true;
  } else if (result != JNI_OK) {
    NATIVEAPI_LOG_ERROR("Android", "GetEnv failed, status=" << result);
    env_ = nullptr;
    return;
  }
  const jint frame_result = env_->PushLocalFrame(64);
  if (frame_result != JNI_OK) {
    NATIVEAPI_LOG_ERROR("Android", "PushLocalFrame failed, status=" << frame_result);
    ClearException(env_);
    if (attached_)
      vm_->DetachCurrentThread();
    env_ = nullptr;
    attached_ = false;
    return;
  }
  frame_ = true;
}

Environment::~Environment() {
  if (frame_)
    env_->PopLocalFrame(nullptr);
  if (attached_ && vm_)
    vm_->DetachCurrentThread();
}

bool ClearException(JNIEnv* env) {
  if (!env || !env->ExceptionCheck())
    return false;
  env->ExceptionClear();
  return true;
}

bool Post(std::function<void()> work) {
  if (!IsInitialized())
    return false;
  if (!work)
    return true;
  std::lock_guard<std::mutex> lock(g_queue_mutex);
  g_tasks.push_back(std::move(work));
  uint64_t signal = 1;
  ssize_t written;
  do {
    written = write(g_wake_fd, &signal, sizeof(signal));
  } while (written < 0 && errno == EINTR);
  // A full eventfd is already readable, so EAGAIN does not lose the wakeup.
  if (written == sizeof(signal) || (written < 0 && errno == EAGAIN))
    return true;
  const int err = errno;
  NATIVEAPI_LOG_ERROR("Android", "eventfd write failed, errno=" << err);
  g_tasks.pop_back();
  return false;
}

bool RunSync(std::function<void()> work) {
  if (!IsInitialized())
    return false;
  if (!work)
    return true;
  if (IsMainThread()) {
    work();
    return true;
  }
  auto done = std::make_shared<std::promise<void>>();
  auto result = done->get_future();
  if (!Post([done, work = std::move(work)] {
        try {
          work();
          done->set_value();
        } catch (...) {
          done->set_exception(std::current_exception());
        }
      }))
    return false;
  result.get();
  return true;
}

bool SetClipboardPoll(std::function<void()> callback) {
  if (!IsInitialized())
    return false;
  std::function<void()> previous;
  bool ok = false;
  {
    std::lock_guard<std::mutex> lock(g_clipboard_mutex);
    ok = RefreshClipboardTimerLocked(static_cast<bool>(callback),
                                     g_active.load(std::memory_order_acquire));
    if (ok) {
      previous = std::move(g_clipboard_poll);
      g_clipboard_poll = std::move(callback);
    }
  }
  return ok;
}

jbyteArray ToJavaBytes(JNIEnv* env, const std::vector<unsigned char>& value) {
  if (!env || value.size() > static_cast<size_t>(std::numeric_limits<jsize>::max()))
    return nullptr;
  auto bytes = env->NewByteArray(static_cast<jsize>(value.size()));
  if (bytes && !value.empty())
    env->SetByteArrayRegion(bytes, 0, static_cast<jsize>(value.size()),
                            reinterpret_cast<const jbyte*>(value.data()));
  if (ClearException(env) || !bytes) {
    NATIVEAPI_LOG_WARN("Android", "ToJavaBytes JNI call failed");
    return nullptr;
  }
  return bytes;
}

std::vector<unsigned char> FromJavaBytes(JNIEnv* env, jbyteArray value) {
  if (!env || !value)
    return {};
  const jsize len = env->GetArrayLength(value);
  if (ClearException(env) || len <= 0)
    return {};
  std::vector<unsigned char> result(static_cast<size_t>(len));
  env->GetByteArrayRegion(value, 0, len, reinterpret_cast<jbyte*>(result.data()));
  if (ClearException(env)) {
    NATIVEAPI_LOG_WARN("Android", "FromJavaBytes JNI call failed");
    return {};
  }
  return result;
}

jstring ToJavaString(JNIEnv* env, const std::string& value) {
  if (!env)
    return nullptr;
  // JNI's NewStringUTF is modified UTF-8: it does not accept ordinary emoji.
  auto bytes = ToJavaBytes(env, std::vector<unsigned char>(value.begin(), value.end()));
  auto cls = env->FindClass("java/lang/String");
  auto ctor = cls ? env->GetMethodID(cls, "<init>", "([BLjava/lang/String;)V") : nullptr;
  auto charset = env->NewStringUTF("UTF-8");
  if (ClearException(env) || !bytes || !ctor || !charset) {
    if (bytes)
      env->DeleteLocalRef(bytes);
    if (cls)
      env->DeleteLocalRef(cls);
    if (charset)
      env->DeleteLocalRef(charset);
    NATIVEAPI_LOG_WARN("Android", "ToJavaString failed to prepare java/lang/String constructor");
    return nullptr;
  }
  auto result = static_cast<jstring>(env->NewObject(cls, ctor, bytes, charset));
  env->DeleteLocalRef(bytes);
  env->DeleteLocalRef(cls);
  env->DeleteLocalRef(charset);
  if (ClearException(env) || !result) {
    NATIVEAPI_LOG_WARN("Android", "ToJavaString NewObject failed");
    return nullptr;
  }
  return result;
}

std::string FromJavaString(JNIEnv* env, jstring value) {
  if (!env || !value)
    return {};
  const jsize length = env->GetStringLength(value);
  const jchar* chars = env->GetStringChars(value, nullptr);
  if (ClearException(env) || !chars)
    throw std::runtime_error("Cannot convert Java string");
  auto release = [env, value](const jchar* data) { env->ReleaseStringChars(value, data); };
  std::unique_ptr<const jchar, decltype(release)> retained(chars, release);
  std::string result;
  bool valid = true;
  for (jsize i = 0; i < length; ++i) {
    uint32_t scalar = chars[i];
    if (scalar >= 0xd800 && scalar <= 0xdbff) {
      if (++i >= length || chars[i] < 0xdc00 || chars[i] > 0xdfff) {
        valid = false;
        break;
      }
      scalar = 0x10000 + ((scalar - 0xd800) << 10) + (chars[i] - 0xdc00);
    } else if (scalar >= 0xdc00 && scalar <= 0xdfff) {
      valid = false;
      break;
    }
    if (scalar < 0x80)
      result += static_cast<char>(scalar);
    else if (scalar < 0x800) {
      result += static_cast<char>(0xc0 | (scalar >> 6));
      result += static_cast<char>(0x80 | (scalar & 63));
    } else if (scalar < 0x10000) {
      result += static_cast<char>(0xe0 | (scalar >> 12));
      result += static_cast<char>(0x80 | ((scalar >> 6) & 63));
      result += static_cast<char>(0x80 | (scalar & 63));
    } else {
      result += static_cast<char>(0xf0 | (scalar >> 18));
      result += static_cast<char>(0x80 | ((scalar >> 12) & 63));
      result += static_cast<char>(0x80 | ((scalar >> 6) & 63));
      result += static_cast<char>(0x80 | (scalar & 63));
    }
  }
  if (!valid)
    throw std::runtime_error("Invalid UTF-16 Java string");
  return result;
}

}  // namespace nativeapi::android

// Weak JNI_OnLoad captures JavaVM* automatically when the host shared library
// does not provide its own strong JNI_OnLoad. Hosts with a custom JNI_OnLoad
// override this cleanly without duplicate-symbol errors and can call
// nativeapi::android::SetJavaVM(vm) / Initialize(env, app_context).
extern "C" __attribute__((weak)) JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
  nativeapi::android::SetJavaVM(vm);
  return JNI_VERSION_1_6;
}

// JNI entry points for dev.nativeapi.NativeApiHost.
extern "C" JNIEXPORT jboolean JNICALL
Java_dev_nativeapi_NativeApiHost_nativeInitialize(JNIEnv* env,
                                                  jclass clazz,
                                                  jobject application_context) {
  nativeapi::android::CacheHostClass(env, clazz);
  return nativeapi::android::Initialize(env, application_context) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiHost_nativeAttachActivity(JNIEnv* env, jclass, jobject activity) {
  nativeapi::android::AttachActivity(env, activity);
}

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiHost_nativeDetachActivity(JNIEnv* env, jclass, jobject activity) {
  nativeapi::android::DetachActivity(env, activity);
}

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiHost_nativeDispatchActivityLifecycle(JNIEnv* env,
                                                                 jclass,
                                                                 jobject activity,
                                                                 jint event) {
  if (!nativeapi::android::IsValidLifecycleEvent(event)) {
    NATIVEAPI_LOG_WARN("Android", "Ignoring invalid ActivityLifecycle value: " << event);
    return;
  }
  nativeapi::android::DispatchActivityLifecycle(
      env, activity, static_cast<nativeapi::android::ActivityLifecycle>(event));
}

extern "C" JNIEXPORT jboolean JNICALL
Java_dev_nativeapi_NativeApiHost_nativeDispatchNewIntent(JNIEnv* env,
                                                         jclass,
                                                         jobject intent,
                                                         jboolean is_launch) {
  return nativeapi::android::DispatchNewIntent(env, intent, is_launch == JNI_TRUE) ? JNI_TRUE
                                                                                   : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiHost_nativeDispatchConfigurationChanged(JNIEnv* env,
                                                                    jclass,
                                                                    jobject new_config) {
  nativeapi::android::DispatchConfigurationChanged(env, new_config);
}

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiHost_nativeDispatchTrimMemory(JNIEnv* env, jclass, jint level) {
  nativeapi::android::DispatchTrimMemory(env, static_cast<int>(level));
}

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiHost_nativeDispatchDisplayEvent(JNIEnv* env,
                                                            jclass,
                                                            jint event_type,
                                                            jint display_id) {
  nativeapi::android::DispatchDisplayEvent(env, static_cast<int>(event_type),
                                           static_cast<int>(display_id));
}

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiHost_nativeDispatchWindowInsets(JNIEnv* env,
                                                            jclass,
                                                            jobject activity,
                                                            jdouble safe_top,
                                                            jdouble safe_right,
                                                            jdouble safe_bottom,
                                                            jdouble safe_left,
                                                            jdouble kb_top,
                                                            jdouble kb_right,
                                                            jdouble kb_bottom,
                                                            jdouble kb_left) {
  nativeapi::android::DispatchWindowInsets(env, activity, safe_top, safe_right, safe_bottom,
                                           safe_left, kb_top, kb_right, kb_bottom, kb_left);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_dev_nativeapi_NativeApiHost_nativeDispatchActivityResult(JNIEnv* env,
                                                              jclass,
                                                              jint request_code,
                                                              jint result_code,
                                                              jobject data) {
  return nativeapi::android::DispatchActivityResult(
             env, static_cast<int>(request_code), static_cast<int>(result_code), data)
             ? JNI_TRUE
             : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_dev_nativeapi_NativeApiHost_nativeDispatchRequestPermissionsResult(JNIEnv* env,
                                                                        jclass,
                                                                        jint request_code,
                                                                        jobjectArray permissions,
                                                                        jintArray grant_results) {
  return nativeapi::android::DispatchRequestPermissionsResult(env, static_cast<int>(request_code),
                                                              permissions, grant_results)
             ? JNI_TRUE
             : JNI_FALSE;
}

// Explicit C-linkage forwarding entry points for custom hosts that wire up JNI
// without shipping dev.nativeapi.NativeApiHost.
extern "C" JNIEXPORT jboolean JNICALL
nativeapi_android_initialize(JNIEnv* env, jobject application_context) {
  return nativeapi::android::Initialize(env, application_context) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL nativeapi_android_attach_activity(JNIEnv* env, jobject activity) {
  nativeapi::android::AttachActivity(env, activity);
}

extern "C" JNIEXPORT void JNICALL nativeapi_android_detach_activity(JNIEnv* env, jobject activity) {
  nativeapi::android::DetachActivity(env, activity);
}

extern "C" JNIEXPORT void JNICALL
nativeapi_android_dispatch_activity_lifecycle(JNIEnv* env, jobject activity, jint event) {
  if (!nativeapi::android::IsValidLifecycleEvent(event)) {
    NATIVEAPI_LOG_WARN("Android", "Ignoring invalid ActivityLifecycle value: " << event);
    return;
  }
  nativeapi::android::DispatchActivityLifecycle(
      env, activity, static_cast<nativeapi::android::ActivityLifecycle>(event));
}

extern "C" JNIEXPORT jboolean JNICALL
nativeapi_android_dispatch_new_intent(JNIEnv* env, jobject intent, jboolean is_launch) {
  return nativeapi::android::DispatchNewIntent(env, intent, is_launch == JNI_TRUE) ? JNI_TRUE
                                                                                   : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
nativeapi_android_dispatch_configuration_changed(JNIEnv* env, jobject new_config) {
  nativeapi::android::DispatchConfigurationChanged(env, new_config);
}

extern "C" JNIEXPORT void JNICALL nativeapi_android_dispatch_trim_memory(JNIEnv* env, jint level) {
  nativeapi::android::DispatchTrimMemory(env, static_cast<int>(level));
}

extern "C" JNIEXPORT void JNICALL
nativeapi_android_dispatch_display_event(JNIEnv* env, jint event_type, jint display_id) {
  nativeapi::android::DispatchDisplayEvent(env, static_cast<int>(event_type),
                                           static_cast<int>(display_id));
}

extern "C" JNIEXPORT void JNICALL
nativeapi_android_dispatch_window_insets(JNIEnv* env,
                                         jobject activity,
                                         jdouble safe_top,
                                         jdouble safe_right,
                                         jdouble safe_bottom,
                                         jdouble safe_left,
                                         jdouble kb_top,
                                         jdouble kb_right,
                                         jdouble kb_bottom,
                                         jdouble kb_left) {
  nativeapi::android::DispatchWindowInsets(env, activity, safe_top, safe_right, safe_bottom,
                                           safe_left, kb_top, kb_right, kb_bottom, kb_left);
}

extern "C" JNIEXPORT jboolean JNICALL
nativeapi_android_dispatch_activity_result(JNIEnv* env,
                                           jint request_code,
                                           jint result_code,
                                           jobject data) {
  return nativeapi::android::DispatchActivityResult(
             env, static_cast<int>(request_code), static_cast<int>(result_code), data)
             ? JNI_TRUE
             : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
nativeapi_android_dispatch_request_permissions_result(JNIEnv* env,
                                                      jint request_code,
                                                      jobjectArray permissions,
                                                      jintArray grant_results) {
  return nativeapi::android::DispatchRequestPermissionsResult(env, static_cast<int>(request_code),
                                                              permissions, grant_results)
             ? JNI_TRUE
             : JNI_FALSE;
}
