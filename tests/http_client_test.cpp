// HttpClient end to end against a loopback HTTP server started by the test:
// GET/HEAD, headers, redirects, byte ranges, progress events, the size limit,
// the deadline and Cancel(). Also covers argument validation, which runs
// before any backend work and therefore holds on every platform.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "../src/foundation/dispatcher.h"
#include "../src/http_client.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  }
}

template <typename Predicate>
bool PumpUntil(Predicate done, int timeout_ms) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  while (!done()) {
    if (std::chrono::steady_clock::now() > deadline)
      return false;
    nativeapi::RunMainThreadLoopFor(10);
  }
  return true;
}

std::vector<uint8_t> Bytes(const std::string& value) {
  return std::vector<uint8_t>(value.begin(), value.end());
}

const std::vector<uint8_t> kBinaryPayload = {0x00, 0x01, 0x02, 0x00, 0x7f, 0x80, 0xfe, 0xff, 0x00, 0x41};

std::string Lower(const std::string& value) {
  std::string result = value;
  for (char& c : result)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return result;
}

// A minimal single-threaded loopback server. Requests are answered one at a
// time; /slow drips its body so the test can cancel or time out mid-transfer.
class LoopbackServer {
 public:
  LoopbackServer() {
#if defined(_WIN32)
    WSADATA data{};
    WSAStartup(MAKEWORD(2, 2), &data);
#endif
    listen_ = static_cast<int>(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    bind(listen_, reinterpret_cast<sockaddr*>(&address), sizeof(address));
    listen(listen_, 4);
    socklen_t length = sizeof(address);
    getsockname(listen_, reinterpret_cast<sockaddr*>(&address), &length);
    port_ = ntohs(address.sin_port);
    thread_ = std::thread([this] { Serve(); });
  }

  ~LoopbackServer() {
    stopping_ = true;
    if (thread_.joinable())
      thread_.join();
#if defined(_WIN32)
    closesocket(listen_);
    WSACleanup();
#else
    close(listen_);
#endif
  }

  std::string Url(const std::string& path) const {
    return "http://127.0.0.1:" + std::to_string(port_) + path;
  }

 private:
  static bool SendAll(int socket, const std::string& text) {
    size_t sent = 0;
    while (sent < text.size()) {
      const int n =
#if defined(_WIN32)
          static_cast<int>(::send(socket, text.data() + sent, static_cast<int>(text.size() - sent), 0));
#elif defined(MSG_NOSIGNAL)
          static_cast<int>(::send(socket, text.data() + sent, text.size() - sent, MSG_NOSIGNAL));
#else
          static_cast<int>(::write(socket, text.data() + sent, text.size() - sent));
#endif
      if (n <= 0)
        return false;
      sent += static_cast<size_t>(n);
    }
    return true;
  }

  void Serve() {
    while (!stopping_) {
      fd_set set;
      FD_ZERO(&set);
      FD_SET(listen_, &set);
      timeval timeout{0, 100000};
      if (select(listen_ + 1, &set, nullptr, nullptr, &timeout) <= 0)
        continue;
      const int client = static_cast<int>(::accept(listen_, nullptr, nullptr));
      if (client < 0)
        continue;
#if defined(__APPLE__) && defined(SO_NOSIGPIPE)
      int no_sigpipe = 1;
      ::setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &no_sigpipe, sizeof(no_sigpipe));
#endif
      Handle(client);
#if defined(_WIN32)
      closesocket(client);
#else
      close(client);
#endif
    }
  }

  void Handle(int client) {
    std::string request;
    char buffer[2048];
    while (request.find("\r\n\r\n") == std::string::npos) {
      const int n = static_cast<int>(recv(client, buffer, sizeof(buffer), 0));
      if (n <= 0)
        return;
      request.append(buffer, static_cast<size_t>(n));
    }
    std::map<std::string, std::string> headers;
    const size_t line_end = request.find("\r\n");
    const std::string first_line = request.substr(0, line_end);
    const bool is_head = first_line.rfind("HEAD ", 0) == 0;
    const size_t path_begin = first_line.find(' ');
    const size_t path_end = first_line.find(' ', path_begin + 1);
    const std::string path = first_line.substr(path_begin + 1, path_end - path_begin - 1);
    size_t position = line_end + 2;
    while (position < request.size()) {
      const size_t end = request.find("\r\n", position);
      if (end == position || end == std::string::npos)
        break;
      const size_t colon = request.find(':', position);
      if (colon != std::string::npos && colon < end) {
        std::string value = request.substr(colon + 1, end - colon - 1);
        while (!value.empty() && (value.front() == ' ' || value.front() == '\t'))
          value.erase(value.begin());
        headers[Lower(request.substr(position, colon - position))] = value;
      }
      position = end + 2;
    }
    const std::string body = "hello";
    if (path == "/binary") {
      const std::string header =
          "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: " +
          std::to_string(kBinaryPayload.size()) + "\r\nConnection: close\r\n\r\n";
      if (!SendAll(client, header))
        return;
      if (!is_head) {
        const std::string payload(reinterpret_cast<const char*>(kBinaryPayload.data()),
                                  kBinaryPayload.size());
        SendAll(client, payload);
      }
      return;
    }
    if (path == "/redirect") {
      SendAll(client, "HTTP/1.1 302 Found\r\nLocation: /hello\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
      return;
    }
    if (path == "/notfound") {
      SendAll(client, "HTTP/1.1 404 Not Found\r\nContent-Length: 7\r\nConnection: close\r\n\r\nmissing");
      return;
    }
    if (path == "/echo") {
      const auto range = headers.find("range");
      const auto token = headers.find("x-token");
      SendAll(client, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nX-Range: " +
                          (range != headers.end() ? range->second : "none") + "\r\nX-Echo: " +
                          (token != headers.end() ? token->second : "none") +
                          "\r\nConnection: close\r\n\r\nok");
      return;
    }
    if (path == "/slow") {
      if (!SendAll(client, "HTTP/1.1 200 OK\r\nContent-Length: 10\r\nConnection: close\r\n\r\n"))
        return;
      for (int i = 0; i < 10 && !stopping_; ++i) {
        if (!SendAll(client, "x"))
          return;
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
      }
      return;
    }
    SendAll(client, "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 5\r\nConnection: close\r\n\r\n" +
                        (is_head ? std::string() : body));
  }

  int listen_ = -1;
  uint16_t port_ = 0;
  std::atomic<bool> stopping_{false};
  std::thread thread_;
};

struct Recorder {
  std::atomic<int> responses{0};
  std::atomic<int> progress{0};
  std::atomic<int64_t> last_bytes{0};
  nativeapi::HttpClientResponseEvent last;
};

void Attach(nativeapi::HttpClient& client, Recorder& recorder) {
  client.AddListener<nativeapi::HttpClientProgressEvent>(
      [&](const nativeapi::HttpClientProgressEvent& event) {
        recorder.last_bytes = event.GetBytesReceived();
        ++recorder.progress;
      });
  client.AddListener<nativeapi::HttpClientResponseEvent>([&](const nativeapi::HttpClientResponseEvent& event) {
    recorder.last = event;
    ++recorder.responses;
  });
}

}  // namespace

int main() {
  using namespace nativeapi;

  LoopbackServer server;

  HttpClient client;
  Check(client.GetId() != IdAllocator::kInvalidId, "HttpClient has a valid id");
  Check(!client.IsActive(), "a new client is idle");
  Check(client.GetUrl().empty(), "no URL before Start()");
  HttpRequestOptions options;
  Check(options.method == HttpMethod::Get, "GET is the default method");
  Check(options.timeout_ms == 30000, "default timeout is 30 s");
  Check(options.max_response_bytes == 0, "response size is unlimited by default");

  // Validation happens before any backend work, so it is the same everywhere.
  Check(!client.Start("", options), "an empty URL is rejected");
  Check(!client.Start("ftp://example.com/x", options), "non-http schemes are rejected");
  Check(!client.Start("example.com/x", options), "URLs without a scheme are rejected");
  HttpRequestOptions inverted = options;
  inverted.range_start = 100;
  inverted.range_end = 10;
  Check(!client.Start(server.Url("/hello"), inverted), "an inverted byte range is rejected");
  Check(!client.IsActive(), "a rejected request leaves the client idle");

  if (!HttpClient::IsSupported()) {
    Check(!client.Start(server.Url("/hello"), options), "Start() is false without a backend");
    std::cout << (g_failures == 0 ? "PASS" : "FAILED") << ": " << g_failures << " failures (no backend)"
              << std::endl;
    return g_failures == 0 ? 0 : 1;
  }

  Recorder recorder;
  Attach(client, recorder);
  HttpRequestOptions quick = options;
  quick.timeout_ms = 10000;

  // GET: status, headers, body, progress, exactly one response event.
  Check(client.Start(server.Url("/hello"), quick), "Start() accepts a valid URL");
  Check(client.IsActive(), "the client is active while the request runs");
  Check(client.GetUrl() == server.Url("/hello"), "GetUrl() reports the request URL");
  Check(!client.Start(server.Url("/hello"), quick), "a second Start() while active is refused");
  Check(PumpUntil([&] { return recorder.responses.load() >= 1; }, 20000), "the response event arrives");
  Check(!client.IsActive(), "the client is idle after the response");
  RunMainThreadLoopFor(50);
  Check(recorder.responses.load() == 1, "exactly one response event per request");
  Check(recorder.last.GetError() == HttpErrorCode::None, "a loopback GET succeeds");
  Check(recorder.last.GetStatusCode() == 200, "status code 200");
  Check(recorder.last.GetBody() == Bytes("hello"), "the body is delivered");
  Check(recorder.last.GetContentLength() == 5, "Content-Length is reported");
  Check(recorder.last.GetBytesReceived() == 5, "bytes received is reported");
  Check(recorder.last.GetResponse().error == HttpErrorCode::None, "GetResponse() carries the response");
  Check(recorder.last.GetHeaders().count("content-type") == 1, "response headers are lower-cased");
  Check(recorder.progress.load() >= 1, "a body of known size emits progress events");
  Check(recorder.last_bytes.load() == 5, "the last progress event reports the full body");

  // Binary GET: embedded 0x00 and 0xff bytes round-trip verbatim.
  Check(client.Start(server.Url("/binary"), quick), "binary GET Start()");
  Check(PumpUntil([&] { return recorder.responses.load() >= 2; }, 20000), "binary GET response arrives");
  Check(recorder.last.GetError() == HttpErrorCode::None, "binary GET succeeds");
  Check(recorder.last.GetStatusCode() == 200, "binary GET status code 200");
  Check(recorder.last.GetContentLength() == static_cast<int64_t>(kBinaryPayload.size()),
        "binary GET Content-Length is reported");
  Check(recorder.last.GetBytesReceived() == static_cast<int64_t>(kBinaryPayload.size()),
        "binary GET bytes received is reported");
  Check(recorder.last.GetBody() == kBinaryPayload, "binary GET preserves 0x00 and 0xff bytes");
  Check(recorder.last.GetResponse().body == kBinaryPayload,
        "GetResponse().body preserves 0x00 and 0xff bytes");

  // HEAD: headers and status without a body.
  HttpRequestOptions head = options;
  head.method = HttpMethod::Head;
  head.timeout_ms = 10000;
  Check(client.Start(server.Url("/hello"), head), "HEAD Start()");
  Check(PumpUntil([&] { return recorder.responses.load() >= 3; }, 20000), "HEAD response arrives");
  Check(recorder.last.GetError() == HttpErrorCode::None, "HEAD succeeds");
  Check(recorder.last.GetStatusCode() == 200, "HEAD status code 200");
  Check(recorder.last.GetBody().empty(), "HEAD has no body");
  Check(recorder.last.GetContentLength() == 5, "HEAD reports Content-Length");

  // Error statuses are successful transfers.
  Check(client.Start(server.Url("/notfound"), quick), "404 Start()");
  Check(PumpUntil([&] { return recorder.responses.load() >= 4; }, 20000), "404 response arrives");
  Check(recorder.last.GetError() == HttpErrorCode::None, "a 404 is a valid response");
  Check(recorder.last.GetStatusCode() == 404, "status code 404");
  Check(recorder.last.GetBody() == Bytes("missing"), "the 404 body is delivered");

  // Redirects are followed by the backend.
  Check(client.Start(server.Url("/redirect"), quick), "redirect Start()");
  Check(PumpUntil([&] { return recorder.responses.load() >= 5; }, 20000), "redirect response arrives");
  Check(recorder.last.GetError() == HttpErrorCode::None, "the redirect target is fetched");
  Check(recorder.last.GetStatusCode() == 200 && recorder.last.GetBody() == Bytes("hello"),
        "the redirect lands on /hello");

  // Request headers and byte ranges reach the server.
  HttpRequestOptions ranged = options;
  ranged.timeout_ms = 10000;
  ranged.headers["X-Token"] = "abc123";
  ranged.range_start = 1;
  ranged.range_end = 2;
  Check(client.Start(server.Url("/echo"), ranged), "echo Start()");
  Check(PumpUntil([&] { return recorder.responses.load() >= 6; }, 20000), "echo response arrives");
  Check(recorder.last.GetError() == HttpErrorCode::None, "the echo request succeeds");
  Check(recorder.last.GetResponse().headers["x-range"] == "bytes=1-2", "the Range header is derived from the options");
  Check(recorder.last.GetResponse().headers["x-echo"] == "abc123", "custom headers are sent");
  HttpRequestOptions open_ended = options;
  open_ended.timeout_ms = 10000;
  open_ended.range_start = 7;
  Check(client.Start(server.Url("/echo"), open_ended), "open-ended range Start()");
  Check(PumpUntil([&] { return recorder.responses.load() >= 7; }, 20000), "open-ended range response arrives");
  Check(recorder.last.GetResponse().headers["x-range"] == "bytes=7-", "an open-ended range is sent");

  // The size limit aborts the transfer.
  HttpRequestOptions limited = options;
  limited.timeout_ms = 10000;
  limited.max_response_bytes = 3;
  Check(client.Start(server.Url("/slow"), limited), "limited Start()");
  Check(PumpUntil([&] { return recorder.responses.load() >= 8; }, 20000), "limited response arrives");
  Check(recorder.last.GetError() == HttpErrorCode::ResponseTooLarge, "exceeding max_response_bytes fails");

  // The overall deadline is enforced mid-transfer.
  HttpRequestOptions deadline = options;
  deadline.timeout_ms = 600;
  Check(client.Start(server.Url("/slow"), deadline), "deadline Start()");
  Check(PumpUntil([&] { return recorder.responses.load() >= 9; }, 20000), "deadline response arrives");
  Check(recorder.last.GetError() == HttpErrorCode::Timeout, "a slow transfer hits the deadline");

  // Cancel() aborts an in-flight transfer and reports Cancelled.
  const int progress_before = recorder.progress.load();
  Check(client.Start(server.Url("/slow"), quick), "cancel Start()");
  Check(PumpUntil([&] { return recorder.progress.load() > progress_before; }, 20000),
        "progress arrives before Cancel()");
  client.Cancel();
  Check(PumpUntil([&] { return recorder.responses.load() >= 10; }, 20000), "cancelled response arrives");
  Check(recorder.last.GetError() == HttpErrorCode::Cancelled, "Cancel() reports HttpErrorCode::Cancelled");
  Check(!client.IsActive(), "the client is idle after cancellation");
  client.Cancel();  // idempotent

  // Destroying a client with a request in flight joins the worker without
  // delivering an event to the destroyed object.
  {
    HttpClient doomed;
    Recorder late;
    Attach(doomed, late);
    Check(doomed.Start(server.Url("/slow"), quick), "Start() before destruction");
  }
  RunMainThreadLoopFor(100);
  Check(recorder.responses.load() == 10, "no events from the destroyed client reach its listeners");

  std::cout << (g_failures == 0 ? "PASS" : "FAILED") << ": " << g_failures << " failures" << std::endl;
  return g_failures == 0 ? 0 : 1;
}
