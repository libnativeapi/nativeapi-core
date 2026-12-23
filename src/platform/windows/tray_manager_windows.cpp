#include <memory>
#include <mutex>
#include <vector>

#include "../../tray_icon.h"
#include "../../tray_manager.h"

namespace nativeapi {

namespace detail {
std::shared_ptr<TrayIcon> FindWindowsTrayIcon(TrayIconId id);
std::vector<std::shared_ptr<TrayIcon>> GetAllWindowsTrayIcons();
}  // namespace detail

// Define the Impl class for Windows (empty for now, as Windows doesn't need
// platform-specific data)
class TrayManager::Impl {
 public:
  Impl() {}
  ~Impl() {}
};

TrayManager::TrayManager() : pimpl_(std::make_unique<Impl>()), next_tray_id_(1) {}

TrayManager::~TrayManager() {
  std::lock_guard<std::mutex> lock(mutex_);
  trays_.clear();
}

bool TrayManager::IsSupported() {
  return true;  // Windows always supports system tray
}

std::shared_ptr<TrayIcon> TrayManager::Get(TrayIconId id) {
  return detail::FindWindowsTrayIcon(id);
}

std::vector<std::shared_ptr<TrayIcon>> TrayManager::GetAll() {
  return detail::GetAllWindowsTrayIcons();
}

}  // namespace nativeapi
