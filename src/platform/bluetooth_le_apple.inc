#import <Foundation/Foundation.h>
#import <TargetConditionals.h>

#ifndef NATIVEAPI_APPLE_PERMISSION_BLUETOOTH
#define NATIVEAPI_APPLE_PERMISSION_BLUETOOTH 1
#endif

#if !TARGET_OS_IPHONE || NATIVEAPI_APPLE_PERMISSION_BLUETOOTH

#import <CoreBluetooth/CoreBluetooth.h>

asm(".linker_option \"-framework\", \"CoreBluetooth\"");

#include <dispatch/dispatch.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../bluetooth_le.h"
#include "../bluetooth_le_helpers.h"
#include "../foundation/log.h"

namespace nativeapi {
namespace {

using ble_detail::Base64Decode;
using ble_detail::Base64Encode;
using ble_detail::BleGattOperationQueue;
using ble_detail::DeliverOnMainThread;
using ble_detail::kDefaultBleMtu;
using ble_detail::kDefaultGattOpTimeout;
using ble_detail::NormalizeBleUuid;
using ble_detail::NormalizeBleUuidList;
using ble_detail::OnceCallback;
using ble_detail::ToLowerAscii;

#if __has_feature(objc_arc)
template <typename T>
inline T ObjcRetain(T obj) {
  return obj;
}
template <typename T>
inline void ObjcRelease(T) {}
inline void ReleaseDispatchQueue(dispatch_queue_t) {}
#else
template <typename T>
inline T ObjcRetain(T obj) {
  return [obj retain];
}
template <typename T>
inline void ObjcRelease(T obj) {
  [obj release];
}
inline void ReleaseDispatchQueue(dispatch_queue_t& queue) {
  if (queue) {
    dispatch_release(queue);
    queue = nullptr;
  }
}
#endif

std::string NSStringToStd(NSString* str) {
  if (!str) {
    return {};
  }
  const char* utf8 = [str UTF8String];
  return utf8 ? std::string(utf8) : std::string();
}

NSString* StdToNSString(const std::string& str) {
  return [NSString stringWithUTF8String:str.c_str()];
}

std::string NormalizeCBUUID(CBUUID* uuid) {
  if (!uuid) {
    return {};
  }
  return NormalizeBleUuid(NSStringToStd(uuid.UUIDString));
}

bool HasInfoPlistUsageKey(const char* key) {
  @autoreleasepool {
    NSString* ns_key = [NSString stringWithUTF8String:key];
    if (!ns_key) {
      return false;
    }
    id value = [[NSBundle mainBundle] objectForInfoDictionaryKey:ns_key];
    return [value isKindOfClass:[NSString class]] && [(NSString*)value length] > 0;
  }
}

bool HasAppleBluetoothUsageDescription() {
#if TARGET_OS_IPHONE
  return HasInfoPlistUsageKey("NSBluetoothAlwaysUsageDescription") ||
         HasInfoPlistUsageKey("NSBluetoothPeripheralUsageDescription");
#else
  @autoreleasepool {
    NSBundle* bundle = [NSBundle mainBundle];
    const bool is_app_bundle = bundle.bundleIdentifier.length > 0 &&
                               [bundle.bundleURL.pathExtension isEqualToString:@"app"];
    if (!is_app_bundle) {
      return true;
    }
    return HasInfoPlistUsageKey("NSBluetoothAlwaysUsageDescription") ||
           HasInfoPlistUsageKey("NSBluetoothPeripheralUsageDescription");
  }
#endif
}

bool IsAppleBluetoothDeniedOrRestricted() {
  if (@available(macOS 10.15, iOS 13.1, *)) {
    const CBManagerAuthorization auth = CBManager.authorization;
    return auth == CBManagerAuthorizationDenied || auth == CBManagerAuthorizationRestricted;
  }
  return false;
}

BleAdapterState MapCBManagerState(CBManagerState state) {
  switch (state) {
    case CBManagerStatePoweredOn:
      return BleAdapterState::PoweredOn;
    case CBManagerStatePoweredOff:
      return BleAdapterState::PoweredOff;
    case CBManagerStateUnauthorized:
      return BleAdapterState::Unauthorized;
    case CBManagerStateUnsupported:
      return BleAdapterState::Unsupported;
    case CBManagerStateUnknown:
    case CBManagerStateResetting:
    default:
      return BleAdapterState::Unknown;
  }
}

NSArray<CBUUID*>* BuildCBUUIDArray(const std::vector<std::string>& uuids) {
  if (uuids.empty()) {
    return nil;
  }
  NSMutableArray<CBUUID*>* list = [NSMutableArray arrayWithCapacity:uuids.size()];
  for (const auto& raw : uuids) {
    const std::string norm = NormalizeBleUuid(raw);
    if (norm.empty()) {
      continue;
    }
    NSString* ns = StdToNSString(norm);
    if (!ns) {
      continue;
    }
    @try {
      CBUUID* cb_uuid = [CBUUID UUIDWithString:ns];
      if (cb_uuid) {
        [list addObject:cb_uuid];
      }
    } @catch (NSException*) {
      // Ignore malformed UUIDs cleanly.
    }
  }
  return list;
}

std::string CharacteristicMatchKey(const std::string& service_uuid,
                                   const std::string& char_uuid) {
  return service_uuid + "|" + char_uuid;
}

}  // namespace

struct AppleCentralState;
struct ApplePeripheralState;

}  // namespace nativeapi

@interface NativeApiBlePeripheralDelegate : NSObject <CBPeripheralDelegate> {
 @public
  std::weak_ptr<nativeapi::ApplePeripheralState> _state;
}
@end

@interface NativeApiBleCentralDelegate : NSObject <CBCentralManagerDelegate> {
 @public
  std::weak_ptr<nativeapi::AppleCentralState> _state;
}
@end

namespace nativeapi {

struct ApplePeripheralState : public std::enable_shared_from_this<ApplePeripheralState> {
  mutable std::mutex mutex;
  std::weak_ptr<BlePeripheral> weak_owner;
  std::weak_ptr<AppleCentralState> central_state;
  CBPeripheral* peripheral = nil;
  NativeApiBlePeripheralDelegate* delegate = nil;
  std::shared_ptr<BleGattOperationQueue> gatt_queue = BleGattOperationQueue::Create(true);

  std::string identifier;
  std::string name;
  int rssi = 0;
  BleConnectionState connection_state = BleConnectionState::Disconnected;
  int mtu = kDefaultBleMtu;

  std::vector<OnceCallback<bool>> pending_connect_callbacks;

  // Pending result callbacks for the active serialized GATT op.
  OnceCallback<bool, const std::vector<std::string>&> active_services_cb{nullptr};
  OnceCallback<bool, const std::vector<std::string>&> active_chars_cb{nullptr};
  OnceCallback<bool, const std::string&> active_read_cb{nullptr};
  OnceCallback<bool> active_write_cb{nullptr};
  OnceCallback<bool> active_notify_cb{nullptr};

  ~ApplePeripheralState() {
    if (peripheral) {
      peripheral.delegate = nil;
      ObjcRelease(peripheral);
      peripheral = nil;
    }
    if (delegate) {
      delegate->_state.reset();
      ObjcRelease(delegate);
      delegate = nil;
    }
  }

  CBService* FindServiceLocked(const std::string& norm_service_uuid) const {
    if (!peripheral || norm_service_uuid.empty()) {
      return nil;
    }
    for (CBService* svc in peripheral.services) {
      if (NormalizeCBUUID(svc.UUID) == norm_service_uuid) {
        return svc;
      }
    }
    return nil;
  }

  CBCharacteristic* FindCharacteristicLocked(const std::string& norm_service_uuid,
                                             const std::string& norm_char_uuid) const {
    CBService* svc = FindServiceLocked(norm_service_uuid);
    if (!svc || norm_char_uuid.empty()) {
      return nil;
    }
    for (CBCharacteristic* ch in svc.characteristics) {
      if (NormalizeCBUUID(ch.UUID) == norm_char_uuid) {
        return ch;
      }
    }
    return nil;
  }

  void UpdateMtuLocked() {
    if (!peripheral || connection_state != BleConnectionState::Connected) {
      mtu = kDefaultBleMtu;
      return;
    }
    if (@available(macOS 10.12, iOS 9.0, *)) {
      const NSUInteger max_len =
          [peripheral maximumWriteValueLengthForType:CBCharacteristicWriteWithoutResponse];
      if (max_len > 0) {
        // ATT Write Command overhead is 3 bytes; ATT_MTU = max_write_len + 3.
        mtu = static_cast<int>(max_len) + 3;
      }
    }
  }

  void EmitConnectionStateAsync(BleConnectionState new_state) {
    std::weak_ptr<ApplePeripheralState> weak_self = shared_from_this();
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (connection_state == new_state) {
        return;
      }
      connection_state = new_state;
      UpdateMtuLocked();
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
    std::weak_ptr<ApplePeripheralState> weak_self = shared_from_this();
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

struct AppleCentralState : public std::enable_shared_from_this<AppleCentralState> {
  mutable std::mutex mutex;
  BleCentralManager* owner = nullptr;
  dispatch_queue_t cb_queue = nullptr;
  CBCentralManager* central = nil;
  NativeApiBleCentralDelegate* delegate = nil;

  BleAdapterState adapter_state = BleAdapterState::Unknown;
  bool is_scanning = false;
  bool pending_scan = false;
  std::vector<std::string> pending_scan_uuids;
  std::unordered_map<std::string, std::shared_ptr<BlePeripheral>> peripherals;

  ~AppleCentralState() {
    if (central) {
      central.delegate = nil;
      ObjcRelease(central);
      central = nil;
    }
    if (delegate) {
      delegate->_state.reset();
      ObjcRelease(delegate);
      delegate = nil;
    }
    ReleaseDispatchQueue(cb_queue);
  }

  bool EnsureCentralLocked() {
    if (central) {
      return true;
    }
    if (!HasAppleBluetoothUsageDescription()) {
      NATIVEAPI_LOG_ERROR("BleCentralManager",
                          "Missing NSBluetoothAlwaysUsageDescription in Info.plist");
      adapter_state = BleAdapterState::Unauthorized;
      return false;
    }
    if (IsAppleBluetoothDeniedOrRestricted()) {
      adapter_state = BleAdapterState::Unauthorized;
      return false;
    }
    cb_queue = dispatch_queue_create("dev.nativeapi.ble.central", DISPATCH_QUEUE_SERIAL);
    delegate = [[NativeApiBleCentralDelegate alloc] init];
    delegate->_state = shared_from_this();
    NSDictionary* options = @{CBCentralManagerOptionShowPowerAlertKey : @NO};
    central = [[CBCentralManager alloc] initWithDelegate:delegate queue:cb_queue options:options];
    adapter_state = MapCBManagerState(central.state);
    return central != nil;
  }

  std::shared_ptr<BlePeripheral> FindOrCreatePeripheral(CBPeripheral* cb_peripheral,
                                                        NSString* adv_name,
                                                        int rssi);
  void NotifyAdapterStateAsync(BleAdapterState new_state);
  void NotifyPeripheralDiscoveredAsync(std::shared_ptr<BlePeripheral> peripheral,
                                       int rssi,
                                       std::vector<std::string> service_uuids);
};

class BlePeripheral::Impl {
 public:
  explicit Impl(std::shared_ptr<ApplePeripheralState> state) : state_(std::move(state)) {}

  std::shared_ptr<ApplePeripheralState> state() const { return state_; }

 private:
  std::shared_ptr<ApplePeripheralState> state_;
};

namespace detail {
struct BlePeripheralAccess {
  static std::shared_ptr<BlePeripheral> Make(std::shared_ptr<ApplePeripheralState> pstate) {
    auto impl = std::make_unique<BlePeripheral::Impl>(pstate);
    auto wrapped = std::shared_ptr<BlePeripheral>(new BlePeripheral(std::move(impl)));
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      pstate->weak_owner = wrapped;
    }
    return wrapped;
  }

  static std::shared_ptr<ApplePeripheralState> StateOf(const BlePeripheral& peripheral) {
    return peripheral.pimpl_ ? peripheral.pimpl_->state() : nullptr;
  }
};
}  // namespace detail

class BleCentralManager::Impl {
 public:
  Impl() : state_(std::make_shared<AppleCentralState>()) {}

  std::shared_ptr<AppleCentralState> state() const { return state_; }

 private:
  std::shared_ptr<AppleCentralState> state_;
};

std::shared_ptr<BlePeripheral> AppleCentralState::FindOrCreatePeripheral(
    CBPeripheral* cb_peripheral,
    NSString* adv_name,
    int rssi) {
  if (!cb_peripheral) {
    return nullptr;
  }
  const std::string id = ToLowerAscii(NSStringToStd(cb_peripheral.identifier.UUIDString));
  if (id.empty()) {
    return nullptr;
  }
  std::string resolved_name = NSStringToStd(adv_name);
  if (resolved_name.empty()) {
    resolved_name = NSStringToStd(cb_peripheral.name);
  }

  std::shared_ptr<BlePeripheral> result;
  {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = peripherals.find(id);
    if (it != peripherals.end()) {
      result = it->second;
    } else {
      auto pstate = std::make_shared<ApplePeripheralState>();
      pstate->central_state = shared_from_this();
      pstate->identifier = id;
      pstate->name = resolved_name;
      pstate->rssi = rssi;
      pstate->peripheral = ObjcRetain(cb_peripheral);
      pstate->delegate = [[NativeApiBlePeripheralDelegate alloc] init];
      pstate->delegate->_state = pstate;
      pstate->peripheral.delegate = pstate->delegate;

      result = detail::BlePeripheralAccess::Make(pstate);
      peripherals[id] = result;
      return result;
    }
  }

  // Update metadata on existing cached peripheral.
  if (result) {
    auto pstate = detail::BlePeripheralAccess::StateOf(*result);
    if (pstate) {
      std::lock_guard<std::mutex> plock(pstate->mutex);
      if (!resolved_name.empty()) {
        pstate->name = resolved_name;
      }
      if (rssi != 0) {
        pstate->rssi = rssi;
      }
      if (pstate->peripheral != cb_peripheral) {
        if (pstate->peripheral) {
          pstate->peripheral.delegate = nil;
          ObjcRelease(pstate->peripheral);
        }
        pstate->peripheral = ObjcRetain(cb_peripheral);
        pstate->peripheral.delegate = pstate->delegate;
      }
    }
  }
  return result;
}

void AppleCentralState::NotifyAdapterStateAsync(BleAdapterState new_state) {
  std::weak_ptr<AppleCentralState> weak_self = shared_from_this();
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

void AppleCentralState::NotifyPeripheralDiscoveredAsync(std::shared_ptr<BlePeripheral> peripheral,
                                                        int rssi,
                                                        std::vector<std::string> service_uuids) {
  std::weak_ptr<AppleCentralState> weak_self = shared_from_this();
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

}  // namespace nativeapi

@implementation NativeApiBleCentralDelegate

- (void)centralManagerDidUpdateState:(CBCentralManager*)central {
  @autoreleasepool {
    auto state = _state.lock();
    if (!state) return;

    const nativeapi::BleAdapterState mapped = nativeapi::MapCBManagerState(central.state);
    bool should_start_pending_scan = false;
    std::vector<std::string> scan_uuids;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->adapter_state = mapped;
      if (mapped == nativeapi::BleAdapterState::PoweredOn && state->pending_scan) {
        should_start_pending_scan = true;
        scan_uuids = state->pending_scan_uuids;
        state->pending_scan = false;
        state->is_scanning = true;
      } else if (mapped != nativeapi::BleAdapterState::PoweredOn &&
                 mapped != nativeapi::BleAdapterState::Unknown) {
        state->pending_scan = false;
        state->is_scanning = false;
      }
    }

    if (should_start_pending_scan) {
      NSArray<CBUUID*>* cb_uuids = nativeapi::BuildCBUUIDArray(scan_uuids);
      [central scanForPeripheralsWithServices:cb_uuids
                                      options:@{CBCentralManagerScanOptionAllowDuplicatesKey : @YES}];
    }

    state->NotifyAdapterStateAsync(mapped);
  }
}

- (void)centralManager:(CBCentralManager*)central
 didDiscoverPeripheral:(CBPeripheral*)peripheral
     advertisementData:(NSDictionary<NSString*, id>*)advertisementData
                  RSSI:(NSNumber*)RSSI {
  @autoreleasepool {
    (void)central;
    auto state = _state.lock();
    if (!state || !peripheral) return;

    const int rssi_val = RSSI ? [RSSI intValue] : 0;
    NSString* local_name = advertisementData[CBAdvertisementDataLocalNameKey];
    std::vector<std::string> advertised_uuids;
    NSArray<CBUUID*>* raw_uuids = advertisementData[CBAdvertisementDataServiceUUIDsKey];
    if ([raw_uuids isKindOfClass:[NSArray class]]) {
      for (CBUUID* u in raw_uuids) {
        std::string norm = nativeapi::NormalizeCBUUID(u);
        if (!norm.empty()) {
          advertised_uuids.push_back(std::move(norm));
        }
      }
    }
    advertised_uuids = nativeapi::NormalizeBleUuidList(advertised_uuids);

    auto wrapped = state->FindOrCreatePeripheral(peripheral, local_name, rssi_val);
    if (wrapped) {
      state->NotifyPeripheralDiscoveredAsync(std::move(wrapped), rssi_val,
                                             std::move(advertised_uuids));
    }
  }
}

- (void)centralManager:(CBCentralManager*)central didConnectPeripheral:(CBPeripheral*)peripheral {
  @autoreleasepool {
    (void)central;
    auto state = _state.lock();
    if (!state || !peripheral) return;

    const std::string id =
        nativeapi::ToLowerAscii(nativeapi::NSStringToStd(peripheral.identifier.UUIDString));
    std::shared_ptr<nativeapi::BlePeripheral> wrapped;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      auto it = state->peripherals.find(id);
      if (it != state->peripherals.end()) {
        wrapped = it->second;
      }
    }
    if (!wrapped) return;

    auto pstate = nativeapi::detail::BlePeripheralAccess::StateOf(*wrapped);
    if (!pstate) return;
    pstate->EmitConnectionStateAsync(nativeapi::BleConnectionState::Connected);
    pstate->ResolveConnectCallbacks(true);
  }
}

- (void)centralManager:(CBCentralManager*)central
    didFailToConnectPeripheral:(CBPeripheral*)peripheral
                         error:(NSError*)error {
  @autoreleasepool {
    (void)central;
    (void)error;
    auto state = _state.lock();
    if (!state || !peripheral) return;

    const std::string id =
        nativeapi::ToLowerAscii(nativeapi::NSStringToStd(peripheral.identifier.UUIDString));
    std::shared_ptr<nativeapi::BlePeripheral> wrapped;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      auto it = state->peripherals.find(id);
      if (it != state->peripherals.end()) {
        wrapped = it->second;
      }
    }
    if (!wrapped) return;

    auto pstate = nativeapi::detail::BlePeripheralAccess::StateOf(*wrapped);
    if (!pstate) return;
    pstate->gatt_queue->FailAllAndReset();
    pstate->EmitConnectionStateAsync(nativeapi::BleConnectionState::Disconnected);
    pstate->ResolveConnectCallbacks(false);
  }
}

- (void)centralManager:(CBCentralManager*)central
    didDisconnectPeripheral:(CBPeripheral*)peripheral
                      error:(NSError*)error {
  @autoreleasepool {
    (void)central;
    (void)error;
    auto state = _state.lock();
    if (!state || !peripheral) return;

    const std::string id =
        nativeapi::ToLowerAscii(nativeapi::NSStringToStd(peripheral.identifier.UUIDString));
    std::shared_ptr<nativeapi::BlePeripheral> wrapped;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      auto it = state->peripherals.find(id);
      if (it != state->peripherals.end()) {
        wrapped = it->second;
      }
    }
    if (!wrapped) return;

    auto pstate = nativeapi::detail::BlePeripheralAccess::StateOf(*wrapped);
    if (!pstate) return;
    pstate->gatt_queue->FailAllAndReset();
    pstate->EmitConnectionStateAsync(nativeapi::BleConnectionState::Disconnected);
    pstate->ResolveConnectCallbacks(false);
  }
}

@end

@implementation NativeApiBlePeripheralDelegate

- (void)peripheral:(CBPeripheral*)peripheral didDiscoverServices:(NSError*)error {
  @autoreleasepool {
    auto pstate = _state.lock();
    if (!pstate) return;

    std::vector<std::string> uuids;
    const bool ok = (error == nil);
    if (ok) {
      for (CBService* svc in peripheral.services) {
        std::string norm = nativeapi::NormalizeCBUUID(svc.UUID);
        if (!norm.empty()) {
          uuids.push_back(std::move(norm));
        }
      }
      uuids = nativeapi::NormalizeBleUuidList(uuids);
    }

    pstate->gatt_queue->CompleteCurrentMatching(
        "discover_services", "",
        [pstate, ok, uuids = std::move(uuids)]() {
          nativeapi::OnceCallback<bool, const std::vector<std::string>&> cb{nullptr};
          {
            std::lock_guard<std::mutex> lock(pstate->mutex);
            cb = std::move(pstate->active_services_cb);
          }
          cb.InvokeOnMainThread(ok, uuids);
        });
  }
}

- (void)peripheral:(CBPeripheral*)peripheral
    didDiscoverCharacteristicsForService:(CBService*)service
                                   error:(NSError*)error {
  @autoreleasepool {
    (void)peripheral;
    auto pstate = _state.lock();
    if (!pstate || !service) return;

    const std::string norm_svc = nativeapi::NormalizeCBUUID(service.UUID);
    std::vector<std::string> uuids;
    const bool ok = (error == nil);
    if (ok) {
      for (CBCharacteristic* ch in service.characteristics) {
        std::string norm = nativeapi::NormalizeCBUUID(ch.UUID);
        if (!norm.empty()) {
          uuids.push_back(std::move(norm));
        }
      }
      uuids = nativeapi::NormalizeBleUuidList(uuids);
    }

    pstate->gatt_queue->CompleteCurrentMatching(
        "discover_characteristics", norm_svc,
        [pstate, ok, uuids = std::move(uuids)]() {
          nativeapi::OnceCallback<bool, const std::vector<std::string>&> cb{nullptr};
          {
            std::lock_guard<std::mutex> lock(pstate->mutex);
            cb = std::move(pstate->active_chars_cb);
          }
          cb.InvokeOnMainThread(ok, uuids);
        });
  }
}

- (void)peripheral:(CBPeripheral*)peripheral
    didUpdateValueForCharacteristic:(CBCharacteristic*)characteristic
                              error:(NSError*)error {
  @autoreleasepool {
    (void)peripheral;
    auto pstate = _state.lock();
    if (!pstate || !characteristic) return;

    const std::string norm_svc = nativeapi::NormalizeCBUUID(characteristic.service.UUID);
    const std::string norm_ch = nativeapi::NormalizeCBUUID(characteristic.UUID);
    const std::string match_key = nativeapi::CharacteristicMatchKey(norm_svc, norm_ch);
    const bool ok = (error == nil);

    std::string encoded;
    if (ok && characteristic.value && characteristic.value.length > 0) {
      encoded = nativeapi::Base64Encode(
          static_cast<const uint8_t*>(characteristic.value.bytes), characteristic.value.length);
    }

    const bool matched_read = pstate->gatt_queue->CompleteCurrentMatching(
        "read", match_key,
        [pstate, ok, encoded]() {
          nativeapi::OnceCallback<bool, const std::string&> cb{nullptr};
          {
            std::lock_guard<std::mutex> lock(pstate->mutex);
            cb = std::move(pstate->active_read_cb);
          }
          cb.InvokeOnMainThread(ok, ok ? encoded : std::string());
        });

    if (!matched_read && ok) {
      pstate->EmitCharacteristicChangedAsync(norm_svc, norm_ch, std::move(encoded));
    }
  }
}

- (void)peripheral:(CBPeripheral*)peripheral
    didWriteValueForCharacteristic:(CBCharacteristic*)characteristic
                             error:(NSError*)error {
  @autoreleasepool {
    (void)peripheral;
    auto pstate = _state.lock();
    if (!pstate || !characteristic) return;

    const std::string norm_svc = nativeapi::NormalizeCBUUID(characteristic.service.UUID);
    const std::string norm_ch = nativeapi::NormalizeCBUUID(characteristic.UUID);
    const std::string match_key = nativeapi::CharacteristicMatchKey(norm_svc, norm_ch);
    const bool ok = (error == nil);

    pstate->gatt_queue->CompleteCurrentMatching("write", match_key, [pstate, ok]() {
      nativeapi::OnceCallback<bool> cb{nullptr};
      {
        std::lock_guard<std::mutex> lock(pstate->mutex);
        cb = std::move(pstate->active_write_cb);
      }
      cb.InvokeOnMainThread(ok);
    });
  }
}

- (void)peripheral:(CBPeripheral*)peripheral
    didUpdateNotificationStateForCharacteristic:(CBCharacteristic*)characteristic
                                          error:(NSError*)error {
  @autoreleasepool {
    (void)peripheral;
    auto pstate = _state.lock();
    if (!pstate || !characteristic) return;

    const std::string norm_svc = nativeapi::NormalizeCBUUID(characteristic.service.UUID);
    const std::string norm_ch = nativeapi::NormalizeCBUUID(characteristic.UUID);
    const std::string match_key = nativeapi::CharacteristicMatchKey(norm_svc, norm_ch);
    const bool ok = (error == nil);

    pstate->gatt_queue->CompleteCurrentMatching("notify", match_key, [pstate, ok]() {
      nativeapi::OnceCallback<bool> cb{nullptr};
      {
        std::lock_guard<std::mutex> lock(pstate->mutex);
        cb = std::move(pstate->active_notify_cb);
      }
      cb.InvokeOnMainThread(ok);
    });
  }
}

@end

namespace nativeapi {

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
    if (pstate->peripheral) {
      pstate->peripheral.delegate = nil;
    }
    if (pstate->delegate) {
      pstate->delegate->_state.reset();
    }
  }
  pstate->gatt_queue->Shutdown();
  pstate->ResolveConnectCallbacks(false);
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
  auto cstate = pstate->central_state.lock();
  if (!cstate) {
    once.InvokeOnMainThread(false);
    return;
  }

  CBCentralManager* central = nil;
  CBPeripheral* peripheral = nil;
  {
    std::lock_guard<std::mutex> clock(cstate->mutex);
    if (!cstate->EnsureCentralLocked() || cstate->adapter_state != BleAdapterState::PoweredOn) {
      once.InvokeOnMainThread(false);
      return;
    }
    central = ObjcRetain(cstate->central);
  }

  bool already_connected = false;
  {
    std::lock_guard<std::mutex> plock(pstate->mutex);
    if (pstate->connection_state == BleConnectionState::Connected) {
      already_connected = true;
    } else {
      pstate->pending_connect_callbacks.push_back(once);
      peripheral = ObjcRetain(pstate->peripheral);
    }
  }

  if (already_connected) {
    ObjcRelease(central);
    once.InvokeOnMainThread(true);
    return;
  }

  if (!peripheral) {
    ObjcRelease(central);
    pstate->ResolveConnectCallbacks(false);
    return;
  }

  pstate->EmitConnectionStateAsync(BleConnectionState::Connecting);
  @autoreleasepool {
    [central connectPeripheral:peripheral options:nil];
  }
  ObjcRelease(peripheral);
  ObjcRelease(central);
}

void BlePeripheral::Disconnect() {
  auto pstate = pimpl_->state();
  auto cstate = pstate->central_state.lock();

  CBPeripheral* peripheral = nil;
  bool should_cancel = false;
  {
    std::lock_guard<std::mutex> plock(pstate->mutex);
    if (pstate->connection_state == BleConnectionState::Connected ||
        pstate->connection_state == BleConnectionState::Connecting) {
      should_cancel = true;
      peripheral = ObjcRetain(pstate->peripheral);
    }
  }

  pstate->gatt_queue->FailAllAndReset();
  pstate->ResolveConnectCallbacks(false);

  if (should_cancel && cstate && peripheral) {
    CBCentralManager* central = nil;
    {
      std::lock_guard<std::mutex> clock(cstate->mutex);
      central = ObjcRetain(cstate->central);
    }
    if (central) {
      pstate->EmitConnectionStateAsync(BleConnectionState::Disconnecting);
      @autoreleasepool {
        [central cancelPeripheralConnection:peripheral];
      }
      ObjcRelease(central);
    } else {
      pstate->EmitConnectionStateAsync(BleConnectionState::Disconnected);
    }
  }
  if (peripheral) {
    ObjcRelease(peripheral);
  }
}

void BlePeripheral::DiscoverServices(
    std::function<void(bool, const std::vector<std::string>&)> callback) {
  OnceCallback<bool, const std::vector<std::string>&> once(std::move(callback));
  auto pstate = pimpl_->state();

  BleGattOperationQueue::Operation op;
  op.tag = "discover_services";
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, once](uint64_t) -> bool {
    CBPeripheral* peripheral = nil;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected || !pstate->peripheral) {
        return false;
      }
      pstate->active_services_cb = once;
      peripheral = ObjcRetain(pstate->peripheral);
    }
    @autoreleasepool {
      [peripheral discoverServices:nil];
    }
    ObjcRelease(peripheral);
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
  op.start = [pstate, norm_svc, once](uint64_t) -> bool {
    CBPeripheral* peripheral = nil;
    CBService* service = nil;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected || !pstate->peripheral) {
        return false;
      }
      service = pstate->FindServiceLocked(norm_svc);
      if (!service) {
        return false;
      }
      pstate->active_chars_cb = once;
      peripheral = ObjcRetain(pstate->peripheral);
      service = ObjcRetain(service);
    }
    @autoreleasepool {
      [peripheral discoverCharacteristics:nil forService:service];
    }
    ObjcRelease(service);
    ObjcRelease(peripheral);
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
  op.match_key = CharacteristicMatchKey(norm_svc, norm_ch);
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, norm_svc, norm_ch, once](uint64_t) -> bool {
    CBPeripheral* peripheral = nil;
    CBCharacteristic* characteristic = nil;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected || !pstate->peripheral) {
        return false;
      }
      characteristic = pstate->FindCharacteristicLocked(norm_svc, norm_ch);
      if (!characteristic) {
        return false;
      }
      pstate->active_read_cb = once;
      peripheral = ObjcRetain(pstate->peripheral);
      characteristic = ObjcRetain(characteristic);
    }
    @autoreleasepool {
      [peripheral readValueForCharacteristic:characteristic];
    }
    ObjcRelease(characteristic);
    ObjcRelease(peripheral);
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
  BleGattOperationQueue::Operation op;
  op.tag = "write";
  op.match_key = CharacteristicMatchKey(norm_svc, norm_ch);
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, norm_svc, norm_ch, decoded = std::move(decoded), with_response,
              once](uint64_t op_id) -> bool {
    CBPeripheral* peripheral = nil;
    CBCharacteristic* characteristic = nil;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected || !pstate->peripheral) {
        return false;
      }
      characteristic = pstate->FindCharacteristicLocked(norm_svc, norm_ch);
      if (!characteristic) {
        return false;
      }
      if (with_response) {
        pstate->active_write_cb = once;
      }
      peripheral = ObjcRetain(pstate->peripheral);
      characteristic = ObjcRetain(characteristic);
    }
    @autoreleasepool {
      NSData* data =
          [NSData dataWithBytes:decoded.empty() ? nullptr : decoded.data() length:decoded.size()];
      const CBCharacteristicWriteType write_type =
          with_response ? CBCharacteristicWriteWithResponse : CBCharacteristicWriteWithoutResponse;
      [peripheral writeValue:data forCharacteristic:characteristic type:write_type];
    }
    ObjcRelease(characteristic);
    ObjcRelease(peripheral);

    if (!with_response) {
      // Write-without-response does not trigger didWriteValueForCharacteristic:.
      pstate->gatt_queue->Complete(op_id, [once]() { once.InvokeOnMainThread(true); });
    }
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
  BleGattOperationQueue::Operation op;
  op.tag = "notify";
  op.match_key = CharacteristicMatchKey(norm_svc, norm_ch);
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, norm_svc, norm_ch, enabled, once](uint64_t) -> bool {
    CBPeripheral* peripheral = nil;
    CBCharacteristic* characteristic = nil;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected || !pstate->peripheral) {
        return false;
      }
      characteristic = pstate->FindCharacteristicLocked(norm_svc, norm_ch);
      if (!characteristic) {
        return false;
      }
      pstate->active_notify_cb = once;
      peripheral = ObjcRetain(pstate->peripheral);
      characteristic = ObjcRetain(characteristic);
    }
    @autoreleasepool {
      [peripheral setNotifyValue:(enabled ? YES : NO) forCharacteristic:characteristic];
    }
    ObjcRelease(characteristic);
    ObjcRelease(peripheral);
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
  if (!state) {
    return;
  }
  CBCentralManager* central = nil;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->owner = nullptr;
    state->is_scanning = false;
    state->pending_scan = false;
    if (state->central) {
      central = ObjcRetain(state->central);
      state->central.delegate = nil;
    }
    if (state->delegate) {
      state->delegate->_state.reset();
    }
  }
  if (central) {
    @autoreleasepool {
      [central stopScan];
    }
    ObjcRelease(central);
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
  if (!HasAppleBluetoothUsageDescription() || IsAppleBluetoothDeniedOrRestricted()) {
    state->adapter_state = BleAdapterState::Unauthorized;
    return state->adapter_state;
  }
  if (state->central) {
    state->adapter_state = MapCBManagerState(state->central.state);
  }
  return state->adapter_state;
}

bool BleCentralManager::StartScan(const std::vector<std::string>& service_uuids) {
  auto state = pimpl_->state();
  CBCentralManager* central = nil;
  bool start_now = false;
  std::vector<std::string> normalized = NormalizeBleUuidList(service_uuids);
  if (!service_uuids.empty() && normalized.empty()) {
    return false;
  }

  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->EnsureCentralLocked()) {
      return false;
    }
    state->adapter_state = MapCBManagerState(state->central.state);
    if (state->adapter_state == BleAdapterState::PoweredOn) {
      state->is_scanning = true;
      state->pending_scan = false;
      start_now = true;
      central = ObjcRetain(state->central);
    } else if (state->adapter_state == BleAdapterState::Unknown) {
      state->pending_scan = true;
      state->pending_scan_uuids = normalized;
      state->is_scanning = true;
      return true;
    } else {
      return false;
    }
  }

  if (start_now && central) {
    @autoreleasepool {
      NSArray<CBUUID*>* cb_uuids = BuildCBUUIDArray(normalized);
      [central scanForPeripheralsWithServices:cb_uuids
                                      options:@{CBCentralManagerScanOptionAllowDuplicatesKey : @YES}];
    }
    ObjcRelease(central);
    return true;
  }
  return false;
}

void BleCentralManager::StopScan() {
  auto state = pimpl_->state();
  CBCentralManager* central = nil;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->pending_scan = false;
    state->pending_scan_uuids.clear();
    state->is_scanning = false;
    if (state->central) {
      central = ObjcRetain(state->central);
    }
  }
  if (central) {
    @autoreleasepool {
      [central stopScan];
    }
    ObjcRelease(central);
  }
}

bool BleCentralManager::IsScanning() const {
  auto state = pimpl_->state();
  std::lock_guard<std::mutex> lock(state->mutex);
  return state->is_scanning;
}

std::shared_ptr<BlePeripheral> BleCentralManager::GetPeripheral(
    const std::string& identifier) const {
  const std::string key = ToLowerAscii(ble_detail::TrimAscii(identifier));
  if (key.empty()) {
    return nullptr;
  }
  auto state = pimpl_->state();
  CBCentralManager* central = nil;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    auto it = state->peripherals.find(key);
    if (it != state->peripherals.end()) {
      return it->second;
    }
    if (state->central) {
      central = ObjcRetain(state->central);
    }
  }
  if (!central) {
    return nullptr;
  }

  std::shared_ptr<BlePeripheral> found;
  @autoreleasepool {
    NSUUID* ns_uuid = [[NSUUID alloc] initWithUUIDString:StdToNSString(key)];
    if (ns_uuid) {
      NSArray<CBPeripheral*>* list = [central retrievePeripheralsWithIdentifiers:@[ ns_uuid ]];
      if (list.count > 0) {
        found = state->FindOrCreatePeripheral(list.firstObject, nil, 0);
      }
      ObjcRelease(ns_uuid);
    }
  }
  ObjcRelease(central);
  return found;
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
  auto state = pimpl_->state();
  std::lock_guard<std::mutex> lock(state->mutex);
  (void)state->EnsureCentralLocked();
}

void BleCentralManager::StopEventListening() {}

}  // namespace nativeapi

#else  // TARGET_OS_IPHONE && !NATIVEAPI_APPLE_PERMISSION_BLUETOOTH

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../bluetooth_le.h"
#include "../bluetooth_le_helpers.h"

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

#endif  // !TARGET_OS_IPHONE || NATIVEAPI_APPLE_PERMISSION_BLUETOOTH
