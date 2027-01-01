package dev.nativeapi;

import android.media.MediaPlayer;

/**
 * Lightweight, zero-third-party-dependency Android callback bridge for
 * nativeapi's {@code AudioPlayer} module.
 *
 * <p>Routes {@link MediaPlayer} prepared, completion, seek-complete, and error
 * callbacks back to native C++ keyed by per-instance numeric IDs so multiple
 * independent {@code AudioPlayer} instances can coexist safely.
 */
public final class NativeApiAudioPlayer {
  private NativeApiAudioPlayer() {}

  public static void attachListeners(MediaPlayer player, final long instanceId) {
    if (player == null) {
      return;
    }
    player.setOnPreparedListener(
        new MediaPlayer.OnPreparedListener() {
          @Override
          public void onPrepared(MediaPlayer mp) {
            int durationMs = 0;
            try {
              durationMs = mp.getDuration();
            } catch (IllegalStateException ignored) {
              durationMs = 0;
            }
            nativeOnPrepared(instanceId, durationMs);
          }
        });
    player.setOnCompletionListener(
        new MediaPlayer.OnCompletionListener() {
          @Override
          public void onCompletion(MediaPlayer mp) {
            nativeOnCompletion(instanceId);
          }
        });
    player.setOnErrorListener(
        new MediaPlayer.OnErrorListener() {
          @Override
          public boolean onError(MediaPlayer mp, int what, int extra) {
            nativeOnError(instanceId, what, extra);
            return true;
          }
        });
    player.setOnSeekCompleteListener(
        new MediaPlayer.OnSeekCompleteListener() {
          @Override
          public void onSeekComplete(MediaPlayer mp) {
            nativeOnSeekComplete(instanceId);
          }
        });
  }

  public static void detachListeners(MediaPlayer player) {
    if (player == null) {
      return;
    }
    try {
      player.setOnPreparedListener(null);
      player.setOnCompletionListener(null);
      player.setOnErrorListener(null);
      player.setOnSeekCompleteListener(null);
    } catch (IllegalStateException ignored) {
    }
  }

  private static native void nativeOnPrepared(long instanceId, int durationMs);

  private static native void nativeOnCompletion(long instanceId);

  private static native void nativeOnError(long instanceId, int what, int extra);

  private static native void nativeOnSeekComplete(long instanceId);
}
