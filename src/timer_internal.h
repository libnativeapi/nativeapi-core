#pragma once

// Private timer scheduling seam. Does not enter API_HEADERS.
#include <functional>
#include <memory>

namespace nativeapi::detail {

// One scheduled platform timer source. Every platform file implements
// CreateTimerSource() / TimerSourceSupported() / DisplayRefreshRate();
// fire() is always invoked on the main thread, never from Start().
class TimerSource {
 public:
  virtual ~TimerSource() = default;

  // Schedules fire() every interval_ms (>= 1). A non-repeating source releases
  // itself after the first fire() and makes Stop() a no-op.
  virtual bool Start(double interval_ms, bool repeating, std::function<void()> fire) = 0;

  // Cancels the schedule. Idempotent; safe to call from inside fire().
  virtual void Stop() = 0;
};

// Whether a timer source can be scheduled on this platform right now.
bool TimerSourceSupported();

// A new idle source, or nullptr when unsupported.
std::unique_ptr<TimerSource> CreateTimerSource();

// Refresh rate of the main display in Hz, or 0 when the platform cannot tell.
double DisplayRefreshRate();

}  // namespace nativeapi::detail
