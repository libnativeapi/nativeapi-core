#pragma once

// Portable C++17 state machines backing the OpenHarmony runtime seam.
// Kept free of N-API/NDK headers so host unit tests can exercise Want routing,
// configuration/memory observer dispatch, and generation-fenced Promise
// callback lifecycle directly under CTest.

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nativeapi::ohos::detail {

// Ordered chain of handlers where the first handler returning true claims the
// event and short-circuits subsequent handlers. Safe for concurrent
// registration/removal and reentrant mutation during Dispatch().
template <typename... Args>
class ResponsibilityChain {
 public:
  using Handler = std::function<bool(Args...)>;

  uint64_t Add(Handler handler) {
    if (!handler)
      return 0;
    std::lock_guard<std::mutex> lock(mutex_);
    const uint64_t token = ++next_token_;
    entries_.push_back(Entry{token, std::make_shared<Handler>(std::move(handler))});
    return token;
  }

  uint64_t Prepend(Handler handler) {
    if (!handler)
      return 0;
    std::lock_guard<std::mutex> lock(mutex_);
    const uint64_t token = ++next_token_;
    entries_.insert(entries_.begin(), Entry{token, std::make_shared<Handler>(std::move(handler))});
    return token;
  }

  bool Remove(uint64_t token) {
    if (token == 0)
      return false;
    std::shared_ptr<Handler> removed;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      for (auto it = entries_.begin(); it != entries_.end(); ++it) {
        if (it->token == token) {
          removed = std::move(it->handler);
          entries_.erase(it);
          break;
        }
      }
    }
    return static_cast<bool>(removed);
  }

  bool Dispatch(Args... args) {
    std::vector<std::shared_ptr<Handler>> snapshot;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      snapshot.reserve(entries_.size());
      for (const auto& entry : entries_)
        snapshot.push_back(entry.handler);
    }
    for (const auto& handler : snapshot) {
      if (!handler || !(*handler))
        continue;
      try {
        if ((*handler)(args...))
          return true;
      } catch (...) {
        // Isolate a throwing handler so later handlers still run and exceptions
        // never escape across N-API boundaries.
      }
    }
    return false;
  }

  void Clear() {
    std::vector<Entry> removed;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      removed.swap(entries_);
    }
  }

  size_t Size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
  }

 private:
  struct Entry {
    uint64_t token;
    std::shared_ptr<Handler> handler;
  };

  mutable std::mutex mutex_;
  uint64_t next_token_ = 0;
  std::vector<Entry> entries_;
};

// Ordered broadcast observer list where every observer receives the event.
// Safe for concurrent registration/removal and reentrant mutation during Dispatch().
template <typename... Args>
class BroadcastChain {
 public:
  using Handler = std::function<void(Args...)>;

  uint64_t Add(Handler handler) {
    if (!handler)
      return 0;
    std::lock_guard<std::mutex> lock(mutex_);
    const uint64_t token = ++next_token_;
    entries_.push_back(Entry{token, std::make_shared<Handler>(std::move(handler))});
    return token;
  }

  uint64_t Prepend(Handler handler) {
    if (!handler)
      return 0;
    std::lock_guard<std::mutex> lock(mutex_);
    const uint64_t token = ++next_token_;
    entries_.insert(entries_.begin(), Entry{token, std::make_shared<Handler>(std::move(handler))});
    return token;
  }

  bool Remove(uint64_t token) {
    if (token == 0)
      return false;
    std::shared_ptr<Handler> removed;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      for (auto it = entries_.begin(); it != entries_.end(); ++it) {
        if (it->token == token) {
          removed = std::move(it->handler);
          entries_.erase(it);
          break;
        }
      }
    }
    return static_cast<bool>(removed);
  }

  void Dispatch(Args... args) {
    std::vector<std::shared_ptr<Handler>> snapshot;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      snapshot.reserve(entries_.size());
      for (const auto& entry : entries_)
        snapshot.push_back(entry.handler);
    }
    for (const auto& handler : snapshot) {
      if (!handler || !(*handler))
        continue;
      try {
        (*handler)(args...);
      } catch (...) {
        // Isolate throwing observers.
      }
    }
  }

  void Clear() {
    std::vector<Entry> removed;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      removed.swap(entries_);
    }
  }

  size_t Size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
  }

 private:
  struct Entry {
    uint64_t token;
    std::shared_ptr<Handler> handler;
  };

  mutable std::mutex mutex_;
  uint64_t next_token_ = 0;
  std::vector<Entry> entries_;
};

// Generation- and Ability-epoch-fenced pending Promise callback registry.
//
// Guarantees:
// 1. Exactly-once settlement: once taken (resolved or rejected) or invalidated,
//    subsequent settlements are no-ops.
// 2. Prompt closure release: all std::function closures (and any C++ objects
//    they capture) are destroyed immediately on settlement, environment
//    teardown, or owning Ability context detachment -- never while holding the
//    internal mutex.
// 3. Stale-settlement immunity: a Promise that settles after Ability destroy or
//    in a different EnvironmentGeneration() never accesses freed C++ state.
template <typename Env, typename Value>
class PromiseRegistry {
 public:
  using ResolveCallback = std::function<void(Env, Value)>;
  using RejectCallback = std::function<void(Env, Value)>;
  using CancelCallback = std::function<void()>;

  struct Entry {
    uint64_t env_generation = 0;
    bool context_bound = false;
    uint64_t context_epoch = 0;
    ResolveCallback on_resolve;
    RejectCallback on_reject;
    CancelCallback on_cancel;
  };

  uint64_t Register(uint64_t env_generation,
                    bool context_bound,
                    uint64_t context_epoch,
                    ResolveCallback on_resolve,
                    RejectCallback on_reject,
                    CancelCallback on_cancel = {}) {
    if (env_generation == 0)
      return 0;
    std::lock_guard<std::mutex> lock(mutex_);
    const uint64_t id = ++next_id_;
    pending_.emplace(id, Entry{env_generation, context_bound, context_epoch, std::move(on_resolve),
                               std::move(on_reject), std::move(on_cancel)});
    return id;
  }

  // Removes a pending entry without invoking on_cancel (used when synchronous
  // promise.then() attachment fails and AttachPromiseCallbacks returns false).
  void CancelWithoutNotify(uint64_t id) {
    std::optional<Entry> removed;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto it = pending_.find(id);
      if (it == pending_.end())
        return;
      removed = std::move(it->second);
      pending_.erase(it);
    }
  }

  // Drops a stale entry if it still exists for expected_generation, without
  // invoking user callbacks.
  void DropIfMatches(uint64_t id, uint64_t expected_generation) {
    std::optional<Entry> removed;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto it = pending_.find(id);
      if (it == pending_.end() || it->second.env_generation != expected_generation)
        return;
      removed = std::move(it->second);
      pending_.erase(it);
    }
  }

  // Atomically removes and returns the entry iff it matches the active
  // environment generation and (when context-bound) the active context epoch.
  std::optional<Entry> TakeIfActive(uint64_t id,
                                    uint64_t expected_generation,
                                    uint64_t current_generation,
                                    uint64_t current_context_epoch) {
    std::optional<Entry> taken;
    std::optional<Entry> stale;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto it = pending_.find(id);
      if (it == pending_.end())
        return std::nullopt;
      const bool gen_ok = current_generation != 0 &&
                          it->second.env_generation == expected_generation &&
                          current_generation == expected_generation;
      const bool ctx_ok =
          !it->second.context_bound || it->second.context_epoch == current_context_epoch;
      if (gen_ok && ctx_ok) {
        taken = std::move(it->second);
      } else {
        stale = std::move(it->second);
      }
      pending_.erase(it);
    }
    // `stale` is destroyed here, outside the mutex.
    return taken;
  }

  // Invalidates every pending Promise belonging to `env_generation` (called on
  // N-API environment cleanup). Invokes any registered on_cancel callbacks
  // outside the mutex, then destroys all closures promptly.
  size_t InvalidateGeneration(uint64_t env_generation) {
    std::vector<Entry> cancelled;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      for (auto it = pending_.begin(); it != pending_.end();) {
        if (it->second.env_generation == env_generation) {
          cancelled.push_back(std::move(it->second));
          it = pending_.erase(it);
        } else {
          ++it;
        }
      }
    }
    NotifyCancelled(cancelled);
    return cancelled.size();
  }

  // Invalidates pending context-bound Promises belonging to the detached
  // Ability context (called on UIAbility.onDestroy / DetachContext).
  size_t InvalidateContextBound(uint64_t env_generation, uint64_t context_epoch) {
    std::vector<Entry> cancelled;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      for (auto it = pending_.begin(); it != pending_.end();) {
        if (it->second.env_generation == env_generation && it->second.context_bound &&
            it->second.context_epoch == context_epoch) {
          cancelled.push_back(std::move(it->second));
          it = pending_.erase(it);
        } else {
          ++it;
        }
      }
    }
    NotifyCancelled(cancelled);
    return cancelled.size();
  }

  size_t PendingCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return pending_.size();
  }

  void Clear() {
    std::unordered_map<uint64_t, Entry> removed;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      removed.swap(pending_);
    }
  }

 private:
  static void NotifyCancelled(std::vector<Entry>& cancelled) {
    for (auto& entry : cancelled) {
      entry.on_resolve = {};
      entry.on_reject = {};
      auto cancel = std::move(entry.on_cancel);
      if (!cancel)
        continue;
      try {
        cancel();
      } catch (...) {
        // Isolate cancellation failures during teardown.
      }
    }
  }

  mutable std::mutex mutex_;
  uint64_t next_id_ = 0;
  std::unordered_map<uint64_t, Entry> pending_;
};

}  // namespace nativeapi::ohos::detail
