// Shared unsupported-platform HttpClient backend: every request reports
// HttpErrorCode::Unsupported. Used on Android, OpenHarmony, WASI and on Linux
// builds where libcurl was not found.
#include "../../../http_client_internal.h"

namespace nativeapi {
namespace detail {

bool HttpBackendSupported() {
  return false;
}

HttpResponse PerformHttp(const HttpRequestSpec&, const HttpCancelCheck&, const HttpProgressCallback&) {
  HttpResponse response;
  response.error = HttpErrorCode::Unsupported;
  response.error_message = "no HTTP backend on this platform";
  return response;
}

}  // namespace detail
}  // namespace nativeapi
