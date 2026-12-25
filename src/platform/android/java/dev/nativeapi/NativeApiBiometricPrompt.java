package dev.nativeapi;

import android.app.Activity;
import android.content.DialogInterface;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.hardware.biometrics.BiometricManager;
import android.hardware.biometrics.BiometricPrompt;
import android.os.Build;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.Looper;

import java.util.concurrent.Executor;

/**
 * Zero-dependency framework BiometricPrompt helper for nativeapi.
 *
 * <p>Uses {@link android.hardware.biometrics.BiometricPrompt} directly (API 28+)
 * without requiring {@code androidx.biometric} or {@code FragmentActivity}, so
 * hosts based on {@code ComponentActivity} or plain {@link Activity} work with
 * no changes.
 */
@SuppressWarnings("deprecation")
public final class NativeApiBiometricPrompt {
  // Must stay in sync with nativeapi::BiometricAuthStatus enum order.
  private static final int STATUS_AUTHENTICATED = 0;
  private static final int STATUS_USER_CANCELED = 1;
  private static final int STATUS_SYSTEM_CANCELED = 2;
  private static final int STATUS_FALLBACK_REQUESTED = 3;
  private static final int STATUS_NOT_AVAILABLE = 4;
  private static final int STATUS_NOT_ENROLLED = 5;
  private static final int STATUS_PASSCODE_NOT_SET = 6;
  private static final int STATUS_LOCKOUT = 7;
  private static final int STATUS_LOCKOUT_PERMANENT = 8;
  private static final int STATUS_FAILED = 9;
  // Error code 13 is reported by some Android vendors for negative button dismissal.
  private static final int ERROR_NEGATIVE_BUTTON = 13;

  private static final Handler MAIN_HANDLER = new Handler(Looper.getMainLooper());
  private static final Executor MAIN_EXECUTOR =
      new Executor() {
        @Override
        public void execute(Runnable command) {
          if (Looper.myLooper() == Looper.getMainLooper()) {
            command.run();
          } else {
            MAIN_HANDLER.post(command);
          }
        }
      };

  private NativeApiBiometricPrompt() {}

  /**
   * Presents the framework BiometricPrompt and returns a CancellationSignal
   * that native code can cancel via {@link CancellationSignal#cancel()}.
   *
   * <p>Must be called on the Android main thread.
   */
  public static CancellationSignal authenticate(
      final Activity activity,
      final long requestId,
      final String title,
      final String subtitle,
      final String description,
      final String fallbackButtonTitle,
      final boolean allowDeviceCredential,
      final boolean isConfirmationRequired) {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.P) {
      nativeOnAuthResult(
          requestId,
          STATUS_NOT_AVAILABLE,
          false,
          "BiometricPrompt requires Android 9 (API 28) or higher.");
      return null;
    }
    if (activity == null || activity.isFinishing() || activity.isDestroyed()) {
      nativeOnAuthResult(
          requestId, STATUS_NOT_AVAILABLE, false, "No active Android Activity is available.");
      return null;
    }

    try {
      String resolvedTitle = title;
      if (resolvedTitle == null || resolvedTitle.isEmpty()) {
        try {
          PackageManager pm = activity.getPackageManager();
          ApplicationInfo appInfo = activity.getApplicationInfo();
          CharSequence label = (pm != null && appInfo != null) ? pm.getApplicationLabel(appInfo) : null;
          if (label != null && label.length() > 0) {
            resolvedTitle = label.toString();
          }
        } catch (RuntimeException ignored) {
          // Fall through to default title.
        }
      }
      if (resolvedTitle == null || resolvedTitle.isEmpty()) {
        resolvedTitle = "Authenticate";
      }

      final BiometricPrompt.Builder builder = new BiometricPrompt.Builder(activity);
      builder.setTitle(resolvedTitle);
      if (subtitle != null && !subtitle.isEmpty()) {
        builder.setSubtitle(subtitle);
      }
      if (description != null && !description.isEmpty()) {
        builder.setDescription(description);
      }
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
        builder.setConfirmationRequired(isConfirmationRequired);
      }

      final boolean hasCustomFallback =
          fallbackButtonTitle != null && !fallbackButtonTitle.isEmpty();
      final boolean useDeviceCredential =
          allowDeviceCredential && Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q;

      if (useDeviceCredential) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
          builder.setAllowedAuthenticators(
              BiometricManager.Authenticators.BIOMETRIC_STRONG
                  | BiometricManager.Authenticators.DEVICE_CREDENTIAL);
        } else {
          builder.setDeviceCredentialAllowed(true);
        }
        // CRITICAL: Android throws IllegalArgumentException if setNegativeButton
        // is combined with DEVICE_CREDENTIAL / setDeviceCredentialAllowed(true).
      } else {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
          builder.setAllowedAuthenticators(BiometricManager.Authenticators.BIOMETRIC_STRONG);
        }
        final CharSequence negativeLabel =
            hasCustomFallback ? fallbackButtonTitle : activity.getString(android.R.string.cancel);
        builder.setNegativeButton(
            negativeLabel,
            MAIN_EXECUTOR,
            new DialogInterface.OnClickListener() {
              @Override
              public void onClick(DialogInterface dialog, int which) {
                nativeOnAuthResult(
                    requestId,
                    hasCustomFallback ? STATUS_FALLBACK_REQUESTED : STATUS_USER_CANCELED,
                    false,
                    hasCustomFallback
                        ? "User requested fallback authentication."
                        : "User canceled authentication.");
              }
            });
      }

      final BiometricPrompt prompt = builder.build();
      final CancellationSignal cancellationSignal = new CancellationSignal();
      final BiometricPrompt.AuthenticationCallback callback =
          new BiometricPrompt.AuthenticationCallback() {
            @Override
            public void onAuthenticationSucceeded(BiometricPrompt.AuthenticationResult result) {
              nativeOnAuthResult(requestId, STATUS_AUTHENTICATED, true, "");
            }

            @Override
            public void onAuthenticationError(int errorCode, CharSequence errString) {
              final String message = errString != null ? errString.toString() : "";
              nativeOnAuthResult(
                  requestId, mapErrorCode(errorCode, hasCustomFallback), false, message);
            }

            @Override
            public void onAuthenticationFailed() {
              // Single unrecognized sample; Android keeps the prompt open for retries.
            }
          };

      prompt.authenticate(cancellationSignal, MAIN_EXECUTOR, callback);
      return cancellationSignal;
    } catch (SecurityException e) {
      nativeOnAuthResult(
          requestId,
          STATUS_NOT_AVAILABLE,
          false,
          "Missing android.permission.USE_BIOMETRIC: " + e.getMessage());
      return null;
    } catch (Throwable t) {
      nativeOnAuthResult(
          requestId,
          STATUS_FAILED,
          false,
          t.getMessage() != null ? t.getMessage() : "Failed to launch BiometricPrompt.");
      return null;
    }
  }

  private static int mapErrorCode(int errorCode, boolean hasCustomFallback) {
    switch (errorCode) {
      case BiometricPrompt.BIOMETRIC_ERROR_CANCELED:
        return STATUS_SYSTEM_CANCELED;
      case BiometricPrompt.BIOMETRIC_ERROR_USER_CANCELED:
        return STATUS_USER_CANCELED;
      case ERROR_NEGATIVE_BUTTON:
        return hasCustomFallback ? STATUS_FALLBACK_REQUESTED : STATUS_USER_CANCELED;
      case BiometricPrompt.BIOMETRIC_ERROR_NO_BIOMETRICS:
        return STATUS_NOT_ENROLLED;
      case BiometricPrompt.BIOMETRIC_ERROR_NO_DEVICE_CREDENTIAL:
        return STATUS_PASSCODE_NOT_SET;
      case BiometricPrompt.BIOMETRIC_ERROR_LOCKOUT:
        return STATUS_LOCKOUT;
      case BiometricPrompt.BIOMETRIC_ERROR_LOCKOUT_PERMANENT:
        return STATUS_LOCKOUT_PERMANENT;
      case BiometricPrompt.BIOMETRIC_ERROR_HW_NOT_PRESENT:
      case BiometricPrompt.BIOMETRIC_ERROR_HW_UNAVAILABLE:
      case BiometricPrompt.BIOMETRIC_ERROR_SECURITY_UPDATE_REQUIRED:
        return STATUS_NOT_AVAILABLE;
      default:
        return STATUS_FAILED;
    }
  }

  private static native void nativeOnAuthResult(
      long requestId, int status, boolean isAuthenticated, String errorMessage);
}
