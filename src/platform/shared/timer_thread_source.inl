// Shared worker-thread timer source for platforms whose main loop has no public
// timer API (Android, OpenHarmony). A worker sleeps between ticks and posts each
// one to the main thread through the dispatcher, which requires an initialized
// host; without one TimerSourceSupported() reports false.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

#include "../../../foundation/dispatcher.h"
#include "../../../timer_internal.h"

namespace nativeapi::detail {
namespace {

class ThreadTimerSource : public TimerSource {
 public:
  ~ThreadTimerSource() override { Stop(); }

  bool Start(double interval_ms, bool repeating, std::function<void()> fire) override {
    if (worker_.joinable() || !fire)
      return false;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      fire_ = std::move(fire);
      stopping_ = false;
    }
    const auto interval = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double, std::milli>(std::max(1.0, interval_ms)));
    try {
      worker_ = std::thread([this, interval, repeating] { Run(interval, repeating); });
    } catch (...) {
      std::lock_guard<std::mutex> lock(mutex_);
      fire_ = nullptr;
      return false;
    }
    return true;
  }

  void Stop() override {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stopping_ = true;
      fire_ = nullptr;
    }
    cv_.notify_all();
    if (worker_.joinable()) {
      if (worker_.get_id() == std::this_thread::get_id())
        worker_.detach();
      else
        worker_.join();
    }
  }

 private:
  void Run(std::chrono::steady_clock::duration interval, bool repeating) {
    auto next = std::chrono::steady_clock::now() + interval;
    for (;;) {
      {
        std::unique_lock<std::mutex> lock(mutex_);
        if (cv_.wait_until(lock, next, [this] { return stopping_; }))
          return;
      }
      std::function<void()> fire;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        fire = fire_;
      }
      if (!fire)
        return;
      // Delivery is the dispatcher's: always on the main thread, dropped only
      // when the host went away.
      (void)RunOnMainThread(std::move(fire));
      if (!repeating)
        return;
      next += interval;
    }
  }

  std::mutex mutex_;
  std::condition_variable cv_;
  bool stopping_ = true;
  std::function<void()> fire_;
  std::thread worker_;
};

}  // namespace

bool TimerSourceSupported() {
  return IsMainThreadDispatchSupported();
}

std::unique_ptr<TimerSource> CreateTimerSource() {
  return std::make_unique<ThreadTimerSource>();
}

double DisplayRefreshRate() {
  return 0.0;
}

}  // namespace nativeapi::detail
