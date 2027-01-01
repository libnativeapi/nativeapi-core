// clang-format off
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// clang-format on

#include <cmath>
#include <functional>
#include <mutex>
#include <unordered_map>

#include "../../timer_internal.h"

namespace nativeapi::detail {
namespace {

// SetTimer() with a null HWND posts WM_TIMER to the calling thread's queue, and
// DispatchMessage() hands it to the TIMERPROC registered here. The id SetTimer
// returns is the key back to the source that scheduled it.
using TimerRegistry = std::unordered_map<UINT_PTR, TimerSource*>;

TimerRegistry& Registry() {
  // Timer callbacks may still be queued when static teardown runs.
  static auto* registry = new TimerRegistry();
  return *registry;
}

std::mutex& RegistryMutex() {
  static std::mutex mutex;
  return mutex;
}

class WindowsTimerSource : public TimerSource {
 public:
  ~WindowsTimerSource() override { Stop(); }

  bool Start(double interval_ms, bool repeating, std::function<void()> fire) override {
    if (timer_id_ != 0 || !fire)
      return false;
    fire_ = std::move(fire);
    repeating_ = repeating;
    const UINT elapsed = static_cast<UINT>(std::max(1.0, std::ceil(interval_ms)));
    const UINT_PTR id = SetTimer(nullptr, 0, elapsed, &WindowsTimerSource::OnTimer);
    if (id == 0) {
      fire_ = nullptr;
      return false;
    }
    timer_id_ = id;
    {
      std::lock_guard<std::mutex> lock(RegistryMutex());
      Registry()[id] = this;
    }
    return true;
  }

  void Stop() override {
    fire_ = nullptr;
    if (timer_id_ == 0)
      return;
    KillTimer(nullptr, timer_id_);
    {
      std::lock_guard<std::mutex> lock(RegistryMutex());
      Registry().erase(timer_id_);
    }
    timer_id_ = 0;
  }

 private:
  static void CALLBACK OnTimer(HWND hwnd, UINT message, UINT_PTR timer_id, DWORD time) {
    (void)hwnd;
    (void)message;
    (void)time;
    TimerSource* source = nullptr;
    {
      std::lock_guard<std::mutex> lock(RegistryMutex());
      auto it = Registry().find(timer_id);
      if (it != Registry().end())
        source = it->second;
    }
    auto* self = static_cast<WindowsTimerSource*>(source);
    if (!self)
      return;
    std::function<void()> fire = self->fire_;
    // A one-shot releases itself before firing so Stop() inside the callback
    // and a restart from the callback both see an idle source.
    if (!self->repeating_)
      self->Stop();
    if (fire)
      fire();
  }

  UINT_PTR timer_id_ = 0;
  bool repeating_ = true;
  std::function<void()> fire_;
};

}  // namespace

bool TimerSourceSupported() {
  return true;
}

std::unique_ptr<TimerSource> CreateTimerSource() {
  return std::make_unique<WindowsTimerSource>();
}

double DisplayRefreshRate() {
  DEVMODEW mode = {};
  mode.dmSize = sizeof(mode);
  if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode) &&
      mode.dmDisplayFrequency > 1) {
    return static_cast<double>(mode.dmDisplayFrequency);
  }
  return 0.0;
}

}  // namespace nativeapi::detail
