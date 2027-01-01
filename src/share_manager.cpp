#include "share_manager.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "share_manager_impl.h"

namespace nativeapi {

class ShareManager::Impl {};

ShareManager& ShareManager::GetInstance() {
  static ShareManager instance;
  return instance;
}

bool ShareManager::IsSupported() {
  return share_internal::PlatformIsSupported();
}

ShareManager::ShareManager() : pimpl_(std::make_unique<Impl>()) {}

ShareManager::~ShareManager() = default;

void ShareManager::Share(const ShareContent& content,
                         std::function<void(const ShareResult&)> callback) {
  if (!IsSupported()) {
    ShareResult result;
    result.status = ShareStatus::Unsupported;
    result.error_message = "System share sheet is not supported on this platform";
    share_internal::DeliverShareResult(std::move(callback), std::move(result));
    return;
  }

  std::string validation_error;
  if (!share_internal::ValidateShareContent(content, validation_error)) {
    ShareResult result;
    result.status = ShareStatus::Failed;
    result.error_message = std::move(validation_error);
    share_internal::DeliverShareResult(std::move(callback), std::move(result));
    return;
  }

  share_internal::PlatformShare(content, std::nullopt, std::move(callback));
}

void ShareManager::ShareAnchored(const ShareContent& content,
                                 Rectangle anchor_rect,
                                 std::function<void(const ShareResult&)> callback) {
  if (!IsSupported()) {
    ShareResult result;
    result.status = ShareStatus::Unsupported;
    result.error_message = "System share sheet is not supported on this platform";
    share_internal::DeliverShareResult(std::move(callback), std::move(result));
    return;
  }

  std::string validation_error;
  if (!share_internal::ValidateShareContent(content, validation_error)) {
    ShareResult result;
    result.status = ShareStatus::Failed;
    result.error_message = std::move(validation_error);
    share_internal::DeliverShareResult(std::move(callback), std::move(result));
    return;
  }

  share_internal::PlatformShare(content, anchor_rect, std::move(callback));
}

}  // namespace nativeapi
