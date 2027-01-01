#pragma once
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include "string_utils_macos.h"
namespace nativeapi::detail {
namespace {
// Works in both ARC consumers and the core's ordinary Objective-C++ build.
template <typename T>
class Obj {
 public:
  Obj(T value = nil) : value_(value) {
#if !__has_feature(objc_arc)
    [value_ retain];
#endif
  }
  Obj(const Obj& other) : Obj(other.get()) {}
  Obj& operator=(const Obj& other) {
    if (this != &other) {
#if !__has_feature(objc_arc)
      [other.value_ retain];
      [value_ release];
#endif
      value_ = other.value_;
    }
    return *this;
  }
  ~Obj() {
#if !__has_feature(objc_arc)
    [value_ release];
#endif
  }
  T get() const { return value_; }

 private:
  T value_;
};
template <typename T>
T Autorelease(T value) {
#if !__has_feature(objc_arc)
  return [value autorelease];
#else
  return value;
#endif
}

struct Completion {
  std::mutex mutex;
  std::condition_variable changed;
  bool done = false;
  std::string error;
  void Complete(NSError* failure) {
    std::lock_guard<std::mutex> lock(mutex);
    error = ToStdString(failure.localizedDescription);
    done = true;
    changed.notify_all();
  }
  bool Wait(const std::atomic<bool>& cancel, std::string& failure) {
    return WaitUntil([&] { return cancel.load(); }, failure);
  }
  template <typename Cancel>
  bool WaitUntil(Cancel cancel, std::string& failure) {
    std::unique_lock<std::mutex> lock(mutex);
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (!done && !cancel() && std::chrono::steady_clock::now() < deadline)
      changed.wait_for(lock, std::chrono::milliseconds(50));
    if (done && !error.empty()) {
      failure = error;
      return false;
    }
    if (cancel()) {
      failure.clear();
      return false;
    }
    if (!done) {
      failure = "ScreenCaptureKit operation timed out";
      return false;
    }
    failure = error;
    return error.empty();
  }
};

struct API_AVAILABLE(macos(12.3)) ContentCompletion : Completion {
  Obj<SCShareableContent*> content;
};

}  // namespace
}  // namespace nativeapi::detail
