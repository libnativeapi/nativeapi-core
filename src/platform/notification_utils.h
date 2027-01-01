#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "../notification_manager.h"

namespace nativeapi::detail {
inline std::vector<std::string> NotificationButtons(const std::string& label) {
  if (label.empty())
    return {};
  return {label};
}

// Keep the original single-button activation argument intact. Encode UTF-8
// bytes, including '+' and '&', so arbitrary identifiers round-trip as queries.
inline std::string NotificationArgument(const std::string& tag, int index = -1) {
  constexpr char hex[] = "0123456789ABCDEF";
  std::string value = "tag=";
  for (unsigned char c : tag) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
        c == '_' || c == '.') {
      value += c;
    } else {
      value += '%';
      value += hex[c >> 4];
      value += hex[c & 15];
    }
  }
  value += index < 0 ? "&action=open" : "&action=button";
  if (index > 0)
    value += "&index=" + std::to_string(index);
  return value;
}

inline std::unique_ptr<NotificationActivatedEvent> MakeActivatedEvent(
    const std::string& tag,
    int action_index = -1,
    const std::string& payload = {}) {
  return std::make_unique<NotificationActivatedEvent>(
      NotificationArgument(tag, action_index), tag, action_index, payload);
}

inline bool HasEmbeddedNul(const std::string& value) {
  return value.find('\0') != std::string::npos;
}

inline bool ValidateNotificationChannel(const NotificationChannel& channel, std::string& error) {
  if (channel.id.empty() || HasEmbeddedNul(channel.id)) {
    error = "Notification channel requires a non-empty id without NUL characters";
    return false;
  }
  if (channel.name.empty() || HasEmbeddedNul(channel.name)) {
    error = "Notification channel requires a non-empty name without NUL characters";
    return false;
  }
  if (HasEmbeddedNul(channel.description)) {
    error = "Notification channel description must not contain NUL characters";
    return false;
  }
  return true;
}

inline bool ValidateNotificationRequest(const NotificationRequest& request,
                                        size_t max_actions,
                                        std::string& error) {
  if (request.tag.empty() || HasEmbeddedNul(request.tag)) {
    error = "Notification request requires a non-empty tag without NUL characters";
    return false;
  }
  if (HasEmbeddedNul(request.title) || HasEmbeddedNul(request.subtitle) ||
      HasEmbeddedNul(request.body) || HasEmbeddedNul(request.channel_id) ||
      HasEmbeddedNul(request.payload)) {
    error = "Notification request fields must not contain NUL characters";
    return false;
  }
  if (request.delay_ms < 0) {
    error = "Notification delay_ms must be non-negative";
    return false;
  }
  if (request.badge_number < -1) {
    error = "Notification badge_number must be -1 or non-negative";
    return false;
  }
  if (max_actions != std::numeric_limits<size_t>::max() && request.actions.size() > max_actions) {
    error = "Notification action count exceeds platform limit of " + std::to_string(max_actions);
    return false;
  }
  for (const auto& action : request.actions) {
    if (action.empty() || HasEmbeddedNul(action)) {
      error = "Notification actions require non-empty labels without NUL characters";
      return false;
    }
  }
  return true;
}

inline int NotificationHashId(const std::string& key) {
  uint32_t hash = 2166136261u;
  for (unsigned char c : key) {
    hash ^= c;
    hash *= 16777619u;
  }
  return static_cast<int>(hash & 0x7FFFFFFFu);
}
}  // namespace nativeapi::detail
