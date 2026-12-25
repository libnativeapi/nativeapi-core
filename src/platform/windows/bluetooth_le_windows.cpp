#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#define _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#endif

// clang-format off
#include <windows.h>
#include <combaseapi.h>
#include <roapi.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Bluetooth.Advertisement.h>
#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Storage.Streams.h>
// clang-format on

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../bluetooth_le.h"
#include "../../bluetooth_le_helpers.h"
#include "../../foundation/log.h"
#include "winrt_wait_windows.h"

namespace nativeapi {
namespace {

using ble_detail::Base64Decode;
using ble_detail::Base64Encode;
using ble_detail::BleGattOperationQueue;
using ble_detail::DeliverOnMainThread;
using ble_detail::FormatBluetoothAddress;
using ble_detail::FormatWindowsGuidToBleUuid;
using ble_detail::kDefaultBleMtu;
using ble_detail::kDefaultGattOpTimeout;
using ble_detail::MatchesBleServiceFilter;
using ble_detail::NormalizeBleUuid;
using ble_detail::NormalizeBleUuidList;
using ble_detail::OnceCallback;
using ble_detail::ParseBluetoothAddress;

using winrt::Windows::Devices::Bluetooth::BluetoothAdapter;
using winrt::Windows::Devices::Bluetooth::BluetoothCacheMode;
using winrt::Windows::Devices::Bluetooth::BluetoothConnectionStatus;
using winrt::Windows::Devices::Bluetooth::BluetoothLEDevice;
using winrt::Windows::Devices::Bluetooth::Advertisement::BluetoothLEAdvertisementReceivedEventArgs;
using winrt::Windows::Devices::Bluetooth::Advertisement::BluetoothLEAdvertisementWatcher;
using winrt::Windows::Devices::Bluetooth::Advertisement::BluetoothLEScanningMode;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattCharacteristic;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattCharacteristicProperties;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::
    GattClientCharacteristicConfigurationDescriptorValue;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattCommunicationStatus;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattDeviceService;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattSession;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattValueChangedEventArgs;
using winrt::Windows::Devices::Bluetooth::GenericAttributeProfile::GattWriteOption;
using winrt::Windows::Devices::Radios::Radio;
using winrt::Windows::Devices::Radios::RadioState;
using winrt::Windows::Foundation::AsyncStatus;
using winrt::Windows::Storage::Streams::DataReader;
using winrt::Windows::Storage::Streams::DataWriter;
using winrt::Windows::Storage::Streams::IBuffer;

void EnsureWinRtMta() {
  static std::once_flag once;
  static CO_MTA_USAGE_COOKIE cookie = nullptr;
  std::call_once(once, [] { (void)CoIncrementMTAUsage(&cookie); });
}

std::string GuidToBleUuid(const winrt::guid& g) {
  return FormatWindowsGuidToBleUuid(g.Data1, g.Data2, g.Data3, g.Data4);
}

BleAdapterState MapRadioState(RadioState state) {
  switch (state) {
    case RadioState::On:
      return BleAdapterState::PoweredOn;
    case RadioState::Off:
      return BleAdapterState::PoweredOff;
    case RadioState::Disabled:
      return BleAdapterState::Unauthorized;
    case RadioState::Unknown:
    default:
      return BleAdapterState::Unknown;
  }
}

std::vector<uint8_t> ReadIBufferBytes(const IBuffer& buffer) {
  std::vector<uint8_t> out;
  if (!buffer) {
    return out;
  }
  const uint32_t len = buffer.Length();
  if (len == 0) {
    return out;
  }
  out.resize(len);
  DataReader reader = DataReader::FromBuffer(buffer);
  reader.ReadBytes(out);
  return out;
}

IBuffer WriteBytesToIBuffer(const std::vector<uint8_t>& bytes) {
  DataWriter writer;
  if (!bytes.empty()) {
    writer.WriteBytes(bytes);
  }
  return writer.DetachBuffer();
}

struct WindowsNotifySub {
  GattCharacteristic characteristic{nullptr};
  winrt::event_token token{};
};

struct WindowsPeripheralState : public std::enable_shared_from_this<WindowsPeripheralState> {
  mutable std::mutex mutex;
  std::weak_ptr<BlePeripheral> weak_owner;

  uint64_t bluetooth_address = 0;
  std::string identifier;
  std::string name;
  int rssi = 0;
  BleConnectionState connection_state = BleConnectionState::Disconnected;
  int mtu = kDefaultBleMtu;

  BluetoothLEDevice device{nullptr};
  winrt::event_token conn_token{};
  GattSession session{nullptr};
  winrt::event_token pdu_token{};

  std::unordered_map<std::string, GattDeviceService> services;
  std::unordered_map<std::string, GattCharacteristic> characteristics;  // key: svc|char
  std::unordered_map<std::string, WindowsNotifySub> notify_subs;

  std::shared_ptr<BleGattOperationQueue> gatt_queue = BleGattOperationQueue::Create(true);

  ~WindowsPeripheralState() { CloseDevice(); }

  void CloseDevice() {
    BluetoothLEDevice dev_to_close{nullptr};
    winrt::event_token dev_tok{};
    GattSession sess_to_close{nullptr};
    winrt::event_token sess_tok{};
    std::unordered_map<std::string, GattDeviceService> svcs_to_close;
    std::unordered_map<std::string, WindowsNotifySub> subs_to_close;
    {
      std::lock_guard<std::mutex> lock(mutex);
      dev_to_close = std::move(device);
      device = nullptr;
      dev_tok = conn_token;
      conn_token = {};
      sess_to_close = std::move(session);
      session = nullptr;
      sess_tok = pdu_token;
      pdu_token = {};
      svcs_to_close.swap(services);
      characteristics.clear();
      subs_to_close.swap(notify_subs);
    }

    try {
      for (auto& kv : subs_to_close) {
        if (kv.second.characteristic && kv.second.token.value != 0) {
          kv.second.characteristic.ValueChanged(kv.second.token);
        }
      }
      for (auto& kv : svcs_to_close) {
        if (kv.second) {
          kv.second.Close();
        }
      }
      if (sess_to_close) {
        if (sess_tok.value != 0) sess_to_close.MaxPduSizeChanged(sess_tok);
        sess_to_close.Close();
      }
      if (dev_to_close) {
        if (dev_tok.value != 0) dev_to_close.ConnectionStatusChanged(dev_tok);
        dev_to_close.Close();
      }
    } catch (...) {
      // Best-effort resource cleanup.
    }
  }

  void EmitConnectionStateAsync(BleConnectionState new_state) {
    std::weak_ptr<WindowsPeripheralState> weak_self = shared_from_this();
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (connection_state == new_state) {
        return;
      }
      connection_state = new_state;
      if (new_state == BleConnectionState::Disconnected) {
        mtu = kDefaultBleMtu;
      }
    }
    DeliverOnMainThread([weak_self, new_state]() {
      auto self = weak_self.lock();
      if (!self) return;
      std::shared_ptr<BlePeripheral> target;
      {
        std::lock_guard<std::mutex> lock(self->mutex);
        target = self->weak_owner.lock();
      }
      if (target) {
        target->Emit(BleConnectionStateChangedEvent(new_state));
      }
    });
  }

  void EmitCharacteristicChangedAsync(std::string service_uuid,
                                      std::string char_uuid,
                                      std::string value_base64) {
    std::weak_ptr<WindowsPeripheralState> weak_self = shared_from_this();
    DeliverOnMainThread([weak_self, service_uuid = std::move(service_uuid),
                         char_uuid = std::move(char_uuid),
                         value_base64 = std::move(value_base64)]() {
      auto self = weak_self.lock();
      if (!self) return;
      std::shared_ptr<BlePeripheral> target;
      {
        std::lock_guard<std::mutex> lock(self->mutex);
        target = self->weak_owner.lock();
      }
      if (target) {
        target->Emit(BleCharacteristicChangedEvent(service_uuid, char_uuid, value_base64));
      }
    });
  }
};

struct WindowsCentralState : public std::enable_shared_from_this<WindowsCentralState> {
  mutable std::mutex mutex;
  BleCentralManager* owner = nullptr;
  std::atomic<BleAdapterState> adapter_state{BleAdapterState::Unknown};
  bool radio_probe_started = false;
  Radio radio{nullptr};
  winrt::event_token radio_token{};

  bool is_scanning = false;
  std::vector<std::string> scan_filter_uuids;
  BluetoothLEAdvertisementWatcher watcher{nullptr};
  winrt::event_token received_token{};
  winrt::event_token stopped_token{};

  std::unordered_map<std::string, std::shared_ptr<BlePeripheral>> peripherals;

  ~WindowsCentralState() {
    StopScanInternal();
    Radio r{nullptr};
    winrt::event_token tok{};
    {
      std::lock_guard<std::mutex> lock(mutex);
      r = std::move(radio);
      radio = nullptr;
      tok = radio_token;
      radio_token = {};
    }
    try {
      if (r && tok.value != 0) {
        r.StateChanged(tok);
      }
    } catch (...) {
    }
  }

  void StopScanInternal() {
    BluetoothLEAdvertisementWatcher w{nullptr};
    winrt::event_token rx{};
    winrt::event_token st{};
    {
      std::lock_guard<std::mutex> lock(mutex);
      is_scanning = false;
      scan_filter_uuids.clear();
      w = std::move(watcher);
      watcher = nullptr;
      rx = received_token;
      received_token = {};
      st = stopped_token;
      stopped_token = {};
    }
    try {
      if (w) {
        if (rx.value != 0) w.Received(rx);
        if (st.value != 0) w.Stopped(st);
        w.Stop();
      }
    } catch (...) {
    }
  }

  void EnsureRadioProbeStarted() {
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (radio_probe_started) {
        return;
      }
      radio_probe_started = true;
    }
    EnsureWinRtMta();
    std::weak_ptr<WindowsCentralState> weak_self = shared_from_this();
    try {
      auto adapter_op = BluetoothAdapter::GetDefaultAsync();
      adapter_op.Completed([weak_self](auto const& op, AsyncStatus status) {
        auto self = weak_self.lock();
        if (!self) return;
        if (status != AsyncStatus::Completed) {
          self->UpdateAdapterState(BleAdapterState::Unsupported);
          return;
        }
        try {
          auto adapter = op.GetResults();
          if (!adapter || !adapter.IsLowEnergySupported()) {
            self->UpdateAdapterState(BleAdapterState::Unsupported);
            return;
          }
          auto radio_op = adapter.GetRadioAsync();
          radio_op.Completed([weak_self](auto const& r_op, AsyncStatus r_status) {
            auto self2 = weak_self.lock();
            if (!self2) return;
            if (r_status != AsyncStatus::Completed) {
              self2->UpdateAdapterState(BleAdapterState::Unknown);
              return;
            }
            try {
              auto r = r_op.GetResults();
              if (!r) {
                self2->UpdateAdapterState(BleAdapterState::Unsupported);
                return;
              }
              const BleAdapterState st = MapRadioState(r.State());
              winrt::event_token tok = r.StateChanged([weak_self](Radio const& sender, auto const&) {
                if (auto s = weak_self.lock()) {
                  s->UpdateAdapterState(MapRadioState(sender.State()));
                }
              });
              {
                std::lock_guard<std::mutex> lock(self2->mutex);
                self2->radio = r;
                self2->radio_token = tok;
              }
              self2->UpdateAdapterState(st);
            } catch (...) {
              self2->UpdateAdapterState(BleAdapterState::Unknown);
            }
          });
        } catch (...) {
          self->UpdateAdapterState(BleAdapterState::Unsupported);
        }
      });
    } catch (...) {
      UpdateAdapterState(BleAdapterState::Unsupported);
    }
  }

  void UpdateAdapterState(BleAdapterState new_state) {
    const BleAdapterState prev = adapter_state.exchange(new_state, std::memory_order_acq_rel);
    if (prev == new_state) {
      return;
    }
    std::weak_ptr<WindowsCentralState> weak_self = shared_from_this();
    DeliverOnMainThread([weak_self, new_state]() {
      auto self = weak_self.lock();
      if (!self) return;
      BleCentralManager* target = nullptr;
      {
        std::lock_guard<std::mutex> lock(self->mutex);
        target = self->owner;
      }
      if (target) {
        target->Emit(BleStateChangedEvent(new_state));
      }
    });
  }

  std::shared_ptr<BlePeripheral> FindOrCreatePeripheral(uint64_t address,
                                                        const std::string& name,
                                                        int rssi);
  void NotifyPeripheralDiscoveredAsync(std::shared_ptr<BlePeripheral> peripheral,
                                       int rssi,
                                       std::vector<std::string> service_uuids);
};

}  // namespace

class BlePeripheral::Impl {
 public:
  explicit Impl(std::shared_ptr<WindowsPeripheralState> state) : state_(std::move(state)) {}
  std::shared_ptr<WindowsPeripheralState> state() const { return state_; }

 private:
  std::shared_ptr<WindowsPeripheralState> state_;
};

namespace detail {
struct BlePeripheralAccess {
  static std::shared_ptr<BlePeripheral> Make(std::shared_ptr<WindowsPeripheralState> pstate) {
    auto impl = std::make_unique<BlePeripheral::Impl>(pstate);
    auto wrapped = std::shared_ptr<BlePeripheral>(new BlePeripheral(std::move(impl)));
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      pstate->weak_owner = wrapped;
    }
    return wrapped;
  }

  static std::shared_ptr<WindowsPeripheralState> StateOf(const BlePeripheral& peripheral) {
    return peripheral.pimpl_ ? peripheral.pimpl_->state() : nullptr;
  }
};
}  // namespace detail

class BleCentralManager::Impl {
 public:
  Impl() : state_(std::make_shared<WindowsCentralState>()) {}
  std::shared_ptr<WindowsCentralState> state() const { return state_; }

 private:
  std::shared_ptr<WindowsCentralState> state_;
};

namespace {

std::shared_ptr<BlePeripheral> WindowsCentralState::FindOrCreatePeripheral(
    uint64_t address,
    const std::string& name,
    int rssi) {
  const std::string id = FormatBluetoothAddress(address);
  std::shared_ptr<BlePeripheral> result;
  {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = peripherals.find(id);
    if (it != peripherals.end()) {
      result = it->second;
    } else {
      auto pstate = std::make_shared<WindowsPeripheralState>();
      pstate->bluetooth_address = address;
      pstate->identifier = id;
      pstate->name = name;
      pstate->rssi = rssi;
      result = detail::BlePeripheralAccess::Make(pstate);
      peripherals[id] = result;
      return result;
    }
  }
  if (result) {
    auto pstate = detail::BlePeripheralAccess::StateOf(*result);
    if (pstate) {
      std::lock_guard<std::mutex> plock(pstate->mutex);
      if (!name.empty()) {
        pstate->name = name;
      }
      if (rssi != 0) {
        pstate->rssi = rssi;
      }
    }
  }
  return result;
}

void WindowsCentralState::NotifyPeripheralDiscoveredAsync(
    std::shared_ptr<BlePeripheral> peripheral,
    int rssi,
    std::vector<std::string> service_uuids) {
  std::weak_ptr<WindowsCentralState> weak_self = shared_from_this();
  DeliverOnMainThread([weak_self, peripheral = std::move(peripheral), rssi,
                       service_uuids = std::move(service_uuids)]() {
    auto self = weak_self.lock();
    if (!self) return;
    BleCentralManager* target = nullptr;
    {
      std::lock_guard<std::mutex> lock(self->mutex);
      target = self->owner;
    }
    if (target) {
      target->Emit(BlePeripheralDiscoveredEvent(peripheral, rssi, service_uuids));
    }
  });
}

}  // namespace

// ---------------------------------------------------------------------------
// BlePeripheral
// ---------------------------------------------------------------------------

BlePeripheral::BlePeripheral(std::unique_ptr<Impl> impl) : pimpl_(std::move(impl)) {}

BlePeripheral::~BlePeripheral() {
  ShutdownEmitter();
  if (!pimpl_) {
    return;
  }
  auto pstate = pimpl_->state();
  if (!pstate) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    pstate->weak_owner.reset();
  }
  pstate->gatt_queue->Shutdown();
  pstate->CloseDevice();
}

std::string BlePeripheral::GetIdentifier() const {
  auto pstate = pimpl_->state();
  std::lock_guard<std::mutex> lock(pstate->mutex);
  return pstate->identifier;
}

std::string BlePeripheral::GetName() const {
  auto pstate = pimpl_->state();
  std::lock_guard<std::mutex> lock(pstate->mutex);
  return pstate->name;
}

int BlePeripheral::GetRssi() const {
  auto pstate = pimpl_->state();
  std::lock_guard<std::mutex> lock(pstate->mutex);
  return pstate->rssi;
}

BleConnectionState BlePeripheral::GetConnectionState() const {
  auto pstate = pimpl_->state();
  std::lock_guard<std::mutex> lock(pstate->mutex);
  return pstate->connection_state;
}

int BlePeripheral::GetMtu() const {
  auto pstate = pimpl_->state();
  std::lock_guard<std::mutex> lock(pstate->mutex);
  return pstate->mtu;
}

void BlePeripheral::Connect(std::function<void(bool)> callback) {
  OnceCallback<bool> once(std::move(callback));
  EnsureWinRtMta();
  auto pstate = pimpl_->state();
  uint64_t address = 0;
  {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    if (pstate->connection_state == BleConnectionState::Connected && pstate->device) {
      once.InvokeOnMainThread(true);
      return;
    }
    address = pstate->bluetooth_address;
  }

  pstate->EmitConnectionStateAsync(BleConnectionState::Connecting);
  std::weak_ptr<WindowsPeripheralState> weak_p = pstate;
  try {
    auto op = BluetoothLEDevice::FromBluetoothAddressAsync(address);
    op.Completed([weak_p, once](auto const& async_op, AsyncStatus status) {
      auto self = weak_p.lock();
      if (!self) {
        once.InvokeOnMainThread(false);
        return;
      }
      if (status != AsyncStatus::Completed) {
        self->EmitConnectionStateAsync(BleConnectionState::Disconnected);
        once.InvokeOnMainThread(false);
        return;
      }
      try {
        auto dev = async_op.GetResults();
        if (!dev) {
          self->EmitConnectionStateAsync(BleConnectionState::Disconnected);
          once.InvokeOnMainThread(false);
          return;
        }
        auto tok = dev.ConnectionStatusChanged(
            [weak_p](BluetoothLEDevice const& sender, auto const&) {
              auto s = weak_p.lock();
              if (!s) return;
              if (sender.ConnectionStatus() == BluetoothConnectionStatus::Disconnected) {
                s->gatt_queue->FailAllAndReset();
                s->EmitConnectionStateAsync(BleConnectionState::Disconnected);
              } else {
                s->EmitConnectionStateAsync(BleConnectionState::Connected);
              }
            });
        {
          std::lock_guard<std::mutex> lock(self->mutex);
          self->device = dev;
          self->conn_token = tok;
          const std::string dev_name = winrt::to_string(dev.Name());
          if (!dev_name.empty()) {
            self->name = dev_name;
          }
        }
        // Trigger GATT service probe to establish the active LE link and acquire GattSession MTU.
        auto svc_op = dev.GetGattServicesAsync(BluetoothCacheMode::Uncached);
        svc_op.Completed([weak_p, dev, once](auto const& s_op, AsyncStatus s_status) {
          auto s = weak_p.lock();
          if (!s) {
            once.InvokeOnMainThread(false);
            return;
          }
          if (s_status != AsyncStatus::Completed) {
            s->CloseDevice();
            s->EmitConnectionStateAsync(BleConnectionState::Disconnected);
            once.InvokeOnMainThread(false);
            return;
          }
          try {
            auto res = s_op.GetResults();
            if (res.Status() != GattCommunicationStatus::Success) {
              s->CloseDevice();
              s->EmitConnectionStateAsync(BleConnectionState::Disconnected);
              once.InvokeOnMainThread(false);
              return;
            }
            {
              std::lock_guard<std::mutex> lock(s->mutex);
              s->services.clear();
              for (auto const& svc : res.Services()) {
                s->services.emplace(GuidToBleUuid(svc.Uuid()), svc);
              }
            }
            // Query GattSession for real negotiated ATT MTU.
            auto sess_op = GattSession::FromDeviceIdAsync(dev.BluetoothDeviceId());
            sess_op.Completed([weak_p](auto const& g_op, AsyncStatus g_status) {
              auto s2 = weak_p.lock();
              if (!s2 || g_status != AsyncStatus::Completed) return;
              try {
                auto sess = g_op.GetResults();
                if (!sess) return;
                const int pdu = static_cast<int>(sess.MaxPduSize());
                auto pdu_tok = sess.MaxPduSizeChanged([weak_p](GattSession const& gs, auto const&) {
                  if (auto s3 = weak_p.lock()) {
                    std::lock_guard<std::mutex> lock(s3->mutex);
                    s3->mtu = static_cast<int>(gs.MaxPduSize());
                  }
                });
                std::lock_guard<std::mutex> lock(s2->mutex);
                if (pdu > 0) {
                  s2->mtu = pdu;
                }
                s2->session = sess;
                s2->pdu_token = pdu_tok;
              } catch (...) {
              }
            });
            s->EmitConnectionStateAsync(BleConnectionState::Connected);
            once.InvokeOnMainThread(true);
          } catch (...) {
            s->CloseDevice();
            s->EmitConnectionStateAsync(BleConnectionState::Disconnected);
            once.InvokeOnMainThread(false);
          }
        });
      } catch (...) {
        self->EmitConnectionStateAsync(BleConnectionState::Disconnected);
        once.InvokeOnMainThread(false);
      }
    });
  } catch (...) {
    pstate->EmitConnectionStateAsync(BleConnectionState::Disconnected);
    once.InvokeOnMainThread(false);
  }
}

void BlePeripheral::Disconnect() {
  auto pstate = pimpl_->state();
  pstate->gatt_queue->FailAllAndReset();
  pstate->CloseDevice();
  pstate->EmitConnectionStateAsync(BleConnectionState::Disconnected);
}

void BlePeripheral::DiscoverServices(
    std::function<void(bool, const std::vector<std::string>&)> callback) {
  OnceCallback<bool, const std::vector<std::string>&> once(std::move(callback));
  auto pstate = pimpl_->state();

  BleGattOperationQueue::Operation op;
  op.tag = "discover_services";
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, once](uint64_t op_id) -> bool {
    BluetoothLEDevice dev{nullptr};
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected || !pstate->device) {
        return false;
      }
      dev = pstate->device;
    }
    try {
      auto svc_op = dev.GetGattServicesAsync(BluetoothCacheMode::Uncached);
      svc_op.Completed([pstate, once, op_id](auto const& async_op, AsyncStatus status) {
        if (status != AsyncStatus::Completed) {
          pstate->gatt_queue->FailById(op_id);
          return;
        }
        try {
          auto res = async_op.GetResults();
          if (res.Status() != GattCommunicationStatus::Success) {
            pstate->gatt_queue->FailById(op_id);
            return;
          }
          std::vector<std::string> uuids;
          {
            std::lock_guard<std::mutex> lock(pstate->mutex);
            for (auto& kv : pstate->services) {
              if (kv.second) kv.second.Close();
            }
            pstate->services.clear();
            pstate->characteristics.clear();
            for (auto const& svc : res.Services()) {
              std::string u = GuidToBleUuid(svc.Uuid());
              pstate->services.emplace(u, svc);
              uuids.push_back(std::move(u));
            }
          }
          uuids = NormalizeBleUuidList(uuids);
          pstate->gatt_queue->Complete(
              op_id, [once, uuids = std::move(uuids)]() { once.InvokeOnMainThread(true, uuids); });
        } catch (...) {
          pstate->gatt_queue->FailById(op_id);
        }
      });
      return true;
    } catch (...) {
      return false;
    }
  };
  op.fail = [once]() { once.InvokeOnMainThread(false, std::vector<std::string>{}); };
  pstate->gatt_queue->Enqueue(std::move(op));
}

void BlePeripheral::DiscoverCharacteristics(
    const std::string& service_uuid,
    std::function<void(bool, const std::vector<std::string>&)> callback) {
  OnceCallback<bool, const std::vector<std::string>&> once(std::move(callback));
  const std::string norm_svc = NormalizeBleUuid(service_uuid);
  if (norm_svc.empty()) {
    once.InvokeOnMainThread(false, std::vector<std::string>{});
    return;
  }

  auto pstate = pimpl_->state();
  BleGattOperationQueue::Operation op;
  op.tag = "discover_characteristics";
  op.match_key = norm_svc;
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, norm_svc, once](uint64_t op_id) -> bool {
    GattDeviceService svc{nullptr};
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected) {
        return false;
      }
      auto it = pstate->services.find(norm_svc);
      if (it == pstate->services.end() || !it->second) {
        return false;
      }
      svc = it->second;
    }
    try {
      auto ch_op = svc.GetCharacteristicsAsync(BluetoothCacheMode::Uncached);
      ch_op.Completed([pstate, norm_svc, once, op_id](auto const& async_op, AsyncStatus status) {
        if (status != AsyncStatus::Completed) {
          pstate->gatt_queue->FailById(op_id);
          return;
        }
        try {
          auto res = async_op.GetResults();
          if (res.Status() != GattCommunicationStatus::Success) {
            pstate->gatt_queue->FailById(op_id);
            return;
          }
          std::vector<std::string> uuids;
          {
            std::lock_guard<std::mutex> lock(pstate->mutex);
            for (auto const& ch : res.Characteristics()) {
              std::string cu = GuidToBleUuid(ch.Uuid());
              pstate->characteristics.insert_or_assign(norm_svc + "|" + cu, ch);
              uuids.push_back(std::move(cu));
            }
          }
          uuids = NormalizeBleUuidList(uuids);
          pstate->gatt_queue->Complete(
              op_id, [once, uuids = std::move(uuids)]() { once.InvokeOnMainThread(true, uuids); });
        } catch (...) {
          pstate->gatt_queue->FailById(op_id);
        }
      });
      return true;
    } catch (...) {
      return false;
    }
  };
  op.fail = [once]() { once.InvokeOnMainThread(false, std::vector<std::string>{}); };
  pstate->gatt_queue->Enqueue(std::move(op));
}

void BlePeripheral::ReadCharacteristicBase64(
    const std::string& service_uuid,
    const std::string& characteristic_uuid,
    std::function<void(bool, const std::string&)> callback) {
  OnceCallback<bool, const std::string&> once(std::move(callback));
  const std::string norm_svc = NormalizeBleUuid(service_uuid);
  const std::string norm_ch = NormalizeBleUuid(characteristic_uuid);
  if (norm_svc.empty() || norm_ch.empty()) {
    once.InvokeOnMainThread(false, std::string());
    return;
  }

  auto pstate = pimpl_->state();
  const std::string key = norm_svc + "|" + norm_ch;
  BleGattOperationQueue::Operation op;
  op.tag = "read";
  op.match_key = key;
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, key, once](uint64_t op_id) -> bool {
    GattCharacteristic ch{nullptr};
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected) {
        return false;
      }
      auto it = pstate->characteristics.find(key);
      if (it == pstate->characteristics.end() || !it->second) {
        return false;
      }
      ch = it->second;
    }
    try {
      auto read_op = ch.ReadValueAsync(BluetoothCacheMode::Uncached);
      read_op.Completed([pstate, once, op_id](auto const& async_op, AsyncStatus status) {
        if (status != AsyncStatus::Completed) {
          pstate->gatt_queue->FailById(op_id);
          return;
        }
        try {
          auto res = async_op.GetResults();
          if (res.Status() != GattCommunicationStatus::Success) {
            pstate->gatt_queue->FailById(op_id);
            return;
          }
          const std::string b64 = Base64Encode(ReadIBufferBytes(res.Value()));
          pstate->gatt_queue->Complete(
              op_id, [once, b64]() { once.InvokeOnMainThread(true, b64); });
        } catch (...) {
          pstate->gatt_queue->FailById(op_id);
        }
      });
      return true;
    } catch (...) {
      return false;
    }
  };
  op.fail = [once]() { once.InvokeOnMainThread(false, std::string()); };
  pstate->gatt_queue->Enqueue(std::move(op));
}

void BlePeripheral::WriteCharacteristicBase64(const std::string& service_uuid,
                                              const std::string& characteristic_uuid,
                                              const std::string& value_base64,
                                              bool with_response,
                                              std::function<void(bool)> callback) {
  OnceCallback<bool> once(std::move(callback));
  const std::string norm_svc = NormalizeBleUuid(service_uuid);
  const std::string norm_ch = NormalizeBleUuid(characteristic_uuid);
  std::vector<uint8_t> decoded;
  if (norm_svc.empty() || norm_ch.empty() || !Base64Decode(value_base64, decoded)) {
    once.InvokeOnMainThread(false);
    return;
  }

  auto pstate = pimpl_->state();
  const std::string key = norm_svc + "|" + norm_ch;
  BleGattOperationQueue::Operation op;
  op.tag = "write";
  op.match_key = key;
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, key, decoded = std::move(decoded), with_response, once](uint64_t op_id) -> bool {
    GattCharacteristic ch{nullptr};
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected) {
        return false;
      }
      auto it = pstate->characteristics.find(key);
      if (it == pstate->characteristics.end() || !it->second) {
        return false;
      }
      ch = it->second;
    }
    try {
      const auto opt = with_response ? GattWriteOption::WriteWithResponse
                                     : GattWriteOption::WriteWithoutResponse;
      auto write_op = ch.WriteValueAsync(WriteBytesToIBuffer(decoded), opt);
      write_op.Completed([pstate, once, op_id](auto const& async_op, AsyncStatus status) {
        if (status != AsyncStatus::Completed) {
          pstate->gatt_queue->FailById(op_id);
          return;
        }
        try {
          const bool ok = (async_op.GetResults() == GattCommunicationStatus::Success);
          pstate->gatt_queue->Complete(op_id, [once, ok]() { once.InvokeOnMainThread(ok); });
        } catch (...) {
          pstate->gatt_queue->FailById(op_id);
        }
      });
      return true;
    } catch (...) {
      return false;
    }
  };
  op.fail = [once]() { once.InvokeOnMainThread(false); };
  pstate->gatt_queue->Enqueue(std::move(op));
}

void BlePeripheral::SetCharacteristicNotification(const std::string& service_uuid,
                                                  const std::string& characteristic_uuid,
                                                  bool enabled,
                                                  std::function<void(bool)> callback) {
  OnceCallback<bool> once(std::move(callback));
  const std::string norm_svc = NormalizeBleUuid(service_uuid);
  const std::string norm_ch = NormalizeBleUuid(characteristic_uuid);
  if (norm_svc.empty() || norm_ch.empty()) {
    once.InvokeOnMainThread(false);
    return;
  }

  auto pstate = pimpl_->state();
  const std::string key = norm_svc + "|" + norm_ch;
  BleGattOperationQueue::Operation op;
  op.tag = "notify";
  op.match_key = key;
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, norm_svc, norm_ch, key, enabled, once](uint64_t op_id) -> bool {
    GattCharacteristic ch{nullptr};
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected) {
        return false;
      }
      auto it = pstate->characteristics.find(key);
      if (it == pstate->characteristics.end() || !it->second) {
        return false;
      }
      ch = it->second;
    }
    try {
      GattClientCharacteristicConfigurationDescriptorValue cccd_val =
          GattClientCharacteristicConfigurationDescriptorValue::None;
      if (enabled) {
        const auto props = ch.CharacteristicProperties();
        if ((props & GattCharacteristicProperties::Notify) != GattCharacteristicProperties::None) {
          cccd_val = GattClientCharacteristicConfigurationDescriptorValue::Notify;
        } else if ((props & GattCharacteristicProperties::Indicate) !=
                   GattCharacteristicProperties::None) {
          cccd_val = GattClientCharacteristicConfigurationDescriptorValue::Indicate;
        } else {
          cccd_val = GattClientCharacteristicConfigurationDescriptorValue::Notify;
        }
      }

      auto cccd_op = ch.WriteClientCharacteristicConfigurationDescriptorAsync(cccd_val);
      std::weak_ptr<WindowsPeripheralState> weak_p = pstate;
      cccd_op.Completed([pstate, weak_p, ch, norm_svc, norm_ch, key, enabled, once, op_id](
                            auto const& async_op, AsyncStatus status) {
        if (status != AsyncStatus::Completed) {
          pstate->gatt_queue->FailById(op_id);
          return;
        }
        try {
          if (async_op.GetResults() != GattCommunicationStatus::Success) {
            pstate->gatt_queue->FailById(op_id);
            return;
          }
          {
            std::lock_guard<std::mutex> lock(pstate->mutex);
            auto it = pstate->notify_subs.find(key);
            if (it != pstate->notify_subs.end()) {
              if (it->second.characteristic && it->second.token.value != 0) {
                it->second.characteristic.ValueChanged(it->second.token);
              }
              pstate->notify_subs.erase(it);
            }
            if (enabled) {
              winrt::event_token tok = ch.ValueChanged(
                  [weak_p, norm_svc, norm_ch](GattCharacteristic const&,
                                              GattValueChangedEventArgs const& args) {
                    auto s = weak_p.lock();
                    if (!s) return;
                    const std::string b64 = Base64Encode(ReadIBufferBytes(args.CharacteristicValue()));
                    s->EmitCharacteristicChangedAsync(norm_svc, norm_ch, b64);
                  });
              pstate->notify_subs.emplace(key, WindowsNotifySub{ch, tok});
            }
          }
          pstate->gatt_queue->Complete(op_id, [once]() { once.InvokeOnMainThread(true); });
        } catch (...) {
          pstate->gatt_queue->FailById(op_id);
        }
      });
      return true;
    } catch (...) {
      return false;
    }
  };
  op.fail = [once]() { once.InvokeOnMainThread(false); };
  pstate->gatt_queue->Enqueue(std::move(op));
}

// ---------------------------------------------------------------------------
// BleCentralManager
// ---------------------------------------------------------------------------

BleCentralManager::BleCentralManager() : pimpl_(std::make_unique<Impl>()) {
  std::lock_guard<std::mutex> lock(pimpl_->state()->mutex);
  pimpl_->state()->owner = this;
}

BleCentralManager::~BleCentralManager() {
  ShutdownEmitter();
  if (!pimpl_) {
    return;
  }
  auto state = pimpl_->state();
  if (state) {
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->owner = nullptr;
    }
    state->StopScanInternal();
  }
}

BleCentralManager& BleCentralManager::GetInstance() {
  static BleCentralManager instance;
  return instance;
}

bool BleCentralManager::IsSupported() {
  return true;
}

BleAdapterState BleCentralManager::GetState() const {
  auto state = pimpl_->state();
  state->EnsureRadioProbeStarted();
  return state->adapter_state.load(std::memory_order_acquire);
}

bool BleCentralManager::StartScan(const std::vector<std::string>& service_uuids) {
  EnsureWinRtMta();
  std::vector<std::string> normalized = NormalizeBleUuidList(service_uuids);
  if (!service_uuids.empty() && normalized.empty()) {
    return false;
  }

  auto state = pimpl_->state();
  state->EnsureRadioProbeStarted();
  state->StopScanInternal();

  try {
    BluetoothLEAdvertisementWatcher watcher;
    watcher.ScanningMode(BluetoothLEScanningMode::Active);
    std::weak_ptr<WindowsCentralState> weak_self = state;

    auto rx_tok = watcher.Received(
        [weak_self](BluetoothLEAdvertisementWatcher const&,
                    BluetoothLEAdvertisementReceivedEventArgs const& args) {
          auto s = weak_self.lock();
          if (!s) return;
          try {
            std::vector<std::string> adv_uuids;
            for (auto const& g : args.Advertisement().ServiceUuids()) {
              adv_uuids.push_back(GuidToBleUuid(g));
            }
            adv_uuids = NormalizeBleUuidList(adv_uuids);

            std::vector<std::string> filter;
            {
              std::lock_guard<std::mutex> lock(s->mutex);
              filter = s->scan_filter_uuids;
            }
            if (!MatchesBleServiceFilter(filter, adv_uuids)) {
              return;
            }

            const std::string local_name = winrt::to_string(args.Advertisement().LocalName());
            const int rssi = static_cast<int>(args.RawSignalStrengthInDBm());
            auto peripheral =
                s->FindOrCreatePeripheral(args.BluetoothAddress(), local_name, rssi);
            if (peripheral) {
              s->NotifyPeripheralDiscoveredAsync(std::move(peripheral), rssi, std::move(adv_uuids));
            }
          } catch (...) {
          }
        });

    auto st_tok = watcher.Stopped([weak_self](BluetoothLEAdvertisementWatcher const&, auto const&) {
      if (auto s = weak_self.lock()) {
        std::lock_guard<std::mutex> lock(s->mutex);
        s->is_scanning = false;
      }
    });

    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->watcher = watcher;
      state->received_token = rx_tok;
      state->stopped_token = st_tok;
      state->scan_filter_uuids = std::move(normalized);
      state->is_scanning = true;
    }

    watcher.Start();
    return true;
  } catch (const winrt::hresult_error& e) {
    NATIVEAPI_LOG_WARN("BleCentralManager",
                       "Windows StartScan failed: " << winrt::to_string(e.message()));
    state->StopScanInternal();
    return false;
  } catch (...) {
    state->StopScanInternal();
    return false;
  }
}

void BleCentralManager::StopScan() {
  pimpl_->state()->StopScanInternal();
}

bool BleCentralManager::IsScanning() const {
  auto state = pimpl_->state();
  std::lock_guard<std::mutex> lock(state->mutex);
  return state->is_scanning;
}

std::shared_ptr<BlePeripheral> BleCentralManager::GetPeripheral(
    const std::string& identifier) const {
  uint64_t parsed = 0;
  if (!ParseBluetoothAddress(identifier, parsed)) {
    return nullptr;
  }
  const std::string id = FormatBluetoothAddress(parsed);
  auto state = pimpl_->state();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    auto it = state->peripherals.find(id);
    if (it != state->peripherals.end()) {
      return it->second;
    }
  }
  return state->FindOrCreatePeripheral(parsed, "", 0);
}

std::vector<std::shared_ptr<BlePeripheral>> BleCentralManager::GetConnectedPeripherals() const {
  auto state = pimpl_->state();
  std::vector<std::shared_ptr<BlePeripheral>> all;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    all.reserve(state->peripherals.size());
    for (const auto& entry : state->peripherals) {
      if (entry.second) {
        all.push_back(entry.second);
      }
    }
  }
  std::vector<std::shared_ptr<BlePeripheral>> connected;
  for (auto& peripheral : all) {
    if (peripheral->GetConnectionState() == BleConnectionState::Connected) {
      connected.push_back(std::move(peripheral));
    }
  }
  return connected;
}

void BleCentralManager::StartEventListening() {
  pimpl_->state()->EnsureRadioProbeStarted();
}

void BleCentralManager::StopEventListening() {}

}  // namespace nativeapi
