#pragma once

#include <memory>
#include <string>
#include <vector>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

/**
 * @brief Overall network connectivity level reported by the operating system.
 */
enum class NetworkConnectivity {
  /** Connectivity state cannot be determined (unsupported platform or missing permission). */
  Unknown,
  /** Disconnected or Airplane Mode; no active network route. */
  None,
  /** Connected to local link/router or behind a captive portal without verified internet. */
  Local,
  /** Internet reachability verified by the OS connectivity probe. */
  Validated
};

/**
 * @brief Underlying network transport medium.
 */
enum class NetworkTransport {
  /** No active network transport. */
  None,
  /** Wi-Fi wireless transport. */
  Wifi,
  /** Cellular / mobile data transport. */
  Cellular,
  /** Wired Ethernet transport. */
  Ethernet,
  /** Virtual Private Network (VPN) tunnel transport. */
  Vpn,
  /** Bluetooth PAN / tethering transport. */
  Bluetooth,
  /** Local loopback interface. */
  Loopback,
  /** Another active transport not represented by the values above. */
  Other
};

/**
 * @brief Active cellular radio access generation.
 */
enum class CellularGeneration {
  /** Cellular generation is unknown, unavailable, or not on a cellular link. */
  Unknown,
  /** 2G (GPRS, EDGE, CDMA 1x, iDEN, GSM). */
  Gen2G,
  /** 3G (UMTS, EV-DO, HSDPA, HSUPA, HSPA, HSPA+, TD-SCDMA). */
  Gen3G,
  /** 4G (LTE, LTE-A, IWLAN). */
  Gen4G,
  /** 5G (NR SA / NSA). */
  Gen5G
};

/**
 * @brief Pure POD snapshot of current network state (zero heap ownership across Event C ABI).
 */
struct NetworkState {
  /** Overall connectivity level reported by the OS. */
  NetworkConnectivity connectivity = NetworkConnectivity::Unknown;
  /** Primary active transport medium. */
  NetworkTransport primary_transport = NetworkTransport::None;
  /** Active cellular generation when on cellular and permitted, otherwise Unknown. */
  CellularGeneration cellular_generation = CellularGeneration::Unknown;
  /** True when the device has an active network route (Local or Validated). */
  bool is_online = false;
  /** True on cellular links or personal Wi-Fi hotspots marked metered/expensive by the OS. */
  bool is_metered = false;
  /** True when OS Low Data Mode (iOS/macOS) or Data Saver (Android) is active. */
  bool is_constrained = false;
  /** True when a VPN interface is active. */
  bool is_vpn_active = false;
};

/**
 * @brief Base class for network monitoring events.
 */
class NetworkEvent : public Event {
 public:
  NetworkEvent() = default;
  virtual ~NetworkEvent() = default;

  std::string GetTypeName() const override { return "NetworkEvent"; }
};

/**
 * @brief Emitted when the system network connectivity, transport, or cost/saver state changes.
 */
class NetworkChangedEvent : public NetworkEvent {
 public:
  /**
   * @brief Constructs a network change event with the new state snapshot.
   * @param state Updated network state snapshot.
   */
  explicit NetworkChangedEvent(NetworkState state) : state_(state) {}

  /** @brief Gets the updated network state snapshot. */
  NetworkState GetState() const { return state_; }

  std::string GetTypeName() const override { return "NetworkChangedEvent"; }

 private:
  NetworkState state_;
};

/**
 * @brief Monitors system network connectivity, transport media, metered/low-data state,
 *        and delivers deduplicated change notifications on the platform main thread.
 *
 * Queries are non-blocking and return a snapshot of the current OS connectivity state.
 * Native OS callbacks are registered lazily when the first listener is added and
 * unregistered when the last listener is removed. Subscribing does not emit an initial
 * event; only substantive changes to @ref NetworkState emit @ref NetworkChangedEvent.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Network.framework nw_path_monitor_t (macOS 10.14+); no permissions
 *   required; cellular_generation is always Unknown
 * - Windows: ✅ Fully supported - WinRT NetworkInformation (GetInternetConnectionProfile,
 *   GetConnectionCost, NetworkStatusChanged)
 * - Linux: ✅ Fully supported - GIO GNetworkMonitor (connectivity, network-metered,
 *   network-changed) combined with active network interface inspection
 * - Android: ⚠️ Host initialization & ACCESS_NETWORK_STATE required - ConnectivityManager
 *   registerDefaultNetworkCallback + NetworkCapabilities; cellular_generation is populated only
 *   when READ_PHONE_STATE is already granted (never requested automatically)
 * - iOS: ✅ Fully supported - Network.framework nw_path_monitor_t + CoreTelephony
 *   CTTelephonyNetworkInfo for cellular generation; no permissions required
 * - OpenHarmony: ⚠️ GET_NETWORK_INFO permission required - Pure C NDK OH_NetConn_*
 *   (libnet_connection.so); returns Unknown when permission is not declared
 * - WASI: ❌ Not applicable - IsSupported() returns false; GetState() returns default Unknown state
 *
 * @code
 * auto& monitor = NetworkMonitor::GetInstance();
 * if (NetworkMonitor::IsSupported()) {
 *   NetworkState state = monitor.GetState();
 *   if (state.is_online && !state.is_metered && !state.is_constrained) {
 *     // Safe to prefetch large assets.
 *   }
 *   size_t id = monitor.AddListener<NetworkChangedEvent>([](const NetworkChangedEvent& event) {
 *     NetworkState updated = event.GetState();
 *     (void)updated;
 *   });
 *   monitor.RemoveListener(id);
 * }
 * @endcode
 */
class NetworkMonitor : public EventEmitter<NetworkEvent> {
 public:
  /** @brief Gets the process-wide network monitor singleton; callers do not own it. */
  static NetworkMonitor& GetInstance();

  /** @brief Checks if network monitoring is supported in the current runtime environment. */
  static bool IsSupported();

  virtual ~NetworkMonitor();
  NetworkMonitor(const NetworkMonitor&) = delete;
  NetworkMonitor& operator=(const NetworkMonitor&) = delete;
  NetworkMonitor(NetworkMonitor&&) = delete;
  NetworkMonitor& operator=(NetworkMonitor&&) = delete;

  /**
   * @brief Queries a snapshot of the current system network state.
   * @return Current network state, or a default state with NetworkConnectivity::Unknown
   *         when unsupported or lacking required OS permissions.
   */
  NetworkState GetState() const;

  /**
   * @brief Gets all currently active network transports in priority order without duplicates.
   * @return Active transport list, or an empty vector when offline or unsupported.
   */
  std::vector<NetworkTransport> GetActiveTransports() const;

  /** @brief Checks if the device currently has an active network route (Local or Validated). */
  bool IsOnline() const;

  /** @brief Checks if the active network is marked metered/expensive by the OS. */
  bool IsMetered() const;

  /** @brief Checks if OS Low Data Mode or Data Saver is currently constraining traffic. */
  bool IsConstrained() const;

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  NetworkMonitor();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
