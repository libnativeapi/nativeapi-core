#include <cstdlib>
#include <functional>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../src/foundation/dispatcher.h"
#include "../src/platform/shared/protocol_link_utils.h"
#include "../src/protocol_handler.h"
#include "../src/protocol_handler_dispatch.h"

// Exercises the shared ProtocolHandler state through the host bridge that the
// Flutter plugin uses: launch URL capture, late launch URLs, the bounded queue
// for URLs that arrive without a listener, and scheme validation. Native URL
// sources (Apple events, intents, WM_COPYDATA) are verified in the example apps.

namespace {

std::mutex mutex;
std::vector<std::function<void()>> queued;

void Drain() {
  for (;;) {
    std::vector<std::function<void()>> batch;
    {
      std::lock_guard<std::mutex> lock(mutex);
      batch.swap(queued);
    }
    if (batch.empty())
      return;
    for (auto& fn : batch)
      fn();
  }
}

void Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << std::endl;
    std::exit(1);
  }
}

void TestUriValidationAndSchemeClassification() {
  using namespace nativeapi::detail;

  // Custom schemes and associated-domain HTTPS links.
  Check(IsValidInboundUri("myapp://detail?id=1"), "custom scheme deep link is valid");
  Check(IsValidInboundUri("https://app.example.com/invite/42"), "HTTPS App/Universal Link is valid");
  Check(IsValidInboundUri("HTTP://EXAMPLE.COM/path"), "uppercase HTTP scheme is valid");
  Check(IsValidInboundUri("  myapp://trimmed  "), "whitespace-trimmed URI is valid");
  Check(IsValidInboundUri("mailto:hello@example.com"), "mailto URI is valid");
  Check(IsValidInboundUri("tel:+15551234567"), "tel URI is valid");

  Check(ExtractUriScheme("MyApp+Test.1-2://open").value_or("") == "myapp+test.1-2",
        "RFC 3986 scheme is normalized to lowercase");
  Check(!IsValidInboundUri(""), "empty URI rejected");
  Check(!IsValidInboundUri("   "), "whitespace-only URI rejected");
  Check(!IsValidInboundUri("/local/path"), "bare path rejected");
  Check(!IsValidInboundUri("123://invalid"), "scheme starting with digit rejected");
  Check(!IsValidInboundUri("my app://invalid"), "scheme with space rejected");
  Check(!IsValidInboundUri("myapp:"), "scheme without scheme-specific part rejected");
  Check(!IsValidInboundUri("myapp://bad\nnewline"), "URI with control char rejected");

  // Non-authority system schemes (used by OHOS UrlOpener startAbility fallback).
  Check(IsNonAuthoritySystemScheme("mailto"), "mailto is non-authority system scheme");
  Check(IsNonAuthoritySystemScheme("tel"), "tel is non-authority system scheme");
  Check(IsNonAuthoritySystemScheme("sms"), "sms is non-authority system scheme");
  Check(!IsNonAuthoritySystemScheme("https"), "https is not non-authority scheme");
  Check(!IsNonAuthoritySystemScheme("http"), "http is not non-authority scheme");
  Check(!IsNonAuthoritySystemScheme("myapp"), "custom scheme is not non-authority scheme");
}

void TestInboundLinkDeduplicator() {
  using namespace nativeapi::detail;
  InboundLinkDeduplicator dedup(/*dedup_window_ms=*/500);

  // Cold launch: Runtime delivers first, HostBridge delivers same launch URL later -> suppressed.
  Check(dedup.ShouldDeliver(InboundLinkSource::Runtime, "myapp://detail?id=1", true, 100),
        "first launch link from runtime delivered");
  Check(!dedup.ShouldDeliver(InboundLinkSource::HostBridge, "myapp://detail?id=1", true, 5000),
        "duplicate launch link from host bridge suppressed regardless of delay");

  // Cold launch HTTPS App Link / Universal Link: HostBridge first, Runtime second -> suppressed.
  Check(dedup.ShouldDeliver(InboundLinkSource::HostBridge, "https://app.example.com/invite/42",
                            true, 200),
        "first HTTPS launch link from host bridge delivered");
  Check(!dedup.ShouldDeliver(InboundLinkSource::Runtime, "https://app.example.com/invite/42",
                             true, 250),
        "duplicate HTTPS launch link from runtime suppressed");

  // Warm link: cross-source duplicate within 500ms suppressed, pair consumed.
  Check(dedup.ShouldDeliver(InboundLinkSource::Runtime, "https://app.example.com/invite/42",
                            false, 1000),
        "warm HTTPS link from runtime delivered");
  Check(!dedup.ShouldDeliver(InboundLinkSource::HostBridge, "https://app.example.com/invite/42",
                             false, 1020),
        "warm HTTPS link duplicate from bridge within window suppressed");

  // Warm link: after dedup window expires, same URL is delivered again.
  Check(dedup.ShouldDeliver(InboundLinkSource::Runtime, "https://app.example.com/invite/42",
                            false, 1600),
        "warm HTTPS link after window delivered");
  Check(!dedup.ShouldDeliver(InboundLinkSource::HostBridge, "https://app.example.com/invite/42",
                             false, 1610),
        "second warm HTTPS link duplicate from bridge suppressed");

  // Single-source rapid repeat clicks must NOT be suppressed.
  Check(dedup.ShouldDeliver(InboundLinkSource::Runtime, "myapp://repeat", false, 2000),
        "first single-source warm click delivered");
  Check(dedup.ShouldDeliver(InboundLinkSource::Runtime, "myapp://repeat", false, 2050),
        "second rapid single-source warm click still delivered");
  Check(dedup.ShouldDeliver(InboundLinkSource::HostBridge, "myapp://bridge-only", false, 2100),
        "first bridge-only warm click delivered");
  Check(dedup.ShouldDeliver(InboundLinkSource::HostBridge, "myapp://bridge-only", false, 2150),
        "second rapid bridge-only warm click still delivered");

  // Empty URL rejected.
  Check(!dedup.ShouldDeliver(InboundLinkSource::Runtime, "", false, 2200),
        "empty warm URL rejected");
  Check(!dedup.ShouldDeliver(InboundLinkSource::Runtime, "", true, 2200),
        "empty launch URL rejected");
}

}  // namespace

int main() {
  using namespace nativeapi;
  TestUriValidationAndSchemeClassification();
  TestInboundLinkDeduplicator();
  detail::ProtocolHandlerDispatch::ResetInboundDeduplicator();

  const auto ui = std::this_thread::get_id();
  SetMainThreadDispatcher(
      [](std::function<void()> fn) {
        std::lock_guard<std::mutex> lock(mutex);
        queued.push_back(std::move(fn));
        return true;
      },
      [ui] { return std::this_thread::get_id() == ui; });

  auto& handler = ProtocolHandler::GetInstance();
  std::vector<std::string> received;
  auto listen = [&] {
    return handler.AddListener<ProtocolUrlReceivedEvent>(
        [&](const ProtocolUrlReceivedEvent& event) { received.push_back(event.GetUrl()); });
  };

  Check(!handler.GetInitialUrl(), "a test run has no launch URL");

  // The launch URL arrives after the answer above: it becomes the initial URL
  // and is queued as an event as well.
  nativeapi_protocol_handler_host_deliver("app://launch", 1);
  Check(handler.GetInitialUrl().value_or("") == "app://launch", "late launch URL is kept");

  // A second launch-flagged URL is an ordinary received URL.
  nativeapi_protocol_handler_host_deliver("app://second", 1);
  Check(handler.GetInitialUrl().value_or("") == "app://launch", "initial URL is set once");
  nativeapi_protocol_handler_host_deliver(nullptr, 0);
  nativeapi_protocol_handler_host_deliver("", 0);

  // 2 queued so far; 40 more overflow the 32-entry queue.
  for (int i = 0; i < 40; ++i)
    nativeapi_protocol_handler_host_deliver(("app://n/" + std::to_string(i)).c_str(), 0);
  Drain();
  Check(received.empty(), "nothing is emitted without a listener");

  auto id = listen();
  Drain();
  Check(received.size() == 32, "the first listener gets the 32 newest queued URLs");
  Check(received.front() == "app://n/8" && received.back() == "app://n/39",
        "queued URLs keep their order and drop the oldest");

  received.clear();
  nativeapi_protocol_handler_host_deliver("app://live", 0);
  Check(received.empty(), "events are emitted asynchronously");
  Drain();
  Check(received.size() == 1 && received[0] == "app://live", "a listener receives live URLs");

  // Cross-source deduplication through ProtocolHandlerDispatch (Android/iOS/OHOS
  // runtime seam + external host bridge forwarding the exact same HTTPS App Link).
  received.clear();
  detail::ProtocolHandlerDispatch::DeliverFromRuntime("https://app.example.com/invite/42", false);
  detail::ProtocolHandlerDispatch::DeliverFromHostBridge("https://app.example.com/invite/42",
                                                         false);
  Drain();
  Check(received.size() == 1 && received[0] == "https://app.example.com/invite/42",
        "HTTPS App/Universal Link delivered once when both runtime and bridge forward it");

  // Duplicate launch URL from runtime matching the already-captured initial URL is ignored.
  received.clear();
  detail::ProtocolHandlerDispatch::DeliverFromRuntime("app://launch", true);
  Drain();
  Check(received.empty(), "duplicate launch URL from runtime is deduplicated");

  received.clear();
  Check(handler.RemoveListener(id), "listener removal");
  nativeapi_protocol_handler_host_deliver("app://later", 0);
  Drain();
  Check(received.empty(), "a removed listener is not called");
  id = listen();
  Drain();
  Check(received.size() == 1 && received[0] == "app://later",
        "URLs received between listeners are delivered to the next one");
  handler.RemoveListener(id);

  for (const char* scheme : {"", "1app", "my app", "app:", "-app", "app/x"})
    Check(!handler.Register(scheme), "invalid schemes are rejected");

  Drain();
  SetMainThreadDispatcher(nullptr, nullptr);
  std::cout << "protocol_handler_test: PASS" << std::endl;
  return 0;
}
