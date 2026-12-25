#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

namespace detail {
struct BlePeripheralAccess;
}  // namespace detail

/**
 * @brief Power and authorization state of the local Bluetooth LE adapter.
 */
enum class BleAdapterState {
  /** Adapter state has not been determined yet or is transitioning. */
  Unknown,
  /** Bluetooth LE is not supported on this device or platform. */
  Unsupported,
  /** Application lacks required OS Bluetooth permissions. */
  Unauthorized,
  /** Bluetooth hardware radio is currently powered off. */
  PoweredOff,
  /** Bluetooth LE adapter is powered on and ready for scanning and GATT I/O. */
  PoweredOn
};

/**
 * @brief Connection lifecycle state of a remote BlePeripheral.
 */
enum class BleConnectionState {
  /** Peripheral is disconnected. */
  Disconnected,
  /** GATT connection attempt is in progress. */
  Connecting,
  /** Peripheral is connected and ready for GATT discovery and I/O. */
  Connected,
  /** Disconnection is in progress. */
  Disconnecting
};

/**
 * @brief Base class for events emitted by a BlePeripheral.
 */
class BlePeripheralEvent : public Event {
 public:
  std::string GetTypeName() const override { return "BlePeripheralEvent"; }
};

/**
 * @brief Emitted when a BlePeripheral's GATT connection state changes.
 */
class BleConnectionStateChangedEvent : public BlePeripheralEvent {
 public:
  explicit BleConnectionStateChangedEvent(BleConnectionState state) : state_(state) {}

  /** @brief Returns the new GATT connection state. */
  BleConnectionState GetState() const { return state_; }

  std::string GetTypeName() const override { return "BleConnectionStateChangedEvent"; }

 private:
  BleConnectionState state_;
};

/**
 * @brief Emitted when a subscribed GATT characteristic sends a notification or indication.
 */
class BleCharacteristicChangedEvent : public BlePeripheralEvent {
 public:
  BleCharacteristicChangedEvent(std::string service_uuid,
                                std::string characteristic_uuid,
                                std::string value_base64)
      : service_uuid_(std::move(service_uuid)),
        characteristic_uuid_(std::move(characteristic_uuid)),
        value_base64_(std::move(value_base64)) {}

  /** @brief Returns the canonical lowercase 128-bit UUID of the owning GATT service. */
  std::string GetServiceUuid() const { return service_uuid_; }

  /** @brief Returns the canonical lowercase 128-bit UUID of the changed characteristic. */
  std::string GetCharacteristicUuid() const { return characteristic_uuid_; }

  /** @brief Returns the characteristic payload encoded as standard Base64. */
  std::string GetValueBase64() const { return value_base64_; }

  std::string GetTypeName() const override { return "BleCharacteristicChangedEvent"; }

 private:
  std::string service_uuid_;
  std::string characteristic_uuid_;
  std::string value_base64_;
};

/**
 * @brief Remote BLE GATT peripheral handle (IdTypeTag = 58).
 *
 * Obtained from BlePeripheralDiscoveredEvent or BleCentralManager::GetPeripheral().
 * Supports asynchronous GATT connection, service/characteristic discovery,
 * Base64 characteristic reads/writes, and CCCD notification/indication subscriptions.
 *
 * All UUIDs returned by discovery or events are normalized to canonical lowercase
 * 128-bit UUID strings (for example, `"0000180d-0000-1000-8000-00805f9b34fb"`).
 * Input UUIDs accept 16-bit (`"180D"`), 32-bit, or 128-bit forms in any case.
 *
 * @code
 * auto& central = nativeapi::BleCentralManager::GetInstance();
 * central.AddListener<nativeapi::BlePeripheralDiscoveredEvent>(
 *     [](const nativeapi::BlePeripheralDiscoveredEvent& event) {
 *       auto peripheral = event.GetPeripheral();
 *       if (!peripheral) return;
 *       peripheral->Connect([peripheral](bool ok) {
 *         if (ok) {
 *           peripheral->DiscoverServices([](bool discovered,
 *                                           const std::vector<std::string>& uuids) {
 *             (void)discovered;
 *             (void)uuids;
 *           });
 *         }
 *       });
 *     });
 * @endcode
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - CoreBluetooth CBPeripheral GATT client
 * - Windows: ✅ Fully supported - WinRT BluetoothLEDevice and GattDeviceService
 * - Linux: ✅ Fully supported - BlueZ org.bluez D-Bus GATT client API
 * - Android: ✅ Fully supported - BluetoothGatt with per-device FIFO command serialization and automatic MTU negotiation
 * - iOS: ✅ Fully supported - CoreBluetooth CBPeripheral GATT client
 * - OpenHarmony: ✅ Fully supported - @ohos.bluetooth.ble GattClientDevice
 */
class BlePeripheral : public EventEmitter<BlePeripheralEvent> {
 public:
  ~BlePeripheral() override;
  BlePeripheral(const BlePeripheral&) = delete;
  BlePeripheral& operator=(const BlePeripheral&) = delete;
  BlePeripheral(BlePeripheral&&) = delete;
  BlePeripheral& operator=(BlePeripheral&&) = delete;

  /**
   * @brief Returns the platform-stable identifier for this peripheral.
   *
   * On Apple platforms this is the CBPeripheral UUID string; on Android,
   * OpenHarmony, Windows, and Linux this is the Bluetooth device address.
   */
  std::string GetIdentifier() const;

  /**
   * @brief Returns the advertised or GAP device name, or empty string if unavailable.
   */
  std::string GetName() const;

  /**
   * @brief Returns the most recently observed RSSI in dBm, or 0 if unknown.
   */
  int GetRssi() const;

  /**
   * @brief Returns the current GATT connection state of this peripheral.
   */
  BleConnectionState GetConnectionState() const;

  /**
   * @brief Returns the negotiated ATT MTU in bytes (default 23 before negotiation).
   */
  int GetMtu() const;

  /**
   * @brief Asynchronously opens a GATT connection to this peripheral.
   *
   * @param callback Invoked once on the main thread with true on success or false on failure.
   */
  void Connect(std::function<void(bool)> callback);

  /**
   * @brief Closes the active GATT connection and fails any queued GATT operations.
   */
  void Disconnect();

  /**
   * @brief Asynchronously discovers primary GATT services on the connected peripheral.
   *
   * @param callback Invoked once on the main thread with `(success, service_uuids)`.
   */
  void DiscoverServices(std::function<void(bool, const std::vector<std::string>&)> callback);

  /**
   * @brief Asynchronously discovers characteristics belonging to @p service_uuid.
   *
   * @param service_uuid Target GATT service UUID (16-bit, 32-bit, or 128-bit).
   * @param callback Invoked once on the main thread with `(success, characteristic_uuids)`.
   */
  void DiscoverCharacteristics(const std::string& service_uuid,
                               std::function<void(bool, const std::vector<std::string>&)> callback);

  /**
   * @brief Asynchronously reads a GATT characteristic value encoded as Base64.
   *
   * @param service_uuid Owning GATT service UUID.
   * @param characteristic_uuid Target GATT characteristic UUID.
   * @param callback Invoked once on the main thread with `(success, value_base64)`.
   */
  void ReadCharacteristicBase64(const std::string& service_uuid,
                                const std::string& characteristic_uuid,
                                std::function<void(bool, const std::string&)> callback);

  /**
   * @brief Asynchronously writes a Base64-encoded payload to a GATT characteristic.
   *
   * @param service_uuid Owning GATT service UUID.
   * @param characteristic_uuid Target GATT characteristic UUID.
   * @param value_base64 Standard RFC 4648 Base64 payload to decode and transmit.
   * @param with_response true for Write Request (with response); false for Write Command (without response).
   * @param callback Invoked once on the main thread with true if the write succeeded, false otherwise.
   */
  void WriteCharacteristicBase64(const std::string& service_uuid,
                                 const std::string& characteristic_uuid,
                                 const std::string& value_base64,
                                 bool with_response,
                                 std::function<void(bool)> callback);

  /**
   * @brief Enables or disables notifications/indications on a GATT characteristic.
   *
   * When enabled, incoming notifications are delivered as BleCharacteristicChangedEvent
   * on this peripheral.
   *
   * @param service_uuid Owning GATT service UUID.
   * @param characteristic_uuid Target GATT characteristic UUID.
   * @param enabled true to subscribe (CCCD enable), false to unsubscribe.
   * @param callback Invoked once on the main thread with true if subscription updated, false otherwise.
   */
  void SetCharacteristicNotification(const std::string& service_uuid,
                                     const std::string& characteristic_uuid,
                                     bool enabled,
                                     std::function<void(bool)> callback);

 private:
  class Impl;
  explicit BlePeripheral(std::unique_ptr<Impl> impl);
  friend class BleCentralManager;
  friend struct detail::BlePeripheralAccess;
  std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief Base class for events emitted by BleCentralManager.
 */
class BleEvent : public Event {
 public:
  std::string GetTypeName() const override { return "BleEvent"; }
};

/**
 * @brief Emitted when the local Bluetooth LE adapter state changes.
 */
class BleStateChangedEvent : public BleEvent {
 public:
  explicit BleStateChangedEvent(BleAdapterState state) : state_(state) {}

  /** @brief Returns the updated local adapter state. */
  BleAdapterState GetState() const { return state_; }

  std::string GetTypeName() const override { return "BleStateChangedEvent"; }

 private:
  BleAdapterState state_;
};

/**
 * @brief Emitted when a BLE peripheral advertisement is observed during scanning.
 */
class BlePeripheralDiscoveredEvent : public BleEvent {
 public:
  BlePeripheralDiscoveredEvent(std::shared_ptr<BlePeripheral> peripheral,
                               int rssi,
                               std::vector<std::string> advertised_service_uuids)
      : peripheral_(std::move(peripheral)),
        rssi_(rssi),
        service_uuids_(std::move(advertised_service_uuids)) {}

  /** @brief Returns the discovered peripheral handle. */
  std::shared_ptr<BlePeripheral> GetPeripheral() const { return peripheral_; }

  /** @brief Returns the advertisement RSSI in dBm. */
  int GetRssi() const { return rssi_; }

  /** @brief Returns the normalized lowercase 128-bit advertised service UUIDs. */
  std::vector<std::string> GetServiceUuids() const { return service_uuids_; }

  std::string GetTypeName() const override { return "BlePeripheralDiscoveredEvent"; }

 private:
  std::shared_ptr<BlePeripheral> peripheral_;
  int rssi_;
  std::vector<std::string> service_uuids_;
};

/**
 * @brief Process-wide Bluetooth LE Central manager for adapter monitoring and scanning.
 *
 * Wraps the native BLE central stack on each platform (CoreBluetooth on Apple,
 * BluetoothLeScanner on Android, @ohos.bluetooth.ble on OpenHarmony, WinRT
 * BluetoothLEAdvertisementWatcher on Windows, and BlueZ D-Bus on Linux).
 *
 * @code
 * auto& ble = nativeapi::BleCentralManager::GetInstance();
 * if (nativeapi::BleCentralManager::IsSupported() &&
 *     ble.GetState() == nativeapi::BleAdapterState::PoweredOn) {
 *   ble.StartScan({"180D"});
 * }
 * @endcode
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - CoreBluetooth CBCentralManager (requires NSBluetoothAlwaysUsageDescription in app bundles)
 * - Windows: ✅ Fully supported - WinRT BluetoothLEAdvertisementWatcher and BluetoothAdapter
 * - Linux: ✅ Fully supported - BlueZ org.bluez.Adapter1 over system D-Bus
 * - Android: ✅ Fully supported - BluetoothLeScanner (API 31+ BLUETOOTH_SCAN/BLUETOOTH_CONNECT; API <31 ACCESS_FINE_LOCATION)
 * - iOS: ✅ Fully supported - CoreBluetooth CBCentralManager (requires NSBluetoothAlwaysUsageDescription in Info.plist)
 * - OpenHarmony: ✅ Fully supported - @ohos.bluetooth.access and @ohos.bluetooth.ble (requires ohos.permission.ACCESS_BLUETOOTH)
 */
class BleCentralManager : public EventEmitter<BleEvent> {
 public:
  /** @brief Returns the process-wide BleCentralManager singleton. */
  static BleCentralManager& GetInstance();

  /**
   * @brief Checks whether Bluetooth LE Central support is available on this platform.
   * @return true on macOS, iOS, Android, OpenHarmony, Windows, and Linux; false on WASI.
   */
  static bool IsSupported();

  ~BleCentralManager() override;
  BleCentralManager(const BleCentralManager&) = delete;
  BleCentralManager& operator=(const BleCentralManager&) = delete;
  BleCentralManager(BleCentralManager&&) = delete;
  BleCentralManager& operator=(BleCentralManager&&) = delete;

  /** @brief Returns the current local Bluetooth LE adapter state. */
  BleAdapterState GetState() const;

  /**
   * @brief Starts scanning for nearby BLE peripherals.
   *
   * @param service_uuids Optional list of GATT service UUIDs to filter advertisements.
   *        Empty scans for all peripherals.
   * @return true if scanning started (or was queued while adapter initializes);
   *         false if BLE is unsupported, unauthorized, powered off, or scan failed to start.
   */
  bool StartScan(const std::vector<std::string>& service_uuids = {});

  /** @brief Stops an active BLE peripheral scan. */
  void StopScan();

  /** @brief Checks if a BLE peripheral scan is currently active. */
  bool IsScanning() const;

  /**
   * @brief Looks up a known or platform-cached peripheral by identifier.
   *
   * @param identifier Peripheral identifier (UUID on Apple; MAC address on Android/OHOS/Windows/Linux).
   * @return Shared handle to the peripheral, or nullptr if not found.
   */
  std::shared_ptr<BlePeripheral> GetPeripheral(const std::string& identifier) const;

  /**
   * @brief Returns all currently connected BLE peripherals tracked by this manager.
   */
  std::vector<std::shared_ptr<BlePeripheral>> GetConnectedPeripherals() const;

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  BleCentralManager();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
