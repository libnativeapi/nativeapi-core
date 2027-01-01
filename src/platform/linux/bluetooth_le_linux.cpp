#include <gio/gio.h>

#include <atomic>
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

namespace nativeapi {
namespace {

using ble_detail::Base64Decode;
using ble_detail::Base64Encode;
using ble_detail::BleGattOperationQueue;
using ble_detail::DeliverOnMainThread;
using ble_detail::kDefaultBleMtu;
using ble_detail::kDefaultGattOpTimeout;
using ble_detail::MatchesBleServiceFilter;
using ble_detail::NormalizeBleUuid;
using ble_detail::NormalizeBleUuidList;
using ble_detail::OnceCallback;

constexpr const char* kBluezBusName = "org.bluez";
constexpr const char* kObjMgrInterface = "org.freedesktop.DBus.ObjectManager";
constexpr const char* kPropsInterface = "org.freedesktop.DBus.Properties";
constexpr const char* kAdapterInterface = "org.bluez.Adapter1";
constexpr const char* kDeviceInterface = "org.bluez.Device1";
constexpr const char* kGattServiceInterface = "org.bluez.GattService1";
constexpr const char* kGattCharInterface = "org.bluez.GattCharacteristic1";

std::string UppercaseAddress(std::string addr) {
  for (char& c : addr) {
    if (c >= 'a' && c <= 'f') {
      c = static_cast<char>(c - 'a' + 'A');
    }
  }
  return addr;
}

std::vector<uint8_t> ReadByteArrayVariant(GVariant* variant) {
  std::vector<uint8_t> out;
  if (!variant || !g_variant_is_of_type(variant, G_VARIANT_TYPE("ay"))) {
    return out;
  }
  gsize n_elements = 0;
  const auto* data = static_cast<const uint8_t*>(
      g_variant_get_fixed_array(variant, &n_elements, sizeof(uint8_t)));
  if (data && n_elements > 0) {
    out.assign(data, data + n_elements);
  }
  return out;
}

GVariant* BuildByteArrayVariant(const std::vector<uint8_t>& bytes) {
  GVariantBuilder builder;
  g_variant_builder_init(&builder, G_VARIANT_TYPE("ay"));
  for (uint8_t b : bytes) {
    g_variant_builder_add(&builder, "y", b);
  }
  return g_variant_builder_end(&builder);
}

std::vector<std::string> ReadStringArrayVariant(GVariant* variant) {
  std::vector<std::string> out;
  if (!variant || !g_variant_is_of_type(variant, G_VARIANT_TYPE("as"))) {
    return out;
  }
  GVariantIter iter;
  const char* s = nullptr;
  g_variant_iter_init(&iter, variant);
  while (g_variant_iter_next(&iter, "&s", &s)) {
    if (s && *s) {
      out.emplace_back(s);
    }
  }
  return out;
}

struct LinuxPeripheralState : public std::enable_shared_from_this<LinuxPeripheralState> {
  mutable std::mutex mutex;
  std::weak_ptr<BlePeripheral> weak_owner;

  GDBusConnection* bus = nullptr;  // Owned strong ref (g_object_ref)
  std::string device_path;         // e.g. /org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF
  std::string identifier;          // Uppercase MAC address
  std::string name;
  int rssi = 0;
  BleConnectionState connection_state = BleConnectionState::Disconnected;
  int mtu = kDefaultBleMtu;

  // Map normalized service UUID -> BlueZ object path
  std::unordered_map<std::string, std::string> service_paths;
  // Map "svc_uuid|char_uuid" -> BlueZ GattCharacteristic1 object path
  std::unordered_map<std::string, std::string> char_paths;
  // Reverse map BlueZ GattCharacteristic1 object path -> (svc_uuid, char_uuid)
  std::unordered_map<std::string, std::pair<std::string, std::string>> path_to_char_uuids;

  std::shared_ptr<BleGattOperationQueue> gatt_queue = BleGattOperationQueue::Create(true);

  ~LinuxPeripheralState() {
    if (bus) {
      g_object_unref(bus);
      bus = nullptr;
    }
  }

  void EmitConnectionStateAsync(BleConnectionState new_state) {
    std::weak_ptr<LinuxPeripheralState> weak_self = shared_from_this();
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
    std::weak_ptr<LinuxPeripheralState> weak_self = shared_from_this();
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

struct LinuxCentralState : public std::enable_shared_from_this<LinuxCentralState> {
  mutable std::mutex mutex;
  BleCentralManager* owner = nullptr;
  GDBusConnection* bus = nullptr;
  std::string adapter_path;
  BleAdapterState adapter_state = BleAdapterState::Unknown;
  bool is_scanning = false;
  std::vector<std::string> scan_filter_uuids;

  guint props_sub_id = 0;
  guint added_sub_id = 0;

  std::unordered_map<std::string, std::shared_ptr<BlePeripheral>> peripherals_by_id;
  std::unordered_map<std::string, std::shared_ptr<BlePeripheral>> peripherals_by_path;

  ~LinuxCentralState() { UnsubscribeAndClose(); }

  void UnsubscribeAndClose() {
    GDBusConnection* b = nullptr;
    guint p_sub = 0;
    guint a_sub = 0;
    {
      std::lock_guard<std::mutex> lock(mutex);
      b = bus;
      bus = nullptr;
      p_sub = props_sub_id;
      props_sub_id = 0;
      a_sub = added_sub_id;
      added_sub_id = 0;
      is_scanning = false;
    }
    if (b) {
      if (p_sub) g_dbus_connection_signal_unsubscribe(b, p_sub);
      if (a_sub) g_dbus_connection_signal_unsubscribe(b, a_sub);
      g_object_unref(b);
    }
  }

  bool EnsureBusAndAdapterLocked();
  void RefreshManagedObjectsLocked();
  std::shared_ptr<BlePeripheral> FindOrCreatePeripheralLocked(const std::string& device_path,
                                                              const std::string& address,
                                                              const std::string& name,
                                                              int rssi,
                                                              bool connected);
  void NotifyAdapterStateAsync(BleAdapterState state);
  void NotifyPeripheralDiscoveredAsync(std::shared_ptr<BlePeripheral> peripheral,
                                       int rssi,
                                       std::vector<std::string> service_uuids);
};

}  // namespace

class BlePeripheral::Impl {
 public:
  explicit Impl(std::shared_ptr<LinuxPeripheralState> state) : state_(std::move(state)) {}
  std::shared_ptr<LinuxPeripheralState> state() const { return state_; }

 private:
  std::shared_ptr<LinuxPeripheralState> state_;
};

namespace detail {
struct BlePeripheralAccess {
  static std::shared_ptr<BlePeripheral> Make(std::shared_ptr<LinuxPeripheralState> pstate) {
    auto impl = std::make_unique<BlePeripheral::Impl>(pstate);
    auto wrapped = std::shared_ptr<BlePeripheral>(new BlePeripheral(std::move(impl)));
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      pstate->weak_owner = wrapped;
    }
    return wrapped;
  }

  static std::shared_ptr<LinuxPeripheralState> StateOf(const BlePeripheral& peripheral) {
    return peripheral.pimpl_ ? peripheral.pimpl_->state() : nullptr;
  }
};
}  // namespace detail

class BleCentralManager::Impl {
 public:
  Impl() : state_(std::make_shared<LinuxCentralState>()) {}
  std::shared_ptr<LinuxCentralState> state() const { return state_; }

 private:
  std::shared_ptr<LinuxCentralState> state_;
};

namespace {

void OnBluezPropertiesChanged(GDBusConnection*,
                              const gchar*,
                              const gchar* object_path,
                              const gchar*,
                              const gchar*,
                              GVariant* parameters,
                              gpointer user_data) {
  auto* weak_central = static_cast<std::weak_ptr<LinuxCentralState>*>(user_data);
  auto central = weak_central ? weak_central->lock() : nullptr;
  if (!central || !object_path || !parameters ||
      !g_variant_is_of_type(parameters, G_VARIANT_TYPE("(sa{sv}as)"))) {
    return;
  }

  const char* iface = nullptr;
  GVariant* changed = nullptr;
  g_variant_get(parameters, "(&s@a{sv}@as)", &iface, &changed, nullptr);
  if (!iface || !changed) {
    if (changed) g_variant_unref(changed);
    return;
  }

  const std::string path_str(object_path);
  if (g_str_equal(iface, kAdapterInterface)) {
    GVariant* powered_v = g_variant_lookup_value(changed, "Powered", G_VARIANT_TYPE_BOOLEAN);
    if (powered_v) {
      const bool powered = g_variant_get_boolean(powered_v);
      g_variant_unref(powered_v);
      const BleAdapterState next =
          powered ? BleAdapterState::PoweredOn : BleAdapterState::PoweredOff;
      bool emit = false;
      {
        std::lock_guard<std::mutex> lock(central->mutex);
        if (central->adapter_path == path_str && central->adapter_state != next) {
          central->adapter_state = next;
          emit = true;
        }
      }
      if (emit) {
        central->NotifyAdapterStateAsync(next);
      }
    }
  } else if (g_str_equal(iface, kDeviceInterface)) {
    std::shared_ptr<BlePeripheral> peripheral;
    bool scanning = false;
    std::vector<std::string> filter;
    {
      std::lock_guard<std::mutex> lock(central->mutex);
      auto it = central->peripherals_by_path.find(path_str);
      if (it != central->peripherals_by_path.end()) {
        peripheral = it->second;
      }
      scanning = central->is_scanning;
      filter = central->scan_filter_uuids;
    }
    if (peripheral) {
      auto pstate = detail::BlePeripheralAccess::StateOf(*peripheral);
      if (pstate) {
        if (GVariant* conn_v = g_variant_lookup_value(changed, "Connected", G_VARIANT_TYPE_BOOLEAN)) {
          const bool connected = g_variant_get_boolean(conn_v);
          g_variant_unref(conn_v);
          if (!connected) {
            pstate->gatt_queue->FailAllAndReset();
          }
          pstate->EmitConnectionStateAsync(connected ? BleConnectionState::Connected
                                                     : BleConnectionState::Disconnected);
        }
        int rssi_update = 0;
        bool has_rssi = false;
        if (GVariant* rssi_v = g_variant_lookup_value(changed, "RSSI", G_VARIANT_TYPE_INT16)) {
          rssi_update = static_cast<int>(g_variant_get_int16(rssi_v));
          has_rssi = true;
          g_variant_unref(rssi_v);
          std::lock_guard<std::mutex> plock(pstate->mutex);
          pstate->rssi = rssi_update;
        }
        if (GVariant* name_v = g_variant_lookup_value(changed, "Name", G_VARIANT_TYPE_STRING)) {
          std::lock_guard<std::mutex> plock(pstate->mutex);
          pstate->name = g_variant_get_string(name_v, nullptr);
          g_variant_unref(name_v);
        }
        std::vector<std::string> adv_uuids;
        if (GVariant* uuids_v = g_variant_lookup_value(changed, "UUIDs", G_VARIANT_TYPE("as"))) {
          adv_uuids = NormalizeBleUuidList(ReadStringArrayVariant(uuids_v));
          g_variant_unref(uuids_v);
        }
        if (scanning && has_rssi && MatchesBleServiceFilter(filter, adv_uuids)) {
          central->NotifyPeripheralDiscoveredAsync(peripheral, rssi_update, std::move(adv_uuids));
        }
      }
    }
  } else if (g_str_equal(iface, kGattCharInterface)) {
    GVariant* val_v = g_variant_lookup_value(changed, "Value", G_VARIANT_TYPE("ay"));
    if (val_v) {
      const std::string b64 = Base64Encode(ReadByteArrayVariant(val_v));
      g_variant_unref(val_v);

      // Find the peripheral that owns this GattCharacteristic1 path.
      std::vector<std::shared_ptr<BlePeripheral>> candidates;
      {
        std::lock_guard<std::mutex> lock(central->mutex);
        for (const auto& kv : central->peripherals_by_path) {
          if (path_str.rfind(kv.first, 0) == 0 && kv.second) {
            candidates.push_back(kv.second);
          }
        }
      }
      for (const auto& p : candidates) {
        auto pstate = detail::BlePeripheralAccess::StateOf(*p);
        if (!pstate) continue;
        std::pair<std::string, std::string> uuids;
        {
          std::lock_guard<std::mutex> plock(pstate->mutex);
          auto it = pstate->path_to_char_uuids.find(path_str);
          if (it != pstate->path_to_char_uuids.end()) {
            uuids = it->second;
          }
        }
        if (!uuids.first.empty() && !uuids.second.empty()) {
          pstate->EmitCharacteristicChangedAsync(uuids.first, uuids.second, b64);
          break;
        }
      }
    }
  }

  g_variant_unref(changed);
}

void OnBluezInterfacesAdded(GDBusConnection*,
                            const gchar*,
                            const gchar*,
                            const gchar*,
                            const gchar*,
                            GVariant* parameters,
                            gpointer user_data) {
  auto* weak_central = static_cast<std::weak_ptr<LinuxCentralState>*>(user_data);
  auto central = weak_central ? weak_central->lock() : nullptr;
  if (!central || !parameters ||
      !g_variant_is_of_type(parameters, G_VARIANT_TYPE("(oa{sa{sv}})"))) {
    return;
  }
  const char* obj_path = nullptr;
  GVariant* ifaces = nullptr;
  g_variant_get(parameters, "(&o@a{sa{sv}})", &obj_path, &ifaces);
  if (!obj_path || !ifaces) {
    if (ifaces) g_variant_unref(ifaces);
    return;
  }

  GVariant* dev_props = g_variant_lookup_value(ifaces, kDeviceInterface, G_VARIANT_TYPE("a{sv}"));
  if (dev_props) {
    std::string address;
    std::string name;
    int rssi = 0;
    bool connected = false;
    std::vector<std::string> uuids;

    if (GVariant* v = g_variant_lookup_value(dev_props, "Address", G_VARIANT_TYPE_STRING)) {
      address = g_variant_get_string(v, nullptr);
      g_variant_unref(v);
    }
    if (GVariant* v = g_variant_lookup_value(dev_props, "Name", G_VARIANT_TYPE_STRING)) {
      name = g_variant_get_string(v, nullptr);
      g_variant_unref(v);
    } else if (GVariant* alias_v =
                   g_variant_lookup_value(dev_props, "Alias", G_VARIANT_TYPE_STRING)) {
      name = g_variant_get_string(alias_v, nullptr);
      g_variant_unref(alias_v);
    }
    if (GVariant* v = g_variant_lookup_value(dev_props, "RSSI", G_VARIANT_TYPE_INT16)) {
      rssi = static_cast<int>(g_variant_get_int16(v));
      g_variant_unref(v);
    }
    if (GVariant* v = g_variant_lookup_value(dev_props, "Connected", G_VARIANT_TYPE_BOOLEAN)) {
      connected = g_variant_get_boolean(v);
      g_variant_unref(v);
    }
    if (GVariant* v = g_variant_lookup_value(dev_props, "UUIDs", G_VARIANT_TYPE("as"))) {
      uuids = NormalizeBleUuidList(ReadStringArrayVariant(v));
      g_variant_unref(v);
    }
    g_variant_unref(dev_props);

    std::shared_ptr<BlePeripheral> peripheral;
    bool emit = false;
    {
      std::lock_guard<std::mutex> lock(central->mutex);
      peripheral = central->FindOrCreatePeripheralLocked(obj_path, address, name, rssi, connected);
      emit = central->is_scanning && MatchesBleServiceFilter(central->scan_filter_uuids, uuids);
    }
    if (emit && peripheral) {
      central->NotifyPeripheralDiscoveredAsync(std::move(peripheral), rssi, std::move(uuids));
    }
  }

  g_variant_unref(ifaces);
}

void DestroyWeakCentralBox(gpointer data) {
  delete static_cast<std::weak_ptr<LinuxCentralState>*>(data);
}

bool LinuxCentralState::EnsureBusAndAdapterLocked() {
  if (bus && !adapter_path.empty()) {
    return true;
  }
  if (!bus) {
    GError* err = nullptr;
    bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &err);
    if (!bus) {
      if (err) {
        NATIVEAPI_LOG_WARN("BleCentralManager", "BlueZ system D-Bus unavailable: " << err->message);
        g_error_free(err);
      }
      adapter_state = BleAdapterState::Unsupported;
      return false;
    }
    auto* box1 = new std::weak_ptr<LinuxCentralState>(shared_from_this());
    props_sub_id = g_dbus_connection_signal_subscribe(
        bus, kBluezBusName, kPropsInterface, "PropertiesChanged", nullptr, nullptr,
        G_DBUS_SIGNAL_FLAGS_NONE, OnBluezPropertiesChanged, box1, DestroyWeakCentralBox);
    auto* box2 = new std::weak_ptr<LinuxCentralState>(shared_from_this());
    added_sub_id = g_dbus_connection_signal_subscribe(
        bus, kBluezBusName, kObjMgrInterface, "InterfacesAdded", nullptr, nullptr,
        G_DBUS_SIGNAL_FLAGS_NONE, OnBluezInterfacesAdded, box2, DestroyWeakCentralBox);
  }
  RefreshManagedObjectsLocked();
  return !adapter_path.empty();
}

void LinuxCentralState::RefreshManagedObjectsLocked() {
  if (!bus) return;
  GError* err = nullptr;
  GVariant* reply = g_dbus_connection_call_sync(
      bus, kBluezBusName, "/", kObjMgrInterface, "GetManagedObjects", nullptr,
      G_VARIANT_TYPE("(a{oa{sa{sv}}})"), G_DBUS_CALL_FLAGS_NO_AUTO_START, 1000, nullptr, &err);
  if (!reply) {
    if (err) g_error_free(err);
    if (adapter_path.empty()) {
      adapter_state = BleAdapterState::Unsupported;
    }
    return;
  }

  GVariant* objects = g_variant_get_child_value(reply, 0);
  GVariantIter obj_iter;
  const char* obj_path = nullptr;
  GVariant* ifaces = nullptr;
  g_variant_iter_init(&obj_iter, objects);
  while (g_variant_iter_next(&obj_iter, "{&o@a{sa{sv}}}", &obj_path, &ifaces)) {
    if (GVariant* adapter_props =
            g_variant_lookup_value(ifaces, kAdapterInterface, G_VARIANT_TYPE("a{sv}"))) {
      if (adapter_path.empty()) {
        adapter_path = obj_path;
      }
      if (adapter_path == obj_path) {
        GVariant* powered_v =
            g_variant_lookup_value(adapter_props, "Powered", G_VARIANT_TYPE_BOOLEAN);
        if (powered_v) {
          adapter_state = g_variant_get_boolean(powered_v) ? BleAdapterState::PoweredOn
                                                           : BleAdapterState::PoweredOff;
          g_variant_unref(powered_v);
        }
      }
      g_variant_unref(adapter_props);
    }
    if (GVariant* dev_props =
            g_variant_lookup_value(ifaces, kDeviceInterface, G_VARIANT_TYPE("a{sv}"))) {
      std::string address;
      std::string name;
      int rssi = 0;
      bool connected = false;
      if (GVariant* v = g_variant_lookup_value(dev_props, "Address", G_VARIANT_TYPE_STRING)) {
        address = g_variant_get_string(v, nullptr);
        g_variant_unref(v);
      }
      if (GVariant* v = g_variant_lookup_value(dev_props, "Name", G_VARIANT_TYPE_STRING)) {
        name = g_variant_get_string(v, nullptr);
        g_variant_unref(v);
      }
      if (GVariant* v = g_variant_lookup_value(dev_props, "RSSI", G_VARIANT_TYPE_INT16)) {
        rssi = static_cast<int>(g_variant_get_int16(v));
        g_variant_unref(v);
      }
      if (GVariant* v = g_variant_lookup_value(dev_props, "Connected", G_VARIANT_TYPE_BOOLEAN)) {
        connected = g_variant_get_boolean(v);
        g_variant_unref(v);
      }
      g_variant_unref(dev_props);
      FindOrCreatePeripheralLocked(obj_path, address, name, rssi, connected);
    }
    g_variant_unref(ifaces);
  }

  g_variant_unref(objects);
  g_variant_unref(reply);
  if (adapter_path.empty()) {
    adapter_state = BleAdapterState::Unsupported;
  }
}

std::shared_ptr<BlePeripheral> LinuxCentralState::FindOrCreatePeripheralLocked(
    const std::string& device_path,
    const std::string& raw_address,
    const std::string& name,
    int rssi,
    bool connected) {
  const std::string id = UppercaseAddress(ble_detail::TrimAscii(raw_address));
  if (id.empty()) {
    return nullptr;
  }
  auto it = peripherals_by_id.find(id);
  if (it != peripherals_by_id.end()) {
    auto pstate = detail::BlePeripheralAccess::StateOf(*it->second);
    if (pstate) {
      std::lock_guard<std::mutex> plock(pstate->mutex);
      if (!device_path.empty()) pstate->device_path = device_path;
      if (!name.empty()) pstate->name = name;
      if (rssi != 0) pstate->rssi = rssi;
      pstate->connection_state =
          connected ? BleConnectionState::Connected : pstate->connection_state;
    }
    if (!device_path.empty()) {
      peripherals_by_path[device_path] = it->second;
    }
    return it->second;
  }

  auto pstate = std::make_shared<LinuxPeripheralState>();
  pstate->bus = bus ? G_DBUS_CONNECTION(g_object_ref(bus)) : nullptr;
  pstate->device_path = device_path;
  pstate->identifier = id;
  pstate->name = name;
  pstate->rssi = rssi;
  pstate->connection_state =
      connected ? BleConnectionState::Connected : BleConnectionState::Disconnected;
  auto wrapped = detail::BlePeripheralAccess::Make(pstate);
  peripherals_by_id[id] = wrapped;
  if (!device_path.empty()) {
    peripherals_by_path[device_path] = wrapped;
  }
  return wrapped;
}

void LinuxCentralState::NotifyAdapterStateAsync(BleAdapterState new_state) {
  std::weak_ptr<LinuxCentralState> weak_self = shared_from_this();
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

void LinuxCentralState::NotifyPeripheralDiscoveredAsync(std::shared_ptr<BlePeripheral> peripheral,
                                                        int rssi,
                                                        std::vector<std::string> service_uuids) {
  std::weak_ptr<LinuxCentralState> weak_self = shared_from_this();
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

void PopulateGattCacheFromBluez(const std::shared_ptr<LinuxPeripheralState>& pstate,
                                std::vector<std::string>& out_service_uuids) {
  out_service_uuids.clear();
  GDBusConnection* bus = nullptr;
  std::string dev_path;
  {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    bus = pstate->bus ? G_DBUS_CONNECTION(g_object_ref(pstate->bus)) : nullptr;
    dev_path = pstate->device_path;
  }
  if (!bus || dev_path.empty()) {
    if (bus) g_object_unref(bus);
    return;
  }

  GError* err = nullptr;
  GVariant* reply = g_dbus_connection_call_sync(
      bus, kBluezBusName, "/", kObjMgrInterface, "GetManagedObjects", nullptr,
      G_VARIANT_TYPE("(a{oa{sa{sv}}})"), G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, &err);
  g_object_unref(bus);
  if (!reply) {
    if (err) g_error_free(err);
    return;
  }

  std::unordered_map<std::string, std::string> svc_uuid_by_path;
  std::unordered_map<std::string, std::string> svc_paths;
  std::unordered_map<std::string, std::string> char_paths;
  std::unordered_map<std::string, std::pair<std::string, std::string>> path_to_char;
  int observed_mtu = 0;

  GVariant* objects = g_variant_get_child_value(reply, 0);
  // Pass 1: collect services under device_path.
  {
    GVariantIter iter;
    const char* obj_path = nullptr;
    GVariant* ifaces = nullptr;
    g_variant_iter_init(&iter, objects);
    while (g_variant_iter_next(&iter, "{&o@a{sa{sv}}}", &obj_path, &ifaces)) {
      std::string p(obj_path);
      if (p.rfind(dev_path + "/", 0) == 0) {
        if (GVariant* svc_props =
                g_variant_lookup_value(ifaces, kGattServiceInterface, G_VARIANT_TYPE("a{sv}"))) {
          if (GVariant* uv = g_variant_lookup_value(svc_props, "UUID", G_VARIANT_TYPE_STRING)) {
            std::string u = NormalizeBleUuid(g_variant_get_string(uv, nullptr));
            g_variant_unref(uv);
            if (!u.empty()) {
              svc_uuid_by_path[p] = u;
              svc_paths[u] = p;
              out_service_uuids.push_back(u);
            }
          }
          g_variant_unref(svc_props);
        }
      }
      g_variant_unref(ifaces);
    }
  }
  // Pass 2: collect characteristics belonging to collected services.
  {
    GVariantIter iter;
    const char* obj_path = nullptr;
    GVariant* ifaces = nullptr;
    g_variant_iter_init(&iter, objects);
    while (g_variant_iter_next(&iter, "{&o@a{sa{sv}}}", &obj_path, &ifaces)) {
      std::string p(obj_path);
      if (p.rfind(dev_path + "/", 0) == 0) {
        if (GVariant* ch_props =
                g_variant_lookup_value(ifaces, kGattCharInterface, G_VARIANT_TYPE("a{sv}"))) {
          std::string ch_uuid;
          std::string parent_svc_path;
          if (GVariant* uv = g_variant_lookup_value(ch_props, "UUID", G_VARIANT_TYPE_STRING)) {
            ch_uuid = NormalizeBleUuid(g_variant_get_string(uv, nullptr));
            g_variant_unref(uv);
          }
          if (GVariant* sv =
                  g_variant_lookup_value(ch_props, "Service", G_VARIANT_TYPE_OBJECT_PATH)) {
            parent_svc_path = g_variant_get_string(sv, nullptr);
            g_variant_unref(sv);
          }
          if (GVariant* mv = g_variant_lookup_value(ch_props, "MTU", G_VARIANT_TYPE_UINT16)) {
            observed_mtu = static_cast<int>(g_variant_get_uint16(mv));
            g_variant_unref(mv);
          }
          auto sit = svc_uuid_by_path.find(parent_svc_path);
          if (!ch_uuid.empty() && sit != svc_uuid_by_path.end()) {
            const std::string& su = sit->second;
            char_paths[su + "|" + ch_uuid] = p;
            path_to_char[p] = {su, ch_uuid};
          }
          g_variant_unref(ch_props);
        }
      }
      g_variant_unref(ifaces);
    }
  }

  g_variant_unref(objects);
  g_variant_unref(reply);
  out_service_uuids = NormalizeBleUuidList(out_service_uuids);

  std::lock_guard<std::mutex> lock(pstate->mutex);
  pstate->service_paths = std::move(svc_paths);
  pstate->char_paths = std::move(char_paths);
  pstate->path_to_char_uuids = std::move(path_to_char);
  if (observed_mtu > 0) {
    pstate->mtu = observed_mtu;
  }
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
  GDBusConnection* bus = nullptr;
  std::string dev_path;
  {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    if (pstate->connection_state == BleConnectionState::Connected) {
      once.InvokeOnMainThread(true);
      return;
    }
    bus = pstate->bus ? G_DBUS_CONNECTION(g_object_ref(pstate->bus)) : nullptr;
    dev_path = pstate->device_path;
  }
  if (!bus || dev_path.empty()) {
    if (bus) g_object_unref(bus);
    once.InvokeOnMainThread(false);
    return;
  }

  pstate->EmitConnectionStateAsync(BleConnectionState::Connecting);

  struct ConnectCtx {
    std::weak_ptr<LinuxPeripheralState> state;
    OnceCallback<bool> cb;
  };
  auto* ctx = new ConnectCtx{pstate, once};

  g_dbus_connection_call(
      bus, kBluezBusName, dev_path.c_str(), kDeviceInterface, "Connect", nullptr, nullptr,
      G_DBUS_CALL_FLAGS_NONE, 15000, nullptr,
      [](GObject* source, GAsyncResult* res, gpointer user_data) {
        std::unique_ptr<ConnectCtx> c(static_cast<ConnectCtx*>(user_data));
        GError* err = nullptr;
        GVariant* reply =
            g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), res, &err);
        const bool ok = (reply != nullptr && err == nullptr);
        if (reply) g_variant_unref(reply);
        if (err) g_error_free(err);
        if (auto s = c->state.lock()) {
          s->EmitConnectionStateAsync(ok ? BleConnectionState::Connected
                                         : BleConnectionState::Disconnected);
        }
        c->cb.InvokeOnMainThread(ok);
      },
      ctx);
  g_object_unref(bus);
}

void BlePeripheral::Disconnect() {
  auto pstate = pimpl_->state();
  pstate->gatt_queue->FailAllAndReset();

  GDBusConnection* bus = nullptr;
  std::string dev_path;
  {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    bus = pstate->bus ? G_DBUS_CONNECTION(g_object_ref(pstate->bus)) : nullptr;
    dev_path = pstate->device_path;
  }
  if (!bus || dev_path.empty()) {
    if (bus) g_object_unref(bus);
    pstate->EmitConnectionStateAsync(BleConnectionState::Disconnected);
    return;
  }
  pstate->EmitConnectionStateAsync(BleConnectionState::Disconnecting);
  g_dbus_connection_call(bus, kBluezBusName, dev_path.c_str(), kDeviceInterface, "Disconnect",
                         nullptr, nullptr, G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, nullptr,
                         nullptr);
  g_object_unref(bus);
}

void BlePeripheral::DiscoverServices(
    std::function<void(bool, const std::vector<std::string>&)> callback) {
  OnceCallback<bool, const std::vector<std::string>&> once(std::move(callback));
  auto pstate = pimpl_->state();

  BleGattOperationQueue::Operation op;
  op.tag = "discover_services";
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, once](uint64_t op_id) -> bool {
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected) {
        return false;
      }
    }
    std::vector<std::string> uuids;
    PopulateGattCacheFromBluez(pstate, uuids);
    pstate->gatt_queue->Complete(
        op_id, [once, uuids = std::move(uuids)]() { once.InvokeOnMainThread(true, uuids); });
    return true;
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
    bool svc_exists = false;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected) {
        return false;
      }
      svc_exists = pstate->service_paths.count(norm_svc) > 0;
      const std::string prefix = norm_svc + "|";
      for (const auto& kv : pstate->char_paths) {
        if (kv.first.rfind(prefix, 0) == 0) {
          chars.push_back(kv.first.substr(prefix.size()));
        }
      }
    }
    if (!svc_exists) {
      return false;
    }
    chars = NormalizeBleUuidList(chars);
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
  const std::string key = norm_svc + "|" + norm_ch;
  BleGattOperationQueue::Operation op;
  op.tag = "read";
  op.match_key = key;
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, key, once](uint64_t op_id) -> bool {
    GDBusConnection* bus = nullptr;
    std::string char_path;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected || !pstate->bus) {
        return false;
      }
      auto it = pstate->char_paths.find(key);
      if (it == pstate->char_paths.end()) {
        return false;
      }
      char_path = it->second;
      bus = G_DBUS_CONNECTION(g_object_ref(pstate->bus));
    }

    GVariantBuilder opts;
    g_variant_builder_init(&opts, G_VARIANT_TYPE("a{sv}"));
    GVariant* params = g_variant_new("(a{sv})", &opts);

    struct ReadCtx {
      std::shared_ptr<LinuxPeripheralState> state;
      uint64_t op_id;
      OnceCallback<bool, const std::string&> cb;
    };
    auto* ctx = new ReadCtx{pstate, op_id, once};

    g_dbus_connection_call(
        bus, kBluezBusName, char_path.c_str(), kGattCharInterface, "ReadValue", params,
        G_VARIANT_TYPE("(ay)"), G_DBUS_CALL_FLAGS_NONE, 15000, nullptr,
        [](GObject* source, GAsyncResult* res, gpointer user_data) {
          std::unique_ptr<ReadCtx> c(static_cast<ReadCtx*>(user_data));
          GError* err = nullptr;
          GVariant* reply =
              g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), res, &err);
          if (!reply || err) {
            if (reply) g_variant_unref(reply);
            if (err) g_error_free(err);
            c->state->gatt_queue->FailById(c->op_id);
            return;
          }
          GVariant* arr = g_variant_get_child_value(reply, 0);
          std::string b64 = Base64Encode(ReadByteArrayVariant(arr));
          g_variant_unref(arr);
          g_variant_unref(reply);
          c->state->gatt_queue->Complete(c->op_id, [cb = c->cb, b64 = std::move(b64)]() {
            cb.InvokeOnMainThread(true, b64);
          });
        },
        ctx);
    g_object_unref(bus);
    return true;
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
  op.start = [pstate, key, decoded = std::move(decoded), with_response,
              once](uint64_t op_id) -> bool {
    GDBusConnection* bus = nullptr;
    std::string char_path;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected || !pstate->bus) {
        return false;
      }
      auto it = pstate->char_paths.find(key);
      if (it == pstate->char_paths.end()) {
        return false;
      }
      char_path = it->second;
      bus = G_DBUS_CONNECTION(g_object_ref(pstate->bus));
    }

    GVariant* val_arr = BuildByteArrayVariant(decoded);
    GVariantBuilder opts;
    g_variant_builder_init(&opts, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&opts, "{sv}", "type",
                          g_variant_new_string(with_response ? "request" : "command"));
    GVariant* params = g_variant_new("(@aya{sv})", val_arr, &opts);

    struct WriteCtx {
      std::shared_ptr<LinuxPeripheralState> state;
      uint64_t op_id;
      OnceCallback<bool> cb;
    };
    auto* ctx = new WriteCtx{pstate, op_id, once};

    g_dbus_connection_call(
        bus, kBluezBusName, char_path.c_str(), kGattCharInterface, "WriteValue", params, nullptr,
        G_DBUS_CALL_FLAGS_NONE, 15000, nullptr,
        [](GObject* source, GAsyncResult* res, gpointer user_data) {
          std::unique_ptr<WriteCtx> c(static_cast<WriteCtx*>(user_data));
          GError* err = nullptr;
          GVariant* reply =
              g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), res, &err);
          const bool ok = (reply != nullptr && err == nullptr);
          if (reply) g_variant_unref(reply);
          if (err) g_error_free(err);
          c->state->gatt_queue->Complete(c->op_id, [cb = c->cb, ok]() {
            cb.InvokeOnMainThread(ok);
          });
        },
        ctx);
    g_object_unref(bus);
    return true;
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
  op.start = [pstate, key, enabled, once](uint64_t op_id) -> bool {
    GDBusConnection* bus = nullptr;
    std::string char_path;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected || !pstate->bus) {
        return false;
      }
      auto it = pstate->char_paths.find(key);
      if (it == pstate->char_paths.end()) {
        return false;
      }
      char_path = it->second;
      bus = G_DBUS_CONNECTION(g_object_ref(pstate->bus));
    }

    struct NotifyCtx {
      std::shared_ptr<LinuxPeripheralState> state;
      uint64_t op_id;
      OnceCallback<bool> cb;
    };
    auto* ctx = new NotifyCtx{pstate, op_id, once};

    g_dbus_connection_call(
        bus, kBluezBusName, char_path.c_str(), kGattCharInterface,
        enabled ? "StartNotify" : "StopNotify", nullptr, nullptr, G_DBUS_CALL_FLAGS_NONE, 15000,
        nullptr,
        [](GObject* source, GAsyncResult* res, gpointer user_data) {
          std::unique_ptr<NotifyCtx> c(static_cast<NotifyCtx*>(user_data));
          GError* err = nullptr;
          GVariant* reply =
              g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), res, &err);
          const bool ok = (reply != nullptr && err == nullptr);
          if (reply) g_variant_unref(reply);
          if (err) g_error_free(err);
          c->state->gatt_queue->Complete(c->op_id, [cb = c->cb, ok]() {
            cb.InvokeOnMainThread(ok);
          });
        },
        ctx);
    g_object_unref(bus);
    return true;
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
    state->UnsubscribeAndClose();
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
  std::lock_guard<std::mutex> lock(state->mutex);
  state->EnsureBusAndAdapterLocked();
  return state->adapter_state;
}

bool BleCentralManager::StartScan(const std::vector<std::string>& service_uuids) {
  std::vector<std::string> normalized = NormalizeBleUuidList(service_uuids);
  if (!service_uuids.empty() && normalized.empty()) {
    return false;
  }

  auto state = pimpl_->state();
  GDBusConnection* bus = nullptr;
  std::string adapter_path;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->EnsureBusAndAdapterLocked() || state->adapter_state != BleAdapterState::PoweredOn) {
      return false;
    }
    bus = G_DBUS_CONNECTION(g_object_ref(state->bus));
    adapter_path = state->adapter_path;
    state->scan_filter_uuids = normalized;
  }

  // Apply LE discovery filter.
  GVariantBuilder filter_dict;
  g_variant_builder_init(&filter_dict, G_VARIANT_TYPE("a{sv}"));
  g_variant_builder_add(&filter_dict, "{sv}", "Transport", g_variant_new_string("le"));
  if (!normalized.empty()) {
    GVariantBuilder uuid_arr;
    g_variant_builder_init(&uuid_arr, G_VARIANT_TYPE("as"));
    for (const auto& u : normalized) {
      g_variant_builder_add(&uuid_arr, "s", u.c_str());
    }
    g_variant_builder_add(&filter_dict, "{sv}", "UUIDs", g_variant_builder_end(&uuid_arr));
  }
  GError* err = nullptr;
  GVariant* f_reply = g_dbus_connection_call_sync(
      bus, kBluezBusName, adapter_path.c_str(), kAdapterInterface, "SetDiscoveryFilter",
      g_variant_new("(a{sv})", &filter_dict), nullptr, G_DBUS_CALL_FLAGS_NONE, 3000, nullptr, &err);
  if (f_reply) g_variant_unref(f_reply);
  if (err) {
    g_error_free(err);
    err = nullptr;
  }

  GVariant* s_reply = g_dbus_connection_call_sync(
      bus, kBluezBusName, adapter_path.c_str(), kAdapterInterface, "StartDiscovery", nullptr,
      nullptr, G_DBUS_CALL_FLAGS_NONE, 3000, nullptr, &err);
  g_object_unref(bus);
  if (!s_reply) {
    if (err) g_error_free(err);
    return false;
  }
  g_variant_unref(s_reply);

  std::lock_guard<std::mutex> lock(state->mutex);
  state->is_scanning = true;
  return true;
}

void BleCentralManager::StopScan() {
  auto state = pimpl_->state();
  GDBusConnection* bus = nullptr;
  std::string adapter_path;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->is_scanning = false;
    state->scan_filter_uuids.clear();
    if (state->bus && !state->adapter_path.empty()) {
      bus = G_DBUS_CONNECTION(g_object_ref(state->bus));
      adapter_path = state->adapter_path;
    }
  }
  if (bus) {
    GError* err = nullptr;
    GVariant* reply = g_dbus_connection_call_sync(
        bus, kBluezBusName, adapter_path.c_str(), kAdapterInterface, "StopDiscovery", nullptr,
        nullptr, G_DBUS_CALL_FLAGS_NONE, 3000, nullptr, &err);
    if (reply) g_variant_unref(reply);
    if (err) g_error_free(err);
    g_object_unref(bus);
  }
}

bool BleCentralManager::IsScanning() const {
  auto state = pimpl_->state();
  std::lock_guard<std::mutex> lock(state->mutex);
  return state->is_scanning;
}

std::shared_ptr<BlePeripheral> BleCentralManager::GetPeripheral(
    const std::string& identifier) const {
  const std::string id = UppercaseAddress(ble_detail::TrimAscii(identifier));
  uint64_t parsed_addr = 0;
  if (id.empty() || !ble_detail::ParseBluetoothAddress(id, parsed_addr)) {
    return nullptr;
  }
  auto state = pimpl_->state();
  std::lock_guard<std::mutex> lock(state->mutex);
  auto it = state->peripherals_by_id.find(id);
  if (it != state->peripherals_by_id.end()) {
    return it->second;
  }
  state->EnsureBusAndAdapterLocked();
  it = state->peripherals_by_id.find(id);
  return it != state->peripherals_by_id.end() ? it->second : nullptr;
}

std::vector<std::shared_ptr<BlePeripheral>> BleCentralManager::GetConnectedPeripherals() const {
  auto state = pimpl_->state();
  std::vector<std::shared_ptr<BlePeripheral>> all;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    all.reserve(state->peripherals_by_id.size());
    for (const auto& entry : state->peripherals_by_id) {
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
  auto state = pimpl_->state();
  std::lock_guard<std::mutex> lock(state->mutex);
  (void)state->EnsureBusAndAdapterLocked();
}

void BleCentralManager::StopEventListening() {}

}  // namespace nativeapi
