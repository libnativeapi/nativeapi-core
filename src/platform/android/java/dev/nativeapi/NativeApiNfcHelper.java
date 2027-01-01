package dev.nativeapi;

import android.app.Activity;
import android.nfc.NfcAdapter;
import android.nfc.Tag;
import android.os.Build;

/**
 * Lightweight NFC reader-mode bridge for nativeapi on Android.
 *
 * <p>Implements {@link NfcAdapter.ReaderCallback} in Java so C++ code can enable
 * and disable exclusive foreground NFC tag discovery via JNI without third-party
 * dependencies.
 */
public final class NativeApiNfcHelper {
  private NativeApiNfcHelper() {}

  /**
   * Enables foreground NFC reader mode on {@code activity} and forwards discovered
   * tags to {@link #nativeOnTagDiscovered(long, Tag)}.
   */
  public static boolean enableReaderMode(
      Activity activity, NfcAdapter adapter, final long sessionToken, int flags) {
    if (activity == null || adapter == null || Build.VERSION.SDK_INT < Build.VERSION_CODES.KITKAT) {
      return false;
    }
    try {
      adapter.enableReaderMode(
          activity,
          new NfcAdapter.ReaderCallback() {
            @Override
            public void onTagDiscovered(Tag tag) {
              if (tag != null) {
                nativeOnTagDiscovered(sessionToken, tag);
              }
            }
          },
          flags,
          null);
      return true;
    } catch (RuntimeException e) {
      return false;
    }
  }

  /**
   * Disables foreground NFC reader mode on {@code activity}.
   */
  public static boolean disableReaderMode(Activity activity, NfcAdapter adapter) {
    if (activity == null || adapter == null || Build.VERSION.SDK_INT < Build.VERSION_CODES.KITKAT) {
      return false;
    }
    try {
      adapter.disableReaderMode(activity);
      return true;
    } catch (RuntimeException e) {
      return false;
    }
  }

  private static native void nativeOnTagDiscovered(long sessionToken, Tag tag);
}
