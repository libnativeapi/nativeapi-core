package dev.nativeapi;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;

/**
 * Lightweight, zero-third-party-dependency Android audio session callback bridge
 * for nativeapi's {@code AudioSession} module.
 *
 * <p>Provides Java callback implementations for {@link AudioManager.OnAudioFocusChangeListener},
 * {@link AudioManager#ACTION_AUDIO_BECOMING_NOISY} broadcasts, and API 23+
 * {@link AudioDeviceCallback} notifications.
 */
public final class NativeApiAudioSession {
  private NativeApiAudioSession() {}

  public static AudioManager.OnAudioFocusChangeListener createFocusChangeListener() {
    return new AudioManager.OnAudioFocusChangeListener() {
      @Override
      public void onAudioFocusChange(int focusChange) {
        nativeOnAudioFocusChange(focusChange);
      }
    };
  }

  public static final class MonitorHandle {
    final BroadcastReceiver noisyReceiver;
    final Object deviceCallback;

    MonitorHandle(BroadcastReceiver noisyReceiver, Object deviceCallback) {
      this.noisyReceiver = noisyReceiver;
      this.deviceCallback = deviceCallback;
    }
  }

  public static Object startRouteMonitoring(Context context, AudioManager audioManager) {
    if (context == null || audioManager == null) {
      return null;
    }
    BroadcastReceiver noisyReceiver =
        new BroadcastReceiver() {
          @Override
          public void onReceive(Context ctx, Intent intent) {
            if (intent != null
                && AudioManager.ACTION_AUDIO_BECOMING_NOISY.equals(intent.getAction())) {
              nativeOnBecomingNoisy();
            }
          }
        };

    IntentFilter filter = new IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY);
    try {
      if (Build.VERSION.SDK_INT >= 33) {
        context.registerReceiver(noisyReceiver, filter, Context.RECEIVER_NOT_EXPORTED);
      } else {
        context.registerReceiver(noisyReceiver, filter);
      }
    } catch (RuntimeException e) {
      noisyReceiver = null;
    }

    Object deviceCallback = null;
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
      final AudioDeviceCallback callback =
          new AudioDeviceCallback() {
            @Override
            public void onAudioDevicesAdded(AudioDeviceInfo[] addedDevices) {
              if (addedDevices != null && addedDevices.length > 0) {
                nativeOnAudioDevicesChanged(true);
              }
            }

            @Override
            public void onAudioDevicesRemoved(AudioDeviceInfo[] removedDevices) {
              if (removedDevices != null && removedDevices.length > 0) {
                nativeOnAudioDevicesChanged(false);
              }
            }
          };
      try {
        audioManager.registerAudioDeviceCallback(callback, new Handler(Looper.getMainLooper()));
        deviceCallback = callback;
      } catch (RuntimeException e) {
        deviceCallback = null;
      }
    }

    return new MonitorHandle(noisyReceiver, deviceCallback);
  }

  public static void stopRouteMonitoring(
      Context context, AudioManager audioManager, Object handleObj) {
    if (!(handleObj instanceof MonitorHandle)) {
      return;
    }
    final MonitorHandle handle = (MonitorHandle) handleObj;
    if (context != null && handle.noisyReceiver != null) {
      try {
        context.unregisterReceiver(handle.noisyReceiver);
      } catch (RuntimeException ignored) {
      }
    }
    if (audioManager != null
        && handle.deviceCallback != null
        && Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
      try {
        audioManager.unregisterAudioDeviceCallback((AudioDeviceCallback) handle.deviceCallback);
      } catch (RuntimeException ignored) {
      }
    }
  }

  private static native void nativeOnAudioFocusChange(int focusChange);

  private static native void nativeOnBecomingNoisy();

  private static native void nativeOnAudioDevicesChanged(boolean added);
}
