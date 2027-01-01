package dev.nativeapi;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.net.Uri;
import android.os.Build;

import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Lightweight, zero-AndroidX BroadcastReceiver used by NativeAPI's Android
 * NotificationManager to deliver delayed notifications scheduled through
 * {@link android.app.AlarmManager#setAndAllowWhileIdle}.
 *
 * <p>Declare this receiver in {@code AndroidManifest.xml} with
 * {@code android:exported="false"} to support delayed delivery even if the app
 * process is stopped; when omitted from the manifest, NativeAPI also registers
 * a dynamic receiver while the process is alive.
 */
@SuppressWarnings("deprecation")
public final class NativeApiNotificationReceiver extends BroadcastReceiver {
  public static final String ACTION_DELIVER = "dev.nativeapi.ACTION_DELIVER_NOTIFICATION";
  public static final String DEFAULT_CHANNEL_ID = "nativeapi_default";
  public static final String SILENT_CHANNEL_ID = "nativeapi_default_silent";
  public static final int NOTIFICATION_ID = 0x4e41;

  public static final String EXTRA_TAG = "nativeapi.notification.tag";
  public static final String EXTRA_ACTION_INDEX = "nativeapi.notification.action_index";
  public static final String EXTRA_PAYLOAD = "nativeapi.notification.payload";
  public static final String EXTRA_ARGUMENT = "nativeapi.notification.argument";
  public static final String EXTRA_TITLE = "nativeapi.notification.title";
  public static final String EXTRA_SUBTITLE = "nativeapi.notification.subtitle";
  public static final String EXTRA_BODY = "nativeapi.notification.body";
  public static final String EXTRA_CHANNEL_ID = "nativeapi.notification.channel_id";
  public static final String EXTRA_ACTIONS = "nativeapi.notification.actions";
  public static final String EXTRA_IS_SILENT = "nativeapi.notification.is_silent";
  public static final String EXTRA_BADGE_NUMBER = "nativeapi.notification.badge_number";

  private static final AtomicBoolean DYNAMIC_REGISTERED = new AtomicBoolean(false);

  public static void ensureDynamicReceiver(Context context) {
    if (context == null || !DYNAMIC_REGISTERED.compareAndSet(false, true)) {
      return;
    }
    final Context appContext =
        context.getApplicationContext() != null ? context.getApplicationContext() : context;
    final IntentFilter filter = new IntentFilter(ACTION_DELIVER);
    filter.addDataScheme("nativeapi-notification");
    try {
      if (Build.VERSION.SDK_INT >= 33) {
        appContext.registerReceiver(
            new NativeApiNotificationReceiver(), filter, Context.RECEIVER_NOT_EXPORTED);
      } else {
        appContext.registerReceiver(new NativeApiNotificationReceiver(), filter);
      }
    } catch (RuntimeException e) {
      DYNAMIC_REGISTERED.set(false);
    }
  }

  @Override
  public void onReceive(Context context, Intent intent) {
    if (context == null || intent == null) {
      return;
    }
    final String tag = intent.getStringExtra(EXTRA_TAG);
    if (tag == null || tag.isEmpty()) {
      return;
    }
    final String title = safeString(intent.getStringExtra(EXTRA_TITLE));
    final String subtitle = safeString(intent.getStringExtra(EXTRA_SUBTITLE));
    final String body = safeString(intent.getStringExtra(EXTRA_BODY));
    final String channelIdExtra = intent.getStringExtra(EXTRA_CHANNEL_ID);
    final boolean isSilent = intent.getBooleanExtra(EXTRA_IS_SILENT, false);
    final String channelId =
        (channelIdExtra != null && !channelIdExtra.isEmpty())
            ? channelIdExtra
            : (isSilent ? SILENT_CHANNEL_ID : DEFAULT_CHANNEL_ID);
    final String payload = safeString(intent.getStringExtra(EXTRA_PAYLOAD));
    final String[] actions = intent.getStringArrayExtra(EXTRA_ACTIONS);
    final int badgeNumber = intent.getIntExtra(EXTRA_BADGE_NUMBER, -1);

    final NotificationManager manager =
        (NotificationManager) context.getSystemService(Context.NOTIFICATION_SERVICE);
    if (manager == null) {
      return;
    }

    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
      if (DEFAULT_CHANNEL_ID.equals(channelId)) {
        final NotificationChannel defaultChannel =
            new NotificationChannel(
                DEFAULT_CHANNEL_ID, "Notifications", NotificationManager.IMPORTANCE_DEFAULT);
        manager.createNotificationChannel(defaultChannel);
      } else if (SILENT_CHANNEL_ID.equals(channelId)) {
        final NotificationChannel silentChannel =
            new NotificationChannel(
                SILENT_CHANNEL_ID, "Silent Notifications", NotificationManager.IMPORTANCE_LOW);
        silentChannel.setSound(null, null);
        silentChannel.enableVibration(false);
        manager.createNotificationChannel(silentChannel);
      }
    }

    final Notification.Builder builder =
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.O
            ? new Notification.Builder(context, channelId)
            : new Notification.Builder(context);

    int icon = context.getApplicationInfo() != null ? context.getApplicationInfo().icon : 0;
    if (icon == 0) {
      icon = android.R.drawable.ic_dialog_info;
    }
    builder.setSmallIcon(icon);
    builder.setContentTitle(title);
    builder.setContentText(body);
    if (!subtitle.isEmpty()) {
      builder.setSubText(subtitle);
    }
    builder.setAutoCancel(true);
    if (badgeNumber >= 0) {
      builder.setNumber(badgeNumber);
    }
    if (isSilent) {
      builder.setOnlyAlertOnce(true);
      if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) {
        builder.setSound(null);
        builder.setDefaults(0);
      }
    }

    final PendingIntent contentIntent = buildLaunchPendingIntent(context, tag, -1, payload);
    if (contentIntent != null) {
      builder.setContentIntent(contentIntent);
    }

    if (actions != null) {
      for (int i = 0; i < actions.length; ++i) {
        final String label = actions[i];
        if (label == null || label.isEmpty()) {
          continue;
        }
        final PendingIntent actionIntent = buildLaunchPendingIntent(context, tag, i, payload);
        if (actionIntent != null) {
          builder.addAction(0, label, actionIntent);
        }
      }
    }

    try {
      manager.notify(tag, NOTIFICATION_ID, builder.build());
    } catch (SecurityException ignored) {
      // Missing POST_NOTIFICATIONS runtime grant on API 33+.
    }
  }

  private static PendingIntent buildLaunchPendingIntent(
      Context context, String tag, int actionIndex, String payload) {
    final Intent launch =
        context.getPackageManager().getLaunchIntentForPackage(context.getPackageName());
    if (launch == null) {
      return null;
    }
    launch.setFlags(
        Intent.FLAG_ACTIVITY_SINGLE_TOP
            | Intent.FLAG_ACTIVITY_CLEAR_TOP
            | Intent.FLAG_ACTIVITY_NEW_TASK);
    final String argument = buildArgument(tag, actionIndex);
    launch.setData(Uri.parse("nativeapi-notification://activate?" + argument));
    launch.putExtra(EXTRA_TAG, tag);
    launch.putExtra(EXTRA_ACTION_INDEX, actionIndex);
    launch.putExtra(EXTRA_PAYLOAD, payload);
    launch.putExtra(EXTRA_ARGUMENT, argument);
    int flags = PendingIntent.FLAG_UPDATE_CURRENT;
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
      flags |= PendingIntent.FLAG_IMMUTABLE;
    }
    final int requestCode = (tag + "#" + actionIndex).hashCode() & 0x7fffffff;
    return PendingIntent.getActivity(context, requestCode, launch, flags);
  }

  private static String buildArgument(String tag, int actionIndex) {
    final StringBuilder sb = new StringBuilder("tag=");
    final byte[] bytes = tag.getBytes(java.nio.charset.StandardCharsets.UTF_8);
    final char[] hex = "0123456789ABCDEF".toCharArray();
    for (byte b : bytes) {
      final int c = b & 0xff;
      if ((c >= 'a' && c <= 'z')
          || (c >= 'A' && c <= 'Z')
          || (c >= '0' && c <= '9')
          || c == '-'
          || c == '_'
          || c == '.') {
        sb.append((char) c);
      } else {
        sb.append('%');
        sb.append(hex[c >> 4]);
        sb.append(hex[c & 15]);
      }
    }
    sb.append(actionIndex < 0 ? "&action=open" : "&action=button");
    if (actionIndex > 0) {
      sb.append("&index=").append(actionIndex);
    }
    return sb.toString();
  }

  private static String safeString(String value) {
    return value != null ? value : "";
  }
}
