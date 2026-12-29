#include "../src/platform/ohos/ohos_runtime_detail.h"

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

int g_checks = 0;

void Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << std::endl;
    std::exit(1);
  }
  ++g_checks;
}

using FakeEnv = void*;
using FakeValue = int;

void TestResponsibilityChain() {
  using nativeapi::ohos::detail::ResponsibilityChain;
  ResponsibilityChain<FakeEnv, FakeValue, bool> chain;

  Check(chain.Add(nullptr) == 0, "null want handler is rejected");
  Check(!chain.Remove(0), "removing token 0 returns false");
  Check(!chain.Remove(999), "removing unknown token returns false");

  std::vector<int> order;
  const auto t1 = chain.Add([&](FakeEnv, FakeValue v, bool is_launch) {
    order.push_back(1);
    return v == 1 && is_launch;
  });
  const auto t2 = chain.Add([&](FakeEnv, FakeValue, bool) -> bool {
    order.push_back(2);
    throw std::runtime_error("isolated handler failure");
  });
  const auto t3 = chain.Add([&](FakeEnv, FakeValue v, bool) {
    order.push_back(3);
    return v == 3;
  });

  Check(t1 != 0 && t2 != 0 && t3 != 0 && t1 < t2 && t2 < t3, "monotonic want handler tokens");
  Check(chain.Size() == 3, "three want handlers registered");

  // Short-circuit on first matching handler.
  Check(chain.Dispatch(nullptr, 1, true), "first handler claims launch want");
  Check(order == std::vector<int>({1}), "short-circuit stops later handlers");

  // Exception in handler 2 is isolated and handler 3 still claims the want.
  order.clear();
  Check(chain.Dispatch(nullptr, 3, false), "third handler claims want after throwing handler 2");
  Check(order == std::vector<int>({1, 2, 3}), "handlers run in registration order");

  // Unclaimed want returns false.
  order.clear();
  Check(!chain.Dispatch(nullptr, 99, false), "unclaimed want returns false");
  Check(order == std::vector<int>({1, 2, 3}), "all handlers consulted for unclaimed want");

  // Reentrant add/remove during dispatch must not deadlock or corrupt iteration.
  uint64_t dynamic_token = 0;
  uint64_t self_token = 0;
  self_token = chain.Add([&](FakeEnv, FakeValue v, bool) {
    if (v == 42) {
      chain.Remove(self_token);
      dynamic_token = chain.Add([&](FakeEnv, FakeValue dv, bool) { return dv == 43; });
      return true;
    }
    return false;
  });
  Check(chain.Dispatch(nullptr, 42, false), "reentrant handler claims want");
  Check(dynamic_token != 0, "reentrant add succeeded");
  Check(chain.Dispatch(nullptr, 43, false), "handler added reentrantly runs on next dispatch");
  Check(!chain.Dispatch(nullptr, 42, false), "self-removed handler does not run again");

  // Destructor of a removed handler runs outside mutex (can re-enter Remove).
  struct ReentrantDtor {
    ResponsibilityChain<FakeEnv, FakeValue, bool>* target;
    bool* destroyed;
    ReentrantDtor(ResponsibilityChain<FakeEnv, FakeValue, bool>* t, bool* d)
        : target(t), destroyed(d) {}
    ~ReentrantDtor() {
      if (destroyed)
        *destroyed = true;
      if (target)
        (void)target->Size();
    }
  };
  bool dtor_ran = false;
  auto guard = std::make_shared<ReentrantDtor>(&chain, &dtor_ran);
  const auto t_dtor = chain.Add([guard](FakeEnv, FakeValue, bool) { return false; });
  guard.reset();
  Check(!dtor_ran, "handler closure stays alive while registered");
  Check(chain.Remove(t_dtor), "handler removed");
  Check(dtor_ran, "removed handler closure destroyed outside lock without deadlock");

  chain.Clear();
  Check(chain.Size() == 0, "clear empties responsibility chain");
}

void TestBroadcastChain() {
  using nativeapi::ohos::detail::BroadcastChain;
  BroadcastChain<FakeEnv, int32_t> chain;

  Check(chain.Add(nullptr) == 0, "null observer is rejected");

  std::vector<int32_t> seen_a;
  std::vector<int32_t> seen_b;
  const auto a = chain.Add([&](FakeEnv, int32_t level) { seen_a.push_back(level); });
  const auto bad = chain.Add([&](FakeEnv, int32_t) { throw std::runtime_error("boom"); });
  const auto b = chain.Add([&](FakeEnv, int32_t level) { seen_b.push_back(level); });

  chain.Dispatch(nullptr, 2);
  Check(seen_a == std::vector<int32_t>({2}), "observer A received memory level");
  Check(seen_b == std::vector<int32_t>({2}), "observer B received memory level after throwing observer");

  Check(chain.Remove(a) && chain.Remove(bad), "observers removed");
  chain.Dispatch(nullptr, 1);
  Check(seen_a.size() == 1, "removed observer A no longer called");
  Check(seen_b == std::vector<int32_t>({2, 1}), "remaining observer B still called");

  Check(chain.Remove(b), "final observer removed");
  Check(chain.Size() == 0, "broadcast chain empty");
}

void TestPromiseRegistryLifecycleAndSafety() {
  using nativeapi::ohos::detail::PromiseRegistry;
  PromiseRegistry<FakeEnv, FakeValue> registry;

  // Reject registration when environment generation is 0 (uninitialized / torn down).
  Check(registry.Register(0, false, 0, nullptr, nullptr) == 0,
        "generation 0 rejects promise registration");

  // 1. Normal resolution & exactly-once settlement.
  int resolved_val = 0;
  int rejected_val = 0;
  int cancelled_count = 0;
  auto payload = std::make_shared<int>(77);
  std::weak_ptr<int> weak_payload = payload;

  const uint64_t id1 = registry.Register(
      /*env_generation=*/1, /*context_bound=*/true, /*context_epoch=*/10,
      [&, payload](FakeEnv, FakeValue v) { resolved_val = v + *payload; },
      [&, payload](FakeEnv, FakeValue v) { rejected_val = v; },
      [&, payload]() { ++cancelled_count; });
  payload.reset();
  Check(id1 != 0 && registry.PendingCount() == 1, "promise registered");
  Check(!weak_payload.expired(), "registry retains captured payload while pending");

  auto taken = registry.TakeIfActive(id1, /*expected_gen=*/1, /*current_gen=*/1, /*ctx_epoch=*/10);
  Check(taken.has_value(), "active promise taken on settlement");
  Check(registry.PendingCount() == 0, "taken promise removed from registry");
  taken->on_reject = {};
  taken->on_cancel = {};
  taken->on_resolve(nullptr, 23);
  taken.reset();
  Check(resolved_val == 100 && rejected_val == 0 && cancelled_count == 0,
        "resolve callback ran once with expected payload");
  Check(weak_payload.expired(), "all closures released immediately after settlement");

  // Second settlement for the same id is a no-op (exactly-once guarantee).
  auto duplicate = registry.TakeIfActive(id1, 1, 1, 10);
  Check(!duplicate.has_value(), "duplicate settlement is ignored");

  // 2. Ability context detachment invalidates context-bound promises immediately
  //    while leaving non-context-bound promises in the same environment intact.
  auto ability_obj = std::make_shared<int>(123);
  std::weak_ptr<int> weak_ability = ability_obj;
  bool ability_cancelled = false;
  bool ability_resolved = false;

  const uint64_t ctx_id = registry.Register(
      /*env_generation=*/1, /*context_bound=*/true, /*context_epoch=*/10,
      [&, ability_obj](FakeEnv, FakeValue) { ability_resolved = true; },
      [&, ability_obj](FakeEnv, FakeValue) { ability_resolved = true; },
      [&]() { ability_cancelled = true; });
  ability_obj.reset();

  bool global_resolved = false;
  const uint64_t global_id = registry.Register(
      /*env_generation=*/1, /*context_bound=*/false, /*context_epoch=*/0,
      [&](FakeEnv, FakeValue) { global_resolved = true; }, nullptr, nullptr);

  Check(registry.PendingCount() == 2, "both context-bound and global promises pending");

  // Simulate UIAbility.onDestroy -> DetachContext(epoch 10 -> 11).
  const size_t invalidated_ctx = registry.InvalidateContextBound(/*env_gen=*/1, /*ctx_epoch=*/10);
  Check(invalidated_ctx == 1, "only context-bound promise invalidated on Ability destroy");
  Check(ability_cancelled, "on_cancel invoked on Ability destroy");
  Check(weak_ability.expired(), "captured C++ object destroyed immediately on Ability destroy");
  Check(registry.PendingCount() == 1, "global promise remains pending");

  // Late settlement of the destroyed Ability's Promise must be a safe no-op.
  Check(!registry.TakeIfActive(ctx_id, 1, 1, 11).has_value(),
        "late settlement after Ability destroy does not run");
  Check(!ability_resolved, "destroyed Ability callback never touched");

  // Non-context promise still settles normally on the live environment.
  auto global_taken = registry.TakeIfActive(global_id, 1, 1, 11);
  Check(global_taken.has_value(), "global promise still active after context epoch advance");
  global_taken->on_resolve(nullptr, 1);
  Check(global_resolved, "global promise callback executed");

  // 3. Environment cleanup invalidates ALL promises for the dying generation
  //    and prevents late settlement in a replacement generation.
  auto env_obj = std::make_shared<int>(456);
  std::weak_ptr<int> weak_env = env_obj;
  int env_cancel_count = 0;

  const uint64_t gen1_id = registry.Register(
      /*env_generation=*/1, false, 0,
      [env_obj](FakeEnv, FakeValue) {},
      [env_obj](FakeEnv, FakeValue) {},
      [&]() {
        ++env_cancel_count;
        // Re-entering registry during teardown must not deadlock.
        (void)registry.PendingCount();
      });
  env_obj.reset();

  // Register a second generation's entry to prove invalidation is generation-scoped.
  const uint64_t gen2_id = registry.Register(
      /*env_generation=*/2, false, 0,
      [](FakeEnv, FakeValue) {}, nullptr, nullptr);

  const size_t invalidated_gen1 = registry.InvalidateGeneration(1);
  Check(invalidated_gen1 == 1, "generation 1 invalidated without touching generation 2");
  Check(env_cancel_count == 1, "generation 1 on_cancel executed once");
  Check(weak_env.expired(), "generation 1 captured C++ object freed on cleanup");

  // Late settlement with mismatched current generation (2) or 0 is ignored.
  Check(!registry.TakeIfActive(gen1_id, 1, 2, 0).has_value(),
        "stale gen1 promise rejected when current generation is 2");
  Check(!registry.TakeIfActive(gen2_id, 2, 0, 0).has_value(),
        "gen2 promise rejected when current generation is 0");
  Check(registry.PendingCount() == 0, "stale take cleans up registry entry");

  // 4. Synchronous .then() attachment failure cancels without notifying on_cancel.
  bool cancel_called_on_sync_fail = false;
  const uint64_t failed_attach_id = registry.Register(
      2, false, 0, nullptr, nullptr, [&]() { cancel_called_on_sync_fail = true; });
  registry.CancelWithoutNotify(failed_attach_id);
  Check(!cancel_called_on_sync_fail, "CancelWithoutNotify does not invoke on_cancel");
  Check(registry.PendingCount() == 0, "CancelWithoutNotify removes entry");

  // 5. Concurrent registration & teardown safety.
  std::atomic<int> concurrent_cancels{0};
  std::thread producer([&] {
    for (int i = 0; i < 200; ++i) {
      registry.Register(3, true, 1, nullptr, nullptr, [&]() { ++concurrent_cancels; });
    }
  });
  std::thread consumer([&] {
    for (int i = 0; i < 50; ++i) {
      registry.InvalidateGeneration(3);
    }
  });
  producer.join();
  consumer.join();
  registry.InvalidateGeneration(3);
  Check(registry.PendingCount() == 0 && concurrent_cancels.load() == 200,
        "all 200 concurrently registered promises cancelled exactly once");
}

}  // namespace

int main() {
  TestResponsibilityChain();
  TestBroadcastChain();
  TestPromiseRegistryLifecycleAndSafety();
  std::cout << "ohos_runtime_test: PASS (" << g_checks << " checks)" << std::endl;
  return 0;
}
