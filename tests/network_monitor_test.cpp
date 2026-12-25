#include <cassert>
#include <iostream>
#include <vector>

#include "../src/capi/network_monitor_c.h"
#include "../src/network_monitor.h"
#include "../src/network_monitor_impl.h"

namespace {

using namespace nativeapi;
using namespace nativeapi::network_monitor_internal;

void TestDefaultPodValues() {
  NetworkState state{};
  assert(state.connectivity == NetworkConnectivity::Unknown);
  assert(state.primary_transport == NetworkTransport::None);
  assert(state.cellular_generation == CellularGeneration::Unknown);
  assert(!state.is_online);
  assert(!state.is_metered);
  assert(!state.is_constrained);
  assert(!state.is_vpn_active);

  NetworkChangedEvent event(state);
  assert(event.GetTypeName() == "NetworkChangedEvent");
  assert(StatesEqual(event.GetState(), state));

  NetworkEvent base_event;
  assert(base_event.GetTypeName() == "NetworkEvent");
}

void TestTransportNormalizationAndPriority() {
  // Duplicates and None are stripped, and physical transports take priority over VPN.
  auto normalized = NormalizeTransports({
      NetworkTransport::None,
      NetworkTransport::Vpn,
      NetworkTransport::Wifi,
      NetworkTransport::Vpn,
      NetworkTransport::Ethernet,
      NetworkTransport::Wifi,
  });
  assert(normalized.size() == 3);
  assert(normalized[0] == NetworkTransport::Ethernet);
  assert(normalized[1] == NetworkTransport::Wifi);
  assert(normalized[2] == NetworkTransport::Vpn);
  assert(ChoosePrimaryTransport(normalized) == NetworkTransport::Ethernet);

  // VPN over Wi-Fi -> Wi-Fi is primary.
  auto wifi_vpn = NormalizeTransports({NetworkTransport::Vpn, NetworkTransport::Wifi});
  assert(ChoosePrimaryTransport(wifi_vpn) == NetworkTransport::Wifi);

  // VPN-only -> VPN is primary.
  auto vpn_only = NormalizeTransports({NetworkTransport::Vpn});
  assert(ChoosePrimaryTransport(vpn_only) == NetworkTransport::Vpn);

  // Empty -> None.
  assert(ChoosePrimaryTransport({}) == NetworkTransport::None);
  assert(NormalizeTransports({NetworkTransport::None}).empty());
}

void TestDeduplicatorRssiJitterSuppression() {
  StateDeduplicator dedup;

  NetworkState wifi{};
  wifi.connectivity = NetworkConnectivity::Validated;
  wifi.primary_transport = NetworkTransport::Wifi;
  wifi.is_online = true;
  wifi.is_metered = false;
  wifi.is_constrained = false;
  wifi.is_vpn_active = false;

  // Seeding baseline prevents spurious initial change notification.
  dedup.Seed(wifi);
  assert(!dedup.Update(wifi));
  assert(!dedup.Update(wifi));

  // Simulated RSSI jitter with identical NetworkState fields is suppressed.
  for (int i = 0; i < 50; ++i) {
    assert(!dedup.Update(wifi));
  }

  // Switching to metered hotspot emits exactly once.
  NetworkState hotspot = wifi;
  hotspot.is_metered = true;
  assert(dedup.Update(hotspot));
  assert(!dedup.Update(hotspot));

  // Enabling Low Data Mode emits exactly once.
  NetworkState constrained = hotspot;
  constrained.is_constrained = true;
  assert(dedup.Update(constrained));
  assert(!dedup.Update(constrained));

  // Switching to cellular 5G emits exactly once.
  NetworkState cell5g = constrained;
  cell5g.primary_transport = NetworkTransport::Cellular;
  cell5g.cellular_generation = CellularGeneration::Gen5G;
  assert(dedup.Update(cell5g));
  assert(!dedup.Update(cell5g));

  // Enabling VPN emits exactly once.
  NetworkState with_vpn = cell5g;
  with_vpn.is_vpn_active = true;
  assert(dedup.Update(with_vpn));
  assert(!dedup.Update(with_vpn));

  // Airplane mode / offline emits exactly once.
  NetworkState offline{};
  offline.connectivity = NetworkConnectivity::None;
  offline.primary_transport = NetworkTransport::None;
  offline.is_online = false;
  assert(dedup.Update(offline));
  assert(!dedup.Update(offline));

  // Resetting baseline (Stop/Start cycle) re-arms without spurious first event.
  dedup.Reset();
  assert(!dedup.Update(offline));
  assert(dedup.Update(wifi));
}

void TestPlatformMappingHelpers() {
  // Android TelephonyManager NETWORK_TYPE_* mapping
  assert(MapAndroidTelephonyNetworkType(0) == CellularGeneration::Unknown);
  assert(MapAndroidTelephonyNetworkType(1) == CellularGeneration::Gen2G);   // GPRS
  assert(MapAndroidTelephonyNetworkType(2) == CellularGeneration::Gen2G);   // EDGE
  assert(MapAndroidTelephonyNetworkType(16) == CellularGeneration::Gen2G);  // GSM
  assert(MapAndroidTelephonyNetworkType(3) == CellularGeneration::Gen3G);   // UMTS
  assert(MapAndroidTelephonyNetworkType(15) == CellularGeneration::Gen3G);  // HSPAP
  assert(MapAndroidTelephonyNetworkType(13) == CellularGeneration::Gen4G);  // LTE
  assert(MapAndroidTelephonyNetworkType(19) == CellularGeneration::Gen4G);  // LTE_CA
  assert(MapAndroidTelephonyNetworkType(20) == CellularGeneration::Gen5G);  // NR

  // Apple CoreTelephony CTRadioAccessTechnology* mapping
  assert(MapAppleRadioAccessTechnology(nullptr) == CellularGeneration::Unknown);
  assert(MapAppleRadioAccessTechnology("") == CellularGeneration::Unknown);
  assert(MapAppleRadioAccessTechnology("CTRadioAccessTechnologyEdge") == CellularGeneration::Gen2G);
  assert(MapAppleRadioAccessTechnology("CTRadioAccessTechnologyWCDMA") == CellularGeneration::Gen3G);
  assert(MapAppleRadioAccessTechnology("CTRadioAccessTechnologyLTE") == CellularGeneration::Gen4G);
  assert(MapAppleRadioAccessTechnology("CTRadioAccessTechnologyNRNSA") == CellularGeneration::Gen5G);
  assert(MapAppleRadioAccessTechnology("CTRadioAccessTechnologyNR") == CellularGeneration::Gen5G);

  // VPN interface naming heuristics
  assert(IsVpnInterfaceName("utun0"));
  assert(IsVpnInterfaceName("ipsec0"));
  assert(IsVpnInterfaceName("ppp0"));
  assert(IsVpnInterfaceName("wg0"));
  assert(IsVpnInterfaceName("tun0"));
  assert(!IsVpnInterfaceName("en0"));
  assert(!IsVpnInterfaceName("lo0"));
  assert(!IsVpnInterfaceName(nullptr));

  // Windows interface & WWAN mapping
  assert(MapWindowsInterfaceType(6, false, false) == NetworkTransport::Ethernet);
  assert(MapWindowsInterfaceType(71, false, false) == NetworkTransport::Wifi);
  assert(MapWindowsInterfaceType(6, true, false) == NetworkTransport::Wifi);
  assert(MapWindowsInterfaceType(243, false, true) == NetworkTransport::Cellular);
  assert(MapWindowsInterfaceType(131, false, false) == NetworkTransport::Vpn);
  assert(MapWindowsInterfaceType(24, false, false) == NetworkTransport::Loopback);
  assert(MapWindowsWwanDataClass(0x00000001u) == CellularGeneration::Gen2G);
  assert(MapWindowsWwanDataClass(0x00000008u) == CellularGeneration::Gen3G);
  assert(MapWindowsWwanDataClass(0x00000020u) == CellularGeneration::Gen4G);
  assert(MapWindowsWwanDataClass(0u) == CellularGeneration::Unknown);
}

void TestLiveSingletonAndCAbi() {
  auto& monitor = NetworkMonitor::GetInstance();
  assert(&monitor == &NetworkMonitor::GetInstance());

  const bool supported = NetworkMonitor::IsSupported();
  assert(native_network_monitor_is_supported() == supported);

  const NetworkState state = monitor.GetState();
  const auto transports = monitor.GetActiveTransports();

  // Consistency checks across convenience getters and state snapshot.
  assert(monitor.IsOnline() == state.is_online);
  assert(monitor.IsMetered() == state.is_metered);
  assert(monitor.IsConstrained() == state.is_constrained);

  if (supported) {
    assert(state.connectivity != NetworkConnectivity::Unknown);
    if (state.is_online) {
      assert(state.connectivity == NetworkConnectivity::Local ||
             state.connectivity == NetworkConnectivity::Validated);
    } else {
      assert(state.connectivity == NetworkConnectivity::None);
    }
  } else {
    assert(state.connectivity == NetworkConnectivity::Unknown);
    assert(transports.empty());
  }

  // Listener lifecycle: add, remove, re-add, remove all (idempotent Start/Stop).
  size_t id1 = monitor.AddListener<NetworkChangedEvent>([](const NetworkChangedEvent&) {});
  size_t id2 = monitor.AddListener<NetworkChangedEvent>([](const NetworkChangedEvent&) {});
  assert(id1 != 0 && id2 != 0 && id1 != id2);
  assert(monitor.RemoveListener(id1));
  assert(monitor.RemoveListener(id2));
  assert(!monitor.RemoveListener(id2));

  // Second Start/Stop cycle after all listeners removed must stay clean.
  size_t id3 = monitor.AddListener<NetworkChangedEvent>([](const NetworkChangedEvent&) {});
  assert(id3 != 0);
  // Query while persistent monitor is active.
  const NetworkState monitored_state = monitor.GetState();
  assert(monitored_state.connectivity == state.connectivity ||
         monitored_state.connectivity != NetworkConnectivity::Unknown || !supported);
  monitor.RemoveAllListeners();

  // Verify C ABI enum list allocation & deallocation and struct query.
  const native_network_state_t c_state = native_network_monitor_get_state();
  assert(c_state.is_online == native_network_monitor_is_online());
  assert(c_state.is_metered == native_network_monitor_is_metered());
  assert(c_state.is_constrained == native_network_monitor_is_constrained());

  native_network_transport_list_t c_list = native_network_monitor_get_active_transports();
  assert(c_list.count == 0 || c_list.values != nullptr);
  native_network_transport_list_free(&c_list);
}

}  // namespace

int main() {
  TestDefaultPodValues();
  TestTransportNormalizationAndPriority();
  TestDeduplicatorRssiJitterSuppression();
  TestPlatformMappingHelpers();
  TestLiveSingletonAndCAbi();
  std::cout << "network_monitor_test passed" << std::endl;
  return 0;
}
