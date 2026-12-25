// Shared unsupported-platform InAppReview stub implementation.
#include "../../../in_app_review.h"
#include "../../in_app_review_utils.h"

namespace nativeapi {

class InAppReview::Impl {};

InAppReview::InAppReview() : pimpl_(std::make_unique<Impl>()) {}

InAppReview::~InAppReview() = default;

bool InAppReview::IsSupported() {
  return false;
}

void InAppReview::RequestReview(std::function<void(bool)> callback) {
  detail::in_app_review::InvokeCallback(std::move(callback), false);
}

void InAppReview::OpenStoreListing(const std::string&, std::function<void(bool)> callback) {
  detail::in_app_review::InvokeCallback(std::move(callback), false);
}

}  // namespace nativeapi
