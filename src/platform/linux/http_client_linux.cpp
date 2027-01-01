// HttpClient backend on Linux: libcurl when CMake found it through pkg-config
// (NATIVEAPI_LINUX_HAVE_CURL), the shared unsupported stub otherwise.
#ifdef NATIVEAPI_LINUX_HAVE_CURL

#include <curl/curl.h>

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "../../http_client_internal.h"

namespace nativeapi::detail {

namespace {

std::string LowerAscii(const std::string& value) {
  std::string result = value;
  std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c) {
    return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
  });
  return result;
}

std::string Trim(const std::string& value) {
  const auto begin = value.find_first_not_of(" \t\r\n");
  if (begin == std::string::npos)
    return std::string();
  const auto end = value.find_last_not_of(" \t\r\n");
  return value.substr(begin, end - begin + 1);
}

void Fail(HttpResponse& response, HttpErrorCode error, const std::string& message) {
  response.error = error;
  response.error_message = message;
}

// Per-transfer context handed to libcurl through CURLOPT_PRIVATE.
struct TransferContext {
  const HttpRequestSpec* spec = nullptr;
  const HttpCancelCheck* cancelled = nullptr;
  const HttpProgressCallback* on_progress = nullptr;
  HttpResponse* response = nullptr;
  std::vector<uint8_t> body;
  int64_t received = 0;
  bool user_cancelled = false;
  bool too_large = false;
  bool io_error = false;
};

// Each redirect hop appends its own headers; a new status line starts a new
// set, so only the final response's headers are reported.
size_t OnHeader(char* data, size_t size, size_t count, void* user_data) {
  auto* context = static_cast<TransferContext*>(user_data);
  const size_t length = size * count;
  const std::string line(data, length);
  if (line.rfind("HTTP/", 0) == 0) {
    context->response->headers.clear();
    return length;
  }
  const size_t colon = line.find(':');
  if (colon == std::string::npos)
    return length;
  context->response->headers[LowerAscii(Trim(line.substr(0, colon)))] = Trim(line.substr(colon + 1));
  return length;
}

size_t OnBody(char* data, size_t size, size_t count, void* user_data) {
  auto* context = static_cast<TransferContext*>(user_data);
  const size_t length = size * count;
  if (context->cancelled && (*context->cancelled)()) {
    context->user_cancelled = true;
    return 0;  // aborts the transfer with CURLE_WRITE_ERROR
  }
  if (context->spec->max_response_bytes > 0 &&
      context->received + static_cast<int64_t>(length) > context->spec->max_response_bytes) {
    context->too_large = true;
    return 0;
  }
  const auto* bytes = reinterpret_cast<const uint8_t*>(data);
  context->body.insert(context->body.end(), bytes, bytes + length);
  context->received += static_cast<int64_t>(length);
  return length;
}

int OnProgress(void* user_data, curl_off_t download_total, curl_off_t download_now, curl_off_t, curl_off_t) {
  auto* context = static_cast<TransferContext*>(user_data);
  if (context->cancelled && (*context->cancelled)()) {
    context->user_cancelled = true;
    return 1;  // aborts the transfer with CURLE_ABORTED_BY_CALLBACK
  }
  if (context->spec->max_response_bytes > 0 && download_total > context->spec->max_response_bytes) {
    context->too_large = true;
    return 1;
  }
  if (context->spec->method == HttpMethod::Get && context->on_progress && download_now > 0) {
    const int64_t total = download_total > 0 ? static_cast<int64_t>(download_total) : -1;
    (*context->on_progress)(static_cast<int64_t>(download_now), total);
  }
  return 0;
}

int64_t ContentRangeTotal(const std::string& value) {
  const size_t slash = value.rfind('/');
  if (slash == std::string::npos)
    return -1;
  const std::string total = Trim(value.substr(slash + 1));
  if (total.empty() || total == "*")
    return -1;
  try {
    return std::stoll(total);
  } catch (...) {
    return -1;
  }
}

}  // namespace

bool HttpBackendSupported() {
  return true;
}

HttpResponse PerformHttp(const HttpRequestSpec& spec,
                         const HttpCancelCheck& cancelled,
                         const HttpProgressCallback& on_progress) {
  HttpResponse response;
  if (cancelled()) {
    Fail(response, HttpErrorCode::Cancelled, "request cancelled");
    return response;
  }

  // curl_global_init() is not thread-safe; serialize the first request.
  static std::once_flag curl_once;
  std::call_once(curl_once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
  CURL* curl = curl_easy_init();
  if (!curl) {
    Fail(response, HttpErrorCode::ConnectionFailed, "curl_easy_init failed");
    return response;
  }

  TransferContext context;
  context.spec = &spec;
  context.cancelled = &cancelled;
  context.on_progress = &on_progress;
  context.response = &response;

  curl_easy_setopt(curl, CURLOPT_URL, spec.url.c_str());
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &context);
  curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, &OnProgress);
  curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, &OnHeader);
  curl_easy_setopt(curl, CURLOPT_HEADERDATA, &context);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &OnBody);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &context);
  curl_easy_setopt(curl, CURLOPT_USERAGENT, "nativeapi-HttpClient/1.0");
  curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
  // Restrict both the first hop and redirect hops to HTTP(S).
#ifdef CURLOPT_PROTOCOLS_STR
  curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
  curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
#else
  curl_easy_setopt(curl, CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTP | CURLPROTO_HTTPS));
  curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, static_cast<long>(CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif
  if (spec.timeout_ms > 0)
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(spec.timeout_ms));
  if (spec.method == HttpMethod::Head)
    curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);

  struct curl_slist* headers = nullptr;
  for (const auto& header : spec.headers) {
    if (LowerAscii(header.first) == "range")
      continue;
    headers = curl_slist_append(headers, (header.first + ": " + header.second).c_str());
  }
  if (spec.range_start >= 0) {
    std::string range = std::to_string(spec.range_start) + "-";
    if (spec.range_end >= 0)
      range += std::to_string(spec.range_end);
    curl_easy_setopt(curl, CURLOPT_RANGE, range.c_str());
  }
  if (headers)
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

  const CURLcode code = curl_easy_perform(curl);

  long status = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
  response.status_code = static_cast<int64_t>(status);
#ifdef CURLINFO_CONTENT_LENGTH_DOWNLOAD_T
  curl_off_t content_length = -1;
  if (curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &content_length) == CURLE_OK &&
      content_length >= 0)
#else
  double content_length = -1.0;
  if (curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD, &content_length) == CURLE_OK &&
      content_length >= 0.0)
#endif
    response.content_length = static_cast<int64_t>(content_length);
  const auto range_header = response.headers.find("content-range");
  if (range_header != response.headers.end()) {
    const int64_t total = ContentRangeTotal(range_header->second);
    if (total >= 0)
      response.content_length = total;
  }
  response.body = std::move(context.body);
  response.bytes_received = context.received;

  if (context.user_cancelled) {
    Fail(response, HttpErrorCode::Cancelled, "request cancelled");
  } else if (context.too_large) {
    Fail(response, HttpErrorCode::ResponseTooLarge, "response exceeds max_response_bytes");
  } else if (code != CURLE_OK) {
    const std::string message = curl_easy_strerror(code);
    switch (code) {
      case CURLE_OPERATION_TIMEDOUT:
        Fail(response, HttpErrorCode::Timeout, message);
        break;
      case CURLE_UNSUPPORTED_PROTOCOL:
      case CURLE_URL_MALFORMAT:
        Fail(response, HttpErrorCode::InvalidUrl, message);
        break;
      case CURLE_COULDNT_RESOLVE_HOST:
      case CURLE_COULDNT_CONNECT:
      case CURLE_SSL_CONNECT_ERROR:
      case CURLE_PEER_FAILED_VERIFICATION:
        Fail(response, HttpErrorCode::ConnectionFailed, message);
        break;
      default:
        Fail(response, status == 0 ? HttpErrorCode::ConnectionFailed : HttpErrorCode::IoError, message);
        break;
    }
  }

  if (headers)
    curl_slist_free_all(headers);
  curl_easy_cleanup(curl);
  return response;
}

}  // namespace nativeapi::detail

#else  // !NATIVEAPI_LINUX_HAVE_CURL

#include "../shared/stubs/http_client_stub.inl"

#endif  // NATIVEAPI_LINUX_HAVE_CURL
