#include "timer.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "foundation/log.h"
#include "timer_internal.h"

namespace nativeapi {

namespace {
constexpr double kMinIntervalMs = 1.0;
constexpr double kMaxFrameRate = 1000.0;
constexpr double kFallbackRefreshRate = 60.0;

double ClampInterval(double interval_ms) {
  if (!(interval_ms >= kMinIntervalMs))
    return kMinIntervalMs;
  return std::ceil(interval_ms);
}

double ClampFrameRate(double frame_rate) {
  if (frame_rate < 0.0 || !(frame_rate <= kMaxFrameRate) || std::isnan(frame_rate))
    return -1.0;
  if (frame_rate != 0.0 && frame_rate < 1.0)
    return -1.0;
  return frame_rate;
}
}  // namespace

// ---------------------------------------------------------------------------
// Timer
// ---------------------------------------------------------------------------

class Timer::Impl {
 public:
  TimerId id = IdAllocator::Allocate<Timer>();
  double interval_ms = 1000.0;
  bool repeating = true;
  bool active = false;
  std::unique_ptr<detail::TimerSource> source;
};

Timer::Timer() : pimpl_(std::make_unique<Impl>()) {}

Timer::~Timer() {
  ShutdownEmitter();
  if (pimpl_->source)
    pimpl_->source->Stop();
  pimpl_->source.reset();
}

bool Timer::IsSupported() {
  return detail::TimerSourceSupported();
}

TimerId Timer::GetId() const {
  return pimpl_->id;
}

void Timer::SetInterval(double interval_ms) {
  pimpl_->interval_ms = ClampInterval(interval_ms);
}

double Timer::GetInterval() const {
  return pimpl_->interval_ms;
}

bool Timer::SetRepeating(bool is_repeating) {
  if (pimpl_->active)
    return false;
  pimpl_->repeating = is_repeating;
  return true;
}

bool Timer::IsRepeating() const {
  return pimpl_->repeating;
}

bool Timer::Start() {
  if (!detail::TimerSourceSupported())
    return false;
  Stop();
  auto source = detail::CreateTimerSource();
  if (!source)
    return false;
  pimpl_->source = std::move(source);
  pimpl_->active = true;
  auto fire = CreateGuardedCallback<>(std::function<void()>([this] {
    if (!pimpl_->active)
      return;
    if (!pimpl_->repeating)
      pimpl_->active = false;
    Emit<TimerTickEvent>(pimpl_->id);
  }));
  if (!pimpl_->source->Start(pimpl_->interval_ms, pimpl_->repeating, std::move(fire))) {
    NATIVEAPI_LOG_WARN("Timer", "could not schedule timer id=" << pimpl_->id);
    pimpl_->source.reset();
    pimpl_->active = false;
    return false;
  }
  return true;
}

bool Timer::Stop() {
  if (!pimpl_->active && !pimpl_->source)
    return false;
  const bool was_active = pimpl_->active;
  pimpl_->active = false;
  if (pimpl_->source) {
    pimpl_->source->Stop();
    pimpl_->source.reset();
  }
  return was_active;
}

bool Timer::IsActive() const {
  return pimpl_->active;
}

// ---------------------------------------------------------------------------
// FrameClock
// ---------------------------------------------------------------------------

class FrameClock::Impl {
 public:
  FrameClockId id = IdAllocator::Allocate<FrameClock>();
  double frame_rate = 0.0;
  double interval_ms = 1000.0 / kFallbackRefreshRate;
  bool active = false;
  uint64_t frame_count = 0;
  std::chrono::steady_clock::time_point previous;
  std::unique_ptr<detail::TimerSource> source;

  double EffectiveInterval() const {
    double fps = frame_rate;
    if (fps <= 0.0) {
      fps = detail::DisplayRefreshRate();
      if (!(fps > 0.0))
        fps = kFallbackRefreshRate;
    }
    return ClampInterval(1000.0 / fps);
  }
};

FrameClock::FrameClock() : pimpl_(std::make_unique<Impl>()) {}

FrameClock::~FrameClock() {
  ShutdownEmitter();
  if (pimpl_->source)
    pimpl_->source->Stop();
  pimpl_->source.reset();
}

bool FrameClock::IsSupported() {
  return detail::TimerSourceSupported();
}

FrameClockId FrameClock::GetId() const {
  return pimpl_->id;
}

bool FrameClock::SetFrameRate(double frame_rate) {
  const double value = ClampFrameRate(frame_rate);
  if (value < 0.0 || pimpl_->active)
    return false;
  pimpl_->frame_rate = value;
  pimpl_->interval_ms = pimpl_->EffectiveInterval();
  return true;
}

double FrameClock::GetFrameRate() const {
  return pimpl_->frame_rate;
}

double FrameClock::GetInterval() const {
  return pimpl_->EffectiveInterval();
}

bool FrameClock::Start() {
  if (!detail::TimerSourceSupported())
    return false;
  Stop();
  auto source = detail::CreateTimerSource();
  if (!source)
    return false;
  pimpl_->source = std::move(source);
  pimpl_->interval_ms = pimpl_->EffectiveInterval();
  pimpl_->frame_count = 0;
  pimpl_->previous = std::chrono::steady_clock::now();
  pimpl_->active = true;
  auto fire = CreateGuardedCallback<>(std::function<void()>([this] {
    if (!pimpl_->active)
      return;
    const auto now = std::chrono::steady_clock::now();
    double delta = 0.0;
    if (pimpl_->frame_count != 0) {
      delta = std::chrono::duration<double>(now - pimpl_->previous).count();
      if (delta < 0.0)
        delta = 0.0;
    }
    pimpl_->previous = now;
    ++pimpl_->frame_count;
    Emit<FrameClockTickEvent>(pimpl_->id, pimpl_->frame_count, delta);
  }));
  if (!pimpl_->source->Start(pimpl_->interval_ms, true, std::move(fire))) {
    NATIVEAPI_LOG_WARN("FrameClock", "could not schedule frame clock id=" << pimpl_->id);
    pimpl_->source.reset();
    pimpl_->active = false;
    return false;
  }
  return true;
}

bool FrameClock::Stop() {
  if (!pimpl_->active && !pimpl_->source)
    return false;
  const bool was_active = pimpl_->active;
  pimpl_->active = false;
  if (pimpl_->source) {
    pimpl_->source->Stop();
    pimpl_->source.reset();
  }
  return was_active;
}

bool FrameClock::IsActive() const {
  return pimpl_->active;
}

}  // namespace nativeapi
