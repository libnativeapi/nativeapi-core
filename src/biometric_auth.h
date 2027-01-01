#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace nativeapi {

/**
 * @brief Opaque identifier for an in-flight biometric authentication request.
 *
 * Non-zero values identify an active request that can be queried with
 * BiometricAuth::IsAuthenticationPending() or canceled with
 * BiometricAuth::CancelAuthentication(). Zero indicates no active request
 * (for example, when authentication completed or failed before a prompt was
 * shown).
 */
typedef uint64_t BiometricAuthRequestId;

/**
 * @brief Biometric hardware modality supported by the device.
 */
enum class BiometricType {
  /** No biometric sensor is available. */
  None,
  /** Fingerprint / Touch ID sensor. */
  Fingerprint,
  /** Facial recognition / Face ID sensor. */
  Face,
  /** Iris scanner. */
  Iris,
  /** Optic ID sensor. */
  Optic
};

/**
 * @brief Readiness state of biometric authentication on the current device.
 */
enum class BiometricAvailability {
  /** Availability could not be determined or the module is unsupported. */
  Unknown,
  /** Biometric authentication hardware is present, enrolled, and ready. */
  Available,
  /** Device has no biometric authentication hardware. */
  NoHardware,
  /** Biometric hardware exists but is temporarily unavailable or disabled. */
  HardwareUnavailable,
  /** Biometric hardware exists but no biometric credentials are enrolled. */
  NotEnrolled,
  /** Device has no lock-screen passcode, PIN, or pattern configured. */
  PasscodeNotSet,
  /** A system security update is required before biometrics can be used. */
  SecurityUpdateRequired
};

/**
 * @brief Final outcome of a biometric or device-credential authentication request.
 */
enum class BiometricAuthStatus {
  /** User successfully authenticated. */
  Authenticated,
  /** Authentication was canceled by the user or via CancelAuthentication(). */
  UserCanceled,
  /** Authentication was canceled by the operating system (for example, app backgrounded or timeout). */
  SystemCanceled,
  /** User tapped custom fallback button when allow_device_credential is false. */
  FallbackRequested,
  /** Biometric authentication is unavailable, unsupported, or missing required configuration. */
  NotAvailable,
  /** No biometric credentials are enrolled on the device. */
  NotEnrolled,
  /** Device lock-screen passcode, PIN, or pattern is not configured. */
  PasscodeNotSet,
  /** Temporary lockout after consecutive failed attempts (~30s). */
  Lockout,
  /** Permanent biometric lockout until unlocked with device PIN/passcode. */
  LockoutPermanent,
  /** Authentication failed due to an unrecognized credential or unexpected error. */
  Failed
};

/**
 * @brief Configuration options for a biometric authentication prompt.
 */
struct BiometricAuthOptions {
  /** Prompt title (Android / OpenHarmony / Windows); nullopt uses application name or OS default. */
  std::optional<std::string> title;
  /** Optional prompt subtitle (Android). */
  std::optional<std::string> subtitle;
  /** Custom negative/fallback button label when allow_device_credential is false. */
  std::optional<std::string> fallback_button_title;
  /** Allow fallback to system lock-screen PIN, pattern, or password. */
  bool allow_device_credential = true;
  /** Require explicit confirmation tap after passive face recognition (Android). */
  bool is_confirmation_required = true;
};

/**
 * @brief Outcome payload delivered when an authentication request settles.
 */
struct BiometricAuthResult {
  /** Machine-readable outcome status. */
  BiometricAuthStatus status = BiometricAuthStatus::Failed;
  /** True iff status == BiometricAuthStatus::Authenticated. */
  bool is_authenticated = false;
  /** Optional diagnostic or localized platform error message; empty on success. */
  std::string error_message;
};

/**
 * @brief Cross-platform biometric and device-credential user authentication.
 *
 * Presents the operating system's native biometric authentication prompt
 * (Face ID, Touch ID, Optic ID, Android BiometricPrompt, OpenHarmony
 * UserAuthenticationKit, or Windows Hello) with optional fallback to the
 * system lock-screen credential, and supports programmatic cancellation while
 * a prompt is active.
 *
 * @code
 * auto& auth = nativeapi::BiometricAuth::GetInstance();
 * if (nativeapi::BiometricAuth::IsSupported() &&
 *     auth.GetAvailability() == nativeapi::BiometricAvailability::Available) {
 *   nativeapi::BiometricAuthOptions options;
 *   options.title = "Confirm payment";
 *   options.allow_device_credential = true;
 *   nativeapi::BiometricAuthRequestId request_id = auth.Authenticate(
 *       "Authenticate to confirm transfer", options,
 *       [](const nativeapi::BiometricAuthResult& result) {
 *         if (result.is_authenticated) {
 *           // Proceed with protected action.
 *         }
 *       });
 *   (void)request_id;
 * }
 * @endcode
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Uses LocalAuthentication (LAContext) for Touch ID, Apple Watch, and system password fallback.
 * - Windows: ✅ Fully supported - Uses Windows Hello (UserConsentVerifier / IUserConsentVerifierInterop).
 * - Linux: ❌ Not supported - IsSupported() returns false; Authenticate() reports NotAvailable.
 * - Android: ✅ Fully supported - Uses framework android.hardware.biometrics.BiometricPrompt and BiometricManager (API 28+, no AndroidX FragmentActivity required); requires android.permission.USE_BIOMETRIC.
 * - iOS: ✅ Fully supported - Uses LocalAuthentication (LAContext) for Face ID, Touch ID, and passcode fallback; Face ID requires NSFaceIDUsageDescription in Info.plist.
 * - OpenHarmony: ✅ Fully supported - Uses @ohos.userIAM.userAuth (ATL3); requires ohos.permission.ACCESS_BIOMETRIC in module.json5.
 */
class BiometricAuth {
 public:
  /**
   * @brief Returns the process-wide BiometricAuth singleton.
   *
   * @return Reference to the singleton instance.
   */
  static BiometricAuth& GetInstance();

  /**
   * @brief Checks whether biometric authentication is supported on the current platform.
   *
   * @return true if the platform provides a biometric authentication backend;
   *         false on unsupported platforms (Linux, WASI) or uninitialized runtimes.
   */
  static bool IsSupported();

  virtual ~BiometricAuth();
  BiometricAuth(const BiometricAuth&) = delete;
  BiometricAuth& operator=(const BiometricAuth&) = delete;
  BiometricAuth(BiometricAuth&&) = delete;
  BiometricAuth& operator=(BiometricAuth&&) = delete;

  /**
   * @brief Queries the current biometric hardware and enrollment readiness.
   *
   * @return Current biometric availability status, or BiometricAvailability::Unknown
   *         if unsupported or unable to query.
   */
  BiometricAvailability GetAvailability() const;

  /**
   * @brief Checks whether system lock-screen credential authentication (PIN, pattern,
   *        or password) is configured and available as a fallback.
   *
   * @return true if device credential authentication is available; false otherwise.
   */
  bool IsDeviceCredentialAvailable() const;

  /**
   * @brief Returns the biometric sensor types available on this device.
   *
   * @return Vector of available BiometricType values, or empty if none are available.
   */
  std::vector<BiometricType> GetAvailableTypes() const;

  /**
   * @brief Starts an asynchronous biometric or device-credential authentication request.
   *
   * The completion @p callback is guaranteed to be invoked exactly once on the
   * platform main thread (when main-thread dispatch is available) and released
   * immediately afterward.
   *
   * @param reason Human-readable reason shown to the user explaining why authentication is needed.
   * @param options Prompt customization and device-credential fallback options.
   * @param callback Completion callback invoked once with the authentication result.
   * @return Non-zero request ID for an active prompt that can be canceled with
   *         CancelAuthentication(), or 0 if the request settled immediately before
   *         presenting a prompt (in which case @p callback is still invoked once).
   *
   * @note Platform availability:
   * - macOS: ✅ Uses LAContext evaluatePolicy; CancelAuthentication() calls [context invalidate].
   * - Windows: ✅ Uses IUserConsentVerifierInterop::RequestVerificationForWindowAsync; title/subtitle/fallback_button_title are ignored by Windows Hello.
   * - Linux: ❌ Not supported - Invokes callback with BiometricAuthStatus::NotAvailable and returns 0.
   * - Android: ✅ Uses framework BiometricPrompt (API 28+); allow_device_credential omits negative button on API 29+ to prevent IllegalArgumentException.
   * - iOS: ✅ Uses LAContext evaluatePolicy; refuses Face ID and reports NotAvailable if NSFaceIDUsageDescription is absent from Info.plist.
   * - OpenHarmony: ✅ Uses @ohos.userIAM.userAuth getUserAuthInstance and start(); CancelAuthentication() calls cancel().
   */
  BiometricAuthRequestId Authenticate(
      const std::string& reason,
      const BiometricAuthOptions& options,
      std::function<void(const BiometricAuthResult&)> callback);

  /**
   * @brief Cancels an in-flight authentication request and dismisses its prompt.
   *
   * When @p request_id matches an active request, the native prompt is dismissed
   * and the request's callback is delivered once with BiometricAuthStatus::UserCanceled
   * before its closure is released.
   *
   * @param request_id Identifier previously returned by Authenticate().
   * @return true if the request was pending and cancellation was initiated;
   *         false if @p request_id is 0, unknown, or already completed/canceled.
   */
  bool CancelAuthentication(BiometricAuthRequestId request_id);

  /**
   * @brief Checks whether the given authentication request is still in flight.
   *
   * @param request_id Identifier previously returned by Authenticate().
   * @return true if the request is currently pending; false otherwise.
   */
  bool IsAuthenticationPending(BiometricAuthRequestId request_id) const;

 private:
  BiometricAuth();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
