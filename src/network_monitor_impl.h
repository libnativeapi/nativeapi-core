#pragma once

// Internal platform seam and portable mapping/deduplication helpers for NetworkMonitor.
// Not part of the exported API or API_HEADERS.

#include "network_monitor.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace nativeapi {

namespace network_monitor_internal {

inline bool StatesEqual(const NetworkState& lhs, const NetworkState& rhs) {
  return lhs.connectivity == rhs.connectivity &&
         lhs.primary_transport == rhs.primary_transport &&
         lhs.cellular_generation == rhs.cellular_generation &&
         lhs.is_online == rhs.is_online &&
         lhs.is_metered == rhs.is_metered &&
         lhs.is_constrained == rhs.is_constrained &&
         lhs.is_vpn_active == rhs.is_vpn_active;
}

// Priority rank for primary transport selection (lower wins).
// Physical transports take precedence over VPN so VPN-over-Wi-Fi reports
// primary_transport == Wifi and is_vpn_active == true, while VPN-only reports Vpn.
inline int TransportPriority(NetworkTransport transport) {
  switch (transport) {
    case NetworkTransport::Ethernet:
      return 0;
    case NetworkTransport::Wifi:
      return 1;
    case NetworkTransport::Cellular:
      return 2;
    case NetworkTransport::Bluetooth:
      return 3;
    case NetworkTransport::Vpn:
      return 4;
    case NetworkTransport::Other:
      return 5;
    case NetworkTransport::Loopback:
      return 6;
    case NetworkTransport::None:
      return 7;
  }
  return 7;
}

// Deduplicates, removes NetworkTransport::None, and sorts transports by priority.
inline std::vector<NetworkTransport> NormalizeTransports(
    std::vector<NetworkTransport> transports) {
  transports.erase(
      std::remove(transports.begin(), transports.end(), NetworkTransport::None),
      transports.end());
  std::sort(transports.begin(), transports.end(),
            [](NetworkTransport a, NetworkTransport b) {
              return TransportPriority(a) < TransportPriority(b);
            });
  transports.erase(std::unique(transports.begin(), transports.end()), transports.end());
  return transports;
}

inline NetworkTransport ChoosePrimaryTransport(const std::vector<NetworkTransport>& transports) {
  NetworkTransport best = NetworkTransport::None;
  int best_rank = TransportPriority(NetworkTransport::None);
  for (NetworkTransport transport : transports) {
    const int rank = TransportPriority(transport);
    if (rank < best_rank) {
      best = transport;
      best_rank = rank;
    }
  }
  return best;
}

inline bool HasTransport(const std::vector<NetworkTransport>& transports, NetworkTransport target) {
  return std::find(transports.begin(), transports.end(), target) != transports.end();
}

// Thread-safe state deduplicator to suppress RSSI jitter and spurious initial events.
class StateDeduplicator {
 public:
  void Reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    last_.reset();
  }

  void Seed(const NetworkState& state) {
    std::lock_guard<std::mutex> lock(mutex_);
    last_ = state;
  }

  // Returns true iff `state` differs from the previously observed baseline.
  // If no baseline has been seeded yet, seeds it and returns false when
  // `emit_on_first` is false (default) or true when `emit_on_first` is true.
  bool Update(const NetworkState& state, bool emit_on_first = false) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!last_.has_value()) {
      last_ = state;
      return emit_on_first;
    }
    if (StatesEqual(*last_, state)) {
      return false;
    }
    last_ = state;
    return true;
  }

  std::optional<NetworkState> Last() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return last_;
  }

 private:
  mutable std::mutex mutex_;
  std::optional<NetworkState> last_;
};

// Maps Android TelephonyManager.NETWORK_TYPE_* integer constants to CellularGeneration.
inline CellularGeneration MapAndroidTelephonyNetworkType(int network_type) {
  switch (network_type) {
    case 1:   // NETWORK_TYPE_GPRS
    case 2:   // NETWORK_TYPE_EDGE
    case 4:   // NETWORK_TYPE_CDMA
    case 7:   // NETWORK_TYPE_1xRTT
    case 11:  // NETWORK_TYPE_IDEN
    case 16:  // NETWORK_TYPE_GSM
      return CellularGeneration::Gen2G;
    case 3:   // NETWORK_TYPE_UMTS
    case 5:   // NETWORK_TYPE_EVDO_0
    case 6:   // NETWORK_TYPE_EVDO_A
    case 8:   // NETWORK_TYPE_HSDPA
    case 9:   // NETWORK_TYPE_HSUPA
    case 10:  // NETWORK_TYPE_HSPA
    case 12:  // NETWORK_TYPE_EVDO_B
    case 14:  // NETWORK_TYPE_EHRPD
    case 15:  // NETWORK_TYPE_HSPAP
    case 17:  // NETWORK_TYPE_TD_SCDMA
      return CellularGeneration::Gen3G;
    case 13:  // NETWORK_TYPE_LTE
    case 18:  // NETWORK_TYPE_IWLAN
    case 19:  // NETWORK_TYPE_LTE_CA
      return CellularGeneration::Gen4G;
    case 20:  // NETWORK_TYPE_NR
      return CellularGeneration::Gen5G;
    default:
      return CellularGeneration::Unknown;
  }
}

// Maps iOS CoreTelephony CTRadioAccessTechnology* strings to CellularGeneration.
inline CellularGeneration MapAppleRadioAccessTechnology(const char* tech) {
  if (!tech || tech[0] == '\0') {
    return CellularGeneration::Unknown;
  }
  if (std::strcmp(tech, "CTRadioAccessTechnologyGPRS") == 0 ||
      std::strcmp(tech, "CTRadioAccessTechnologyEdge") == 0 ||
      std::strcmp(tech, "CTRadioAccessTechnologyCDMA1x") == 0) {
    return CellularGeneration::Gen2G;
  }
  if (std::strcmp(tech, "CTRadioAccessTechnologyWCDMA") == 0 ||
      std::strcmp(tech, "CTRadioAccessTechnologyHSDPA") == 0 ||
      std::strcmp(tech, "CTRadioAccessTechnologyHSUPA") == 0 ||
      std::strcmp(tech, "CTRadioAccessTechnologyCDMAEVDORev0") == 0 ||
      std::strcmp(tech, "CTRadioAccessTechnologyCDMAEVDORevA") == 0 ||
      std::strcmp(tech, "CTRadioAccessTechnologyCDMAEVDORevB") == 0 ||
      std::strcmp(tech, "CTRadioAccessTechnologyeHRPD") == 0) {
    return CellularGeneration::Gen3G;
  }
  if (std::strcmp(tech, "CTRadioAccessTechnologyLTE") == 0) {
    return CellularGeneration::Gen4G;
  }
  if (std::strcmp(tech, "CTRadioAccessTechnologyNRNSA") == 0 ||
      std::strcmp(tech, "CTRadioAccessTechnologyNR") == 0) {
    return CellularGeneration::Gen5G;
  }
  return CellularGeneration::Unknown;
}

// Identifies Apple/BSD VPN tunnel interface names (e.g. utun0, ipsec0, ppp0).
inline bool IsVpnInterfaceName(const char* name) {
  if (!name || name[0] == '\0') {
    return false;
  }
  auto starts_with = [name](const char* prefix) {
    return std::strncmp(name, prefix, std::strlen(prefix)) == 0;
  };
  return starts_with("utun") || starts_with("ipsec") || starts_with("ppp") ||
         starts_with("tun") || starts_with("tap") || starts_with("wg") ||
         starts_with("tailscale") || starts_with("nordlynx");
}

// Maps Windows IANA interface type + WLAN/WWAN flags to NetworkTransport.
inline NetworkTransport MapWindowsInterfaceType(uint32_t iana_type,
                                                bool is_wlan,
                                                bool is_wwan) {
  if (is_wlan) {
    return NetworkTransport::Wifi;
  }
  if (is_wwan) {
    return NetworkTransport::Cellular;
  }
  switch (iana_type) {
    case 6:    // IF_TYPE_ETHERNET_CSMACD
    case 62:   // IF_TYPE_FASTETHER
    case 117:  // IF_TYPE_GIGABITETHERNET
      return NetworkTransport::Ethernet;
    case 71:  // IF_TYPE_IEEE80211
      return NetworkTransport::Wifi;
    case 243:  // IF_TYPE_WWANPP
    case 244:  // IF_TYPE_WWANPP2
      return NetworkTransport::Cellular;
    case 24:  // IF_TYPE_SOFTWARE_LOOPBACK
      return NetworkTransport::Loopback;
    case 23:   // IF_TYPE_PPP
    case 53:   // IF_TYPE_PROP_VIRTUAL
    case 131:  // IF_TYPE_TUNNEL
      return NetworkTransport::Vpn;
    default:
      return iana_type == 0 ? NetworkTransport::None : NetworkTransport::Other;
  }
}

// Maps Windows WwanDataClass bitmask to CellularGeneration.
inline CellularGeneration MapWindowsWwanDataClass(uint32_t data_class_mask) {
  // Windows.Networking.Connectivity.WwanDataClass bit flags:
  // None=0, Gprs=1, Edge=2, Umts=4, Hsdpa=8, Hsupa=16, LteAdvanced=32,
  // Cdma1xRtt=65536, Cdma1xEvdo=131072, Cdma1xEvdoRevA=262144,
  // Cdma1xEvdv=524288, Cdma3xRtt=1048576, Cdma1xEvdoRevB=2097152,
  // CdmaUmb=4194304, Custom=0x80000000.
  if (data_class_mask == 0) {
    return CellularGeneration::Unknown;
  }
  if (data_class_mask & 0x00000020u) {  // LteAdvanced
    return CellularGeneration::Gen4G;
  }
  if (data_class_mask &
      (0x00000004u | 0x00000008u | 0x00000010u | 0x00020000u | 0x00040000u |
       0x00080000u | 0x00100000u | 0x00200000u | 0x00400000u)) {
    return CellularGeneration::Gen3G;
  }
  if (data_class_mask & (0x00000001u | 0x00000002u | 0x00010000u)) {
    return CellularGeneration::Gen2G;
  }
  return CellularGeneration::Unknown;
}

}  // namespace network_monitor_internal

class NetworkMonitor::Impl {
 public:
  explicit Impl(NetworkMonitor* owner);
  ~Impl();

  NetworkState GetState() const;
  std::vector<NetworkTransport> GetActiveTransports() const;
  bool Start();
  void Stop();

  void SeedBaseline(const NetworkState& state) { deduplicator_.Seed(state); }
  void ResetBaseline() { deduplicator_.Reset(); }

  void NotifyStateChanged(const NetworkState& state) {
    if (deduplicator_.Update(state, false)) {
      owner_->EmitAsync<NetworkChangedEvent>(state);
    }
  }

  NetworkMonitor* owner_;
  std::mutex lifecycle_mutex_;
  bool monitoring_ = false;
  network_monitor_internal::StateDeduplicator deduplicator_;
  struct Platform;
  std::unique_ptr<Platform> platform_;
};

}  // namespace nativeapi
