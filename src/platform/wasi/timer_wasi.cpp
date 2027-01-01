#include "../../timer_internal.h"

namespace nativeapi::detail {

// Plain WASI has no main loop to schedule a timer on.
bool TimerSourceSupported() {
  return false;
}

std::unique_ptr<TimerSource> CreateTimerSource() {
  return nullptr;
}

double DisplayRefreshRate() {
  return 0.0;
}

}  // namespace nativeapi::detail
