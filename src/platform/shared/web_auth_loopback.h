#pragma once

// Portable one-shot RFC 8252 loopback HTTP callback server used by Windows and
// Linux WebAuthSession implementations (and directly exercised by host CTest).
// Binds strictly to 127.0.0.1 or ::1, ignores auxiliary /favicon.ico probes,
// responds with a self-closing HTML confirmation page, and supports immediate
// cancellation without hanging accept() or risking self-destruction UAF.

#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

#include "web_auth_session_utils.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace nativeapi::detail {

class WebAuthLoopbackServer {
 public:
  using CallbackHandler = std::function<void(const std::string& callback_url)>;

  WebAuthLoopbackServer() = default;
  ~WebAuthLoopbackServer() { Stop(); }

  WebAuthLoopbackServer(const WebAuthLoopbackServer&) = delete;
  WebAuthLoopbackServer& operator=(const WebAuthLoopbackServer&) = delete;

  bool Start(const WebAuthLoopbackTarget& target,
             CallbackHandler on_callback,
             std::string& error_out) {
    Stop();
    auto state = std::make_shared<ServerState>();
    state->target = target;
    state->on_callback = std::move(on_callback);

#ifdef _WIN32
    WSADATA wsa_data{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
      error_out = "WSAStartup failed for loopback OAuth listener.";
      return false;
    }
    state->wsa_initialized = true;
#else
    if (pipe(state->wake_pipe) != 0) {
      state->wake_pipe[0] = state->wake_pipe[1] = -1;
      error_out = "Failed to create wakeup pipe for loopback OAuth listener.";
      return false;
    }
    fcntl(state->wake_pipe[0], F_SETFL, O_NONBLOCK);
    fcntl(state->wake_pipe[1], F_SETFL, O_NONBLOCK);
#endif

    const int family = target.is_ipv6 ? AF_INET6 : AF_INET;
    SocketHandle sock = socket(family, SOCK_STREAM, IPPROTO_TCP);
    if (sock == kInvalidSocket) {
      error_out = "Failed to create loopback socket for OAuth callback.";
      return false;
    }

    int opt = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

    int bind_rc = -1;
    if (target.is_ipv6) {
      sockaddr_in6 addr{};
      addr.sin6_family = AF_INET6;
      addr.sin6_port = htons(target.port);
      inet_pton(AF_INET6, "::1", &addr.sin6_addr);
      bind_rc = bind(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    } else {
      sockaddr_in addr{};
      addr.sin_family = AF_INET;
      addr.sin_port = htons(target.port);
      inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
      bind_rc = bind(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    }

    if (bind_rc != 0 || listen(sock, 4) != 0) {
      CloseSocket(sock);
      error_out = "Failed to bind loopback OAuth listener on port " + std::to_string(target.port) +
                  ".";
      return false;
    }

    if (state->target.port == 0) {
      if (target.is_ipv6) {
        sockaddr_in6 bound{};
        socklen_t len = sizeof(bound);
        if (getsockname(sock, reinterpret_cast<sockaddr*>(&bound), &len) == 0) {
          state->target.port = ntohs(bound.sin6_port);
        }
      } else {
        sockaddr_in bound{};
        socklen_t len = sizeof(bound);
        if (getsockname(sock, reinterpret_cast<sockaddr*>(&bound), &len) == 0) {
          state->target.port = ntohs(bound.sin_port);
        }
      }
    }

    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->listen_sock = sock;
    }

    bound_port_ = state->target.port;
    {
      std::lock_guard<std::mutex> lock(owner_mutex_);
      state_ = state;
      worker_ = std::thread([state] { RunLoop(state); });
    }
    return true;
  }

  uint16_t BoundPort() const { return bound_port_; }

  void Stop() {
    std::shared_ptr<ServerState> state;
    std::thread worker;
    {
      std::lock_guard<std::mutex> lock(owner_mutex_);
      state = std::move(state_);
      worker = std::move(worker_);
    }
    if (state) {
      state->SignalStop();
    }
    if (worker.joinable()) {
      if (worker.get_id() == std::this_thread::get_id()) {
        worker.detach();
      } else {
        worker.join();
      }
    }
  }

 private:
#ifdef _WIN32
  using SocketHandle = SOCKET;
  static constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
  static void CloseSocket(SocketHandle s) {
    if (s != kInvalidSocket) {
      closesocket(s);
    }
  }
#else
  using SocketHandle = int;
  static constexpr SocketHandle kInvalidSocket = -1;
  static void CloseSocket(SocketHandle s) {
    if (s != kInvalidSocket) {
      close(s);
    }
  }
#endif

  struct ServerState {
    WebAuthLoopbackTarget target;
    CallbackHandler on_callback;
    std::atomic<bool> stop_requested{false};
    std::mutex mutex;
    SocketHandle listen_sock = kInvalidSocket;
#ifdef _WIN32
    bool wsa_initialized = false;
#else
    int wake_pipe[2] = {-1, -1};
#endif

    void SignalStop() {
      stop_requested.store(true, std::memory_order_release);
      SocketHandle sock_to_close = kInvalidSocket;
      {
        std::lock_guard<std::mutex> lock(mutex);
        sock_to_close = listen_sock;
        listen_sock = kInvalidSocket;
      }
#ifdef _WIN32
      if (sock_to_close != kInvalidSocket) {
        CloseSocket(sock_to_close);
      }
#else
      if (wake_pipe[1] >= 0) {
        const char byte = 1;
        ssize_t ignored = write(wake_pipe[1], &byte, 1);
        (void)ignored;
      }
      if (sock_to_close != kInvalidSocket) {
        shutdown(sock_to_close, SHUT_RDWR);
        CloseSocket(sock_to_close);
      }
#endif
    }

    ~ServerState() {
      SignalStop();
#ifdef _WIN32
      if (wsa_initialized) {
        WSACleanup();
        wsa_initialized = false;
      }
#else
      if (wake_pipe[0] >= 0) {
        close(wake_pipe[0]);
        wake_pipe[0] = -1;
      }
      if (wake_pipe[1] >= 0) {
        close(wake_pipe[1]);
        wake_pipe[1] = -1;
      }
#endif
    }
  };

  static void SendAll(SocketHandle client, const std::string& payload) {
    size_t sent = 0;
    while (sent < payload.size()) {
      const auto n = send(client, payload.data() + sent,
                          static_cast<int>(payload.size() - sent), 0);
      if (n <= 0) {
        break;
      }
      sent += static_cast<size_t>(n);
    }
  }

  static std::string BuildSuccessResponse() {
    const std::string body =
        "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
        "<title>Authentication Complete</title></head>"
        "<body style=\"font-family:system-ui,-apple-system,sans-serif;text-align:center;"
        "padding:48px;\">"
        "<h2>Authentication complete</h2>"
        "<p>You may close this window and return to the application.</p>"
        "<script>try{window.close();}catch(e){}</script>"
        "</body></html>";
    return "HTTP/1.1 200 OK\r\n"
           "Content-Type: text/html; charset=utf-8\r\n"
           "Cache-Control: no-store\r\n"
           "Pragma: no-cache\r\n"
           "Connection: close\r\n"
           "Content-Length: " +
           std::to_string(body.size()) + "\r\n\r\n" + body;
  }

  static std::string BuildNotFoundResponse() {
    return "HTTP/1.1 404 Not Found\r\n"
           "Content-Length: 0\r\n"
           "Connection: close\r\n\r\n";
  }

  static void RunLoop(const std::shared_ptr<ServerState>& state) {
    while (!state->stop_requested.load(std::memory_order_acquire)) {
      SocketHandle sock = kInvalidSocket;
      {
        std::lock_guard<std::mutex> lock(state->mutex);
        sock = state->listen_sock;
      }
      if (sock == kInvalidSocket) {
        break;
      }

#ifndef _WIN32
      pollfd fds[2]{};
      fds[0].fd = sock;
      fds[0].events = POLLIN;
      fds[1].fd = state->wake_pipe[0];
      fds[1].events = POLLIN;
      const int ready = poll(fds, state->wake_pipe[0] >= 0 ? 2 : 1, 250);
      if (ready <= 0) {
        continue;
      }
      if (state->wake_pipe[0] >= 0 && (fds[1].revents & POLLIN)) {
        break;
      }
      if (!(fds[0].revents & POLLIN)) {
        continue;
      }
#endif

      sockaddr_storage peer{};
      socklen_t peer_len = sizeof(peer);
      SocketHandle client = accept(sock, reinterpret_cast<sockaddr*>(&peer), &peer_len);
      if (client == kInvalidSocket) {
        if (state->stop_requested.load(std::memory_order_acquire)) {
          break;
        }
        continue;
      }

#ifdef _WIN32
      DWORD recv_timeout = 2000;
      setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&recv_timeout),
                 sizeof(recv_timeout));
#else
      timeval tv{};
      tv.tv_sec = 2;
      tv.tv_usec = 0;
      setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif

      std::string request;
      char buf[4096];
      while (request.size() < 65536) {
        const auto n = recv(client, buf, static_cast<int>(sizeof(buf)), 0);
        if (n <= 0) {
          break;
        }
        request.append(buf, static_cast<size_t>(n));
        if (request.find("\r\n") != std::string::npos || request.find('\n') != std::string::npos) {
          break;
        }
      }

      const size_t line_end = request.find('\n');
      std::string request_line =
          (line_end == std::string::npos) ? request : request.substr(0, line_end);
      if (!request_line.empty() && request_line.back() == '\r') {
        request_line.pop_back();
      }

      const size_t first_sp = request_line.find(' ');
      const size_t second_sp =
          (first_sp == std::string::npos) ? std::string::npos : request_line.find(' ', first_sp + 1);
      std::string method = (first_sp == std::string::npos) ? "" : request_line.substr(0, first_sp);
      std::string target_uri =
          (first_sp == std::string::npos || second_sp == std::string::npos)
              ? ""
              : request_line.substr(first_sp + 1, second_sp - first_sp - 1);

      if (target_uri.empty()) {
        SendAll(client, BuildNotFoundResponse());
        CloseSocket(client);
        continue;
      }

      std::string path_only = target_uri;
      if (const size_t qpos = path_only.find('?'); qpos != std::string::npos) {
        path_only.resize(qpos);
      }

      if (path_only == "/favicon.ico" && state->target.path != "/favicon.ico") {
        SendAll(client, BuildNotFoundResponse());
        CloseSocket(client);
        continue;
      }

      if (method != "GET" && method != "HEAD") {
        SendAll(client, BuildNotFoundResponse());
        CloseSocket(client);
        continue;
      }

      if (!PathMatchesPrefix(path_only, state->target.path)) {
        SendAll(client, BuildNotFoundResponse());
        CloseSocket(client);
        continue;
      }

      SendAll(client, BuildSuccessResponse());
      CloseSocket(client);

      std::string full_url = target_uri;
      if (target_uri.rfind("http://", 0) != 0 && target_uri.rfind("https://", 0) != 0) {
        if (target_uri.front() != '/') {
          target_uri.insert(target_uri.begin(), '/');
        }
        full_url = "http://" + state->target.url_host + ":" + std::to_string(state->target.port) +
                   target_uri;
      }

      state->SignalStop();
      auto cb = std::move(state->on_callback);
      state->on_callback = {};
      if (cb) {
        cb(full_url);
      }
      break;
    }
  }

  uint16_t bound_port_ = 0;
  std::mutex owner_mutex_;
  std::shared_ptr<ServerState> state_;
  std::thread worker_;
};

}  // namespace nativeapi::detail
