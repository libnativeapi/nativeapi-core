// Shared NSURLSession backend for macOS and iOS. One request per call; the
// worker blocks on a semaphore while polling the transfer counters, which is
// what makes Cancel(), the overall deadline and progress events possible with
// the plain completion-handler API.
#import <Foundation/Foundation.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>

#include "../http_client_internal.h"

namespace nativeapi::detail {

namespace {

std::string LowerAscii(const std::string& value) {
  std::string result = value;
  std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c) {
    return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
  });
  return result;
}

// Keeps whatever status and body arrived, so a transfer that failed midway
// still reports a partial body.
void Fail(HttpResponse& response, HttpErrorCode error, const std::string& message) {
  response.error = error;
  response.error_message = message;
}

// "bytes start-end/total" or "bytes */total"; -1 when absent.
int64_t ContentRangeTotal(const std::string& value) {
  const size_t slash = value.rfind('/');
  if (slash == std::string::npos)
    return -1;
  const std::string total = value.substr(slash + 1);
  if (total.empty() || total == "*")
    return -1;
  try {
    return std::stoll(total);
  } catch (...) {
    return -1;
  }
}

bool IsDeadlinePassed(std::chrono::steady_clock::time_point deadline) {
  return deadline != std::chrono::steady_clock::time_point::max() &&
         std::chrono::steady_clock::now() > deadline;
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
  const auto deadline = spec.timeout_ms > 0
                            ? std::chrono::steady_clock::now() + std::chrono::milliseconds(spec.timeout_ms)
                            : std::chrono::steady_clock::time_point::max();

  @autoreleasepool {
    NSURL* url = [NSURL URLWithString:[NSString stringWithUTF8String:spec.url.c_str()]];
    const BOOL is_http = url.scheme && [url.scheme caseInsensitiveCompare:@"http"] == NSOrderedSame;
    const BOOL is_https = url.scheme && [url.scheme caseInsensitiveCompare:@"https"] == NSOrderedSame;
    if (!url || !url.host.length || !(is_http || is_https)) {
      Fail(response, HttpErrorCode::InvalidUrl, "only absolute http: and https: URLs are supported");
      return response;
    }

    NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:url];
    request.HTTPMethod = spec.method == HttpMethod::Head ? @"HEAD" : @"GET";
    for (const auto& header : spec.headers) {
      if (LowerAscii(header.first) == "range")
        continue;
      [request setValue:[NSString stringWithUTF8String:header.second.c_str()]
          forHTTPHeaderField:[NSString stringWithUTF8String:header.first.c_str()]];
    }
    if (spec.range_start >= 0) {
      NSString* range = spec.range_end >= 0
                            ? [NSString stringWithFormat:@"bytes=%lld-%lld", spec.range_start, spec.range_end]
                            : [NSString stringWithFormat:@"bytes=%lld-", spec.range_start];
      [request setValue:range forHTTPHeaderField:@"Range"];
    }
    // NSURLSession applies these as idle/resource timeouts; the overall
    // deadline in timeout_ms is enforced by the polling loop below.
    const NSTimeInterval idle_timeout =
        spec.timeout_ms > 0 ? static_cast<NSTimeInterval>(spec.timeout_ms) / 1000.0 : 60.0;
    NSURLSessionConfiguration* configuration = [NSURLSessionConfiguration ephemeralSessionConfiguration];
    configuration.timeoutIntervalForRequest = idle_timeout;
    configuration.timeoutIntervalForResource = idle_timeout * 4;

    NSURLSession* session = [NSURLSession sessionWithConfiguration:configuration];
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    __block NSData* body = nil;
    __block NSHTTPURLResponse* http_response = nil;
    __block NSError* error = nil;
    NSURLSessionDataTask* task =
        [session dataTaskWithRequest:request
                    completionHandler:^(NSData* data, NSURLResponse* url_response, NSError* task_error) {
                      body = data;
                      http_response = [url_response isKindOfClass:[NSHTTPURLResponse class]]
                                         ? (NSHTTPURLResponse*)url_response
                                         : nil;
                      error = task_error;
                      dispatch_semaphore_signal(done);
                    }];
    [task resume];

    bool user_cancelled = false;
    bool timed_out = false;
    bool too_large = false;
    int64_t reported = -1;
    for (;;) {
      if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC)) == 0)
        break;
      if (cancelled()) {
        user_cancelled = true;
        [task cancel];
      } else if (IsDeadlinePassed(deadline)) {
        timed_out = true;
        [task cancel];
      } else if (spec.method == HttpMethod::Get && spec.max_response_bytes > 0 &&
                 (static_cast<int64_t>(task.countOfBytesReceived) > spec.max_response_bytes ||
                  static_cast<int64_t>(task.countOfBytesExpectedToReceive) > spec.max_response_bytes)) {
        too_large = true;
        [task cancel];
      } else {
        const int64_t received = static_cast<int64_t>(task.countOfBytesReceived);
        if (spec.method == HttpMethod::Get && received != reported) {
          reported = received;
          if (on_progress)
            on_progress(received, static_cast<int64_t>(task.countOfBytesExpectedToReceive));
        }
        continue;
      }
      // Cancelled: the completion handler is still invoked, so wait for it to
      // release the session's references before reading the results.
      dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
      break;
    }
    [session finishTasksAndInvalidate];

    if (http_response) {
      response.status_code = static_cast<int64_t>(http_response.statusCode);
      for (NSString* name in [http_response allHeaderFields]) {
        NSString* value = [[http_response allHeaderFields] objectForKey:name];
        response.headers[LowerAscii(name.UTF8String ?: "")] = value.UTF8String ?: "";
      }
      const int64_t expected = static_cast<int64_t>(http_response.expectedContentLength);
      response.content_length = expected >= 0 ? expected : -1;
      const auto range = response.headers.find("content-range");
      if (range != response.headers.end()) {
        const int64_t total = ContentRangeTotal(range->second);
        if (total >= 0)
          response.content_length = total;
      }
    }
    // A fast transfer may complete between polls. Check the final byte count
    // before copying the data and emit any progress missed by the poller.
    if (body.length > 0 && spec.method == HttpMethod::Get) {
      response.bytes_received = static_cast<int64_t>(body.length);
      if (spec.max_response_bytes > 0 && response.bytes_received > spec.max_response_bytes)
        too_large = true;
      if (!too_large) {
        const auto* bytes = static_cast<const uint8_t*>(body.bytes);
        response.body.assign(bytes, bytes + body.length);
        if (on_progress && reported != response.bytes_received)
          on_progress(response.bytes_received, response.content_length);
      }
    }

    if (user_cancelled) {
      Fail(response, HttpErrorCode::Cancelled, "request cancelled");
    } else if (timed_out) {
      Fail(response, HttpErrorCode::Timeout, "request timed out");
    } else if (too_large) {
      Fail(response, HttpErrorCode::ResponseTooLarge, "response exceeds max_response_bytes");
    } else if (error) {
      const NSInteger code = static_cast<NSInteger>(error.code);
      if (code == NSURLErrorTimedOut)
        Fail(response, HttpErrorCode::Timeout, "request timed out");
      else if (code == NSURLErrorCancelled)
        Fail(response, HttpErrorCode::Cancelled, "request cancelled");
      else if (code == NSURLErrorBadURL || code == NSURLErrorUnsupportedURL)
        Fail(response, HttpErrorCode::InvalidUrl, "invalid URL");
      else if (response.status_code == 0)
        Fail(response, HttpErrorCode::ConnectionFailed, error.localizedDescription.UTF8String ?: "connection failed");
      else
        Fail(response, HttpErrorCode::IoError, error.localizedDescription.UTF8String ?: "transfer failed");
    }
  }
  return response;
}

}  // namespace nativeapi::detail
