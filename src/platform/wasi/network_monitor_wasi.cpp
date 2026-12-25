#include "../../network_monitor_impl.h"

namespace nativeapi {

struct NetworkMonitor::Impl::Platform {};

NetworkMonitor::Impl::Impl(NetworkMonitor* owner)
    : owner_(owner), platform_(std::make_unique<Platform>()) {}

NetworkMonitor::Impl::~Impl() {
  Stop();
}

bool NetworkMonitor::IsSupported() {
  return false;
}

NetworkState NetworkMonitor::Impl::GetState() const {
  return NetworkState{};
}

std::vector<NetworkTransport> NetworkMonitor::Impl::GetActiveTransports() const {
  return {};
}

bool NetworkMonitor::Impl::Start() {
  return false;
}

void NetworkMonitor::Impl::Stop() {}

}  // namespace nativeapi
