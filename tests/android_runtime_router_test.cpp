// Portable host-runnable unit tests for Android Runtime V2's requestCode
// routers, handler chains, and jweak-modeled Activity stack/lifecycle logic.

#include "../src/platform/android/android_runtime_router.h"

#include <atomic>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace {

int g_checks = 0;

void Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    std::abort();
  }
  ++g_checks;
}

struct FakeActivity {
  int id = 0;
  explicit FakeActivity(int value) : id(value) {}
};

struct FakeEnv {
  std::atomic<int> weak_created{0};
  std::atomic<int> weak_deleted{0};
};

struct FakeActivityOps {
  static std::shared_ptr<FakeActivity> NullStrong() { return nullptr; }
  static bool IsNull(const std::shared_ptr<FakeActivity>& ref) { return ref == nullptr; }
  static std::weak_ptr<FakeActivity> NewWeak(FakeEnv* env,
                                             const std::shared_ptr<FakeActivity>& ref) {
    if (!ref)
      return {};
    env->weak_created.fetch_add(1, std::memory_order_relaxed);
    return std::weak_ptr<FakeActivity>(ref);
  }
  static bool IsWeakNull(const std::weak_ptr<FakeActivity>& ref) { return ref.expired(); }
  static void DeleteWeak(FakeEnv* env, std::weak_ptr<FakeActivity> ref) {
    env->weak_deleted.fetch_add(1, std::memory_order_relaxed);
    ref.reset();
  }
  static std::shared_ptr<FakeActivity> LockWeak(FakeEnv*,
                                                const std::weak_ptr<FakeActivity>& ref) {
    return ref.lock();
  }
  static bool IsWeakCleared(FakeEnv*, const std::weak_ptr<FakeActivity>& ref) {
    return ref.expired();
  }
  static bool IsSameObject(FakeEnv*,
                           const std::weak_ptr<FakeActivity>& weak,
                           const std::shared_ptr<FakeActivity>& strong) {
    auto locked = weak.lock();
    return locked && strong && locked.get() == strong.get();
  }
};

void TestRequestRouterBasicsAndImmediateRelease() {
  using nativeapi::android::detail::kActivityResultRequestCodeMax;
  using nativeapi::android::detail::kActivityResultRequestCodeMin;
  using nativeapi::android::detail::kPermissionsRequestCodeMax;
  using nativeapi::android::detail::kPermissionsRequestCodeMin;
  using nativeapi::android::detail::RequestRouter;

  // Verify ranges are strictly positive 16-bit safe and disjoint.
  Check(kActivityResultRequestCodeMin > 0 && kActivityResultRequestCodeMax <= 0xFFFF,
        "activity result request codes fit in 16-bit positive range");
  Check(kPermissionsRequestCodeMin > 0 && kPermissionsRequestCodeMax <= 0xFFFF,
        "permissions request codes fit in 16-bit positive range");
  Check(kActivityResultRequestCodeMax < kPermissionsRequestCodeMin,
        "activity result and permissions ranges are disjoint");

  RequestRouter<std::function<void(int)>> router(kActivityResultRequestCodeMin,
                                                 kActivityResultRequestCodeMax);

  Check(router.Allocate({}) == -1, "empty callback rejected");
  Check(router.PendingCount() == 0, "empty callback leaves table empty");

  auto payload = std::make_shared<int>(42);
  std::weak_ptr<int> weak_payload = payload;
  int seen = 0;

  const int code = router.Allocate([payload = std::move(payload), &seen](int value) {
    seen = *payload + value;
  });
  Check(code == kActivityResultRequestCodeMin, "first allocated code matches min");
  Check(router.PendingCount() == 1, "one pending callback");
  Check(!weak_payload.expired(), "callback retains capture while pending");

  {
    auto cb = router.Take(code);
    Check(static_cast<bool>(cb), "Take returns stored callback");
    Check(router.PendingCount() == 0, "Take removes entry immediately");
    Check(!router.Take(code), "second Take for same code returns empty");
    cb(8);
    Check(seen == 50, "callback executed with expected payload");
  }
  Check(weak_payload.expired(), "std::function capture released immediately after dispatch");

  // Cancellation releases captures immediately.
  auto cancel_payload = std::make_shared<int>(99);
  std::weak_ptr<int> weak_cancel = cancel_payload;
  const int cancel_code = router.Allocate([cancel_payload = std::move(cancel_payload)](int) {});
  Check(cancel_code == kActivityResultRequestCodeMin + 1, "monotonic next code");
  Check(router.Cancel(cancel_code), "Cancel returns true for pending code");
  Check(weak_cancel.expired(), "Cancel immediately destroys std::function capture");
  Check(!router.Cancel(cancel_code), "duplicate Cancel returns false");
  Check(router.PendingCount() == 0, "table empty after cancel");
}

void TestRequestRouterWrapAroundAndExhaustion() {
  using nativeapi::android::detail::RequestRouter;

  RequestRouter<std::function<void()>> router(100, 102);  // 3 slots: 100, 101, 102
  const int c0 = router.Allocate([] {});
  const int c1 = router.Allocate([] {});
  const int c2 = router.Allocate([] {});
  Check(c0 == 100 && c1 == 101 && c2 == 102, "allocates full range sequentially");

  auto rejected_payload = std::make_shared<int>(7);
  std::weak_ptr<int> weak_rejected = rejected_payload;
  Check(router.Allocate([rejected_payload = std::move(rejected_payload)] {}) == -1,
        "returns -1 when all slots are occupied");
  Check(weak_rejected.expired(), "rejected callback is destroyed immediately");

  // Free middle slot; wrap-around must skip occupied 100 and 102 and reuse 101.
  Check(router.Cancel(c1), "cancel middle slot");
  const int c3 = router.Allocate([] {});
  Check(c3 == 101, "wrap-around skips occupied slots and reuses freed slot");
  Check(router.PendingCount() == 3, "all three slots occupied again");

  router.Clear();
  Check(router.PendingCount() == 0, "Clear empties router");
}

void TestRequestRouterConcurrencyAndReentrancy() {
  using nativeapi::android::detail::kPermissionsRequestCodeMax;
  using nativeapi::android::detail::kPermissionsRequestCodeMin;
  using nativeapi::android::detail::RequestRouter;

  RequestRouter<std::function<void()>> router(kPermissionsRequestCodeMin,
                                              kPermissionsRequestCodeMax);

  // Re-entrant Allocate / Cancel from inside a dispatched callback and from
  // inside a cancelled callback's destructor must not deadlock.
  int nested_code = -1;
  const int outer_code = router.Allocate([&] {
    nested_code = router.Allocate([] {});
  });
  auto outer_cb = router.Take(outer_code);
  Check(static_cast<bool>(outer_cb), "outer callback taken");
  outer_cb();
  Check(nested_code >= kPermissionsRequestCodeMin && nested_code <= kPermissionsRequestCodeMax,
        "re-entrant Allocate succeeded");

  struct ReentrantGuard {
    RequestRouter<std::function<void()>>* router;
    int code_to_cancel;
    bool* ran;
    ReentrantGuard(RequestRouter<std::function<void()>>* r, int code, bool* flag)
        : router(r), code_to_cancel(code), ran(flag) {}
    ReentrantGuard(const ReentrantGuard&) = delete;
    ReentrantGuard& operator=(const ReentrantGuard&) = delete;
    ~ReentrantGuard() {
      *ran = router->Cancel(code_to_cancel);
    }
  };
  bool dtor_cancelled = false;
  auto guard = std::make_shared<ReentrantGuard>(&router, nested_code, &dtor_cancelled);
  const int guard_code = router.Allocate([guard = std::move(guard)] {});
  Check(!dtor_cancelled, "guard destructor has not run before Cancel");
  Check(router.Cancel(guard_code), "cancelling outer guard callback succeeds");
  Check(dtor_cancelled, "destructor safely re-entered Cancel without deadlocking");
  Check(router.PendingCount() == 0, "router clean after re-entrancy test");

  // Multi-threaded concurrent allocation + racing dispatchers:
  // Every callback must fire exactly once and release its capture.
  constexpr int kThreads = 8;
  constexpr int kPerThread = 128;
  std::atomic<int> total_invocations{0};
  std::atomic<int> total_destroyed{0};

  struct Tracked {
    std::atomic<int>* destroyed;
    explicit Tracked(std::atomic<int>* counter) : destroyed(counter) {}
    Tracked(const Tracked&) = delete;
    Tracked& operator=(const Tracked&) = delete;
    ~Tracked() { destroyed->fetch_add(1, std::memory_order_relaxed); }
  };

  std::vector<int> allocated_codes(kThreads * kPerThread, -1);
  std::vector<std::atomic<int>> per_cb_calls(kThreads * kPerThread);
  for (auto& counter : per_cb_calls) {
    counter.store(0, std::memory_order_relaxed);
  }

  std::vector<std::thread> allocators;
  for (int t = 0; t < kThreads; ++t) {
    allocators.emplace_back([&, t] {
      for (int i = 0; i < kPerThread; ++i) {
        const int idx = t * kPerThread + i;
        auto tracked = std::make_shared<Tracked>(&total_destroyed);
        const int code = router.Allocate([&, idx, tracked = std::move(tracked)] {
          per_cb_calls[idx].fetch_add(1, std::memory_order_relaxed);
          total_invocations.fetch_add(1, std::memory_order_relaxed);
        });
        allocated_codes[idx] = code;
      }
    });
  }
  for (auto& th : allocators) {
    th.join();
  }

  std::unordered_set<int> unique_codes;
  for (int code : allocated_codes) {
    Check(code >= kPermissionsRequestCodeMin && code <= kPermissionsRequestCodeMax,
          "concurrently allocated code is in valid range");
    Check(unique_codes.insert(code).second, "all concurrent pending codes are unique");
  }
  Check(router.PendingCount() == static_cast<size_t>(kThreads * kPerThread),
        "all concurrent callbacks registered");

  // Launch 4 competing dispatcher threads trying to dispatch EVERY code simultaneously.
  std::vector<std::thread> dispatchers;
  std::atomic<int> successful_dispatches{0};
  for (int d = 0; d < 4; ++d) {
    dispatchers.emplace_back([&] {
      for (int code : allocated_codes) {
        if (auto cb = router.Take(code)) {
          cb();
          successful_dispatches.fetch_add(1, std::memory_order_relaxed);
        }
      }
    });
  }
  for (auto& th : dispatchers) {
    th.join();
  }

  Check(successful_dispatches.load() == kThreads * kPerThread,
        "each code dispatched by exactly one competing thread");
  Check(total_invocations.load() == kThreads * kPerThread,
        "total callback invocations matches allocated count");
  Check(total_destroyed.load() == kThreads * kPerThread,
        "all callback captures immediately destroyed");
  Check(router.PendingCount() == 0, "router completely empty after concurrent dispatch");
  for (int idx = 0; idx < kThreads * kPerThread; ++idx) {
    Check(per_cb_calls[idx].load() == 1, "each callback executed exactly once");
  }
}

void TestActivityStackRotationAndZeroLeak() {
  using nativeapi::android::ActivityLifecycle;
  using nativeapi::android::detail::ActivityStack;

  FakeEnv env;
  ActivityStack<FakeEnv*, std::shared_ptr<FakeActivity>, std::weak_ptr<FakeActivity>,
                FakeActivityOps>
      stack;

  bool active = false;
  auto act_old = std::make_shared<FakeActivity>(1);
  std::weak_ptr<FakeActivity> weak_old = act_old;

  // Normal startup for act_old.
  active = stack.ApplyLifecycle(&env, act_old, ActivityLifecycle::Created, active);
  Check(!active, "Created alone does not mark active");
  Check(stack.AcquireTop(&env) == act_old, "AcquireTop returns created Activity");

  active = stack.ApplyLifecycle(&env, act_old, ActivityLifecycle::Started, active);
  active = stack.ApplyLifecycle(&env, act_old, ActivityLifecycle::Resumed, active);
  Check(active, "Resumed marks runtime active");
  Check(stack.AcquireTop(&env) == act_old, "AcquireTop returns resumed Activity");

  // Screen rotation sequence:
  //   act_old.onPause -> act_new.onCreate/onStart/onResume -> act_old.onStop/onDestroy
  auto act_new = std::make_shared<FakeActivity>(2);
  std::weak_ptr<FakeActivity> weak_new = act_new;

  active = stack.ApplyLifecycle(&env, act_old, ActivityLifecycle::Paused, active);
  Check(!active, "old Activity pause clears active");

  active = stack.ApplyLifecycle(&env, act_new, ActivityLifecycle::Created, active);
  active = stack.ApplyLifecycle(&env, act_new, ActivityLifecycle::Started, active);
  active = stack.ApplyLifecycle(&env, act_new, ActivityLifecycle::Resumed, active);
  Check(active, "new Activity resume restores active");
  Check(stack.AcquireTop(&env) == act_new, "AcquireTop immediately points to new Activity");

  active = stack.ApplyLifecycle(&env, act_old, ActivityLifecycle::Stopped, active);
  Check(active, "trailing old Activity onStop does not clobber new Activity active state");

  active = stack.ApplyLifecycle(&env, act_old, ActivityLifecycle::Destroyed, active);
  Check(active, "trailing old Activity onDestroy does not clobber new Activity active state");
  Check(stack.AcquireTop(&env) == act_new, "AcquireTop still points to new Activity after old destroy");

  // Drop our strong reference to act_old: stack must NOT leak it.
  act_old.reset();
  Check(weak_old.expired(), "old Activity has zero strong refs after rotation (no GlobalRef leak)");

  // Multi-Activity stack: act_new launches act_modal; act_modal closes -> falls back to act_new.
  auto act_modal = std::make_shared<FakeActivity>(3);
  active = stack.ApplyLifecycle(&env, act_new, ActivityLifecycle::Paused, active);
  active = stack.ApplyLifecycle(&env, act_modal, ActivityLifecycle::Created, active);
  active = stack.ApplyLifecycle(&env, act_modal, ActivityLifecycle::Resumed, active);
  Check(active && stack.AcquireTop(&env) == act_modal, "modal Activity on top");

  // Simulate modal Activity being GC'd without DetachActivity.
  act_modal.reset();
  auto recovered = stack.AcquireTop(&env);
  Check(recovered == act_new, "GC'd top Activity is pruned and falls back to live Activity below");

  // Clean shutdown of remaining Activity.
  active = stack.ApplyLifecycle(&env, act_new, ActivityLifecycle::Paused, active);
  Check(!active, "remaining Activity pause sets active=false");
  active = stack.ApplyLifecycle(&env, act_new, ActivityLifecycle::Destroyed, active);
  Check(!active, "remaining Activity destroy keeps active=false");
  Check(stack.AcquireTop(&env) == nullptr, "no current Activity after last destroy");

  recovered.reset();
  act_new.reset();
  Check(weak_new.expired(), "new Activity has zero strong refs after destroy");
  Check(env.weak_created.load() == env.weak_deleted.load(),
        "every created weak ref was cleanly deleted");
}

void TestHandlerChainsAndReentrancy() {
  using nativeapi::android::detail::HandlerChain;

  // Chain of responsibility for NewIntent: first handler returning true wins.
  HandlerChain<std::function<bool(const std::string&, bool)>> intent_chain;
  std::vector<std::string> log;

  Check(intent_chain.Add({}) == 0, "empty handler returns token 0");

  const uint64_t t1 = intent_chain.Add([&](const std::string& action, bool is_launch) {
    log.push_back("h1:" + action + (is_launch ? ":launch" : ":new"));
    return action == "VIEW";
  });
  const uint64_t t2 = intent_chain.Add([&](const std::string& action, bool) {
    log.push_back("h2:" + action);
    return action == "SEND";
  });

  auto dispatch_intent = [&](const std::string& action, bool is_launch) {
    for (auto& handler : intent_chain.Snapshot()) {
      if (handler(action, is_launch))
        return true;
    }
    return false;
  };

  Check(dispatch_intent("VIEW", true), "first handler consumes VIEW launch intent");
  Check(log.size() == 1 && log[0] == "h1:VIEW:launch", "chain short-circuited after h1");

  log.clear();
  Check(dispatch_intent("SEND", false), "second handler consumes SEND intent");
  Check(log.size() == 2 && log[0] == "h1:SEND:new" && log[1] == "h2:SEND",
        "chain fell through h1 to h2");

  log.clear();
  Check(!dispatch_intent("UNKNOWN", false), "unhandled intent returns false");
  Check(log.size() == 2, "all handlers consulted for unhandled intent");

  // Re-entrant removal & addition during dispatch must not deadlock or corrupt iteration.
  uint64_t dynamic_token = 0;
  auto payload = std::make_shared<int>(123);
  std::weak_ptr<int> weak_payload = payload;
  dynamic_token = intent_chain.Add([&, payload = std::move(payload)](const std::string&, bool) {
    Check(intent_chain.Remove(dynamic_token), "re-entrant Remove inside handler succeeds");
    intent_chain.Add([&](const std::string&, bool) {
      log.push_back("added-during-dispatch");
      return true;
    });
    return false;
  });

  log.clear();
  Check(!dispatch_intent("TRIGGER", false), "snapshot dispatch completes without deadlock");
  Check(weak_payload.expired(), "removed handler capture destroyed after snapshot completes");
  Check(dispatch_intent("NEXT", false), "newly added handler receives subsequent dispatch");
  Check(!log.empty() && log.back() == "added-during-dispatch", "re-entrantly added handler ran");

  Check(intent_chain.Remove(t1) && intent_chain.Remove(t2), "remove original handlers");
  Check(!intent_chain.Remove(t1), "duplicate Remove returns false");
  intent_chain.Clear();
  Check(intent_chain.Size() == 0, "Clear empties handler chain");
}

}  // namespace

int main() {
  TestRequestRouterBasicsAndImmediateRelease();
  TestRequestRouterWrapAroundAndExhaustion();
  TestRequestRouterConcurrencyAndReentrancy();
  TestActivityStackRotationAndZeroLeak();
  TestHandlerChainsAndReentrancy();
  std::cout << "PASS " << g_checks << " Android runtime V2 router/lifecycle checks\n";
  return 0;
}
