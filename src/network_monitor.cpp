#include "network_monitor_impl.h"

namespace nativeapi {

NetworkMonitor& NetworkMonitor::GetInstance() {
  static NetworkMonitor instance;
  return instance;
}

NetworkMonitor::NetworkMonitor() : pimpl_(std::make_unique<Impl>(this)) {}

NetworkMonitor::~NetworkMonitor() {
  ShutdownEmitter();
  StopEventListening();
}

NetworkState NetworkMonitor::GetState() const {
  if (!pimpl_) {
    return NetworkState{};
  }
  try {
    return pimpl_->GetState();
  } catch (...) {
    return NetworkState{};
  }
}

std::vector<NetworkTransport> NetworkMonitor::GetActiveTransports() const {
  if (!pimpl_) {
    return {};
  }
  try {
    return network_monitor_internal::NormalizeTransports(pimpl_->GetActiveTransports());
  } catch (...) {
    return {};
  }
}

bool NetworkMonitor::IsOnline() const {
  return GetState().is_online;
}

bool NetworkMonitor::IsMetered() const {
  return GetState().is_metered;
}

bool NetworkMonitor::IsConstrained() const {
  return GetState().is_constrained;
}

void NetworkMonitor::StartEventListening() {
  if (!pimpl_) {
    return;
  }
  std::lock_guard<std::mutex> lock(pimpl_->lifecycle_mutex_);
  if (pimpl_->monitoring_) {
    return;
  }
  try {
    pimpl_->ResetBaseline();
    pimpl_->monitoring_ = pimpl_->Start();
  } catch (...) {
    pimpl_->monitoring_ = false;
  }
}

void NetworkMonitor::StopEventListening() {
  if (!pimpl_) {
    return;
  }
  std::lock_guard<std::mutex> lock(pimpl_->lifecycle_mutex_);
  if (!pimpl_->monitoring_) {
    return;
  }
  pimpl_->monitoring_ = false;
  try {
    pimpl_->Stop();
  } catch (...) {
  }
  pimpl_->ResetBaseline();
}

}  // namespace nativeapi
