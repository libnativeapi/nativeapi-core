#ifndef _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#define _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#endif
// clang-format off
#include <windows.h>
#include <combaseapi.h>
#include <roapi.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Networking.Connectivity.h>
// clang-format on

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

#include "../../foundation/log.h"
#include "../../network_monitor_impl.h"

namespace nativeapi {
namespace {

namespace Connectivity = winrt::Windows::Networking::Connectivity;

// Scoped WinRT apartment helper that tolerates threads already initialized as STA or MTA.
class ScopedWinRtApartment {
 public:
  ScopedWinRtApartment() {
    // Keep the process MTA alive across RoUninitialize() calls so C++/WinRT's
    // static activation-factory cache is never left with dangling pointers.
    static std::once_flag mta_once;
    static CO_MTA_USAGE_COOKIE mta_cookie = nullptr;
    std::call_once(mta_once, [] { (void)CoIncrementMTAUsage(&mta_cookie); });
    const HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
    initialized_ = (hr == S_OK || hr == S_FALSE);
  }
  ~ScopedWinRtApartment() {
    if (initialized_) {
      RoUninitialize();
    }
  }
  ScopedWinRtApartment(const ScopedWinRtApartment&) = delete;
  ScopedWinRtApartment& operator=(const ScopedWinRtApartment&) = delete;

 private:
  bool initialized_ = false;
};

struct WindowsSnapshot {
  NetworkState state;
  std::vector<NetworkTransport> transports;
};

NetworkTransport TransportFromProfile(const Connectivity::ConnectionProfile& profile) {
  if (!profile) {
    return NetworkTransport::None;
  }
  bool is_wlan = false;
  bool is_wwan = false;
  uint32_t iana_type = 0;
  try {
    is_wlan = profile.IsWlanConnectionProfile();
    is_wwan = profile.IsWwanConnectionProfile();
    auto adapter = profile.NetworkAdapter();
    if (adapter) {
      iana_type = adapter.IanaInterfaceType();
    }
  } catch (...) {
  }
  return network_monitor_internal::MapWindowsInterfaceType(iana_type, is_wlan, is_wwan);
}

WindowsSnapshot QueryWindowsSnapshot() {
  WindowsSnapshot snap;
  ScopedWinRtApartment apartment;

  try {
    auto internet_profile = Connectivity::NetworkInformation::GetInternetConnectionProfile();
    if (!internet_profile) {
      snap.state.connectivity = NetworkConnectivity::None;
      snap.state.is_online = false;
      snap.state.primary_transport = NetworkTransport::None;
      return snap;
    }

    const auto level = internet_profile.GetNetworkConnectivityLevel();
    switch (level) {
      case Connectivity::NetworkConnectivityLevel::InternetAccess:
        snap.state.connectivity = NetworkConnectivity::Validated;
        snap.state.is_online = true;
        break;
      case Connectivity::NetworkConnectivityLevel::LocalAccess:
      case Connectivity::NetworkConnectivityLevel::ConstrainedInternetAccess:
        snap.state.connectivity = NetworkConnectivity::Local;
        snap.state.is_online = true;
        break;
      case Connectivity::NetworkConnectivityLevel::None:
      default:
        snap.state.connectivity = NetworkConnectivity::None;
        snap.state.is_online = false;
        break;
    }

    try {
      auto cost = internet_profile.GetConnectionCost();
      if (cost) {
        const auto cost_type = cost.NetworkCostType();
        snap.state.is_metered =
            (cost_type == Connectivity::NetworkCostType::Fixed ||
             cost_type == Connectivity::NetworkCostType::Variable || cost.Roaming() ||
             cost.OverDataLimit() || cost.ApproachingDataLimit());
        snap.state.is_constrained = cost.BackgroundDataUsageRestricted();
      }
    } catch (...) {
    }

    std::vector<NetworkTransport> transports;
    const NetworkTransport internet_transport = TransportFromProfile(internet_profile);
    if (internet_transport != NetworkTransport::None) {
      transports.push_back(internet_transport);
      if (internet_transport == NetworkTransport::Vpn) {
        snap.state.is_vpn_active = true;
      }
    }

    try {
      auto profiles = Connectivity::NetworkInformation::GetConnectionProfiles();
      if (profiles) {
        for (const auto& profile : profiles) {
          if (!profile) {
            continue;
          }
          if (profile.GetNetworkConnectivityLevel() ==
              Connectivity::NetworkConnectivityLevel::None) {
            continue;
          }
          const NetworkTransport tr = TransportFromProfile(profile);
          if (tr != NetworkTransport::None) {
            transports.push_back(tr);
            if (tr == NetworkTransport::Vpn) {
              snap.state.is_vpn_active = true;
            }
          }
        }
      }
    } catch (...) {
    }

    snap.transports = network_monitor_internal::NormalizeTransports(std::move(transports));
    snap.state.primary_transport =
        network_monitor_internal::ChoosePrimaryTransport(snap.transports);

    if (snap.state.is_online && internet_profile.IsWwanConnectionProfile()) {
      try {
        auto wwan = internet_profile.WwanConnectionProfileDetails();
        if (wwan) {
          const uint32_t data_class = static_cast<uint32_t>(wwan.GetCurrentDataClass());
          snap.state.cellular_generation =
              network_monitor_internal::MapWindowsWwanDataClass(data_class);
        }
      } catch (...) {
      }
    }
  } catch (...) {
    NATIVEAPI_LOG_WARN("NetworkMonitor", "WinRT NetworkInformation query failed");
    return WindowsSnapshot{};
  }

  return snap;
}

struct WindowsMonitorSession {
  std::atomic<bool> active{true};
  winrt::event_token token{};
  bool registered = false;
};

}  // namespace

struct NetworkMonitor::Impl::Platform {
  std::mutex mutex;
  std::shared_ptr<WindowsMonitorSession> session;
};

NetworkMonitor::Impl::Impl(NetworkMonitor* owner)
    : owner_(owner), platform_(std::make_unique<Platform>()) {}

NetworkMonitor::Impl::~Impl() {
  Stop();
}

bool NetworkMonitor::IsSupported() {
  return true;
}

NetworkState NetworkMonitor::Impl::GetState() const {
  return QueryWindowsSnapshot().state;
}

std::vector<NetworkTransport> NetworkMonitor::Impl::GetActiveTransports() const {
  return QueryWindowsSnapshot().transports;
}

bool NetworkMonitor::Impl::Start() {
  ScopedWinRtApartment apartment;
  SeedBaseline(QueryWindowsSnapshot().state);

  auto session = std::make_shared<WindowsMonitorSession>();
  std::weak_ptr<WindowsMonitorSession> weak_session = session;
  Impl* self = this;

  try {
    session->token = Connectivity::NetworkInformation::NetworkStatusChanged(
        [weak_session, self](const winrt::Windows::Foundation::IInspectable&) {
          auto locked = weak_session.lock();
          if (!locked || !locked->active.load(std::memory_order_acquire)) {
            return;
          }
          const WindowsSnapshot snap = QueryWindowsSnapshot();
          if (!locked->active.load(std::memory_order_acquire)) {
            return;
          }
          self->NotifyStateChanged(snap.state);
        });
    session->registered = true;
  } catch (...) {
    NATIVEAPI_LOG_WARN("NetworkMonitor", "Failed to subscribe to NetworkStatusChanged");
    return false;
  }

  std::lock_guard<std::mutex> lock(platform_->mutex);
  platform_->session = std::move(session);
  return true;
}

void NetworkMonitor::Impl::Stop() {
  std::shared_ptr<WindowsMonitorSession> previous;
  {
    std::lock_guard<std::mutex> lock(platform_->mutex);
    previous = std::move(platform_->session);
  }
  if (!previous) {
    return;
  }
  previous->active.store(false, std::memory_order_release);
  if (previous->registered) {
    ScopedWinRtApartment apartment;
    try {
      Connectivity::NetworkInformation::NetworkStatusChanged(previous->token);
    } catch (...) {
    }
    previous->registered = false;
  }
}

}  // namespace nativeapi
