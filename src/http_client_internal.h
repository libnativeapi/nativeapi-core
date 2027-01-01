#pragma once
#include "http_client.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>

namespace nativeapi::detail {

// Everything the backend needs for one request; the public object never
// crosses the worker boundary.
struct HttpRequestSpec {
  std::string url;
  HttpMethod method = HttpMethod::Get;
  std::map<std::string, std::string> headers;
  int64_t range_start = -1;
  int64_t range_end = -1;
  int64_t timeout_ms = 0;
  int64_t max_response_bytes = 0;
};

// Polled by the backend between blocking steps; true means abandon the
// transfer and report HttpErrorCode::Cancelled.
using HttpCancelCheck = std::function<bool()>;
// Called on the worker thread with the bytes received so far and the total
// when known (-1 otherwise).
using HttpProgressCallback = std::function<void(int64_t bytes_received, int64_t content_length)>;

// Whether a backend is compiled in. Never changes at runtime.
bool HttpBackendSupported();

// Runs on a worker thread and blocks until the response is complete, the
// deadline passes, the size limit is exceeded, or `cancelled` returns true.
// Must not throw; failures are reported through HttpResponse::error.
HttpResponse PerformHttp(const HttpRequestSpec& spec,
                         const HttpCancelCheck& cancelled,
                         const HttpProgressCallback& on_progress);

}  // namespace nativeapi::detail
