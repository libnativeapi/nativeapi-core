#include <atomic>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "../src/foundation/dispatcher.h"
#include "../src/url_opener.h"

namespace {

std::mutex g_dispatch_mutex;
std::vector<std::function<void()>> g_queued;

void Drain() {
  for (;;) {
    std::vector<std::function<void()>> batch;
    {
      std::lock_guard<std::mutex> lock(g_dispatch_mutex);
      batch.swap(g_queued);
    }
    if (batch.empty())
      return;
    for (auto& fn : batch)
      fn();
  }
}

bool Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << std::endl;
    return false;
  }
  return true;
}

int RunTests() {
  using namespace nativeapi;

  UrlOpener& opener = UrlOpener::GetInstance();
  bool ok = true;

  // --- CanOpen validation tests ---
  ok &= Check(!opener.CanOpen(""), "CanOpen rejects empty URL");
  ok &= Check(!opener.CanOpen("example.com"), "CanOpen rejects missing scheme");
  ok &= Check(!opener.CanOpen("123:invalid"), "CanOpen rejects scheme starting with digit");
  ok &= Check(!opener.CanOpen("ht_tp://example.com"), "CanOpen rejects scheme with underscore");
  ok &= Check(opener.CanOpen("mailto:test@example.com"), "CanOpen accepts mailto URL");
  ok &= Check(opener.CanOpen("tel:+15551234567"), "CanOpen accepts tel URL");
  ok &= Check(opener.CanOpen("sms:12345"), "CanOpen accepts sms URL");
  ok &= Check(opener.CanOpen("x-apple.systempreferences:com.apple.preference.security"),
              "CanOpen accepts valid RFC 3986 scheme");
  ok &= Check(opener.CanOpen("https://example.com"), "CanOpen accepts https URL");
  ok &= Check(opener.CanOpen("http://example.com"), "CanOpen accepts http URL");

  // --- Open synchronous validation error tests ---
  {
    UrlOpenResult result = opener.Open("");
    ok &= Check(!result.success && result.error_code == UrlOpenErrorCode::kInvalidUrlEmpty,
                "Open('') fails with kInvalidUrlEmpty");
  }
  {
    UrlOpenResult result = opener.Open("example.com");
    ok &= Check(!result.success && result.error_code == UrlOpenErrorCode::kInvalidUrlMissingScheme,
                "Open('example.com') fails with kInvalidUrlMissingScheme");
  }
  {
    UrlOpenResult result = opener.Open("123:invalid");
    ok &= Check(
        !result.success && result.error_code == UrlOpenErrorCode::kInvalidUrlUnsupportedScheme,
        "Open('123:invalid') fails with kInvalidUrlUnsupportedScheme");
  }

  // --- OpenAsync non-blocking main-thread callback delivery tests ---
  const auto ui_thread = std::this_thread::get_id();
  SetMainThreadDispatcher(
      [](std::function<void()> fn) {
        std::lock_guard<std::mutex> lock(g_dispatch_mutex);
        g_queued.push_back(std::move(fn));
        return true;
      },
      [ui_thread] { return std::this_thread::get_id() == ui_thread; });

  // 1. Invalid URLs must not run callback synchronously; they deliver once on main thread.
  {
    int calls = 0;
    UrlOpenResult received;
    bool ran_on_main = false;
    opener.OpenAsync("", [&](const UrlOpenResult& result) {
      ++calls;
      received = result;
      ran_on_main = IsMainThread();
    });
    ok &= Check(calls == 0, "OpenAsync('') delivers asynchronously via main-thread dispatcher");
    Drain();
    ok &= Check(calls == 1 && !received.success &&
                    received.error_code == UrlOpenErrorCode::kInvalidUrlEmpty && ran_on_main,
                "OpenAsync('') invokes callback once on main thread with kInvalidUrlEmpty");
  }

  {
    int calls = 0;
    UrlOpenResult received;
    opener.OpenAsync("example.com", [&](const UrlOpenResult& result) {
      ++calls;
      received = result;
    });
    ok &= Check(calls == 0, "OpenAsync('example.com') is asynchronous");
    Drain();
    ok &= Check(calls == 1 && !received.success &&
                    received.error_code == UrlOpenErrorCode::kInvalidUrlMissingScheme,
                "OpenAsync('example.com') fails with kInvalidUrlMissingScheme");
  }

  {
    int calls = 0;
    UrlOpenResult received;
    opener.OpenAsync("123:invalid", [&](const UrlOpenResult& result) {
      ++calls;
      received = result;
    });
    Drain();
    ok &= Check(calls == 1 && !received.success &&
                    received.error_code == UrlOpenErrorCode::kInvalidUrlUnsupportedScheme,
                "OpenAsync('123:invalid') fails with kInvalidUrlUnsupportedScheme");
  }

  // 2. Worker thread call delivers callback on the UI main thread.
  {
    std::atomic<int> calls{0};
    bool callback_on_ui = false;
    UrlOpenErrorCode code = UrlOpenErrorCode::kNone;
    std::thread worker([&] {
      opener.OpenAsync("", [&](const UrlOpenResult& result) {
        calls.fetch_add(1);
        callback_on_ui = (std::this_thread::get_id() == ui_thread);
        code = result.error_code;
      });
    });
    worker.join();
    ok &= Check(calls.load() == 0, "worker OpenAsync waits for main thread drain");
    Drain();
    ok &= Check(calls.load() == 1 && callback_on_ui && code == UrlOpenErrorCode::kInvalidUrlEmpty,
                "worker OpenAsync callback executes once on main UI thread");
  }

  // 3. Empty callback and throwing callback are handled safely.
  opener.OpenAsync("", nullptr);
  Drain();
  {
    int calls = 0;
    opener.OpenAsync("", [&](const UrlOpenResult&) {
      ++calls;
      throw std::runtime_error("user callback error");
    });
    Drain();
    ok &= Check(calls == 1, "throwing OpenAsync callback is isolated without terminating");
  }

  // 4. Fallback inline delivery when main-thread dispatcher is unavailable.
  SetMainThreadDispatcher([](std::function<void()>) { return false; }, nullptr);
  {
    int calls = 0;
    UrlOpenErrorCode code = UrlOpenErrorCode::kNone;
    opener.OpenAsync("", [&](const UrlOpenResult& result) {
      ++calls;
      code = result.error_code;
    });
    ok &= Check(calls == 1 && code == UrlOpenErrorCode::kInvalidUrlEmpty,
                "OpenAsync falls back inline when main-thread dispatch is unavailable");
  }

  SetMainThreadDispatcher(nullptr, nullptr);
  if (!ok)
    return 1;
  std::cout << "url_opener_test: PASS" << std::endl;
  return 0;
}

}  // namespace

int main() {
  return RunTests();
}
