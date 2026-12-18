#pragma once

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

/** @brief Base event for system notifications. */
class NotificationEvent : public Event {
 public:
  std::string GetTypeName() const override { return "NotificationEvent"; }
};

/** @brief A click on the notification or an action button. */
class NotificationActivatedEvent : public NotificationEvent {
 public:
  explicit NotificationActivatedEvent(const std::string& argument) : argument_(argument) {}
  /** @brief Returns URL query parameters tag and action (open or button).
   * Buttons after the first include a zero-based index. A missing index means zero.
   */
  std::string GetArgument() const { return argument_; }
  std::string GetTypeName() const override { return "NotificationActivatedEvent"; }

 private:
  std::string argument_;
};

/** @brief The desktop service accepted a notification. Settings may suppress its banner. */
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
 * @brief Posts system notifications. Subscribe before initialization for activation events.
 * Desktop calls belong on the UI thread. Events use the main dispatcher.
 * @code
 * auto& manager = nativeapi::NotificationManager::GetInstance();
 * if (manager.InitializeForApp("Editor", nativeapi::NotificationShortcutPolicy::RequireCreate))
 *   manager.ShowLocal("export", "Export finished", "", "Report.pdf", false, {"Open"});
 * @endcode
 * @note Platform availability:
 * - macOS: ✅ UserNotifications in an application bundle. First show requests permission.
 * - Windows: ✅ Windows 10+ toasts. Initialize also supports Windows App SDK cold activation
 *   in WinUI 3 builds on the main STA.
 * - Linux: ✅ org.freedesktop.Notifications on the session bus with a GLib main loop.
 * - Android: ❌ Not implemented in this native layer.
 * - iOS: ❌ Not implemented.
 * - OpenHarmony: ⚠️ Initialize, Show and Remove use notificationManager and WantAgent after
 *   host context attachment. Forward onCreate/onNewWant through the private OHOS bridge.
 *   Calls require a worker and the running ArkTS UI loop. Only activation events are supported.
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
   * - Android: ❌ Returns false.
   * - iOS: ❌ Returns false.
   * - OpenHarmony: ❌ Use Initialize instead.
   */
  bool InitializeForApp(const std::string& app_name, NotificationShortcutPolicy shortcut_policy);
  /** @brief Releases registration before stopping the UI loop. Delivered notifications remain. */
  void Shutdown();
  /** @brief Shows a notification with an optional button. An empty label omits it.
   * @param tag Replacement key. WinUI 3 accepts 1-16 ASCII letters, digits, underscores or
   * hyphens. OpenHarmony requires 1-192 UTF-8 bytes without NUL and nonempty title/message.
   * @return False on synchronous failure. macOS reports delivery asynchronously.
   */
  bool Show(const std::string& title,
            const std::string& message,
            const std::string& tag,
            const std::string& button_label);
  /** @brief Posts or replaces a desktop notification after InitializeForApp.
   * @param tag Nonempty UTF-8 replacement key, also used by Remove and events.
   * @param is_silent Requests suppression of the notification sound.
   * @param actions Button labels in zero-based activation order.
   * @return False on immediate failure. Observe shown and failed events for delivery.
   * @note Platform availability:
   * - macOS: ✅ Up to four actions. Dismissal callbacks depend on the system.
   * - Windows: ✅ Up to five actions. Use InitializeForApp for the desktop toast backend.
   * - Linux: ⚠️ Subtitle precedes the body. Actions and sound depend on the server.
   * - Android: ❌ Returns false.
   * - iOS: ❌ Returns false.
   * - OpenHarmony: ❌ Use Show instead.
   */
  bool ShowLocal(const std::string& tag,
                 const std::string& title,
                 const std::string& subtitle,
                 const std::string& message,
                 bool is_silent,
                 const std::vector<std::string>& actions);
  /** @brief Removes a notification by tag.
   * @return False on native failure.
   */
  bool Remove(const std::string& tag);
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
