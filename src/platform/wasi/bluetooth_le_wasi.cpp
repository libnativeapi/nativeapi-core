#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../bluetooth_le.h"
#include "../../bluetooth_le_helpers.h"

namespace nativeapi {

class BlePeripheral::Impl {};
class BleCentralManager::Impl {};

BlePeripheral::BlePeripheral(std::unique_ptr<Impl> impl) : pimpl_(std::move(impl)) {}

BlePeripheral::~BlePeripheral() {
  ShutdownEmitter();
}

std::string BlePeripheral::GetIdentifier() const {
  return {};
}

std::string BlePeripheral::GetName() const {
  return {};
}

int BlePeripheral::GetRssi() const {
  return 0;
}

BleConnectionState BlePeripheral::GetConnectionState() const {
  return BleConnectionState::Disconnected;
}

int BlePeripheral::GetMtu() const {
  return ble_detail::kDefaultBleMtu;
}

void BlePeripheral::Connect(std::function<void(bool)> callback) {
  ble_detail::OnceCallback<bool>(std::move(callback)).InvokeOnMainThread(false);
}

void BlePeripheral::Disconnect() {}

void BlePeripheral::DiscoverServices(
    std::function<void(bool, const std::vector<std::string>&)> callback) {
  ble_detail::OnceCallback<bool, const std::vector<std::string>&>(std::move(callback))
      .InvokeOnMainThread(false, std::vector<std::string>{});
}

void BlePeripheral::DiscoverCharacteristics(
    const std::string& /*service_uuid*/,
    std::function<void(bool, const std::vector<std::string>&)> callback) {
  ble_detail::OnceCallback<bool, const std::vector<std::string>&>(std::move(callback))
      .InvokeOnMainThread(false, std::vector<std::string>{});
}

void BlePeripheral::ReadCharacteristicBase64(
    const std::string& /*service_uuid*/,
    const std::string& /*characteristic_uuid*/,
    std::function<void(bool, const std::string&)> callback) {
  ble_detail::OnceCallback<bool, const std::string&>(std::move(callback))
      .InvokeOnMainThread(false, std::string());
}

void BlePeripheral::WriteCharacteristicBase64(const std::string& /*service_uuid*/,
                                              const std::string& /*characteristic_uuid*/,
                                              const std::string& /*value_base64*/,
                                              bool /*with_response*/,
                                              std::function<void(bool)> callback) {
  ble_detail::OnceCallback<bool>(std::move(callback)).InvokeOnMainThread(false);
}

void BlePeripheral::SetCharacteristicNotification(const std::string& /*service_uuid*/,
                                                  const std::string& /*characteristic_uuid*/,
                                                  bool /*enabled*/,
                                                  std::function<void(bool)> callback) {
  ble_detail::OnceCallback<bool>(std::move(callback)).InvokeOnMainThread(false);
}

BleCentralManager::BleCentralManager() : pimpl_(std::make_unique<Impl>()) {}

BleCentralManager::~BleCentralManager() {
  ShutdownEmitter();
}

BleCentralManager& BleCentralManager::GetInstance() {
  static BleCentralManager instance;
  return instance;
}

bool BleCentralManager::IsSupported() {
  return false;
}

BleAdapterState BleCentralManager::GetState() const {
  return BleAdapterState::Unsupported;
}

bool BleCentralManager::StartScan(const std::vector<std::string>& /*service_uuids*/) {
  return false;
}

void BleCentralManager::StopScan() {}

bool BleCentralManager::IsScanning() const {
  return false;
}

std::shared_ptr<BlePeripheral> BleCentralManager::GetPeripheral(
    const std::string& /*identifier*/) const {
  return nullptr;
}

std::vector<std::shared_ptr<BlePeripheral>> BleCentralManager::GetConnectedPeripherals() const {
  return {};
}

void BleCentralManager::StartEventListening() {}

void BleCentralManager::StopEventListening() {}

}  // namespace nativeapi
