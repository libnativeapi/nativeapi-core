#include <atomic>
#include <cassert>
#include <deque>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#if !defined(__wasi__)
#include <thread>
#endif

#include "../src/biometric_auth.h"
#include "../src/biometric_auth_request_table.h"
#include "../src/capi/biometric_auth_c.h"
#include "../src/foundation/dispatcher.h"

namespace {

using namespace nativeapi;

struct FakeMainThread {
  std::mutex mutex;
  std::deque<std::function<void()>> queue;
  std::atomic<int> posted{0};

  FakeMainThread() {
    SetMainThreadDispatcher(
        [this](std::function<void()> fn) {
          {
            std::lock_guard<std::mutex> lock(mutex);
            queue.push_back(std::move(fn));
          }
          posted.fetch_add(1, std::memory_order_relaxed);
          return true;
        },
        []() { return true; });
  }

  ~FakeMainThread() {
    Drain();
    SetMainThreadDispatcher(nullptr, nullptr);
  }

  int Drain() {
    int count = 0;
    while (true) {
      std::function<void()> task;
      {
        std::lock_guard<std::mutex> lock(mutex);
        if (queue.empty()) {
          break;
        }
        task = std::move(queue.front());
        queue.pop_front();
      }
      if (task) {
        task();
        ++count;
      }
    }
    return count;
  }
};

void TestPublicAndCapiSurface() {
  auto& a = BiometricAuth::GetInstance();
  auto& b = BiometricAuth::GetInstance();
  assert(&a == &b);

#if defined(__APPLE__) || defined(_WIN32)
  assert(BiometricAuth::IsSupported());
  assert(native_biometric_auth_is_supported());
#elif defined(__linux__) || defined(__wasi__)
  assert(!BiometricAuth::IsSupported());
  assert(!native_biometric_auth_is_supported());
#endif

  // Query APIs must never crash or throw even in headless environments.
  const BiometricAvailability avail = a.GetAvailability();
  const native_biometric_availability_t c_avail = native_biometric_auth_get_availability();
  assert(to_cpp_biometric_availability(c_avail) == avail);

  const bool cred = a.IsDeviceCredentialAvailable();
  const bool c_cred = native_biometric_auth_is_device_credential_available();
  assert(cred == c_cred);

  const std::vector<BiometricType> types = a.GetAvailableTypes();
  native_biometric_type_list_t c_types = native_biometric_auth_get_available_types();
  assert(static_cast<size_t>(c_types.count) == types.size());
  for (size_t i = 0; i < types.size(); ++i) {
    assert(to_cpp_biometric_type(c_types.values[i]) == types[i]);
  }
  native_biometric_type_list_free(&c_types);
  assert(c_types.values == nullptr);
  assert(c_types.count == 0);

  // Invalid / unknown request IDs.
  assert(!a.IsAuthenticationPending(0));
  assert(!a.CancelAuthentication(0));
  assert(!a.IsAuthenticationPending(987654321));
  assert(!a.CancelAuthentication(987654321));
  assert(!native_biometric_auth_is_authentication_pending(0));
  assert(!native_biometric_auth_cancel_authentication(0));

  // Struct round-trip helpers.
  BiometricAuthOptions opts;
  opts.title = "Confirm Payment";
  opts.subtitle = "Transfer $100";
  opts.fallback_button_title = "Use PIN";
  opts.allow_device_credential = false;
  opts.is_confirmation_required = false;
  native_biometric_auth_options_t c_opts = to_c_biometric_auth_options(opts);
  BiometricAuthOptions round_opts = to_cpp_biometric_auth_options(c_opts);
  assert(round_opts.title == opts.title);
  assert(round_opts.subtitle == opts.subtitle);
  assert(round_opts.fallback_button_title == opts.fallback_button_title);
  assert(!round_opts.allow_device_credential);
  assert(!round_opts.is_confirmation_required);
  native_biometric_auth_options_free(&c_opts);

  BiometricAuthResult res;
  res.status = BiometricAuthStatus::FallbackRequested;
  res.is_authenticated = false;
  res.error_message = "User tapped custom fallback";
  native_biometric_auth_result_t c_res = to_c_biometric_auth_result(res);
  BiometricAuthResult round_res = to_cpp_biometric_auth_result(c_res);
  assert(round_res.status == BiometricAuthStatus::FallbackRequested);
  assert(!round_res.is_authenticated);
  assert(round_res.error_message == res.error_message);
  native_biometric_auth_result_free(&c_res);

#if defined(__linux__) || defined(__wasi__)
  // On unsupported stub platforms, Authenticate must deliver NotAvailable once and return 0.
  FakeMainThread fake_main;
  int calls = 0;
  BiometricAuthResult stub_res;
  BiometricAuthRequestId req = a.Authenticate(
      "Unlock", BiometricAuthOptions{}, [&](const BiometricAuthResult& r) {
        ++calls;
        stub_res = r;
      });
  assert(req == 0);
  fake_main.Drain();
  assert(calls == 1);
  assert(stub_res.status == BiometricAuthStatus::NotAvailable);
  assert(!stub_res.is_authenticated);
#endif
}

void TestRequestTableCompletionAndClosureRelease() {
  FakeMainThread fake_main;
  detail::BiometricAuthRequestTable table;

  auto cb_token = std::make_shared<int>(42);
  std::weak_ptr<int> weak_cb = cb_token;
  auto cancel_token = std::make_shared<int>(99);
  std::weak_ptr<int> weak_cancel = cancel_token;

  int cb_calls = 0;
  int cancel_calls = 0;
  BiometricAuthResult received;

  const BiometricAuthRequestId id = table.Register(
      [cb_token = std::move(cb_token), &cb_calls, &received](const BiometricAuthResult& r) {
        (void)cb_token;
        ++cb_calls;
        received = r;
      },
      [cancel_token = std::move(cancel_token), &cancel_calls]() {
        (void)cancel_token;
        ++cancel_calls;
      });

  assert(id != 0);
  assert(table.IsPending(id));
  assert(!weak_cb.expired());
  assert(!weak_cancel.expired());

  // Complete normally.
  assert(table.Complete(id, BiometricAuthResult{BiometricAuthStatus::Authenticated, true, ""}));
  assert(!table.IsPending(id));
  // Cancel action must be released immediately without being invoked.
  assert(cancel_calls == 0);
  assert(weak_cancel.expired());
  // Duplicate completion or late cancel must be ignored.
  assert(!table.Complete(id, BiometricAuthResult{BiometricAuthStatus::Failed, false, "late"}));
  assert(!table.Cancel(id));

  // Delivery runs on the main thread.
  assert(cb_calls == 0);
  assert(fake_main.Drain() == 1);
  assert(cb_calls == 1);
  assert(received.status == BiometricAuthStatus::Authenticated);
  assert(received.is_authenticated);
  // Callback closure must be destroyed immediately after execution.
  assert(weak_cb.expired());
}

void TestRequestTableCancelAndClosureRelease() {
  FakeMainThread fake_main;
  detail::BiometricAuthRequestTable table;

  auto cb_token = std::make_shared<int>(7);
  std::weak_ptr<int> weak_cb = cb_token;
  auto cancel_token = std::make_shared<int>(8);
  std::weak_ptr<int> weak_cancel = cancel_token;

  int cb_calls = 0;
  int cancel_calls = 0;
  BiometricAuthResult received;

  const BiometricAuthRequestId id = table.Register(
      [cb_token = std::move(cb_token), &cb_calls, &received](const BiometricAuthResult& r) {
        (void)cb_token;
        ++cb_calls;
        received = r;
      },
      [cancel_token = std::move(cancel_token), &cancel_calls]() {
        (void)cancel_token;
        ++cancel_calls;
      });

  assert(table.IsPending(id));
  assert(table.Cancel(id));
  assert(!table.IsPending(id));
  assert(cancel_calls == 1);
  assert(weak_cancel.expired());

  // Second cancel and late OS completion must both be no-ops.
  assert(!table.Cancel(id));
  assert(cancel_calls == 1);
  assert(!table.Complete(id, BiometricAuthResult{BiometricAuthStatus::Authenticated, true, ""}));

  assert(fake_main.Drain() == 1);
  assert(cb_calls == 1);
  assert(received.status == BiometricAuthStatus::UserCanceled);
  assert(!received.is_authenticated);
  assert(weak_cb.expired());
}

void TestEarlyCancelBeforeSetCancelAction() {
  FakeMainThread fake_main;
  detail::BiometricAuthRequestTable table;

  int cb_calls = 0;
  BiometricAuthStatus status = BiometricAuthStatus::Failed;
  const BiometricAuthRequestId id = table.Register([&](const BiometricAuthResult& r) {
    ++cb_calls;
    status = r.status;
  });

  // Cancel before the async platform setup attaches its cancel handle.
  assert(table.Cancel(id));
  assert(!table.IsPending(id));

  // When platform setup later attaches the native cancel action, it must be
  // invoked immediately to dismiss the just-started prompt.
  int late_cancel_calls = 0;
  assert(!table.SetCancelAction(id, [&]() { ++late_cancel_calls; }));
  assert(late_cancel_calls == 1);

  fake_main.Drain();
  assert(cb_calls == 1);
  assert(status == BiometricAuthStatus::UserCanceled);
}

void TestReentrantCallbackDoesNotDeadlock() {
  FakeMainThread fake_main;
  detail::BiometricAuthRequestTable table;

  BiometricAuthRequestId id = 0;
  bool callback_ran = false;
  id = table.Register([&](const BiometricAuthResult&) {
    callback_ran = true;
    assert(!table.IsPending(id));
    assert(!table.Cancel(id));
  });
  assert(table.Complete(id, BiometricAuthResult{BiometricAuthStatus::Authenticated, true, ""}));
  fake_main.Drain();
  assert(callback_ran);
}

void TestCancelAllReleasesEverything() {
  FakeMainThread fake_main;
  detail::BiometricAuthRequestTable table;

  constexpr int kCount = 5;
  std::vector<std::weak_ptr<int>> weak_tokens;
  int cancel_count = 0;
  int cb_count = 0;

  for (int i = 0; i < kCount; ++i) {
    auto tok = std::make_shared<int>(i);
    weak_tokens.push_back(tok);
    table.Register(
        [tok, &cb_count](const BiometricAuthResult& r) {
          (void)tok;
          assert(r.status == BiometricAuthStatus::SystemCanceled);
          ++cb_count;
        },
        [&cancel_count]() { ++cancel_count; });
  }

  table.CancelAll();
  assert(cancel_count == kCount);
  fake_main.Drain();
  assert(cb_count == kCount);
  for (const auto& w : weak_tokens) {
    assert(w.expired());
  }
}

#if !defined(__wasi__)
void TestConcurrentCompleteVsCancelExactlyOnce() {
  FakeMainThread fake_main;
  detail::BiometricAuthRequestTable table;

  constexpr int kIterations = 64;
  std::atomic<int> total_callbacks{0};
  std::vector<std::weak_ptr<int>> weak_cbs;
  weak_cbs.reserve(kIterations);

  for (int i = 0; i < kIterations; ++i) {
    auto tok = std::make_shared<int>(i);
    weak_cbs.push_back(tok);
    auto per_req_calls = std::make_shared<std::atomic<int>>(0);

    const BiometricAuthRequestId id = table.Register(
        [tok = std::move(tok), per_req_calls, &total_callbacks](const BiometricAuthResult&) {
          (void)tok;
          const int prev = per_req_calls->fetch_add(1, std::memory_order_relaxed);
          assert(prev == 0);
          total_callbacks.fetch_add(1, std::memory_order_relaxed);
        },
        []() {});

    std::atomic<bool> go{false};
    std::thread t1([&]() {
      while (!go.load(std::memory_order_acquire)) {
      }
      table.Complete(id, BiometricAuthResult{BiometricAuthStatus::Authenticated, true, ""});
    });
    std::thread t2([&]() {
      while (!go.load(std::memory_order_acquire)) {
      }
      table.Cancel(id);
    });
    go.store(true, std::memory_order_release);
    t1.join();
    t2.join();
  }

  fake_main.Drain();
  assert(total_callbacks.load() == kIterations);
  for (const auto& w : weak_cbs) {
    assert(w.expired());
  }
}
#endif

}  // namespace

int main() {
  TestPublicAndCapiSurface();
  TestRequestTableCompletionAndClosureRelease();
  TestRequestTableCancelAndClosureRelease();
  TestEarlyCancelBeforeSetCancelAction();
  TestReentrantCallbackDoesNotDeadlock();
  TestCancelAllReleasesEverything();
#if !defined(__wasi__)
  TestConcurrentCompleteVsCancelExactlyOnce();
#endif
  std::cout << "biometric_auth_test: all assertions passed\n";
  return 0;
}
