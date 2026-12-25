#include "../../power_monitor.h"

#include <android/looper.h>
#include <dlfcn.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <memory>
#include <mutex>

#include "../../foundation/log.h"
#include "android_runtime.h"

namespace nativeapi {
namespace {

constexpr jint kBatteryPropertyCapacity = 4;
constexpr jint kBatteryStatusUnknown = 1;
constexpr jint kBatteryStatusCharging = 2;
constexpr jint kBatteryStatusDischarging = 3;
constexpr jint kBatteryStatusNotCharging = 4;
constexpr jint kBatteryStatusFull = 5;

struct BatterySnapshot {
  int level = -1;
  BatteryState state = BatteryState::Unknown;

  bool operator==(const BatterySnapshot& other) const {
    return level == other.level && state == other.state;
  }
  bool operator!=(const BatterySnapshot& other) const { return !(*this == other); }
};

struct AThermalManagerOpaque;
using AThermalStatusListenerFn = void (*)(void* data, int32_t status);
using AThermalAcquireManagerFn = AThermalManagerOpaque* (*)();
using AThermalReleaseManagerFn = void (*)(AThermalManagerOpaque*);
using AThermalRegisterListenerFn = int (*)(AThermalManagerOpaque*, AThermalStatusListenerFn, void*);
using AThermalUnregisterListenerFn = int (*)(AThermalManagerOpaque*,
                                             AThermalStatusListenerFn,
                                             void*);

struct ThermalNdkApi {
  AThermalAcquireManagerFn acquire = nullptr;
  AThermalReleaseManagerFn release = nullptr;
  AThermalRegisterListenerFn register_listener = nullptr;
  AThermalUnregisterListenerFn unregister_listener = nullptr;

  bool IsAvailable() const {
    return acquire != nullptr && release != nullptr && register_listener != nullptr &&
           unregister_listener != nullptr;
  }
};

const ThermalNdkApi& GetThermalNdkApi() {
  static ThermalNdkApi api = []() {
    ThermalNdkApi loaded;
    loaded.acquire =
        reinterpret_cast<AThermalAcquireManagerFn>(dlsym(RTLD_DEFAULT, "AThermal_acquireManager"));
    loaded.release =
        reinterpret_cast<AThermalReleaseManagerFn>(dlsym(RTLD_DEFAULT, "AThermal_releaseManager"));
    loaded.register_listener = reinterpret_cast<AThermalRegisterListenerFn>(
        dlsym(RTLD_DEFAULT, "AThermal_registerThermalStatusListener"));
    loaded.unregister_listener = reinterpret_cast<AThermalUnregisterListenerFn>(
        dlsym(RTLD_DEFAULT, "AThermal_unregisterThermalStatusListener"));
    return loaded;
  }();
  return api;
}

ThermalState MapAndroidThermalStatus(int32_t status) {
  switch (status) {
    case 0:  // THERMAL_STATUS_NONE
      return ThermalState::Nominal;
    case 1:  // THERMAL_STATUS_LIGHT
    case 2:  // THERMAL_STATUS_MODERATE
      return ThermalState::Fair;
    case 3:  // THERMAL_STATUS_SEVERE
      return ThermalState::Serious;
    case 4:  // THERMAL_STATUS_CRITICAL
    case 5:  // THERMAL_STATUS_EMERGENCY
    case 6:  // THERMAL_STATUS_SHUTDOWN
      return ThermalState::Critical;
    default:
      return ThermalState::Unknown;
  }
}

int QueryApiLevel(JNIEnv* env) {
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

jobject GetSystemService(JNIEnv* env, const char* service_name) {
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    return nullptr;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) {
    return nullptr;
  }
  jmethodID get_service =
      env->GetMethodID(ctx_cls, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !get_service) {
    return nullptr;
  }
  jstring name_str = android::ToJavaString(env, service_name);
  if (!name_str) {
    return nullptr;
  }
  jobject service = env->CallObjectMethod(context, get_service, name_str);
  env->DeleteLocalRef(name_str);
  if (android::ClearException(env)) {
    return nullptr;
  }
  return service;
}

jobject QueryStickyBatteryIntent(JNIEnv* env) {
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    return nullptr;
  }
  jclass filter_cls = env->FindClass("android/content/IntentFilter");
  if (android::ClearException(env) || !filter_cls) {
    return nullptr;
  }
  jmethodID filter_ctor = env->GetMethodID(filter_cls, "<init>", "(Ljava/lang/String;)V");
  jstring action = android::ToJavaString(env, "android.intent.action.BATTERY_CHANGED");
  if (android::ClearException(env) || !filter_ctor || !action) {
    if (action) {
      env->DeleteLocalRef(action);
    }
    env->DeleteLocalRef(filter_cls);
    return nullptr;
  }
  jobject filter = env->NewObject(filter_cls, filter_ctor, action);
  env->DeleteLocalRef(action);
  env->DeleteLocalRef(filter_cls);
  if (android::ClearException(env) || !filter) {
    return nullptr;
  }

  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) {
    env->DeleteLocalRef(filter);
    return nullptr;
  }
  jmethodID register_receiver = env->GetMethodID(
      ctx_cls, "registerReceiver",
      "(Landroid/content/BroadcastReceiver;Landroid/content/IntentFilter;)Landroid/content/Intent;");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !register_receiver) {
    env->DeleteLocalRef(filter);
    return nullptr;
  }

  jobject intent = env->CallObjectMethod(context, register_receiver, nullptr, filter);
  env->DeleteLocalRef(filter);
  if (android::ClearException(env)) {
    return nullptr;
  }
  return intent;
}

jint GetIntentIntExtra(JNIEnv* env,
                       jobject intent,
                       jmethodID method,
                       const char* key,
                       jint default_value) {
  jstring jkey = android::ToJavaString(env, key);
  if (!jkey) {
    return default_value;
  }
  const jint value = env->CallIntMethod(intent, method, jkey, default_value);
  env->DeleteLocalRef(jkey);
  if (android::ClearException(env)) {
    return default_value;
  }
  return value;
}

bool GetIntentBoolExtra(JNIEnv* env,
                        jobject intent,
                        jmethodID method,
                        const char* key,
                        bool default_value) {
  jstring jkey = android::ToJavaString(env, key);
  if (!jkey) {
    return default_value;
  }
  const jboolean value =
      env->CallBooleanMethod(intent, method, jkey, default_value ? JNI_TRUE : JNI_FALSE);
  env->DeleteLocalRef(jkey);
  if (android::ClearException(env)) {
    return default_value;
  }
  return value == JNI_TRUE;
}

int QueryBatteryManagerCapacity(JNIEnv* env) {
  jobject manager = GetSystemService(env, "batterymanager");
  if (!manager) {
    return -1;
  }
  jclass cls = env->GetObjectClass(manager);
  if (android::ClearException(env) || !cls) {
    env->DeleteLocalRef(manager);
    return -1;
  }
  jmethodID get_int_prop = env->GetMethodID(cls, "getIntProperty", "(I)I");
  env->DeleteLocalRef(cls);
  if (android::ClearException(env) || !get_int_prop) {
    env->DeleteLocalRef(manager);
    return -1;
  }
  const jint capacity = env->CallIntMethod(manager, get_int_prop, kBatteryPropertyCapacity);
  env->DeleteLocalRef(manager);
  if (android::ClearException(env) || capacity < 0 || capacity > 100) {
    return -1;
  }
  return static_cast<int>(capacity);
}

BatterySnapshot ReadAndroidBattery() {
  BatterySnapshot snapshot;
  if (!android::IsInitialized()) {
    return snapshot;
  }
  android::Environment scope;
  if (!scope) {
    return snapshot;
  }
  JNIEnv* env = scope.get();

  const int manager_capacity = QueryBatteryManagerCapacity(env);
  jobject intent = QueryStickyBatteryIntent(env);
  if (!intent) {
    snapshot.level = manager_capacity;
    return snapshot;
  }

  jclass intent_cls = env->GetObjectClass(intent);
  if (android::ClearException(env) || !intent_cls) {
    env->DeleteLocalRef(intent);
    snapshot.level = manager_capacity;
    return snapshot;
  }

  jmethodID get_int_extra = env->GetMethodID(intent_cls, "getIntExtra", "(Ljava/lang/String;I)I");
  jmethodID get_bool_extra =
      env->GetMethodID(intent_cls, "getBooleanExtra", "(Ljava/lang/String;Z)Z");
  env->DeleteLocalRef(intent_cls);
  if (android::ClearException(env) || !get_int_extra || !get_bool_extra) {
    env->DeleteLocalRef(intent);
    snapshot.level = manager_capacity;
    return snapshot;
  }

  const bool present = GetIntentBoolExtra(env, intent, get_bool_extra, "present", true);
  if (!present) {
    env->DeleteLocalRef(intent);
    snapshot.level = -1;
    snapshot.state = BatteryState::NoBattery;
    return snapshot;
  }

  int level = manager_capacity;
  if (level < 0) {
    const jint raw_level = GetIntentIntExtra(env, intent, get_int_extra, "level", -1);
    const jint raw_scale = GetIntentIntExtra(env, intent, get_int_extra, "scale", -1);
    if (raw_level >= 0 && raw_scale > 0) {
      level = std::clamp(static_cast<int>((raw_level * 100) / raw_scale), 0, 100);
    }
  }
  snapshot.level = level;

  const jint status = GetIntentIntExtra(env, intent, get_int_extra, "status", kBatteryStatusUnknown);
  const jint plugged = GetIntentIntExtra(env, intent, get_int_extra, "plugged", 0);
  env->DeleteLocalRef(intent);

  switch (status) {
    case kBatteryStatusCharging:
      snapshot.state = BatteryState::Charging;
      break;
    case kBatteryStatusDischarging:
      snapshot.state = BatteryState::Unplugged;
      break;
    case kBatteryStatusNotCharging:
      snapshot.state =
          (plugged != 0 && snapshot.level >= 100) ? BatteryState::Full : BatteryState::Unplugged;
      break;
    case kBatteryStatusFull:
      snapshot.state = BatteryState::Full;
      break;
    case kBatteryStatusUnknown:
    default:
      snapshot.state = BatteryState::Unknown;
      break;
  }
  return snapshot;
}

bool ReadAndroidPowerSaveMode() {
  if (!android::IsInitialized()) {
    return false;
  }
  android::Environment scope;
  if (!scope) {
    return false;
  }
  JNIEnv* env = scope.get();
  jobject pm = GetSystemService(env, "power");
  if (!pm) {
    return false;
  }
  jclass cls = env->GetObjectClass(pm);
  if (android::ClearException(env) || !cls) {
    env->DeleteLocalRef(pm);
    return false;
  }
  jmethodID is_power_save = env->GetMethodID(cls, "isPowerSaveMode", "()Z");
  env->DeleteLocalRef(cls);
  if (android::ClearException(env) || !is_power_save) {
    env->DeleteLocalRef(pm);
    return false;
  }
  const jboolean result = env->CallBooleanMethod(pm, is_power_save);
  env->DeleteLocalRef(pm);
  if (android::ClearException(env)) {
    return false;
  }
  return result == JNI_TRUE;
}

ThermalState ReadAndroidThermalState() {
  if (!android::IsInitialized()) {
    return ThermalState::Unknown;
  }
  android::Environment scope;
  if (!scope) {
    return ThermalState::Unknown;
  }
  JNIEnv* env = scope.get();
  if (QueryApiLevel(env) < 29) {
    return ThermalState::Unknown;
  }
  jobject pm = GetSystemService(env, "power");
  if (!pm) {
    return ThermalState::Unknown;
  }
  jclass cls = env->GetObjectClass(pm);
  if (android::ClearException(env) || !cls) {
    env->DeleteLocalRef(pm);
    return ThermalState::Unknown;
  }
  jmethodID get_thermal = env->GetMethodID(cls, "getCurrentThermalStatus", "()I");
  env->DeleteLocalRef(cls);
  if (android::ClearException(env) || !get_thermal) {
    env->DeleteLocalRef(pm);
    return ThermalState::Unknown;
  }
  const jint status = env->CallIntMethod(pm, get_thermal);
  env->DeleteLocalRef(pm);
  if (android::ClearException(env)) {
    return ThermalState::Unknown;
  }
  return MapAndroidThermalStatus(static_cast<int32_t>(status));
}

}  // namespace

class PowerMonitor::Impl {
 public:
  explicit Impl(PowerMonitor* owner) : owner_(owner) {}

  ~Impl() { Stop(); }

  void Start() {
    std::shared_ptr<WatchState> state;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (listening_ || !android::IsInitialized()) {
        return;
      }
      listening_ = true;

      state = std::make_shared<WatchState>();
      state->owner = owner_;
      state->last_battery = ReadAndroidBattery();
      state->last_power_save = ReadAndroidPowerSaveMode();
      state->last_thermal = ReadAndroidThermalState();
      watch_state_ = state;

      const auto& thermal_api = GetThermalNdkApi();
      if (thermal_api.IsAvailable()) {
        thermal_manager_ = thermal_api.acquire();
        if (thermal_manager_) {
          if (thermal_api.register_listener(thermal_manager_, OnNdkThermalStatusChanged,
                                            state.get()) == 0) {
            thermal_listener_registered_ = true;
            state->has_ndk_thermal_listener.store(true, std::memory_order_release);
          } else {
            thermal_api.release(thermal_manager_);
            thermal_manager_ = nullptr;
          }
        }
      }

      lifecycle_token_ = android::AddActivityLifecycleHandler(
          [state](JNIEnv*, jobject, android::ActivityLifecycle event) {
            if (!state->active.load(std::memory_order_acquire)) {
              return;
            }
            if (event == android::ActivityLifecycle::Stopped && !android::IsActive()) {
              bool emit_suspend = false;
              {
                std::lock_guard<std::mutex> slock(state->state_mutex);
                if (!state->suspended) {
                  state->suspended = true;
                  emit_suspend = true;
                }
              }
              if (emit_suspend) {
                state->owner->EmitAsync<SystemSuspendedEvent>();
              }
            } else if (event == android::ActivityLifecycle::Started ||
                       event == android::ActivityLifecycle::Resumed) {
              bool emit_resume = false;
              {
                std::lock_guard<std::mutex> slock(state->state_mutex);
                if (state->suspended) {
                  state->suspended = false;
                  emit_resume = true;
                }
              }
              if (emit_resume) {
                state->owner->EmitAsync<SystemResumedEvent>();
              }
              PollSnapshot(state);
            }
          });
    }

    // Never hold mutex_ across android::RunSync to avoid lock-order inversion
    // with the Android main thread.
    android::RunSync([state] {
      std::lock_guard<std::mutex> tlock(state->timer_mutex);
      if (!state->active.load(std::memory_order_acquire)) {
        return;
      }
      ALooper* looper = ALooper_forThread();
      if (!looper) {
        return;
      }
      const int fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
      if (fd < 0) {
        NATIVEAPI_LOG_WARN("PowerMonitor", "timerfd_create failed, errno=" << errno);
        return;
      }
      itimerspec interval{};
      interval.it_value.tv_nsec = 500000000;
      interval.it_interval = interval.it_value;
      if (timerfd_settime(fd, 0, &interval, nullptr) != 0) {
        NATIVEAPI_LOG_WARN("PowerMonitor", "timerfd_settime failed, errno=" << errno);
        close(fd);
        return;
      }
      auto* ctx = new std::shared_ptr<WatchState>(state);
      if (ALooper_addFd(looper, fd, ALOOPER_POLL_CALLBACK, ALOOPER_EVENT_INPUT, OnTimerTick,
                        ctx) != 1) {
        NATIVEAPI_LOG_WARN("PowerMonitor", "ALooper_addFd failed for power monitor timer");
        delete ctx;
        close(fd);
        return;
      }
      ALooper_acquire(looper);
      state->poll_looper = looper;
      state->poll_fd = fd;
      state->poll_ctx = ctx;
    });
  }

  void Stop() {
    uint64_t lifecycle_token = 0;
    AThermalManagerOpaque* thermal_manager = nullptr;
    bool thermal_registered = false;
    std::shared_ptr<WatchState> state;

    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!listening_) {
        return;
      }
      listening_ = false;
      state = std::move(watch_state_);
      if (state) {
        state->active.store(false, std::memory_order_release);
      }
      lifecycle_token = lifecycle_token_;
      lifecycle_token_ = 0;
      thermal_manager = thermal_manager_;
      thermal_manager_ = nullptr;
      thermal_registered = thermal_listener_registered_;
      thermal_listener_registered_ = false;
    }

    if (lifecycle_token != 0) {
      android::RemoveActivityLifecycleHandler(lifecycle_token);
    }

    if (thermal_manager) {
      const auto& thermal_api = GetThermalNdkApi();
      if (thermal_registered && state && thermal_api.unregister_listener) {
        thermal_api.unregister_listener(thermal_manager, OnNdkThermalStatusChanged, state.get());
      }
      if (thermal_api.release) {
        thermal_api.release(thermal_manager);
      }
    }

    if (state) {
      auto cleanup_timer = [state] {
        ALooper* looper = nullptr;
        int fd = -1;
        std::shared_ptr<WatchState>* ctx = nullptr;
        {
          std::lock_guard<std::mutex> tlock(state->timer_mutex);
          looper = state->poll_looper;
          state->poll_looper = nullptr;
          fd = state->poll_fd;
          state->poll_fd = -1;
          ctx = state->poll_ctx;
          state->poll_ctx = nullptr;
        }
        if (looper && fd >= 0) {
          ALooper_removeFd(looper, fd);
        }
        if (fd >= 0) {
          close(fd);
        }
        if (looper) {
          ALooper_release(looper);
        }
        delete ctx;
      };

      if (!android::RunSync(cleanup_timer)) {
        cleanup_timer();
      }
    }
  }

 private:
  struct WatchState {
    PowerMonitor* owner = nullptr;
    std::atomic<bool> active{true};
    std::atomic<bool> has_ndk_thermal_listener{false};
    std::mutex state_mutex;
    BatterySnapshot last_battery;
    bool last_power_save = false;
    ThermalState last_thermal = ThermalState::Unknown;
    bool suspended = false;
    std::mutex timer_mutex;
    ALooper* poll_looper = nullptr;
    int poll_fd = -1;
    std::shared_ptr<WatchState>* poll_ctx = nullptr;
  };

  static void OnNdkThermalStatusChanged(void* data, int32_t status) {
    auto* state = static_cast<WatchState*>(data);
    if (!state || !state->active.load(std::memory_order_acquire)) {
      return;
    }
    const ThermalState current = MapAndroidThermalStatus(status);
    bool changed = false;
    {
      std::lock_guard<std::mutex> lock(state->state_mutex);
      if (!state->active.load(std::memory_order_acquire)) {
        return;
      }
      if (current != state->last_thermal) {
        state->last_thermal = current;
        changed = true;
      }
    }
    if (changed) {
      state->owner->EmitAsync<PowerThermalStateChangedEvent>(current);
    }
  }

  static void PollSnapshot(const std::shared_ptr<WatchState>& state) {
    if (!state || !state->active.load(std::memory_order_acquire)) {
      return;
    }
    const BatterySnapshot battery = ReadAndroidBattery();
    const bool power_save = ReadAndroidPowerSaveMode();
    const bool poll_thermal = !state->has_ndk_thermal_listener.load(std::memory_order_acquire);
    const ThermalState thermal =
        poll_thermal ? ReadAndroidThermalState() : ThermalState::Unknown;

    bool battery_changed = false;
    bool power_save_changed = false;
    bool thermal_changed = false;
    {
      std::lock_guard<std::mutex> lock(state->state_mutex);
      if (!state->active.load(std::memory_order_acquire)) {
        return;
      }
      if (battery != state->last_battery) {
        state->last_battery = battery;
        battery_changed = true;
      }
      if (power_save != state->last_power_save) {
        state->last_power_save = power_save;
        power_save_changed = true;
      }
      if (poll_thermal && thermal != state->last_thermal) {
        state->last_thermal = thermal;
        thermal_changed = true;
      }
    }

    if (battery_changed) {
      state->owner->EmitAsync<PowerBatteryChangedEvent>(battery.level, battery.state);
    }
    if (power_save_changed) {
      state->owner->EmitAsync<PowerSaveModeChangedEvent>(power_save);
    }
    if (thermal_changed) {
      state->owner->EmitAsync<PowerThermalStateChangedEvent>(thermal);
    }
  }

  static int OnTimerTick(int fd, int, void* data) {
    uint64_t expirations = 0;
    while (read(fd, &expirations, sizeof(expirations)) > 0) {
    }
    if (!data) {
      return 1;
    }
    auto state = *static_cast<std::shared_ptr<WatchState>*>(data);
    PollSnapshot(state);
    return 1;
  }

  PowerMonitor* owner_;
  std::mutex mutex_;
  bool listening_ = false;
  std::shared_ptr<WatchState> watch_state_;
  uint64_t lifecycle_token_ = 0;
  AThermalManagerOpaque* thermal_manager_ = nullptr;
  bool thermal_listener_registered_ = false;
};

PowerMonitor::PowerMonitor() : pimpl_(std::make_unique<Impl>(this)) {}

PowerMonitor::~PowerMonitor() {
  ShutdownEmitter();
}

bool PowerMonitor::IsSupported() {
  return android::IsInitialized();
}

int PowerMonitor::GetBatteryLevel() const {
  return ReadAndroidBattery().level;
}

BatteryState PowerMonitor::GetBatteryState() const {
  return ReadAndroidBattery().state;
}

bool PowerMonitor::IsPowerSaveMode() const {
  return ReadAndroidPowerSaveMode();
}

ThermalState PowerMonitor::GetThermalState() const {
  return ReadAndroidThermalState();
}

void PowerMonitor::StartEventListening() {
  pimpl_->Start();
}

void PowerMonitor::StopEventListening() {
  pimpl_->Stop();
}

}  // namespace nativeapi
