#include <napi/native_api.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../bluetooth_le.h"
#include "../../bluetooth_le_helpers.h"
#include "../../foundation/log.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace nativeapi {
namespace {

using ble_detail::Base64Decode;
using ble_detail::Base64Encode;
using ble_detail::BleGattOperationQueue;
using ble_detail::DeliverOnMainThread;
using ble_detail::kDefaultBleMtu;
using ble_detail::kDefaultGattOpTimeout;
using ble_detail::kPreferredBleMtu;
using ble_detail::NormalizeBleUuid;
using ble_detail::NormalizeBleUuidList;
using ble_detail::OnceCallback;

constexpr int32_t kOhosBtStateOff = 0;
constexpr int32_t kOhosBtStateOn = 2;
constexpr int32_t kOhosBtStateBleOn = 5;

constexpr int32_t kOhosConnDisconnected = 0;
constexpr int32_t kOhosConnConnecting = 1;
constexpr int32_t kOhosConnConnected = 2;
constexpr int32_t kOhosConnDisconnecting = 3;

constexpr int32_t kOhosGattWriteWithResponse = 1;
constexpr int32_t kOhosGattWriteNoResponse = 2;

std::string UppercaseDeviceId(std::string id) {
  for (char& c : id) {
    if (c >= 'a' && c <= 'f') {
      c = static_cast<char>(c - 'a' + 'A');
    }
  }
  return id;
}

BleAdapterState MapOhosBluetoothState(int32_t state) {
  switch (state) {
    case kOhosBtStateOff:
      return BleAdapterState::PoweredOff;
    case kOhosBtStateOn:
    case kOhosBtStateBleOn:
      return BleAdapterState::PoweredOn;
    default:
      return BleAdapterState::Unknown;
  }
}

BleConnectionState MapOhosConnectionState(int32_t state) {
  switch (state) {
    case kOhosConnConnecting:
      return BleConnectionState::Connecting;
    case kOhosConnConnected:
      return BleConnectionState::Connected;
    case kOhosConnDisconnecting:
      return BleConnectionState::Disconnecting;
    case kOhosConnDisconnected:
    default:
      return BleConnectionState::Disconnected;
  }
}

bool SetNamedValue(napi_env env, napi_value obj, const char* key, napi_value val) {
  if (!obj || !val || napi_set_named_property(env, obj, key, val) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  return true;
}

bool SetNamedString(napi_env env, napi_value obj, const char* key, const std::string& value) {
  return SetNamedValue(env, obj, key, ohos::js::CreateString(env, value));
}

napi_value CreateArrayBufferFromBytes(napi_env env, const std::vector<uint8_t>& bytes) {
  void* data = nullptr;
  napi_value ab = nullptr;
  if (napi_create_arraybuffer(env, bytes.size(), &data, &ab) != napi_ok || !ab) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  if (!bytes.empty() && data) {
    std::memcpy(data, bytes.data(), bytes.size());
  }
  return ab;
}

std::vector<uint8_t> ExtractArrayBufferBytes(napi_env env, napi_value value) {
  std::vector<uint8_t> out;
  if (!env || !value) {
    return out;
  }
  bool is_ab = false;
  if (napi_is_arraybuffer(env, value, &is_ab) != napi_ok || !is_ab) {
    ohos::js::ClearException(env);
    return out;
  }
  void* data = nullptr;
  size_t length = 0;
  if (napi_get_arraybuffer_info(env, value, &data, &length) != napi_ok || !data || length == 0) {
    ohos::js::ClearException(env);
    return out;
  }
  const auto* bytes = static_cast<const uint8_t*>(data);
  out.assign(bytes, bytes + length);
  return out;
}

napi_value BuildBleCharacteristicObject(napi_env env,
                                        const std::string& service_uuid,
                                        const std::string& char_uuid,
                                        const std::vector<uint8_t>& value) {
  napi_value obj = nullptr;
  if (napi_create_object(env, &obj) != napi_ok || !obj) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  napi_value descriptors = nullptr;
  if (napi_create_array_with_length(env, 0, &descriptors) != napi_ok || !descriptors) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  napi_value ab = CreateArrayBufferFromBytes(env, value);
  if (!ab || !SetNamedString(env, obj, "serviceUuid", service_uuid) ||
      !SetNamedString(env, obj, "characteristicUuid", char_uuid) ||
      !SetNamedValue(env, obj, "characteristicValue", ab) ||
      !SetNamedValue(env, obj, "descriptors", descriptors)) {
    return nullptr;
  }
  return obj;
}

template <typename T>
struct WeakBox {
  std::weak_ptr<T> weak;
};

template <typename T>
void FinalizeWeakBox(napi_env, void* finalize_data, void*) {
  delete static_cast<WeakBox<T>*>(finalize_data);
}

template <typename T>
napi_value CreateBoundJsCallback(napi_env env,
                                 const char* name,
                                 napi_callback cb,
                                 const std::shared_ptr<T>& state) {
  auto* box = new WeakBox<T>{state};
  napi_value fn = nullptr;
  if (napi_create_function(env, name, NAPI_AUTO_LENGTH, cb, box, &fn) != napi_ok || !fn) {
    delete box;
    ohos::js::ClearException(env);
    return nullptr;
  }
  if (napi_add_finalizer(env, fn, box, FinalizeWeakBox<T>, nullptr, nullptr) != napi_ok) {
    ohos::js::ClearException(env);
    // Keep box owned safely by JS function fallback only if add_finalizer fails; in practice
    // N-API supports finalizers on functions.
  }
  return fn;
}

struct OhosPeripheralState : public std::enable_shared_from_this<OhosPeripheralState> {
  mutable std::mutex mutex;
  std::weak_ptr<BlePeripheral> weak_owner;

  std::string identifier;
  std::string name;
  int rssi = 0;
  BleConnectionState connection_state = BleConnectionState::Disconnected;
  int mtu = kDefaultBleMtu;

  // Map normalized service UUID -> list of normalized characteristic UUIDs from getServices().
  std::unordered_map<std::string, std::vector<std::string>> cached_services;

  // N-API references owned on the UI thread for the current environment generation.
  uint64_t env_generation = 0;
  uint64_t cleanup_token = 0;
  napi_ref client_ref = nullptr;
  napi_ref conn_cb_ref = nullptr;
  napi_ref mtu_cb_ref = nullptr;
  napi_ref char_cb_ref = nullptr;

  std::shared_ptr<BleGattOperationQueue> gatt_queue = BleGattOperationQueue::Create(true);
  std::vector<OnceCallback<bool>> pending_connect_callbacks;

  void ReleaseNapiRefsOnUiThread(napi_env env) {
    uint64_t expected_gen = 0;
    napi_ref c_ref = nullptr;
    napi_ref conn_ref = nullptr;
    napi_ref mtu_ref = nullptr;
    napi_ref ch_ref = nullptr;
    {
      std::lock_guard<std::mutex> lock(mutex);
      expected_gen = env_generation;
      c_ref = client_ref;
      client_ref = nullptr;
      conn_ref = conn_cb_ref;
      conn_cb_ref = nullptr;
      mtu_ref = mtu_cb_ref;
      mtu_cb_ref = nullptr;
      ch_ref = char_cb_ref;
      char_cb_ref = nullptr;
      env_generation = 0;
    }
    if (!env || expected_gen == 0 || ohos::EnvironmentGeneration() != expected_gen) {
      return;
    }
    if (c_ref) {
      napi_value client = nullptr;
      if (napi_get_reference_value(env, c_ref, &client) == napi_ok && client) {
        napi_value ignored = nullptr;
        if (conn_ref) {
          napi_value cb = nullptr;
          if (napi_get_reference_value(env, conn_ref, &cb) == napi_ok && cb) {
            ohos::js::Call(env, client, "off",
                           {ohos::js::CreateString(env, "BLEConnectionStateChange"), cb}, ignored);
          }
        }
        if (mtu_ref) {
          napi_value cb = nullptr;
          if (napi_get_reference_value(env, mtu_ref, &cb) == napi_ok && cb) {
            ohos::js::Call(env, client, "off",
                           {ohos::js::CreateString(env, "BLEMtuChange"), cb}, ignored);
          }
        }
        if (ch_ref) {
          napi_value cb = nullptr;
          if (napi_get_reference_value(env, ch_ref, &cb) == napi_ok && cb) {
            ohos::js::Call(env, client, "off",
                           {ohos::js::CreateString(env, "BLECharacteristicChange"), cb}, ignored);
          }
        }
        ohos::js::Call(env, client, "close", {}, ignored);
      }
      napi_delete_reference(env, c_ref);
    }
    if (conn_ref) napi_delete_reference(env, conn_ref);
    if (mtu_ref) napi_delete_reference(env, mtu_ref);
    if (ch_ref) napi_delete_reference(env, ch_ref);
    ohos::js::ClearException(env);
  }

  void EmitConnectionStateAsync(BleConnectionState new_state) {
    std::weak_ptr<OhosPeripheralState> weak_self = shared_from_this();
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
    std::weak_ptr<OhosPeripheralState> weak_self = shared_from_this();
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

  void ResolveConnectCallbacks(bool ok) {
    std::vector<OnceCallback<bool>> cbs;
    {
      std::lock_guard<std::mutex> lock(mutex);
      cbs.swap(pending_connect_callbacks);
    }
    for (auto& cb : cbs) {
      cb.InvokeOnMainThread(ok);
    }
  }
};

struct OhosCentralState : public std::enable_shared_from_this<OhosCentralState> {
  mutable std::mutex mutex;
  BleCentralManager* owner = nullptr;
  bool is_scanning = false;
  uint64_t env_generation = 0;
  uint64_t cleanup_token = 0;
  napi_ref state_cb_ref = nullptr;
  napi_ref scan_cb_ref = nullptr;
  std::unordered_map<std::string, std::shared_ptr<BlePeripheral>> peripherals;

  void EnsureCleanupRegistered(uint64_t gen) {
    if (gen == 0) {
      return;
    }
    uint64_t stale_token = 0;
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (cleanup_token != 0 && env_generation == gen) {
        return;
      }
      stale_token = cleanup_token;
      cleanup_token = 0;
      if (env_generation != gen) {
        state_cb_ref = nullptr;
        scan_cb_ref = nullptr;
        is_scanning = false;
      }
      env_generation = gen;
    }
    if (stale_token != 0) {
      ohos::RemoveEnvironmentCleanup(stale_token);
    }
    std::weak_ptr<OhosCentralState> weak_s = shared_from_this();
    const uint64_t tok = ohos::AddEnvironmentCleanup(gen, [weak_s]() {
      if (auto s = weak_s.lock()) {
        std::lock_guard<std::mutex> lock(s->mutex);
        s->state_cb_ref = nullptr;
        s->scan_cb_ref = nullptr;
        s->env_generation = 0;
        s->cleanup_token = 0;
        s->is_scanning = false;
      }
    });
    std::lock_guard<std::mutex> lock(mutex);
    if (env_generation == gen) {
      cleanup_token = tok;
    } else if (tok != 0) {
      ohos::RemoveEnvironmentCleanup(tok);
    }
  }

  std::shared_ptr<BlePeripheral> FindOrCreatePeripheral(const std::string& device_id,
                                                        const std::string& name,
                                                        int rssi);
  void NotifyAdapterStateAsync(BleAdapterState state);
  void NotifyPeripheralDiscoveredAsync(std::shared_ptr<BlePeripheral> peripheral,
                                       int rssi,
                                       std::vector<std::string> service_uuids);
};

}  // namespace

class BlePeripheral::Impl {
 public:
  explicit Impl(std::shared_ptr<OhosPeripheralState> state) : state_(std::move(state)) {}
  std::shared_ptr<OhosPeripheralState> state() const { return state_; }

 private:
  std::shared_ptr<OhosPeripheralState> state_;
};

namespace detail {
struct BlePeripheralAccess {
  static std::shared_ptr<BlePeripheral> Make(std::shared_ptr<OhosPeripheralState> pstate) {
    auto impl = std::make_unique<BlePeripheral::Impl>(pstate);
    auto wrapped = std::shared_ptr<BlePeripheral>(new BlePeripheral(std::move(impl)));
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      pstate->weak_owner = wrapped;
    }
    return wrapped;
  }

  static std::shared_ptr<OhosPeripheralState> StateOf(const BlePeripheral& peripheral) {
    return peripheral.pimpl_ ? peripheral.pimpl_->state() : nullptr;
  }
};
}  // namespace detail

class BleCentralManager::Impl {
 public:
  Impl() : state_(std::make_shared<OhosCentralState>()) {}
  std::shared_ptr<OhosCentralState> state() const { return state_; }

 private:
  std::shared_ptr<OhosCentralState> state_;
};

namespace {

std::shared_ptr<BlePeripheral> OhosCentralState::FindOrCreatePeripheral(
    const std::string& raw_device_id,
    const std::string& name,
    int rssi) {
  const std::string id = UppercaseDeviceId(ble_detail::TrimAscii(raw_device_id));
  if (id.empty()) {
    return nullptr;
  }
  std::shared_ptr<BlePeripheral> result;
  {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = peripherals.find(id);
    if (it != peripherals.end()) {
      result = it->second;
    } else {
      auto pstate = std::make_shared<OhosPeripheralState>();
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

void OhosCentralState::NotifyAdapterStateAsync(BleAdapterState new_state) {
  std::weak_ptr<OhosCentralState> weak_self = shared_from_this();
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

void OhosCentralState::NotifyPeripheralDiscoveredAsync(
    std::shared_ptr<BlePeripheral> peripheral,
    int rssi,
    std::vector<std::string> service_uuids) {
  std::weak_ptr<OhosCentralState> weak_self = shared_from_this();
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

// ---------------------------------------------------------------------------
// N-API event callbacks
// ---------------------------------------------------------------------------

napi_value OnOhosAdapterStateChange(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value argv[1] = {nullptr};
  void* data = nullptr;
  if (napi_get_cb_info(env, info, &argc, argv, nullptr, &data) != napi_ok || !data || argc < 1) {
    return nullptr;
  }
  auto state = static_cast<WeakBox<OhosCentralState>*>(data)->weak.lock();
  if (!state) return nullptr;

  int32_t bt_state = -1;
  if (napi_get_value_int32(env, argv[0], &bt_state) != napi_ok) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  state->NotifyAdapterStateAsync(MapOhosBluetoothState(bt_state));
  return nullptr;
}

napi_value OnOhosBleDeviceFind(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value argv[1] = {nullptr};
  void* data = nullptr;
  if (napi_get_cb_info(env, info, &argc, argv, nullptr, &data) != napi_ok || !data || argc < 1) {
    return nullptr;
  }
  auto state = static_cast<WeakBox<OhosCentralState>*>(data)->weak.lock();
  if (!state) return nullptr;

  bool is_array = false;
  if (napi_is_array(env, argv[0], &is_array) != napi_ok || !is_array) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  uint32_t len = 0;
  if (napi_get_array_length(env, argv[0], &len) != napi_ok) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  for (uint32_t i = 0; i < len; ++i) {
    napi_value item = nullptr;
    if (napi_get_element(env, argv[0], i, &item) != napi_ok || !item) {
      ohos::js::ClearException(env);
      continue;
    }
    const std::string device_id = ohos::js::StringProperty(env, item, "deviceId");
    const std::string device_name = ohos::js::StringProperty(env, item, "deviceName");
    int32_t rssi = 0;
    ohos::js::Int32Property(env, item, "rssi", rssi);

    std::vector<std::string> service_uuids;
    napi_value uuids_val = nullptr;
    if (ohos::js::Property(env, item, "serviceUuids", uuids_val) && uuids_val) {
      bool uuids_arr = false;
      if (napi_is_array(env, uuids_val, &uuids_arr) == napi_ok && uuids_arr) {
        uint32_t ulen = 0;
        if (napi_get_array_length(env, uuids_val, &ulen) == napi_ok) {
          for (uint32_t j = 0; j < ulen; ++j) {
            napi_value u = nullptr;
            if (napi_get_element(env, uuids_val, j, &u) == napi_ok && u) {
              std::string s = ohos::js::String(env, u);
              if (!s.empty()) service_uuids.push_back(std::move(s));
            }
          }
        }
      }
      ohos::js::ClearException(env);
    }
    service_uuids = NormalizeBleUuidList(service_uuids);

    auto peripheral = state->FindOrCreatePeripheral(device_id, device_name, static_cast<int>(rssi));
    if (peripheral) {
      state->NotifyPeripheralDiscoveredAsync(std::move(peripheral), static_cast<int>(rssi),
                                             std::move(service_uuids));
    }
  }
  return nullptr;
}

napi_value OnOhosConnectionStateChange(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value argv[1] = {nullptr};
  void* data = nullptr;
  if (napi_get_cb_info(env, info, &argc, argv, nullptr, &data) != napi_ok || !data || argc < 1) {
    return nullptr;
  }
  auto pstate = static_cast<WeakBox<OhosPeripheralState>*>(data)->weak.lock();
  if (!pstate) return nullptr;

  int32_t raw_state = kOhosConnDisconnected;
  if (!ohos::js::Int32Property(env, argv[0], "state", raw_state)) {
    return nullptr;
  }
  const BleConnectionState mapped = MapOhosConnectionState(raw_state);
  if (mapped == BleConnectionState::Connected) {
    pstate->EmitConnectionStateAsync(BleConnectionState::Connected);
    pstate->ResolveConnectCallbacks(true);
    // Negotiate MTU 517 best-effort on connect.
    napi_ref c_ref = nullptr;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      c_ref = pstate->client_ref;
    }
    if (c_ref) {
      napi_value client = nullptr;
      if (napi_get_reference_value(env, c_ref, &client) == napi_ok && client) {
        napi_value ignored = nullptr;
        ohos::js::Call(env, client, "setBLEMtuSize", {ohos::js::Number(env, kPreferredBleMtu)},
                       ignored);
      }
    }
  } else if (mapped == BleConnectionState::Disconnected) {
    pstate->gatt_queue->FailAllAndReset();
    pstate->EmitConnectionStateAsync(BleConnectionState::Disconnected);
    pstate->ResolveConnectCallbacks(false);
  } else {
    pstate->EmitConnectionStateAsync(mapped);
  }
  return nullptr;
}

napi_value OnOhosMtuChange(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value argv[1] = {nullptr};
  void* data = nullptr;
  if (napi_get_cb_info(env, info, &argc, argv, nullptr, &data) != napi_ok || !data || argc < 1) {
    return nullptr;
  }
  auto pstate = static_cast<WeakBox<OhosPeripheralState>*>(data)->weak.lock();
  if (!pstate) return nullptr;

  int32_t mtu = 0;
  if (napi_get_value_int32(env, argv[0], &mtu) == napi_ok && mtu > 0) {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    pstate->mtu = static_cast<int>(mtu);
  } else {
    ohos::js::ClearException(env);
  }
  return nullptr;
}

napi_value OnOhosCharacteristicChange(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value argv[1] = {nullptr};
  void* data = nullptr;
  if (napi_get_cb_info(env, info, &argc, argv, nullptr, &data) != napi_ok || !data || argc < 1) {
    return nullptr;
  }
  auto pstate = static_cast<WeakBox<OhosPeripheralState>*>(data)->weak.lock();
  if (!pstate) return nullptr;

  const std::string svc_uuid =
      NormalizeBleUuid(ohos::js::StringProperty(env, argv[0], "serviceUuid"));
  const std::string ch_uuid =
      NormalizeBleUuid(ohos::js::StringProperty(env, argv[0], "characteristicUuid"));
  napi_value val_prop = nullptr;
  std::string b64;
  if (ohos::js::Property(env, argv[0], "characteristicValue", val_prop) && val_prop) {
    auto bytes = ExtractArrayBufferBytes(env, val_prop);
    b64 = Base64Encode(bytes);
  }
  pstate->EmitCharacteristicChangedAsync(svc_uuid, ch_uuid, std::move(b64));
  return nullptr;
}

bool EnsureOhosGattClient(napi_env env,
                          const std::shared_ptr<OhosPeripheralState>& pstate,
                          napi_value& out_client) {
  out_client = nullptr;
  const uint64_t gen = ohos::EnvironmentGeneration();
  if (gen == 0) {
    return false;
  }

  {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    if (pstate->client_ref && pstate->env_generation == gen) {
      if (napi_get_reference_value(env, pstate->client_ref, &out_client) == napi_ok && out_client) {
        return true;
      }
      ohos::js::ClearException(env);
    }
  }

  napi_value ble_mod = nullptr;
  if (!ohos::js::Module(env, "@ohos.bluetooth.ble", ble_mod) || !ble_mod) {
    return false;
  }

  std::string device_id;
  {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    device_id = pstate->identifier;
  }

  napi_value client = nullptr;
  if (!ohos::js::Call(env, ble_mod, "createGattClientDevice",
                      {ohos::js::CreateString(env, device_id)}, client) ||
      !client) {
    return false;
  }

  napi_value conn_cb =
      CreateBoundJsCallback(env, "onBleConnChange", OnOhosConnectionStateChange, pstate);
  napi_value mtu_cb = CreateBoundJsCallback(env, "onBleMtuChange", OnOhosMtuChange, pstate);
  napi_value char_cb =
      CreateBoundJsCallback(env, "onBleCharChange", OnOhosCharacteristicChange, pstate);
  if (!conn_cb || !mtu_cb || !char_cb) {
    return false;
  }

  napi_value ignored = nullptr;
  ohos::js::Call(env, client, "on",
                 {ohos::js::CreateString(env, "BLEConnectionStateChange"), conn_cb}, ignored);
  ohos::js::Call(env, client, "on", {ohos::js::CreateString(env, "BLEMtuChange"), mtu_cb}, ignored);
  ohos::js::Call(env, client, "on",
                 {ohos::js::CreateString(env, "BLECharacteristicChange"), char_cb}, ignored);

  napi_ref c_ref = nullptr;
  napi_ref conn_ref = nullptr;
  napi_ref mtu_ref = nullptr;
  napi_ref ch_ref = nullptr;
  if (napi_create_reference(env, client, 1, &c_ref) != napi_ok ||
      napi_create_reference(env, conn_cb, 1, &conn_ref) != napi_ok ||
      napi_create_reference(env, mtu_cb, 1, &mtu_ref) != napi_ok ||
      napi_create_reference(env, char_cb, 1, &ch_ref) != napi_ok) {
    if (c_ref) napi_delete_reference(env, c_ref);
    if (conn_ref) napi_delete_reference(env, conn_ref);
    if (mtu_ref) napi_delete_reference(env, mtu_ref);
    if (ch_ref) napi_delete_reference(env, ch_ref);
    ohos::js::ClearException(env);
    return false;
  }

  std::weak_ptr<OhosPeripheralState> weak_p = pstate;
  const uint64_t tok = ohos::AddEnvironmentCleanup(gen, [weak_p]() {
    if (auto s = weak_p.lock()) {
      s->gatt_queue->FailAllAndReset();
      s->ResolveConnectCallbacks(false);
      std::lock_guard<std::mutex> lock(s->mutex);
      // Environment is tearing down; references are invalidated by runtime.
      s->client_ref = nullptr;
      s->conn_cb_ref = nullptr;
      s->mtu_cb_ref = nullptr;
      s->char_cb_ref = nullptr;
      s->env_generation = 0;
      s->cleanup_token = 0;
    }
  });

  {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    pstate->client_ref = c_ref;
    pstate->conn_cb_ref = conn_ref;
    pstate->mtu_cb_ref = mtu_ref;
    pstate->char_cb_ref = ch_ref;
    pstate->env_generation = gen;
    pstate->cleanup_token = tok;
  }

  out_client = client;
  return true;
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
  uint64_t cleanup_tok = 0;
  {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    pstate->weak_owner.reset();
    cleanup_tok = pstate->cleanup_token;
    pstate->cleanup_token = 0;
  }
  if (cleanup_tok != 0) {
    ohos::RemoveEnvironmentCleanup(cleanup_tok);
  }
  pstate->gatt_queue->Shutdown();
  pstate->ResolveConnectCallbacks(false);
  ohos::Post([pstate]() {
    ohos::WithEnvironment([pstate](napi_env env) { pstate->ReleaseNapiRefsOnUiThread(env); });
  });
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
  auto pstate = pimpl_->state();
  if (!ohos::IsInitialized()) {
    once.InvokeOnMainThread(false);
    return;
  }
  {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    if (pstate->connection_state == BleConnectionState::Connected) {
      once.InvokeOnMainThread(true);
      return;
    }
    pstate->pending_connect_callbacks.push_back(once);
  }

  ohos::Post([pstate]() {
    bool initiated = false;
    ohos::WithEnvironment([pstate, &initiated](napi_env env) {
      napi_value client = nullptr;
      if (!EnsureOhosGattClient(env, pstate, client) || !client) {
        return;
      }
      napi_value ignored = nullptr;
      initiated = ohos::js::Call(env, client, "connect", {}, ignored);
    });
    if (initiated) {
      pstate->EmitConnectionStateAsync(BleConnectionState::Connecting);
    } else {
      pstate->ResolveConnectCallbacks(false);
    }
  });
}

void BlePeripheral::Disconnect() {
  auto pstate = pimpl_->state();
  pstate->gatt_queue->FailAllAndReset();
  pstate->ResolveConnectCallbacks(false);

  if (!ohos::IsInitialized()) {
    pstate->EmitConnectionStateAsync(BleConnectionState::Disconnected);
    return;
  }

  ohos::Post([pstate]() {
    ohos::WithEnvironment([pstate](napi_env env) {
      napi_ref c_ref = nullptr;
      {
        std::lock_guard<std::mutex> lock(pstate->mutex);
        c_ref = pstate->client_ref;
      }
      if (!c_ref) {
        pstate->EmitConnectionStateAsync(BleConnectionState::Disconnected);
        return;
      }
      napi_value client = nullptr;
      if (napi_get_reference_value(env, c_ref, &client) == napi_ok && client) {
        pstate->EmitConnectionStateAsync(BleConnectionState::Disconnecting);
        napi_value ignored = nullptr;
        ohos::js::Call(env, client, "disconnect", {}, ignored);
      }
    });
  });
}

void BlePeripheral::DiscoverServices(
    std::function<void(bool, const std::vector<std::string>&)> callback) {
  OnceCallback<bool, const std::vector<std::string>&> once(std::move(callback));
  auto pstate = pimpl_->state();

  BleGattOperationQueue::Operation op;
  op.tag = "discover_services";
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, once](uint64_t op_id) -> bool {
    if (!ohos::IsInitialized()) {
      return false;
    }
    return ohos::Post([pstate, once, op_id]() {
      bool attached = false;
      ohos::WithEnvironment([pstate, once, op_id, &attached](napi_env env) {
        napi_value client = nullptr;
        if (!EnsureOhosGattClient(env, pstate, client) || !client) {
          return;
        }
        napi_value promise = nullptr;
        if (!ohos::js::Call(env, client, "getServices", {}, promise) ||
            !ohos::js::IsPromise(env, promise)) {
          return;
        }
        attached = ohos::AttachPromiseCallbacks(
            env, promise,
            [pstate, once, op_id](napi_env resolve_env, napi_value arr) {
              std::vector<std::string> service_uuids;
              std::unordered_map<std::string, std::vector<std::string>> svc_map;
              bool is_arr = false;
              if (arr && napi_is_array(resolve_env, arr, &is_arr) == napi_ok && is_arr) {
                uint32_t len = 0;
                if (napi_get_array_length(resolve_env, arr, &len) == napi_ok) {
                  for (uint32_t i = 0; i < len; ++i) {
                    napi_value svc = nullptr;
                    if (napi_get_element(resolve_env, arr, i, &svc) != napi_ok || !svc) continue;
                    std::string su =
                        NormalizeBleUuid(ohos::js::StringProperty(resolve_env, svc, "serviceUuid"));
                    if (su.empty()) continue;
                    service_uuids.push_back(su);

                    std::vector<std::string> char_uuids;
                    napi_value chars = nullptr;
                    if (ohos::js::Property(resolve_env, svc, "characteristics", chars) && chars) {
                      bool c_arr = false;
                      if (napi_is_array(resolve_env, chars, &c_arr) == napi_ok && c_arr) {
                        uint32_t clen = 0;
                        if (napi_get_array_length(resolve_env, chars, &clen) == napi_ok) {
                          for (uint32_t j = 0; j < clen; ++j) {
                            napi_value ch = nullptr;
                            if (napi_get_element(resolve_env, chars, j, &ch) != napi_ok || !ch) {
                              continue;
                            }
                            std::string cu = NormalizeBleUuid(
                                ohos::js::StringProperty(resolve_env, ch, "characteristicUuid"));
                            if (!cu.empty()) char_uuids.push_back(std::move(cu));
                          }
                        }
                      }
                    }
                    svc_map[su] = NormalizeBleUuidList(char_uuids);
                  }
                }
              }
              ohos::js::ClearException(resolve_env);
              service_uuids = NormalizeBleUuidList(service_uuids);
              {
                std::lock_guard<std::mutex> lock(pstate->mutex);
                pstate->cached_services = std::move(svc_map);
              }
              pstate->gatt_queue->Complete(op_id, [once, service_uuids]() {
                once.InvokeOnMainThread(true, service_uuids);
              });
            },
            [pstate, op_id](napi_env, napi_value) { pstate->gatt_queue->FailById(op_id); },
            [pstate, op_id]() { pstate->gatt_queue->FailById(op_id); });
      });
      if (!attached) {
        pstate->gatt_queue->FailById(op_id);
      }
    });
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
    std::vector<std::string> chars;
    bool found = false;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      auto it = pstate->cached_services.find(norm_svc);
      if (it != pstate->cached_services.end()) {
        chars = it->second;
        found = true;
      }
    }
    if (!found) {
      return false;
    }
    pstate->gatt_queue->Complete(
        op_id, [once, chars = std::move(chars)]() { once.InvokeOnMainThread(true, chars); });
    return true;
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
  BleGattOperationQueue::Operation op;
  op.tag = "read";
  op.match_key = norm_svc + "|" + norm_ch;
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, norm_svc, norm_ch, once](uint64_t op_id) -> bool {
    if (!ohos::IsInitialized()) {
      return false;
    }
    return ohos::Post([pstate, norm_svc, norm_ch, once, op_id]() {
      bool attached = false;
      ohos::WithEnvironment([pstate, norm_svc, norm_ch, once, op_id, &attached](napi_env env) {
        napi_value client = nullptr;
        if (!EnsureOhosGattClient(env, pstate, client) || !client) {
          return;
        }
        napi_value ch_obj = BuildBleCharacteristicObject(env, norm_svc, norm_ch, {});
        napi_value promise = nullptr;
        if (!ch_obj ||
            !ohos::js::Call(env, client, "readCharacteristicValue", {ch_obj}, promise) ||
            !ohos::js::IsPromise(env, promise)) {
          return;
        }
        attached = ohos::AttachPromiseCallbacks(
            env, promise,
            [pstate, once, op_id](napi_env resolve_env, napi_value res_ch) {
              napi_value val_prop = nullptr;
              std::string b64;
              if (res_ch &&
                  ohos::js::Property(resolve_env, res_ch, "characteristicValue", val_prop) &&
                  val_prop) {
                b64 = Base64Encode(ExtractArrayBufferBytes(resolve_env, val_prop));
              }
              pstate->gatt_queue->Complete(
                  op_id, [once, b64 = std::move(b64)]() { once.InvokeOnMainThread(true, b64); });
            },
            [pstate, op_id](napi_env, napi_value) { pstate->gatt_queue->FailById(op_id); },
            [pstate, op_id]() { pstate->gatt_queue->FailById(op_id); });
      });
      if (!attached) {
        pstate->gatt_queue->FailById(op_id);
      }
    });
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
  BleGattOperationQueue::Operation op;
  op.tag = "write";
  op.match_key = norm_svc + "|" + norm_ch;
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, norm_svc, norm_ch, decoded = std::move(decoded), with_response,
              once](uint64_t op_id) -> bool {
    if (!ohos::IsInitialized()) {
      return false;
    }
    return ohos::Post([pstate, norm_svc, norm_ch, decoded, with_response, once, op_id]() {
      bool attached = false;
      ohos::WithEnvironment(
          [pstate, norm_svc, norm_ch, decoded, with_response, once, op_id, &attached](
              napi_env env) {
            napi_value client = nullptr;
            if (!EnsureOhosGattClient(env, pstate, client) || !client) {
              return;
            }
            napi_value ch_obj = BuildBleCharacteristicObject(env, norm_svc, norm_ch, decoded);
            napi_value write_type = ohos::js::Number(
                env, with_response ? kOhosGattWriteWithResponse : kOhosGattWriteNoResponse);
            napi_value promise = nullptr;
            if (!ch_obj || !write_type ||
                !ohos::js::Call(env, client, "writeCharacteristicValue", {ch_obj, write_type},
                                promise) ||
                !ohos::js::IsPromise(env, promise)) {
              return;
            }
            attached = ohos::AttachPromiseCallbacks(
                env, promise,
                [pstate, once, op_id](napi_env, napi_value) {
                  pstate->gatt_queue->Complete(op_id, [once]() { once.InvokeOnMainThread(true); });
                },
                [pstate, op_id](napi_env, napi_value) { pstate->gatt_queue->FailById(op_id); },
                [pstate, op_id]() { pstate->gatt_queue->FailById(op_id); });
          });
      if (!attached) {
        pstate->gatt_queue->FailById(op_id);
      }
    });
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
  BleGattOperationQueue::Operation op;
  op.tag = "notify";
  op.match_key = norm_svc + "|" + norm_ch;
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, norm_svc, norm_ch, enabled, once](uint64_t op_id) -> bool {
    if (!ohos::IsInitialized()) {
      return false;
    }
    return ohos::Post([pstate, norm_svc, norm_ch, enabled, once, op_id]() {
      bool attached = false;
      ohos::WithEnvironment([pstate, norm_svc, norm_ch, enabled, once, op_id,
                             &attached](napi_env env) {
        napi_value client = nullptr;
        if (!EnsureOhosGattClient(env, pstate, client) || !client) {
          return;
        }
        napi_value ch_obj = BuildBleCharacteristicObject(env, norm_svc, norm_ch, {});
        napi_value enable_val = nullptr;
        if (napi_get_boolean(env, enabled, &enable_val) != napi_ok || !enable_val) {
          ohos::js::ClearException(env);
          return;
        }
        napi_value promise = nullptr;
        if (!ch_obj ||
            !ohos::js::Call(env, client, "setCharacteristicChangeNotification",
                            {ch_obj, enable_val}, promise) ||
            !ohos::js::IsPromise(env, promise)) {
          return;
        }
        attached = ohos::AttachPromiseCallbacks(
            env, promise,
            [pstate, once, op_id](napi_env, napi_value) {
              pstate->gatt_queue->Complete(op_id, [once]() { once.InvokeOnMainThread(true); });
            },
            [pstate, op_id](napi_env, napi_value) { pstate->gatt_queue->FailById(op_id); },
            [pstate, op_id]() { pstate->gatt_queue->FailById(op_id); });
      });
      if (!attached) {
        pstate->gatt_queue->FailById(op_id);
      }
    });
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
  if (!state) {
    return;
  }
  uint64_t cleanup_tok = 0;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->owner = nullptr;
    state->is_scanning = false;
    cleanup_tok = state->cleanup_token;
    state->cleanup_token = 0;
  }
  if (cleanup_tok != 0) {
    ohos::RemoveEnvironmentCleanup(cleanup_tok);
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
  if (!ohos::IsInitialized()) {
    return BleAdapterState::Unknown;
  }
  BleAdapterState result = BleAdapterState::Unknown;
  ohos::WithEnvironment([&result](napi_env env) {
    napi_value access_mod = nullptr;
    napi_value state_val = nullptr;
    if (!ohos::js::Module(env, "@ohos.bluetooth.access", access_mod) || !access_mod) {
      result = BleAdapterState::Unsupported;
      return;
    }
    if (!ohos::js::Call(env, access_mod, "getState", {}, state_val) || !state_val) {
      result = BleAdapterState::Unauthorized;
      return;
    }
    int32_t raw_state = -1;
    if (napi_get_value_int32(env, state_val, &raw_state) == napi_ok) {
      result = MapOhosBluetoothState(raw_state);
    } else {
      ohos::js::ClearException(env);
    }
  });
  return result;
}

bool BleCentralManager::StartScan(const std::vector<std::string>& service_uuids) {
  if (!ohos::IsInitialized()) {
    return false;
  }
  std::vector<std::string> normalized = NormalizeBleUuidList(service_uuids);
  if (!service_uuids.empty() && normalized.empty()) {
    return false;
  }

  auto state = pimpl_->state();
  bool started = false;
  ohos::WithEnvironment([state, &normalized, &started](napi_env env) {
    napi_value ble_mod = nullptr;
    if (!ohos::js::Module(env, "@ohos.bluetooth.ble", ble_mod) || !ble_mod) {
      return;
    }

    // Subscribe to BLEDeviceFind if not already subscribed.
    const uint64_t gen = ohos::EnvironmentGeneration();
    state->EnsureCleanupRegistered(gen);
    napi_ref existing_scan_cb = nullptr;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      if (state->env_generation == gen) {
        existing_scan_cb = state->scan_cb_ref;
      }
    }
    if (!existing_scan_cb) {
      napi_value scan_cb =
          CreateBoundJsCallback(env, "onBleDeviceFind", OnOhosBleDeviceFind, state);
      if (!scan_cb) return;
      napi_value ignored = nullptr;
      if (!ohos::js::Call(env, ble_mod, "on",
                          {ohos::js::CreateString(env, "BLEDeviceFind"), scan_cb}, ignored)) {
        return;
      }
      napi_ref ref = nullptr;
      if (napi_create_reference(env, scan_cb, 1, &ref) == napi_ok && ref) {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->env_generation == gen) {
          state->scan_cb_ref = ref;
        } else {
          napi_delete_reference(env, ref);
        }
      }
    }

    napi_value filters = nullptr;
    if (normalized.empty()) {
      napi_get_null(env, &filters);
    } else {
      if (napi_create_array_with_length(env, normalized.size(), &filters) != napi_ok || !filters) {
        ohos::js::ClearException(env);
        return;
      }
      for (size_t i = 0; i < normalized.size(); ++i) {
        napi_value f = nullptr;
        if (napi_create_object(env, &f) != napi_ok || !f ||
            !SetNamedString(env, f, "serviceUuid", normalized[i]) ||
            napi_set_element(env, filters, static_cast<uint32_t>(i), f) != napi_ok) {
          ohos::js::ClearException(env);
          return;
        }
      }
    }

    napi_value options = nullptr;
    if (napi_create_object(env, &options) != napi_ok || !options) {
      ohos::js::ClearException(env);
      return;
    }
    SetNamedValue(env, options, "interval", ohos::js::Number(env, 0));
    SetNamedValue(env, options, "dutyMode", ohos::js::Number(env, 2));  // SCAN_MODE_LOW_LATENCY

    napi_value ignored = nullptr;
    started = ohos::js::Call(env, ble_mod, "startBLEScan", {filters, options}, ignored);
    if (started) {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->is_scanning = true;
    }
  });
  return started;
}

void BleCentralManager::StopScan() {
  auto state = pimpl_->state();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->is_scanning = false;
  }
  if (!ohos::IsInitialized()) {
    return;
  }
  ohos::WithEnvironment([](napi_env env) {
    napi_value ble_mod = nullptr;
    if (!ohos::js::Module(env, "@ohos.bluetooth.ble", ble_mod) || !ble_mod) {
      return;
    }
    napi_value ignored = nullptr;
    ohos::js::Call(env, ble_mod, "stopBLEScan", {}, ignored);
  });
}

bool BleCentralManager::IsScanning() const {
  auto state = pimpl_->state();
  std::lock_guard<std::mutex> lock(state->mutex);
  return state->is_scanning;
}

std::shared_ptr<BlePeripheral> BleCentralManager::GetPeripheral(
    const std::string& identifier) const {
  const std::string id = UppercaseDeviceId(ble_detail::TrimAscii(identifier));
  if (id.empty()) {
    return nullptr;
  }
  auto state = pimpl_->state();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    auto it = state->peripherals.find(id);
    if (it != state->peripherals.end()) {
      return it->second;
    }
  }
  uint64_t parsed = 0;
  if (!ble_detail::ParseBluetoothAddress(id, parsed)) {
    return nullptr;
  }
  return state->FindOrCreatePeripheral(ble_detail::FormatBluetoothAddress(parsed), "", 0);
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
  if (!ohos::IsInitialized()) {
    return;
  }
  auto state = pimpl_->state();
  ohos::WithEnvironment([state](napi_env env) {
    const uint64_t gen = ohos::EnvironmentGeneration();
    state->EnsureCleanupRegistered(gen);
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      if (state->state_cb_ref && state->env_generation == gen) {
        return;
      }
    }
    napi_value access_mod = nullptr;
    if (!ohos::js::Module(env, "@ohos.bluetooth.access", access_mod) || !access_mod) {
      return;
    }
    napi_value state_cb =
        CreateBoundJsCallback(env, "onBtStateChange", OnOhosAdapterStateChange, state);
    if (!state_cb) return;
    napi_value ignored = nullptr;
    if (!ohos::js::Call(env, access_mod, "on",
                        {ohos::js::CreateString(env, "stateChange"), state_cb}, ignored)) {
      return;
    }
    napi_ref ref = nullptr;
    if (napi_create_reference(env, state_cb, 1, &ref) == napi_ok && ref) {
      std::lock_guard<std::mutex> lock(state->mutex);
      if (state->env_generation == gen) {
        state->state_cb_ref = ref;
      } else {
        napi_delete_reference(env, ref);
      }
    }
  });
}

void BleCentralManager::StopEventListening() {
  if (!ohos::IsInitialized()) {
    return;
  }
  auto state = pimpl_->state();
  ohos::WithEnvironment([state](napi_env env) {
    napi_ref ref = nullptr;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      ref = state->state_cb_ref;
      state->state_cb_ref = nullptr;
    }
    if (!ref) return;
    napi_value cb = nullptr;
    napi_value access_mod = nullptr;
    if (napi_get_reference_value(env, ref, &cb) == napi_ok && cb &&
        ohos::js::Module(env, "@ohos.bluetooth.access", access_mod) && access_mod) {
      napi_value ignored = nullptr;
      ohos::js::Call(env, access_mod, "off",
                     {ohos::js::CreateString(env, "stateChange"), cb}, ignored);
    }
    napi_delete_reference(env, ref);
    ohos::js::ClearException(env);
  });
}

}  // namespace nativeapi
