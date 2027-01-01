#pragma once

// Portable internal routing, handler-chain, and weak Activity stack primitives
// backing android_runtime.cpp. Kept free of JNI / Android NDK headers so the
// concurrency and lifetime logic can be exercised directly by host CTest suites.

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nativeapi::android {

// Activity lifecycle events forwarded from Android Application/Activity callbacks.
// Numeric values are part of the JNI contract with dev.nativeapi.NativeApiHost
// and nativeapi_android_dispatch_activity_lifecycle().
enum class ActivityLifecycle : int {
  Created = 0,
  Started = 1,
  Resumed = 2,
  Paused = 3,
  Stopped = 4,
  Destroyed = 5,
};

namespace detail {

// Disjoint 16-bit-safe request code ranges compatible with Activity and
// FragmentActivity (lower 16 bits, avoiding typical host app codes 1..9999).
inline constexpr int kActivityResultRequestCodeMin = 0x7000;  // 28672
inline constexpr int kActivityResultRequestCodeMax = 0x77FF;  // 30719
inline constexpr int kPermissionsRequestCodeMin = 0x7800;     // 30720
inline constexpr int kPermissionsRequestCodeMax = 0x7FFF;     // 32767

// Thread-safe dynamic requestCode allocator with single-shot callback consumption.
//
// Guarantees:
// - Allocated codes stay within [min_code, max_code] and wrap around while
//   skipping any still-pending codes. Returns -1 if callback is empty or every
//   slot in the range is currently occupied.
// - Take() atomically extracts and removes the callback so concurrent dispatches
//   with the same requestCode execute the callback at most once.
// - Cancel() and Clear() destroy stored callbacks outside the internal mutex so
//   captured destructors cannot deadlock if they re-enter the router.
template <typename Callback>
class RequestRouter {
 public:
  RequestRouter(int min_code, int max_code)
      : min_code_(min_code), max_code_(max_code), next_code_(min_code) {}

  int Allocate(Callback callback) {
    if (!callback || min_code_ > max_code_) {
      return -1;
    }
    const int span = max_code_ - min_code_ + 1;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      for (int attempt = 0; attempt < span; ++attempt) {
        const int candidate = next_code_;
        next_code_ = (next_code_ >= max_code_) ? min_code_ : (next_code_ + 1);
        if (pending_.find(candidate) == pending_.end()) {
          pending_.emplace(candidate, std::move(callback));
          return candidate;
        }
      }
    }
    // Exhausted: destroy caller's callback outside the mutex.
    return -1;
  }

  Callback Take(int request_code) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = pending_.find(request_code);
    if (it == pending_.end()) {
      return {};
    }
    Callback callback = std::move(it->second);
    pending_.erase(it);
    return callback;
  }

  bool Cancel(int request_code) {
    Callback removed;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto it = pending_.find(request_code);
      if (it == pending_.end()) {
        return false;
      }
      removed = std::move(it->second);
      pending_.erase(it);
    }
    // Destroy removed outside mutex_.
    return true;
  }

  size_t PendingCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return pending_.size();
  }

  void Clear() {
    std::unordered_map<int, Callback> dropped;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      dropped.swap(pending_);
      next_code_ = min_code_;
    }
    // Destroy dropped callbacks outside mutex_.
  }

 private:
  int min_code_;
  int max_code_;
  int next_code_;
  mutable std::mutex mutex_;
  std::unordered_map<int, Callback> pending_;
};

// Thread-safe ordered subscriber chain supporting snapshot-based lock-free
// dispatch and safe re-entrant add/remove during invocation.
template <typename Handler>
class HandlerChain {
 public:
  uint64_t Add(Handler handler) {
    if (!handler) {
      return 0;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const uint64_t token = next_token_++;
    entries_.push_back(Entry{token, std::move(handler)});
    return token;
  }

  uint64_t Prepend(Handler handler) {
    if (!handler) {
      return 0;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const uint64_t token = next_token_++;
    entries_.insert(entries_.begin(), Entry{token, std::move(handler)});
    return token;
  }

  bool Remove(uint64_t token) {
    if (token == 0) {
      return false;
    }
    Handler removed;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      for (auto it = entries_.begin(); it != entries_.end(); ++it) {
        if (it->token == token) {
          removed = std::move(it->handler);
          entries_.erase(it);
          return true;
        }
      }
    }
    return false;
  }

  std::vector<Handler> Snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Handler> copy;
    copy.reserve(entries_.size());
    for (const auto& entry : entries_) {
      copy.push_back(entry.handler);
    }
    return copy;
  }

  size_t Size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
  }

  void Clear() {
    std::vector<Entry> dropped;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      dropped.swap(entries_);
    }
  }

 private:
  struct Entry {
    uint64_t token;
    Handler handler;
  };

  mutable std::mutex mutex_;
  uint64_t next_token_ = 1;
  std::vector<Entry> entries_;
};

// Weak-reference Activity stack that tracks the top-most live Activity without
// retaining any strong GlobalRef across configuration changes / rotations.
//
// Ops must provide:
//   static StrongRef NullStrong();
//   static bool IsNull(const StrongRef& ref);
//   static WeakRef NewWeak(Env env, const StrongRef& ref);
//   static bool IsWeakNull(const WeakRef& ref);
//   static void DeleteWeak(Env env, WeakRef ref);
//   static StrongRef LockWeak(Env env, const WeakRef& ref);
//   static bool IsWeakCleared(Env env, const WeakRef& ref);
//   static bool IsSameObject(Env env, const WeakRef& weak, const StrongRef& strong);
template <typename Env, typename StrongRef, typename WeakRef, typename Ops>
class ActivityStack {
 public:
  void Attach(Env env, const StrongRef& activity) {
    if (Ops::IsNull(activity)) {
      return;
    }
    WeakRef new_weak = Ops::NewWeak(env, activity);
    if (Ops::IsWeakNull(new_weak)) {
      return;
    }
    std::vector<WeakRef> stale;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      std::vector<WeakRef> kept;
      kept.reserve(stack_.size() + 1);
      for (auto& existing : stack_) {
        if (Ops::IsWeakCleared(env, existing) || Ops::IsSameObject(env, existing, activity)) {
          stale.push_back(std::move(existing));
        } else {
          kept.push_back(std::move(existing));
        }
      }
      kept.push_back(std::move(new_weak));
      stack_.swap(kept);
    }
    for (auto& ref : stale) {
      Ops::DeleteWeak(env, std::move(ref));
    }
  }

  void Detach(Env env, const StrongRef& activity) {
    if (Ops::IsNull(activity)) {
      return;
    }
    std::vector<WeakRef> stale;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      std::vector<WeakRef> kept;
      kept.reserve(stack_.size());
      for (auto& existing : stack_) {
        if (Ops::IsWeakCleared(env, existing) || Ops::IsSameObject(env, existing, activity)) {
          stale.push_back(std::move(existing));
        } else {
          kept.push_back(std::move(existing));
        }
      }
      stack_.swap(kept);
    }
    for (auto& ref : stale) {
      Ops::DeleteWeak(env, std::move(ref));
    }
  }

  StrongRef AcquireTop(Env env) {
    std::vector<WeakRef> stale;
    StrongRef result = Ops::NullStrong();
    {
      std::lock_guard<std::mutex> lock(mutex_);
      while (!stack_.empty()) {
        StrongRef locked = Ops::LockWeak(env, stack_.back());
        if (!Ops::IsNull(locked)) {
          result = std::move(locked);
          break;
        }
        stale.push_back(std::move(stack_.back()));
        stack_.pop_back();
      }
    }
    for (auto& ref : stale) {
      Ops::DeleteWeak(env, std::move(ref));
    }
    return result;
  }

  bool IsTop(Env env, const StrongRef& activity) {
    std::vector<WeakRef> stale;
    bool result = false;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      while (!stack_.empty() && Ops::IsWeakCleared(env, stack_.back())) {
        stale.push_back(std::move(stack_.back()));
        stack_.pop_back();
      }
      if (!stack_.empty() && !Ops::IsNull(activity)) {
        result = Ops::IsSameObject(env, stack_.back(), activity);
      }
    }
    for (auto& ref : stale) {
      Ops::DeleteWeak(env, std::move(ref));
    }
    return result;
  }

  // Updates the weak stack and computes the next foreground/active flag for an
  // ActivityLifecycle event. During rotation (A_old.Paused -> A_new.Created ->
  // A_new.Resumed -> A_old.Stopped -> A_old.Destroyed), A_old's trailing
  // Stopped/Destroyed events do not clear A_new's active state because A_new is
  // already at the top of the stack.
  bool ApplyLifecycle(Env env,
                      const StrongRef& activity,
                      ActivityLifecycle event,
                      bool current_active) {
    switch (event) {
      case ActivityLifecycle::Created:
      case ActivityLifecycle::Started:
        if (!Ops::IsNull(activity)) {
          Attach(env, activity);
        }
        return current_active;
      case ActivityLifecycle::Resumed:
        if (!Ops::IsNull(activity)) {
          Attach(env, activity);
        }
        return true;
      case ActivityLifecycle::Paused:
      case ActivityLifecycle::Stopped:
        if (Ops::IsNull(activity) || IsTop(env, activity)) {
          return false;
        }
        return current_active;
      case ActivityLifecycle::Destroyed: {
        const bool was_top = Ops::IsNull(activity) || IsTop(env, activity);
        if (!Ops::IsNull(activity)) {
          Detach(env, activity);
        }
        return was_top ? false : current_active;
      }
    }
    return current_active;
  }

  size_t Size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return stack_.size();
  }

  void Clear(Env env) {
    std::vector<WeakRef> dropped;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      dropped.swap(stack_);
    }
    for (auto& ref : dropped) {
      Ops::DeleteWeak(env, std::move(ref));
    }
  }

 private:
  mutable std::mutex mutex_;
  std::vector<WeakRef> stack_;
};

}  // namespace detail
}  // namespace nativeapi::android
