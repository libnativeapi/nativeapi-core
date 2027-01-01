package dev.nativeapi;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.Bitmap;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.os.Build;
import android.view.KeyEvent;

/**
 * Lightweight, zero-third-party-dependency Android media session callback and
 * {@link Notification.MediaStyle} notification card helper for nativeapi's
 * {@code MediaSession} module.
 */
@SuppressWarnings("deprecation")
public final class NativeApiMediaSession {
  // Matches MediaRemoteCommand enum ordinals in core/src/media_session.h.
  public static final int CMD_NONE = 0;
  public static final int CMD_PLAY = 1;
  public static final int CMD_PAUSE = 2;
  public static final int CMD_TOGGLE_PLAY_PAUSE = 3;
  public static final int CMD_STOP = 4;
  public static final int CMD_NEXT_TRACK = 5;
  public static final int CMD_PREVIOUS_TRACK = 6;
  public static final int CMD_SEEK_FORWARD = 7;
  public static final int CMD_SEEK_BACKWARD = 8;
  public static final int CMD_SEEK_TO = 9;

  private static final String CHANNEL_ID = "nativeapi_media_session";
  private static final String CHANNEL_NAME = "Media Playback";
  private static final int NOTIFICATION_ID = 0x4E414D53; // "NAMS"
  private static final String ACTION_MEDIA_CONTROL = "dev.nativeapi.MEDIA_SESSION_CONTROL";
  private static final String EXTRA_COMMAND = "command";

  private static final Object RECEIVER_LOCK = new Object();
  private static BroadcastReceiver sActionReceiver = null;

  private NativeApiMediaSession() {}

  public static MediaSession.Callback createCallback() {
    return new MediaSession.Callback() {
      @Override
      public void onPlay() {
        nativeOnRemoteCommand(CMD_PLAY, 0.0);
      }

      @Override
      public void onPause() {
        nativeOnRemoteCommand(CMD_PAUSE, 0.0);
      }

      @Override
      public void onStop() {
        nativeOnRemoteCommand(CMD_STOP, 0.0);
      }

      @Override
      public void onSkipToNext() {
        nativeOnRemoteCommand(CMD_NEXT_TRACK, 0.0);
      }

      @Override
      public void onSkipToPrevious() {
        nativeOnRemoteCommand(CMD_PREVIOUS_TRACK, 0.0);
      }

      @Override
      public void onFastForward() {
        nativeOnRemoteCommand(CMD_SEEK_FORWARD, 0.0);
      }

      @Override
      public void onRewind() {
        nativeOnRemoteCommand(CMD_SEEK_BACKWARD, 0.0);
      }

      @Override
      public void onSeekTo(long posMs) {
        nativeOnRemoteCommand(CMD_SEEK_TO, posMs > 0 ? posMs / 1000.0 : 0.0);
      }

      @Override
      public boolean onMediaButtonEvent(Intent mediaButtonEvent) {
        if (mediaButtonEvent != null && Intent.ACTION_MEDIA_BUTTON.equals(mediaButtonEvent.getAction())) {
          KeyEvent keyEvent = mediaButtonEvent.getParcelableExtra(Intent.EXTRA_KEY_EVENT);
          if (keyEvent != null && keyEvent.getAction() == KeyEvent.ACTION_DOWN) {
            final int keyCode = keyEvent.getKeyCode();
            if (keyCode == KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE
                || keyCode == KeyEvent.KEYCODE_HEADSETHOOK) {
              nativeOnRemoteCommand(CMD_TOGGLE_PLAY_PAUSE, 0.0);
              return true;
            }
          }
        }
        return super.onMediaButtonEvent(mediaButtonEvent);
      }
    };
  }

  private static void ensureReceiverRegistered(Context context) {
    synchronized (RECEIVER_LOCK) {
      if (sActionReceiver != null) {
        return;
      }
      BroadcastReceiver receiver =
          new BroadcastReceiver() {
            @Override
            public void onReceive(Context ctx, Intent intent) {
              if (intent != null && ACTION_MEDIA_CONTROL.equals(intent.getAction())) {
                int command = intent.getIntExtra(EXTRA_COMMAND, CMD_NONE);
                if (command != CMD_NONE) {
                  nativeOnRemoteCommand(command, 0.0);
                }
              }
            }
          };
      IntentFilter filter = new IntentFilter(ACTION_MEDIA_CONTROL);
      try {
        if (Build.VERSION.SDK_INT >= 33) {
          context.registerReceiver(receiver, filter, Context.RECEIVER_NOT_EXPORTED);
        } else {
          context.registerReceiver(receiver, filter);
        }
        sActionReceiver = receiver;
      } catch (RuntimeException ignored) {
      }
    }
  }

  private static PendingIntent buildActionIntent(Context context, int command) {
    Intent intent = new Intent(ACTION_MEDIA_CONTROL);
    intent.setPackage(context.getPackageName());
    intent.putExtra(EXTRA_COMMAND, command);
    int flags = PendingIntent.FLAG_UPDATE_CURRENT;
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
      flags |= PendingIntent.FLAG_IMMUTABLE;
    }
    return PendingIntent.getBroadcast(context, command, intent, flags);
  }

  public static void updateNotification(
      Context context,
      MediaSession.Token token,
      String title,
      String artist,
      String album,
      Bitmap artwork,
      boolean isPlaying,
      long enabledActionsMask) {
    if (context == null || token == null) {
      return;
    }
    NotificationManager nm =
        (NotificationManager) context.getSystemService(Context.NOTIFICATION_SERVICE);
    if (nm == null) {
      return;
    }

    ensureReceiverRegistered(context);

    Notification.Builder builder;
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
      NotificationChannel channel = nm.getNotificationChannel(CHANNEL_ID);
      if (channel == null) {
        channel =
            new NotificationChannel(CHANNEL_ID, CHANNEL_NAME, NotificationManager.IMPORTANCE_LOW);
        channel.setLockscreenVisibility(Notification.VISIBILITY_PUBLIC);
        channel.setShowBadge(false);
        nm.createNotificationChannel(channel);
      }
      builder = new Notification.Builder(context, CHANNEL_ID);
    } else {
      builder = new Notification.Builder(context);
    }

    int smallIcon = context.getApplicationInfo().icon;
    if (smallIcon == 0) {
      smallIcon = android.R.drawable.ic_media_play;
    }

    builder
        .setSmallIcon(smallIcon)
        .setContentTitle(title != null ? title : "")
        .setContentText(artist != null ? artist : "")
        .setOngoing(isPlaying)
        .setShowWhen(false)
        .setVisibility(Notification.VISIBILITY_PUBLIC);

    if (album != null && !album.isEmpty()) {
      builder.setSubText(album);
    }
    if (artwork != null) {
      builder.setLargeIcon(artwork);
    }

    int actionCount = 0;
    int[] compactIndices = new int[3];
    int compactCount = 0;

    if ((enabledActionsMask & PlaybackState.ACTION_SKIP_TO_PREVIOUS) != 0) {
      builder.addAction(
          new Notification.Action.Builder(
                  android.R.drawable.ic_media_previous,
                  "Previous",
                  buildActionIntent(context, CMD_PREVIOUS_TRACK))
              .build());
      if (compactCount < 3) {
        compactIndices[compactCount++] = actionCount;
      }
      actionCount++;
    }

    boolean canPlayPause =
        (enabledActionsMask
                & (PlaybackState.ACTION_PLAY
                    | PlaybackState.ACTION_PAUSE
                    | PlaybackState.ACTION_PLAY_PAUSE))
            != 0;
    if (canPlayPause) {
      int icon = isPlaying ? android.R.drawable.ic_media_pause : android.R.drawable.ic_media_play;
      String label = isPlaying ? "Pause" : "Play";
      int cmd;
      if ((enabledActionsMask & PlaybackState.ACTION_PLAY_PAUSE) != 0) {
        cmd = CMD_TOGGLE_PLAY_PAUSE;
      } else {
        cmd = isPlaying ? CMD_PAUSE : CMD_PLAY;
      }
      builder.addAction(
          new Notification.Action.Builder(icon, label, buildActionIntent(context, cmd)).build());
      if (compactCount < 3) {
        compactIndices[compactCount++] = actionCount;
      }
      actionCount++;
    }

    if ((enabledActionsMask & PlaybackState.ACTION_SKIP_TO_NEXT) != 0) {
      builder.addAction(
          new Notification.Action.Builder(
                  android.R.drawable.ic_media_next,
                  "Next",
                  buildActionIntent(context, CMD_NEXT_TRACK))
              .build());
      if (compactCount < 3) {
        compactIndices[compactCount++] = actionCount;
      }
      actionCount++;
    }

    if ((enabledActionsMask & PlaybackState.ACTION_STOP) != 0) {
      builder.addAction(
          new Notification.Action.Builder(
                  android.R.drawable.ic_menu_close_clear_cancel,
                  "Stop",
                  buildActionIntent(context, CMD_STOP))
              .build());
      actionCount++;
    }

    Notification.MediaStyle style = new Notification.MediaStyle().setMediaSession(token);
    if (compactCount > 0) {
      int[] compact = new int[compactCount];
      System.arraycopy(compactIndices, 0, compact, 0, compactCount);
      style.setShowActionsInCompactView(compact);
    }
    builder.setStyle(style);

    try {
      nm.notify(NOTIFICATION_ID, builder.build());
    } catch (RuntimeException ignored) {
      // Android 13+ may throw SecurityException without POST_NOTIFICATIONS; keep MediaSession alive.
    }
  }

  public static void cancelNotification(Context context) {
    if (context == null) {
      return;
    }
    NotificationManager nm =
        (NotificationManager) context.getSystemService(Context.NOTIFICATION_SERVICE);
    if (nm != null) {
      try {
        nm.cancel(NOTIFICATION_ID);
      } catch (RuntimeException ignored) {
      }
    }
    synchronized (RECEIVER_LOCK) {
      if (sActionReceiver != null) {
        try {
          context.unregisterReceiver(sActionReceiver);
        } catch (RuntimeException ignored) {
        }
        sActionReceiver = null;
      }
    }
  }

  private static native void nativeOnRemoteCommand(int command, double seekPositionSeconds);
}
