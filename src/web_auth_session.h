#pragma once

#include <functional>
#include <memory>
#include <string>

namespace nativeapi {

class Window;

/**
 * @brief Outcome status of a WebAuthSession authentication attempt.
 */
enum class WebAuthStatus {
  /** Authentication succeeded and callback_url contains the redirect URL. */
  Completed,
  /** The user dismissed the browser session or Cancel() / destruction aborted it. */
  UserCanceled,
  /** The auth URL, callback scheme, or HTTPS callback target is invalid. */
  InvalidUrl,
  /** No eligible presentation window or UI context was available to display the session. */
  PresentationContextMissing,
  /** Another WebAuthSession is already active in this process. */
  SessionAlreadyActive,
  /** No supported system browser or authentication backend is available on this platform. */
  BrowserUnavailable,
  /** The authentication session failed due to an unexpected platform or runtime error. */
  Failed
};

/**
 * @brief Result delivered once when a WebAuthSession finishes or fails.
 */
struct WebAuthResult {
  /** Final outcome status of the authentication session. */
  WebAuthStatus status = WebAuthStatus::Failed;

  /** Complete callback redirect URL including query and fragment when status == Completed. */
  std::string callback_url;

  /** Human-readable diagnostic message when status != Completed; empty on success. */
  std::string error_message;
};

/**
 * @brief System secure browser authentication session for OAuth 2.0 / OIDC / SSO (IdTypeTag = 48).
 *
 * Implements RFC 8252 native-app authentication using the platform's secure
 * system browser session instead of an embedded WebView. Captures the OAuth
 * redirect URL without leaking sensitive tokens to global ProtocolHandler
 * listeners, supports ephemeral (non-persistent cookie) sessions where available,
 * and deterministically reports WebAuthStatus::UserCanceled when the user
 * dismisses the browser or when Cancel() / destruction interrupts an active session.
 *
 * Only one authentication session may be active per process at a time; calling
 * Start() while another session is active fails immediately with
 * WebAuthStatus::SessionAlreadyActive.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - ASWebAuthenticationSession (ephemeral sessions and
 *   HTTPS callbacks on macOS 14.4+)
 * - Windows: ✅ Fully supported - RFC 8252 loopback HTTP listener for http://127.0.0.1
 *   and http://localhost callbacks, or isolated ProtocolHandler redirect interception
 *   with system browser launch
 * - Linux: ✅ Fully supported - RFC 8252 loopback HTTP listener for http://127.0.0.1
 *   and http://localhost callbacks, or isolated ProtocolHandler redirect interception
 *   with system browser launch
 * - Android: ✅ Fully supported - Chrome Custom Tabs (with ephemeral browsing on
 *   Android 15+) or system browser fallback, isolated NewIntent interception, and
 *   deterministic cancel detection via ManagementActivity or Activity onResume
 * - iOS: ✅ Fully supported - ASWebAuthenticationSession (ephemeral sessions and
 *   HTTPS callbacks on iOS 17.4+)
 * - OpenHarmony: ✅ Fully supported - UIAbilityContext.openLink with priority
 *   HandleAbilityWant interception and onForeground user-cancel detection
 *
 * @code
 * auto session = std::make_shared<WebAuthSession>(
 *     "https://idp.example.com/oauth/authorize?client_id=demo&redirect_uri=myapp%3A%2F%2Fcallback",
 *     "myapp");
 * session->SetPrefersEphemeral(true);
 * session->Start([](const WebAuthResult& result) {
 *   if (result.status == WebAuthStatus::Completed) {
 *     // Exchange authorization code from result.callback_url.
 *   }
 * });
 * @endcode
 */
class WebAuthSession {
 public:
  /**
   * @brief Checks whether system browser authentication sessions are supported on this platform.
   *
   * @return true if WebAuthSession can start sessions on this platform; false otherwise
   *         (for example on WASI or before a mobile host runtime is initialized).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Returns true on macOS 10.15+
   * - Windows: ✅ Fully supported - Returns true when UrlOpener is available
   * - Linux: ✅ Fully supported - Returns true when UrlOpener is available
   * - Android: ⚠️ Host initialization required - Returns true after android_runtime initialization
   * - iOS: ✅ Fully supported - Returns true on iOS 12+
   * - OpenHarmony: ⚠️ Host attachment required - Returns true when UIAbilityContext is attached
   */
  static bool IsSupported();

  /**
   * @brief Checks whether ephemeral (non-persistent cookie) authentication sessions are supported.
   *
   * @return true when SetPrefersEphemeral(true) is honored by the platform browser backend;
   *         false when the platform always uses a regular system browser profile.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - ASWebAuthenticationSession.prefersEphemeralWebBrowserSession
   * - Windows: ❌ Not supported - External system browser does not expose ephemeral sessions
   * - Linux: ❌ Not supported - External system browser does not expose ephemeral sessions
   * - Android: ⚠️ API 35+ (Android 15+) - Supported when a Custom Tabs provider supports ephemeral
   *   browsing; falls back to regular Custom Tabs otherwise
   * - iOS: ✅ Fully supported - ASWebAuthenticationSession.prefersEphemeralWebBrowserSession
   * - OpenHarmony: ❌ Not supported - System browser openLink does not expose ephemeral sessions
   */
  static bool IsEphemeralSupported();

  /**
   * @brief Creates an authentication session targeting @p auth_url and @p callback_scheme.
   *
   * @param auth_url Initial authorization URL using the http:// or https:// scheme.
   * @param callback_scheme Expected redirect URL scheme without "://" (for example "myapp" or
   *        "http" for RFC 8252 desktop loopback redirects). May be empty when
   *        SetCallbackHttpsTarget() is configured before Start().
   */
  WebAuthSession(const std::string& auth_url, const std::string& callback_scheme);

  /**
   * @brief Destroys the session, automatically canceling any active authentication flow.
   *
   * If this instance currently owns the active authentication session, destruction
   * cancels it and invokes the Start() callback once with WebAuthStatus::UserCanceled.
   */
  virtual ~WebAuthSession();

  WebAuthSession(const WebAuthSession&) = delete;
  WebAuthSession& operator=(const WebAuthSession&) = delete;
  WebAuthSession(WebAuthSession&&) = delete;
  WebAuthSession& operator=(WebAuthSession&&) = delete;

  /**
   * @brief Gets the initial authorization URL configured for this session.
   *
   * @return The authorization URL passed to the constructor.
   */
  std::string GetAuthUrl() const;

  /**
   * @brief Gets the custom callback URL scheme configured for this session.
   *
   * @return The callback scheme passed to the constructor.
   */
  std::string GetCallbackScheme() const;

  /**
   * @brief Configures an HTTPS Universal Link / App Link callback target instead of a custom scheme.
   *
   * Passing an empty @p host clears the HTTPS callback target and reverts to the
   * custom @c callback_scheme. Changes are ignored while the session is active.
   *
   * @param host Expected HTTPS callback host (for example "app.example.com").
   * @param path Expected HTTPS callback path prefix (for example "/oauth/callback").
   *
   * @note Platform availability:
   * - macOS: ✅ Supported on macOS 14.4+ via ASWebAuthenticationSessionCallback HTTPS matching
   * - Windows: ⚠️ Recorded only - Desktop OAuth flows use loopback http or custom schemes
   * - Linux: ⚠️ Recorded only - Desktop OAuth flows use loopback http or custom schemes
   * - Android: ✅ Fully supported - Matches HTTPS App Link redirect Intents
   * - iOS: ✅ Supported on iOS 17.4+ via ASWebAuthenticationSessionCallback HTTPS matching
   * - OpenHarmony: ✅ Fully supported - Matches HTTPS App Linking Want URIs
   */
  void SetCallbackHttpsTarget(const std::string& host, const std::string& path);

  /**
   * @brief Gets the configured HTTPS callback host.
   *
   * @return The configured HTTPS host, or empty string when using a custom scheme.
   * @see SetCallbackHttpsTarget() for platform availability.
   */
  std::string GetCallbackHttpsHost() const;

  /**
   * @brief Gets the configured HTTPS callback path.
   *
   * @return The configured HTTPS path, or empty string when unset.
   * @see SetCallbackHttpsTarget() for platform availability.
   */
  std::string GetCallbackHttpsPath() const;

  /**
   * @brief Sets whether the session prefers an ephemeral browser session without shared cookies.
   *
   * Changes are ignored while the session is active.
   *
   * @param is_ephemeral true to request an ephemeral browser session; false to allow shared cookies.
   * @see IsEphemeralSupported() for platform availability.
   */
  void SetPrefersEphemeral(bool is_ephemeral);

  /**
   * @brief Checks whether this session requests an ephemeral browser session.
   *
   * @return true if ephemeral browsing is preferred; false otherwise.
   * @see SetPrefersEphemeral() for platform availability.
   */
  bool IsPrefersEphemeral() const;

  /**
   * @brief Sets the parent window used as the presentation anchor for the authentication UI.
   *
   * Pass nullptr to clear the explicit parent and use the platform's active key/main window.
   * Changes are ignored while the session is active.
   *
   * @param window Parent window to anchor the browser sheet, or nullptr for default resolution.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Returns the window's NSWindow from presentationContextProvider
   * - Windows: ⚠️ Recorded only - External system browser is launched as an independent window
   * - Linux: ⚠️ Recorded only - External system browser is launched as an independent window
   * - Android: ⚠️ Recorded only - Uses the active foreground Activity
   * - iOS: ✅ Fully supported - Prefers the window's UIWindow from presentationContextProvider
   * - OpenHarmony: ⚠️ Recorded only - Uses the attached UIAbilityContext
   */
  void SetParentWindow(std::shared_ptr<Window> window);

  /**
   * @brief Gets the parent window configured as the presentation anchor.
   *
   * @return The parent window, or nullptr if unset.
   * @see SetParentWindow() for platform availability.
   */
  std::shared_ptr<Window> GetParentWindow() const;

  /**
   * @brief Checks whether this session is currently awaiting an authentication result.
   *
   * @return true while Start() has launched a session that has not yet settled; false otherwise.
   */
  bool IsActive() const;

  /**
   * @brief Starts the authentication session asynchronously.
   *
   * Validates the authorization URL and callback target, enforces single-active-session
   * mutual exclusion across the process, and launches the platform's secure browser flow.
   * @p callback (if non-null) is guaranteed to be invoked exactly once with the outcome,
   * including synchronous rejections such as WebAuthStatus::InvalidUrl or
   * WebAuthStatus::SessionAlreadyActive.
   *
   * @param callback Completion callback invoked once with the final WebAuthResult.
   * @return true if the browser session was successfully initiated and will settle
   *         asynchronously; false if startup was rejected immediately (in which case
   *         @p callback has already been notified with the failure status).
   */
  bool Start(std::function<void(const WebAuthResult&)> callback);

  /**
   * @brief Cancels the active authentication session if it is running.
   *
   * Dismisses the platform authentication browser where supported and guarantees
   * that the Start() callback is invoked once with WebAuthStatus::UserCanceled.
   * Safe to call multiple times or when the session is not active.
   */
  void Cancel();

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
