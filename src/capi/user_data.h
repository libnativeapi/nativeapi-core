#pragma once

// C++ only. Ownership of the user_data a binding passes with a callback; the
// generated glue wraps every C callback with one of these.

#include <atomic>
#include <cstddef>
#include <memory>
#include <mutex>
#include <unordered_set>

#include "../foundation/dispatcher.h"
#include "common_c.h"

namespace nativeapi::capi {

/**
 * @brief user_data values whose binding runtime is gone.
 *
 * A garbage-collected binding hands the core function pointers that die with
 * its runtime: a Dart NativeCallable with its isolate group, on a Flutter hot
 * restart for one. Its native finalizers revoke them (native_user_data_revoke),
 * and from then on the core neither calls the callback nor the release that
 * travel with that user_data. A binding must not reuse a revoked value.
 */
class RevokedUserData {
 public:
  static void Revoke(void* data) {
    if (!data) return;
    auto& self = Get();
    std::lock_guard<std::mutex> lock(self.mutex_);
    if (self.values_.insert(data).second) {
      self.count_.fetch_add(1, std::memory_order_release);
    }
  }
  static bool IsRevoked(void* data) {
    if (!data) return false;
    auto& self = Get();
    if (self.count_.load(std::memory_order_acquire) == 0) {
      return false;
    }
    std::lock_guard<std::mutex> lock(self.mutex_);
    return self.values_.count(data) != 0;
  }
  /// Whether @p data was revoked; forgets it, for the last holder letting go.
  static bool Take(void* data) {
    if (!data) return false;
    auto& self = Get();
    if (self.count_.load(std::memory_order_acquire) == 0) {
      return false;
    }
    std::lock_guard<std::mutex> lock(self.mutex_);
    if (self.values_.erase(data) != 0) {
      self.count_.fetch_sub(1, std::memory_order_release);
      return true;
    }
    return false;
  }

 private:
  // Never destroyed: holders still let go during static destruction at exit.
  static RevokedUserData& Get() {
    static auto* instance = new RevokedUserData();
    return *instance;
  }
  std::atomic<size_t> count_{0};
  std::mutex mutex_;
  std::unordered_set<void*> values_;
};


/**
 * @brief A binding's user_data, released once the core can no longer call the
 *        callback it travels with.
 *
 * The generated glue creates one at the top of every function taking a
 * callback, before anything can fail, and captures it in the std::function it
 * hands the C++ API. Whatever becomes of that std::function — kept, replaced,
 * dropped because the call failed, destroyed with its owner — the last copy
 * going away releases the user_data exactly once.
 *
 * The release is posted to the main thread, never run inside the call that
 * dropped the callback: a binding's release may run arbitrary code (a Rust
 * closure's destructor), which must not execute under the lock of whatever
 * core object was letting go. Where no main-thread dispatch exists
 * (Android/OHOS) it runs inline instead. A release that cannot be posted
 * because the process is shutting down is dropped: the binding's runtime may
 * already be gone. A revoked user_data (RevokedUserData) is never released,
 * and the glue checks revoked() before every call of its callback.
 */
class UserData {
 private:
  struct Passkey {};

 public:
  UserData(Passkey, void* data, native_release_user_data_t release)
      : data_(data), release_(release) {}

  static std::shared_ptr<UserData> Make(void* data, native_release_user_data_t release) {
    return std::make_shared<UserData>(Passkey{}, data, release);
  }

  UserData(const UserData&) = delete;
  UserData& operator=(const UserData&) = delete;

  ~UserData() {
    if (RevokedUserData::Take(data_) || !release_) {
      return;
    }
    auto release = release_;
    auto* data = data_;
    // Re-check RevokedUserData::Take(data) right before invoking release so a
    // runtime teardown / hot restart that revokes data between ~UserData() and
    // main-thread execution cannot call into a destroyed trampoline.
    const bool posted = RunOnMainThread([release, data]() {
      if (RevokedUserData::Take(data)) {
        return;
      }
      release(data);
    });
    if (!posted && !IsMainThreadDispatchSupported()) {
      if (!RevokedUserData::Take(data)) {
        release(data);
      }
    }
  }

  void* get() const { return data_; }
  /// Whether the binding's runtime is gone: skip the callback.
  bool revoked() const { return RevokedUserData::IsRevoked(data_); }

 private:
  void* data_;
  native_release_user_data_t release_;
};

}  // namespace nativeapi::capi
