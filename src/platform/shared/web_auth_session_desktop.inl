// Shared Windows & Linux WebAuthSession implementation:
// - RFC 8252 desktop loopback mode when callback_scheme == "http" and auth_url
//   contains a redirect_uri targeting http://127.0.0.1:<port>/...,
//   http://localhost:<port>/..., or http://[::1]:<port>/...: starts a one-shot
//   local loopback HTTP server, launches the system browser via
//   UrlOpener::OpenAsync, captures the redirect request, returns an HTML
//   close-hint page, and settles WebAuthStatus::Completed.
// - Custom scheme / HTTPS interceptor mode: mounts a one-shot priority
//   ProtocolHandlerDispatch::AddUrlInterceptor ahead of ProtocolHandler listeners,
//   launches the system browser via UrlOpener::OpenAsync, and supports active
//   cancellation via Cancel() or destruction.

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#include "../../foundation/log.h"
#include "../../protocol_handler.h"
#include "../../protocol_handler_dispatch.h"
#include "../../url_opener.h"
#include "../../web_auth_session_dispatch.h"
#include "web_auth_loopback.h"
#include "web_auth_session_utils.h"

namespace nativeapi::detail::web_auth_platform {
namespace {

struct DesktopSessionState {
  std::unique_ptr<WebAuthLoopbackServer> loopback_server;
  uint64_t protocol_interceptor_token = 0;
  std::atomic<bool> cleaned{false};

  void Cleanup() {
    if (cleaned.exchange(true, std::memory_order_acq_rel)) {
      return;
    }
    if (protocol_interceptor_token != 0) {
      ProtocolHandlerDispatch::RemoveUrlInterceptor(protocol_interceptor_token);
      protocol_interceptor_token = 0;
    }
    if (loopback_server) {
      loopback_server->Stop();
    }
  }

  ~DesktopSessionState() { Cleanup(); }
};

}  // namespace

bool IsSupported() {
  return UrlOpener::GetInstance().IsSupported();
}

bool IsEphemeralSupported() {
  return false;
}

bool Start(const WebAuthStartRequest& request,
           std::shared_ptr<WebAuthActiveRun> run,
           WebAuthResult& sync_failure_result) {
  if (!UrlOpener::GetInstance().IsSupported()) {
    sync_failure_result.status = WebAuthStatus::BrowserUnavailable;
    sync_failure_result.error_message = "System browser URL opener is unavailable.";
    return false;
  }

  auto state = std::make_shared<DesktopSessionState>();

  std::optional<WebAuthLoopbackTarget> loopback;
  if (!request.callback_target.UseHttpsTarget()) {
    loopback = ParseLoopbackRedirectUri(request.auth_url, request.callback_target.custom_scheme);
  }

  if (loopback) {
    state->loopback_server = std::make_unique<WebAuthLoopbackServer>();
    std::string bind_error;
    const bool bound = state->loopback_server->Start(
        *loopback,
        [state, run](const std::string& callback_url) {
          WebAuthResult result;
          result.status = WebAuthStatus::Completed;
          result.callback_url = callback_url;
          // Stop is called cleanly when DesktopSessionState releases; do not join
          // self from the loopback worker thread inside Complete().
          run->Complete(std::move(result), /*invoke_platform_cancel=*/false,
                        /*prefer_async_delivery=*/true);
        },
        bind_error);
    if (!bound) {
      sync_failure_result.status = WebAuthStatus::Failed;
      sync_failure_result.error_message = std::move(bind_error);
      return false;
    }
  } else {
    // Ensure native protocol capture is active on platforms that support it
    // (e.g. Windows WM_COPYDATA receiver) before launching the browser.
    if (ProtocolHandler::IsSupported()) {
      (void)ProtocolHandler::GetInstance();
    }
    const WebAuthCallbackTarget target = request.callback_target;
    state->protocol_interceptor_token = ProtocolHandlerDispatch::AddUrlInterceptor(
        [state, run, target](const std::string& url, bool) -> bool {
          if (run->IsSettled()) {
            return false;
          }
          const std::string trimmed = TrimUri(url);
          if (!MatchesWebAuthCallback(trimmed, target)) {
            return false;
          }
          state->Cleanup();
          WebAuthResult result;
          result.status = WebAuthStatus::Completed;
          result.callback_url = trimmed;
          run->Complete(std::move(result), /*invoke_platform_cancel=*/false,
                        /*prefer_async_delivery=*/true);
          return true;
        });
  }

  run->SetPlatformCancel([state]() { state->Cleanup(); });

  UrlOpener::GetInstance().OpenAsync(
      request.auth_url, [state, run](const UrlOpenResult& open_result) {
        if (open_result.success || run->IsSettled()) {
          return;
        }
        NATIVEAPI_LOG_WARN("WebAuthSession",
                           "System browser launch failed: " << open_result.error_message);
        state->Cleanup();
        WebAuthResult failed;
        failed.status = (open_result.error_code == UrlOpenErrorCode::kUnsupportedPlatform)
                            ? WebAuthStatus::BrowserUnavailable
                            : WebAuthStatus::Failed;
        failed.error_message = open_result.error_message.empty()
                                   ? "Failed to launch system browser for authentication."
                                   : open_result.error_message;
        run->Complete(std::move(failed), /*invoke_platform_cancel=*/false,
                      /*prefer_async_delivery=*/true);
      });

  return true;
}

}  // namespace nativeapi::detail::web_auth_platform
