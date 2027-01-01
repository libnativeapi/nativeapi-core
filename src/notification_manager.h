#pragma once

#include <climits>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "foundation/event_emitter.h"

namespace nativeapi {

/** @brief Start menu shortcut handling for unpackaged Windows apps. */
enum class NotificationShortcutPolicy {
  /** Create a missing shortcut or update its application ID. */
  RequireCreate,
  /** Require a matching shortcut without modifying it. */
  RequireNoCreate,
  /** Use the supplied application ID without checking the shortcut. */
  Ignore,
};

/** @brief Reason reported by the desktop notification service. */
enum class NotificationCloseReason {
  /** Programmatic removal or no specific reason supplied. */
  Unknown,
  /** The user dismissed the notification. */
  UserCanceled,
  /** The notification expired. */
  TimedOut,
};

/** @brief Authorization state for system notifications. */
enum class NotificationPermissionStatus {
  /** Authorization has not yet been requested. */
  NotDetermined,
  /** Notifications are authorized. */
  Granted,
  /** Notifications were denied by the user or system settings. */
  Denied,
  /** Notifications are permanently denied and must be enabled in system settings. */
  PermanentlyDenied,
  /** Quiet provisional notification delivery is authorized (e.g. iOS). */
  Provisional,
  /** Notification permissions are not supported on this platform. */
  Unsupported,
};

/** @brief Options for requesting notification authorization. */
struct NotificationPermissionOptions {
  /** Request permission to display visual alerts or banners. */
  bool allow_alert = true;
  /** Request permission to play notification sounds. */
  bool allow_sound = true;
  /** Request permission to update the application icon badge. */
  bool allow_badge = true;
  /** Request quiet provisional delivery where supported (iOS). */
  bool allow_provisional = false;
};

/** @brief Result of a notification permission query or request.
 * Value wrapper required by codegen (avoids bare scalar Enum callback C++ type mismatch).
 */
struct NotificationPermissionResult {
  /** Resolved notification authorization status. */
  NotificationPermissionStatus status = NotificationPermissionStatus::NotDetermined;
};

/** @brief Importance level for a notification channel or slot. */
enum class NotificationImportance {
  /** Default importance (makes sound and appears in the notification shade). */
  Default,
  /** Minimal importance (no sound, does not appear in the status bar). */
  Min,
  /** Low importance (no sound). */
  Low,
  /** High importance (makes sound and peeks as a heads-up notification). */
  High,
};

/** @brief Configuration for a notification channel (Android) or slot (OpenHarmony). */
struct NotificationChannel {
  /** Stable non-empty UTF-8 channel identifier. */
  std::string id;
  /** Non-empty user-visible channel display name. */
  std::string name;
  /** Optional user-visible channel description. */
  std::string description;
  /** Importance level for notifications posted to this channel. */
  NotificationImportance importance = NotificationImportance::Default;
  /** Whether notifications on this channel play sound by default. */
  bool enable_sound = true;
  /** Whether notifications on this channel trigger vibration where supported. */
  bool enable_vibration = true;
  /** Whether notifications on this channel can display application icon badges. */
  bool show_badge = true;
};

/** @brief Structured local notification request. */
struct NotificationRequest {
  /** Non-empty UTF-8 replacement key used for deduplication, removal, and events. */
  std::string tag;
  /** Primary notification title. */
  std::string title;
  /** Optional secondary title or subtitle. */
  std::string subtitle;
  /** Notification body text. */
  std::string body;
  /** Target channel identifier registered via RegisterChannel (Android / OpenHarmony). */
  std::string channel_id;
  /** UTF-8 application payload (e.g. JSON or route URI) echoed back on activation. */
  std::string payload;
  /** Action button labels in zero-based activation order. */
  std::vector<std::string> actions;
  /** Requests suppression of the notification sound. */
  bool is_silent = false;
  /** Badge count >= 0 to apply, or -1 to leave unchanged. */
  int badge_number = -1;
  /** Delivery delay in milliseconds (0 = post immediately). */
  int64_t delay_ms = 0;
};

/** @brief Base event for system notifications. */
class NotificationEvent : public Event {
 public:
  std::string GetTypeName() const override { return "NotificationEvent"; }
};

/** @brief A click on the notification or an action button. */
class NotificationActivatedEvent : public NotificationEvent {
 public:
  explicit NotificationActivatedEvent(const std::string& argument) : argument_(argument) {
    auto hex_value = [](char c) -> int {
      if (c >= '0' && c <= '9')
        return c - '0';
      if (c >= 'a' && c <= 'f')
        return 10 + (c - 'a');
      if (c >= 'A' && c <= 'F')
        return 10 + (c - 'A');
      return -1;
    };
    auto decode = [&](const std::string& input) -> std::string {
      std::string out;
      out.reserve(input.size());
      for (size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '%' && i + 2 < input.size()) {
          int hi = hex_value(input[i + 1]);
          int lo = hex_value(input[i + 2]);
          if (hi >= 0 && lo >= 0) {
            out += static_cast<char>((hi << 4) | lo);
            i += 2;
            continue;
          }
        }
        out += input[i];
      }
      return out;
    };
    bool is_button = false;
    bool has_index = false;
    int parsed_index = 0;
    size_t pos = 0;
    while (pos <= argument.size()) {
      size_t end = argument.find_first_of("&;", pos);
      if (end == std::string::npos)
        end = argument.size();
      std::string part = argument.substr(pos, end - pos);
      size_t eq = part.find('=');
      if (eq != std::string::npos) {
        std::string key = part.substr(0, eq);
        std::string val = part.substr(eq + 1);
        if (key == "tag") {
          tag_ = decode(val);
        } else if (key == "action") {
          is_button = (val == "button");
        } else if (key == "index") {
          int parsed = 0;
          bool valid = !val.empty();
          for (char c : val) {
            if (c < '0' || c > '9') {
              valid = false;
              break;
            }
            const int digit = c - '0';
            if (parsed > (INT_MAX - digit) / 10) {
              valid = false;
              break;
            }
            parsed = parsed * 10 + digit;
          }
          if (valid) {
            has_index = true;
            parsed_index = parsed;
          }
        }
      }
      if (end == argument.size())
        break;
      pos = end + 1;
    }
    if (is_button) {
      action_index_ = has_index ? parsed_index : 0;
    }
  }
  NotificationActivatedEvent(const std::string& argument,
                             const std::string& tag,
                             int action_index,
                             const std::string& payload)
      : argument_(argument), tag_(tag), action_index_(action_index), payload_(payload) {}
  /** @brief Returns URL query parameters tag and action (open or button).
   * Buttons after the first include a zero-based index. A missing index means zero.
   */
  std::string GetArgument() const { return argument_; }
  /** @brief Returns the notification tag associated with this activation. */
  std::string GetTag() const { return tag_; }
  /** @brief Returns -1 for a tap on the notification body, or 0..N-1 for an action button. */
  int GetActionIndex() const { return action_index_; }
  /** @brief Returns the custom UTF-8 payload supplied when posting the notification. */
  std::string GetPayload() const { return payload_; }
  std::string GetTypeName() const override { return "NotificationActivatedEvent"; }

 private:
  std::string argument_;
  std::string tag_;
  int action_index_ = -1;
  std::string payload_;
};

/** @brief The system notification service accepted a notification. Settings may suppress its banner. */
class NotificationShownEvent : public NotificationEvent {
 public:
  explicit NotificationShownEvent(const std::string& tag) : tag_(tag) {}
  std::string GetTag() const { return tag_; }
  std::string GetTypeName() const override { return "NotificationShownEvent"; }

 private:
  std::string tag_;
};

/** @brief A notification was removed or the service reported a dismissal. */
class NotificationClosedEvent : public NotificationEvent {
 public:
  NotificationClosedEvent(const std::string& tag, NotificationCloseReason reason)
      : tag_(tag), reason_(reason) {}
  std::string GetTag() const { return tag_; }
  NotificationCloseReason GetReason() const { return reason_; }
  std::string GetTypeName() const override { return "NotificationClosedEvent"; }

 private:
  std::string tag_;
  NotificationCloseReason reason_;
};

/** @brief Asynchronous authorization or delivery failed. */
class NotificationFailedEvent : public NotificationEvent {
 public:
  NotificationFailedEvent(const std::string& tag, const std::string& message)
      : tag_(tag), message_(message) {}
  std::string GetTag() const { return tag_; }
  std::string GetMessage() const { return message_; }
  std::string GetTypeName() const override { return "NotificationFailedEvent"; }

 private:
  std::string tag_;
  std::string message_;
};

/**
 * @brief Posts system notifications across desktop and mobile platforms. Subscribe before
 * initialization to receive cold-launch activation events.
 * Desktop calls belong on the UI thread. Events and async callbacks use the main dispatcher.
 * @code
 * auto& manager = nativeapi::NotificationManager::GetInstance();
 * if (manager.Initialize()) {
 *   nativeapi::NotificationRequest request;
 *   request.tag = "export";
 *   request.title = "Export finished";
 *   request.body = "Report.pdf";
 *   request.actions = {"Open"};
 *   manager.PostAsync(request, [](bool ok) {});
 * }
 * @endcode
 * @note Platform availability:
 * - macOS: ✅ UserNotifications in an application bundle.
 * - Windows: ✅ Windows 10+ toasts and Windows App SDK notifications.
 * - Linux: ✅ org.freedesktop.Notifications on the session bus with a GLib main loop.
 * - Android: ✅ NotificationManager, NotificationChannel, runtime POST_NOTIFICATIONS permission,
 *   AlarmManager delayed delivery, and PendingIntent activation via NativeApiHost.
 * - iOS: ✅ UNUserNotificationCenter with delegate proxy chaining, dynamic action categories,
 *   provisional/alert/sound/badge permissions, and time-interval triggers.
 * - OpenHarmony: ✅ @ohos.notificationManager, NotificationSlot, WantAgent activation, and
 *   non-blocking Promise-based async APIs after host context attachment.
 */
class NotificationManager : public EventEmitter<NotificationEvent> {
 public:
  static NotificationManager& GetInstance();
  /** @return False if the platform backend is unavailable. Does not check user permission. */
  static bool IsSupported();
  ~NotificationManager();
  NotificationManager(const NotificationManager&) = delete;
  NotificationManager& operator=(const NotificationManager&) = delete;
  NotificationManager(NotificationManager&&) = delete;
  NotificationManager& operator=(NotificationManager&&) = delete;

  /** @brief Registers activation delivery with the host identity.
   * @return False on registration failure or OpenHarmony authorization denial.
   */
  bool Initialize();
  /** @brief Sets up desktop notifications for the current process.
   * @param app_name Display name and Windows application ID.
   * @param shortcut_policy How to handle the per-user Start menu shortcut.
   * @return False on unsupported platforms or setup failure.
   * @note Platform availability:
   * - macOS: ✅ Uses the bundle identity. Both arguments are ignored.
   * - Windows: ✅ Uses Windows.UI.Notifications with in-process activation.
   * - Linux: ✅ Uses app_name. Ignores shortcut_policy.
   * - Android: ⚠️ Delegates to Initialize(). Both arguments are ignored.
   * - iOS: ⚠️ Delegates to Initialize(). Both arguments are ignored.
   * - OpenHarmony: ❌ Use Initialize instead.
   */
  bool InitializeForApp(const std::string& app_name, NotificationShortcutPolicy shortcut_policy);
  /** @brief Releases registration before stopping the UI loop. Delivered notifications remain. */
  void Shutdown();
  /** @brief Queries the current notification authorization status without prompting the user.
   * @param callback Invoked asynchronously on the main dispatcher with the current status.
   * @note Platform availability:
   * - macOS: ✅ Queries UNUserNotificationCenter notification settings.
   * - Windows: ✅ Queries ToastNotifier / AppNotificationManager setting.
   * - Linux: ⚠️ Reports Granted when the notification backend is supported.
   * - Android: ✅ Checks POST_NOTIFICATIONS on API 33+ and areNotificationsEnabled() on all levels.
   * - iOS: ✅ Queries UNUserNotificationCenter notification settings.
   * - OpenHarmony: ✅ Non-blocking query via notificationManager.isNotificationEnabled().
   */
  void GetPermissionStatusAsync(
      std::function<void(const NotificationPermissionResult&)> callback) const;
  /** @brief Requests notification authorization from the user asynchronously.
   * @param options Requested notification capabilities (alert, sound, badge, provisional).
   * @param callback Invoked asynchronously on the main dispatcher with the resulting status.
   * @note Platform availability:
   * - macOS: ✅ Requests UNUserNotificationCenter authorization with the specified options.
   * - Windows: ⚠️ No runtime prompt; reports current permission status.
   * - Linux: ⚠️ No runtime prompt; reports current permission status.
   * - Android: ✅ Requests POST_NOTIFICATIONS dynamically on API 33+; reports enabled state on API < 33.
   * - iOS: ✅ Requests UNUserNotificationCenter authorization with alert/sound/badge/provisional options.
   * - OpenHarmony: ✅ Non-blocking request via notificationManager.requestEnableNotification(context).
   */
  void RequestPermissionAsync(
      const NotificationPermissionOptions& options,
      std::function<void(const NotificationPermissionResult&)> callback);
  /** @brief Registers or updates a notification channel (Android) or slot (OpenHarmony).
   * @param channel Channel configuration with a non-empty id and name.
   * @return False if the channel configuration is invalid or native registration fails.
   * @note Platform availability:
   * - macOS: ⚠️ Validates parameters and returns true (no native channel concept).
   * - Windows: ⚠️ Validates parameters and returns true (no native channel concept).
   * - Linux: ⚠️ Validates parameters, records importance for urgency hints, and returns true.
   * - Android: ✅ Creates a system NotificationChannel on API 26+; records locally on API < 26.
   * - iOS: ⚠️ Validates parameters and returns true (no native channel concept).
   * - OpenHarmony: ✅ Records channel mapping and registers NotificationSlot via addSlot().
   */
  bool RegisterChannel(const NotificationChannel& channel);
  /** @brief Posts or schedules a structured local notification asynchronously.
   * @param request Notification content, channel, payload, actions, badge, and optional delay.
   * @param callback Invoked asynchronously on the main dispatcher with true if accepted/scheduled,
   *   or false if validation or native submission failed.
   * @note Platform availability:
   * - macOS: ✅ Supports up to four actions, payload, badge, and time-interval delay.
   * - Windows: ✅ Supports up to five actions, payload, and delayed timer scheduling.
   * - Linux: ✅ Supports actions, payload, urgency from channel, and GLib timeout delay.
   * - Android: ✅ Supports channels, actions, payload, badge, and AlarmManager delayed scheduling.
   * - iOS: ✅ Supports up to four actions, payload, badge, and UNTimeIntervalNotificationTrigger.
   * - OpenHarmony: ✅ Supports slots, WantAgent actions, payload, badge, and delayed scheduling.
   */
  void PostAsync(const NotificationRequest& request, std::function<void(bool)> callback);
  /** @brief Shows a notification with an optional button. An empty label omits it.
   * @param tag Replacement key. WinUI 3 accepts 1-16 ASCII letters, digits, underscores or
   * hyphens. OpenHarmony requires 1-192 UTF-8 bytes without NUL and nonempty title/message.
   * @return False on synchronous failure. macOS and iOS report delivery asynchronously.
   */
  bool Show(const std::string& title,
            const std::string& message,
            const std::string& tag,
            const std::string& button_label);
  /** @brief Posts or replaces a local notification after Initialize / InitializeForApp.
   * @param tag Nonempty UTF-8 replacement key, also used by Remove and events.
   * @param is_silent Requests suppression of the notification sound.
   * @param actions Button labels in zero-based activation order.
   * @return False on immediate failure. Observe shown and failed events for delivery.
   * @note Platform availability:
   * - macOS: ✅ Up to four actions. Dismissal callbacks depend on the system.
   * - Windows: ✅ Up to five actions. Use InitializeForApp for the desktop toast backend.
   * - Linux: ⚠️ Subtitle precedes the body. Actions and sound depend on the server.
   * - Android: ✅ Posts through the default notification channel.
   * - iOS: ✅ Up to four actions via UNUserNotificationCenter.
   * - OpenHarmony: ✅ Non-blocking post via @ohos.notificationManager.
   */
  bool ShowLocal(const std::string& tag,
                 const std::string& title,
                 const std::string& subtitle,
                 const std::string& message,
                 bool is_silent,
                 const std::vector<std::string>& actions);
  /** @brief Removes a pending or delivered notification by tag.
   * @return False on native failure.
   */
  bool Remove(const std::string& tag);
  /** @brief Removes all pending and delivered notifications posted by this application.
   * @return False if the manager is not initialized or native removal fails.
   */
  bool RemoveAll();
  /** @brief Returns the most recent synchronous failure message.
   * C callers release the returned string with free_c_str().
   */
  std::string GetLastError() const;

 private:
  NotificationManager();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};
}  // namespace nativeapi
