#include "http_client.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

#include "http_client_internal.h"
#include "foundation/dispatcher.h"
#include "foundation/log.h"

namespace nativeapi {

namespace {

const char kLogTag[] = "HttpClient";

// Shared between the public object and the worker; the worker only ever
// touches this, never the HttpClient, so destruction never races the thread.
struct RequestState {
  std::atomic<bool> cancelled{false};
};

bool HasHttpScheme(const std::string& url) {
  const std::string lower = [](const std::string& value) {
    std::string result;
    result.reserve(value.size());
    for (char c : value)
      result.push_back(static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c));
    return result;
  }(url);
  return lower.rfind("http://", 0) == 0 || lower.rfind("https://", 0) == 0;
}

}  // namespace

class HttpClient::Impl {
 public:
  HttpClientId id = IdAllocator::Allocate<HttpClient>();
  std::string url;
  bool active = false;
  std::shared_ptr<RequestState> request;
  std::thread worker;
  std::mutex mutex;  // guards `request` hand-off between Start/Cancel/worker
};

HttpClient::HttpClient() : pimpl_(std::make_unique<Impl>()) {}

HttpClient::~HttpClient() {
  ShutdownEmitter();
  auto& impl = *pimpl_;
  if (impl.request)
    impl.request->cancelled.store(true);
  if (impl.worker.joinable())
    impl.worker.join();
}

bool HttpClient::IsSupported() {
  return detail::HttpBackendSupported() && IsMainThreadDispatchSupported();
}

HttpClientId HttpClient::GetId() const {
  return pimpl_->id;
}

bool HttpClient::Start(const std::string& url, const HttpRequestOptions& options) {
  auto& impl = *pimpl_;
  if (!IsSupported() || impl.active || url.empty() || !HasHttpScheme(url))
    return false;

  detail::HttpRequestSpec spec;
  spec.url = url;
  spec.method = options.method;
  spec.headers = options.headers;
  spec.range_start = options.range_start;
  spec.range_end = options.range_end;
  spec.timeout_ms = options.timeout_ms;
  spec.max_response_bytes = options.max_response_bytes;
  if (spec.range_start >= 0 && spec.range_end >= 0 && spec.range_end < spec.range_start)
    return false;

  auto state = std::make_shared<RequestState>();
  {
    std::lock_guard<std::mutex> lock(impl.mutex);
    impl.request = state;
    impl.url = url;
    impl.active = true;
  }

  // Built on the main thread while `this` is alive; the guard drops both
  // callbacks once the emitter has been shut down.
  auto progress = CreateGuardedCallback(std::function<void(int64_t, int64_t)>(
      [this](int64_t bytes_received, int64_t content_length) {
        EmitAsync<HttpClientProgressEvent>(pimpl_->id, bytes_received, content_length);
      }));
  // Runs on the worker thread: it only flips the state under the mutex and
  // queues the event, so listeners always run on the main thread after any
  // progress events queued before it.
  auto complete = CreateGuardedCallback(std::function<void(HttpResponse)>([this](HttpResponse response) {
    {
      std::lock_guard<std::mutex> lock(pimpl_->mutex);
      pimpl_->active = false;
      pimpl_->request.reset();
    }
    EmitAsync<HttpClientResponseEvent>(pimpl_->id, response);
  }));

  // A previous worker has already reported and is about to exit; recycle it.
  if (impl.worker.joinable())
    impl.worker.join();

  try {
    impl.worker = std::thread([spec = std::move(spec), state, progress = std::move(progress),
                               complete = std::move(complete)]() mutable {
      HttpResponse response = detail::PerformHttp(
          spec, [state] { return state->cancelled.load(); },
          [&progress](int64_t bytes_received, int64_t content_length) {
            progress(bytes_received, content_length);
          });
      if (state->cancelled.load() && response.error != HttpErrorCode::None) {
        response.error = HttpErrorCode::Cancelled;
        response.error_message = "request cancelled";
      }
      complete(response);
    });
  } catch (const std::exception& error) {
    NATIVEAPI_LOG_WARN(kLogTag, "failed to start worker: " << error.what());
    std::lock_guard<std::mutex> lock(impl.mutex);
    impl.request.reset();
    impl.active = false;
    return false;
  }
  return true;
}

void HttpClient::Cancel() {
  auto& impl = *pimpl_;
  std::shared_ptr<RequestState> state;
  {
    std::lock_guard<std::mutex> lock(impl.mutex);
    state = impl.request;
  }
  if (state)
    state->cancelled.store(true);
}

bool HttpClient::IsActive() const {
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->active;
}

std::string HttpClient::GetUrl() const {
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->url;
}

}  // namespace nativeapi
