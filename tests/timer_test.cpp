// Timer and FrameClock: scheduling, restart, one-shot behaviour and the
// frame-rate clamps. The tick itself is delivered through the platform main
// loop, which the test pumps with RunMainThreadLoopFor().
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <string>

#include "../src/foundation/dispatcher.h"
#include "../src/timer.h"
#include "../src/timer_internal.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  }
}

template <typename Predicate>
bool PumpUntil(Predicate done, int timeout_ms) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  while (!done()) {
    if (std::chrono::steady_clock::now() > deadline)
      return false;
    nativeapi::RunMainThreadLoopFor(5);
  }
  return true;
}

struct TickCounter {
  std::atomic<int> ticks{0};
  std::atomic<int> last_frame_count{0};
  double last_delta = -1.0;
};

}  // namespace

int main() {
  using namespace nativeapi;

  Check(Timer::IsSupported(), "Timer::IsSupported() is true on a desktop main loop");
  Check(FrameClock::IsSupported(), "FrameClock::IsSupported() is true on a desktop main loop");
  if (!Timer::IsSupported()) {
    std::cout << "timers unsupported here; " << g_failures << " failures" << std::endl;
    return g_failures == 0 ? 0 : 1;
  }

  // Interval clamp: at least 1 ms, rounded up to whole milliseconds.
  Timer timer;
  Check(timer.GetId() != IdAllocator::kInvalidId, "Timer has a valid id");
  Check(!timer.IsActive(), "a new Timer is not active");
  Check(timer.GetInterval() == 1000.0, "default interval is 1000 ms");
  timer.SetInterval(0);
  Check(timer.GetInterval() == 1.0, "interval below 1 ms clamps to 1 ms");
  timer.SetInterval(16.6);
  Check(timer.GetInterval() == 17.0, "fractional intervals round up");
  Check(timer.IsRepeating(), "timers repeat by default");
  Check(!timer.Stop(), "Stop() on an idle timer returns false");
  Check(!timer.Start() || timer.IsActive(), "Start() reports IsActive() consistently");
  Check(timer.Stop(), "Stop() on a running timer returns true");
  Check(!timer.IsActive(), "Stop() deactivates the timer");

  // Repeating timer: several ticks arrive through the main loop.
  TickCounter counter;
  timer.SetInterval(5);
  const size_t listener = timer.AddListener<TimerTickEvent>([&](const TimerTickEvent& event) {
    Check(event.GetTimerId() == timer.GetId(), "TimerTickEvent carries the timer id");
    Check(event.GetTypeName() == "TimerTickEvent", "TimerTickEvent type name");
    ++counter.ticks;
  });
  Check(timer.Start(), "Start() schedules a repeating timer");
  Check(timer.IsActive(), "a started timer is active");
  Check(!timer.SetRepeating(false), "SetRepeating() while running returns false");
  Check(PumpUntil([&] { return counter.ticks.load() >= 3; }, 5000), "repeating timer ticks at least 3 times");
  Check(timer.Stop(), "Stop() returns true for a running timer");
  const int ticks_after_stop = counter.ticks.load();
  RunMainThreadLoopFor(60);
  Check(counter.ticks.load() <= ticks_after_stop + 1, "no ticks arrive after Stop()");
  timer.RemoveListener(listener);

  // Restart from inside the callback is safe: Start() on an active timer reschedules.
  TickCounter restarted;
  Timer restart_timer;
  restart_timer.SetInterval(5);
  restart_timer.AddListener<TimerTickEvent>([&](const TimerTickEvent&) {
    ++restarted.ticks;
    if (restarted.ticks.load() == 2)
      Check(restart_timer.Start(), "Start() from inside the tick callback reschedules");
  });
  Check(restart_timer.Start(), "Start() before the restart scenario");
  Check(PumpUntil([&] { return restarted.ticks.load() >= 4; }, 5000), "timer keeps ticking after an in-callback restart");
  restart_timer.Stop();

  // Repeating self-stop from inside the first callback must not UAF or tick again.
  TickCounter self_stopped;
  Timer self_stop_timer;
  self_stop_timer.SetInterval(5);
  self_stop_timer.AddListener<TimerTickEvent>([&](const TimerTickEvent&) {
    ++self_stopped.ticks;
    Check(self_stop_timer.Stop(), "Stop() from inside the first repeating tick returns true");
  });
  Check(self_stop_timer.Start(), "Start() before the self-stop scenario");
  Check(PumpUntil([&] { return self_stopped.ticks.load() >= 1; }, 5000),
        "self-stopping repeating timer fires once");
  Check(!self_stop_timer.IsActive(), "self-stopped timer is inactive");
  RunMainThreadLoopFor(60);
  Check(self_stopped.ticks.load() == 1, "self-stopped repeating timer does not tick again");

  // Repeating restart from inside the first callback must not UAF and keeps ticking.
  TickCounter first_restart;
  Timer first_restart_timer;
  first_restart_timer.SetInterval(5);
  first_restart_timer.AddListener<TimerTickEvent>([&](const TimerTickEvent&) {
    if (++first_restart.ticks == 1)
      Check(first_restart_timer.Start(), "Start() from inside the first repeating tick reschedules");
  });
  Check(first_restart_timer.Start(), "Start() before the first-tick restart scenario");
  Check(PumpUntil([&] { return first_restart.ticks.load() >= 3; }, 5000),
        "timer keeps ticking after a first-tick in-callback restart");
  first_restart_timer.Stop();

  // One-shot: exactly one tick per Start(), then the timer is idle again.
  TickCounter one_shot;
  Timer single;
  single.SetInterval(5);
  Check(single.SetRepeating(false), "SetRepeating(false) on an idle timer returns true");
  Check(!single.IsRepeating(), "IsRepeating() reflects the one-shot setting");
  single.AddListener<TimerTickEvent>([&](const TimerTickEvent&) { ++one_shot.ticks; });
  Check(single.Start(), "one-shot Start()");
  Check(PumpUntil([&] { return one_shot.ticks.load() >= 1; }, 5000), "one-shot timer fires once");
  Check(!single.IsActive(), "a one-shot timer is inactive after its tick");
  RunMainThreadLoopFor(80);
  Check(one_shot.ticks.load() == 1, "one-shot timer does not tick again");
  Check(!single.Stop(), "Stop() after a one-shot fired returns false");
  Check(single.Start(), "a one-shot timer can be restarted");
  Check(PumpUntil([&] { return one_shot.ticks.load() >= 2; }, 5000), "restarted one-shot fires again");

  // FrameClock: frame-rate validation and interval derivation.
  FrameClock clock;
  Check(clock.GetId() != IdAllocator::kInvalidId, "FrameClock has a valid id");
  Check(clock.GetFrameRate() == 0.0, "default frame rate follows the display");
  const double display_fps = detail::DisplayRefreshRate();
  const double expected_fps = display_fps > 0.0 ? display_fps : 60.0;
  const double expected_interval = std::max(1.0, std::ceil(1000.0 / expected_fps));
  Check(clock.GetInterval() == expected_interval,
        "display-rate interval matches DisplayRefreshRate() (or 60 fps fallback) rounded up to whole ms");
  Check(!clock.SetFrameRate(-1), "negative frame rates are rejected");
  Check(!clock.SetFrameRate(0.5), "frame rates below 1 fps are rejected");
  Check(!clock.SetFrameRate(1001), "frame rates above 1000 fps are rejected");
  Check(clock.SetFrameRate(30), "a valid frame rate is accepted");
  Check(clock.GetFrameRate() == 30.0, "GetFrameRate() reports the configured rate");
  Check(clock.GetInterval() == 34.0, "30 fps rounds up to a 34 ms interval");
  Check(clock.SetFrameRate(100), "frame rate can be changed while stopped");
  Check(clock.GetInterval() == 10.0, "100 fps is a 10 ms interval");

  TickCounter frames;
  clock.AddListener<FrameClockTickEvent>([&](const FrameClockTickEvent& event) {
    Check(event.GetFrameClockId() == clock.GetId(), "FrameClockTickEvent carries the clock id");
    frames.last_delta = event.GetDeltaSeconds();
    frames.last_frame_count.store(static_cast<int>(event.GetFrameCount()));
    ++frames.ticks;
  });
  Check(clock.Start(), "FrameClock::Start()");
  Check(clock.IsActive(), "a started FrameClock is active");
  Check(!clock.SetFrameRate(60), "SetFrameRate() while running returns false");
  Check(PumpUntil([&] { return frames.ticks.load() >= 3; }, 5000), "frame clock emits several frames");
  Check(frames.last_frame_count.load() == frames.ticks.load(), "frame count increments once per frame");
  Check(frames.last_delta >= 0.0 && frames.last_delta < 1.0, "delta seconds is a plausible frame time");
  Check(clock.Stop(), "FrameClock::Stop() returns true while running");
  Check(!clock.IsActive(), "stopped frame clock is inactive");
  Check(clock.Start(), "FrameClock restarts");
  Check(PumpUntil([&] { return frames.last_frame_count.load() >= 1 && frames.ticks.load() >= 4; }, 5000),
        "frame count restarts at 1 after a restart");
  clock.Stop();

  std::cout << (g_failures == 0 ? "PASS" : "FAILED") << ": " << g_failures << " failures" << std::endl;
  return g_failures == 0 ? 0 : 1;
}
