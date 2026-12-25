#include "../../../sensor_manager.h"

namespace nativeapi {

class SensorManager::Impl {};

SensorManager::SensorManager() : pimpl_(std::make_unique<Impl>()) {}

SensorManager::~SensorManager() {
  ShutdownEmitter();
}

SensorManager& SensorManager::GetInstance() {
  static SensorManager instance;
  return instance;
}

bool SensorManager::IsSupported() {
  return false;
}

bool SensorManager::IsSensorAvailable(SensorType /*type*/) const {
  return false;
}

bool SensorManager::StartSensor(SensorType /*type*/, SensorSamplingRate /*rate*/) {
  return false;
}

bool SensorManager::StopSensor(SensorType /*type*/) {
  return false;
}

void SensorManager::StopAllSensors() {}

bool SensorManager::IsSensorActive(SensorType /*type*/) const {
  return false;
}

bool SensorManager::SetProximityScreenOffEnabled(bool /*is_enabled*/) {
  return false;
}

bool SensorManager::IsProximityScreenOffEnabled() const {
  return false;
}

void SensorManager::StartEventListening() {}

void SensorManager::StopEventListening() {}

}  // namespace nativeapi
