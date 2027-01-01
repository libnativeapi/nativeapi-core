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

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#if (defined(__APPLE__) && TARGET_OS_OSX) || defined(_WIN32) || \
    (defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__))
#define NATIVEAPI_TEST_DESKTOP_URLS
#include <chrono>
#include <filesystem>
#include <fstream>
#endif

namespace {

#ifdef NATIVEAPI_TEST_DESKTOP_URLS
std::string MakeFileUrl(const std::filesystem::path& path) {
  std::string generic = path.generic_u8string();
  if (!generic.empty() && generic[0] != '/') {
    return "file:///" + generic;
  }
  return "file://" + generic;
}
#endif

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

  // --- Syntax validation tests (all platforms) ---
  ok &= Check(!opener.CanOpen(""), "CanOpen rejects empty URL");
  ok &= Check(!opener.CanOpen("   "), "CanOpen rejects whitespace-only URL");
  ok &= Check(!opener.CanOpen("example.com"), "CanOpen rejects missing scheme");
  ok &= Check(!opener.CanOpen("123:invalid"), "CanOpen rejects scheme starting with digit");
  ok &= Check(!opener.CanOpen("ht_tp://example.com"), "CanOpen rejects scheme with underscore");

  const std::string embedded_nul = std::string("nativeapi-test:abc") + '\0' + "suffix";
  ok &= Check(!opener.CanOpen(embedded_nul) &&
                  opener.Open(embedded_nul).error_code ==
                      UrlOpenErrorCode::kInvalidUrlUnsupportedScheme,
              "Both CanOpen and Open reject embedded NUL bytes");

  // --- Platform handler probing tests ---
#if defined(__wasi__)
  ok &= Check(!opener.IsSupported() && !opener.CanOpen("https://example.com") &&
                  opener.Open("https://example.com").error_code ==
                      UrlOpenErrorCode::kUnsupportedPlatform,
              "WASI reports unsupported platform");
#endif

#ifdef NATIVEAPI_TEST_DESKTOP_URLS
#if defined(__APPLE__) || defined(_WIN32)
  ok &= Check(opener.CanOpen("https://example.com") && opener.CanOpen("  http://example.com  "),
              "CanOpen accepts http/https URLs with whitespace trimming");
  ok &= Check(opener.CanOpen(u8"https://example.com/path with spaces/\u4e2d\u6587"),
              "CanOpen accepts UTF-8 / space-containing https URLs");
#endif
  ok &= Check(!opener.CanOpen("nativeapi-nonexistent-scheme-xyz://test"),
              "CanOpen returns false for unregistered scheme");

#if defined(__APPLE__)
  ok &= Check(opener.CanOpen("x-apple.systempreferences:com.apple.preference.security"),
              "CanOpen returns true for macOS system preferences scheme");
#elif defined(_WIN32)
  ok &= Check(opener.CanOpen("ms-settings:display"),
              "CanOpen returns true for Windows ms-settings scheme");
#endif

  // Use a private directory so a concurrent test or pre-existing file is untouched.
  {
    namespace fs = std::filesystem;
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = fs::temp_directory_path() / ("nativeapi-url-" + std::to_string(id));
    if (!fs::create_directory(dir)) {
      std::cerr << "Unable to create a temporary directory." << std::endl;
      return 1;
    }
    const auto temp_file = dir / fs::u8path(u8"\u4e2d\u6587 test.txt");
    std::ofstream(temp_file) << "ok";
    const std::string existing_url = MakeFileUrl(temp_file);
    const std::string encoded_url = MakeFileUrl(dir) + "/%E4%B8%AD%E6%96%87%20test.txt";
    const bool can_open_existing = opener.CanOpen("  " + existing_url + "  ");
    const bool can_open_encoded = opener.CanOpen(encoded_url);
    const auto literal_percent = dir / "literal%20.txt";
    std::ofstream(literal_percent) << "ok";
    const bool decoded_once = opener.CanOpen(MakeFileUrl(dir) + "/literal%2520.txt");
    fs::remove(literal_percent);
    fs::remove(temp_file);
    fs::remove(dir);
    const bool can_open_missing = opener.CanOpen(existing_url);
    ok &= Check(decoded_once, "file URL escapes decoded exactly once");
    ok &= Check(can_open_encoded, "CanOpen accepts encoded UTF-8 file URL");
    ok &= Check(can_open_existing, "CanOpen returns true for existing file URL");
    ok &= Check(!can_open_missing, "CanOpen returns false for missing file URL");
  }
#endif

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
