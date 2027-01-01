#import <Foundation/Foundation.h>
#import <Network/Network.h>
#include <TargetConditionals.h>
#include <dispatch/dispatch.h>

#if TARGET_OS_IPHONE
#import <CoreTelephony/CTTelephonyNetworkInfo.h>
#endif

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

#include "../../foundation/log.h"
#include "../../network_monitor_impl.h"

namespace nativeapi {
namespace {

struct AppleSnapshot {
  NetworkState state;
  std::vector<NetworkTransport> transports;
};

#if !__has_feature(objc_arc)
inline void ReleaseNwMonitor(nw_path_monitor_t& monitor) {
  if (monitor) {
    nw_release(monitor);
    monitor = nullptr;
  }
}
inline void ReleaseDispatchQueue(dispatch_queue_t& queue) {
  if (queue) {
    dispatch_release(queue);
    queue = nullptr;
  }
}
inline void ReleaseDispatchSemaphore(dispatch_semaphore_t& sem) {
  if (sem) {
    dispatch_release(sem);
    sem = nullptr;
  }
}
#else
inline void ReleaseNwMonitor(__strong nw_path_monitor_t& monitor) {
  monitor = nil;
}
inline void ReleaseDispatchQueue(__strong dispatch_queue_t& queue) {
  queue = nil;
}
inline void ReleaseDispatchSemaphore(__strong dispatch_semaphore_t& sem) {
  sem = nil;
}
#endif

CellularGeneration QueryAppleCellularGeneration() {
#if TARGET_OS_IPHONE
  @autoreleasepool {
    if (@available(iOS 12.0, *)) {
      static CTTelephonyNetworkInfo* shared_info = nil;
      static dispatch_once_t once_token;
      dispatch_once(&once_token, ^{
        shared_info = [[CTTelephonyNetworkInfo alloc] init];
      });
      if (!shared_info) {
        return CellularGeneration::Unknown;
      }
      NSDictionary<NSString*, NSString*>* technologies =
          shared_info.serviceCurrentRadioAccessTechnology;
      if (!technologies || technologies.count == 0) {
        return CellularGeneration::Unknown;
      }
      NSString* selected = nil;
      if (@available(iOS 13.0, *)) {
        NSString* data_service_id = shared_info.dataServiceIdentifier;
        if (data_service_id.length > 0) {
          selected = technologies[data_service_id];
        }
      }
      if (!selected) {
        for (NSString* key in technologies) {
          NSString* value = technologies[key];
          if (value.length > 0) {
            selected = value;
            break;
          }
        }
      }
      if (selected.UTF8String) {
        return network_monitor_internal::MapAppleRadioAccessTechnology(selected.UTF8String);
      }
    }
  }
#endif
  return CellularGeneration::Unknown;
}

API_AVAILABLE(macos(10.14), ios(12.0))
AppleSnapshot ParseApplePath(nw_path_t path) {
  AppleSnapshot snap;
  if (!path) {
    return snap;
  }

  const nw_path_status_t status = nw_path_get_status(path);
  switch (status) {
    case nw_path_status_satisfied:
      snap.state.connectivity = NetworkConnectivity::Validated;
      snap.state.is_online = true;
      break;
    case nw_path_status_satisfiable:
      snap.state.connectivity = NetworkConnectivity::Local;
      snap.state.is_online = true;
      break;
    case nw_path_status_unsatisfied:
    case nw_path_status_invalid:
    default:
      snap.state.connectivity = NetworkConnectivity::None;
      snap.state.is_online = false;
      break;
  }

  snap.state.is_metered = nw_path_is_expensive(path);
  if (@available(macOS 10.15, iOS 13.0, *)) {
    snap.state.is_constrained = nw_path_is_constrained(path);
  }

  std::vector<NetworkTransport> transports;
  if (nw_path_uses_interface_type(path, nw_interface_type_wired)) {
    transports.push_back(NetworkTransport::Ethernet);
  }
  if (nw_path_uses_interface_type(path, nw_interface_type_wifi)) {
    transports.push_back(NetworkTransport::Wifi);
  }
  if (nw_path_uses_interface_type(path, nw_interface_type_cellular)) {
    transports.push_back(NetworkTransport::Cellular);
  }
  if (nw_path_uses_interface_type(path, nw_interface_type_loopback)) {
    transports.push_back(NetworkTransport::Loopback);
  }

  __block bool saw_vpn = false;
  __block bool saw_non_vpn_other = false;
  nw_path_enumerate_interfaces(path, ^bool(nw_interface_t iface) {
    if (!iface) {
      return true;
    }
    const char* name = nw_interface_get_name(iface);
    const nw_interface_type_t iface_type = nw_interface_get_type(iface);
    if (network_monitor_internal::IsVpnInterfaceName(name)) {
      saw_vpn = true;
    } else if (iface_type == nw_interface_type_other) {
      saw_non_vpn_other = true;
    }
    return true;
  });

  if (saw_vpn) {
    snap.state.is_vpn_active = true;
    transports.push_back(NetworkTransport::Vpn);
  }
  if (saw_non_vpn_other ||
      (!saw_vpn && nw_path_uses_interface_type(path, nw_interface_type_other))) {
    transports.push_back(NetworkTransport::Other);
  }

  snap.transports = network_monitor_internal::NormalizeTransports(std::move(transports));
  snap.state.primary_transport = network_monitor_internal::ChoosePrimaryTransport(snap.transports);

  if (snap.state.is_online &&
      network_monitor_internal::HasTransport(snap.transports, NetworkTransport::Cellular)) {
    snap.state.cellular_generation = QueryAppleCellularGeneration();
  }

  return snap;
}

API_AVAILABLE(macos(10.14), ios(12.0))
AppleSnapshot ProbeOnce() {
  struct ProbeState {
    std::atomic<bool> completed{false};
    std::mutex mutex;
    AppleSnapshot snapshot;
    dispatch_semaphore_t sem = nullptr;
    ~ProbeState() { ReleaseDispatchSemaphore(sem); }
  };

  auto probe = std::make_shared<ProbeState>();
  probe->sem = dispatch_semaphore_create(0);
  if (!probe->sem) {
    return AppleSnapshot{};
  }

  nw_path_monitor_t monitor = nw_path_monitor_create();
  if (!monitor) {
    return AppleSnapshot{};
  }
  dispatch_queue_t queue = dispatch_queue_create("dev.nativeapi.network_monitor.probe",
                                                 DISPATCH_QUEUE_SERIAL);
  if (!queue) {
    ReleaseNwMonitor(monitor);
    return AppleSnapshot{};
  }

  nw_path_monitor_set_update_handler(monitor, ^(nw_path_t path) {
    if (probe->completed.exchange(true, std::memory_order_acq_rel)) {
      return;
    }
    AppleSnapshot snap = ParseApplePath(path);
    {
      std::lock_guard<std::mutex> lock(probe->mutex);
      probe->snapshot = std::move(snap);
    }
    dispatch_semaphore_signal(probe->sem);
  });

  nw_path_monitor_set_queue(monitor, queue);
  nw_path_monitor_start(monitor);

  const dispatch_time_t timeout = dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC);
  dispatch_semaphore_wait(probe->sem, timeout);

  nw_path_monitor_cancel(monitor);
  ReleaseNwMonitor(monitor);
  ReleaseDispatchQueue(queue);

  std::lock_guard<std::mutex> lock(probe->mutex);
  return probe->snapshot;
}

struct AppleMonitorSession {
  std::atomic<bool> active{true};
  std::atomic<bool> has_snapshot{false};
  std::mutex data_mutex;
  AppleSnapshot snapshot;
  nw_path_monitor_t monitor = nullptr;
  dispatch_queue_t queue = nullptr;
  dispatch_semaphore_t initial_sem = nullptr;

  ~AppleMonitorSession() {
    if (@available(macOS 10.14, iOS 12.0, *)) {
      if (monitor) {
        nw_path_monitor_cancel(monitor);
        ReleaseNwMonitor(monitor);
      }
    }
    ReleaseDispatchQueue(queue);
    ReleaseDispatchSemaphore(initial_sem);
  }
};

}  // namespace

struct NetworkMonitor::Impl::Platform {
  std::mutex mutex;
  std::shared_ptr<AppleMonitorSession> session;
};

NetworkMonitor::Impl::Impl(NetworkMonitor* owner)
    : owner_(owner), platform_(std::make_unique<Platform>()) {}

NetworkMonitor::Impl::~Impl() {
  Stop();
}

bool NetworkMonitor::IsSupported() {
  if (@available(macOS 10.14, iOS 12.0, *)) {
    return true;
  }
  return false;
}

NetworkState NetworkMonitor::Impl::GetState() const {
  if (@available(macOS 10.14, iOS 12.0, *)) {
    std::shared_ptr<AppleMonitorSession> active_session;
    {
      std::lock_guard<std::mutex> lock(platform_->mutex);
      active_session = platform_->session;
    }
    if (active_session && active_session->active.load(std::memory_order_acquire)) {
      if (!active_session->has_snapshot.load(std::memory_order_acquire) &&
          active_session->initial_sem) {
        const dispatch_time_t timeout = dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC);
        dispatch_semaphore_wait(active_session->initial_sem, timeout);
        // Re-signal so any other concurrent waiter is not blocked.
        dispatch_semaphore_signal(active_session->initial_sem);
      }
      if (active_session->has_snapshot.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lock(active_session->data_mutex);
        return active_session->snapshot.state;
      }
    }
    return ProbeOnce().state;
  }
  return NetworkState{};
}

std::vector<NetworkTransport> NetworkMonitor::Impl::GetActiveTransports() const {
  if (@available(macOS 10.14, iOS 12.0, *)) {
    std::shared_ptr<AppleMonitorSession> active_session;
    {
      std::lock_guard<std::mutex> lock(platform_->mutex);
      active_session = platform_->session;
    }
    if (active_session && active_session->active.load(std::memory_order_acquire)) {
      if (!active_session->has_snapshot.load(std::memory_order_acquire) &&
          active_session->initial_sem) {
        const dispatch_time_t timeout = dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC);
        dispatch_semaphore_wait(active_session->initial_sem, timeout);
        dispatch_semaphore_signal(active_session->initial_sem);
      }
      if (active_session->has_snapshot.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lock(active_session->data_mutex);
        return active_session->snapshot.transports;
      }
    }
    return ProbeOnce().transports;
  }
  return {};
}

bool NetworkMonitor::Impl::Start() {
  if (@available(macOS 10.14, iOS 12.0, *)) {
    auto session = std::make_shared<AppleMonitorSession>();
    session->initial_sem = dispatch_semaphore_create(0);
    session->monitor = nw_path_monitor_create();
    session->queue =
        dispatch_queue_create("dev.nativeapi.network_monitor", DISPATCH_QUEUE_SERIAL);
    if (!session->initial_sem || !session->monitor || !session->queue) {
      NATIVEAPI_LOG_ERROR("NetworkMonitor", "Failed to create nw_path_monitor_t");
      return false;
    }

    std::weak_ptr<AppleMonitorSession> weak_session = session;
    Impl* self = this;
    nw_path_monitor_set_update_handler(session->monitor, ^(nw_path_t path) {
      auto locked = weak_session.lock();
      if (!locked || !locked->active.load(std::memory_order_acquire)) {
        return;
      }
      AppleSnapshot snap = ParseApplePath(path);
      const NetworkState state = snap.state;
      {
        std::lock_guard<std::mutex> lock(locked->data_mutex);
        locked->snapshot = std::move(snap);
      }
      const bool first = !locked->has_snapshot.exchange(true, std::memory_order_acq_rel);
      if (first) {
        self->SeedBaseline(state);
        if (locked->initial_sem) {
          dispatch_semaphore_signal(locked->initial_sem);
        }
      } else {
        self->NotifyStateChanged(state);
      }
    });

    nw_path_monitor_set_queue(session->monitor, session->queue);
    {
      std::lock_guard<std::mutex> lock(platform_->mutex);
      platform_->session = session;
    }
    nw_path_monitor_start(session->monitor);
    return true;
  }
  return false;
}

void NetworkMonitor::Impl::Stop() {
  std::shared_ptr<AppleMonitorSession> previous;
  {
    std::lock_guard<std::mutex> lock(platform_->mutex);
    previous = std::move(platform_->session);
  }
  if (!previous) {
    return;
  }
  previous->active.store(false, std::memory_order_release);
  if (@available(macOS 10.14, iOS 12.0, *)) {
    if (previous->monitor) {
      nw_path_monitor_cancel(previous->monitor);
    }
  }
  if (previous->initial_sem) {
    dispatch_semaphore_signal(previous->initial_sem);
  }
}

}  // namespace nativeapi
