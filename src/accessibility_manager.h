#pragma once

#include <memory>
#include <string>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

/**
 * @brief Availability and enabled state of a boolean accessibility preference.
 *
 * Distinguishes a preference that is explicitly disabled from one that cannot
 * be queried on the current platform or environment.
 */
enum class AccessibilityPreferenceState {
  /** The preference cannot be queried on this platform or environment. */
  Unavailable,
  /** The preference was queried and is currently disabled. */
  Disabled,
  /** The preference was queried and is currently enabled. */
  Enabled
};

/**
 * @brief Snapshot of system display accessibility preferences.
 *
 * Boolean preferences use AccessibilityPreferenceState so callers can
 * distinguish Disabled from Unavailable. Text scale is reported via
 * has_text_scale together with text_scale (1.0 = 100% baseline scale).
 */
struct AccessibilityDisplayPreferences {
  /** Whether increased contrast / high contrast is enabled. */
  AccessibilityPreferenceState increase_contrast =
      AccessibilityPreferenceState::Unavailable;
  /** Whether reduced transparency is enabled. */
  AccessibilityPreferenceState reduce_transparency =
      AccessibilityPreferenceState::Unavailable;
  /** Whether reduced motion / disabled animations is enabled. */
  AccessibilityPreferenceState reduce_motion =
      AccessibilityPreferenceState::Unavailable;
  /** Whether text_scale was successfully queried from the system. */
  bool has_text_scale = false;
  /** System text scale multiplier (1.0 = 100%), or 0.0 when has_text_scale is false. */
  double text_scale = 0.0;
};

/**
 * @brief Base class for accessibility manager events.
 */
class AccessibilityEvent : public Event {
 public:
  AccessibilityEvent() = default;
  virtual ~AccessibilityEvent() = default;
  std::string GetTypeName() const override { return "AccessibilityEvent"; }
};

/**
 * @brief Event emitted when system display accessibility preferences change.
 *
 * Delivered on the main/UI thread in listener registration order. Multiple
 * observers can subscribe and independently unsubscribe through
 * AccessibilityManager::AddListener() and AccessibilityManager::RemoveListener().
 */
class AccessibilityDisplayPreferencesChangedEvent : public AccessibilityEvent {
 public:
  explicit AccessibilityDisplayPreferencesChangedEvent(
      AccessibilityDisplayPreferences preferences)
      : preferences_(preferences) {}

  /**
   * @brief Gets the updated snapshot of display accessibility preferences.
   * @return Current AccessibilityDisplayPreferences snapshot.
   */
  AccessibilityDisplayPreferences GetPreferences() const { return preferences_; }

  std::string GetTypeName() const override {
    return "AccessibilityDisplayPreferencesChangedEvent";
  }

 private:
  AccessibilityDisplayPreferences preferences_;
};

/**
 * @brief Priority level for an accessibility announcement.
 *
 * Controls how assistive technologies schedule spoken or braille output
 * relative to ongoing speech.
 */
enum class AccessibilityAnnouncementPriority {
  /**
   * Normal (polite) priority; queued after current speech where supported.
   * - macOS: NSAccessibilityPriorityMedium
   * - Windows: NotificationProcessing_All
   * - Linux: GTK_ACCESSIBLE_ANNOUNCEMENT_PRIORITY_MEDIUM (GTK 4.14+)
   */
  Normal,

  /**
   * High (assertive) priority; interrupts current speech where supported.
   * - macOS: NSAccessibilityPriorityHigh
   * - Windows: NotificationProcessing_ImportantMostRecent
   * - Linux: GTK_ACCESSIBLE_ANNOUNCEMENT_PRIORITY_HIGH (GTK 4.14+)
   */
  High
};

/**
 * @class AccessibilityManager
 * @brief A singleton class that manages system accessibility features
 *
 * The AccessibilityManager provides a centralized interface for managing
 * accessibility functionality across the system. It follows the singleton
 * pattern to ensure only one instance exists throughout the application
 * lifecycle, providing consistent state management for accessibility features.
 *
 * Key responsibilities:
 * - Enable/disable system accessibility features
 * - Query accessibility state
 * - Provide thread-safe access to accessibility functionality
 *
 * Usage example:
 * @code
 * AccessibilityManager& manager = AccessibilityManager::GetInstance();
 * manager.Enable();
 * bool enabled = manager.IsEnabled();
 * @endcode
 *
 * @note Platform availability:
 * - macOS: ✅ Requests and queries this process's Accessibility trust (compiled out when
 *   NATIVEAPI_APP_STORE is defined: Enable() is a no-op and IsEnabled() returns false, while
 *   OpenPermissionSettings(), GetDisplayPreferences(), and Announce() remain available).
 * - Windows: ⚠️ Enable is a no-op; IsEnabled currently reports true.
 * - Linux: ⚠️ Initializes GTK; queries AT-SPI/environment/Orca heuristics.
 * - Android: ⚠️ Queries AccessibilityManager.isTouchExplorationEnabled(); Enable is a no-op.
 * - iOS: ⚠️ Queries UIAccessibilityIsVoiceOverRunning(); Enable is a no-op.
 * - OpenHarmony: ⚠️ Queries enabled system accessibility extensions; Enable is
 *   unavailable to normal applications and is a no-op.
 */
class AccessibilityManager : public EventEmitter<AccessibilityEvent> {
 public:
  /**
   * @brief Gets the singleton instance of AccessibilityManager
   * @return Reference to the singleton instance
   *
   * This method provides thread-safe access to the singleton instance.
   * The instance is created on first access and remains alive for the
   * duration of the application.
   */
  static AccessibilityManager& GetInstance();

  /**
   * @brief Virtual destructor
   *
   * Ensures proper cleanup of resources when the manager is destroyed.
   * Note: In singleton pattern, this is typically called only at application
   * shutdown.
   */
  virtual ~AccessibilityManager();

  // Delete copy and move operations to prevent copies
  AccessibilityManager(const AccessibilityManager&) = delete;
  AccessibilityManager& operator=(const AccessibilityManager&) = delete;
  AccessibilityManager(AccessibilityManager&&) = delete;
  AccessibilityManager& operator=(AccessibilityManager&&) = delete;

  /**
   * @brief Enables system accessibility features
   *
   * Activates accessibility functionality across the system. This method
   * should be called to make accessibility features available to users.
   * The operation is idempotent - calling it multiple times has the same
   * effect as calling it once.
   *
   * @note This operation may require system permissions depending on the
   *       platform implementation.
   * @note On OpenHarmony this is a no-op: enabling an accessibility extension
   * requires a system-only API and WRITE_ACCESSIBILITY_CONFIG. Calling this
   * method does not change the state reported by IsEnabled().
   */
  void Enable();

  /**
   * @brief Checks if accessibility features are currently enabled
   * @return true if accessibility is enabled, false otherwise
   *
   * This method provides a quick way to query the current state of
   * accessibility features without modifying the system state.
   * @note On OpenHarmony this queries whether any accessibility extension is
   * enabled in the system, through isOpenAccessibilitySync. It requires the
   * initialized ArkTS UI environment; worker calls marshal to that environment.
   * Before initialization or if the SDK query fails, it returns false. This is
   * distinct from screen-reader, touch-guide or application trust status.
   */
  bool IsEnabled();

  /**
   * @brief Opens the system accessibility permission / settings pane without
   * triggering a native trust prompt dialog.
   * @return true if the system settings surface was launched; false if
   *         unsupported or launch failed.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Opens System Settings -> Privacy & Security -> Accessibility (safe for Mac App Store builds)
   * - Windows: ✅ Fully supported - Opens Windows Accessibility settings (ms-settings:easeofaccess)
   * - Linux: ⚠️ Conditional - Launches the desktop accessibility settings panel when available; returns false headless
   * - Android: ❌ Not applicable - Always returns false
   * - iOS: ❌ Not applicable - Always returns false
   * - OpenHarmony: ❌ Not applicable - Always returns false
   */
  bool OpenPermissionSettings();

  /**
   * @brief Checks whether reading system display accessibility preferences is
   * supported on this platform and environment.
   * @return true if at least one display accessibility preference can be
   *         queried on the current platform; false otherwise.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Reads NSWorkspace accessibility display properties and observes NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification
   * - Windows: ✅ Fully supported - Reads SystemParametersInfo (High Contrast, Client Area Animation) and registry settings (EnableTransparency, TextScaleFactor) with registry change notifications
   * - Linux: ⚠️ Conditional - Reads and observes GNOME GSettings (high-contrast, enable-animations, text-scaling-factor) with GtkSettings fallback
   * - Android: ✅ Supported - Reads Configuration.fontScale, Settings.Global.ANIMATOR_DURATION_SCALE, contrast settings, and observes Configuration changes
   * - iOS: ✅ Fully supported - Reads UIAccessibility display preferences and Dynamic Type UIFontMetrics scale, observing system notifications
   * - OpenHarmony: ⚠️ Partial - Reads context.config.fontSizeScale and observes onConfigurationUpdate
   */
  static bool IsDisplayPreferencesSupported();

  /**
   * @brief Reads the current system display accessibility preferences.
   * @return Snapshot of increase_contrast, reduce_transparency, reduce_motion,
   *         and text_scale. Fields that cannot be queried on the current
   *         platform report AccessibilityPreferenceState::Unavailable (or
   *         has_text_scale = false with text_scale = 0.0).
   *
   * Subscribe to AccessibilityDisplayPreferencesChangedEvent via AddListener()
   * to observe live changes. Notifications are delivered on the main/UI thread
   * in listener registration order and can be independently unsubscribed via
   * RemoveListener().
   *
   * @see IsDisplayPreferencesSupported() for platform availability.
   */
  AccessibilityDisplayPreferences GetDisplayPreferences() const;

  /**
   * @brief Checks whether accessibility announcements are supported on this
   * platform and backend.
   * @return true if Announce() can dispatch announcements on the current
   * platform/backend; false otherwise.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Uses AppKit NSAccessibilityAnnouncementRequestedNotification
   * - Windows: ✅ Fully supported - Uses UI Automation UiaRaiseNotificationEvent (Windows 10 1709+)
   * - Linux: ⚠️ Conditional - Uses gtk_accessible_announce on GTK 4.14+ (or ATK notification signal on GTK 3)
   * - Android: ✅ Supported - Uses View.announceForAccessibility / AccessibilityManager.sendAccessibilityEvent
   * - iOS: ✅ Fully supported - Uses UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, ...)
   * - OpenHarmony: ✅ Supported - Uses @ohos.accessibility sendAccessibilityEvent("announceForAccessibility")
   */
  static bool IsAnnouncementSupported();

  /**
   * @brief Posts a text announcement to active assistive technologies without
   * moving input focus.
   *
   * Use this method for transient status updates such as save confirmation,
   * copy feedback, or urgent validation errors.
   *
   * @param message Non-empty UTF-8 text to announce. Empty strings are rejected
   *                and return false.
   * @param priority Scheduling priority relative to ongoing speech. Defaults to
   *                 AccessibilityAnnouncementPriority::Normal.
   * @return true if the announcement was accepted and dispatched to the
   *         platform accessibility subsystem; false if @p message is empty,
   *         announcements are unsupported on the current platform/backend, or
   *         no accessible host window is available to dispatch from.
   *
   * When no assistive technology (such as VoiceOver, Narrator, or Orca) is
   * currently active, supported backends silently ignore the dispatched
   * announcement without moving focus or blocking, and Announce() still returns
   * true. Callers that want to degrade when no assistive technology is active
   * can combine this with IsEnabled() and IsAnnouncementSupported().
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Posts NSAccessibilityAnnouncementRequestedNotification on the main thread (Normal -> Medium, High -> High) without moving focus
   * - Windows: ✅ Fully supported - Raises a UI Automation notification event on an existing process window (Normal -> All, High -> ImportantMostRecent); returns false if no process window exists or UIA notifications are unavailable
   * - Linux: ⚠️ Conditional - Calls gtk_accessible_announce on GTK 4.14+ (Normal -> Medium, High -> High) or emits ATK notification on GTK 3 for an existing top-level window; returns false if unavailable or no window exists
   * - Android: ✅ Supported - Dispatches View.announceForAccessibility on the current Activity decorView (or AccessibilityManager.sendAccessibilityEvent)
   * - iOS: ✅ Fully supported - Posts UIAccessibilityAnnouncementNotification on the main thread (High sets UIAccessibilitySpeechAttributeQueueAnnouncement = NO)
   * - OpenHarmony: ✅ Supported - Calls @ohos.accessibility sendAccessibilityEvent with type "announceForAccessibility"
   */
  bool Announce(const std::string& message,
                AccessibilityAnnouncementPriority priority =
                    AccessibilityAnnouncementPriority::Normal);

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  /**
   * @brief Private constructor for singleton pattern
   *
   * Initializes the AccessibilityManager instance. This constructor is
   * private to prevent direct instantiation - use GetInstance() instead.
   */
  AccessibilityManager();

  class Impl;
  std::unique_ptr<Impl> pimpl_;

  /**
   * @brief Internal flag tracking accessibility state
   *
   * Maintains the current enabled/disabled state of accessibility features.
   * This member is used internally by Enable() and IsEnabled() methods.
   */
  bool enabled_;
};

}  // namespace nativeapi
