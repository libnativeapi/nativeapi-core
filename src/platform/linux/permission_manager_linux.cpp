#include "../../permission_manager.h"
#include "../../permission_manager_internal.h"

namespace nativeapi {

class PermissionManager::Impl {};

PermissionManager::PermissionManager() : pimpl_(std::make_unique<Impl>()) {}

PermissionManager::~PermissionManager() = default;

PermissionManager& PermissionManager::GetInstance() {
  static PermissionManager instance;
  return instance;
}

bool PermissionManager::IsSupported() {
  return false;
}

bool PermissionManager::IsPermissionSupported(Permission /*permission*/) {
  return false;
}

PermissionStatus PermissionManager::GetStatus(Permission /*permission*/) const {
  return PermissionStatus::NotDetermined;
}

bool PermissionManager::IsRationaleRecommended(Permission /*permission*/) const {
  return false;
}

void PermissionManager::Request(Permission permission,
                                std::function<void(const PermissionResult&)> callback) {
  detail::OncePermissionCallback<PermissionResult> once(std::move(callback));
  once.Complete(PermissionResult{permission, PermissionStatus::NotDetermined,
                                 "PermissionManager is not supported on Linux"});
}

void PermissionManager::RequestMultiple(
    const std::vector<PermissionRequestItem>& items,
    std::function<void(std::shared_ptr<PermissionBatchResult>)> callback) {
  detail::OncePermissionCallback<std::shared_ptr<PermissionBatchResult>> once(std::move(callback));
  auto batch = detail::BuildBatchResultFromItems(
      items, [](Permission) { return PermissionStatus::NotDetermined; },
      items.empty() ? std::string() : std::string("PermissionManager is not supported on Linux"));
  once.Complete(std::move(batch));
}

void PermissionManager::OpenAppSettingsAsync(std::function<void(bool)> callback) {
  detail::OncePermissionCallback<bool> once(std::move(callback));
  once.Complete(false);
}

}  // namespace nativeapi
