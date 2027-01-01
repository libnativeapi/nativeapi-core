#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "../src/capi/power_monitor_c.h"
#include "../src/power_monitor.h"

namespace {

int g_failures = 0;

void Check(bool condition, const char* description) {
  if (!condition) {
    std::cerr << "FAIL: " << description << "\n";
    ++g_failures;
  }
}

bool IsValidBatteryState(nativeapi::BatteryState state) {
  switch (state) {
    case nativeapi::BatteryState::Unknown:
    case nativeapi::BatteryState::Unplugged:
    case nativeapi::BatteryState::Charging:
    case nativeapi::BatteryState::Full:
    case nativeapi::BatteryState::NoBattery:
      return true;
  }
  return false;
}

bool IsValidThermalState(nativeapi::ThermalState state) {
  switch (state) {
    case nativeapi::ThermalState::Unknown:
    case nativeapi::ThermalState::Nominal:
    case nativeapi::ThermalState::Fair:
    case nativeapi::ThermalState::Serious:
    case nativeapi::ThermalState::Critical:
      return true;
  }
  return false;
}

}  // namespace

int main() {
  using namespace nativeapi;

  // 1. Singleton identity and capability reporting.
  PowerMonitor& m1 = PowerMonitor::GetInstance();
  PowerMonitor& m2 = PowerMonitor::GetInstance();
  Check(&m1 == &m2, "PowerMonitor::GetInstance() returns same singleton instance");

  const bool supported = PowerMonitor::IsSupported();
  Check(native_power_monitor_is_supported() == supported,
        "C ABI is_supported matches C++ IsSupported()");

  // 2. State getters and C ABI parity.
  const int level = m1.GetBatteryLevel();
  const BatteryState battery_state = m1.GetBatteryState();
  const bool power_save = m1.IsPowerSaveMode();
  const ThermalState thermal_state = m1.GetThermalState();

  Check(level == -1 || (level >= 0 && level <= 100),
        "GetBatteryLevel() is -1 or within [0, 100]");
  Check(IsValidBatteryState(battery_state), "GetBatteryState() returns a valid BatteryState");
  Check(IsValidThermalState(thermal_state), "GetThermalState() returns a valid ThermalState");
  if (battery_state == BatteryState::NoBattery) {
    Check(level == -1, "NoBattery state implies level == -1");
  }

  const int c_level = native_power_monitor_get_battery_level();
  Check(c_level == -1 || (c_level >= 0 && c_level <= 100),
        "C ABI get_battery_level() is -1 or within [0, 100]");
  const native_battery_state_t c_battery_state = native_power_monitor_get_battery_state();
  Check(c_battery_state >= NATIVE_BATTERY_STATE_UNKNOWN &&
            c_battery_state <= NATIVE_BATTERY_STATE_NO_BATTERY,
        "C ABI get_battery_state() returns valid enum value");
  Check(native_power_monitor_is_power_save_mode() == power_save,
        "C ABI is_power_save_mode() matches C++");
  const native_thermal_state_t c_thermal = native_power_monitor_get_thermal_state();
  Check(c_thermal >= NATIVE_THERMAL_STATE_UNKNOWN && c_thermal <= NATIVE_THERMAL_STATE_CRITICAL,
        "C ABI get_thermal_state() returns valid enum value");

  // 3. Event object construction, type names, and payload getters.
  {
    PowerEvent base;
    Check(base.GetTypeName() == "PowerEvent", "PowerEvent type name");

    PowerBatteryChangedEvent battery_ev(73, BatteryState::Charging);
    Check(battery_ev.GetTypeName() == "PowerBatteryChangedEvent",
          "PowerBatteryChangedEvent type name");
    Check(battery_ev.GetBatteryLevel() == 73, "PowerBatteryChangedEvent level getter");
    Check(battery_ev.GetBatteryState() == BatteryState::Charging,
          "PowerBatteryChangedEvent state getter");

    PowerSaveModeChangedEvent save_ev(true);
    Check(save_ev.GetTypeName() == "PowerSaveModeChangedEvent",
          "PowerSaveModeChangedEvent type name");
    Check(save_ev.GetIsPowerSaveMode(), "PowerSaveModeChangedEvent getter");

    PowerThermalStateChangedEvent thermal_ev(ThermalState::Serious);
    Check(thermal_ev.GetTypeName() == "PowerThermalStateChangedEvent",
          "PowerThermalStateChangedEvent type name");
    Check(thermal_ev.GetThermalState() == ThermalState::Serious,
          "PowerThermalStateChangedEvent getter");

    SystemSuspendedEvent susp_ev;
    Check(susp_ev.GetTypeName() == "SystemSuspendedEvent", "SystemSuspendedEvent type name");

    SystemResumedEvent res_ev;
    Check(res_ev.GetTypeName() == "SystemResumedEvent", "SystemResumedEvent type name");
  }

  // 4. Multi-listener dispatch (C++ + C ABI), payload integrity, and Start/Stop lifecycle.
  std::vector<std::string> log;
  int received_level = -99;
  BatteryState received_battery_state = BatteryState::Unknown;
  bool received_power_save = false;
  ThermalState received_thermal = ThermalState::Unknown;
  int suspended_count = 0;
  int resumed_count = 0;

  const size_t base_id = m1.AddListener<PowerEvent>(
      [&](const PowerEvent& ev) { log.push_back("base:" + ev.GetTypeName()); });
  const size_t battery_id =
      m1.AddListener<PowerBatteryChangedEvent>([&](const PowerBatteryChangedEvent& ev) {
        log.push_back("battery");
        received_level = ev.GetBatteryLevel();
        received_battery_state = ev.GetBatteryState();
      });
  const size_t save_id =
      m1.AddListener<PowerSaveModeChangedEvent>([&](const PowerSaveModeChangedEvent& ev) {
        log.push_back("save");
        received_power_save = ev.GetIsPowerSaveMode();
      });
  const size_t thermal_id =
      m1.AddListener<PowerThermalStateChangedEvent>([&](const PowerThermalStateChangedEvent& ev) {
        log.push_back("thermal");
        received_thermal = ev.GetThermalState();
      });
  const size_t suspend_id =
      m1.AddListener<SystemSuspendedEvent>([&](const SystemSuspendedEvent&) {
        log.push_back("suspend");
        ++suspended_count;
      });
  const size_t resume_id =
      m1.AddListener<SystemResumedEvent>([&](const SystemResumedEvent&) {
        log.push_back("resume");
        ++resumed_count;
      });

  struct CListenerState {
    int battery_events = 0;
    int last_level = -99;
    native_battery_state_t last_battery_state = NATIVE_BATTERY_STATE_UNKNOWN;
    int power_save_events = 0;
    bool last_power_save = false;
    int thermal_events = 0;
    native_thermal_state_t last_thermal = NATIVE_THERMAL_STATE_UNKNOWN;
    int suspend_events = 0;
    int resume_events = 0;
  } c_state;

  const native_listener_id_t c_id = native_power_monitor_add_listener(
      [](const native_power_event_t* event, void* user_data) {
        auto* state = static_cast<CListenerState*>(user_data);
        if (!event || !state) {
          return;
        }
        switch (event->type) {
          case NATIVE_POWER_EVENT_TYPE_BATTERY_CHANGED:
            ++state->battery_events;
            state->last_level = event->data.battery_changed.battery_level;
            state->last_battery_state = event->data.battery_changed.battery_state;
            break;
          case NATIVE_POWER_EVENT_TYPE_SAVE_MODE_CHANGED:
            ++state->power_save_events;
            state->last_power_save = event->data.save_mode_changed.is_power_save_mode;
            break;
          case NATIVE_POWER_EVENT_TYPE_THERMAL_STATE_CHANGED:
            ++state->thermal_events;
            state->last_thermal = event->data.thermal_state_changed.thermal_state;
            break;
          case NATIVE_POWER_EVENT_TYPE_SYSTEM_SUSPENDED:
            ++state->suspend_events;
            break;
          case NATIVE_POWER_EVENT_TYPE_SYSTEM_RESUMED:
            ++state->resume_events;
            break;
          default:
            break;
        }
      },
      &c_state, nullptr);
  Check(c_id != NATIVE_INVALID_LISTENER_ID, "C ABI add_listener returns valid id");

  m1.Emit(PowerBatteryChangedEvent(42, BatteryState::Unplugged));
  m1.Emit(PowerSaveModeChangedEvent(true));
  m1.Emit(PowerThermalStateChangedEvent(ThermalState::Critical));
  m1.Emit(SystemSuspendedEvent());
  m1.Emit(SystemResumedEvent());

  Check(received_level == 42 && received_battery_state == BatteryState::Unplugged,
        "C++ PowerBatteryChangedEvent payload delivered");
  Check(received_power_save, "C++ PowerSaveModeChangedEvent payload delivered");
  Check(received_thermal == ThermalState::Critical,
        "C++ PowerThermalStateChangedEvent payload delivered");
  Check(suspended_count == 1 && resumed_count == 1,
        "C++ SystemSuspendedEvent and SystemResumedEvent delivered");

  Check(c_state.battery_events == 1 && c_state.last_level == 42 &&
            c_state.last_battery_state == NATIVE_BATTERY_STATE_UNPLUGGED,
        "C ABI PowerBatteryChangedEvent payload delivered");
  Check(c_state.power_save_events == 1 && c_state.last_power_save,
        "C ABI PowerSaveModeChangedEvent payload delivered");
  Check(c_state.thermal_events == 1 && c_state.last_thermal == NATIVE_THERMAL_STATE_CRITICAL,
        "C ABI PowerThermalStateChangedEvent payload delivered");
  Check(c_state.suspend_events == 1 && c_state.resume_events == 1,
        "C ABI SystemSuspendedEvent and SystemResumedEvent delivered");

  Check(log.size() == 10 && log[0] == "base:PowerBatteryChangedEvent" && log[1] == "battery",
        "Listeners invoked in registration order");

  // 5. Remove all listeners and verify repeated Start/Stop cycles remain clean.
  Check(m1.RemoveListener(base_id), "RemoveListener(base_id)");
  Check(m1.RemoveListener(battery_id), "RemoveListener(battery_id)");
  Check(m1.RemoveListener(save_id), "RemoveListener(save_id)");
  Check(m1.RemoveListener(thermal_id), "RemoveListener(thermal_id)");
  Check(m1.RemoveListener(suspend_id), "RemoveListener(suspend_id)");
  Check(m1.RemoveListener(resume_id), "RemoveListener(resume_id)");
  Check(native_power_monitor_remove_listener(c_id), "C ABI remove_listener");

  log.clear();
  m1.Emit(PowerSaveModeChangedEvent(false));
  Check(log.empty() && c_state.power_save_events == 1,
        "No listeners fire after all listeners removed");

  // Second Start/Stop cycle.
  int second_cycle_hits = 0;
  const size_t cycle2_id =
      m1.AddListener<SystemResumedEvent>([&](const SystemResumedEvent&) { ++second_cycle_hits; });
  m1.Emit(SystemResumedEvent());
  Check(second_cycle_hits == 1, "Second Start/Stop listening cycle delivers events");
  Check(m1.RemoveListener(cycle2_id), "Second cycle listener removed cleanly");

  if (g_failures == 0) {
    std::cout << "power_monitor_test: PASS\n";
  }
  return g_failures == 0 ? 0 : 1;
}
