#pragma once

// Internal thread-safe state machine for tracking in-flight BiometricAuth
// requests, guaranteeing exactly-once main-thread callback delivery and
// immediate closure release on completion or cancellation.
//
// Not part of API_HEADERS or the public C ABI.

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "biometric_auth.h"
#include "foundation/dispatcher.h"
#include "foundation/log.h"

namespace nativeapi::detail {

inline void DeliverBiometricAuthResult(
    std::function<void(const BiometricAuthResult&)> callback,
    BiometricAuthResult result) {
  if (!callback) {
    return;
  }

  // Wrap callback and result in a shared holder so std::function<void()>
  // remains copyable (required by std::function), and explicitly reset the
  // callback right after invocation to release any captured state immediately.
  struct Delivery {
    std::function<void(const BiometricAuthResult&)> callback;
    BiometricAuthResult result;
  };

  auto delivery = std::make_shared<Delivery>(Delivery{std::move(callback), std::move(result)});
  auto run = [delivery = std::move(delivery)]() mutable {
    auto cb = std::move(delivery->callback);
    auto res = std::move(delivery->result);
    delivery.reset();
    if (!cb) {
      return;
    }
    try {
      cb(res);
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_ERROR("BiometricAuth", "Authentication callback threw: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_ERROR("BiometricAuth", "Authentication callback threw an unknown exception");
    }
  };

  if (!IsMainThreadDispatchSupported() || !RunOnMainThread(run)) {
    run();
  }
}

class BiometricAuthRequestTable {
 public:
  using Callback = std::function<void(const BiometricAuthResult&)>;
  using CancelAction = std::function<void()>;

  BiometricAuthRequestTable() = default;
  ~BiometricAuthRequestTable() = default;

  BiometricAuthRequestTable(const BiometricAuthRequestTable&) = delete;
  BiometricAuthRequestTable& operator=(const BiometricAuthRequestTable&) = delete;

  BiometricAuthRequestId Register(Callback callback, CancelAction cancel_action = {}) {
    BiometricAuthRequestId id = next_id_.fetch_add(1, std::memory_order_relaxed);
    if (id == 0) {
      id = next_id_.fetch_add(1, std::memory_order_relaxed);
    }
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.emplace(id, Entry{std::move(callback), std::move(cancel_action)});
    return id;
  }

  // Attaches or replaces the native cancel action for an in-flight request.
  // If the request was already canceled or completed before this call ran,
  // returns false and invokes `cancel_action` outside the lock so the newly
  // created native prompt is dismissed immediately.
  bool SetCancelAction(BiometricAuthRequestId id, CancelAction cancel_action) {
    if (id == 0) {
      InvokeCancelSafely(std::move(cancel_action));
      return false;
    }
    bool attached = false;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto it = entries_.find(id);
      if (it != entries_.end()) {
        it->second.cancel_action = std::move(cancel_action);
        attached = true;
      }
    }
    if (!attached) {
      InvokeCancelSafely(std::move(cancel_action));
    }
    return attached;
  }

  bool IsPending(BiometricAuthRequestId id) const {
    if (id == 0) {
      return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.find(id) != entries_.end();
  }

  // Atomically completes `id` if it is still pending, destroys any cancel
  // action, and delivers `result` exactly once on the main thread.
  // Returns true iff `id` was still pending.
  bool Complete(BiometricAuthRequestId id, BiometricAuthResult result) {
    if (id == 0) {
      return false;
    }
    Callback callback;
    CancelAction dropped_cancel;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto it = entries_.find(id);
      if (it == entries_.end()) {
        return false;
      }
      callback = std::move(it->second.callback);
      dropped_cancel = std::move(it->second.cancel_action);
      entries_.erase(it);
    }
    // Destroy cancel_action outside lock without invoking it.
    dropped_cancel = {};
    DeliverBiometricAuthResult(std::move(callback), std::move(result));
    return true;
  }

  // Atomically cancels `id` if it is still pending, invokes the native cancel
  // action outside the lock, and delivers UserCanceled on the main thread.
  // Returns true iff `id` was pending.
  bool Cancel(BiometricAuthRequestId id,
              std::string message = "Authentication canceled.") {
    if (id == 0) {
      return false;
    }
    Callback callback;
    CancelAction cancel_action;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto it = entries_.find(id);
      if (it == entries_.end()) {
        return false;
      }
      callback = std::move(it->second.callback);
      cancel_action = std::move(it->second.cancel_action);
      entries_.erase(it);
    }

    InvokeCancelSafely(std::move(cancel_action));

    BiometricAuthResult result;
    result.status = BiometricAuthStatus::UserCanceled;
    result.is_authenticated = false;
    result.error_message = std::move(message);
    DeliverBiometricAuthResult(std::move(callback), std::move(result));
    return true;
  }

  void CancelAll(BiometricAuthStatus status = BiometricAuthStatus::SystemCanceled,
                 const std::string& message = "Authentication interrupted.") {
    std::vector<Entry> drained;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      drained.reserve(entries_.size());
      for (auto& kv : entries_) {
        drained.push_back(std::move(kv.second));
      }
      entries_.clear();
    }
    for (auto& entry : drained) {
      InvokeCancelSafely(std::move(entry.cancel_action));
      BiometricAuthResult result;
      result.status = status;
      result.is_authenticated = false;
      result.error_message = message;
      DeliverBiometricAuthResult(std::move(entry.callback), std::move(result));
    }
  }

 private:
  struct Entry {
    Callback callback;
    CancelAction cancel_action;
  };

  static void InvokeCancelSafely(CancelAction cancel_action) {
    if (!cancel_action) {
      return;
    }
    try {
      cancel_action();
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_WARN("BiometricAuth", "Cancel action threw: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_WARN("BiometricAuth", "Cancel action threw an unknown exception");
    }
  }

  std::atomic<uint64_t> next_id_{1};
  mutable std::mutex mutex_;
  std::unordered_map<BiometricAuthRequestId, Entry> entries_;
};

}  // namespace nativeapi::detail
