#pragma once

// Portable C++17 validation, URL/callback matching, RFC 8252 loopback redirect
// parsing, and cancelable grace-window timer helpers shared across all
// WebAuthSession platform implementations and host CTest suites.

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#if !defined(__wasi__)
#include <condition_variable>
#include <thread>
#endif

#include "protocol_link_utils.h"

namespace nativeapi::detail {

struct WebAuthParsedUrl {
  std::string scheme;  // lowercased RFC 3986 scheme
  std::string host;    // lowercased host (without brackets for IPv6)
  bool is_ipv6 = false;
  uint16_t port = 0;  // 0 if not explicitly specified
  std::string path;   // path without query/fragment; defaults to "/"
  std::string query;  // raw query without leading '?'
  std::string fragment;
};

struct WebAuthCallbackTarget {
  std::string custom_scheme;  // lowercased custom scheme (or "http" for loopback)
  std::string https_host;     // lowercased host when using HTTPS Universal/App Link callback
  std::string https_path;     // normalized path starting with '/' (or empty to match any path)

  bool UseHttpsTarget() const { return !https_host.empty(); }
};

struct WebAuthLoopbackTarget {
  std::string host;       // "127.0.0.1", "localhost", or "::1"
  std::string url_host;   // "127.0.0.1", "localhost", or "[::1]"
  bool is_ipv6 = false;
  uint16_t port = 0;
  std::string path;       // normalized path starting with '/'
};

inline std::string ToLowerAsciiWebAuth(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return value;
}

inline std::optional<std::string> NormalizeWebAuthScheme(const std::string& raw) {
  const std::string trimmed = TrimUri(raw);
  if (trimmed.empty() || HasControlChars(trimmed)) {
    return std::nullopt;
  }
  std::string normalized;
  normalized.reserve(trimmed.size());
  for (size_t i = 0; i < trimmed.size(); ++i) {
    unsigned char ch = static_cast<unsigned char>(trimmed[i]);
    if (ch >= 'A' && ch <= 'Z') {
      ch = static_cast<unsigned char>(ch - 'A' + 'a');
    }
    const bool alpha = (ch >= 'a' && ch <= 'z');
    const bool other = (ch >= '0' && ch <= '9') || ch == '+' || ch == '-' || ch == '.';
    if (!alpha && (i == 0 || !other)) {
      return std::nullopt;
    }
    normalized.push_back(static_cast<char>(ch));
  }
  return normalized;
}

inline std::optional<std::string> NormalizeHttpsHost(const std::string& raw) {
  const std::string trimmed = TrimUri(raw);
  if (trimmed.empty() || HasControlChars(trimmed)) {
    return std::nullopt;
  }
  for (unsigned char ch : trimmed) {
    if (std::isspace(ch) || ch == '/' || ch == '?' || ch == '#' || ch == ':' || ch == '@') {
      return std::nullopt;
    }
  }
  return ToLowerAsciiWebAuth(trimmed);
}

inline std::string NormalizeHttpsPath(const std::string& raw) {
  const std::string trimmed = TrimUri(raw);
  if (trimmed.empty()) {
    return {};
  }
  if (trimmed.front() == '/') {
    return trimmed;
  }
  return "/" + trimmed;
}

inline std::optional<WebAuthParsedUrl> ParseWebAuthUrl(const std::string& raw) {
  const std::string trimmed = TrimUri(raw);
  if (trimmed.empty() || HasControlChars(trimmed)) {
    return std::nullopt;
  }
  for (unsigned char ch : trimmed) {
    if (std::isspace(ch)) {
      return std::nullopt;
    }
  }

  auto scheme_opt = ExtractUriScheme(trimmed);
  if (!scheme_opt) {
    return std::nullopt;
  }

  WebAuthParsedUrl out;
  out.scheme = std::move(*scheme_opt);

  const size_t colon = trimmed.find(':');
  size_t pos = colon + 1;

  // Extract fragment.
  size_t hash_pos = trimmed.find('#', pos);
  size_t before_frag = (hash_pos == std::string::npos) ? trimmed.size() : hash_pos;
  if (hash_pos != std::string::npos) {
    out.fragment = trimmed.substr(hash_pos + 1);
  }

  // Extract query.
  size_t query_pos = trimmed.find('?', pos);
  if (query_pos != std::string::npos && query_pos < before_frag) {
    out.query = trimmed.substr(query_pos + 1, before_frag - query_pos - 1);
    before_frag = query_pos;
  }

  if (pos + 1 < before_frag && trimmed[pos] == '/' && trimmed[pos + 1] == '/') {
    pos += 2;
    size_t slash_pos = trimmed.find('/', pos);
    size_t auth_end = (slash_pos != std::string::npos && slash_pos < before_frag) ? slash_pos
                                                                                  : before_frag;
    std::string authority = trimmed.substr(pos, auth_end - pos);
    if (const size_t at = authority.rfind('@'); at != std::string::npos) {
      authority = authority.substr(at + 1);
    }

    if (!authority.empty() && authority.front() == '[') {
      const size_t close_bracket = authority.find(']');
      if (close_bracket == std::string::npos) {
        return std::nullopt;
      }
      out.host = ToLowerAsciiWebAuth(authority.substr(1, close_bracket - 1));
      out.is_ipv6 = true;
      if (close_bracket + 1 < authority.size()) {
        if (authority[close_bracket + 1] != ':') {
          return std::nullopt;
        }
        const std::string port_str = authority.substr(close_bracket + 2);
        if (port_str.empty()) {
          return std::nullopt;
        }
        unsigned long port_val = 0;
        for (char c : port_str) {
          if (c < '0' || c > '9') {
            return std::nullopt;
          }
          port_val = port_val * 10 + static_cast<unsigned long>(c - '0');
          if (port_val > 65535) {
            return std::nullopt;
          }
        }
        out.port = static_cast<uint16_t>(port_val);
      }
    } else {
      const size_t port_colon = authority.rfind(':');
      if (port_colon != std::string::npos) {
        out.host = ToLowerAsciiWebAuth(authority.substr(0, port_colon));
        const std::string port_str = authority.substr(port_colon + 1);
        if (port_str.empty()) {
          return std::nullopt;
        }
        unsigned long port_val = 0;
        for (char c : port_str) {
          if (c < '0' || c > '9') {
            return std::nullopt;
          }
          port_val = port_val * 10 + static_cast<unsigned long>(c - '0');
          if (port_val > 65535) {
            return std::nullopt;
          }
        }
        out.port = static_cast<uint16_t>(port_val);
      } else {
        out.host = ToLowerAsciiWebAuth(authority);
      }
    }

    if (auth_end < before_frag) {
      out.path = trimmed.substr(auth_end, before_frag - auth_end);
    } else {
      out.path = "/";
    }
  } else {
    out.path = trimmed.substr(pos, before_frag - pos);
  }

  return out;
}

inline bool ValidateWebAuthUrl(const std::string& auth_url) {
  auto parsed = ParseWebAuthUrl(auth_url);
  if (!parsed) {
    return false;
  }
  if (parsed->scheme != "http" && parsed->scheme != "https") {
    return false;
  }
  return !parsed->host.empty();
}

inline bool BuildWebAuthCallbackTarget(const std::string& callback_scheme,
                                       const std::string& https_host,
                                       const std::string& https_path,
                                       WebAuthCallbackTarget& out,
                                       std::string& error_out) {
  out = WebAuthCallbackTarget{};
  const std::string trimmed_host = TrimUri(https_host);
  if (!trimmed_host.empty()) {
    auto norm_host = NormalizeHttpsHost(trimmed_host);
    if (!norm_host) {
      error_out = "Invalid HTTPS callback host.";
      return false;
    }
    const std::string trimmed_path = TrimUri(https_path);
    if (HasControlChars(trimmed_path)) {
      error_out = "Invalid HTTPS callback path.";
      return false;
    }
    out.https_host = std::move(*norm_host);
    out.https_path = NormalizeHttpsPath(trimmed_path);
    if (!TrimUri(callback_scheme).empty()) {
      auto norm_scheme = NormalizeWebAuthScheme(callback_scheme);
      if (norm_scheme) {
        out.custom_scheme = std::move(*norm_scheme);
      }
    }
    return true;
  }

  auto norm_scheme = NormalizeWebAuthScheme(callback_scheme);
  if (!norm_scheme) {
    error_out = "Invalid or empty callback scheme.";
    return false;
  }
  out.custom_scheme = std::move(*norm_scheme);
  return true;
}

inline bool PathMatchesPrefix(const std::string& actual_path, const std::string& expected_path) {
  if (expected_path.empty() || expected_path == "/") {
    return true;
  }
  if (actual_path == expected_path) {
    return true;
  }
  if (actual_path.size() > expected_path.size() &&
      actual_path.compare(0, expected_path.size(), expected_path) == 0) {
    if (expected_path.back() == '/') {
      return true;
    }
    return actual_path[expected_path.size()] == '/';
  }
  return false;
}

inline bool MatchesWebAuthCallback(const std::string& inbound_url,
                                   const WebAuthCallbackTarget& target) {
  auto parsed = ParseWebAuthUrl(inbound_url);
  if (!parsed) {
    return false;
  }
  if (target.UseHttpsTarget()) {
    if (parsed->scheme != "https") {
      return false;
    }
    if (parsed->host != target.https_host) {
      return false;
    }
    return PathMatchesPrefix(parsed->path, target.https_path);
  }
  return !target.custom_scheme.empty() && parsed->scheme == target.custom_scheme;
}

inline int HexDigitValue(char c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F')
    return 10 + (c - 'A');
  return -1;
}

inline std::string PercentDecodeQueryComponent(const std::string& input) {
  std::string out;
  out.reserve(input.size());
  for (size_t i = 0; i < input.size(); ++i) {
    if (input[i] == '+') {
      out.push_back(' ');
    } else if (input[i] == '%' && i + 2 < input.size()) {
      const int hi = HexDigitValue(input[i + 1]);
      const int lo = HexDigitValue(input[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
      } else {
        out.push_back(input[i]);
      }
    } else {
      out.push_back(input[i]);
    }
  }
  return out;
}

// Extracts an RFC 8252 desktop loopback callback target when callback_scheme is
// "http" and auth_url contains a redirect_uri query parameter targeting
// http://127.0.0.1:<port>/..., http://localhost:<port>/..., or http://[::1]:<port>/...
inline std::optional<WebAuthLoopbackTarget> ParseLoopbackRedirectUri(
    const std::string& auth_url,
    const std::string& normalized_callback_scheme) {
  if (normalized_callback_scheme != "http") {
    return std::nullopt;
  }
  auto parsed_auth = ParseWebAuthUrl(auth_url);
  if (!parsed_auth || parsed_auth->query.empty()) {
    return std::nullopt;
  }

  std::string redirect_uri_raw;
  size_t pos = 0;
  const std::string& q = parsed_auth->query;
  while (pos <= q.size()) {
    size_t amp = q.find('&', pos);
    std::string pair = (amp == std::string::npos) ? q.substr(pos) : q.substr(pos, amp - pos);
    size_t eq = pair.find('=');
    if (eq != std::string::npos) {
      std::string key = PercentDecodeQueryComponent(pair.substr(0, eq));
      if (key == "redirect_uri") {
        redirect_uri_raw = PercentDecodeQueryComponent(pair.substr(eq + 1));
        break;
      }
    }
    if (amp == std::string::npos) {
      break;
    }
    pos = amp + 1;
  }

  if (redirect_uri_raw.empty()) {
    return std::nullopt;
  }

  auto parsed_redirect = ParseWebAuthUrl(redirect_uri_raw);
  if (!parsed_redirect || parsed_redirect->scheme != "http" || parsed_redirect->port == 0) {
    return std::nullopt;
  }

  const bool is_loopback = parsed_redirect->host == "127.0.0.1" ||
                           parsed_redirect->host == "localhost" ||
                           (parsed_redirect->is_ipv6 && parsed_redirect->host == "::1");
  if (!is_loopback) {
    return std::nullopt;
  }

  WebAuthLoopbackTarget target;
  target.host = parsed_redirect->host;
  target.is_ipv6 = parsed_redirect->is_ipv6;
  target.url_host = parsed_redirect->is_ipv6 ? ("[" + parsed_redirect->host + "]")
                                             : parsed_redirect->host;
  target.port = parsed_redirect->port;
  target.path = parsed_redirect->path.empty() ? "/" : parsed_redirect->path;
  return target;
}

#if !defined(__wasi__)
// Cancelable one-shot grace timer used for deterministic onResume / onForeground
// user-cancellation settlement on Android and OpenHarmony. Wakes immediately
// when canceled so shutdown or completion never sleeps through the grace period.
class WebAuthCancelableGraceTimer {
 public:
  WebAuthCancelableGraceTimer() = default;
  ~WebAuthCancelableGraceTimer() { Cancel(); }

  WebAuthCancelableGraceTimer(const WebAuthCancelableGraceTimer&) = delete;
  WebAuthCancelableGraceTimer& operator=(const WebAuthCancelableGraceTimer&) = delete;

  void Arm(std::chrono::milliseconds delay, std::function<void()> on_fire) {
    Cancel();
    auto state = std::make_shared<State>();
    {
      std::lock_guard<std::mutex> lock(mutex_);
      state_ = state;
      worker_ = std::thread([state, delay, fn = std::move(on_fire)]() mutable {
        std::unique_lock<std::mutex> lk(state->mutex);
        const bool canceled = state->cv.wait_for(lk, delay, [&] { return state->canceled; });
        lk.unlock();
        if (!canceled && fn) {
          fn();
        }
      });
    }
  }

  void Cancel() {
    std::shared_ptr<State> state;
    std::thread worker;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      state = std::move(state_);
      worker = std::move(worker_);
    }
    if (state) {
      {
        std::lock_guard<std::mutex> lk(state->mutex);
        state->canceled = true;
      }
      state->cv.notify_all();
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
  struct State {
    std::mutex mutex;
    std::condition_variable cv;
    bool canceled = false;
  };

  std::mutex mutex_;
  std::shared_ptr<State> state_;
  std::thread worker_;
};
#endif

}  // namespace nativeapi::detail
