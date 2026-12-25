#import <Cocoa/Cocoa.h>
#import <Foundation/Foundation.h>
#import <IOKit/ps/IOPSKeys.h>
#import <IOKit/ps/IOPowerSources.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>

#include "../../foundation/log.h"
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

struct BatterySnapshot {
  int level = -1;
  BatteryState state = BatteryState::Unknown;

  bool operator==(const BatterySnapshot& other) const {
    return level == other.level && state == other.state;
  }
  bool operator!=(const BatterySnapshot& other) const { return !(*this == other); }
};

bool ReadCfInt(CFDictionaryRef dict, CFStringRef key, int& out) {
  if (!dict || !key) {
    return false;
  }
  CFTypeRef value = CFDictionaryGetValue(dict, key);
  if (!value || CFGetTypeID(value) != CFNumberGetTypeID()) {
    return false;
  }
  int result = 0;
  if (!CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberIntType, &result)) {
    return false;
  }
  out = result;
  return true;
}

bool ReadCfBool(CFDictionaryRef dict, CFStringRef key, bool& out) {
  if (!dict || !key) {
    return false;
  }
  CFTypeRef value = CFDictionaryGetValue(dict, key);
  if (!value || CFGetTypeID(value) != CFBooleanGetTypeID()) {
    return false;
  }
  out = CFBooleanGetValue(static_cast<CFBooleanRef>(value)) != FALSE;
  return true;
}

CFStringRef ReadCfString(CFDictionaryRef dict, CFStringRef key) {
  if (!dict || !key) {
    return nullptr;
  }
  CFTypeRef value = CFDictionaryGetValue(dict, key);
  if (!value || CFGetTypeID(value) != CFStringGetTypeID()) {
    return nullptr;
  }
  return static_cast<CFStringRef>(value);
}

BatterySnapshot ReadMacBattery() {
  BatterySnapshot snapshot;
  CFTypeRef blob = IOPSCopyPowerSourcesInfo();
  if (!blob) {
    return snapshot;
  }

  CFArrayRef sources = IOPSCopyPowerSourcesList(blob);
  if (!sources) {
    CFRelease(blob);
    return snapshot;
  }

  const CFIndex count = CFArrayGetCount(sources);
  CFDictionaryRef chosen_battery = nullptr;
  CFDictionaryRef fallback_battery = nullptr;

  for (CFIndex i = 0; i < count; ++i) {
    CFTypeRef item = CFArrayGetValueAtIndex(sources, i);
    CFDictionaryRef desc = IOPSGetPowerSourceDescription(blob, item);
    if (!desc) {
      continue;
    }

    CFStringRef type = ReadCfString(desc, CFSTR(kIOPSTypeKey));
    if (type && CFStringCompare(type, CFSTR(kIOPSInternalBatteryType), 0) == kCFCompareEqualTo) {
      chosen_battery = desc;
      break;
    }
    int cur_cap = 0;
    int max_cap = 0;
    if (!fallback_battery && ReadCfInt(desc, CFSTR(kIOPSCurrentCapacityKey), cur_cap) &&
        ReadCfInt(desc, CFSTR(kIOPSMaxCapacityKey), max_cap) && max_cap > 0) {
      fallback_battery = desc;
    }
  }

  CFDictionaryRef battery = chosen_battery ? chosen_battery : fallback_battery;
  if (!battery) {
    snapshot.level = -1;
    snapshot.state = BatteryState::NoBattery;
    CFRelease(sources);
    CFRelease(blob);
    return snapshot;
  }

  bool is_present = true;
  if (ReadCfBool(battery, CFSTR(kIOPSIsPresentKey), is_present) && !is_present) {
    snapshot.level = -1;
    snapshot.state = BatteryState::NoBattery;
    CFRelease(sources);
    CFRelease(blob);
    return snapshot;
  }

  int cur_capacity = -1;
  int max_capacity = -1;
  if (ReadCfInt(battery, CFSTR(kIOPSCurrentCapacityKey), cur_capacity) &&
      ReadCfInt(battery, CFSTR(kIOPSMaxCapacityKey), max_capacity) && max_capacity > 0 &&
      cur_capacity >= 0) {
    const double pct = (100.0 * static_cast<double>(cur_capacity)) /
                       static_cast<double>(max_capacity);
    snapshot.level = std::clamp(static_cast<int>(std::lround(pct)), 0, 100);
  } else {
    snapshot.level = -1;
  }

  bool is_charged = false;
  bool is_charging = false;
  ReadCfBool(battery, CFSTR(kIOPSIsChargedKey), is_charged);
  ReadCfBool(battery, CFSTR(kIOPSIsChargingKey), is_charging);
  CFStringRef power_state = ReadCfString(battery, CFSTR(kIOPSPowerSourceStateKey));
  const bool on_ac =
      power_state && CFStringCompare(power_state, CFSTR(kIOPSACPowerValue), 0) == kCFCompareEqualTo;
  const bool on_battery =
      power_state &&
      CFStringCompare(power_state, CFSTR(kIOPSBatteryPowerValue), 0) == kCFCompareEqualTo;

  if (is_charged) {
    snapshot.state = BatteryState::Full;
  } else if (is_charging) {
    snapshot.state = BatteryState::Charging;
  } else if (on_battery) {
    snapshot.state = BatteryState::Unplugged;
  } else if (on_ac) {
    snapshot.state = (snapshot.level >= 100) ? BatteryState::Full : BatteryState::Charging;
  } else {
    snapshot.state = BatteryState::Unknown;
  }

  CFRelease(sources);
  CFRelease(blob);
  return snapshot;
}

bool ReadMacPowerSaveMode() {
  @autoreleasepool {
    if (@available(macOS 12.0, *)) {
      return [[NSProcessInfo processInfo] isLowPowerModeEnabled] == YES;
    }
    return false;
  }
}

ThermalState ReadMacThermalState() {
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
    std::lock_guard<std::mutex> lock(mutex_);
    if (listening_) {
      return;
    }
    listening_ = true;

    auto state = std::make_shared<WatchState>();
    state->owner = owner_;
    state->last_battery = ReadMacBattery();
    state->last_power_save = ReadMacPowerSaveMode();
    state->last_thermal = ReadMacThermalState();
    watch_state_ = state;

    @autoreleasepool {
      NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
      NSNotificationCenter* ws_center = [[NSWorkspace sharedWorkspace] notificationCenter];

      if (@available(macOS 12.0, *)) {
        power_state_observer_ = RetainObj([center
            addObserverForName:NSProcessInfoPowerStateDidChangeNotification
                        object:nil
                         queue:[NSOperationQueue mainQueue]
                    usingBlock:^(NSNotification* /*note*/) {
                      HandlePowerSaveChange(state);
                    }]);
      }

      thermal_observer_ = RetainObj([center
          addObserverForName:NSProcessInfoThermalStateDidChangeNotification
                      object:nil
                       queue:[NSOperationQueue mainQueue]
                  usingBlock:^(NSNotification* /*note*/) {
                    HandleThermalChange(state);
                  }]);

      sleep_observer_ = RetainObj([ws_center
          addObserverForName:NSWorkspaceWillSleepNotification
                      object:nil
                       queue:[NSOperationQueue mainQueue]
                  usingBlock:^(NSNotification* /*note*/) {
                    if (!state->active.load(std::memory_order_acquire)) {
                      return;
                    }
                    DispatchEvent<SystemSuspendedEvent>(state->owner);
                  }]);

      wake_observer_ = RetainObj([ws_center
          addObserverForName:NSWorkspaceDidWakeNotification
                      object:nil
                       queue:[NSOperationQueue mainQueue]
                  usingBlock:^(NSNotification* /*note*/) {
                    if (!state->active.load(std::memory_order_acquire)) {
                      return;
                    }
                    DispatchEvent<SystemResumedEvent>(state->owner);
                    HandleBatteryChange(state);
                  }]);

      auto* callback_ctx = new std::shared_ptr<WatchState>(state);
      CFRunLoopSourceRef source = IOPSNotificationCreateRunLoopSource(PowerSourceCallback,
                                                                      callback_ctx);
      if (source) {
        power_source_ctx_ = callback_ctx;
        power_source_run_loop_source_ = source;
        CFRunLoopAddSource(CFRunLoopGetMain(), source, kCFRunLoopCommonModes);
      } else {
        delete callback_ctx;
        NATIVEAPI_LOG_WARN("PowerMonitor", "IOPSNotificationCreateRunLoopSource returned null");
      }
    }
  }

  void Stop() {
    id power_obs = nil;
    id thermal_obs = nil;
    id sleep_obs = nil;
    id wake_obs = nil;
    CFRunLoopSourceRef source = nullptr;
    std::shared_ptr<WatchState>* callback_ctx = nullptr;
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
      power_obs = power_state_observer_;
      power_state_observer_ = nil;
      thermal_obs = thermal_observer_;
      thermal_observer_ = nil;
      sleep_obs = sleep_observer_;
      sleep_observer_ = nil;
      wake_obs = wake_observer_;
      wake_observer_ = nil;
      source = power_source_run_loop_source_;
      power_source_run_loop_source_ = nullptr;
      callback_ctx = power_source_ctx_;
      power_source_ctx_ = nullptr;
    }

    @autoreleasepool {
      NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
      NSNotificationCenter* ws_center = [[NSWorkspace sharedWorkspace] notificationCenter];
      if (power_obs) {
        [center removeObserver:power_obs];
        ReleaseObj(power_obs);
      }
      if (thermal_obs) {
        [center removeObserver:thermal_obs];
        ReleaseObj(thermal_obs);
      }
      if (sleep_obs) {
        [ws_center removeObserver:sleep_obs];
        ReleaseObj(sleep_obs);
      }
      if (wake_obs) {
        [ws_center removeObserver:wake_obs];
        ReleaseObj(wake_obs);
      }
    }

    if (source) {
      CFRunLoopRemoveSource(CFRunLoopGetMain(), source, kCFRunLoopCommonModes);
      CFRunLoopSourceInvalidate(source);
      CFRelease(source);
    }

    if (callback_ctx) {
      if ([NSThread isMainThread]) {
        delete callback_ctx;
      } else {
        // Delete on the main queue so any in-flight main-runloop callback finishes first.
        dispatch_async(dispatch_get_main_queue(), ^{
          delete callback_ctx;
        });
      }
    }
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

  static void PowerSourceCallback(void* context) {
    if (!context) {
      return;
    }
    auto state = *static_cast<std::shared_ptr<WatchState>*>(context);
    HandleBatteryChange(state);
  }

  static void HandleBatteryChange(const std::shared_ptr<WatchState>& state) {
    if (!state || !state->active.load(std::memory_order_acquire)) {
      return;
    }
    const BatterySnapshot current = ReadMacBattery();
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
    const bool current = ReadMacPowerSaveMode();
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
    const ThermalState current = ReadMacThermalState();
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
  bool listening_ = false;
  std::shared_ptr<WatchState> watch_state_;
  id power_state_observer_ = nil;
  id thermal_observer_ = nil;
  id sleep_observer_ = nil;
  id wake_observer_ = nil;
  CFRunLoopSourceRef power_source_run_loop_source_ = nullptr;
  std::shared_ptr<WatchState>* power_source_ctx_ = nullptr;
};

PowerMonitor::PowerMonitor() : pimpl_(std::make_unique<Impl>(this)) {}

PowerMonitor::~PowerMonitor() {
  ShutdownEmitter();
}

bool PowerMonitor::IsSupported() {
  return true;
}

int PowerMonitor::GetBatteryLevel() const {
  return ReadMacBattery().level;
}

BatteryState PowerMonitor::GetBatteryState() const {
  return ReadMacBattery().state;
}

bool PowerMonitor::IsPowerSaveMode() const {
  return ReadMacPowerSaveMode();
}

ThermalState PowerMonitor::GetThermalState() const {
  return ReadMacThermalState();
}

void PowerMonitor::StartEventListening() {
  pimpl_->Start();
}

void PowerMonitor::StopEventListening() {
  pimpl_->Stop();
}

}  // namespace nativeapi
