#include <android/looper.h>
#include <android/sensor.h>
#include <dlfcn.h>
#include <jni.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../application.h"
#include "../../foundation/log.h"
#include "../../sensor_manager.h"
#include "../../sensor_manager_helpers.h"
#include "android_runtime.h"

namespace nativeapi {
namespace {

constexpr jint kProximityScreenOffWakeLock = 32;  // PowerManager.PROXIMITY_SCREEN_OFF_WAKE_LOCK
constexpr jint kReleaseFlagWaitForNoProximity = 1;
constexpr jint kPermissionGranted = 0;

int MapToAndroidSensorType(SensorType type) {
  switch (type) {
    case SensorType::Accelerometer:
      return ASENSOR_TYPE_ACCELEROMETER;
    case SensorType::UserAccelerometer:
      return ASENSOR_TYPE_LINEAR_ACCELERATION;
    case SensorType::Gyroscope:
      return ASENSOR_TYPE_GYROSCOPE;
    case SensorType::Magnetometer:
      return ASENSOR_TYPE_MAGNETIC_FIELD;
    case SensorType::Proximity:
      return ASENSOR_TYPE_PROXIMITY;
    case SensorType::AmbientLight:
      return ASENSOR_TYPE_LIGHT;
    case SensorType::Barometer:
      return ASENSOR_TYPE_PRESSURE;
    case SensorType::StepCounter:
      return ASENSOR_TYPE_STEP_COUNTER;
    case SensorType::Unknown:
    default:
      return ASENSOR_TYPE_INVALID;
  }
}

SensorType MapFromAndroidSensorType(int android_type) {
  switch (android_type) {
    case ASENSOR_TYPE_ACCELEROMETER:
      return SensorType::Accelerometer;
    case ASENSOR_TYPE_LINEAR_ACCELERATION:
      return SensorType::UserAccelerometer;
    case ASENSOR_TYPE_GYROSCOPE:
      return SensorType::Gyroscope;
    case ASENSOR_TYPE_MAGNETIC_FIELD:
      return SensorType::Magnetometer;
    case ASENSOR_TYPE_PROXIMITY:
      return SensorType::Proximity;
    case ASENSOR_TYPE_LIGHT:
      return SensorType::AmbientLight;
    case ASENSOR_TYPE_PRESSURE:
      return SensorType::Barometer;
    case ASENSOR_TYPE_STEP_COUNTER:
      return SensorType::StepCounter;
    default:
      return SensorType::Unknown;
  }
}

int GetAndroidSdkInt(JNIEnv* env) {
  static std::atomic<int> cached_sdk{0};
  int sdk = cached_sdk.load(std::memory_order_relaxed);
  if (sdk > 0 || !env) {
    return sdk;
  }
  jclass version_cls = env->FindClass("android/os/Build$VERSION");
  if (!android::ClearException(env) && version_cls) {
    jfieldID fid = env->GetStaticFieldID(version_cls, "SDK_INT", "I");
    if (!android::ClearException(env) && fid) {
      sdk = static_cast<int>(env->GetStaticIntField(version_cls, fid));
      if (!android::ClearException(env) && sdk > 0) {
        cached_sdk.store(sdk, std::memory_order_relaxed);
      }
    }
    env->DeleteLocalRef(version_cls);
  }
  return sdk;
}

std::string QueryPackageName() {
  android::Environment env;
  if (!env) {
    return {};
  }
  jobject context = android::ApplicationContext();
  if (!context) {
    return {};
  }
  jclass ctx_cls = env.get()->GetObjectClass(context);
  if (android::ClearException(env.get()) || !ctx_cls) {
    return {};
  }
  jmethodID get_pkg = env.get()->GetMethodID(ctx_cls, "getPackageName", "()Ljava/lang/String;");
  env.get()->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env.get()) || !get_pkg) {
    return {};
  }
  auto pkg = static_cast<jstring>(env.get()->CallObjectMethod(context, get_pkg));
  if (android::ClearException(env.get()) || !pkg) {
    return {};
  }
  std::string result = android::FromJavaString(env.get(), pkg);
  env.get()->DeleteLocalRef(pkg);
  return result;
}

bool HasActivityRecognitionPermission() {
  android::Environment env;
  if (!env) {
    // No Java runtime initialized (e.g., pure native process); let NDK decide.
    return true;
  }
  const int sdk = GetAndroidSdkInt(env.get());
  if (sdk > 0 && sdk < 29) {
    // ACTIVITY_RECOGNITION runtime permission was introduced in Android 10 (API 29).
    return true;
  }
  jobject context = android::ApplicationContext();
  if (!context) {
    return true;
  }
  jclass ctx_cls = env.get()->GetObjectClass(context);
  if (android::ClearException(env.get()) || !ctx_cls) {
    return false;
  }
  jmethodID check_self =
      env.get()->GetMethodID(ctx_cls, "checkSelfPermission", "(Ljava/lang/String;)I");
  env.get()->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env.get()) || !check_self) {
    return false;
  }
  jstring perm = android::ToJavaString(env.get(), "android.permission.ACTIVITY_RECOGNITION");
  if (!perm) {
    return false;
  }
  jint result = env.get()->CallIntMethod(context, check_self, perm);
  env.get()->DeleteLocalRef(perm);
  if (android::ClearException(env.get())) {
    return false;
  }
  return result == kPermissionGranted;
}

double QueryProximityMaxRangeCm() {
  static std::atomic<int> cached_tenths{-1};
  int tenths = cached_tenths.load(std::memory_order_acquire);
  if (tenths >= 0) {
    return tenths > 0 ? static_cast<double>(tenths) / 10.0 : -1.0;
  }

  double max_range = -1.0;
  android::Environment env;
  if (env) {
    jobject context = android::ApplicationContext();
    if (context) {
      jclass ctx_cls = env.get()->GetObjectClass(context);
      jmethodID get_service =
          (!android::ClearException(env.get()) && ctx_cls)
              ? env.get()->GetMethodID(ctx_cls, "getSystemService",
                                       "(Ljava/lang/String;)Ljava/lang/Object;")
              : nullptr;
      if (ctx_cls) {
        env.get()->DeleteLocalRef(ctx_cls);
      }
      if (!android::ClearException(env.get()) && get_service) {
        jstring svc_name = android::ToJavaString(env.get(), "sensor");
        jobject sensor_mgr =
            svc_name ? env.get()->CallObjectMethod(context, get_service, svc_name) : nullptr;
        if (svc_name) {
          env.get()->DeleteLocalRef(svc_name);
        }
        if (!android::ClearException(env.get()) && sensor_mgr) {
          jclass mgr_cls = env.get()->GetObjectClass(sensor_mgr);
          jmethodID get_default =
              (!android::ClearException(env.get()) && mgr_cls)
                  ? env.get()->GetMethodID(mgr_cls, "getDefaultSensor",
                                           "(I)Landroid/hardware/Sensor;")
                  : nullptr;
          if (mgr_cls) {
            env.get()->DeleteLocalRef(mgr_cls);
          }
          if (!android::ClearException(env.get()) && get_default) {
            jobject sensor = env.get()->CallObjectMethod(sensor_mgr, get_default,
                                                         static_cast<jint>(ASENSOR_TYPE_PROXIMITY));
            if (!android::ClearException(env.get()) && sensor) {
              jclass sensor_cls = env.get()->GetObjectClass(sensor);
              jmethodID get_max = (!android::ClearException(env.get()) && sensor_cls)
                                      ? env.get()->GetMethodID(sensor_cls, "getMaximumRange", "()F")
                                      : nullptr;
              if (sensor_cls) {
                env.get()->DeleteLocalRef(sensor_cls);
              }
              if (!android::ClearException(env.get()) && get_max) {
                jfloat range = env.get()->CallFloatMethod(sensor, get_max);
                if (!android::ClearException(env.get()) && range > 0.0f) {
                  max_range = static_cast<double>(range);
                }
              }
              env.get()->DeleteLocalRef(sensor);
            }
          }
          env.get()->DeleteLocalRef(sensor_mgr);
        }
      }
    }
  }

  cached_tenths.store(max_range > 0.0 ? static_cast<int>(max_range * 10.0) : 0,
                      std::memory_order_release);
  return max_range;
}

ASensorManager* AcquireNativeSensorManager() {
  using GetInstanceForPackageFn = ASensorManager* (*)(const char*);
  auto* get_for_pkg = reinterpret_cast<GetInstanceForPackageFn>(
      dlsym(RTLD_DEFAULT, "ASensorManager_getInstanceForPackage"));
  if (get_for_pkg) {
    const std::string pkg = QueryPackageName();
    if (!pkg.empty()) {
      if (ASensorManager* mgr = get_for_pkg(pkg.c_str())) {
        return mgr;
      }
    }
  }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  return ASensorManager_getInstance();
#pragma clang diagnostic pop
}

jobject AcquirePowerManager(JNIEnv* env) {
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
  jstring name = android::ToJavaString(env, "power");
  if (!name) {
    return nullptr;
  }
  jobject power_mgr = env->CallObjectMethod(context, get_service, name);
  env->DeleteLocalRef(name);
  if (android::ClearException(env)) {
    return nullptr;
  }
  return power_mgr;
}

}  // namespace

class SensorManager::Impl {
 public:
  struct State {
    SensorManager* owner = nullptr;
    std::atomic<bool> alive{true};
    mutable std::mutex mutex;
    detail::SensorLifecycleController lifecycle;
    detail::SensorThrottleTable throttle;
    size_t lifecycle_listener_id = 0;

    // Hardware & sensor looper state guarded by hardware_mutex.
    std::mutex hardware_mutex;
    ASensorManager* sensor_manager = nullptr;
    ALooper* looper = nullptr;
    ASensorEventQueue* queue = nullptr;
    std::atomic<bool> stop_looper{false};
    std::thread looper_thread;
    std::mutex looper_ready_mutex;
    std::condition_variable looper_ready_cv;
    bool looper_ready = false;
    bool looper_failed = false;

    // Proximity screen-off WakeLock guarded by wakelock_mutex.
    mutable std::mutex wakelock_mutex;
    jobject wake_lock_ref = nullptr;
    bool proximity_screen_off_enabled = false;
  };

  explicit Impl(SensorManager* owner) : state_(std::make_shared<State>()) {
    state_->owner = owner;
    auto& app = Application::GetInstance();
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      state_->lifecycle.SetInitialBackgrounded(
          app.GetLifecyclePhase() == ApplicationLifecyclePhase::Background);
    }

    std::weak_ptr<State> weak_state = state_;
    state_->lifecycle_listener_id = app.AddListener<ApplicationLifecyclePhaseChangedEvent>(
        [weak_state](const ApplicationLifecyclePhaseChangedEvent& event) {
          auto state = weak_state.lock();
          if (!state || !state->alive.load(std::memory_order_acquire)) {
            return;
          }
          HandleLifecyclePhaseChanged(state, event.GetPhase());
        });
  }

  ~Impl() {
    state_->alive.store(false, std::memory_order_release);
    if (state_->lifecycle_listener_id != 0) {
      Application::GetInstance().RemoveListener(state_->lifecycle_listener_id);
      state_->lifecycle_listener_id = 0;
    }
    StopAllSensors();
    StopLooperThread(state_);
    SetProximityScreenOffEnabled(false);
  }

  bool IsSensorAvailable(SensorType type) const {
    const int android_type = MapToAndroidSensorType(type);
    if (android_type == ASENSOR_TYPE_INVALID) {
      return false;
    }
    std::lock_guard<std::mutex> hw_lock(state_->hardware_mutex);
    ASensorManager* mgr = EnsureSensorManagerLocked(state_);
    if (!mgr) {
      return false;
    }
    return ASensorManager_getDefaultSensor(mgr, android_type) != nullptr;
  }

  bool StartSensor(SensorType type, SensorSamplingRate rate) {
    if (!IsSensorAvailable(type)) {
      return false;
    }
    if (type == SensorType::StepCounter && !HasActivityRecognitionPermission()) {
      NATIVEAPI_LOG_WARN(
          "SensorManager",
          "Android StepCounter requires android.permission.ACTIVITY_RECOGNITION on API 29+");
      return false;
    }

    detail::SensorLifecycleController::StartDecision decision;
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      decision = state_->lifecycle.BeginStart(type, rate);
      state_->throttle.Reset(type);
    }

    if (!decision.should_start_hardware) {
      return true;
    }

    if (!StartHardwareSensor(state_, type, rate)) {
      std::lock_guard<std::mutex> lock(state_->mutex);
      state_->lifecycle.RollbackStart(type, decision);
      return false;
    }
    return true;
  }

  bool StopSensor(SensorType type) {
    detail::SensorLifecycleController::StopDecision decision;
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      decision = state_->lifecycle.BeginStop(type);
      state_->throttle.Reset(type);
    }
    if (!decision.was_requested) {
      return false;
    }
    if (decision.should_stop_hardware) {
      StopHardwareSensor(state_, type);
    }
    return true;
  }

  void StopAllSensors() {
    std::vector<SensorType> to_stop;
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      to_stop = state_->lifecycle.BeginStopAll();
      state_->throttle.ResetAll();
    }
    for (SensorType type : to_stop) {
      StopHardwareSensor(state_, type);
    }
  }

  bool IsSensorActive(SensorType type) const {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->lifecycle.IsRequested(type);
  }

  bool SetProximityScreenOffEnabled(bool is_enabled) {
    std::lock_guard<std::mutex> lock(state_->wakelock_mutex);
    if (is_enabled == state_->proximity_screen_off_enabled) {
      return true;
    }

    android::Environment env;
    if (!env) {
      return !is_enabled;
    }

    if (!is_enabled) {
      ReleaseWakeLockLocked(env.get(), state_);
      state_->proximity_screen_off_enabled = false;
      return true;
    }

    jobject power_mgr = AcquirePowerManager(env.get());
    if (!power_mgr) {
      return false;
    }

    bool ok = false;
    jclass pm_cls = env.get()->GetObjectClass(power_mgr);
    if (!android::ClearException(env.get()) && pm_cls) {
      jmethodID is_supported = env.get()->GetMethodID(pm_cls, "isWakeLockLevelSupported", "(I)Z");
      if (android::ClearException(env.get())) {
        is_supported = nullptr;
      }
      bool level_supported = true;
      if (is_supported) {
        jboolean res =
            env.get()->CallBooleanMethod(power_mgr, is_supported, kProximityScreenOffWakeLock);
        if (android::ClearException(env.get())) {
          level_supported = false;
        } else {
          level_supported = (res == JNI_TRUE);
        }
      }

      if (level_supported) {
        jmethodID new_wake_lock = env.get()->GetMethodID(
            pm_cls, "newWakeLock", "(ILjava/lang/String;)Landroid/os/PowerManager$WakeLock;");
        if (!android::ClearException(env.get()) && new_wake_lock) {
          jstring tag = android::ToJavaString(env.get(), "nativeapi:proximity_screen_off");
          jobject wake_lock =
              tag ? env.get()->CallObjectMethod(power_mgr, new_wake_lock,
                                                kProximityScreenOffWakeLock, tag)
                  : nullptr;
          if (tag) {
            env.get()->DeleteLocalRef(tag);
          }
          if (!android::ClearException(env.get()) && wake_lock) {
            jclass wl_cls = env.get()->GetObjectClass(wake_lock);
            jmethodID set_ref_counted = nullptr;
            jmethodID acquire = nullptr;
            if (!android::ClearException(env.get()) && wl_cls) {
              set_ref_counted =
                  env.get()->GetMethodID(wl_cls, "setReferenceCounted", "(Z)V");
              if (android::ClearException(env.get())) {
                set_ref_counted = nullptr;
              }
              acquire = env.get()->GetMethodID(wl_cls, "acquire", "()V");
              if (android::ClearException(env.get())) {
                acquire = nullptr;
              }
              env.get()->DeleteLocalRef(wl_cls);
            }
            if (set_ref_counted) {
              env.get()->CallVoidMethod(wake_lock, set_ref_counted, JNI_FALSE);
              android::ClearException(env.get());
            }
            if (acquire) {
              env.get()->CallVoidMethod(wake_lock, acquire);
              if (!android::ClearException(env.get())) {
                state_->wake_lock_ref = env.get()->NewGlobalRef(wake_lock);
                if (!android::ClearException(env.get()) && state_->wake_lock_ref) {
                  state_->proximity_screen_off_enabled = true;
                  ok = true;
                }
              } else {
                NATIVEAPI_LOG_WARN(
                    "SensorManager",
                    "PowerManager.WakeLock.acquire failed (missing android.permission.WAKE_LOCK?)");
              }
            }
            env.get()->DeleteLocalRef(wake_lock);
          }
        }
      }
      env.get()->DeleteLocalRef(pm_cls);
    }
    env.get()->DeleteLocalRef(power_mgr);
    return ok;
  }

  bool IsProximityScreenOffEnabled() const {
    std::lock_guard<std::mutex> lock(state_->wakelock_mutex);
    return state_->proximity_screen_off_enabled;
  }

 private:
  static void ReleaseWakeLockLocked(JNIEnv* env, const std::shared_ptr<State>& state) {
    if (!state->wake_lock_ref) {
      return;
    }
    if (env) {
      jclass wl_cls = env->GetObjectClass(state->wake_lock_ref);
      if (!android::ClearException(env) && wl_cls) {
        jmethodID is_held = env->GetMethodID(wl_cls, "isHeld", "()Z");
        jboolean held = JNI_FALSE;
        if (!android::ClearException(env) && is_held) {
          held = env->CallBooleanMethod(state->wake_lock_ref, is_held);
          if (android::ClearException(env)) {
            held = JNI_FALSE;
          }
        }
        if (held == JNI_TRUE) {
          jmethodID release_flags = env->GetMethodID(wl_cls, "release", "(I)V");
          if (!android::ClearException(env) && release_flags) {
            env->CallVoidMethod(state->wake_lock_ref, release_flags,
                                kReleaseFlagWaitForNoProximity);
            android::ClearException(env);
          } else {
            jmethodID release_noarg = env->GetMethodID(wl_cls, "release", "()V");
            if (!android::ClearException(env) && release_noarg) {
              env->CallVoidMethod(state->wake_lock_ref, release_noarg);
              android::ClearException(env);
            }
          }
        }
        env->DeleteLocalRef(wl_cls);
      }
      env->DeleteGlobalRef(state->wake_lock_ref);
    }
    state->wake_lock_ref = nullptr;
  }

  static ASensorManager* EnsureSensorManagerLocked(const std::shared_ptr<State>& state) {
    if (!state->sensor_manager) {
      state->sensor_manager = AcquireNativeSensorManager();
    }
    return state->sensor_manager;
  }

  static int OnSensorLooperEvent(int /*fd*/, int /*events*/, void* data) {
    auto* state = static_cast<State*>(data);
    if (!state || !state->alive.load(std::memory_order_acquire) || !state->queue) {
      return 0;
    }

    ASensorEvent buffer[32];
    ssize_t count = 0;
    while ((count = ASensorEventQueue_getEvents(state->queue, buffer, 32)) > 0) {
      for (ssize_t i = 0; i < count; ++i) {
        const ASensorEvent& ev = buffer[i];
        const SensorType type = MapFromAndroidSensorType(ev.type);
        if (type == SensorType::Unknown) {
          continue;
        }
        const int64_t ts_ns = ev.timestamp > 0 ? ev.timestamp : detail::SteadyClockNowNs();

        SensorManager* owner = nullptr;
        {
          std::lock_guard<std::mutex> lock(state->mutex);
          SensorSamplingRate rate = SensorSamplingRate::Ui;
          if (!state->lifecycle.IsHardwareActive(type) ||
              !state->lifecycle.TryGetRate(type, rate)) {
            continue;
          }
          if (!state->throttle.ShouldEmit(type, rate, ts_ns)) {
            continue;
          }
          owner = state->owner;
        }
        if (!owner) {
          continue;
        }

        switch (type) {
          case SensorType::Accelerometer:
          case SensorType::UserAccelerometer:
            owner->EmitAsync<SensorVectorEvent>(
                type, static_cast<double>(ev.acceleration.x),
                static_cast<double>(ev.acceleration.y), static_cast<double>(ev.acceleration.z),
                ts_ns);
            break;
          case SensorType::Gyroscope:
            owner->EmitAsync<SensorVectorEvent>(
                type, static_cast<double>(ev.vector.x), static_cast<double>(ev.vector.y),
                static_cast<double>(ev.vector.z), ts_ns);
            break;
          case SensorType::Magnetometer:
            owner->EmitAsync<SensorVectorEvent>(
                type, static_cast<double>(ev.magnetic.x), static_cast<double>(ev.magnetic.y),
                static_cast<double>(ev.magnetic.z), ts_ns);
            break;
          case SensorType::Proximity: {
            const double dist_cm = static_cast<double>(ev.distance);
            const bool is_near =
                detail::NormalizeProximityNear(dist_cm, QueryProximityMaxRangeCm());
            owner->EmitAsync<SensorProximityEvent>(is_near, dist_cm, ts_ns);
            break;
          }
          case SensorType::AmbientLight:
            owner->EmitAsync<SensorScalarEvent>(type, static_cast<double>(ev.light), ts_ns);
            break;
          case SensorType::Barometer:
            owner->EmitAsync<SensorScalarEvent>(type, static_cast<double>(ev.pressure), ts_ns);
            break;
          case SensorType::StepCounter:
            owner->EmitAsync<SensorScalarEvent>(
                type, static_cast<double>(ev.u64.step_counter), ts_ns);
            break;
          case SensorType::Unknown:
          default:
            break;
        }
      }
    }
    return 1;  // Keep receiving callbacks on this looper.
  }

  static bool EnsureLooperLocked(const std::shared_ptr<State>& state) {
    if (state->queue && state->looper) {
      return true;
    }
    ASensorManager* mgr = EnsureSensorManagerLocked(state);
    if (!mgr) {
      return false;
    }
    if (state->looper_thread.joinable()) {
      return false;
    }

    state->stop_looper.store(false, std::memory_order_release);
    {
      std::lock_guard<std::mutex> ready_lock(state->looper_ready_mutex);
      state->looper_ready = false;
      state->looper_failed = false;
    }

    state->looper_thread = std::thread([state, mgr]() {
      ALooper* looper = ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
      ASensorEventQueue* queue =
          looper ? ASensorManager_createEventQueue(mgr, looper, ALOOPER_POLL_CALLBACK,
                                                   &Impl::OnSensorLooperEvent, state.get())
                 : nullptr;

      {
        std::lock_guard<std::mutex> ready_lock(state->looper_ready_mutex);
        state->looper = looper;
        state->queue = queue;
        state->looper_failed = (looper == nullptr || queue == nullptr);
        state->looper_ready = true;
      }
      state->looper_ready_cv.notify_all();

      if (!looper || !queue) {
        return;
      }

      while (!state->stop_looper.load(std::memory_order_acquire)) {
        ALooper_pollOnce(-1, nullptr, nullptr, nullptr);
      }

      ASensorManager_destroyEventQueue(mgr, queue);
      {
        std::lock_guard<std::mutex> ready_lock(state->looper_ready_mutex);
        state->queue = nullptr;
        state->looper = nullptr;
      }
    });

    std::unique_lock<std::mutex> ready_lock(state->looper_ready_mutex);
    state->looper_ready_cv.wait(ready_lock, [&]() { return state->looper_ready; });
    if (state->looper_failed) {
      ready_lock.unlock();
      if (state->looper_thread.joinable()) {
        state->looper_thread.join();
      }
      return false;
    }
    return true;
  }

  static void StopLooperThread(const std::shared_ptr<State>& state) {
    std::lock_guard<std::mutex> hw_lock(state->hardware_mutex);
    if (!state->looper_thread.joinable()) {
      return;
    }
    state->stop_looper.store(true, std::memory_order_release);
    ALooper* looper = nullptr;
    {
      std::lock_guard<std::mutex> ready_lock(state->looper_ready_mutex);
      looper = state->looper;
    }
    if (looper) {
      ALooper_wake(looper);
    }
    state->looper_thread.join();
  }

  static bool StartHardwareSensor(const std::shared_ptr<State>& state,
                                  SensorType type,
                                  SensorSamplingRate rate) {
    const int android_type = MapToAndroidSensorType(type);
    if (android_type == ASENSOR_TYPE_INVALID) {
      return false;
    }
    std::lock_guard<std::mutex> hw_lock(state->hardware_mutex);
    if (!EnsureLooperLocked(state)) {
      return false;
    }
    const ASensor* sensor = ASensorManager_getDefaultSensor(state->sensor_manager, android_type);
    if (!sensor || !state->queue) {
      return false;
    }
    if (ASensorEventQueue_enableSensor(state->queue, sensor) < 0) {
      return false;
    }
    const int min_delay_us = ASensor_getMinDelay(sensor);
    if (min_delay_us > 0) {
      // Never request faster than 100 Hz (10,000 us) to avoid Android 12+
      // HIGH_SAMPLING_RATE_SENSORS SecurityException (>200 Hz) and FFI flooding.
      const int32_t period_us =
          std::max(detail::SamplingRateToIntervalUs(rate), static_cast<int32_t>(min_delay_us));
      (void)ASensorEventQueue_setEventRate(state->queue, sensor, period_us);
    }
    return true;
  }

  static void StopHardwareSensor(const std::shared_ptr<State>& state, SensorType type) {
    const int android_type = MapToAndroidSensorType(type);
    if (android_type == ASENSOR_TYPE_INVALID) {
      return;
    }
    std::lock_guard<std::mutex> hw_lock(state->hardware_mutex);
    if (!state->sensor_manager || !state->queue) {
      return;
    }
    const ASensor* sensor = ASensorManager_getDefaultSensor(state->sensor_manager, android_type);
    if (sensor) {
      (void)ASensorEventQueue_disableSensor(state->queue, sensor);
    }
  }

  static void HandleLifecyclePhaseChanged(const std::shared_ptr<State>& state,
                                          ApplicationLifecyclePhase phase) {
    detail::SensorLifecycleController::LifecycleTransition transition;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      transition = state->lifecycle.OnLifecyclePhaseChanged(phase);
      if (phase == ApplicationLifecyclePhase::Active) {
        state->throttle.ResetAll();
      }
    }

    for (SensorType type : transition.to_pause) {
      StopHardwareSensor(state, type);
    }
    for (const auto& entry : transition.to_resume) {
      if (!StartHardwareSensor(state, entry.first, entry.second)) {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->lifecycle.MarkResumeFailed(entry.first);
      }
    }
  }

  std::shared_ptr<State> state_;
};

SensorManager::SensorManager() : pimpl_(std::make_unique<Impl>(this)) {}

SensorManager::~SensorManager() {
  ShutdownEmitter();
  pimpl_.reset();
}

SensorManager& SensorManager::GetInstance() {
  static SensorManager instance;
  return instance;
}

bool SensorManager::IsSupported() {
  return true;
}

bool SensorManager::IsSensorAvailable(SensorType type) const {
  return pimpl_->IsSensorAvailable(type);
}

bool SensorManager::StartSensor(SensorType type, SensorSamplingRate rate) {
  return pimpl_->StartSensor(type, rate);
}

bool SensorManager::StopSensor(SensorType type) {
  return pimpl_->StopSensor(type);
}

void SensorManager::StopAllSensors() {
  pimpl_->StopAllSensors();
}

bool SensorManager::IsSensorActive(SensorType type) const {
  return pimpl_->IsSensorActive(type);
}

bool SensorManager::SetProximityScreenOffEnabled(bool is_enabled) {
  return pimpl_->SetProximityScreenOffEnabled(is_enabled);
}

bool SensorManager::IsProximityScreenOffEnabled() const {
  return pimpl_->IsProximityScreenOffEnabled();
}

void SensorManager::StartEventListening() {}

void SensorManager::StopEventListening() {}

}  // namespace nativeapi
