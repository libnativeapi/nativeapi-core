#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include "foundation/event.h"
#include "foundation/event_emitter.h"
#include "foundation/id_allocator.h"

namespace nativeapi {

typedef IdAllocator::IdType TimerId;
typedef IdAllocator::IdType FrameClockId;

/** @brief Base class for events emitted by Timer. */
class TimerEvent : public Event {
 public:
  TimerEvent() = default;
  explicit TimerEvent(TimerId timer_id) : timer_id_(timer_id) {}
  ~TimerEvent() override = default;

  /** @brief Returns the id of the Timer that emitted this event. */
  TimerId GetTimerId() const { return timer_id_; }
  std::string GetTypeName() const override { return "TimerEvent"; }

 private:
  TimerId timer_id_ = IdAllocator::kInvalidId;
};

/** @brief Emitted on the main thread each time a Timer fires. */
class TimerTickEvent : public TimerEvent {
 public:
  TimerTickEvent() = default;
  explicit TimerTickEvent(TimerId timer_id) : TimerEvent(timer_id) {}
  std::string GetTypeName() const override { return "TimerTickEvent"; }
};

/** @brief Base class for events emitted by FrameClock. */
class FrameClockEvent : public Event {
 public:
  FrameClockEvent() = default;
  FrameClockEvent(FrameClockId frame_clock_id, uint64_t frame_count, double delta_seconds)
      : frame_clock_id_(frame_clock_id), frame_count_(frame_count), delta_seconds_(delta_seconds) {}
  ~FrameClockEvent() override = default;

  /** @brief Returns the id of the FrameClock that emitted this event. */
  FrameClockId GetFrameClockId() const { return frame_clock_id_; }
  /** @brief Returns the number of frames emitted since Start(), starting at 1. */
  uint64_t GetFrameCount() const { return frame_count_; }
  /** @brief Returns the seconds elapsed since the previous frame; the first frame reports 0. */
  double GetDeltaSeconds() const { return delta_seconds_; }
  std::string GetTypeName() const override { return "FrameClockEvent"; }

 private:
  FrameClockId frame_clock_id_ = IdAllocator::kInvalidId;
  uint64_t frame_count_ = 0;
  double delta_seconds_ = 0.0;
};

/** @brief Emitted on the main thread once per frame while a FrameClock is running. */
class FrameClockTickEvent : public FrameClockEvent {
 public:
  FrameClockTickEvent() = default;
  FrameClockTickEvent(FrameClockId frame_clock_id, uint64_t frame_count, double delta_seconds)
      : FrameClockEvent(frame_clock_id, frame_count, delta_seconds) {}
  std::string GetTypeName() const override { return "FrameClockTickEvent"; }
};

/**
 * @brief A main-loop timer that emits TimerTickEvent on the main thread.
 *
 * Timer is the Layer 1 primitive every binding previously hand-rolled
 * (SetTimer, CFRunLoopTimer, g_timeout_add): one-shot and repeating
 * callbacks scheduled on the platform's main loop, so no second event
 * loop or per-binding thread is needed. The tick is delivered as an event
 * on the main thread; the Timer itself owns no thread on desktop platforms.
 *
 * A Timer that has listeners starts its native source on Start(). Stop()
 * cancels it; Start() on a stopped timer restarts it. A one-shot timer
 * (IsRepeating() false) stops itself after the first tick and must be
 * restarted with Start() to fire again.
 *
 * @note Not thread-safe: construct the Timer, call Start()/Stop() and destroy
 * it on the main thread; events are emitted on the main thread.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - NSTimer on the main run loop (common modes).
 * - Windows: ✅ Fully supported - SetTimer on the main thread's message queue;
 *   resolution is the system timer granularity (about 15.6 ms) unless the host
 *   raised it, so intervals below that are rounded up.
 * - Linux: ✅ Fully supported - g_timeout_add_full on the default main context.
 * - Android: ⚠️ Worker thread - A worker thread sleeps between ticks and posts
 *   each one to the main Looper; needs an initialized host (otherwise
 *   IsSupported() is false and Start() returns false).
 * - iOS: ✅ Fully supported - NSTimer on the main run loop.
 * - OpenHarmony: ⚠️ Worker thread - Posted through the initialized UI host;
 *   without one IsSupported() is false and Start() returns false.
 *
 * Typical usage:
 * @code
 * using namespace nativeapi;
 * Timer timer;
 * timer.SetInterval(500);
 * timer.AddListener<TimerTickEvent>([](const TimerTickEvent& event) { OnTick(event); });
 * timer.Start();   // TimerTickEvent every 500 ms until Stop()
 * @endcode
 */
class Timer : public EventEmitter<TimerEvent> {
 public:
  /** @brief Constructs a repeating 1000 ms timer that is not running. */
  Timer();
  virtual ~Timer();
  Timer(const Timer&) = delete;
  Timer& operator=(const Timer&) = delete;
  Timer(Timer&&) = delete;
  Timer& operator=(Timer&&) = delete;

  /**
   * @brief Checks whether timers can be scheduled on this platform.
   * @return true when Start() can schedule a native or main-thread timer source;
   *         false on platforms without a main loop (plain WASI) and on Android /
   *         OpenHarmony before the host is initialized.
   */
  static bool IsSupported();

  /** @brief Returns the id of this timer, unique for the lifetime of the process. */
  TimerId GetId() const;

  /** @brief Sets the interval between ticks in milliseconds (at least 1.0). */
  void SetInterval(double interval_ms);
  /** @brief Returns the interval between ticks in milliseconds. Default 1000. */
  double GetInterval() const;

  /**
   * @brief Sets whether the timer repeats after its first tick.
   * @param is_repeating true to tick until Stop(); false to tick once per Start().
   * @return false if the timer is running; the value is then left unchanged.
   */
  bool SetRepeating(bool is_repeating);
  /** @brief Checks if the timer repeats after its first tick. Default true. */
  bool IsRepeating() const;

  /**
   * @brief Starts (or restarts) the timer.
   * @return false if timers are unsupported on this platform or the native
   *         source could not be scheduled; the timer is then not running.
   */
  bool Start();
  /** @brief Stops the timer. Returns false unless it was running. */
  bool Stop();
  /** @brief Checks if the timer is running and will emit further ticks. */
  bool IsActive() const;

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief A per-frame callback clock that emits FrameClockTickEvent on the main thread.
 *
 * FrameClock drives animations and render loops from the platform's main
 * loop at a fixed frame rate, or at the display refresh rate where the
 * platform can report it (SetFrameRate(0)). Each tick carries the frame
 * count and the seconds elapsed since the previous frame, so callers do not
 * need their own clock. It is a Timer in frame terms: no thread of its own on
 * desktop platforms, events on the main thread, lazy start on the first tick.
 *
 * @note Not thread-safe: construct the FrameClock, call Start()/Stop() and
 * destroy it on the main thread; events are emitted on the main thread.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - NSTimer; frame rate 0 reads the main display's
 *   refresh rate (60 when unknown). Ticks arrive during live resize and
 *   scrolling because the timer is scheduled in common run loop modes.
 * - Windows: ✅ Fully supported - SetTimer; frame rate 0 reads the current
 *   display mode's refresh rate. The system timer granularity (about 15.6 ms)
 *   caps the achievable rate near 60 fps.
 * - Linux: ✅ Fully supported - g_timeout_add_full; frame rate 0 falls back to 60.
 * - Android: ⚠️ Worker thread - Posted to the main Looper through an
 *   initialized host; frame rate 0 falls back to 60.
 * - iOS: ✅ Fully supported - NSTimer; frame rate 0 falls back to 60.
 * - OpenHarmony: ⚠️ Worker thread - Posted through the initialized UI host;
 *   frame rate 0 falls back to 60.
 *
 * Typical usage:
 * @code
 * using namespace nativeapi;
 * FrameClock clock;
 * clock.SetFrameRate(0);  // display refresh rate where available
 * clock.AddListener<FrameClockTickEvent>([](const FrameClockTickEvent& e) {
 *   Advance(e.GetDeltaSeconds());
 * });
 * clock.Start();
 * @endcode
 */
class FrameClock : public EventEmitter<FrameClockEvent> {
 public:
  /** @brief Constructs a stopped frame clock targeting the display refresh rate. */
  FrameClock();
  virtual ~FrameClock();
  FrameClock(const FrameClock&) = delete;
  FrameClock& operator=(const FrameClock&) = delete;
  FrameClock(FrameClock&&) = delete;
  FrameClock& operator=(FrameClock&&) = delete;

  /**
   * @brief Checks whether a frame clock can run on this platform.
   * @return true when Start() can schedule frames; see Timer::IsSupported().
   */
  static bool IsSupported();

  /** @brief Returns the id of this frame clock, unique for the lifetime of the process. */
  FrameClockId GetId() const;

  /**
   * @brief Sets the target frame rate in frames per second.
   * @param frame_rate Frames per second in the range 1.0 to 1000.0, or 0 to follow
   *        the display refresh rate where the platform reports it (60 otherwise).
   * @return false if the clock is running or the value is out of range.
   */
  bool SetFrameRate(double frame_rate);
  /** @brief Returns the configured frame rate in frames per second; 0 means display rate. */
  double GetFrameRate() const;

  /** @brief Returns the frame interval the clock is actually using, in milliseconds. */
  double GetInterval() const;

  /**
   * @brief Starts (or restarts) the clock; the frame count restarts at 1.
   * @return false if unsupported or the source could not be scheduled.
   */
  bool Start();
  /** @brief Stops the clock. Returns false unless it was running. */
  bool Stop();
  /** @brief Checks if the clock is running and will emit further frames. */
  bool IsActive() const;

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
