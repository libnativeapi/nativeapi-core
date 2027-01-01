#include <glib.h>

#include <algorithm>
#include <cmath>
#include <functional>

#include "../../timer_internal.h"

namespace nativeapi::detail {
namespace {

// g_timeout_add_full() on the default main context: the same loop GTK runs.
class LinuxTimerSource : public TimerSource {
 public:
  ~LinuxTimerSource() override { Stop(); }

  bool Start(double interval_ms, bool repeating, std::function<void()> fire) override {
    if (source_id_ != 0 || !fire)
      return false;
    fire_ = std::move(fire);
    repeating_ = repeating;
    const guint interval = static_cast<guint>(std::max(1.0, std::ceil(interval_ms)));
    source_id_ = g_timeout_add_full(G_PRIORITY_DEFAULT, interval, &LinuxTimerSource::OnDispatch, this,
                                    nullptr);
    if (source_id_ == 0) {
      fire_ = nullptr;
      return false;
    }
    return true;
  }

  void Stop() override {
    fire_ = nullptr;
    if (source_id_ == 0)
      return;
    g_source_remove(source_id_);
    source_id_ = 0;
  }

 private:
  static gboolean OnDispatch(gpointer data) {
    auto* self = static_cast<LinuxTimerSource*>(data);
    std::function<void()> fire = self->fire_;
    if (!self->repeating_) {
      // A one-shot releases itself before firing so Stop() inside the callback
      // and a restart from the callback both see an idle source.
      self->source_id_ = 0;
      if (fire)
        fire();
      return G_SOURCE_REMOVE;
    }
    if (fire)
      fire();
    // Stop() or a restart inside fire() destroys `self` and already removed
    // this GSource; returning G_SOURCE_CONTINUE will not reschedule a removed
    // source and avoids dereferencing `self` after destruction.
    return G_SOURCE_CONTINUE;
  }

  guint source_id_ = 0;
  bool repeating_ = true;
  std::function<void()> fire_;
};

}  // namespace

bool TimerSourceSupported() {
  return true;
}

std::unique_ptr<TimerSource> CreateTimerSource() {
  return std::make_unique<LinuxTimerSource>();
}

double DisplayRefreshRate() {
  // GDK does not expose a refresh rate without a GdkMonitor; the shared code
  // falls back to 60 fps.
  return 0.0;
}

}  // namespace nativeapi::detail
