#include <gio/gio.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/stat.h>

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../../foundation/log.h"
#include "../../network_monitor_impl.h"

namespace nativeapi {
namespace {

struct LinuxSnapshot {
  NetworkState state;
  std::vector<NetworkTransport> transports;
};

bool PathExists(const std::string& path) {
  struct stat st {};
  return stat(path.c_str(), &st) == 0;
}

std::string ReadSmallFile(const std::string& path) {
  std::ifstream file(path);
  if (!file.is_open()) {
    return {};
  }
  std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  return content;
}

NetworkTransport ClassifyLinuxInterface(const char* name, unsigned int flags) {
  if (!name || name[0] == '\0') {
    return NetworkTransport::None;
  }
  if (flags & IFF_LOOPBACK) {
    return NetworkTransport::Loopback;
  }
  if (network_monitor_internal::IsVpnInterfaceName(name)) {
    return NetworkTransport::Vpn;
  }
  if (std::strncmp(name, "bnep", 4) == 0) {
    return NetworkTransport::Bluetooth;
  }

  const std::string base = std::string("/sys/class/net/") + name;
  if (PathExists(base + "/wireless") || PathExists(base + "/phy80211")) {
    return NetworkTransport::Wifi;
  }

  const std::string uevent = ReadSmallFile(base + "/uevent");
  if (uevent.find("DEVTYPE=wlan") != std::string::npos) {
    return NetworkTransport::Wifi;
  }
  if (uevent.find("DEVTYPE=wwan") != std::string::npos) {
    return NetworkTransport::Cellular;
  }
  if (uevent.find("DEVTYPE=bluetooth") != std::string::npos) {
    return NetworkTransport::Bluetooth;
  }

  const std::string type_str = ReadSmallFile(base + "/type");
  if (!type_str.empty()) {
    const int arp_type = std::atoi(type_str.c_str());
    if (arp_type == 1) {  // ARPHRD_ETHER
      return NetworkTransport::Ethernet;
    }
    if (arp_type == 512 || arp_type == 65534) {  // ARPHRD_PPP / ARPHRD_NONE
      return NetworkTransport::Vpn;
    }
    if (arp_type == 772) {  // ARPHRD_LOOPBACK
      return NetworkTransport::Loopback;
    }
  }
  return NetworkTransport::Other;
}

std::vector<NetworkTransport> EnumerateActiveLinuxTransports(bool include_loopback) {
  std::vector<NetworkTransport> transports;
  struct ifaddrs* ifaddr = nullptr;
  if (getifaddrs(&ifaddr) != 0 || !ifaddr) {
    return transports;
  }

  for (struct ifaddrs* ifa = ifaddr; ifa != nullptr; ifa = ifa->ifa_next) {
    if (!ifa->ifa_name || !ifa->ifa_addr) {
      continue;
    }
    const int family = ifa->ifa_addr->sa_family;
    if (family != AF_INET && family != AF_INET6) {
      continue;
    }
    if ((ifa->ifa_flags & IFF_UP) == 0 || (ifa->ifa_flags & IFF_RUNNING) == 0) {
      continue;
    }
    if (!include_loopback && (ifa->ifa_flags & IFF_LOOPBACK) != 0) {
      continue;
    }
    const NetworkTransport tr = ClassifyLinuxInterface(ifa->ifa_name, ifa->ifa_flags);
    if (tr != NetworkTransport::None) {
      transports.push_back(tr);
    }
  }

  freeifaddrs(ifaddr);
  return network_monitor_internal::NormalizeTransports(std::move(transports));
}

LinuxSnapshot QueryLinuxSnapshot() {
  LinuxSnapshot snap;
  GNetworkMonitor* monitor = g_network_monitor_get_default();
  if (!monitor) {
    return snap;
  }

  const gboolean available = g_network_monitor_get_network_available(monitor);
  if (!available) {
    snap.state.connectivity = NetworkConnectivity::None;
    snap.state.is_online = false;
    snap.state.primary_transport = NetworkTransport::None;
    return snap;
  }

  const GNetworkConnectivity connectivity = g_network_monitor_get_connectivity(monitor);
  switch (connectivity) {
    case G_NETWORK_CONNECTIVITY_FULL:
      snap.state.connectivity = NetworkConnectivity::Validated;
      snap.state.is_online = true;
      break;
    case G_NETWORK_CONNECTIVITY_LIMITED:
    case G_NETWORK_CONNECTIVITY_PORTAL:
    case G_NETWORK_CONNECTIVITY_LOCAL:
    default:
      snap.state.connectivity = NetworkConnectivity::Local;
      snap.state.is_online = true;
      break;
  }

  snap.state.is_metered = g_network_monitor_get_network_metered(monitor) != FALSE;
  snap.transports = EnumerateActiveLinuxTransports(false);
  if (snap.transports.empty() && connectivity == G_NETWORK_CONNECTIVITY_LOCAL) {
    snap.transports = EnumerateActiveLinuxTransports(true);
  }
  if (snap.transports.empty() && snap.state.is_online) {
    snap.transports.push_back(NetworkTransport::Other);
  }

  snap.state.is_vpn_active =
      network_monitor_internal::HasTransport(snap.transports, NetworkTransport::Vpn);
  snap.state.primary_transport =
      network_monitor_internal::ChoosePrimaryTransport(snap.transports);
  return snap;
}

struct LinuxSignalContext {
  std::atomic<bool> active{true};
  std::function<void(const NetworkState&)> notify;
};

void OnLinuxNetworkSignal(GNetworkMonitor*, gboolean, gpointer user_data) {
  auto* ctx = static_cast<LinuxSignalContext*>(user_data);
  if (!ctx || !ctx->active.load(std::memory_order_acquire) || !ctx->notify) {
    return;
  }
  ctx->notify(QueryLinuxSnapshot().state);
}

void OnLinuxNetworkNotify(GObject*, GParamSpec*, gpointer user_data) {
  auto* ctx = static_cast<LinuxSignalContext*>(user_data);
  if (!ctx || !ctx->active.load(std::memory_order_acquire) || !ctx->notify) {
    return;
  }
  ctx->notify(QueryLinuxSnapshot().state);
}

}  // namespace

struct NetworkMonitor::Impl::Platform {
  GNetworkMonitor* monitor = nullptr;
  gulong changed_handler_id = 0;
  gulong connectivity_handler_id = 0;
  gulong metered_handler_id = 0;
  std::unique_ptr<LinuxSignalContext> signal_ctx;
};

NetworkMonitor::Impl::Impl(NetworkMonitor* owner)
    : owner_(owner), platform_(std::make_unique<Platform>()) {}

NetworkMonitor::Impl::~Impl() {
  Stop();
}

bool NetworkMonitor::IsSupported() {
  return g_network_monitor_get_default() != nullptr;
}

NetworkState NetworkMonitor::Impl::GetState() const {
  return QueryLinuxSnapshot().state;
}

std::vector<NetworkTransport> NetworkMonitor::Impl::GetActiveTransports() const {
  return QueryLinuxSnapshot().transports;
}

bool NetworkMonitor::Impl::Start() {
  GNetworkMonitor* monitor = g_network_monitor_get_default();
  if (!monitor) {
    return false;
  }

  SeedBaseline(QueryLinuxSnapshot().state);

  auto ctx = std::make_unique<LinuxSignalContext>();
  Impl* self = this;
  ctx->notify = [self](const NetworkState& state) { self->NotifyStateChanged(state); };

  platform_->monitor = static_cast<GNetworkMonitor*>(g_object_ref(monitor));
  platform_->signal_ctx = std::move(ctx);
  platform_->changed_handler_id = g_signal_connect(
      platform_->monitor, "network-changed", G_CALLBACK(OnLinuxNetworkSignal),
      platform_->signal_ctx.get());
  platform_->connectivity_handler_id = g_signal_connect(
      platform_->monitor, "notify::connectivity", G_CALLBACK(OnLinuxNetworkNotify),
      platform_->signal_ctx.get());
  platform_->metered_handler_id = g_signal_connect(
      platform_->monitor, "notify::network-metered", G_CALLBACK(OnLinuxNetworkNotify),
      platform_->signal_ctx.get());
  return true;
}

void NetworkMonitor::Impl::Stop() {
  if (platform_->signal_ctx) {
    platform_->signal_ctx->active.store(false, std::memory_order_release);
  }
  if (platform_->monitor) {
    if (platform_->changed_handler_id != 0) {
      g_signal_handler_disconnect(platform_->monitor, platform_->changed_handler_id);
      platform_->changed_handler_id = 0;
    }
    if (platform_->connectivity_handler_id != 0) {
      g_signal_handler_disconnect(platform_->monitor, platform_->connectivity_handler_id);
      platform_->connectivity_handler_id = 0;
    }
    if (platform_->metered_handler_id != 0) {
      g_signal_handler_disconnect(platform_->monitor, platform_->metered_handler_id);
      platform_->metered_handler_id = 0;
    }
    g_object_unref(platform_->monitor);
    platform_->monitor = nullptr;
  }
  platform_->signal_ctx.reset();
}

}  // namespace nativeapi
