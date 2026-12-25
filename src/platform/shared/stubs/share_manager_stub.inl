// Shared unsupported-platform ShareManager stub implementation.
#include "../../../share_manager_impl.h"

namespace nativeapi::share_internal {

bool PlatformIsSupported() { return false; }

void PlatformShare(const ShareContent&,
                   std::optional<Rectangle>,
                   std::function<void(const ShareResult&)> callback) {
  ShareResult result;
  result.status = ShareStatus::Unsupported;
  result.error_message = "System share sheet is not supported on this platform";
  DeliverShareResult(std::move(callback), std::move(result));
}

}  // namespace nativeapi::share_internal
