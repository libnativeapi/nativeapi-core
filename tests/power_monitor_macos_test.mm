#import <Cocoa/Cocoa.h>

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

void PumpMainLoop(double seconds) {
  [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]];
}

nativeapi::ThermalState ExpectedThermalState() {
  switch ([[NSProcessInfo processInfo] thermalState]) {
    case NSProcessInfoThermalStateNominal:
      return nativeapi::ThermalState::Nominal;
    case NSProcessInfoThermalStateFair:
      return nativeapi::ThermalState::Fair;
    case NSProcessInfoThermalStateSerious:
      return nativeapi::ThermalState::Serious;
    case NSProcessInfoThermalStateCritical:
      return nativeapi::ThermalState::Critical;
    default:
      return nativeapi::ThermalState::Unknown;
  }
}

}  // namespace

int main() {
  @autoreleasepool {
    NSApplication* app = [NSApplication sharedApplication];
    [app setActivationPolicy:NSApplicationActivationPolicyProhibited];

    auto& monitor = nativeapi::PowerMonitor::GetInstance();
    Check(nativeapi::PowerMonitor::IsSupported(), "PowerMonitor::IsSupported() is true on macOS");
    Check(native_power_monitor_is_supported(), "C ABI is_supported is true on macOS");

    // Verify getters match NSProcessInfo.
    Check(monitor.GetThermalState() == ExpectedThermalState(),
          "GetThermalState() matches NSProcessInfo.thermalState");
    if (@available(macOS 12.0, *)) {
      const bool expected_low_power = [[NSProcessInfo processInfo] isLowPowerModeEnabled] == YES;
      Check(monitor.IsPowerSaveMode() == expected_low_power,
            "IsPowerSaveMode() matches NSProcessInfo.lowPowerModeEnabled");
    }

    // Verify NSWorkspace sleep/wake notifications drive SystemSuspendedEvent / SystemResumedEvent.
    std::vector<std::string> events;
    bool all_main_thread = true;

    const size_t susp_id =
        monitor.AddListener<nativeapi::SystemSuspendedEvent>([&](const nativeapi::SystemSuspendedEvent&) {
          if (![NSThread isMainThread]) {
            all_main_thread = false;
          }
          events.push_back("suspended");
        });
    const size_t res_id =
        monitor.AddListener<nativeapi::SystemResumedEvent>([&](const nativeapi::SystemResumedEvent&) {
          if (![NSThread isMainThread]) {
            all_main_thread = false;
          }
          events.push_back("resumed");
        });

    struct CState {
      int suspended = 0;
      int resumed = 0;
      bool on_main = true;
    } c_state;

    const native_listener_id_t c_id = native_power_monitor_add_listener(
        [](const native_power_event_t* event, void* user_data) {
          auto* s = static_cast<CState*>(user_data);
          if (!event || !s) {
            return;
          }
          if (![NSThread isMainThread]) {
            s->on_main = false;
          }
          if (event->type == NATIVE_POWER_EVENT_TYPE_SYSTEM_SUSPENDED) {
            ++s->suspended;
          } else if (event->type == NATIVE_POWER_EVENT_TYPE_SYSTEM_RESUMED) {
            ++s->resumed;
          }
        },
        &c_state, nullptr);
    Check(c_id != NATIVE_INVALID_LISTENER_ID, "C ABI listener registered");

    NSNotificationCenter* ws_center = [[NSWorkspace sharedWorkspace] notificationCenter];
    [ws_center postNotificationName:NSWorkspaceWillSleepNotification object:[NSWorkspace sharedWorkspace]];
    [ws_center postNotificationName:NSWorkspaceDidWakeNotification object:[NSWorkspace sharedWorkspace]];
    PumpMainLoop(0.05);

    Check(events.size() == 2 && events[0] == "suspended" && events[1] == "resumed",
          "NSWorkspace sleep/wake notifications emitted SystemSuspendedEvent and SystemResumedEvent");
    Check(all_main_thread && c_state.on_main, "Sleep/wake events delivered on main thread");
    Check(c_state.suspended == 1 && c_state.resumed == 1,
          "C ABI listener received sleep/wake notifications");

    // Unsubscribe all listeners and verify no further notifications fire.
    events.clear();
    Check(monitor.RemoveListener(susp_id), "Remove suspend listener");
    Check(monitor.RemoveListener(res_id), "Remove resume listener");
    Check(native_power_monitor_remove_listener(c_id), "Remove C ABI listener");

    [ws_center postNotificationName:NSWorkspaceWillSleepNotification object:[NSWorkspace sharedWorkspace]];
    [ws_center postNotificationName:NSWorkspaceDidWakeNotification object:[NSWorkspace sharedWorkspace]];
    PumpMainLoop(0.05);

    Check(events.empty() && c_state.suspended == 1 && c_state.resumed == 1,
          "No notifications received after removing all listeners");
  }

  if (g_failures == 0) {
    std::cout << "power_monitor_macos_test: PASS\n";
  }
  return g_failures == 0 ? 0 : 1;
}
