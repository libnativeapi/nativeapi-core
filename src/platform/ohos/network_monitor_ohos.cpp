#include <network/netmanager/net_connection.h>
#include <network/netmanager/net_connection_type.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include "../../foundation/log.h"
#include "../../network_monitor_impl.h"

namespace nativeapi {
namespace {

struct OhosSnapshot {
  NetworkState state;
  std::vector<NetworkTransport> transports;
};

struct ActiveOhosObservation {
  std::atomic<bool> active{true};
  std::function<void(const NetworkState&)> notify;
};

struct OhosMonitorRegistry {
  std::mutex mutex;
  std::shared_ptr<ActiveOhosObservation> current;
};

OhosMonitorRegistry& Registry() {
  static OhosMonitorRegistry registry;
  return registry;
}

OhosSnapshot ParseCapabilities(const NetConn_NetCapabilities& caps) {
  OhosSnapshot snap;

  bool has_internet = false;
  bool is_validated = false;
  bool not_metered = false;
  bool is_portal = false;

  const int32_t cap_count =
      caps.netCapsSize > NETCONN_MAX_CAP_SIZE ? NETCONN_MAX_CAP_SIZE : caps.netCapsSize;
  for (int32_t i = 0; i < cap_count; ++i) {
    switch (caps.netCaps[i]) {
      case NETCONN_NET_CAPABILITY_INTERNET:
        has_internet = true;
        break;
      case NETCONN_NET_CAPABILITY_VALIDATED:
        is_validated = true;
        break;
      case NETCONN_NET_CAPABILITY_NOT_METERED:
        not_metered = true;
        break;
      case NETCONN_NET_CAPABILITY_PORTAL:
        is_portal = true;
        break;
      default:
        break;
    }
  }

  if (is_validated && !is_portal) {
    snap.state.connectivity = NetworkConnectivity::Validated;
    snap.state.is_online = true;
  } else if (has_internet) {
    snap.state.connectivity = NetworkConnectivity::Local;
    snap.state.is_online = true;
  } else {
    snap.state.connectivity = NetworkConnectivity::None;
    snap.state.is_online = false;
  }

  snap.state.is_metered = !not_metered;

  std::vector<NetworkTransport> transports;
  const int32_t bearer_count = caps.bearerTypesSize > NETCONN_MAX_BEARER_TYPE_SIZE
                                   ? NETCONN_MAX_BEARER_TYPE_SIZE
                                   : caps.bearerTypesSize;
  for (int32_t i = 0; i < bearer_count; ++i) {
    switch (caps.bearerTypes[i]) {
      case NETCONN_BEARER_CELLULAR:
        transports.push_back(NetworkTransport::Cellular);
        break;
      case NETCONN_BEARER_WIFI:
        transports.push_back(NetworkTransport::Wifi);
        break;
      case NETCONN_BEARER_BLUETOOTH:
        transports.push_back(NetworkTransport::Bluetooth);
        break;
      case NETCONN_BEARER_ETHERNET:
        transports.push_back(NetworkTransport::Ethernet);
        break;
      case NETCONN_BEARER_VPN:
        transports.push_back(NetworkTransport::Vpn);
        snap.state.is_vpn_active = true;
        break;
      default:
        transports.push_back(NetworkTransport::Other);
        break;
    }
  }

  if (transports.empty() && snap.state.is_online) {
    transports.push_back(NetworkTransport::Other);
  }

  snap.transports = network_monitor_internal::NormalizeTransports(std::move(transports));
  snap.state.primary_transport = network_monitor_internal::ChoosePrimaryTransport(snap.transports);
  return snap;
}

OhosSnapshot QueryOhosSnapshot() {
  OhosSnapshot snap;

  int32_t has_default = 0;
  int32_t status = OH_NetConn_HasDefaultNet(&has_default);
  if (status != 0) {
    // Permission denied (e.g. missing ohos.permission.GET_NETWORK_INFO) or service error
    // safely falls back to Unknown.
    return snap;
  }
  if (!has_default) {
    snap.state.connectivity = NetworkConnectivity::None;
    snap.state.is_online = false;
    snap.state.primary_transport = NetworkTransport::None;
    return snap;
  }

  NetConn_NetHandle handle{};
  status = OH_NetConn_GetDefaultNet(&handle);
  if (status != 0) {
    return snap;
  }

  NetConn_NetCapabilities caps{};
  status = OH_NetConn_GetNetCapabilities(&handle, &caps);
  if (status != 0) {
    return snap;
  }
  return ParseCapabilities(caps);
}

void NotifyFromOhosCallback(const std::optional<NetworkState>& override_state) {
  std::shared_ptr<ActiveOhosObservation> obs;
  {
    std::lock_guard<std::mutex> lock(Registry().mutex);
    obs = Registry().current;
  }
  if (!obs || !obs->active.load(std::memory_order_acquire) || !obs->notify) {
    return;
  }
  const NetworkState state =
      override_state.has_value() ? *override_state : QueryOhosSnapshot().state;
  if (!obs->active.load(std::memory_order_acquire)) {
    return;
  }
  obs->notify(state);
}

void OnNetworkAvailable(NetConn_NetHandle*) {
  NotifyFromOhosCallback(std::nullopt);
}

void OnNetCapabilitiesChange(NetConn_NetHandle*, NetConn_NetCapabilities* caps) {
  if (caps) {
    NotifyFromOhosCallback(ParseCapabilities(*caps).state);
  } else {
    NotifyFromOhosCallback(std::nullopt);
  }
}

void OnNetLost(NetConn_NetHandle*) {
  NotifyFromOhosCallback(std::nullopt);
}

void OnNetUnavailable() {
  NetworkState offline;
  offline.connectivity = NetworkConnectivity::None;
  offline.primary_transport = NetworkTransport::None;
  offline.is_online = false;
  NotifyFromOhosCallback(offline);
}

void OnNetBlockStatusChange(NetConn_NetHandle*, bool) {
  NotifyFromOhosCallback(std::nullopt);
}

}  // namespace

struct NetworkMonitor::Impl::Platform {
  std::optional<uint32_t> callback_id;
  std::shared_ptr<ActiveOhosObservation> observation;
};

NetworkMonitor::Impl::Impl(NetworkMonitor* owner)
    : owner_(owner), platform_(std::make_unique<Platform>()) {
  (void)Registry();
}

NetworkMonitor::Impl::~Impl() {
  Stop();
}

bool NetworkMonitor::IsSupported() {
  return true;
}

NetworkState NetworkMonitor::Impl::GetState() const {
  return QueryOhosSnapshot().state;
}

std::vector<NetworkTransport> NetworkMonitor::Impl::GetActiveTransports() const {
  return QueryOhosSnapshot().transports;
}

bool NetworkMonitor::Impl::Start() {
  SeedBaseline(QueryOhosSnapshot().state);

  auto obs = std::make_shared<ActiveOhosObservation>();
  Impl* self = this;
  obs->notify = [self](const NetworkState& state) { self->NotifyStateChanged(state); };
  {
    std::lock_guard<std::mutex> lock(Registry().mutex);
    Registry().current = obs;
  }

  NetConn_NetConnCallback callback{};
  callback.onNetworkAvailable = OnNetworkAvailable;
  callback.onNetCapabilitiesChange = OnNetCapabilitiesChange;
  callback.onNetLost = OnNetLost;
  callback.onNetUnavailable = OnNetUnavailable;
  callback.onNetBlockStatusChange = OnNetBlockStatusChange;

  uint32_t callback_id = 0;
  const int32_t status = OH_NetConn_RegisterDefaultNetConnCallback(&callback, &callback_id);
  if (status != 0) {
    NATIVEAPI_LOG_WARN(
        "NetworkMonitor",
        "OH_NetConn_RegisterDefaultNetConnCallback failed, status=" << status);
    obs->active.store(false, std::memory_order_release);
    std::lock_guard<std::mutex> lock(Registry().mutex);
    if (Registry().current == obs) {
      Registry().current.reset();
    }
    return false;
  }

  platform_->observation = obs;
  platform_->callback_id = callback_id;
  return true;
}

void NetworkMonitor::Impl::Stop() {
  if (platform_->observation) {
    platform_->observation->active.store(false, std::memory_order_release);
    {
      std::lock_guard<std::mutex> lock(Registry().mutex);
      if (Registry().current == platform_->observation) {
        Registry().current.reset();
      }
    }
    platform_->observation.reset();
  }

  if (platform_->callback_id.has_value()) {
    const uint32_t id = *platform_->callback_id;
    platform_->callback_id.reset();
    const int32_t status = OH_NetConn_UnregisterNetConnCallback(id);
    if (status != 0) {
      NATIVEAPI_LOG_WARN(
          "NetworkMonitor",
          "OH_NetConn_UnregisterNetConnCallback failed, status=" << status);
    }
  }
}

}  // namespace nativeapi
