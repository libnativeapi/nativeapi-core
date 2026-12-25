#include "../../web_auth_session_dispatch.h"

namespace nativeapi::detail::web_auth_platform {

bool IsSupported() {
  return false;
}

bool IsEphemeralSupported() {
  return false;
}

bool Start(const WebAuthStartRequest&,
           std::shared_ptr<WebAuthActiveRun>,
           WebAuthResult& sync_failure_result) {
  sync_failure_result.status = WebAuthStatus::BrowserUnavailable;
  sync_failure_result.error_message = "WebAuthSession is not supported on WASI.";
  return false;
}

}  // namespace nativeapi::detail::web_auth_platform
