#include <atomic>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <vector>

#include "../src/background_task.h"
#include "../src/capi/background_task_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/platform/shared/background_task_registry.h"

namespace {

using namespace nativeapi;

int g_failures = 0;

void Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    ++g_failures;
  }
}

void TestRegistryWatchdogAutoEnd() {
  detail::BackgroundTaskRegistry<int> registry;
  int release_count = 0;
  int last_released_native = 0;
  bool expired_called = false;

  auto sentinel = std::make_shared<int>(42);
  std::weak_ptr<int> weak_sentinel = sentinel;

  const BackgroundTaskId id = registry.Reserve([sentinel = std::move(sentinel), &expired_called]() {
    expired_called = true;
    // Deliberately forget to call End(id) to verify watchdog-safe auto-release.
    (void)sentinel;
  });
  Check(id != 0, "Reserve must allocate non-zero task id");
  Check(registry.Commit(id, 777), "Commit must succeed on active reservation");
  Check(registry.Contains(id), "Committed task must be active");
  Check(!weak_sentinel.expired(), "Callback capture must stay alive while active");

  const bool handled = registry.Expire(id, [&](int native_id) {
    ++release_count;
    last_released_native = native_id;
  });

  Check(handled, "Expire must process active task");
  Check(expired_called, "on_expiration callback must run on Expire");
  Check(weak_sentinel.expired(),
        "on_expiration std::function must be destroyed immediately after firing");
  Check(release_count == 1 && last_released_native == 777,
        "Watchdog fallback must automatically release native lease exactly once");
  Check(!registry.Contains(id), "Expired task must be removed from active map");
  Check(!registry.End(id, [&](int) { ++release_count; }),
        "End after expiration must return false and not double-release");
  Check(release_count == 1, "Native lease must never be released more than once");
}

void TestRegistryReentrantEndInsideExpiration() {
  detail::BackgroundTaskRegistry<int> registry;
  int release_count = 0;
  bool inner_end_result = false;
  bool inner_second_end_result = true;

  BackgroundTaskId id = 0;
  auto sentinel = std::make_shared<int>(7);
  std::weak_ptr<int> weak_sentinel = sentinel;

  id = registry.Reserve([&registry, &id, &release_count, &inner_end_result,
                         &inner_second_end_result, sentinel = std::move(sentinel)]() {
    (void)sentinel;
    inner_end_result = registry.End(id, [&](int) { ++release_count; });
    inner_second_end_result = registry.End(id, [&](int) { ++release_count; });
  });
  Check(registry.Commit(id, 888), "Commit must succeed");

  Check(registry.Expire(id, [&](int) { ++release_count; }),
        "Expire must run reentrant on_expiration");
  Check(inner_end_result, "First End inside on_expiration must return true");
  Check(!inner_second_end_result, "Second End inside on_expiration must return false");
  Check(release_count == 1, "Native lease must be released exactly once even with reentrant End");
  Check(weak_sentinel.expired(), "Callback closure must be destroyed immediately after returning");
  Check(!registry.Contains(id), "Task must no longer be active");
}

void TestRegistryThrowingExpirationStillReleasesLease() {
  detail::BackgroundTaskRegistry<int> registry;
  int release_count = 0;
  auto sentinel = std::make_shared<int>(9);
  std::weak_ptr<int> weak_sentinel = sentinel;

  const BackgroundTaskId id = registry.Insert(555, [sentinel = std::move(sentinel)]() {
    (void)sentinel;
    throw std::runtime_error("boom");
  });

  Check(registry.Expire(id, [&](int) { ++release_count; }), "Expire must catch exceptions");
  Check(release_count == 1, "Fallback release must run even when on_expiration throws");
  Check(weak_sentinel.expired(), "Callback closure must be destroyed even after throwing");
  Check(!registry.Contains(id), "Task must be cleaned up after throwing callback");
}

void TestRegistryEndBeforeExpire() {
  detail::BackgroundTaskRegistry<int> registry;
  int release_count = 0;
  bool callback_called = false;
  auto sentinel = std::make_shared<int>(11);
  std::weak_ptr<int> weak_sentinel = sentinel;

  const BackgroundTaskId id =
      registry.Insert(123, [sentinel = std::move(sentinel), &callback_called]() {
        (void)sentinel;
        callback_called = true;
      });

  Check(registry.End(id, [&](int) { ++release_count; }), "End must return true once");
  Check(release_count == 1, "End must release native lease once");
  Check(weak_sentinel.expired(), "End must destroy on_expiration immediately");
  Check(!registry.End(id, [&](int) { ++release_count; }), "Duplicate End must return false");
  Check(!registry.Expire(id, [&](int) { ++release_count; }),
        "Expire after End must be a no-op");
  Check(!callback_called, "on_expiration must not run after End");
  Check(release_count == 1, "Lease must remain released once");
}

void TestRegistryExpireBeforeCommitRace() {
  detail::BackgroundTaskRegistry<int> registry;
  int release_count = 0;
  bool callback_called = false;
  auto sentinel = std::make_shared<int>(13);
  std::weak_ptr<int> weak_sentinel = sentinel;

  const BackgroundTaskId id =
      registry.Reserve([sentinel = std::move(sentinel), &callback_called]() {
        (void)sentinel;
        callback_called = true;
      });

  // Simulate OS firing expiration before Commit() runs.
  Check(registry.Expire(id, [&](int) { ++release_count; }),
        "Expire before Commit must still invoke on_expiration");
  Check(callback_called, "on_expiration must run when expiring before Commit");
  Check(weak_sentinel.expired(), "Callback must be destroyed immediately");
  Check(release_count == 0, "Uncommitted reservation has no native lease yet");

  // Commit must detect early expiration and return false so caller releases immediately.
  Check(!registry.Commit(id, 999), "Commit must return false after early expiration");
  Check(!registry.Contains(id), "Slot must be removed after failed Commit");
}

void TestRegistryAbortAndClearAll() {
  detail::BackgroundTaskRegistry<int> registry;
  auto aborted_sentinel = std::make_shared<int>(1);
  std::weak_ptr<int> weak_aborted = aborted_sentinel;

  const BackgroundTaskId reserved = registry.Reserve([aborted_sentinel = std::move(aborted_sentinel)]() {
    (void)aborted_sentinel;
  });
  registry.AbortReservation(reserved);
  Check(weak_aborted.expired(), "AbortReservation must destroy callback immediately");
  Check(!registry.Contains(reserved), "Aborted reservation must not be active");

  int cleared_releases = 0;
  bool cleared_callback_invoked = false;
  auto clear_sentinel = std::make_shared<int>(2);
  std::weak_ptr<int> weak_clear = clear_sentinel;

  (void)registry.Insert(10, [clear_sentinel = std::move(clear_sentinel), &cleared_callback_invoked]() {
    (void)clear_sentinel;
    cleared_callback_invoked = true;
  });
  (void)registry.Insert(20, nullptr);
  Check(registry.ActiveCount() == 2, "ActiveCount must equal 2 before ClearAll");

  registry.ClearAll([&](int) { ++cleared_releases; });
  Check(cleared_releases == 2, "ClearAll must release every active lease");
  Check(!cleared_callback_invoked, "ClearAll must not invoke expiration callbacks");
  Check(weak_clear.expired(), "ClearAll must destroy all stored callbacks");
  Check(registry.ActiveCount() == 0, "ActiveCount must be 0 after ClearAll");
}

void TestRegistryConcurrentEndVsExpire() {
  detail::BackgroundTaskRegistry<int> registry;
  constexpr int kTaskCount = 64;
  std::vector<std::atomic<int>> releases(kTaskCount);
  for (auto& r : releases) {
    r.store(0);
  }

  std::vector<BackgroundTaskId> ids;
  ids.reserve(kTaskCount);
  for (int i = 0; i < kTaskCount; ++i) {
    ids.push_back(registry.Insert(i, []() {}));
  }

  std::thread ender([&]() {
    for (int i = 0; i < kTaskCount; ++i) {
      registry.End(ids[i], [&](int idx) { releases[idx].fetch_add(1); });
    }
  });
  std::thread expirer([&]() {
    for (int i = 0; i < kTaskCount; ++i) {
      registry.Expire(ids[i], [&](int idx) { releases[idx].fetch_add(1); });
    }
  });
  ender.join();
  expirer.join();

  for (int i = 0; i < kTaskCount; ++i) {
    Check(releases[i].load() == 1,
          "Concurrent End vs Expire must release each lease exactly once");
  }
  Check(registry.ActiveCount() == 0, "All tasks must be drained after concurrent End/Expire");
}

void TestHostManagerLifecycleAndConcurrency() {
  auto& manager = BackgroundTaskManager::GetInstance();
  Check(&manager == &BackgroundTaskManager::GetInstance(), "GetInstance must return singleton");
  Check(BackgroundTaskManager::IsSupported(), "BackgroundTaskManager must be supported on desktop");

  Check(!manager.EndTask(0), "EndTask(0) must return false");
  Check(!manager.EndTask(987654321ULL), "EndTask(unknown) must return false");
  Check(manager.GetRemainingTimeMs(0) == 0, "GetRemainingTimeMs(0) must return 0");
  Check(manager.GetRemainingTimeMs(987654321ULL) == 0,
        "GetRemainingTimeMs(unknown) must return 0");

  // Basic lifecycle + empty reason + null callback + callback destruction on EndTask.
  auto sentinel = std::make_shared<int>(100);
  std::weak_ptr<int> weak_sentinel = sentinel;
  const BackgroundTaskId id1 = manager.BeginTask("Flush WAL", [sentinel = std::move(sentinel)]() {
    (void)sentinel;
  });
  const BackgroundTaskId id2 = manager.BeginTask("", nullptr);

  Check(id1 != 0 && id2 != 0 && id1 != id2,
        "BeginTask must return distinct non-zero IDs (including empty reason / null callback)");
  Check(manager.GetRemainingTimeMs(id1) == -1,
        "Desktop GetRemainingTimeMs must return -1 for active task");
  Check(manager.GetRemainingTimeMs(id2) == -1,
        "Desktop GetRemainingTimeMs must return -1 for active task with empty reason");
  Check(!weak_sentinel.expired(), "Callback must stay alive while task is active");

  Check(manager.EndTask(id1), "First EndTask(id1) must return true");
  Check(weak_sentinel.expired(), "EndTask must destroy on_expiration immediately");
  Check(!manager.EndTask(id1), "Second EndTask(id1) must be idempotent and return false");
  Check(manager.GetRemainingTimeMs(id1) == 0, "Ended task must report 0 remaining ms");
  Check(manager.EndTask(id2), "First EndTask(id2) must return true");
  Check(!manager.EndTask(id2), "Second EndTask(id2) must return false");

  // Multi-threaded BeginTask / GetRemainingTimeMs / racing EndTask.
  constexpr int kThreads = 8;
  constexpr int kTasksPerThread = 25;
  std::mutex ids_mutex;
  std::set<BackgroundTaskId> all_ids;
  std::atomic<int> total_end_successes{0};

  std::vector<std::thread> workers;
  workers.reserve(kThreads);
  for (int t = 0; t < kThreads; ++t) {
    workers.emplace_back([&, t]() {
      for (int i = 0; i < kTasksPerThread; ++i) {
        const BackgroundTaskId id =
            manager.BeginTask("worker-" + std::to_string(t) + "-" + std::to_string(i), []() {});
        if (id != 0) {
          {
            std::lock_guard<std::mutex> lock(ids_mutex);
            all_ids.insert(id);
          }
          (void)manager.GetRemainingTimeMs(id);
          // Race two EndTask calls on the same id from two threads.
          std::atomic<int> ended{0};
          std::thread racer([&]() {
            if (manager.EndTask(id)) {
              ended.fetch_add(1);
            }
          });
          if (manager.EndTask(id)) {
            ended.fetch_add(1);
          }
          racer.join();
          if (ended.load() == 1) {
            total_end_successes.fetch_add(1);
          }
        }
      }
    });
  }
  for (auto& w : workers) {
    w.join();
  }

  Check(all_ids.size() == static_cast<size_t>(kThreads * kTasksPerThread),
        "All concurrently allocated BackgroundTaskIds must be unique");
  Check(total_end_successes.load() == kThreads * kTasksPerThread,
        "Racing EndTask calls must succeed exactly once per task");
}

struct CUserDataTracker {
  std::atomic<int> released{0};
};

void OnCExpiration(void*) {}

void OnCUserDataRelease(void* user_data) {
  auto* tracker = static_cast<CUserDataTracker*>(user_data);
  if (tracker) {
    tracker->released.fetch_add(1);
  }
}

void TestCAbi() {
  Check(native_background_task_manager_is_supported(),
        "C ABI is_supported must return true on desktop");

  CUserDataTracker tracker;
  const native_background_task_id_t id = native_background_task_manager_begin_task(
      "C ABI lease", OnCExpiration, &tracker, OnCUserDataRelease);
  Check(id != 0, "C ABI begin_task must return non-zero id");
  Check(native_background_task_manager_get_remaining_time_ms(id) == -1,
        "C ABI get_remaining_time_ms must return -1 for active desktop task");
  Check(native_background_task_manager_end_task(id), "C ABI first end_task must return true");
  Check(!native_background_task_manager_end_task(id), "C ABI second end_task must return false");
  Check(native_background_task_manager_get_remaining_time_ms(id) == 0,
        "C ABI get_remaining_time_ms must return 0 after end_task");

  // Drain any deferred main-thread user_data release callback.
  RunMainThreadLoopFor(20);
  Check(tracker.released.load() == 1,
        "C ABI release_user_data must fire exactly once after EndTask");
}

}  // namespace

int main() {
  TestRegistryWatchdogAutoEnd();
  TestRegistryReentrantEndInsideExpiration();
  TestRegistryThrowingExpirationStillReleasesLease();
  TestRegistryEndBeforeExpire();
  TestRegistryExpireBeforeCommitRace();
  TestRegistryAbortAndClearAll();
  TestRegistryConcurrentEndVsExpire();
  TestHostManagerLifecycleAndConcurrency();
  TestCAbi();

  if (g_failures != 0) {
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "All background_task_test checks passed.\n";
  return 0;
}
