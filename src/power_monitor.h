#pragma once

#include <memory>
#include <string>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

/**
 * @brief Charging and presence state of the system battery.
 */
enum class BatteryState {
  /** Battery state cannot be determined on the current platform or environment. */
  Unknown,
  /** Device is running on battery power and not currently charging. */
  Unplugged,
  /** Battery is connected to external power and actively charging. */
  Charging,
  /** Battery is connected to external power and fully charged. */
  Full,
  /** System has no installed battery (for example, a desktop workstation). */
  NoBattery
};

/**
 * @brief System thermal pressure / throttling state.
 */
enum class ThermalState {
  /** Thermal state cannot be queried on the current platform or OS version. */
  Unknown,
  /** Thermal state is within normal operating limits. */
  Nominal,
  /** Thermal state is slightly elevated; consider trimming non-essential work. */
  Fair,
  /** Thermal state is high; reduce GPU/CPU load and frame rate. */
  Serious,
  /** Thermal state is critical; minimize workload to avoid throttling or shutdown. */
  Critical
};

/**
 * @brief Base class for power, battery, thermal, and system sleep/wake events.
 */
class PowerEvent : public Event {
 public:
  PowerEvent() = default;
  virtual ~PowerEvent() = default;
  std::string GetTypeName() const override { return "PowerEvent"; }
};

/**
 * @brief Event emitted when battery level or charging state changes.
 */
class PowerBatteryChangedEvent : public PowerEvent {
 public:
  /**
   * @brief Constructs a battery change event.
   * @param level_percent Battery percentage in [0, 100], or -1 if unknown / no battery.
   * @param state Updated battery charging state.
   */
  PowerBatteryChangedEvent(int level_percent, BatteryState state)
      : level_percent_(level_percent), state_(state) {}

  /**
   * @brief Gets the updated battery level percentage.
   * @return Battery percentage in [0, 100], or -1 if unknown / no battery.
   */
  int GetBatteryLevel() const { return level_percent_; }

  /**
   * @brief Gets the updated battery charging state.
   * @return Current BatteryState value.
   */
  BatteryState GetBatteryState() const { return state_; }

  std::string GetTypeName() const override { return "PowerBatteryChangedEvent"; }

 private:
  int level_percent_;
  BatteryState state_;
};

/**
 * @brief Event emitted when the system power-save / low-power mode toggles.
 */
class PowerSaveModeChangedEvent : public PowerEvent {
 public:
  /**
   * @brief Constructs a power-save mode change event.
   * @param is_power_save true if power-save mode is now enabled, false otherwise.
   */
  explicit PowerSaveModeChangedEvent(bool is_power_save) : is_power_save_(is_power_save) {}

  /**
   * @brief Checks whether power-save mode is now active.
   * @return true if power-save mode is enabled, false otherwise.
   */
  bool GetIsPowerSaveMode() const { return is_power_save_; }

  std::string GetTypeName() const override { return "PowerSaveModeChangedEvent"; }

 private:
  bool is_power_save_;
};

/**
 * @brief Event emitted when the system thermal state changes.
 */
class PowerThermalStateChangedEvent : public PowerEvent {
 public:
  /**
   * @brief Constructs a thermal state change event.
   * @param state Updated system thermal state.
   */
  explicit PowerThermalStateChangedEvent(ThermalState state) : state_(state) {}

  /**
   * @brief Gets the updated system thermal state.
   * @return Current ThermalState value.
   */
  ThermalState GetThermalState() const { return state_; }

  std::string GetTypeName() const override { return "PowerThermalStateChangedEvent"; }

 private:
  ThermalState state_;
};

/**
 * @brief Event emitted when the system is about to suspend or sleep.
 */
class SystemSuspendedEvent : public PowerEvent {
 public:
  SystemSuspendedEvent() = default;
  std::string GetTypeName() const override { return "SystemSuspendedEvent"; }
};

/**
 * @brief Event emitted when the system resumes from suspend or sleep.
 */
class SystemResumedEvent : public PowerEvent {
 public:
  SystemResumedEvent() = default;
  std::string GetTypeName() const override { return "SystemResumedEvent"; }
};

/**
 * @class PowerMonitor
 * @brief Singleton monitor for system battery, power-save mode, thermal state,
 *        and suspend/resume transitions.
 *
 * All queries and event subscriptions operate with zero runtime permissions.
 * Events are delivered on the platform main/UI thread in listener registration
 * order. Subscribing does not emit an initial snapshot event; call the getters
 * directly to read the initial state.
 *
 * Platform data sources:
 * - macOS: IOKit Power Sources (`IOPSCopyPowerSourcesInfo`), `NSProcessInfo`
 *   (`lowPowerModeEnabled` on macOS 12+, `thermalState`), and `NSWorkspace`
 *   sleep/wake notifications.
 * - iOS: `UIDevice` battery monitoring, `NSProcessInfo` (`lowPowerModeEnabled`,
 *   `thermalState`), and `UIApplication` background/foreground notifications.
 * - Windows: `GetSystemPowerStatus`, `WM_POWERBROADCAST`, and
 *   `RegisterPowerSettingNotification`.
 * - Linux: `org.freedesktop.UPower` (with `/sys/class/power_supply` fallback),
 *   `power-profiles-daemon`, and `org.freedesktop.login1` `PrepareForSleep`.
 * - Android: `BatteryManager` / sticky `ACTION_BATTERY_CHANGED`, `PowerManager`
 *   (`isPowerSaveMode`, API 29+ `getCurrentThermalStatus`), NDK `AThermalManager`
 *   (API 30+), and `android_runtime` lifecycle notifications.
 * - OpenHarmony: `@ohos.batteryInfo`, `@ohos.power`, `@ohos.thermal`, and
 *   `@ohos.commonEventManager`.
 *
 * Usage example:
 * @code
 * PowerMonitor& monitor = PowerMonitor::GetInstance();
 * if (PowerMonitor::IsSupported()) {
 *   int level = monitor.GetBatteryLevel();
 *   BatteryState state = monitor.GetBatteryState();
 *   bool low_power = monitor.IsPowerSaveMode();
 *   ThermalState thermal = monitor.GetThermalState();
 *   (void)level;
 *   (void)state;
 *   (void)low_power;
 *   (void)thermal;
 *   size_t id = monitor.AddListener<PowerSaveModeChangedEvent>(
 *       [](const PowerSaveModeChangedEvent& event) {
 *         bool enabled = event.GetIsPowerSaveMode();
 *         (void)enabled;
 *       });
 *   monitor.RemoveListener(id);
 * }
 * @endcode
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Battery via IOKit, thermalState, Low Power Mode (macOS 12+), and sleep/wake notifications
 * - Windows: ⚠️ Partial - Battery, Battery Saver, and sleep/wake via Win32; GetThermalState() returns ThermalState::Unknown
 * - Linux: ⚠️ Conditional - Battery via UPower or sysfs, power-save and thermal degradation via power-profiles-daemon, sleep/wake via logind
 * - Android: ⚠️ Host initialization required - Requires android_runtime initialization; thermal state requires API 29+
 * - iOS: ✅ Fully supported - UIDevice battery monitoring, NSProcessInfo Low Power Mode & thermalState, and UIApplication suspend/resume
 * - OpenHarmony: ⚠️ N-API UI host initialization required - Uses @ohos.batteryInfo, @ohos.power, @ohos.thermal, and @ohos.commonEventManager
 */
class PowerMonitor : public EventEmitter<PowerEvent> {
 public:
  /**
   * @brief Gets the process-wide PowerMonitor singleton instance.
   * @return Reference to the singleton PowerMonitor instance.
   */
  static PowerMonitor& GetInstance();

  /**
   * @brief Checks whether power monitoring is supported in the current environment.
   * @return true if power state queries are available on this platform and host;
   *         false on unsupported platforms (such as WASI) or before mobile host initialization.
   *
   * @see PowerMonitor for platform availability.
   */
  static bool IsSupported();

  ~PowerMonitor() override;
  PowerMonitor(const PowerMonitor&) = delete;
  PowerMonitor& operator=(const PowerMonitor&) = delete;
  PowerMonitor(PowerMonitor&&) = delete;
  PowerMonitor& operator=(PowerMonitor&&) = delete;

  /**
   * @brief Gets the current battery charge level as a percentage.
   * @return Battery percentage in [0, 100], or -1 if unknown / desktop without battery.
   *
   * @see PowerMonitor for platform availability.
   */
  int GetBatteryLevel() const;

  /**
   * @brief Gets the current battery charging and presence state.
   * @return Current BatteryState, or BatteryState::Unknown if unavailable.
   *
   * @see PowerMonitor for platform availability.
   */
  BatteryState GetBatteryState() const;

  /**
   * @brief Checks whether system power-save / low-power mode is currently enabled.
   * @return true if power-save mode is active; false if inactive or unavailable.
   *
   * @note Platform availability:
   * - macOS: ⚠️ Conditional - Supported on macOS 12.0+ via NSProcessInfo.lowPowerModeEnabled; returns false on macOS 11
   * - Windows: ✅ Fully supported - Reads SYSTEM_POWER_STATUS.SystemStatusFlag (Battery Saver)
   * - Linux: ⚠️ Conditional - Reads power-profiles-daemon ActiveProfile == "power-saver"; returns false if unavailable
   * - Android: ✅ Fully supported - Reads PowerManager.isPowerSaveMode() once android_runtime is initialized
   * - iOS: ✅ Fully supported - Reads NSProcessInfo.lowPowerModeEnabled
   * - OpenHarmony: ✅ Fully supported - Checks @ohos.power.getPowerMode() for MODE_POWER_SAVE / MODE_EXTREME_POWER_SAVE
   */
  bool IsPowerSaveMode() const;

  /**
   * @brief Gets the current system thermal pressure state.
   * @return Current ThermalState, or ThermalState::Unknown if unavailable.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Reads NSProcessInfo.thermalState
   * - Windows: ❌ Not applicable - Always returns ThermalState::Unknown
   * - Linux: ⚠️ Conditional - Maps power-profiles-daemon PerformanceDegraded; returns ThermalState::Unknown if unavailable
   * - Android: ⚠️ Conditional - Supported on API 29+ via PowerManager.getCurrentThermalStatus(); returns ThermalState::Unknown on API < 29
   * - iOS: ✅ Fully supported - Reads NSProcessInfo.thermalState
   * - OpenHarmony: ✅ Fully supported - Reads @ohos.thermal.getLevel() once OHOS runtime is initialized
   */
  ThermalState GetThermalState() const;

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  PowerMonitor();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
