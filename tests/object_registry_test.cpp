// Cross-platform unit test for ObjectRegistry::GetOrAdd deduplication.
#include <atomic>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>

#include "../src/foundation/object_registry.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* label) {
  std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
  g_failures += !ok;
}

struct DummyObject {
  int value;
};

}  // namespace

int main() {
  nativeapi::ObjectRegistry<DummyObject, unsigned int> registry;

  auto first = std::make_shared<DummyObject>(DummyObject{1});
  auto second = std::make_shared<DummyObject>(DummyObject{2});

  auto inserted = registry.GetOrAdd(42u, first);
  Check(inserted == first && inserted->value == 1, "GetOrAdd inserts first candidate");

  auto existing = registry.GetOrAdd(42u, second);
  Check(existing == first && existing->value == 1,
        "GetOrAdd preserves existing instance instead of replacing it");
  Check(registry.Get(42u) == first, "Get returns the deduplicated instance");

  // Concurrent GetOrAdd calls for a fresh key must all observe the exact same winner.
  constexpr int kThreads = 8;
  std::atomic<bool> go{false};
  std::vector<std::shared_ptr<DummyObject>> winners(kThreads);
  std::vector<std::thread> threads;
  threads.reserve(kThreads);
  for (int i = 0; i < kThreads; ++i) {
    threads.emplace_back([&, i] {
      auto candidate = std::make_shared<DummyObject>(DummyObject{100 + i});
      while (!go.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      winners[i] = registry.GetOrAdd(99u, std::move(candidate));
    });
  }
  go.store(true, std::memory_order_release);
  for (auto& t : threads) {
    t.join();
  }

  auto stored = registry.Get(99u);
  bool all_match = stored != nullptr;
  for (const auto& w : winners) {
    if (w != stored) {
      all_match = false;
    }
  }
  Check(all_match, "concurrent GetOrAdd calls deduplicate to a single shared_ptr");

  registry.Remove(99u);
  auto replacement = std::make_shared<DummyObject>(DummyObject{200});
  Check(registry.GetOrAdd(99u, replacement) == replacement,
        "GetOrAdd inserts new candidate after Remove");

  std::cout << (g_failures ? "FAILED " : "OK ") << g_failures << " failure(s)" << std::endl;
  return g_failures ? 1 : 0;
}
