#include "../../power_monitor.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

#include "../../foundation/log.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace nativeapi {
namespace {

constexpr int32_t kOhosChargeNone = 0;
constexpr int32_t kOhosChargeEnable = 1;
constexpr int32_t kOhosChargeDisable = 2;
constexpr int32_t kOhosChargeFull = 3;

constexpr int32_t kOhosModePowerSave = 601;
constexpr int32_t kOhosModeExtremePowerSave = 603;

constexpr const char* kCommonEventBatteryChanged = "usual.event.BATTERY_CHANGED";
constexpr const char* kCommonEventPowerSaveModeChanged = "usual.event.POWER_SAVE_MODE_CHANGED";
constexpr const char* kCommonEventScreenOff = "usual.event.SCREEN_OFF";
constexpr const char* kCommonEventScreenOn = "usual.event.SCREEN_ON";

struct BatterySnapshot {
  int level = -1;
  BatteryState state = BatteryState::Unknown;

  bool operator==(const BatterySnapshot& other) const {
    return level == other.level && state == other.state;
  }
  bool operator!=(const BatterySnapshot& other) const { return !(*this == other); }
};

ThermalState MapOhosThermalLevel(int32_t level) {
  switch (level) {
    case 0:  // COOL
    case 1:  // NORMAL
      return ThermalState::Nominal;
    case 2:  // WARM
      return ThermalState::Fair;
    case 3:  // HOT
    case 4:  // OVERHEATED
      return ThermalState::Serious;
    case 5:  // WARNING
    case 6:  // EMERGENCY
    case 7:  // ESCAPE
      return ThermalState::Critical;
    default:
      return ThermalState::Unknown;
  }
}

BatterySnapshot ReadOhosBatteryInEnv(napi_env env) {
  BatterySnapshot snapshot;
  napi_value module = nullptr;
  if (!ohos::js::Module(env, "@ohos.batteryInfo", module) || !module) {
    return snapshot;
  }

  bool is_present = true;
  if (ohos::js::BoolProperty(env, module, "isBatteryPresent", is_present) && !is_present) {
    snapshot.level = -1;
    snapshot.state = BatteryState::NoBattery;
    return snapshot;
  }

  int32_t soc = -1;
  if (ohos::js::Int32Property(env, module, "batterySOC", soc) && soc >= 0) {
    snapshot.level = std::clamp(static_cast<int>(soc), 0, 100);
  } else {
    snapshot.level = -1;
  }

  int32_t charge_status = -1;
  if (ohos::js::Int32Property(env, module, "chargingStatus", charge_status)) {
    switch (charge_status) {
      case kOhosChargeEnable:
        snapshot.state = BatteryState::Charging;
        break;
      case kOhosChargeFull:
        snapshot.state = BatteryState::Full;
        break;
      case kOhosChargeNone:
      case kOhosChargeDisable:
        snapshot.state = BatteryState::Unplugged;
        break;
      default:
        snapshot.state = BatteryState::Unknown;
        break;
    }
  }
  return snapshot;
}

bool ReadOhosPowerSaveModeInEnv(napi_env env) {
  napi_value module = nullptr;
  napi_value result = nullptr;
  if (!ohos::js::Module(env, "@ohos.power", module) || !module ||
      !ohos::js::Call(env, module, "getPowerMode", {}, result) || !result) {
    return false;
  }
  int32_t mode = 0;
  if (napi_get_value_int32(env, result, &mode) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }

  int32_t save_mode = kOhosModePowerSave;
  int32_t extreme_save_mode = kOhosModeExtremePowerSave;
  napi_value mode_enum = nullptr;
  if (ohos::js::Property(env, module, "DevicePowerMode", mode_enum) && mode_enum) {
    int32_t value = 0;
    if (ohos::js::Int32Property(env, mode_enum, "MODE_POWER_SAVE", value)) {
      save_mode = value;
    }
    if (ohos::js::Int32Property(env, mode_enum, "MODE_EXTREME_POWER_SAVE", value)) {
      extreme_save_mode = value;
    }
  }
  return mode == save_mode || mode == extreme_save_mode;
}

ThermalState ReadOhosThermalStateInEnv(napi_env env) {
  napi_value module = nullptr;
  napi_value result = nullptr;
  if (!ohos::js::Module(env, "@ohos.thermal", module) || !module ||
      !ohos::js::Call(env, module, "getLevel", {}, result) || !result) {
    return ThermalState::Unknown;
  }
  int32_t level = -1;
  if (napi_get_value_int32(env, result, &level) != napi_ok) {
    ohos::js::ClearException(env);
    return ThermalState::Unknown;
  }
  return MapOhosThermalLevel(level);
}

struct OhosWatchState {
  PowerMonitor* owner = nullptr;
  uint64_t id = 0;
  uint64_t generation = 0;
  std::atomic<bool> active{true};
  std::mutex state_mutex;
  BatterySnapshot last_battery;
  bool last_power_save = false;
  ThermalState last_thermal = ThermalState::Unknown;
  napi_ref thermal_cb_ref = nullptr;
  napi_ref subscriber_ref = nullptr;
  napi_ref common_event_cb_ref = nullptr;
};

std::mutex& WatchRegistryMutex() {
  static std::mutex m;
  return m;
}

std::unordered_map<uint64_t, std::weak_ptr<OhosWatchState>>& WatchRegistry() {
  static std::unordered_map<uint64_t, std::weak_ptr<OhosWatchState>> registry;
  return registry;
}

std::atomic<uint64_t> g_next_watch_id{1};

uint64_t RegisterWatch(const std::shared_ptr<OhosWatchState>& state) {
  const uint64_t id = g_next_watch_id.fetch_add(1, std::memory_order_relaxed);
  state->id = id;
  std::lock_guard<std::mutex> lock(WatchRegistryMutex());
  WatchRegistry()[id] = state;
  return id;
}

void UnregisterWatch(uint64_t id) {
  if (id == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(WatchRegistryMutex());
  WatchRegistry().erase(id);
}

std::shared_ptr<OhosWatchState> LookupWatch(void* data) {
  const uint64_t id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(data));
  if (id == 0) {
    return nullptr;
  }
  std::lock_guard<std::mutex> lock(WatchRegistryMutex());
  auto it = WatchRegistry().find(id);
  return it != WatchRegistry().end() ? it->second.lock() : nullptr;
}

void CleanupJsHandlesInEnv(napi_env env, const std::shared_ptr<OhosWatchState>& state) {
  if (!env || !state) {
    return;
  }

  napi_ref thermal_ref = nullptr;
  napi_ref subscriber_ref = nullptr;
  napi_ref ce_cb_ref = nullptr;
  {
    std::lock_guard<std::mutex> lock(state->state_mutex);
    thermal_ref = state->thermal_cb_ref;
    state->thermal_cb_ref = nullptr;
    subscriber_ref = state->subscriber_ref;
    state->subscriber_ref = nullptr;
    ce_cb_ref = state->common_event_cb_ref;
    state->common_event_cb_ref = nullptr;
  }

  if (thermal_ref) {
    napi_value thermal_mod = nullptr;
    napi_value thermal_cb = nullptr;
    napi_value ignored = nullptr;
    if (ohos::js::Module(env, "@ohos.thermal", thermal_mod) && thermal_mod) {
      if (napi_get_reference_value(env, thermal_ref, &thermal_cb) == napi_ok && thermal_cb) {
        ohos::js::Call(env, thermal_mod, "unregisterThermalLevelCallback", {thermal_cb}, ignored);
      } else {
        ohos::js::Call(env, thermal_mod, "unregisterThermalLevelCallback", {}, ignored);
      }
    }
    napi_delete_reference(env, thermal_ref);
    ohos::js::ClearException(env);
  }

  if (subscriber_ref) {
    napi_value ce_mod = nullptr;
    napi_value subscriber = nullptr;
    napi_value ignored = nullptr;
    if (ohos::js::Module(env, "@ohos.commonEventManager", ce_mod) && ce_mod &&
        napi_get_reference_value(env, subscriber_ref, &subscriber) == napi_ok && subscriber) {
      ohos::js::Call(env, ce_mod, "unsubscribe", {subscriber}, ignored);
    }
    napi_delete_reference(env, subscriber_ref);
    ohos::js::ClearException(env);
  }

  if (ce_cb_ref) {
    napi_delete_reference(env, ce_cb_ref);
    ohos::js::ClearException(env);
  }
}

napi_value OnThermalLevelCallback(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value argv[1] = {nullptr};
  void* data = nullptr;
  if (napi_get_cb_info(env, info, &argc, argv, nullptr, &data) != napi_ok) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  auto state = LookupWatch(data);
  if (!state || !state->active.load(std::memory_order_acquire) ||
      state->generation != ohos::EnvironmentGeneration()) {
    return nullptr;
  }

  ThermalState current = ThermalState::Unknown;
  if (argc >= 1 && argv[0]) {
    int32_t raw_level = -1;
    if (napi_get_value_int32(env, argv[0], &raw_level) == napi_ok) {
      current = MapOhosThermalLevel(raw_level);
    } else {
      ohos::js::ClearException(env);
      current = ReadOhosThermalStateInEnv(env);
    }
  } else {
    current = ReadOhosThermalStateInEnv(env);
  }

  bool changed = false;
  {
    std::lock_guard<std::mutex> lock(state->state_mutex);
    if (!state->active.load(std::memory_order_acquire)) {
      return nullptr;
    }
    if (current != state->last_thermal) {
      state->last_thermal = current;
      changed = true;
    }
  }
  if (changed) {
    state->owner->Emit(PowerThermalStateChangedEvent(current));
  }
  return nullptr;
}

napi_value OnCommonEventCallback(napi_env env, napi_callback_info info) {
  size_t argc = 2;
  napi_value argv[2] = {nullptr, nullptr};
  void* data = nullptr;
  if (napi_get_cb_info(env, info, &argc, argv, nullptr, &data) != napi_ok) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  auto state = LookupWatch(data);
  if (!state || !state->active.load(std::memory_order_acquire) ||
      state->generation != ohos::EnvironmentGeneration()) {
    return nullptr;
  }
  if (argc < 2 || !argv[1]) {
    return nullptr;
  }

  const std::string event_name = ohos::js::StringProperty(env, argv[1], "event");
  if (event_name == kCommonEventBatteryChanged) {
    const BatterySnapshot current = ReadOhosBatteryInEnv(env);
    bool changed = false;
    {
      std::lock_guard<std::mutex> lock(state->state_mutex);
      if (!state->active.load(std::memory_order_acquire)) {
        return nullptr;
      }
      if (current != state->last_battery) {
        state->last_battery = current;
        changed = true;
      }
    }
    if (changed) {
      state->owner->Emit(PowerBatteryChangedEvent(current.level, current.state));
    }
  } else if (event_name == kCommonEventPowerSaveModeChanged) {
    const bool current = ReadOhosPowerSaveModeInEnv(env);
    bool changed = false;
    {
      std::lock_guard<std::mutex> lock(state->state_mutex);
      if (!state->active.load(std::memory_order_acquire)) {
        return nullptr;
      }
      if (current != state->last_power_save) {
        state->last_power_save = current;
        changed = true;
      }
    }
    if (changed) {
      state->owner->Emit(PowerSaveModeChangedEvent(current));
    }
  } else if (event_name == kCommonEventScreenOff) {
    state->owner->Emit(SystemSuspendedEvent());
  } else if (event_name == kCommonEventScreenOn) {
    state->owner->Emit(SystemResumedEvent());
  }
  return nullptr;
}

}  // namespace

class PowerMonitor::Impl {
 public:
  explicit Impl(PowerMonitor* owner) : owner_(owner) {}

  ~Impl() { Stop(); }

  void Start() {
    std::shared_ptr<OhosWatchState> state;
    uint64_t generation = 0;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (listening_ || !ohos::IsInitialized()) {
        return;
      }
      generation = ohos::EnvironmentGeneration();
      if (generation == 0) {
        return;
      }
      listening_ = true;
      state = std::make_shared<OhosWatchState>();
      state->owner = owner_;
      state->generation = generation;
      RegisterWatch(state);
      watch_state_ = state;
      cleanup_token_ = ohos::AddEnvironmentCleanup(
          generation, owner_->CreateGuardedCallback<>(std::function<void()>([this] {
            owner_->RemoveAllListeners();
            Stop();
          })));
      if (cleanup_token_ == 0) {
        state->active.store(false, std::memory_order_release);
        UnregisterWatch(state->id);
        watch_state_.reset();
        listening_ = false;
        return;
      }
    }

    ohos::WithEnvironment([state](napi_env env) {
      if (!state->active.load(std::memory_order_acquire) ||
          state->generation != ohos::EnvironmentGeneration()) {
        return;
      }

      {
        std::lock_guard<std::mutex> lock(state->state_mutex);
        state->last_battery = ReadOhosBatteryInEnv(env);
        state->last_power_save = ReadOhosPowerSaveModeInEnv(env);
        state->last_thermal = ReadOhosThermalStateInEnv(env);
      }

      void* watch_data = reinterpret_cast<void*>(static_cast<uintptr_t>(state->id));

      // 1. Register @ohos.thermal level callback.
      napi_value thermal_mod = nullptr;
      if (ohos::js::Module(env, "@ohos.thermal", thermal_mod) && thermal_mod) {
        napi_value thermal_cb = nullptr;
        if (napi_create_function(env, "onThermalLevel", NAPI_AUTO_LENGTH, OnThermalLevelCallback,
                                 watch_data, &thermal_cb) == napi_ok &&
            thermal_cb) {
          napi_value ignored = nullptr;
          if (ohos::js::Call(env, thermal_mod, "registerThermalLevelCallback", {thermal_cb},
                             ignored)) {
            napi_ref ref = nullptr;
            if (napi_create_reference(env, thermal_cb, 1, &ref) == napi_ok) {
              std::lock_guard<std::mutex> lock(state->state_mutex);
              state->thermal_cb_ref = ref;
            }
          }
        }
        ohos::js::ClearException(env);
      }

      // 2. Subscribe to @ohos.commonEventManager battery / power-save / screen events.
      napi_value ce_mod = nullptr;
      if (!ohos::js::Module(env, "@ohos.commonEventManager", ce_mod) || !ce_mod) {
        return;
      }

      napi_value events_arr = nullptr;
      napi_value sub_info = nullptr;
      if (napi_create_array_with_length(env, 4, &events_arr) != napi_ok ||
          napi_create_object(env, &sub_info) != napi_ok) {
        ohos::js::ClearException(env);
        return;
      }

      const char* kEvents[4] = {
          kCommonEventBatteryChanged,
          kCommonEventPowerSaveModeChanged,
          kCommonEventScreenOff,
          kCommonEventScreenOn,
      };
      for (uint32_t i = 0; i < 4; ++i) {
        napi_value s = ohos::js::CreateString(env, kEvents[i]);
        if (!s || napi_set_element(env, events_arr, i, s) != napi_ok) {
          ohos::js::ClearException(env);
          return;
        }
      }
      if (napi_set_named_property(env, sub_info, "events", events_arr) != napi_ok) {
        ohos::js::ClearException(env);
        return;
      }

      napi_value promise = nullptr;
      if (!ohos::js::Call(env, ce_mod, "createSubscriber", {sub_info}, promise) || !promise) {
        return;
      }

      if (ohos::js::IsPromise(env, promise)) {
        ohos::AttachPromiseCallbacks(
            env, promise,
            [state, watch_data](napi_env resolve_env, napi_value subscriber) {
              if (!subscriber || !state->active.load(std::memory_order_acquire) ||
                  state->generation != ohos::EnvironmentGeneration()) {
                return;
              }
              napi_value resolve_ce_mod = nullptr;
              if (!ohos::js::Module(resolve_env, "@ohos.commonEventManager", resolve_ce_mod) ||
                  !resolve_ce_mod) {
                return;
              }
              napi_value ce_cb = nullptr;
              if (napi_create_function(resolve_env, "onCommonEvent", NAPI_AUTO_LENGTH,
                                       OnCommonEventCallback, watch_data, &ce_cb) != napi_ok ||
                  !ce_cb) {
                ohos::js::ClearException(resolve_env);
                return;
              }
              napi_value ignored = nullptr;
              if (!ohos::js::Call(resolve_env, resolve_ce_mod, "subscribe", {subscriber, ce_cb},
                                  ignored)) {
                return;
              }
              napi_ref sub_ref = nullptr;
              napi_ref cb_ref = nullptr;
              if (napi_create_reference(resolve_env, subscriber, 1, &sub_ref) == napi_ok &&
                  napi_create_reference(resolve_env, ce_cb, 1, &cb_ref) == napi_ok) {
                std::lock_guard<std::mutex> lock(state->state_mutex);
                if (!state->active.load(std::memory_order_acquire)) {
                  napi_delete_reference(resolve_env, sub_ref);
                  napi_delete_reference(resolve_env, cb_ref);
                  ohos::js::Call(resolve_env, resolve_ce_mod, "unsubscribe", {subscriber}, ignored);
                  return;
                }
                state->subscriber_ref = sub_ref;
                state->common_event_cb_ref = cb_ref;
              } else {
                if (sub_ref) {
                  napi_delete_reference(resolve_env, sub_ref);
                }
                if (cb_ref) {
                  napi_delete_reference(resolve_env, cb_ref);
                }
                ohos::js::ClearException(resolve_env);
              }
            },
            [](napi_env reject_env, napi_value err) {
              NATIVEAPI_LOG_WARN(
                  "PowerMonitor",
                  "OHOS commonEventManager.createSubscriber rejected: "
                      << ohos::js::ErrorMessage(reject_env, err));
            });
      }
    });
  }

  void Stop() {
    uint64_t cleanup_token = 0;
    std::shared_ptr<OhosWatchState> state;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!listening_) {
        return;
      }
      listening_ = false;
      cleanup_token = cleanup_token_;
      cleanup_token_ = 0;
      state = std::move(watch_state_);
    }

    if (cleanup_token != 0) {
      ohos::RemoveEnvironmentCleanup(cleanup_token);
    }

    if (state) {
      state->active.store(false, std::memory_order_release);
      UnregisterWatch(state->id);
      if (state->generation == ohos::EnvironmentGeneration()) {
        ohos::WithEnvironment([state](napi_env env) { CleanupJsHandlesInEnv(env, state); });
      }
    }
  }

 private:
  PowerMonitor* owner_;
  std::mutex mutex_;
  bool listening_ = false;
  uint64_t cleanup_token_ = 0;
  std::shared_ptr<OhosWatchState> watch_state_;
};

PowerMonitor::PowerMonitor() : pimpl_(std::make_unique<Impl>(this)) {}

PowerMonitor::~PowerMonitor() {
  ShutdownEmitter();
}

bool PowerMonitor::IsSupported() {
  return ohos::IsInitialized();
}

int PowerMonitor::GetBatteryLevel() const {
  int level = -1;
  ohos::WithEnvironment([&](napi_env env) { level = ReadOhosBatteryInEnv(env).level; });
  return level;
}

BatteryState PowerMonitor::GetBatteryState() const {
  BatteryState state = BatteryState::Unknown;
  ohos::WithEnvironment([&](napi_env env) { state = ReadOhosBatteryInEnv(env).state; });
  return state;
}

bool PowerMonitor::IsPowerSaveMode() const {
  bool power_save = false;
  ohos::WithEnvironment([&](napi_env env) { power_save = ReadOhosPowerSaveModeInEnv(env); });
  return power_save;
}

ThermalState PowerMonitor::GetThermalState() const {
  ThermalState state = ThermalState::Unknown;
  ohos::WithEnvironment([&](napi_env env) { state = ReadOhosThermalStateInEnv(env); });
  return state;
}

void PowerMonitor::StartEventListening() {
  pimpl_->Start();
}

void PowerMonitor::StopEventListening() {
  pimpl_->Stop();
}

}  // namespace nativeapi
