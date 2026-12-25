#include "in_app_review.h"

namespace nativeapi {

InAppReview& InAppReview::GetInstance() {
  static InAppReview instance;
  return instance;
}

}  // namespace nativeapi
