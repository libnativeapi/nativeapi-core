// Shared unsupported-platform PowerMonitor stub implementation.
#include "../../../power_monitor.h"

namespace nativeapi {

class PowerMonitor::Impl {};

PowerMonitor::PowerMonitor() : pimpl_(std::make_unique<Impl>()) {}

PowerMonitor::~PowerMonitor() {
  ShutdownEmitter();
}

bool PowerMonitor::IsSupported() {
  return false;
}

int PowerMonitor::GetBatteryLevel() const {
  return -1;
}

BatteryState PowerMonitor::GetBatteryState() const {
  return BatteryState::Unknown;
}

bool PowerMonitor::IsPowerSaveMode() const {
  return false;
}

ThermalState PowerMonitor::GetThermalState() const {
  return ThermalState::Unknown;
}

void PowerMonitor::StartEventListening() {}

void PowerMonitor::StopEventListening() {}

}  // namespace nativeapi
