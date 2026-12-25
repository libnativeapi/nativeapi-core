#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#include <dispatch/dispatch.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <mutex>

#include "../../power_monitor.h"

namespace nativeapi {
namespace {

template <typename T>
T RetainObj(T value) {
#if !__has_feature(objc_arc)
  [value retain];
#endif
  return value;
}

template <typename T>
void ReleaseObj(T value) {
#if !__has_feature(objc_arc)
  [value release];
#else
  (void)value;
#endif
}

void OnMainSync(const std::function<void()>& work) {
  if ([NSThread isMainThread]) {
    work();
  } else {
    dispatch_sync(dispatch_get_main_queue(), ^{
      work();
    });
  }
}

struct BatterySnapshot {
  int level = -1;
  BatteryState state = BatteryState::Unknown;

  bool operator==(const BatterySnapshot& other) const {
    return level == other.level && state == other.state;
  }
  bool operator!=(const BatterySnapshot& other) const { return !(*this == other); }
};

BatterySnapshot ReadIosBatteryOnMain() {
  BatterySnapshot snapshot;
  @autoreleasepool {
    UIDevice* device = [UIDevice currentDevice];
    if (!device) {
      return snapshot;
    }
    if (!device.isBatteryMonitoringEnabled) {
      device.batteryMonitoringEnabled = YES;
    }

    const float raw_level = device.batteryLevel;
    if (raw_level >= 0.0f) {
      snapshot.level = std::clamp(static_cast<int>(std::lround(raw_level * 100.0f)), 0, 100);
    } else {
      snapshot.level = -1;
    }

    switch (device.batteryState) {
      case UIDeviceBatteryStateUnplugged:
        snapshot.state = BatteryState::Unplugged;
        break;
      case UIDeviceBatteryStateCharging:
        snapshot.state = BatteryState::Charging;
        break;
      case UIDeviceBatteryStateFull:
        snapshot.state = BatteryState::Full;
        break;
      case UIDeviceBatteryStateUnknown:
      default:
        snapshot.state = BatteryState::Unknown;
        break;
    }
  }
  return snapshot;
}

BatterySnapshot ReadIosBattery() {
  BatterySnapshot snapshot;
  OnMainSync([&] { snapshot = ReadIosBatteryOnMain(); });
  return snapshot;
}

bool ReadIosPowerSaveMode() {
  @autoreleasepool {
    return [[NSProcessInfo processInfo] isLowPowerModeEnabled] == YES;
  }
}

ThermalState ReadIosThermalState() {
  @autoreleasepool {
    switch ([[NSProcessInfo processInfo] thermalState]) {
      case NSProcessInfoThermalStateNominal:
        return ThermalState::Nominal;
      case NSProcessInfoThermalStateFair:
        return ThermalState::Fair;
      case NSProcessInfoThermalStateSerious:
        return ThermalState::Serious;
      case NSProcessInfoThermalStateCritical:
        return ThermalState::Critical;
      default:
        return ThermalState::Unknown;
    }
  }
}

}  // namespace

class PowerMonitor::Impl {
 public:
  explicit Impl(PowerMonitor* owner) : owner_(owner) {}

  ~Impl() { Stop(); }

  void Start() {
    OnMainSync([this] {
      std::lock_guard<std::mutex> lock(mutex_);
      if (listening_.load(std::memory_order_acquire)) {
        return;
      }
      listening_.store(true, std::memory_order_release);

      auto state = std::make_shared<WatchState>();
      state->owner = owner_;
      state->last_battery = ReadIosBatteryOnMain();
      state->last_power_save = ReadIosPowerSaveMode();
      state->last_thermal = ReadIosThermalState();
      watch_state_ = state;

      @autoreleasepool {
        UIDevice* device = [UIDevice currentDevice];
        if (device && !device.isBatteryMonitoringEnabled) {
          device.batteryMonitoringEnabled = YES;
        }

        NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
        NSOperationQueue* main_queue = [NSOperationQueue mainQueue];

        battery_level_observer_ = RetainObj([center
            addObserverForName:UIDeviceBatteryLevelDidChangeNotification
                        object:nil
                         queue:main_queue
                    usingBlock:^(NSNotification* /*note*/) {
                      HandleBatteryChange(state);
                    }]);

        battery_state_observer_ = RetainObj([center
            addObserverForName:UIDeviceBatteryStateDidChangeNotification
                        object:nil
                         queue:main_queue
                    usingBlock:^(NSNotification* /*note*/) {
                      HandleBatteryChange(state);
                    }]);

        power_state_observer_ = RetainObj([center
            addObserverForName:NSProcessInfoPowerStateDidChangeNotification
                        object:nil
                         queue:main_queue
                    usingBlock:^(NSNotification* /*note*/) {
                      HandlePowerSaveChange(state);
                    }]);

        thermal_observer_ = RetainObj([center
            addObserverForName:NSProcessInfoThermalStateDidChangeNotification
                        object:nil
                         queue:main_queue
                    usingBlock:^(NSNotification* /*note*/) {
                      HandleThermalChange(state);
                    }]);

        background_observer_ = RetainObj([center
            addObserverForName:UIApplicationDidEnterBackgroundNotification
                        object:nil
                         queue:main_queue
                    usingBlock:^(NSNotification* /*note*/) {
                      if (!state->active.load(std::memory_order_acquire)) {
                        return;
                      }
                      DispatchEvent<SystemSuspendedEvent>(state->owner);
                    }]);

        foreground_observer_ = RetainObj([center
            addObserverForName:UIApplicationWillEnterForegroundNotification
                        object:nil
                         queue:main_queue
                    usingBlock:^(NSNotification* /*note*/) {
                      if (!state->active.load(std::memory_order_acquire)) {
                        return;
                      }
                      DispatchEvent<SystemResumedEvent>(state->owner);
                      HandleBatteryChange(state);
                      HandlePowerSaveChange(state);
                      HandleThermalChange(state);
                    }]);
      }
    });
  }

  void Stop() {
    if (!listening_.load(std::memory_order_acquire)) {
      return;
    }
    OnMainSync([this] {
      id level_obs = nil;
      id state_obs = nil;
      id power_obs = nil;
      id thermal_obs = nil;
      id bg_obs = nil;
      id fg_obs = nil;
      std::shared_ptr<WatchState> state;

      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!listening_.load(std::memory_order_acquire)) {
          return;
        }
        listening_.store(false, std::memory_order_release);
        state = std::move(watch_state_);
        if (state) {
          state->active.store(false, std::memory_order_release);
        }
        level_obs = battery_level_observer_;
        battery_level_observer_ = nil;
        state_obs = battery_state_observer_;
        battery_state_observer_ = nil;
        power_obs = power_state_observer_;
        power_state_observer_ = nil;
        thermal_obs = thermal_observer_;
        thermal_observer_ = nil;
        bg_obs = background_observer_;
        background_observer_ = nil;
        fg_obs = foreground_observer_;
        foreground_observer_ = nil;
      }

      @autoreleasepool {
        NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
        auto remove_and_release = [&](id observer) {
          if (observer) {
            [center removeObserver:observer];
            ReleaseObj(observer);
          }
        };
        remove_and_release(level_obs);
        remove_and_release(state_obs);
        remove_and_release(power_obs);
        remove_and_release(thermal_obs);
        remove_and_release(bg_obs);
        remove_and_release(fg_obs);
      }
    });
  }

 private:
  struct WatchState {
    PowerMonitor* owner = nullptr;
    std::atomic<bool> active{true};
    std::mutex state_mutex;
    BatterySnapshot last_battery;
    bool last_power_save = false;
    ThermalState last_thermal = ThermalState::Unknown;
  };

  template <typename EventType, typename... Args>
  static void DispatchEvent(PowerMonitor* owner, Args&&... args) {
    if (!owner) {
      return;
    }
    if ([NSThread isMainThread]) {
      owner->Emit<EventType>(std::forward<Args>(args)...);
    } else {
      owner->EmitAsync<EventType>(std::forward<Args>(args)...);
    }
  }

  static void HandleBatteryChange(const std::shared_ptr<WatchState>& state) {
    if (!state || !state->active.load(std::memory_order_acquire)) {
      return;
    }
    const BatterySnapshot current = ReadIosBatteryOnMain();
    bool changed = false;
    {
      std::lock_guard<std::mutex> lock(state->state_mutex);
      if (!state->active.load(std::memory_order_acquire)) {
        return;
      }
      if (current != state->last_battery) {
        state->last_battery = current;
        changed = true;
      }
    }
    if (changed) {
      DispatchEvent<PowerBatteryChangedEvent>(state->owner, current.level, current.state);
    }
  }

  static void HandlePowerSaveChange(const std::shared_ptr<WatchState>& state) {
    if (!state || !state->active.load(std::memory_order_acquire)) {
      return;
    }
    const bool current = ReadIosPowerSaveMode();
    bool changed = false;
    {
      std::lock_guard<std::mutex> lock(state->state_mutex);
      if (!state->active.load(std::memory_order_acquire)) {
        return;
      }
      if (current != state->last_power_save) {
        state->last_power_save = current;
        changed = true;
      }
    }
    if (changed) {
      DispatchEvent<PowerSaveModeChangedEvent>(state->owner, current);
    }
  }

  static void HandleThermalChange(const std::shared_ptr<WatchState>& state) {
    if (!state || !state->active.load(std::memory_order_acquire)) {
      return;
    }
    const ThermalState current = ReadIosThermalState();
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
      DispatchEvent<PowerThermalStateChangedEvent>(state->owner, current);
    }
  }

  PowerMonitor* owner_;
  std::mutex mutex_;
  std::atomic<bool> listening_{false};
  std::shared_ptr<WatchState> watch_state_;
  id battery_level_observer_ = nil;
  id battery_state_observer_ = nil;
  id power_state_observer_ = nil;
  id thermal_observer_ = nil;
  id background_observer_ = nil;
  id foreground_observer_ = nil;
};

PowerMonitor::PowerMonitor() : pimpl_(std::make_unique<Impl>(this)) {}

PowerMonitor::~PowerMonitor() {
  ShutdownEmitter();
}

bool PowerMonitor::IsSupported() {
  return true;
}

int PowerMonitor::GetBatteryLevel() const {
  return ReadIosBattery().level;
}

BatteryState PowerMonitor::GetBatteryState() const {
  return ReadIosBattery().state;
}

bool PowerMonitor::IsPowerSaveMode() const {
  return ReadIosPowerSaveMode();
}

ThermalState PowerMonitor::GetThermalState() const {
  return ReadIosThermalState();
}

void PowerMonitor::StartEventListening() {
  pimpl_->Start();
}

void PowerMonitor::StopEventListening() {
  pimpl_->Stop();
}

}  // namespace nativeapi
