#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "../src/foundation/dispatcher.h"
#include "../src/foundation/id_allocator.h"
#include "../src/platform/android/android_runtime_router.h"
#include "../src/platform/ohos/ohos_runtime_detail.h"
#include "../src/platform/shared/web_auth_loopback.h"
#include "../src/platform/shared/web_auth_session_utils.h"
#include "../src/protocol_handler.h"
#include "../src/protocol_handler_dispatch.h"
#include "../src/web_auth_session.h"
#include "../src/web_auth_session_dispatch.h"

namespace {

using namespace nativeapi;
using namespace nativeapi::detail;

int g_failures = 0;

void Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << std::endl;
    ++g_failures;
  }
}

void TestIdTypeTagSlot48() {
  static_assert(IdTypeTag<WebAuthSession>::value == 48, "WebAuthSession must use IdTypeTag 48");
  Check(IdTypeTag<WebAuthSession>::value == 48, "IdTypeTag<WebAuthSession> == 48");
}

void TestUrlAndCallbackValidation() {
  Check(ValidateWebAuthUrl("https://accounts.example.com/oauth/authorize?client_id=1"),
        "valid https auth URL accepted");
  Check(ValidateWebAuthUrl("HTTP://LOCALHOST:8080/auth"), "valid uppercase http auth URL accepted");
  Check(!ValidateWebAuthUrl(""), "empty auth URL rejected");
  Check(!ValidateWebAuthUrl("javascript:alert(1)"), "javascript scheme rejected");
  Check(!ValidateWebAuthUrl("myapp://callback"), "custom scheme auth URL rejected");
  Check(!ValidateWebAuthUrl("https:///missing-host"), "missing host rejected");
  Check(!ValidateWebAuthUrl("https://example.com/path with space"), "whitespace in URL rejected");
  Check(!ValidateWebAuthUrl("https://example.com/\nfoo"), "control char in URL rejected");

  WebAuthCallbackTarget target;
  std::string err;
  Check(BuildWebAuthCallbackTarget("MyApp+Auth", "", "", target, err),
        "valid custom scheme target accepted");
  Check(!target.UseHttpsTarget() && target.custom_scheme == "myapp+auth",
        "custom scheme normalized to lowercase");
  Check(MatchesWebAuthCallback("MYAPP+AUTH://cb?code=123#frag", target),
        "custom scheme callback matched case-insensitively");
  Check(!MatchesWebAuthCallback("otherapp://cb?code=123", target),
        "non-matching custom scheme rejected");

  Check(BuildWebAuthCallbackTarget("", "App.Example.COM", "/oauth/callback", target, err),
        "HTTPS target accepted even when custom scheme is empty");
  Check(target.UseHttpsTarget() && target.https_host == "app.example.com" &&
            target.https_path == "/oauth/callback",
        "HTTPS host and path normalized");
  Check(MatchesWebAuthCallback("https://APP.EXAMPLE.COM/oauth/callback?code=abc#done", target),
        "HTTPS callback exact path with query+fragment matched");
  Check(MatchesWebAuthCallback("https://app.example.com/oauth/callback/sub?code=abc", target),
        "HTTPS callback sub-path boundary matched");
  Check(!MatchesWebAuthCallback("https://app.example.com/oauth/callback2?code=abc", target),
        "HTTPS callback partial segment mismatch rejected");
  Check(!MatchesWebAuthCallback("http://app.example.com/oauth/callback?code=abc", target),
        "non-HTTPS scheme rejected for HTTPS target");
  Check(!MatchesWebAuthCallback("https://evil.example.com/oauth/callback?code=abc", target),
        "wrong host rejected for HTTPS target");

  Check(!BuildWebAuthCallbackTarget("", "", "", target, err),
        "empty scheme and empty HTTPS host rejected");
  Check(!BuildWebAuthCallbackTarget("123bad", "", "", target, err),
        "invalid scheme starting with digit rejected");
  Check(!BuildWebAuthCallbackTarget("", "bad host/path", "/cb", target, err),
        "invalid HTTPS host with slash/space rejected");
}

void TestLoopbackRedirectParsing() {
  auto parsed = ParseLoopbackRedirectUri(
      "https://idp.example.com/authorize?client_id=abc&redirect_uri=http%3A%2F%2F127.0.0.1%3A54321%2Foauth%2Fcb&state=xyz",
      "http");
  Check(parsed.has_value(), "127.0.0.1 loopback redirect_uri parsed");
  if (parsed) {
    Check(parsed->host == "127.0.0.1" && parsed->port == 54321 && parsed->path == "/oauth/cb" &&
              !parsed->is_ipv6,
          "127.0.0.1 loopback host/port/path extracted");
  }

  auto localhost = ParseLoopbackRedirectUri(
      "https://idp.example.com/authorize?redirect_uri=http%3A%2F%2Flocalhost%3A8080%2Fcallback",
      "http");
  Check(localhost.has_value() && localhost->host == "localhost" && localhost->port == 8080 &&
            localhost->path == "/callback",
        "localhost loopback redirect_uri parsed");

  auto ipv6 = ParseLoopbackRedirectUri(
      "https://idp.example.com/authorize?redirect_uri=http%3A%2F%2F%5B%3A%3A1%5D%3A9123%2Fcb",
      "http");
  Check(ipv6.has_value() && ipv6->is_ipv6 && ipv6->host == "::1" && ipv6->url_host == "[::1]" &&
            ipv6->port == 9123,
        "IPv6 [::1] loopback redirect_uri parsed");

  Check(!ParseLoopbackRedirectUri(
             "https://idp.example.com/authorize?redirect_uri=http%3A%2F%2Fexample.com%3A8080%2Fcb",
             "http")
             .has_value(),
        "non-loopback host rejected for loopback parser");
  Check(!ParseLoopbackRedirectUri(
             "https://idp.example.com/authorize?redirect_uri=http%3A%2F%2F127.0.0.1%2Fcb", "http")
             .has_value(),
        "missing port rejected for loopback parser");
  Check(!ParseLoopbackRedirectUri(
             "https://idp.example.com/authorize?redirect_uri=http%3A%2F%2F127.0.0.1%3A8080%2Fcb",
             "myapp")
             .has_value(),
        "non-http callback scheme skips loopback parser");
}

#ifndef _WIN32
std::string SendRawHttpRequest(uint16_t port, const std::string& raw_request) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0)
    return {};
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
  if (connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    close(fd);
    return {};
  }
  ssize_t ignored = send(fd, raw_request.data(), raw_request.size(), 0);
  (void)ignored;
  std::string response;
  char buf[2048];
  while (true) {
    ssize_t n = recv(fd, buf, sizeof(buf), 0);
    if (n <= 0)
      break;
    response.append(buf, static_cast<size_t>(n));
  }
  close(fd);
  return response;
}

void TestLoopbackServerEndToEnd() {
  WebAuthLoopbackTarget target;
  target.host = "127.0.0.1";
  target.url_host = "127.0.0.1";
  target.is_ipv6 = false;
  target.port = 0;  // ephemeral port for deterministic test execution
  target.path = "/oauth/cb";

  std::mutex mu;
  std::condition_variable cv;
  std::string captured_url;

  WebAuthLoopbackServer server;
  std::string err;
  Check(server.Start(
            target,
            [&](const std::string& url) {
              {
                std::lock_guard<std::mutex> lock(mu);
                captured_url = url;
              }
              cv.notify_all();
            },
            err),
        "loopback server started on ephemeral port");
  const uint16_t port = server.BoundPort();
  Check(port != 0, "loopback server reported non-zero bound port");

  // Browser probe for /favicon.ico must return 404 and NOT settle the session.
  const std::string favicon_resp =
      SendRawHttpRequest(port, "GET /favicon.ico HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
  Check(favicon_resp.find("404 Not Found") != std::string::npos,
        "loopback server returns 404 for /favicon.ico and keeps listening");

  // Real OAuth redirect must return 200 HTML close page and invoke callback with full URL.
  const std::string oauth_resp = SendRawHttpRequest(
      port,
      "GET /oauth/cb?code=auth_code_999&state=st42 HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
  Check(oauth_resp.find("200 OK") != std::string::npos &&
            oauth_resp.find("Authentication complete") != std::string::npos,
        "loopback server returns 200 OK HTML confirmation page");

  {
    std::unique_lock<std::mutex> lock(mu);
    cv.wait_for(lock, std::chrono::seconds(2), [&] { return !captured_url.empty(); });
  }
  const std::string expected =
      "http://127.0.0.1:" + std::to_string(port) + "/oauth/cb?code=auth_code_999&state=st42";
  Check(captured_url == expected, "loopback server captured exact callback URL with query");
  server.Stop();

  // Cancellation while idle must stop promptly without hanging.
  WebAuthLoopbackServer cancel_server;
  Check(cancel_server.Start(target, [](const std::string&) {}, err),
        "second loopback server started for cancellation test");
  const auto t0 = std::chrono::steady_clock::now();
  cancel_server.Stop();
  const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now() - t0)
                              .count();
  Check(elapsed_ms < 500, "loopback server Stop() returns immediately without hanging");
}
#endif

void TestSessionMutexCancelAndDestructorSafety() {
  std::mutex run_mu;
  std::shared_ptr<WebAuthActiveRun> held_run;
  std::atomic<int> platform_cancel_calls{0};
  std::string captured_auth_url;
  bool captured_ephemeral = false;
  std::string captured_https_host;
  std::string captured_https_path;

  WebAuthPlatformOverride ops;
  ops.is_supported = [] { return true; };
  ops.is_ephemeral_supported = [] { return true; };
  ops.start = [&](const WebAuthStartRequest& req, std::shared_ptr<WebAuthActiveRun> run,
                  WebAuthResult&) -> bool {
    captured_auth_url = req.auth_url;
    captured_ephemeral = req.prefers_ephemeral;
    captured_https_host = req.callback_https_host;
    captured_https_path = req.callback_https_path;
    {
      std::lock_guard<std::mutex> lock(run_mu);
      held_run = run;
    }
    run->SetPlatformCancel([&]() { ++platform_cancel_calls; });
    return true;
  };
  SetWebAuthPlatformOverrideForTesting(&ops);

  // 1. Property getters/setters & immutability while active.
  WebAuthSession session1("https://idp.example.com/auth?client_id=1", "myapp");
  Check(session1.GetAuthUrl() == "https://idp.example.com/auth?client_id=1", "GetAuthUrl");
  Check(session1.GetCallbackScheme() == "myapp", "GetCallbackScheme");
  Check(!session1.PrefersEphemeral(), "PrefersEphemeral defaults to false");
  session1.SetPrefersEphemeral(true);
  Check(session1.PrefersEphemeral(), "SetPrefersEphemeral(true)");
  session1.SetCallbackHttpsTarget("app.example.com", "/oauth/cb");
  Check(session1.GetCallbackHttpsHost() == "app.example.com", "GetCallbackHttpsHost");
  Check(session1.GetCallbackHttpsPath() == "/oauth/cb", "GetCallbackHttpsPath");
  Check(session1.GetParentWindow() == nullptr, "GetParentWindow defaults to nullptr");
  Check(!session1.IsActive(), "IsActive defaults to false");

  std::atomic<int> cb1_count{0};
  WebAuthResult cb1_result;
  Check(session1.Start([&](const WebAuthResult& r) {
          ++cb1_count;
          cb1_result = r;
        }),
        "session1.Start returns true");
  Check(session1.IsActive(), "session1 is active after Start");
  Check(captured_ephemeral && captured_https_host == "app.example.com" &&
            captured_https_path == "/oauth/cb",
        "start request carries ephemeral and HTTPS target configuration");

  // Mutating settings while active is ignored.
  session1.SetPrefersEphemeral(false);
  session1.SetCallbackHttpsTarget("other.example.com", "/other");
  Check(session1.PrefersEphemeral(), "SetPrefersEphemeral ignored while active");
  Check(session1.GetCallbackHttpsHost() == "app.example.com",
        "SetCallbackHttpsTarget ignored while active");

  // 2. Concurrent session mutual exclusion -> SessionAlreadyActive immediately.
  WebAuthSession session2("https://idp.example.com/auth?client_id=2", "myapp");
  std::atomic<int> cb2_count{0};
  WebAuthResult cb2_result;
  Check(!session2.Start([&](const WebAuthResult& r) {
          ++cb2_count;
          cb2_result = r;
        }),
        "session2.Start returns false while session1 is active");
  Check(cb2_count.load() == 1 && cb2_result.status == WebAuthStatus::SessionAlreadyActive,
        "session2 immediately receives SessionAlreadyActive");
  Check(session1.IsActive() && !session2.IsActive(),
        "session1 stays active and session2 stays inactive");

  // 3. Explicit Cancel() triggers UserCanceled exactly once and releases global mutex.
  session1.Cancel();
  session1.Cancel();  // idempotent second cancel
  Check(!session1.IsActive(), "session1 inactive after Cancel()");
  Check(cb1_count.load() == 1 && cb1_result.status == WebAuthStatus::UserCanceled,
        "Cancel() settles with UserCanceled exactly once");
  Check(platform_cancel_calls.load() == 1, "platform cancel hook called once");

  // Late platform completion after Cancel() must be ignored.
  {
    std::lock_guard<std::mutex> lock(run_mu);
    if (held_run) {
      WebAuthResult late;
      late.status = WebAuthStatus::Completed;
      late.callback_url = "myapp://late";
      Check(!held_run->Complete(late), "late Complete() returns false after Cancel()");
    }
    held_run.reset();
  }
  Check(cb1_count.load() == 1, "callback still invoked only once after late platform completion");

  // 4. Destructor safety: destroying an active session cancels it with UserCanceled once.
  std::atomic<int> dtor_cb_count{0};
  WebAuthResult dtor_result;
  {
    WebAuthSession scoped("https://idp.example.com/auth?client_id=3", "myapp");
    Check(scoped.Start([&](const WebAuthResult& r) {
            ++dtor_cb_count;
            dtor_result = r;
          }),
          "scoped session started after previous session canceled");
    Check(scoped.IsActive(), "scoped session active before destruction");
  }
  Check(dtor_cb_count.load() == 1 && dtor_result.status == WebAuthStatus::UserCanceled,
        "destroying active WebAuthSession settles with UserCanceled exactly once");
  Check(platform_cancel_calls.load() == 2, "destructor triggered platform cancel hook");

  // 5. Successful completion flow frees global slot cleanly.
  std::atomic<int> ok_count{0};
  WebAuthResult ok_result;
  WebAuthSession session3("https://idp.example.com/auth?client_id=4", "myapp");
  Check(session3.Start([&](const WebAuthResult& r) {
          ++ok_count;
          ok_result = r;
        }),
        "session3 started after destructor released global slot");
  {
    std::shared_ptr<WebAuthActiveRun> run_copy;
    {
      std::lock_guard<std::mutex> lock(run_mu);
      run_copy = held_run;
      held_run.reset();
    }
    WebAuthResult completed;
    completed.status = WebAuthStatus::Completed;
    completed.callback_url = "myapp://cb?code=ok_42#frag=1";
    Check(run_copy && run_copy->Complete(completed, false, false),
          "platform completion settles session3");
  }
  Check(ok_count.load() == 1 && ok_result.status == WebAuthStatus::Completed &&
            ok_result.callback_url == "myapp://cb?code=ok_42#frag=1",
        "session3 received exact callback URL with query and fragment");
  Check(!session3.IsActive(), "session3 inactive after completion");

  SetWebAuthPlatformOverrideForTesting(nullptr);
}

void TestCompletionWhenDispatchRejected() {
  int attempts = 0;
  int calls = 0;
  WebAuthResult received;
  SetMainThreadDispatcher(
      [&](std::function<void()>) {
        ++attempts;
        return false;
      },
      [] { return false; });
  WebAuthActiveRun run(1, [&](const WebAuthResult& result) {
    ++calls;
    received = result;
  }, nullptr);
  WebAuthResult completed;
  completed.status = WebAuthStatus::Completed;
  completed.callback_url = "myapp://cb?code=ok_42#frag=1";
  run.Complete(completed);
  SetMainThreadDispatcher(nullptr, nullptr);
  Check(attempts == 1 && calls == 1, "rejected dispatch completes inline exactly once");
  Check(received.status == completed.status && received.callback_url == completed.callback_url,
        "rejected dispatch preserves the complete callback URL");
}

void TestProtocolHandlerIsolationAndPriorityChains() {
  // 1. ProtocolHandlerDispatch::AddUrlInterceptor isolates OAuth callbacks from ProtocolHandler.
  std::mutex q_mu;
  std::vector<std::function<void()>> queue;
  auto drain = [&]() {
    while (true) {
      std::vector<std::function<void()>> batch;
      {
        std::lock_guard<std::mutex> lock(q_mu);
        batch.swap(queue);
      }
      if (batch.empty())
        break;
      for (auto& fn : batch)
        fn();
    }
  };

  const auto ui = std::this_thread::get_id();
  SetMainThreadDispatcher(
      [&](std::function<void()> fn) {
        std::lock_guard<std::mutex> lock(q_mu);
        queue.push_back(std::move(fn));
        return true;
      },
      [ui] { return std::this_thread::get_id() == ui; });

  auto& handler = ProtocolHandler::GetInstance();
  std::vector<std::string> protocol_urls;
  auto listener_id = handler.AddListener<ProtocolUrlReceivedEvent>(
      [&](const ProtocolUrlReceivedEvent& ev) { protocol_urls.push_back(ev.GetUrl()); });
  drain();
  protocol_urls.clear();

  std::string intercepted_url;
  WebAuthCallbackTarget target;
  target.custom_scheme = "oauthapp";
  const uint64_t token = ProtocolHandlerDispatch::AddUrlInterceptor(
      [&](const std::string& url, bool) -> bool {
        if (MatchesWebAuthCallback(url, target)) {
          intercepted_url = url;
          return true;
        }
        return false;
      });

  ProtocolHandlerDispatch::Deliver("oauthapp://callback?code=secret", false);
  ProtocolHandlerDispatch::Deliver("regularapp://page/42", false);
  drain();

  Check(intercepted_url == "oauthapp://callback?code=secret",
        "WebAuthSession interceptor captured matching OAuth redirect");
  Check(protocol_urls.size() == 1 && protocol_urls[0] == "regularapp://page/42",
        "ProtocolHandler did NOT receive OAuth redirect, only unrelated deep link");

  ProtocolHandlerDispatch::RemoveUrlInterceptor(token);
  handler.RemoveListener(listener_id);
  drain();
  SetMainThreadDispatcher(nullptr, nullptr);

  // 2. Android HandlerChain::Prepend runs ahead of static ProtocolHandler handler.
  android::detail::HandlerChain<std::function<bool(const std::string&)>> android_chain;
  std::vector<std::string> order;
  android_chain.Add([&](const std::string&) {
    order.push_back("protocol");
    return true;
  });
  const uint64_t prepended = android_chain.Prepend([&](const std::string& url) {
    order.push_back("webauth");
    return url == "oauth://hit";
  });
  for (auto& fn : android_chain.Snapshot()) {
    if (fn("oauth://hit"))
      break;
  }
  Check(order.size() == 1 && order[0] == "webauth",
        "Android Prepend handler intercepts before ProtocolHandler");
  android_chain.Remove(prepended);

  // 3. OHOS ResponsibilityChain::Prepend runs ahead of static ProtocolHandler Want handler.
  ohos::detail::ResponsibilityChain<std::string> ohos_chain;
  std::vector<std::string> ohos_order;
  ohos_chain.Add([&](std::string) {
    ohos_order.push_back("protocol");
    return true;
  });
  const uint64_t ohos_token = ohos_chain.Prepend([&](std::string uri) {
    ohos_order.push_back("webauth");
    return uri == "https://app.example.com/oauth/cb?code=1";
  });
  Check(ohos_chain.Dispatch("https://app.example.com/oauth/cb?code=1"),
        "OHOS Prepend Want handler claimed OAuth redirect");
  Check(ohos_order.size() == 1 && ohos_order[0] == "webauth",
        "OHOS ProtocolHandler Want handler was not invoked for OAuth redirect");
  ohos_chain.Remove(ohos_token);
}

void TestCancelableGraceTimer() {
  WebAuthCancelableGraceTimer timer;
  std::atomic<int> fired{0};
  std::mutex mu;
  std::condition_variable cv;
  timer.Arm(std::chrono::milliseconds(20), [&] {
    ++fired;
    cv.notify_all();
  });
  {
    std::unique_lock<std::mutex> lock(mu);
    cv.wait_for(lock, std::chrono::seconds(2), [&] { return fired.load() == 1; });
  }
  Check(fired.load() == 1, "grace timer fires after delay");

  std::atomic<int> canceled_fired{0};
  const auto t0 = std::chrono::steady_clock::now();
  timer.Arm(std::chrono::milliseconds(5000), [&] { ++canceled_fired; });
  timer.Cancel();
  const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now() - t0)
                              .count();
  Check(elapsed_ms < 500 && canceled_fired.load() == 0,
        "grace timer Cancel() wakes immediately without firing");
}

void TestNativePlatformBehavior() {
  // Invalid inputs fail synchronously with InvalidUrl on every supported platform.
  if (WebAuthSession::IsSupported()) {
    WebAuthSession bad_url("not-a-valid-url", "myapp");
    WebAuthResult r1;
    int calls1 = 0;
    Check(!bad_url.Start([&](const WebAuthResult& r) {
            ++calls1;
            r1 = r;
          }),
          "invalid auth_url returns false");
    Check(calls1 == 1 && r1.status == WebAuthStatus::InvalidUrl,
          "invalid auth_url reports WebAuthStatus::InvalidUrl");

    WebAuthSession bad_scheme("https://example.com/auth", "");
    WebAuthResult r2;
    int calls2 = 0;
    Check(!bad_scheme.Start([&](const WebAuthResult& r) {
            ++calls2;
            r2 = r;
          }),
          "empty callback_scheme without HTTPS target returns false");
    Check(calls2 == 1 && r2.status == WebAuthStatus::InvalidUrl,
          "empty callback_scheme reports WebAuthStatus::InvalidUrl");
  }

#if defined(__APPLE__) && !TARGET_OS_IPHONE
  Check(WebAuthSession::IsSupported(), "macOS WebAuthSession::IsSupported() is true");
  Check(WebAuthSession::IsEphemeralSupported(),
        "macOS WebAuthSession::IsEphemeralSupported() is true");
  // In a headless CTest process without any NSWindow, Start() must fail cleanly
  // with PresentationContextMissing instead of crashing ASWebAuthenticationSession.
  WebAuthSession headless("https://accounts.example.com/oauth/authorize", "myapp");
  WebAuthResult headless_result;
  int headless_calls = 0;
  Check(!headless.Start([&](const WebAuthResult& r) {
          ++headless_calls;
          headless_result = r;
        }),
        "headless macOS Start() without a window returns false");
  Check(headless_calls == 1 &&
            headless_result.status == WebAuthStatus::PresentationContextMissing,
        "headless macOS Start() reports PresentationContextMissing");
#endif
}

}  // namespace

int main() {
  TestIdTypeTagSlot48();
  TestUrlAndCallbackValidation();
  TestLoopbackRedirectParsing();
#ifndef _WIN32
  TestLoopbackServerEndToEnd();
#endif
  TestSessionMutexCancelAndDestructorSafety();
  TestCompletionWhenDispatchRejected();
  TestProtocolHandlerIsolationAndPriorityChains();
  TestCancelableGraceTimer();
  TestNativePlatformBehavior();

  if (g_failures != 0) {
    std::cerr << "web_auth_session_test: " << g_failures << " failure(s)" << std::endl;
    return 1;
  }
  std::cout << "web_auth_session_test: PASS" << std::endl;
  return 0;
}
