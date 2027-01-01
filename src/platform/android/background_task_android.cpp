#include "../../background_task.h"

#include <android/looper.h>
#include <jni.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "../../foundation/log.h"
#include "../shared/background_task_registry.h"
#include "android_runtime.h"

namespace nativeapi {
namespace {

constexpr int64_t kMaxLeaseDurationMs = 180000;
constexpr jint kPartialWakeLock = 1;  // PowerManager.PARTIAL_WAKE_LOCK
constexpr jint kPermissionGranted = 0;  // PackageManager.PERMISSION_GRANTED
constexpr size_t kMaxWakeLockTagLength = 128;

using SteadyClock = std::chrono::steady_clock;

struct AndroidLease {
  SteadyClock::time_point deadline{};
  jobject wake_lock = nullptr;  // GlobalRef to PowerManager.WakeLock, or nullptr
};

std::string MakeWakeLockTag(const std::string& reason) {
  std::string tag = "nativeapi:";
  if (reason.empty()) {
    tag += "BackgroundTask";
  } else {
    tag += reason;
  }
  if (tag.size() > kMaxWakeLockTagLength) {
    tag.resize(kMaxWakeLockTagLength);
  }
  return tag;
}

bool HasWakeLockPermission(JNIEnv* env, jobject context) {
  if (!env || !context) {
    return false;
  }
  jclass context_class = env->GetObjectClass(context);
  if (android::ClearException(env) || !context_class) {
    return false;
  }
  jmethodID check_perm = env->GetMethodID(context_class, "checkCallingOrSelfPermission",
                                          "(Ljava/lang/String;)I");
  if (android::ClearException(env) || !check_perm) {
    return false;
  }
  jstring perm = android::ToJavaString(env, "android.permission.WAKE_LOCK");
  if (!perm) {
    return false;
  }
  const jint granted = env->CallIntMethod(context, check_perm, perm);
  if (android::ClearException(env)) {
    return false;
  }
  return granted == kPermissionGranted;
}

jobject TryAcquireWakeLock(const std::string& reason) {
  android::Environment scope;
  JNIEnv* env = scope.get();
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    return nullptr;
  }

  if (!HasWakeLockPermission(env, context)) {
    return nullptr;
  }

  jclass context_class = env->GetObjectClass(context);
  if (android::ClearException(env) || !context_class) {
    return nullptr;
  }
  jmethodID get_service = env->GetMethodID(context_class, "getSystemService",
                                           "(Ljava/lang/String;)Ljava/lang/Object;");
  if (android::ClearException(env) || !get_service) {
    return nullptr;
  }
  jstring power_service_name = android::ToJavaString(env, "power");
  if (!power_service_name) {
    return nullptr;
  }
  jobject power_manager = env->CallObjectMethod(context, get_service, power_service_name);
  if (android::ClearException(env) || !power_manager) {
    return nullptr;
  }

  jclass pm_class = env->GetObjectClass(power_manager);
  if (android::ClearException(env) || !pm_class) {
    return nullptr;
  }
  jmethodID new_wake_lock = env->GetMethodID(
      pm_class, "newWakeLock", "(ILjava/lang/String;)Landroid/os/PowerManager$WakeLock;");
  if (android::ClearException(env) || !new_wake_lock) {
    return nullptr;
  }
  jstring tag = android::ToJavaString(env, MakeWakeLockTag(reason));
  if (!tag) {
    return nullptr;
  }
  jobject wake_lock = env->CallObjectMethod(power_manager, new_wake_lock, kPartialWakeLock, tag);
  if (android::ClearException(env) || !wake_lock) {
    return nullptr;
  }

  jclass wl_class = env->GetObjectClass(wake_lock);
  if (android::ClearException(env) || !wl_class) {
    return nullptr;
  }

  jmethodID set_ref_counted = env->GetMethodID(wl_class, "setReferenceCounted", "(Z)V");
  if (!android::ClearException(env) && set_ref_counted) {
    env->CallVoidMethod(wake_lock, set_ref_counted, JNI_FALSE);
    android::ClearException(env);
  }

  jmethodID acquire = env->GetMethodID(wl_class, "acquire", "(J)V");
  if (android::ClearException(env) || !acquire) {
    return nullptr;
  }
  env->CallVoidMethod(wake_lock, acquire, static_cast<jlong>(kMaxLeaseDurationMs));
  if (android::ClearException(env)) {
    NATIVEAPI_LOG_WARN("BackgroundTask",
                       "PowerManager.WakeLock.acquire threw; falling back to in-process lease");
    return nullptr;
  }

  jobject global_ref = env->NewGlobalRef(wake_lock);
  if (android::ClearException(env)) {
    return nullptr;
  }
  return global_ref;
}

void ReleaseWakeLock(jobject wake_lock) {
  if (!wake_lock) {
    return;
  }
  android::Environment scope;
  JNIEnv* env = scope.get();
  if (!env) {
    return;
  }

  jclass wl_class = env->GetObjectClass(wake_lock);
  if (!android::ClearException(env) && wl_class) {
    jmethodID is_held = env->GetMethodID(wl_class, "isHeld", "()Z");
    jmethodID release = env->GetMethodID(wl_class, "release", "()V");
    if (!android::ClearException(env) && release) {
      bool held = true;
      if (is_held) {
        held = (env->CallBooleanMethod(wake_lock, is_held) == JNI_TRUE);
        if (android::ClearException(env)) {
          held = false;
        }
      }
      if (held) {
        env->CallVoidMethod(wake_lock, release);
        android::ClearException(env);
      }
    }
  }

  env->DeleteGlobalRef(wake_lock);
  android::ClearException(env);
}

struct AndroidSharedState;

std::mutex g_timer_state_mutex;
std::weak_ptr<AndroidSharedState> g_timer_state;

int OnLeaseTimerCallback(int fd, int events, void* data);

struct AndroidSharedState {
  detail::BackgroundTaskRegistry<AndroidLease> registry;
  std::mutex timer_mutex;
  ALooper* main_looper = nullptr;
  int timer_fd = -1;
  std::atomic<bool> shutting_down{false};

  void EnsureTimerAttachedOnMainLocked() {
    if (shutting_down.load(std::memory_order_acquire)) {
      return;
    }
    if (timer_fd >= 0) {
      return;
    }
    ALooper* looper = ALooper_forThread();
    if (!looper) {
      return;
    }
    const int fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (fd < 0) {
      NATIVEAPI_LOG_WARN("BackgroundTask", "timerfd_create failed, errno=" << errno);
      return;
    }
    if (ALooper_addFd(looper, fd, ALOOPER_POLL_CALLBACK, ALOOPER_EVENT_INPUT, OnLeaseTimerCallback,
                      nullptr) != 1) {
      NATIVEAPI_LOG_WARN("BackgroundTask", "ALooper_addFd failed for background task timer");
      close(fd);
      return;
    }
    ALooper_acquire(looper);
    main_looper = looper;
    timer_fd = fd;
  }

  void RearmTimerOnMain() {
    std::lock_guard<std::mutex> lock(timer_mutex);
    if (shutting_down.load(std::memory_order_acquire)) {
      return;
    }

    bool has_active = false;
    SteadyClock::time_point earliest{};
    registry.ForEach([&](BackgroundTaskId, const AndroidLease& lease) {
      if (!has_active || lease.deadline < earliest) {
        earliest = lease.deadline;
        has_active = true;
      }
    });

    if (!has_active) {
      if (timer_fd >= 0) {
        itimerspec disarm{};
        timerfd_settime(timer_fd, 0, &disarm, nullptr);
      }
      return;
    }

    EnsureTimerAttachedOnMainLocked();
    if (timer_fd < 0) {
      return;
    }

    const auto now = SteadyClock::now();
    int64_t delay_ns = 1000000;  // 1 ms minimum for already-due timers
    if (earliest > now) {
      delay_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(earliest - now).count();
      if (delay_ns < 1000000) {
        delay_ns = 1000000;
      }
    }

    itimerspec spec{};
    spec.it_value.tv_sec = static_cast<time_t>(delay_ns / 1000000000LL);
    spec.it_value.tv_nsec = static_cast<long>(delay_ns % 1000000000LL);
    if (timerfd_settime(timer_fd, 0, &spec, nullptr) != 0) {
      NATIVEAPI_LOG_WARN("BackgroundTask", "timerfd_settime failed, errno=" << errno);
    }
  }

  void HandleTimerFiredOnMain() {
    if (shutting_down.load(std::memory_order_acquire)) {
      return;
    }

    const auto now = SteadyClock::now();
    std::vector<BackgroundTaskId> expired_ids;
    registry.ForEach([&](BackgroundTaskId id, const AndroidLease& lease) {
      if (lease.deadline <= now) {
        expired_ids.push_back(id);
      }
    });

    for (BackgroundTaskId id : expired_ids) {
      registry.Expire(id, [](AndroidLease lease) { ReleaseWakeLock(lease.wake_lock); });
    }

    RearmTimerOnMain();
  }

  void DetachTimerOnMain() {
    std::lock_guard<std::mutex> lock(timer_mutex);
    if (timer_fd >= 0) {
      if (main_looper) {
        ALooper_removeFd(main_looper, timer_fd);
        ALooper_release(main_looper);
        main_looper = nullptr;
      }
      close(timer_fd);
      timer_fd = -1;
    }
  }
};

int OnLeaseTimerCallback(int fd, int, void*) {
  uint64_t expirations = 0;
  while (read(fd, &expirations, sizeof(expirations)) > 0) {
  }
  std::shared_ptr<AndroidSharedState> state;
  {
    std::lock_guard<std::mutex> lock(g_timer_state_mutex);
    state = g_timer_state.lock();
  }
  if (state) {
    state->HandleTimerFiredOnMain();
  }
  return 1;
}

}  // namespace

class BackgroundTaskManager::Impl {
 public:
  Impl() : state_(std::make_shared<AndroidSharedState>()) {
    std::lock_guard<std::mutex> lock(g_timer_state_mutex);
    g_timer_state = state_;
  }

  ~Impl() {
    state_->shutting_down.store(true, std::memory_order_release);
    {
      std::lock_guard<std::mutex> lock(g_timer_state_mutex);
      if (g_timer_state.lock() == state_) {
        g_timer_state.reset();
      }
    }
    state_->registry.ClearAll([](AndroidLease lease) { ReleaseWakeLock(lease.wake_lock); });
    if (android::IsInitialized()) {
      auto state = state_;
      if (android::IsMainLooperThread()) {
        state->DetachTimerOnMain();
      } else {
        android::Post([state]() { state->DetachTimerOnMain(); });
      }
    }
  }

  static bool IsSupported() { return android::IsInitialized(); }

  BackgroundTaskId BeginTask(const std::string& reason, std::function<void()> on_expiration) {
    if (!android::IsInitialized()) {
      return 0;
    }

    AndroidLease lease;
    lease.deadline = SteadyClock::now() + std::chrono::milliseconds(kMaxLeaseDurationMs);
    lease.wake_lock = TryAcquireWakeLock(reason);

    const BackgroundTaskId task_id = state_->registry.Insert(lease, std::move(on_expiration));
    std::weak_ptr<AndroidSharedState> weak_state = state_;
    if (!android::Post([weak_state]() {
          if (auto state = weak_state.lock()) {
            state->RearmTimerOnMain();
          }
        })) {
      state_->registry.End(task_id,
                           [](AndroidLease claimed) { ReleaseWakeLock(claimed.wake_lock); });
      return 0;
    }
    return task_id;
  }

  bool EndTask(BackgroundTaskId task_id) {
    const bool ended = state_->registry.End(
        task_id, [](AndroidLease lease) { ReleaseWakeLock(lease.wake_lock); });
    if (ended && android::IsInitialized()) {
      std::weak_ptr<AndroidSharedState> weak_state = state_;
      android::Post([weak_state]() {
        if (auto state = weak_state.lock()) {
          state->RearmTimerOnMain();
        }
      });
    }
    return ended;
  }

  int64_t GetRemainingTimeMs(BackgroundTaskId task_id) const {
    int64_t remaining_ms = 0;
    const bool active = state_->registry.Inspect(task_id, [&](const AndroidLease& lease) {
      const auto now = SteadyClock::now();
      if (lease.deadline > now) {
        const auto diff =
            std::chrono::duration_cast<std::chrono::milliseconds>(lease.deadline - now).count();
        remaining_ms = std::max<int64_t>(1, diff);
      } else {
        remaining_ms = 0;
      }
    });
    return active ? remaining_ms : 0;
  }

 private:
  std::shared_ptr<AndroidSharedState> state_;
};

BackgroundTaskManager::BackgroundTaskManager() : pimpl_(std::make_unique<Impl>()) {}

BackgroundTaskManager::~BackgroundTaskManager() = default;

bool BackgroundTaskManager::IsSupported() {
  return Impl::IsSupported();
}

BackgroundTaskId BackgroundTaskManager::BeginTask(const std::string& reason,
                                                  std::function<void()> on_expiration) {
  return pimpl_->BeginTask(reason, std::move(on_expiration));
}

bool BackgroundTaskManager::EndTask(BackgroundTaskId task_id) {
  return pimpl_->EndTask(task_id);
}

int64_t BackgroundTaskManager::GetRemainingTimeMs(BackgroundTaskId task_id) const {
  return pimpl_->GetRemainingTimeMs(task_id);
}

}  // namespace nativeapi
