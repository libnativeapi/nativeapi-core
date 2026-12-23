// Shared unsupported-platform TrayManager stub implementation.
#include "../../../tray_manager.h"

namespace nativeapi {

class TrayManager::Impl {
 public:
  explicit Impl(TrayManager* manager) : manager_(manager) {}
  TrayManager* manager_;
};

TrayManager::TrayManager() : pimpl_(std::make_unique<Impl>(this)), next_tray_id_(1) {}
TrayManager::~TrayManager() {}

bool TrayManager::IsSupported() {
#if defined(__ANDROID__)
  return true;
#else
  return false;
#endif
}

std::shared_ptr<TrayIcon> TrayManager::Get(TrayIconId id) {
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = trays_.find(id);
  return (it != trays_.end()) ? it->second : nullptr;
}

std::vector<std::shared_ptr<TrayIcon>> TrayManager::GetAll() {
  std::lock_guard<std::mutex> lock(mutex_);
  std::vector<std::shared_ptr<TrayIcon>> result;
  result.reserve(trays_.size());
  for (const auto& [id, tray] : trays_) {
    result.push_back(tray);
  }
  return result;
}

}  // namespace nativeapi
