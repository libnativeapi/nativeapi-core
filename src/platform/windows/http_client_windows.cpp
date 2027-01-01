// clang-format off
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
// clang-format on

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "../../http_client_internal.h"
#include "string_utils_windows.h"

namespace nativeapi::detail {

namespace {

constexpr DWORD kReceiveTimeoutMs = 2000;

struct InternetHandle {
  HINTERNET handle = nullptr;
  explicit InternetHandle(HINTERNET h) : handle(h) {}
  ~InternetHandle() {
    if (handle)
      WinHttpCloseHandle(handle);
  }
  InternetHandle(const InternetHandle&) = delete;
  InternetHandle& operator=(const InternetHandle&) = delete;
};

bool IsTimeoutError() {
  return GetLastError() == ERROR_WINHTTP_TIMEOUT;
}

// Keeps whatever status arrived; the Windows backend reads the body only after
// the headers, so a failed transfer reports the bytes read so far.
void Fail(HttpResponse& response, HttpErrorCode error, const std::string& message) {
  response.error = error;
  response.error_message = message;
}

std::string LowerAscii(const std::string& value) {
  std::string result = value;
  std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c) {
    return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
  });
  return result;
}

// Parses "bytes start-end/total" or "bytes */total"; returns -1 when absent.
int64_t ContentRangeTotal(const std::wstring& value) {
  const size_t slash = value.find(L'/');
  if (slash == std::wstring::npos)
    return -1;
  const std::wstring total = value.substr(slash + 1);
  if (total.empty() || total == L"*")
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

  const std::wstring wide_url = StringToWString(spec.url);
  URL_COMPONENTS components{};
  components.dwStructSize = sizeof(components);
  components.dwSchemeLength = static_cast<DWORD>(-1);
  components.dwHostNameLength = static_cast<DWORD>(-1);
  components.dwUrlPathLength = static_cast<DWORD>(-1);
  components.dwExtraInfoLength = static_cast<DWORD>(-1);
  if (!WinHttpCrackUrl(wide_url.c_str(), static_cast<DWORD>(wide_url.size()), 0, &components) ||
      components.dwHostNameLength == 0) {
    Fail(response, HttpErrorCode::InvalidUrl, "malformed URL");
    return response;
  }
  const std::wstring scheme(components.lpszScheme, components.dwSchemeLength);
  if (scheme != L"http" && scheme != L"https") {
    Fail(response, HttpErrorCode::InvalidUrl, "only http: and https: URLs are supported");
    return response;
  }
  const bool secure = scheme == L"https";
  const std::wstring host(components.lpszHostName, components.dwHostNameLength);
  std::wstring path(components.lpszUrlPath ? components.lpszUrlPath : L"", components.dwUrlPathLength);
  if (components.dwExtraInfoLength > 0)
    path.append(components.lpszExtraInfo, components.dwExtraInfoLength);
  if (path.empty())
    path = L"/";

  const auto deadline = spec.timeout_ms > 0
                            ? std::chrono::steady_clock::now() + std::chrono::milliseconds(spec.timeout_ms)
                            : std::chrono::steady_clock::time_point::max();
  auto remaining_ms = [&deadline]() -> int {
    if (deadline == std::chrono::steady_clock::time_point::max())
      return 60000;
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
    return static_cast<int>(std::max<int64_t>(0, std::min<int64_t>(left, 60000)));
  };

  InternetHandle session(WinHttpOpen(L"nativeapi-HttpClient/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
  if (!session.handle) {
    Fail(response, HttpErrorCode::ConnectionFailed, "WinHttpOpen failed");
    return response;
  }
  const int connect_budget = remaining_ms();
  WinHttpSetTimeouts(session.handle, connect_budget, connect_budget, connect_budget,
                     static_cast<int>(kReceiveTimeoutMs));

  InternetHandle connect(WinHttpConnect(session.handle, host.c_str(), components.nPort, 0));
  if (!connect.handle) {
    Fail(response, HttpErrorCode::ConnectionFailed, "WinHttpConnect failed");
    return response;
  }

  InternetHandle request(WinHttpOpenRequest(connect.handle, spec.method == HttpMethod::Head ? L"HEAD" : L"GET",
                                            path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0));
  if (!request.handle) {
    Fail(response, HttpErrorCode::ConnectionFailed, "WinHttpOpenRequest failed");
    return response;
  }

  for (const auto& header : spec.headers) {
    if (LowerAscii(header.first) == "range")
      continue;
    const std::wstring line = StringToWString(header.first + ": " + header.second + "\r\n");
    WinHttpAddRequestHeaders(request.handle, line.c_str(), static_cast<DWORD>(-1),
                             WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
  }
  if (spec.range_start >= 0) {
    std::string range = "Range: bytes=" + std::to_string(spec.range_start) + "-";
    if (spec.range_end >= 0)
      range += std::to_string(spec.range_end);
    const std::wstring line = StringToWString(range + "\r\n");
    WinHttpAddRequestHeaders(request.handle, line.c_str(), static_cast<DWORD>(-1),
                             WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
  }

  if (!WinHttpSendRequest(request.handle, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
                          0) ||
      !WinHttpReceiveResponse(request.handle, nullptr)) {
    Fail(response, IsTimeoutError() ? HttpErrorCode::Timeout : HttpErrorCode::ConnectionFailed,
         "connection failed");
    return response;
  }

  DWORD status = 0;
  DWORD status_size = sizeof(status);
  if (WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size, WINHTTP_HEADER_NAME_BY_INDEX)) {
    response.status_code = static_cast<int64_t>(status);
  }

  // WINHTTP_QUERY_CUSTOM is reserved for internal use and fails with
  // ERROR_INVALID_PARAMETER on current Windows versions, so the raw header block
  // is queried instead and split into name/value pairs.
  const auto query_string = [&request](DWORD query) -> std::wstring {
    std::wstring buffer(256, L'\0');
    for (;;) {
      DWORD length = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
      if (WinHttpQueryHeaders(request.handle, query, WINHTTP_HEADER_NAME_BY_INDEX, &buffer[0], &length,
                              WINHTTP_NO_HEADER_INDEX)) {
        // The length counts bytes and may or may not include the terminator.
        buffer.resize((std::min)(static_cast<size_t>(length / sizeof(wchar_t)), buffer.size()));
        const size_t terminator = buffer.find(L'\0');
        if (terminator != std::wstring::npos)
          buffer.resize(terminator);
        return buffer;
      }
      if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || length <= buffer.size() * sizeof(wchar_t))
        return std::wstring();
      buffer.resize(length / sizeof(wchar_t) + 1);
    }
  };

  // The raw block is "HTTP/1.1 200 OK\r\nName: value\r\n...\r\n\r\n".
  std::wstring raw_headers = query_string(WINHTTP_QUERY_RAW_HEADERS_CRLF);
  for (;;) {
    size_t line_end = raw_headers.find(L"\r\n");
    if (line_end == std::wstring::npos)
      break;
    const std::wstring line = raw_headers.substr(0, line_end);
    raw_headers.erase(0, line_end + 2);
    const size_t colon = line.find(L':');
    if (colon == std::wstring::npos || colon == 0)
      continue;  // The status line carries no header.
    const std::wstring name = line.substr(0, colon);
    size_t value_begin = colon + 1;
    while (value_begin < line.size() && (line[value_begin] == L' ' || line[value_begin] == L'\t'))
      value_begin++;
    const std::string key = LowerAscii(WideToUtf8(name));
    const std::string value = WideToUtf8(line.substr(value_begin));
    auto existing = response.headers.find(key);
    if (existing == response.headers.end())
      response.headers[key] = value;
    else if (!value.empty())
      existing->second += ", " + value;
  }

  DWORD number = 0;
  DWORD number_size = sizeof(number);
  if (WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                          WINHTTP_HEADER_NAME_BY_INDEX, &number, &number_size, WINHTTP_HEADER_NAME_BY_INDEX)) {
    response.content_length = static_cast<int64_t>(number);
  }
  DWORD range_length = 0;
  WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_CONTENT_RANGE, WINHTTP_HEADER_NAME_BY_INDEX, nullptr,
                      &range_length, nullptr);
  if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && range_length >= sizeof(wchar_t)) {
    std::wstring range(range_length / sizeof(wchar_t), L'\0');
    if (WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_CONTENT_RANGE, WINHTTP_HEADER_NAME_BY_INDEX, &range[0],
                            &range_length, nullptr)) {
      range.resize(range_length / sizeof(wchar_t));
      const int64_t total = ContentRangeTotal(range);
      if (total >= 0)
        response.content_length = total;
    }
  }

  if (spec.method == HttpMethod::Head) {
    if (spec.max_response_bytes > 0 && response.content_length > spec.max_response_bytes) {
      Fail(response, HttpErrorCode::ResponseTooLarge, "response exceeds max_response_bytes");
    }
    return response;
  }

  int64_t received = 0;
  for (;;) {
    if (cancelled()) {
      response.bytes_received = received;
      Fail(response, HttpErrorCode::Cancelled, "request cancelled");
      return response;
    }
    if (std::chrono::steady_clock::now() > deadline) {
      response.bytes_received = received;
      Fail(response, HttpErrorCode::Timeout, "request timed out");
      return response;
    }
    DWORD available = 0;
    if (!WinHttpQueryDataAvailable(request.handle, &available)) {
      response.bytes_received = received;
      Fail(response, IsTimeoutError() ? HttpErrorCode::Timeout : HttpErrorCode::IoError, "read failed");
      return response;
    }
    if (available == 0)
      break;
    if (spec.max_response_bytes > 0 && received + static_cast<int64_t>(available) > spec.max_response_bytes) {
      response.bytes_received = received;
      Fail(response, HttpErrorCode::ResponseTooLarge, "response exceeds max_response_bytes");
      return response;
    }
    const size_t offset = response.body.size();
    response.body.resize(offset + static_cast<size_t>(available));
    DWORD read = 0;
    if (!WinHttpReadData(request.handle, response.body.data() + offset, available, &read)) {
      response.body.resize(offset);
      response.bytes_received = received;
      Fail(response, IsTimeoutError() ? HttpErrorCode::Timeout : HttpErrorCode::IoError, "read failed");
      return response;
    }
    response.body.resize(offset + static_cast<size_t>(read));
    if (read == 0)
      break;
    received += static_cast<int64_t>(read);
    if (on_progress)
      on_progress(received, response.content_length);
  }
  response.bytes_received = received;
  return response;
}

}  // namespace nativeapi::detail
