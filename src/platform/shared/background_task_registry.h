#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../background_task.h"

namespace nativeapi::detail {

// Thread-safe lease table shared across platform BackgroundTaskManager
// implementations.
//
// Invariants:
// - Task IDs are non-zero, monotonically increasing uint64_t values (0 is
//   reserved as invalid/failure).
// - End(id, release_fn) is thread-safe and idempotent: the first call claims
//   the lease and destroys on_expiration outside the mutex; subsequent calls
//   return false.
// - Expire(id, release_fn) runs on_expiration outside the mutex, immediately
//   destroys the std::function upon return (preventing captured handle leaks),
//   and then unconditionally releases the native lease if on_expiration did
//   not already call End(id).
// - Two-phase Reserve/Commit supports OS APIs (iOS / OpenHarmony) where the OS
//   expiration handler must know the task_id before the OS call returns, and
//   handles an expiration firing before Commit completes.
template <typename NativeLease>
class BackgroundTaskRegistry {
 public:
  struct Entry {
    NativeLease lease{};
    std::function<void()> on_expiration;
    bool committed = false;
    bool expiring = false;
    bool expired_before_commit = false;
  };

  struct ClaimedLease {
    NativeLease lease{};
    std::function<void()> on_expiration;
  };

  BackgroundTaskId Insert(NativeLease lease, std::function<void()> on_expiration) {
    std::lock_guard<std::mutex> lock(mutex_);
    const BackgroundTaskId id = AllocateIdLocked();
    Entry entry;
    entry.lease = std::move(lease);
    entry.on_expiration = std::move(on_expiration);
    entry.committed = true;
    entries_.emplace(id, std::move(entry));
    return id;
  }

  // Phase 1 of two-phase registration: reserves a non-zero ID and stores
  // on_expiration before invoking an OS API that accepts an expiration callback.
  BackgroundTaskId Reserve(std::function<void()> on_expiration) {
    std::lock_guard<std::mutex> lock(mutex_);
    const BackgroundTaskId id = AllocateIdLocked();
    Entry entry;
    entry.on_expiration = std::move(on_expiration);
    entry.committed = false;
    entries_.emplace(id, std::move(entry));
    return id;
  }

  // Phase 2 of two-phase registration.
  // Returns true if the lease was committed and remains active.
  // Returns false if the slot was already cancelled or expired before commit;
  // in that case the caller MUST release `lease` immediately and return 0.
  bool Commit(BackgroundTaskId id, NativeLease lease) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(id);
    if (it == entries_.end()) {
      return false;
    }
    if (it->second.expired_before_commit) {
      entries_.erase(it);
      return false;
    }
    it->second.lease = std::move(lease);
    it->second.committed = true;
    return true;
  }

  // Removes a reserved (uncommitted) slot if OS acquisition failed.
  void AbortReservation(BackgroundTaskId id) {
    std::function<void()> callback;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto it = entries_.find(id);
      if (it != entries_.end()) {
        callback = std::move(it->second.on_expiration);
        entries_.erase(it);
      }
    }
    callback = nullptr;
  }

  // Atomically claims and removes an active committed lease.
  // Returns std::nullopt if id == 0, not found, or not yet committed.
  std::optional<ClaimedLease> Take(BackgroundTaskId id) {
    if (id == 0) {
      return std::nullopt;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(id);
    if (it == entries_.end() || !it->second.committed) {
      return std::nullopt;
    }
    ClaimedLease claimed;
    claimed.lease = std::move(it->second.lease);
    claimed.on_expiration = std::move(it->second.on_expiration);
    entries_.erase(it);
    return claimed;
  }

  // Atomically claims the lease, destroys on_expiration outside the lock, and
  // invokes `release_fn(lease)`. Returns true iff the lease was active.
  template <typename ReleaseFn>
  bool End(BackgroundTaskId id, ReleaseFn&& release_fn) {
    auto claimed = Take(id);
    if (!claimed.has_value()) {
      return false;
    }
    claimed->on_expiration = nullptr;
    release_fn(std::move(claimed->lease));
    return true;
  }

  // Handles OS expiration for `id`:
  // 1. Atomically claims `on_expiration` and marks the slot expiring (no-op if
  //    already ended or already expiring).
  // 2. Runs `on_expiration()` outside the mutex inside try/catch, then
  //    destroys the std::function immediately.
  // 3. Unconditionally releases the remaining native lease via `release_fn` if
  //    `on_expiration()` did not already call End(id).
  //
  // Returns true iff this call processed the expiration.
  template <typename ReleaseFn>
  bool Expire(BackgroundTaskId id, ReleaseFn&& release_fn) {
    if (id == 0) {
      return false;
    }
    std::function<void()> callback;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto it = entries_.find(id);
      if (it == entries_.end() || it->second.expiring) {
        return false;
      }
      it->second.expiring = true;
      if (!it->second.committed) {
        it->second.expired_before_commit = true;
      }
      callback = std::move(it->second.on_expiration);
      it->second.on_expiration = nullptr;
    }

    if (callback) {
      try {
        callback();
      } catch (...) {
      }
      // Immediately destroy captured handles/state before releasing OS lease.
      callback = nullptr;
    }

    // Watchdog-safe unconditional fallback: if on_expiration forgot to call
    // End(id) (or threw), claim and release the committed OS lease now.
    End(id, std::forward<ReleaseFn>(release_fn));
    return true;
  }

  // Inspects an active committed lease under the mutex if present.
  template <typename InspectFn>
  bool Inspect(BackgroundTaskId id, InspectFn&& fn) const {
    if (id == 0) {
      return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(id);
    if (it == entries_.end() || !it->second.committed) {
      return false;
    }
    fn(it->second.lease);
    return true;
  }

  // Mutates an active committed lease under the mutex if present.
  template <typename MutateFn>
  bool Update(BackgroundTaskId id, MutateFn&& fn) {
    if (id == 0) {
      return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(id);
    if (it == entries_.end() || !it->second.committed) {
      return false;
    }
    fn(it->second.lease);
    return true;
  }

  // Visits all active committed leases under the mutex.
  template <typename VisitFn>
  void ForEach(VisitFn&& fn) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& kv : entries_) {
      if (kv.second.committed) {
        fn(kv.first, kv.second.lease);
      }
    }
  }

  bool Contains(BackgroundTaskId id) const {
    if (id == 0) {
      return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(id);
    return it != entries_.end() && it->second.committed;
  }

  size_t ActiveCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    size_t count = 0;
    for (const auto& kv : entries_) {
      if (kv.second.committed) {
        ++count;
      }
    }
    return count;
  }

  // Drains all active entries (e.g., on destructor or environment teardown),
  // destroying callbacks outside the lock and invoking `release_fn` for each
  // committed lease.
  template <typename ReleaseFn>
  void ClearAll(ReleaseFn&& release_fn) {
    std::vector<ClaimedLease> committed;
    std::vector<std::function<void()>> uncommitted_callbacks;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      for (auto& kv : entries_) {
        if (kv.second.committed) {
          ClaimedLease item;
          item.lease = std::move(kv.second.lease);
          item.on_expiration = std::move(kv.second.on_expiration);
          committed.push_back(std::move(item));
        } else if (kv.second.on_expiration) {
          uncommitted_callbacks.push_back(std::move(kv.second.on_expiration));
        }
      }
      entries_.clear();
    }
    uncommitted_callbacks.clear();
    for (auto& item : committed) {
      item.on_expiration = nullptr;
      release_fn(std::move(item.lease));
    }
  }

 private:
  BackgroundTaskId AllocateIdLocked() {
    BackgroundTaskId id = ++next_id_;
    if (id == 0) {
      id = ++next_id_;
    }
    return id;
  }

  mutable std::mutex mutex_;
  BackgroundTaskId next_id_ = 0;
  std::unordered_map<BackgroundTaskId, Entry> entries_;
};

}  // namespace nativeapi::detail
