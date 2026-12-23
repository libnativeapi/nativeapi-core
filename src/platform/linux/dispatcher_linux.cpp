#include "../../foundation/dispatcher_platform.h"
#include "../../foundation/dispatcher_common.h"

#include <glib.h>

#include <deque>
#include <mutex>

namespace nativeapi {
namespace dispatcher_platform {

namespace {

struct MainThreadQueue {
  std::mutex mutex;
  std::deque<std::function<void()>> tasks;
  bool wake_pending = false;
};

MainThreadQueue& Queue() {
  // Heap-allocated so background posts during shutdown cannot race static teardown.
  static auto* queue = new MainThreadQueue();
  return *queue;
}

gboolean DrainMainThreadQueue(gpointer) {
  std::deque<std::function<void()>> batch;
  {
    auto& q = Queue();
    std::lock_guard<std::mutex> lock(q.mutex);
    batch.swap(q.tasks);
    q.wake_pending = false;
  }

  for (auto& work : batch) {
    if (!work) {
      continue;
    }
    try {
      work();
    } catch (...) {
      // Never unwind C++ exceptions across GLib C callback boundaries.
    }
  }
  return G_SOURCE_REMOVE;
}

}  // namespace

bool PlatformIsMainThread() {
  return dispatcher_internal::IsMainThreadByCapturedId();
}

void PlatformSetMainThread() {
  dispatcher_internal::CaptureCallerAsMainThread();
}

bool PlatformIsMainThreadDispatchSupported() {
  return true;
}

bool PlatformRunOnMainThread(std::function<void()> fn) {
  if (!fn) {
    return true;
  }

  bool should_schedule = false;
  {
    auto& q = Queue();
    std::lock_guard<std::mutex> lock(q.mutex);
    q.tasks.push_back(std::move(fn));
    if (!q.wake_pending) {
      q.wake_pending = true;
      should_schedule = true;
    }
  }

  if (should_schedule) {
    // g_idle_add() is thread-safe and attaches the source to the default main
    // context, waking any blocked g_main_context_iteration() on the main thread.
    g_idle_add(DrainMainThreadQueue, nullptr);
  }
  return true;
}

bool PlatformRunMainThreadLoopFor(int timeout_ms) {
  GMainContext* context = g_main_context_default();
  if (timeout_ms <= 0) {
    while (g_main_context_iteration(context, FALSE)) {
    }
    return true;
  }

  const gint64 deadline = g_get_monotonic_time() + static_cast<gint64>(timeout_ms) * 1000;
  while (g_main_context_iteration(context, FALSE)) {
  }

  const gint64 now = g_get_monotonic_time();
  if (now >= deadline) {
    return true;
  }

  bool timed_out = false;
  const guint remaining_ms = static_cast<guint>((deadline - now + 999) / 1000);
  GSource* timer = g_timeout_source_new(remaining_ms);
  g_source_set_callback(
      timer,
      [](gpointer data) -> gboolean {
        *static_cast<bool*>(data) = true;
        return G_SOURCE_REMOVE;
      },
      &timed_out, nullptr);
  g_source_attach(timer, context);

  while (!timed_out && g_get_monotonic_time() < deadline) {
    g_main_context_iteration(context, TRUE);
  }

  g_source_destroy(timer);
  g_source_unref(timer);
  return true;
}

}  // namespace dispatcher_platform
}  // namespace nativeapi
