#pragma once

// Portable C++17 helpers shared by mobile ProtocolHandler and UrlOpener
// implementations. Kept free of platform SDK headers so host unit tests can
// exercise URI validation, scheme classification, and cross-source inbound link
// deduplication directly under CTest.

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_set>

namespace nativeapi::detail {

inline std::string TrimUri(const std::string& raw) {
  size_t start = 0;
  while (start < raw.size() && std::isspace(static_cast<unsigned char>(raw[start]))) {
    ++start;
  }
  size_t end = raw.size();
  while (end > start && std::isspace(static_cast<unsigned char>(raw[end - 1]))) {
    --end;
  }
  return raw.substr(start, end - start);
}

inline bool HasControlChars(const std::string& value) {
  return std::any_of(value.begin(), value.end(), [](unsigned char c) {
    return c < 0x20 || c == 0x7f;
  });
}

// Extracts and lowercases the RFC 3986 scheme of a URI (e.g. "myapp", "https",
// "mailto") if the string has a valid scheme followed by ':' and non-empty
// scheme-specific content without ASCII control characters.
inline std::optional<std::string> ExtractUriScheme(const std::string& raw) {
  const std::string trimmed = TrimUri(raw);
  if (trimmed.empty() || HasControlChars(trimmed)) {
    return std::nullopt;
  }
  const size_t colon = trimmed.find(':');
  if (colon == std::string::npos || colon == 0 || colon + 1 >= trimmed.size()) {
    return std::nullopt;
  }
  std::string scheme;
  scheme.reserve(colon);
  for (size_t i = 0; i < colon; ++i) {
    unsigned char ch = static_cast<unsigned char>(trimmed[i]);
    if (ch >= 'A' && ch <= 'Z') {
      ch = static_cast<unsigned char>(ch - 'A' + 'a');
    }
    const bool alpha = (ch >= 'a' && ch <= 'z');
    const bool other = (ch >= '0' && ch <= '9') || ch == '+' || ch == '-' || ch == '.';
    if (!alpha && (i == 0 || !other)) {
      return std::nullopt;
    }
    scheme.push_back(static_cast<char>(ch));
  }
  return scheme;
}

// True for valid inbound custom-scheme deep links (e.g. "myapp://detail?id=1")
// and associated-domain HTTPS/HTTP links (Android App Links, iOS Universal
// Links, OpenHarmony App Linking).
inline bool IsValidInboundUri(const std::string& raw) {
  return ExtractUriScheme(raw).has_value();
}

// System schemes that use opaque/non-authority URIs (no "//hostname") and
// require startAbility fallback rather than hostname-checked openLink on
// OpenHarmony.
inline bool IsNonAuthoritySystemScheme(const std::string& lower_scheme) {
  return lower_scheme == "mailto" || lower_scheme == "tel" || lower_scheme == "sms" ||
         lower_scheme == "smsto" || lower_scheme == "mms" || lower_scheme == "mmsto" ||
         lower_scheme == "geo";
}

enum class InboundLinkSource {
  Runtime = 0,
  HostBridge = 1,
};

// Idempotent cross-source deduplicator for mobile hosts where both the native
// runtime seam (android_runtime / ios_runtime / ohos_runtime) and an external
// host bridge (e.g. Flutter protocol_handler plugin) may forward the exact same
// inbound launch or warm deep link.
//
// Rules:
// - Launch links (`is_launch == true`): an exact-matching launch URL is
//   delivered at most once across both sources regardless of arrival delay.
// - Warm links (`is_launch == false`): if source A delivered `url` within
//   `dedup_window_ms`, a matching delivery from the *other* source B consumes
//   that pending record and is suppressed. Repeated deliveries from the *same*
//   source are never suppressed so rapid legitimate re-activations still fire.
class InboundLinkDeduplicator {
 public:
  static constexpr int64_t kDefaultWindowMs = 500;
  static constexpr size_t kMaxRecentEntries = 64;

  explicit InboundLinkDeduplicator(int64_t dedup_window_ms = kDefaultWindowMs)
      : dedup_window_ms_(dedup_window_ms) {}

  static int64_t SteadyNowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
  }

  bool ShouldDeliver(InboundLinkSource source,
                     const std::string& url,
                     bool is_launch,
                     int64_t now_ms = SteadyNowMs()) {
    if (url.empty()) {
      return false;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (is_launch) {
      if (delivered_launch_urls_.find(url) != delivered_launch_urls_.end()) {
        return false;
      }
      delivered_launch_urls_.insert(url);
      return true;
    }

    // Prune expired entries.
    while (!recent_.empty() && (now_ms - recent_.front().timestamp_ms) > dedup_window_ms_) {
      recent_.pop_front();
    }

    // Suppress only if the *other* source delivered the exact same URL within
    // the deduplication window, consuming the pairing so subsequent bursts work.
    for (auto it = recent_.begin(); it != recent_.end(); ++it) {
      if (it->source != source && it->url == url) {
        recent_.erase(it);
        return false;
      }
    }

    if (recent_.size() >= kMaxRecentEntries) {
      recent_.pop_front();
    }
    recent_.push_back(RecentEntry{source, url, now_ms});
    return true;
  }

  void Reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    delivered_launch_urls_.clear();
    recent_.clear();
  }

 private:
  struct RecentEntry {
    InboundLinkSource source;
    std::string url;
    int64_t timestamp_ms;
  };

  int64_t dedup_window_ms_;
  mutable std::mutex mutex_;
  std::unordered_set<std::string> delivered_launch_urls_;
  std::deque<RecentEntry> recent_;
};

}  // namespace nativeapi::detail
