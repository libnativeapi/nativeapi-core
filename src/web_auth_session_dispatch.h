#pragma once

// Private platform seam and coordinator for WebAuthSession.
// Not part of API_HEADERS or the public C ABI.

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "platform/shared/web_auth_session_utils.h"
#include "web_auth_session.h"

namespace nativeapi::detail {

struct WebAuthStartRequest {
  uint64_t session_id = 0;
  std::string auth_url;
  std::string callback_scheme;
  std::string callback_https_host;
  std::string callback_https_path;
  WebAuthCallbackTarget callback_target;
  bool prefers_ephemeral = false;
  std::shared_ptr<Window> parent_window;
};

// Represents one active authentication attempt managed by WebAuthCoordinator.
// Guarantees that the user callback runs at most once, releases global mutual
// exclusion immediately upon settlement, and tears down platform state safely.
class WebAuthActiveRun : public std::enable_shared_from_this<WebAuthActiveRun> {
 public:
  WebAuthActiveRun(uint64_t id,
                   std::function<void(const WebAuthResult&)> callback,
                   std::function<void()> on_settled_internal);

  uint64_t Id() const { return id_; }
  bool IsSettled() const { return settled_.load(std::memory_order_acquire); }

  void SetPlatformCancel(std::function<void()> cancel_fn);

  // Settles the run exactly once with `result` and delivers the user callback
  // (on the main thread when dispatch is available and `deliver_async` is true,
  // or immediately when `deliver_async` is false or already on main thread).
  bool Complete(WebAuthResult result, bool invoke_platform_cancel = false,
                bool prefer_async_delivery = true);

 private:
  uint64_t id_;
  std::atomic<bool> settled_{false};
  std::mutex mutex_;
  std::function<void(const WebAuthResult&)> callback_;
  std::function<void()> on_settled_internal_;
  std::function<void()> platform_cancel_;
};

// Narrow per-platform seam implemented once by each platform file.
namespace web_auth_platform {
bool IsSupported();
bool IsEphemeralSupported();

// Starts the native browser authentication flow for `run`.
// - If startup fails synchronously (e.g. missing presentation anchor or
//   unavailable browser), sets `sync_failure_result` and returns false (leaving
//   WebAuthSession::Start to settle the run once with that result).
// - If startup succeeds asynchronously, attaches a cancellation hook via
//   `run->SetPlatformCancel(...)` (if needed) and returns true. Later, when
//   authentication finishes or is canceled by the user, the platform calls
//   `run->Complete(...)`.
bool Start(const WebAuthStartRequest& request,
           std::shared_ptr<WebAuthActiveRun> run,
           WebAuthResult& sync_failure_result);
}  // namespace web_auth_platform

// Optional test backend override so host unit tests can deterministically
// exercise mutual exclusion, cancellation, destructor teardown, and callback
// isolation without opening a real browser window.
struct WebAuthPlatformOverride {
  std::function<bool()> is_supported;
  std::function<bool()> is_ephemeral_supported;
  std::function<bool(const WebAuthStartRequest&, std::shared_ptr<WebAuthActiveRun>, WebAuthResult&)>
      start;
};

void SetWebAuthPlatformOverrideForTesting(const WebAuthPlatformOverride* override_ops);

}  // namespace nativeapi::detail
