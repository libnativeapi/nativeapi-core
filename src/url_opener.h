#pragma once

#include <functional>
#include <memory>
#include <string>

namespace nativeapi {

enum class UrlOpenErrorCode {
  kNone = 0,
  kInvalidUrlEmpty,
  kInvalidUrlMissingScheme,
  kInvalidUrlUnsupportedScheme,
  kUnsupportedPlatform,
  kInvocationFailed,
};

struct UrlOpenResult {
  bool success = false;
  UrlOpenErrorCode error_code = UrlOpenErrorCode::kNone;
  std::string error_message;
};

/**
 * @brief Opens URLs (`http:`, `https:`, `mailto:`, `tel:`, `sms:`, custom schemes)
 * with the system's registered handler.
 *
 * Prefer OpenAsync() from UI event handlers and cross-platform code: it is safe
 * to call from the UI main thread or any worker thread on every platform and
 * delivers the UrlOpenResult once on the main UI thread without blocking.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - NSWorkspace URL dispatch
 * - Windows: ✅ Fully supported - ShellExecute URL dispatch
 * - Linux: ✅ Fully supported - GIO desktop URI dispatch
 * - Android: ✅ Fully supported - Intent.ACTION_VIEW dispatch via android_runtime
 *   (adds FLAG_ACTIVITY_NEW_TASK when no foreground Activity is attached)
 * - iOS: ✅ Fully supported - UIApplication openURL:options:completionHandler:
 * - OpenHarmony: ✅ Fully supported - UIAbilityContext.openLink (with startAbility
 *   fallback for non-http/https schemes such as mailto:/tel:) after host/context
 *   attachment
 *
 * @code
 * UrlOpener::GetInstance().OpenAsync("https://example.com",
 *     [](const UrlOpenResult& result) {
 *       if (!result.success) {
 *         // Inspect result.error_code and result.error_message.
 *       }
 *     });
 * @endcode
 */
class UrlOpener {
 public:
  static UrlOpener& GetInstance();

  bool IsSupported() const;

  /**
   * @brief Checks whether a URL has a valid scheme and an available system handler.
   *
   * @param url The URL to probe.
   * @return true if the URL is valid and the platform reports a handler; false
   *         for an invalid URL, unavailable handler, or missing manifest visibility.
   *
   * @note Platform availability:
   * - macOS: ⚠️ Validation check - checks RFC 3986 scheme syntax
   * - Windows: ⚠️ Validation check - checks RFC 3986 scheme syntax
   * - Linux: ⚠️ Validation check - checks RFC 3986 scheme syntax
   * - Android: ✅ Fully supported - queries PackageManager.queryIntentActivities;
   *   on Android 11+ (API 30+), target schemes/intents must be declared in the
   *   app manifest `<queries>` element for package visibility
   * - iOS: ✅ Fully supported - queries UIApplication.canOpenURL (custom schemes
   *   require Info.plist `LSApplicationQueriesSchemes`)
   * - OpenHarmony: ✅ Fully supported - queries bundleManager.canOpenLink (declare
   *   target schemes in the host module's `querySchemes` in `module.json5`)
   */
  bool CanOpen(const std::string& url) const;

  /**
   * @brief Synchronously requests system URL dispatch.
   *
   * OpenHarmony requires a worker thread while the ArkTS UI thread processes the
   * SDK completion callback; UI-thread calls fail explicitly. Prefer OpenAsync()
   * when calling from the UI main thread.
   *
   * @param url The URL to open.
   * @return UrlOpenResult describing dispatch success or failure. Success
   *         acknowledges system dispatch, not network loading of the destination.
   */
  UrlOpenResult Open(const std::string& url) const;

  /**
   * @brief Non-blocking URL dispatch safe to invoke from the UI main thread or any worker thread.
   *
   * Supports http/https links as well as system schemes declared by the host
   * (mailto:, tel:, sms:, custom schemes).
   * Invokes @p callback (if non-null) exactly once on the main UI thread with
   * the dispatch outcome.
   *
   * @param url The URL to open.
   * @param callback Completion callback invoked once on the main UI thread with
   *        the UrlOpenResult.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - NSWorkspace dispatch with async RunOnMainThread callback
   * - Windows: ✅ Fully supported - ShellExecute dispatch with async RunOnMainThread callback
   * - Linux: ✅ Fully supported - GIO URI dispatch with async RunOnMainThread callback
   * - Android: ✅ Fully supported - Intent.ACTION_VIEW dispatch on the main Looper
   *   (adds FLAG_ACTIVITY_NEW_TASK when no foreground Activity is attached)
   * - iOS: ✅ Fully supported - -[UIApplication openURL:options:completionHandler:]
   *   on the main queue with zero blocking or nested run loops
   * - OpenHarmony: ✅ Fully supported - UIAbilityContext.openLink (mailto:/tel:/sms:
   *   fall back to startAbility) via non-blocking Promise callbacks on the ArkTS UI
   *   thread; safe to call directly from the UI main thread
   */
  void OpenAsync(const std::string& url,
                 std::function<void(const UrlOpenResult&)> callback) const;

  UrlOpener(const UrlOpener&) = delete;
  UrlOpener& operator=(const UrlOpener&) = delete;
  UrlOpener(UrlOpener&&) = delete;
  UrlOpener& operator=(UrlOpener&&) = delete;

  class Impl {
   public:
    virtual ~Impl() = default;

    virtual bool IsSupported() const = 0;
    virtual bool CanOpen(const std::string& url) const;
    virtual UrlOpenResult Open(const std::string& url) const = 0;
    virtual void OpenAsync(const std::string& url,
                           std::function<void(const UrlOpenResult&)> callback) const;
  };

 private:
  UrlOpener();
  ~UrlOpener();

  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
