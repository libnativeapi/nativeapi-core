#pragma once

// Private platform/host protocol; not part of API_HEADERS or the umbrella.
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace nativeapi::detail {

// The narrow platform seam of ProtocolHandler, defined once per platform.
namespace protocol_platform {
// Whether this process can receive URLs now (Android/iOS: a host has attached).
bool IsSupported();
// Called once, from the ProtocolHandler constructor, on the thread that first
// asked for the instance. Starts whatever native capture the platform has.
void StartCapture();
// scheme is already validated and lower-cased.
bool Register(const std::string& scheme);
// A launch URL the platform can read at any time (the Windows command line).
std::optional<std::string> ReadLaunchUrl();
}  // namespace protocol_platform

class ProtocolHandlerDispatch {
 public:
  // Any thread. A launch URL becomes the initial URL when none was recorded and
  // no other URL arrived first; everything else is emitted or queued.
  static void Deliver(const std::string& url, bool is_launch);
  // Delivers an inbound URL captured by a mobile platform runtime seam
  // (android_runtime / ios_runtime / ohos_runtime), deduplicating against
  // external host bridge forwarding of the same launch or warm link.
  static void DeliverFromRuntime(const std::string& url, bool is_launch);
  // Delivers an inbound URL forwarded by an external host bridge
  // (nativeapi_protocol_handler_host_deliver / ProtocolHandlerBridge),
  // deduplicating against runtime seam capture of the same link.
  static void DeliverFromHostBridge(const std::string& url, bool is_launch);
  // Resets the cross-source inbound link deduplicator (primarily for unit tests).
  static void ResetInboundDeduplicator();
  // Mobile hosts (Android/iOS/OpenHarmony) mark the process as able to receive URLs.
  static void MarkHostAttached();
  static bool IsHostAttached();

  // Priority inbound URL interceptor (used by WebAuthSession so OAuth callback
  // redirects are consumed before polluting ProtocolHandler listeners or initial URL).
  using UrlInterceptor = std::function<bool(const std::string& url, bool is_launch)>;
  static uint64_t AddUrlInterceptor(UrlInterceptor interceptor);
  static void RemoveUrlInterceptor(uint64_t token);
};

}  // namespace nativeapi::detail

#if _WIN32
#define NATIVEAPI_HOST_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#define NATIVEAPI_HOST_EXPORT __attribute__((visibility("default")))
#else
#define NATIVEAPI_HOST_EXPORT
#endif

// Host bridge for hosts that cannot link core but load its shared library, i.e.
// the leanflutter protocol_handler Flutter plugin (dlsym on Apple, JNI on Android).
// The names and signatures are a stable contract; see specs/protocol-handler.md.
extern "C" {
// Creates the handler (starting native capture) and marks the host attached.
NATIVEAPI_HOST_EXPORT void nativeapi_protocol_handler_host_attach(void);
// url is UTF-8; is_launch is non-zero for the URL that launched the process.
NATIVEAPI_HOST_EXPORT void nativeapi_protocol_handler_host_deliver(const char* url, int is_launch);
}
