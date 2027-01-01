#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "foundation/event.h"
#include "foundation/event_emitter.h"
#include "foundation/id_allocator.h"

namespace nativeapi {

/** Identifier of an HttpClient instance, unique per process. */
typedef IdAllocator::IdType HttpClientId;

/** HTTP methods supported by HttpClient. */
enum class HttpMethod {
  /** Fetch a resource with GET. */
  Get = 0,
  /** Fetch only the response headers with HEAD. */
  Head = 1,
};

/** Why an HttpClient request did not complete successfully. */
enum class HttpErrorCode {
  /** The request completed; the response (including HTTP error statuses) is valid. */
  None = 0,
  /** Cancel() was called before the response completed. */
  Cancelled = 1,
  /** The request exceeded HttpRequestOptions::timeout_ms. */
  Timeout = 2,
  /** The host could not be resolved, connected to, or the TLS handshake failed. */
  ConnectionFailed = 3,
  /** The URL is empty, malformed, or its scheme is not http: or https:. */
  InvalidUrl = 4,
  /** The response exceeded HttpRequestOptions::max_response_bytes. */
  ResponseTooLarge = 5,
  /** The transfer failed after connecting (read error, protocol error). */
  IoError = 6,
  /** The platform has no HTTP backend. */
  Unsupported = 7,
};

/**
 * @brief Per-request settings passed to HttpClient::Start().
 *
 * Only GET and HEAD are available; the body is never uploaded. Headers are
 * added to the platform's defaults, with the exception of Range, which is
 * derived from range_start and range_end.
 */
struct HttpRequestOptions {
  /** HTTP method; GET by default. */
  HttpMethod method = HttpMethod::Get;

  /** Extra request headers, sent in addition to the platform's defaults. */
  std::map<std::string, std::string> headers;

  /** First byte to request (inclusive), or -1 for the whole resource. */
  int64_t range_start = -1;

  /**
   * Last byte to request (inclusive). Only used when range_start is not -1;
   * -1 then requests everything from range_start to the end of the resource.
   */
  int64_t range_end = -1;

  /** Overall deadline in milliseconds; 0 or a negative value disables it. */
  int64_t timeout_ms = 30000;

  /** Maximum response body size in bytes; 0 means unlimited. */
  int64_t max_response_bytes = 0;
};

/**
 * @brief Result of a single HttpClient request.
 *
 * A response is valid whenever error is HttpErrorCode::None, including HTTP
 * error statuses such as 404: status_code carries the server's answer. Any
 * other error means the transfer did not complete; status_code is then 0 when
 * no response arrived, and body holds whatever was received before the error.
 */
struct HttpResponse {
  /** HTTP status code (for example 200 or 206), or 0 when no response arrived. */
  int64_t status_code = 0;

  /** Response header names (lower-case where the platform reports them) and values. */
  std::map<std::string, std::string> headers;

  /** Response body; empty for HEAD requests. */
  std::vector<uint8_t> body;

  /** Content-Length or Content-Range total when known, otherwise -1. */
  int64_t content_length = -1;

  /** Bytes of the body received so far. */
  int64_t bytes_received = 0;

  /** Reason the request did not complete, or None on success. */
  HttpErrorCode error = HttpErrorCode::None;

  /** Human-readable diagnostic for error; empty on success. */
  std::string error_message;
};

/** @brief Base class of the events emitted by HttpClient. */
class HttpClientEvent : public Event {
 public:
  HttpClientEvent() = default;
  explicit HttpClientEvent(HttpClientId client_id) : client_id_(client_id) {}
  ~HttpClientEvent() override = default;

  /** Identifier of the HttpClient that emitted the event. */
  HttpClientId GetClientId() const { return client_id_; }
  std::string GetTypeName() const override { return "HttpClientEvent"; }

 private:
  HttpClientId client_id_ = IdAllocator::kInvalidId;
};

/**
 * @brief Emitted on the main thread while the response body is being received.
 *
 * Only emitted when the body has a known or non-zero size; HEAD requests and
 * empty bodies emit no progress event.
 */
class HttpClientProgressEvent : public HttpClientEvent {
 public:
  HttpClientProgressEvent() = default;
  HttpClientProgressEvent(HttpClientId client_id, int64_t bytes_received, int64_t content_length)
      : HttpClientEvent(client_id),
        bytes_received_(bytes_received),
        content_length_(content_length) {}

  /** Bytes of the body received so far. */
  int64_t GetBytesReceived() const { return bytes_received_; }
  /** Total body size when known (Content-Length or Content-Range total), otherwise -1. */
  int64_t GetContentLength() const { return content_length_; }

 private:
  int64_t bytes_received_;
  int64_t content_length_;
};

/**
 * @brief Emitted once on the main thread when the request finished, failed,
 * timed out, or was cancelled. Exactly one is emitted per Start().
 */
class HttpClientResponseEvent : public HttpClientEvent {
 public:
  HttpClientResponseEvent() = default;
  HttpClientResponseEvent(HttpClientId client_id, const HttpResponse& response)
      : HttpClientEvent(client_id), response_(response) {}
  std::string GetTypeName() const override { return "HttpClientResponseEvent"; }

  /** HTTP status code, or 0 when no response arrived. */
  int64_t GetStatusCode() const { return response_.status_code; }
  /** Response headers. */
  std::map<std::string, std::string> GetHeaders() const { return response_.headers; }
  /** Response body; empty for HEAD requests. */
  std::vector<uint8_t> GetBody() const { return response_.body; }
  /** Total body size when known, otherwise -1. */
  int64_t GetContentLength() const { return response_.content_length; }
  /** Bytes of the body received. */
  int64_t GetBytesReceived() const { return response_.bytes_received; }
  /** Reason the request did not complete, or HttpErrorCode::None on success. */
  HttpErrorCode GetError() const { return response_.error; }
  /** Human-readable diagnostic for error; empty on success. */
  std::string GetErrorMessage() const { return response_.error_message; }
  /** The complete response, by value. */
  HttpResponse GetResponse() const { return response_; }

 private:
  HttpResponse response_;
};

/**
 * @brief Minimal HTTP client for downloading a resource with GET or HEAD.
 *
 * An HttpClient runs one request at a time on a worker thread and reports
 * progress and completion as events on the main thread. Cancel() aborts an
 * in-flight request; the response event then carries HttpErrorCode::Cancelled.
 * A Range request asks for a byte range through HttpRequestOptions. Redirects
 * are followed by the platform backend (up to its own limit).
 *
 * This is intentionally not a general-purpose HTTP stack: there is no request
 * body, no streaming sink, no cookie jar and no cache. Use it for small
 * downloads, connectivity probes and software update manifests.
 *
 * @note Not thread-safe: call Start(), Cancel() and the setters from the main
 * thread; events are emitted on the main thread.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - NSURLSession on a worker thread.
 * - Windows: ✅ Fully supported - WinHTTP on a worker thread.
 * - Linux: ⚠️ Optional backend - libcurl when found by CMake
 *   (pkg-config `libcurl`); otherwise IsSupported() is false.
 * - Android: ❌ Not supported - use the host's HTTP stack; IsSupported() is false.
 * - iOS: ✅ Fully supported - NSURLSession on a worker thread.
 * - OpenHarmony: ❌ Not supported - use the host's HTTP stack; IsSupported() is false.
 * - WASI: ❌ Not supported - use fetch() from the host; IsSupported() is false.
 *
 * Typical usage:
 * @code
 * using namespace nativeapi;
 * HttpClient client;
 * client.AddListener<HttpClientProgressEvent>([](const HttpClientProgressEvent& e) {
 *   UpdateProgressBar(e.GetBytesReceived(), e.GetContentLength());
 * });
 * client.AddListener<HttpClientResponseEvent>([](const HttpClientResponseEvent& e) {
 *   if (e.GetError() != HttpErrorCode::None) return;
 *   Save(e.GetBody());
 * });
 * HttpRequestOptions options;
 * options.timeout_ms = 10000;
 * client.Start("https://example.com/file.bin", options);
 * @endcode
 */
class HttpClient : public EventEmitter<HttpClientEvent> {
 public:
  HttpClient();
  virtual ~HttpClient();

  HttpClient(const HttpClient&) = delete;
  HttpClient& operator=(const HttpClient&) = delete;

  /** @brief Whether the platform has an HTTP backend. */
  static bool IsSupported();

  /** @brief Identifier of this client. */
  HttpClientId GetId() const;

  /**
   * @brief Starts a request on a worker thread.
   *
   * Events are emitted on the main thread. A client runs one request at a
   * time: Start() while IsActive() is true returns false.
   *
   * @param url Absolute http: or https: URL.
   * @param options Request settings.
   * @return true if the request was started; false for an unsupported
   *         platform, an invalid URL, or a request already in flight.
   */
  bool Start(const std::string& url, const HttpRequestOptions& options);

  /**
   * @brief Cancels an in-flight request.
   *
   * Safe to call when no request is running. The response event for the
   * cancelled request carries HttpErrorCode::Cancelled.
   *
   * Cancellation is observed between the backend's blocking steps (connect,
   * header read, each body chunk), so a request that is still connecting may
   * finish with another error code instead.
   */
  void Cancel();

  /** @brief Whether a request is running and its response event is still pending. */
  bool IsActive() const;

  /** @brief The URL of the current or last request; empty before Start(). */
  std::string GetUrl() const;

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
