#include <napi/native_api.h>
#include <sensors/oh_sensor.h>
#include <sensors/oh_sensor_type.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../../application.h"
#include "../../foundation/log.h"
#include "../../sensor_manager.h"
#include "../../sensor_manager_helpers.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace nativeapi {
namespace {

constexpr int32_t kDefaultProximityScreenControlLockType = 2;

bool MapToOhosSensorType(SensorType type, Sensor_Type& out) {
  switch (type) {
    case SensorType::Accelerometer:
      out = SENSOR_TYPE_ACCELEROMETER;
      return true;
    case SensorType::UserAccelerometer:
      out = SENSOR_TYPE_LINEAR_ACCELERATION;
      return true;
    case SensorType::Gyroscope:
      out = SENSOR_TYPE_GYROSCOPE;
      return true;
    case SensorType::Magnetometer:
      out = SENSOR_TYPE_MAGNETIC_FIELD;
      return true;
    case SensorType::Proximity:
      out = SENSOR_TYPE_PROXIMITY;
      return true;
    case SensorType::AmbientLight:
      out = SENSOR_TYPE_AMBIENT_LIGHT;
      return true;
    case SensorType::Barometer:
      out = SENSOR_TYPE_BAROMETER;
      return true;
    case SensorType::StepCounter:
      out = SENSOR_TYPE_PEDOMETER;
      return true;
    case SensorType::Unknown:
    default:
      return false;
  }
}

SensorType MapFromOhosSensorType(Sensor_Type oh_type) {
  switch (oh_type) {
    case SENSOR_TYPE_ACCELEROMETER:
      return SensorType::Accelerometer;
    case SENSOR_TYPE_LINEAR_ACCELERATION:
      return SensorType::UserAccelerometer;
    case SENSOR_TYPE_GYROSCOPE:
      return SensorType::Gyroscope;
    case SENSOR_TYPE_MAGNETIC_FIELD:
      return SensorType::Magnetometer;
    case SENSOR_TYPE_PROXIMITY:
      return SensorType::Proximity;
    case SENSOR_TYPE_AMBIENT_LIGHT:
      return SensorType::AmbientLight;
    case SENSOR_TYPE_BAROMETER:
      return SensorType::Barometer;
    case SENSOR_TYPE_PEDOMETER:
      return SensorType::StepCounter;
    default:
      return SensorType::Unknown;
  }
}

bool ResolveProximityLockType(napi_env env, napi_value running_lock_mod, napi_value& out_val) {
  napi_value enum_obj = nullptr;
  if (ohos::js::Property(env, running_lock_mod, "RunningLockType", enum_obj) && enum_obj) {
    if (ohos::js::Property(env, enum_obj, "PROXIMITY_SCREEN_CONTROL", out_val) && out_val) {
      return true;
    }
  }
  out_val = ohos::js::Number(env, kDefaultProximityScreenControlLockType);
  return out_val != nullptr;
}

bool HoldRunningLockObject(napi_env env, napi_value lock_obj) {
  if (!env || !lock_obj) {
    return false;
  }
  napi_value timeout_arg = nullptr;
  if (napi_create_int32(env, -1, &timeout_arg) != napi_ok || !timeout_arg) {
    ohos::js::ClearException(env);
    return false;
  }
  napi_value ignored = nullptr;
  return ohos::js::Call(env, lock_obj, "hold", {timeout_arg}, ignored);
}

void UnholdRunningLockObject(napi_env env, napi_value lock_obj) {
  if (!env || !lock_obj) {
    return;
  }
  napi_value holding_val = nullptr;
  bool is_holding = true;
  if (ohos::js::Call(env, lock_obj, "isHolding", {}, holding_val) && holding_val) {
    if (napi_get_value_bool(env, holding_val, &is_holding) != napi_ok) {
      ohos::js::ClearException(env);
      is_holding = true;
    }
  }
  if (is_holding) {
    napi_value ignored = nullptr;
    (void)ohos::js::Call(env, lock_obj, "unhold", {}, ignored);
  }
}

}  // namespace

class SensorManager::Impl {
 public:
  struct Subscription {
    Sensor_SubscriptionId* id = nullptr;
    Sensor_SubscriptionAttribute* attr = nullptr;
    Sensor_Subscriber* subscriber = nullptr;
  };

  struct State {
    SensorManager* owner = nullptr;
    std::atomic<bool> alive{true};
    mutable std::mutex mutex;
    detail::SensorLifecycleController lifecycle;
    detail::SensorThrottleTable throttle;
    size_t lifecycle_listener_id = 0;

    mutable std::mutex hardware_mutex;
    bool availability_probed = false;
    std::unordered_set<int> available_ohos_types;
    std::unordered_map<int, Subscription> subscriptions;

    // Proximity RunningLock state guarded by prox_mutex.
    mutable std::mutex prox_mutex;
    bool proximity_screen_off_enabled = false;
    uint64_t prox_request_gen = 0;
    uint64_t lock_env_generation = 0;
    uint64_t env_cleanup_token = 0;
    napi_env lock_env = nullptr;
    napi_ref lock_ref = nullptr;
  };

  static std::mutex& CallbackStateMutex() {
    static std::mutex m;
    return m;
  }

  static std::weak_ptr<State>& ActiveCallbackState() {
    static std::weak_ptr<State> state;
    return state;
  }

  explicit Impl(SensorManager* owner) : state_(std::make_shared<State>()) {
    state_->owner = owner;
    {
      std::lock_guard<std::mutex> cb_lock(CallbackStateMutex());
      ActiveCallbackState() = state_;
    }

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
    SetProximityScreenOffEnabled(false);
    {
      std::lock_guard<std::mutex> cb_lock(CallbackStateMutex());
      ActiveCallbackState().reset();
    }
  }

  bool IsSensorAvailable(SensorType type) const {
    Sensor_Type oh_type{};
    if (!MapToOhosSensorType(type, oh_type)) {
      return false;
    }
    std::lock_guard<std::mutex> hw_lock(state_->hardware_mutex);
    if (!state_->availability_probed) {
      ProbeAvailableSensorsLocked(state_);
    }
    return state_->available_ohos_types.find(static_cast<int>(oh_type)) !=
           state_->available_ohos_types.end();
  }

  bool StartSensor(SensorType type, SensorSamplingRate rate) {
    if (!IsSensorAvailable(type)) {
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
    uint64_t request_gen = 0;
    {
      std::lock_guard<std::mutex> lock(state_->prox_mutex);
      if (is_enabled == state_->proximity_screen_off_enabled) {
        return true;
      }
      request_gen = ++state_->prox_request_gen;
      if (!is_enabled) {
        state_->proximity_screen_off_enabled = false;
      }
    }

    if (!is_enabled) {
      std::shared_ptr<State> state = state_;
      (void)ohos::WithEnvironment([state](napi_env env) { ReleaseRunningLockOnUi(env, state); });
      return true;
    }

    bool submitted = false;
    std::shared_ptr<State> state = state_;
    const bool ran = ohos::WithEnvironment([state, request_gen, &submitted](napi_env env) {
      const uint64_t current_gen = ohos::EnvironmentGeneration();
      {
        std::lock_guard<std::mutex> lock(state->prox_mutex);
        if (!state->alive.load(std::memory_order_acquire) ||
            state->prox_request_gen != request_gen) {
          return;
        }
        if (state->lock_ref && state->lock_env == env &&
            state->lock_env_generation == current_gen) {
          napi_value existing = nullptr;
          if (napi_get_reference_value(env, state->lock_ref, &existing) == napi_ok && existing &&
              HoldRunningLockObject(env, existing)) {
            state->proximity_screen_off_enabled = true;
            submitted = true;
            return;
          }
          ohos::js::ClearException(env);
        }
      }

      napi_value mod = nullptr;
      napi_value lock_type_val = nullptr;
      if (!ohos::js::Module(env, "@ohos.runningLock", mod) || !mod ||
          !ResolveProximityLockType(env, mod, lock_type_val)) {
        return;
      }

      napi_value supported_val = nullptr;
      if (ohos::js::Call(env, mod, "isSupported", {lock_type_val}, supported_val) &&
          supported_val) {
        bool supported = false;
        if (napi_get_value_bool(env, supported_val, &supported) == napi_ok && !supported) {
          return;
        }
        ohos::js::ClearException(env);
      }

      napi_value lock_name = ohos::js::CreateString(env, "nativeapi_prox");
      if (!lock_name) {
        return;
      }

      napi_value promise = nullptr;
      if (!ohos::js::Call(env, mod, "create", {lock_name, lock_type_val}, promise) || !promise) {
        return;
      }

      if (!ohos::js::IsPromise(env, promise)) {
        return;
      }

      {
        std::lock_guard<std::mutex> lock(state->prox_mutex);
        if (!state->alive.load(std::memory_order_acquire) ||
            state->prox_request_gen != request_gen) {
          return;
        }
        state->proximity_screen_off_enabled = true;
      }

      const bool attached = ohos::AttachPromiseCallbacks(
          env, promise,
          [state, request_gen](napi_env res_env, napi_value lock_obj) {
            if (!state->alive.load(std::memory_order_acquire) || !lock_obj) {
              return;
            }
            bool still_wanted = false;
            {
              std::lock_guard<std::mutex> lock(state->prox_mutex);
              still_wanted =
                  state->proximity_screen_off_enabled && state->prox_request_gen == request_gen;
            }
            if (!still_wanted) {
              return;
            }

            if (!HoldRunningLockObject(res_env, lock_obj)) {
              std::lock_guard<std::mutex> lock(state->prox_mutex);
              if (state->prox_request_gen == request_gen) {
                state->proximity_screen_off_enabled = false;
              }
              return;
            }

            const uint64_t env_gen = ohos::EnvironmentGeneration();
            napi_ref ref = nullptr;
            if (napi_create_reference(res_env, lock_obj, 1, &ref) != napi_ok || !ref) {
              ohos::js::ClearException(res_env);
              UnholdRunningLockObject(res_env, lock_obj);
              ohos::js::ClearException(res_env);
              std::lock_guard<std::mutex> lock(state->prox_mutex);
              if (state->prox_request_gen == request_gen) {
                state->proximity_screen_off_enabled = false;
              }
              return;
            }

            // Register environment cleanup strictly outside state->prox_mutex
            // to avoid ABBA lock-order inversion with the OHOS runtime registry.
            // During N-API env teardown no handle scope is open and JS must not
            // be invoked; only clear C++ state and delete the native napi_ref.
            std::weak_ptr<State> weak_state = state;
            const uint64_t new_cleanup_token =
                ohos::AddEnvironmentCleanup(env_gen, [weak_state, env_gen]() {
                  auto locked = weak_state.lock();
                  if (!locked) {
                    return;
                  }
                  napi_ref cleanup_ref = nullptr;
                  napi_env cleanup_env = nullptr;
                  {
                    std::lock_guard<std::mutex> prox_lock(locked->prox_mutex);
                    if (locked->lock_env_generation == env_gen) {
                      cleanup_ref = locked->lock_ref;
                      cleanup_env = locked->lock_env;
                      locked->lock_ref = nullptr;
                      locked->lock_env = nullptr;
                      locked->lock_env_generation = 0;
                      locked->env_cleanup_token = 0;
                      locked->proximity_screen_off_enabled = false;
                    }
                  }
                  if (cleanup_ref && cleanup_env) {
                    (void)napi_delete_reference(cleanup_env, cleanup_ref);
                  }
                });

            bool committed = false;
            uint64_t old_cleanup_token = 0;
            napi_ref old_ref = nullptr;
            napi_env old_env = nullptr;
            {
              std::lock_guard<std::mutex> lock(state->prox_mutex);
              if (state->alive.load(std::memory_order_acquire) &&
                  state->proximity_screen_off_enabled &&
                  state->prox_request_gen == request_gen) {
                old_cleanup_token = state->env_cleanup_token;
                old_ref = state->lock_ref;
                old_env = state->lock_env;
                state->lock_ref = ref;
                state->lock_env = res_env;
                state->lock_env_generation = env_gen;
                state->env_cleanup_token = new_cleanup_token;
                committed = true;
              }
            }

            if (!committed) {
              if (new_cleanup_token != 0) {
                ohos::RemoveEnvironmentCleanup(new_cleanup_token);
              }
              UnholdRunningLockObject(res_env, lock_obj);
              napi_delete_reference(res_env, ref);
              ohos::js::ClearException(res_env);
              return;
            }
            if (old_cleanup_token != 0) {
              ohos::RemoveEnvironmentCleanup(old_cleanup_token);
            }
            if (old_ref && old_env == res_env) {
              napi_delete_reference(res_env, old_ref);
              ohos::js::ClearException(res_env);
            }
          },
          [state, request_gen](napi_env err_env, napi_value err) {
            NATIVEAPI_LOG_WARN("SensorManager",
                               "OHOS runningLock.create failed: "
                                   << ohos::js::ErrorMessage(err_env, err));
            std::lock_guard<std::mutex> lock(state->prox_mutex);
            if (state->prox_request_gen == request_gen) {
              state->proximity_screen_off_enabled = false;
            }
          },
          [state, request_gen]() {
            std::lock_guard<std::mutex> lock(state->prox_mutex);
            if (state->prox_request_gen == request_gen) {
              state->proximity_screen_off_enabled = false;
            }
          });

      if (!attached) {
        std::lock_guard<std::mutex> lock(state->prox_mutex);
        if (state->prox_request_gen == request_gen) {
          state->proximity_screen_off_enabled = false;
        }
        return;
      }
      submitted = true;
    });

    return ran && submitted;
  }

  bool IsProximityScreenOffEnabled() const {
    std::lock_guard<std::mutex> lock(state_->prox_mutex);
    return state_->proximity_screen_off_enabled;
  }

 private:
  static void ReleaseRunningLockOnUi(napi_env env, const std::shared_ptr<State>& state) {
    napi_ref ref = nullptr;
    uint64_t cleanup_token = 0;
    {
      std::lock_guard<std::mutex> lock(state->prox_mutex);
      const uint64_t current_gen = ohos::EnvironmentGeneration();
      if (state->lock_ref && state->lock_env == env && state->lock_env_generation == current_gen) {
        ref = state->lock_ref;
      }
      cleanup_token = state->env_cleanup_token;
      state->lock_ref = nullptr;
      state->lock_env = nullptr;
      state->lock_env_generation = 0;
      state->env_cleanup_token = 0;
    }
    if (cleanup_token != 0) {
      ohos::RemoveEnvironmentCleanup(cleanup_token);
    }
    if (ref && env) {
      napi_value obj = nullptr;
      if (napi_get_reference_value(env, ref, &obj) == napi_ok && obj) {
        UnholdRunningLockObject(env, obj);
      }
      napi_delete_reference(env, ref);
      ohos::js::ClearException(env);
    }
  }

  static void ProbeAvailableSensorsLocked(const std::shared_ptr<State>& state) {
    state->availability_probed = true;
    state->available_ohos_types.clear();

    uint32_t count = 0;
    if (OH_Sensor_GetInfos(nullptr, &count) != SENSOR_SUCCESS || count == 0) {
      return;
    }
    Sensor_Info** infos = OH_Sensor_CreateInfos(count);
    if (!infos) {
      return;
    }
    if (OH_Sensor_GetInfos(infos, &count) == SENSOR_SUCCESS) {
      for (uint32_t i = 0; i < count; ++i) {
        Sensor_Type oh_type{};
        if (infos[i] && OH_SensorInfo_GetType(infos[i], &oh_type) == SENSOR_SUCCESS) {
          state->available_ohos_types.insert(static_cast<int>(oh_type));
        }
      }
    }
    (void)OH_Sensor_DestroyInfos(infos, count);
  }

  static void OnOhosSensorEvent(Sensor_Event* event) {
    if (!event) {
      return;
    }

    std::shared_ptr<State> state;
    {
      std::lock_guard<std::mutex> cb_lock(CallbackStateMutex());
      state = ActiveCallbackState().lock();
    }
    if (!state || !state->alive.load(std::memory_order_acquire)) {
      return;
    }

    Sensor_Type oh_type{};
    if (OH_SensorEvent_GetType(event, &oh_type) != SENSOR_SUCCESS) {
      return;
    }
    const SensorType type = MapFromOhosSensorType(oh_type);
    if (type == SensorType::Unknown) {
      return;
    }

    int64_t ts_ns = 0;
    if (OH_SensorEvent_GetTimestamp(event, &ts_ns) != SENSOR_SUCCESS || ts_ns <= 0) {
      ts_ns = detail::SteadyClockNowNs();
    }

    float* data = nullptr;
    uint32_t length = 0;
    if (OH_SensorEvent_GetData(event, &data, &length) != SENSOR_SUCCESS || !data || length == 0) {
      return;
    }

    SensorManager* owner = nullptr;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      SensorSamplingRate rate = SensorSamplingRate::Ui;
      if (!state->lifecycle.IsHardwareActive(type) || !state->lifecycle.TryGetRate(type, rate)) {
        return;
      }
      if (!state->throttle.ShouldEmit(type, rate, ts_ns)) {
        return;
      }
      owner = state->owner;
    }
    if (!owner) {
      return;
    }

    switch (type) {
      case SensorType::Accelerometer:
      case SensorType::UserAccelerometer:
      case SensorType::Gyroscope:
      case SensorType::Magnetometer:
        if (length >= 3) {
          owner->EmitAsync<SensorVectorEvent>(type, static_cast<double>(data[0]),
                                              static_cast<double>(data[1]),
                                              static_cast<double>(data[2]), ts_ns);
        }
        break;
      case SensorType::Proximity: {
        bool is_near = false;
        if (detail::TryNormalizeOhosProximityNear(static_cast<double>(data[0]), is_near)) {
          owner->EmitAsync<SensorProximityEvent>(is_near, -1.0, ts_ns);
        }
        break;
      }
      case SensorType::AmbientLight:
      case SensorType::Barometer:
      case SensorType::StepCounter:
        owner->EmitAsync<SensorScalarEvent>(type, static_cast<double>(data[0]), ts_ns);
        break;
      case SensorType::Unknown:
      default:
        break;
    }
  }

  static void DestroySubscription(Subscription& sub) {
    if (sub.id && sub.subscriber) {
      (void)OH_Sensor_Unsubscribe(sub.id, sub.subscriber);
    }
    if (sub.subscriber) {
      (void)OH_Sensor_DestroySubscriber(sub.subscriber);
      sub.subscriber = nullptr;
    }
    if (sub.attr) {
      (void)OH_Sensor_DestroySubscriptionAttribute(sub.attr);
      sub.attr = nullptr;
    }
    if (sub.id) {
      (void)OH_Sensor_DestroySubscriptionId(sub.id);
      sub.id = nullptr;
    }
  }

  static bool StartHardwareSensor(const std::shared_ptr<State>& state,
                                  SensorType type,
                                  SensorSamplingRate rate) {
    Sensor_Type oh_type{};
    if (!MapToOhosSensorType(type, oh_type)) {
      return false;
    }

    std::lock_guard<std::mutex> hw_lock(state->hardware_mutex);
    const int key = static_cast<int>(type);
    auto existing = state->subscriptions.find(key);
    if (existing != state->subscriptions.end()) {
      DestroySubscription(existing->second);
      state->subscriptions.erase(existing);
    }

    Subscription sub;
    sub.id = OH_Sensor_CreateSubscriptionId();
    sub.attr = OH_Sensor_CreateSubscriptionAttribute();
    sub.subscriber = OH_Sensor_CreateSubscriber();
    if (!sub.id || !sub.attr || !sub.subscriber) {
      DestroySubscription(sub);
      return false;
    }

    const int64_t interval_ns = detail::SamplingRateToIntervalNs(rate);
    if (OH_SensorSubscriptionId_SetType(sub.id, oh_type) != SENSOR_SUCCESS ||
        OH_SensorSubscriptionAttribute_SetSamplingInterval(sub.attr, interval_ns) !=
            SENSOR_SUCCESS ||
        OH_SensorSubscriber_SetCallback(sub.subscriber, &Impl::OnOhosSensorEvent) !=
            SENSOR_SUCCESS) {
      DestroySubscription(sub);
      return false;
    }

    const Sensor_Result ret = OH_Sensor_Subscribe(sub.id, sub.attr, sub.subscriber);
    if (ret != SENSOR_SUCCESS) {
      NATIVEAPI_LOG_WARN("SensorManager", "OH_Sensor_Subscribe failed with code " << ret);
      DestroySubscription(sub);
      return false;
    }

    state->subscriptions.emplace(key, sub);
    return true;
  }

  static void StopHardwareSensor(const std::shared_ptr<State>& state, SensorType type) {
    std::lock_guard<std::mutex> hw_lock(state->hardware_mutex);
    const int key = static_cast<int>(type);
    auto it = state->subscriptions.find(key);
    if (it != state->subscriptions.end()) {
      DestroySubscription(it->second);
      state->subscriptions.erase(it);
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
