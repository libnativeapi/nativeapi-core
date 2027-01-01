#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace nativeapi {

namespace detail {
struct PermissionBatchAccess;
}  // namespace detail

/**
 * @brief Runtime OS permission domains managed by PermissionManager.
 */
enum class Permission {
  /** Sentinel / unrecognized permission value. */
  Unknown,
  /** Camera / video capture device access. */
  Camera,
  /** Microphone / audio recording access. */
  Microphone,
  /**
   * Read access to the user's photo and video library.
   *
   * @warning On OpenHarmony, ordinary image/video selection MUST use the
   * zero-permission system picker (MediaPicker / PhotoViewPicker). Do NOT
   * declare the restricted ACL permission `ohos.permission.READ_IMAGEVIDEO` in
   * `module.json5` unless your application has explicit store ACL approval.
   */
  PhotosRead,
  /**
   * Write/add access to save photos or videos into the user's media library.
   *
   * @warning On OpenHarmony, saving images/videos SHOULD use the zero-permission
   * MediaLibrary / SaveButton flow. Do NOT declare the restricted ACL permission
   * `ohos.permission.WRITE_IMAGEVIDEO` in `module.json5` unless your application
   * has explicit store ACL approval.
   */
  PhotosAdd,
  /** Read access to audio media files (Android `READ_MEDIA_AUDIO`, OHOS `READ_AUDIO`). */
  AudioMediaRead,
  /** Precise foreground location access while the application is in use. */
  LocationWhenInUse,
  /**
   * Background / always-on location access.
   *
   * @note On Android 11+ (API 30+), `LocationWhenInUse` must be granted before
   * requesting `LocationAlways`.
   */
  LocationAlways,
  /** Approximate (coarse) foreground location access. */
  LocationCoarse,
  /** User-facing local and push notifications permission. */
  Notifications,
  /** Bluetooth / BLE scanning and peripheral communication permission. */
  Bluetooth,
  /**
   * Access to the user's contacts address book.
   *
   * @warning On OpenHarmony, picking a contact MUST use the zero-permission
   * system picker (ContactPicker). Do NOT declare the restricted ACL permission
   * `ohos.permission.READ_CONTACTS` in `module.json5` unless your application
   * has explicit store ACL approval.
   */
  Contacts,
  /** Access to the user's calendar events. */
  Calendar,
  /** Access to the user's reminders / tasks store. */
  Reminders,
  /**
   * Body / motion & fitness sensors access.
   *
   * @note On Android 10+ (API 29+), maps to `BODY_SENSORS` and
   * `ACTIVITY_RECOGNITION` (required for step counter/detector) and filters
   * checks/requests to whichever permission(s) are declared in
   * `AndroidManifest.xml`. On API < 29, maps to `BODY_SENSORS` only.
   */
  Sensors,
  /** Pasteboard / clipboard read permission (OpenHarmony `READ_PASTEBOARD`). */
  PasteboardRead
};

/**
 * @brief Normalized cross-platform authorization status for a Permission.
 */
enum class PermissionStatus {
  /** Never requested yet; system authorization prompt can be presented. */
  NotDetermined,
  /** Full access granted by the user or not gated on this OS version. */
  Granted,
  /** Partial user-selected access (iOS 14+ Selected Photos, Android 14+ Visual User Selected). */
  Limited,
  /** Denied once, where the OS still allows re-prompting (e.g. Android first denial). */
  Denied,
  /**
   * Permanently denied ("Don't ask again" or iOS/OpenHarmony post-denial);
   * requires OpenAppSettingsAsync().
   */
  PermanentlyDenied,
  /**
   * Restricted by MDM, Parental Controls, or missing mandatory host
   * manifest/plist declaration.
   */
  Restricted
};

/**
 * @brief Single entry in a batch permission request passed to RequestMultiple().
 */
struct PermissionRequestItem {
  /** Target permission to request. */
  Permission permission = Permission::Unknown;
};

/**
 * @brief Outcome of a single asynchronous permission request.
 */
struct PermissionResult {
  /** Requested permission. */
  Permission permission = Permission::Unknown;
  /** Resulting authorization status after the request settles. */
  PermissionStatus status = PermissionStatus::NotDetermined;
  /** Optional diagnostic error message; empty when no operational error occurred. */
  std::string error_message;
};

/**
 * @brief Immutable snapshot of a batch permission request (IdTypeTag = 45).
 *
 * Preserves the exact order and length of the items supplied to
 * PermissionManager::RequestMultiple().
 *
 * @code
 * auto& pm = nativeapi::PermissionManager::GetInstance();
 * pm.RequestMultiple(
 *     {{nativeapi::Permission::Camera}, {nativeapi::Permission::Microphone}},
 *     [](std::shared_ptr<nativeapi::PermissionBatchResult> batch) {
 *       if (batch && batch->IsAllGranted()) {
 *         // Both camera and microphone are authorized.
 *       }
 *     });
 * @endcode
 */
class PermissionBatchResult {
 public:
  ~PermissionBatchResult();
  PermissionBatchResult(const PermissionBatchResult&) = delete;
  PermissionBatchResult& operator=(const PermissionBatchResult&) = delete;
  PermissionBatchResult(PermissionBatchResult&&) = delete;
  PermissionBatchResult& operator=(PermissionBatchResult&&) = delete;

  /** @brief Returns the requested permissions in the original request order. */
  std::vector<Permission> GetPermissions() const;

  /** @brief Returns the resolved statuses aligned by index with GetPermissions(). */
  std::vector<PermissionStatus> GetStatuses() const;

  /**
   * @brief Looks up the resolved status for @p permission in this batch.
   * @param permission Permission to look up.
   * @return The resolved status, or PermissionStatus::NotDetermined if absent.
   */
  PermissionStatus GetStatusFor(Permission permission) const;

  /**
   * @brief Checks if every permission in the batch resolved to PermissionStatus::Granted
   *        and no batch-level error occurred.
   * @return true when no error occurred and all items are Granted (including an empty batch);
   *         false otherwise.
   */
  bool IsAllGranted() const;

  /** @brief Returns any batch-level diagnostic error message, or empty string if none. */
  std::string GetErrorMessage() const;

 private:
  PermissionBatchResult();
  friend class PermissionManager;
  friend struct detail::PermissionBatchAccess;
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief Unified cross-platform runtime permission query, async request, and
 *        system settings navigation manager.
 *
 * Queries and requests OS runtime permissions (Android Runtime Permissions,
 * Apple TCC, OpenHarmony ATManager / NotificationKit, Windows AppCapability)
 * without blocking the UI thread. Every asynchronous callback is delivered
 * once on the main thread via RunOnMainThread().
 *
 * @code
 * auto& pm = nativeapi::PermissionManager::GetInstance();
 * if (nativeapi::PermissionManager::IsSupported()) {
 *   auto status = pm.GetStatus(nativeapi::Permission::Camera);
 *   if (status == nativeapi::PermissionStatus::NotDetermined) {
 *     pm.Request(nativeapi::Permission::Camera, [](const nativeapi::PermissionResult& res) {
 *       if (res.status == nativeapi::PermissionStatus::PermanentlyDenied) {
 *         nativeapi::PermissionManager::GetInstance().OpenAppSettingsAsync([](bool) {});
 *       }
 *     });
 *   }
 * }
 * @endcode
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - AVFoundation, Photos, CoreLocation, UserNotifications, CoreBluetooth, Contacts, EventKit, and System Settings privacy pane
 * - Windows: ⚠️ Partial - WinRT AppCapability for Camera/Microphone/Location and ms-settings:privacy; other desktop capabilities are unrestricted
 * - Linux: ❌ Not supported - Safe stub returning NotDetermined and false
 * - Android: ✅ Fully supported - SDK-aware runtime permission mapping, SharedPreferences rationale/permanent-denial tracking, and App Details Settings intent
 * - iOS: ✅ Fully supported - AVFoundation, Photos (including Limited), CoreLocation, UserNotifications, CoreBluetooth, Contacts, EventKit, CoreMotion, and Info.plist preflight guards
 * - OpenHarmony: ✅ Fully supported - abilityAccessCtrl ATManager, NotificationKit, and API 12+ requestPermissionOnSetting with Settings fallback
 */
class PermissionManager {
 public:
  /** @brief Returns the process-wide PermissionManager singleton. */
  static PermissionManager& GetInstance();

  /**
   * @brief Checks whether runtime permission management is supported on this platform.
   * @return true on Android, iOS, macOS, OpenHarmony, and Windows; false on Linux and WASI.
   */
  static bool IsSupported();

  /**
   * @brief Checks whether @p permission is supported on the current platform and build.
   * @param permission Permission domain to query.
   * @return true if this platform/build handles @p permission; false otherwise.
   */
  static bool IsPermissionSupported(Permission permission);

  virtual ~PermissionManager();
  PermissionManager(const PermissionManager&) = delete;
  PermissionManager& operator=(const PermissionManager&) = delete;
  PermissionManager(PermissionManager&&) = delete;
  PermissionManager& operator=(PermissionManager&&) = delete;

  /**
   * @brief Queries the current authorization status for @p permission without prompting.
   * @param permission Permission domain to check.
   * @return Current normalized PermissionStatus.
   */
  PermissionStatus GetStatus(Permission permission) const;

  /**
   * @brief Checks whether the OS recommends showing an in-app rationale before requesting.
   * @param permission Permission domain to check.
   * @return true on Android when `shouldShowRequestPermissionRationale()` returns true;
   *         false on all other platforms.
   * @note Platform availability:
   * - macOS: ❌ Not applicable - Always returns false
   * - Windows: ❌ Not applicable - Always returns false
   * - Linux: ❌ Not applicable - Always returns false
   * - Android: ✅ Fully supported - Queries Activity.shouldShowRequestPermissionRationale()
   * - iOS: ❌ Not applicable - Always returns false
   * - OpenHarmony: ❌ Not applicable - Always returns false
   */
  bool IsRationaleRecommended(Permission permission) const;

  /**
   * @brief Asynchronously requests @p permission from the user without blocking the UI thread.
   *
   * The @p callback is always invoked exactly once on the main thread via
   * RunOnMainThread(). On iOS/macOS, missing mandatory Info.plist usage
   * descriptions return PermissionStatus::Restricted instead of crashing.
   *
   * @param permission Permission domain to request.
   * @param callback Completion callback receiving the resolved PermissionResult.
   */
  void Request(Permission permission,
               std::function<void(const PermissionResult&)> callback);

  /**
   * @brief Asynchronously requests multiple permissions without blocking the UI thread.
   *
   * The @p callback is always invoked exactly once on the main thread via
   * RunOnMainThread() with a non-null PermissionBatchResult matching @p items order.
   *
   * @param items Permissions to request.
   * @param callback Completion callback receiving the immutable PermissionBatchResult.
   */
  void RequestMultiple(
      const std::vector<PermissionRequestItem>& items,
      std::function<void(std::shared_ptr<PermissionBatchResult>)> callback);

  /**
   * @brief Opens the OS permission settings sheet (OHOS API 12+ requestPermissionOnSetting)
   *        or this application's system settings details page.
   *
   * The @p callback is always invoked exactly once on the main thread via
   * RunOnMainThread() with true if navigation succeeded, or false otherwise.
   *
   * @param callback Completion callback receiving whether settings could be opened.
   * @note Platform availability:
   * - macOS: ✅ Opens System Settings Privacy & Security pane
   * - Windows: ✅ Opens ms-settings:privacy via ShellExecuteW
   * - Linux: ❌ Not supported - Always reports false
   * - Android: ✅ Opens Settings.ACTION_APPLICATION_DETAILS_SETTINGS for the current package
   * - iOS: ✅ Opens UIApplicationOpenSettingsURLString
   * - OpenHarmony: ✅ Prefers API 12+ requestPermissionOnSetting for denied permissions, falling back to system Settings app info page
   */
  void OpenAppSettingsAsync(std::function<void(bool)> callback);

 private:
  PermissionManager();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
