package dev.nativeapi;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Application;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.ComponentCallbacks;
import android.content.ComponentName;
import android.content.ComponentCallbacks2;
import android.content.Context;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.NetworkRequest;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.view.DisplayCutout;
import android.view.Window;
import android.view.WindowInsets;

import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Lightweight, zero-third-party-dependency Android host bridge for nativeapi.
 *
 * <p>Call {@link #initialize(Context)} from {@link Application#onCreate()} after
 * loading the native shared library containing nativeapi core. This binds the
 * process-wide {@code ApplicationContext} and main-thread {@code ALooper} before
 * the first frame, tracks the top-most {@link Activity} via
 * {@link Application.ActivityLifecycleCallbacks}, forwards configuration changes,
 * and hosts a headless {@link ProxyFragment} to launch and intercept
 * {@code startActivityForResult} and {@code requestPermissions} without requiring
 * {@code ANativeActivity} or AndroidX.
 */
@SuppressWarnings("deprecation")
public final class NativeApiHost {
  public static final int LIFECYCLE_CREATED = 0;
  public static final int LIFECYCLE_STARTED = 1;
  public static final int LIFECYCLE_RESUMED = 2;
  public static final int LIFECYCLE_PAUSED = 3;
  public static final int LIFECYCLE_STOPPED = 4;
  public static final int LIFECYCLE_DESTROYED = 5;

  public static final int DISPLAY_ADDED = 0;
  public static final int DISPLAY_REMOVED = 1;
  public static final int DISPLAY_CHANGED = 2;

  private static final String PROXY_FRAGMENT_TAG = "dev.nativeapi.NativeApiHost.ProxyFragment";
  private static final Handler MAIN_HANDLER = new Handler(Looper.getMainLooper());
  private static final AtomicBoolean CALLBACKS_REGISTERED = new AtomicBoolean(false);
  private static final ConcurrentHashMap<Long, ActiveMessageDialog> ACTIVE_DIALOGS =
      new ConcurrentHashMap<Long, ActiveMessageDialog>();
  private static final ConcurrentHashMap<Long, BroadcastReceiver> ACTIVE_SHARE_RECEIVERS =
      new ConcurrentHashMap<Long, BroadcastReceiver>();
  private static final String SHARE_CHOSEN_ACTION_PREFIX = "dev.nativeapi.SHARE_CHOSEN.";
  private static final int PENDING_INTENT_FLAG_MUTABLE = 0x02000000;
  private static final int RECEIVER_NOT_EXPORTED_FLAG = 0x00000004;

  private static final class ActiveMessageDialog {
    AlertDialog dialog;
    EditText input;
    CheckBox checkbox;
    ProgressBar progress;
    final AtomicBoolean settled = new AtomicBoolean(false);
  }

  private static final Object NETWORK_CALLBACK_LOCK = new Object();
  private static ConnectivityManager.NetworkCallback sNetworkCallback = null;
  private static final Object DISPLAY_LOCK = new Object();
  private static DisplayManager.DisplayListener sDisplayListener;

  private NativeApiHost() {}

  /**
   * Loads the given native library name and initializes the Android runtime seam.
   */
  public static boolean initialize(Context context, String libraryName) {
    if (libraryName != null && !libraryName.isEmpty()) {
      System.loadLibrary(libraryName);
    }
    return initialize(context);
  }

  /**
   * Initializes the nativeapi Android runtime seam and registers process-wide
   * Activity lifecycle and configuration callbacks. Safe to call multiple times.
   *
   * <p>When called on the Android UI main thread (such as {@link Application#onCreate()}),
   * native initialization runs synchronously before returning so background threads
   * can immediately call {@code RunOnMainThread} before the first frame renders.
   */
  public static boolean initialize(Context context) {
    if (context == null) {
      return false;
    }

    final Context appContext =
        context.getApplicationContext() != null ? context.getApplicationContext() : context;
    final Application application =
        appContext instanceof Application
            ? (Application) appContext
            : (context instanceof Application ? (Application) context : null);
    final Activity initialActivity = context instanceof Activity ? (Activity) context : null;

    if (Looper.myLooper() == Looper.getMainLooper()) {
      return initializeOnMainThread(appContext, application, initialActivity);
    }

    final boolean[] result = new boolean[] {false};
    final CountDownLatch latch = new CountDownLatch(1);
    final boolean posted =
        MAIN_HANDLER.post(
            new Runnable() {
              @Override
              public void run() {
                try {
                  result[0] = initializeOnMainThread(appContext, application, initialActivity);
                } finally {
                  latch.countDown();
                }
              }
            });
    if (!posted) {
      return false;
    }
    try {
      latch.await();
    } catch (InterruptedException e) {
      Thread.currentThread().interrupt();
      return false;
    }
    return result[0];
  }

  private static boolean initializeOnMainThread(
      Context appContext, Application application, Activity initialActivity) {
    final boolean ok = nativeInitialize(appContext);
    if (!ok) {
      return false;
    }
    if (application != null && CALLBACKS_REGISTERED.compareAndSet(false, true)) {
      registerApplicationCallbacks(application);
    }
    if (initialActivity != null) {
      nativeAttachActivity(initialActivity);
    }
    return true;
  }

  public static void attachActivity(Activity activity) {
    if (activity != null) {
      nativeAttachActivity(activity);
      installWindowInsetsListener(activity);
    }
  }

  /**
   * Installs a non-destructive {@link View.OnApplyWindowInsetsListener} on
   * {@code activity}'s decor view so safe-area and software keyboard inset
   * changes are forwarded to nativeapi without swallowing insets from the host.
   */
  public static void installWindowInsetsListener(final Activity activity) {
    if (activity == null || Build.VERSION.SDK_INT < Build.VERSION_CODES.KITKAT_WATCH) {
      return;
    }
    runOnMainThreadSync(
        new MainCallable() {
          @Override
          public boolean call() {
            if (isActivityInvalid(activity)) {
              return false;
            }
            final Window window = activity.getWindow();
            if (window == null) {
              return false;
            }
            final View decorView = window.getDecorView();
            if (decorView == null) {
              return false;
            }
            decorView.setOnApplyWindowInsetsListener(
                new View.OnApplyWindowInsetsListener() {
                  @Override
                  public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
                    dispatchInsetsToNative(activity, v, insets);
                    return v.onApplyWindowInsets(insets);
                  }
                });
            decorView.requestApplyInsets();
            return true;
          }
        });
  }

  private static void dispatchInsetsToNative(Activity activity, View view, WindowInsets insets) {
    if (activity == null || view == null || insets == null) {
      return;
    }
    float density = 1.0f;
    if (view.getResources() != null && view.getResources().getDisplayMetrics() != null) {
      final float d = view.getResources().getDisplayMetrics().density;
      if (d > 0.0f) {
        density = d;
      }
    }
    double safeTop = 0.0;
    double safeRight = 0.0;
    double safeBottom = 0.0;
    double safeLeft = 0.0;
    double kbTop = 0.0;
    double kbRight = 0.0;
    double kbBottom = 0.0;
    double kbLeft = 0.0;

    if (Build.VERSION.SDK_INT >= 30) {
      final android.graphics.Insets safe =
          insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
      safeTop = safe.top / density;
      safeRight = safe.right / density;
      safeBottom = safe.bottom / density;
      safeLeft = safe.left / density;

      final android.graphics.Insets ime = insets.getInsets(WindowInsets.Type.ime());
      kbTop = ime.top / density;
      kbRight = ime.right / density;
      kbBottom = ime.bottom / density;
      kbLeft = ime.left / density;
    } else {
      safeTop = insets.getSystemWindowInsetTop() / density;
      safeRight = insets.getSystemWindowInsetRight() / density;
      safeBottom = insets.getSystemWindowInsetBottom() / density;
      safeLeft = insets.getSystemWindowInsetLeft() / density;
      if (Build.VERSION.SDK_INT >= 28) {
        final DisplayCutout cutout = insets.getDisplayCutout();
        if (cutout != null) {
          safeTop = Math.max(safeTop, cutout.getSafeInsetTop() / density);
          safeRight = Math.max(safeRight, cutout.getSafeInsetRight() / density);
          safeBottom = Math.max(safeBottom, cutout.getSafeInsetBottom() / density);
          safeLeft = Math.max(safeLeft, cutout.getSafeInsetLeft() / density);
        }
      }
    }

    nativeDispatchWindowInsets(
        activity, safeTop, safeRight, safeBottom, safeLeft, kbTop, kbRight, kbBottom, kbLeft);
  }

  public static void detachActivity(Activity activity) {
    if (activity != null) {
      nativeDetachActivity(activity);
    }
  }

  public static boolean onNewIntent(Intent intent) {
    return onNewIntent(intent, false);
  }

  public static boolean onNewIntent(Intent intent, boolean isLaunch) {
    if (intent == null) {
      return false;
    }
    return nativeDispatchNewIntent(intent, isLaunch);
  }

  public static void onConfigurationChanged(Configuration newConfig) {
    if (newConfig != null) {
      nativeDispatchConfigurationChanged(newConfig);
    }
  }

  public static void onTrimMemory(int level) {
    nativeDispatchTrimMemory(level);
  }

  public static boolean registerDisplayListener(final Context context) {
    if (context == null || Build.VERSION.SDK_INT < Build.VERSION_CODES.JELLY_BEAN_MR1) {
      return false;
    }
    synchronized (DISPLAY_LOCK) {
      if (sDisplayListener != null) {
        return true;
      }
      final Object service = context.getSystemService(Context.DISPLAY_SERVICE);
      if (!(service instanceof DisplayManager)) {
        return false;
      }
      final DisplayManager dm = (DisplayManager) service;
      final DisplayManager.DisplayListener listener =
          new DisplayManager.DisplayListener() {
            @Override
            public void onDisplayAdded(int displayId) {
              nativeDispatchDisplayEvent(DISPLAY_ADDED, displayId);
            }

            @Override
            public void onDisplayRemoved(int displayId) {
              nativeDispatchDisplayEvent(DISPLAY_REMOVED, displayId);
            }

            @Override
            public void onDisplayChanged(int displayId) {
              nativeDispatchDisplayEvent(DISPLAY_CHANGED, displayId);
            }
          };
      dm.registerDisplayListener(listener, MAIN_HANDLER);
      sDisplayListener = listener;
      return true;
    }
  }

  public static void unregisterDisplayListener(final Context context) {
    if (context == null || Build.VERSION.SDK_INT < Build.VERSION_CODES.JELLY_BEAN_MR1) {
      return;
    }
    synchronized (DISPLAY_LOCK) {
      if (sDisplayListener == null) {
        return;
      }
      final Object service = context.getSystemService(Context.DISPLAY_SERVICE);
      if (service instanceof DisplayManager) {
        ((DisplayManager) service).unregisterDisplayListener(sDisplayListener);
      }
      sDisplayListener = null;
    }
  }

  public static boolean onActivityResult(int requestCode, int resultCode, Intent data) {
    return nativeDispatchActivityResult(requestCode, resultCode, data);
  }

  public static boolean onRequestPermissionsResult(
      int requestCode, String[] permissions, int[] grantResults) {
    return nativeDispatchRequestPermissionsResult(requestCode, permissions, grantResults);
  }

  /**
   * Launches {@code intent} through a headless {@link ProxyFragment} attached to
   * {@code activity} so the result is automatically intercepted and routed to
   * {@link #nativeDispatchActivityResult(int, int, Intent)}.
   */
  public static boolean launchActivityForResult(
      final Activity activity, final Intent intent, final int requestCode) {
    if (activity == null || intent == null || requestCode < 0) {
      return false;
    }
    return runOnMainThreadSync(
        new MainCallable() {
          @Override
          public boolean call() {
            final ProxyFragment proxy = findOrAttachProxyFragment(activity);
            if (proxy == null) {
              return false;
            }
            try {
              proxy.startActivityForResult(intent, requestCode);
              return true;
            } catch (RuntimeException e) {
              return false;
            }
          }
        });
  }

  /**
   * Requests runtime {@code permissions} through a headless {@link ProxyFragment}
   * attached to {@code activity} so results are automatically routed to
   * {@link #nativeDispatchRequestPermissionsResult(int, String[], int[])}.
   */
  public static boolean launchRequestPermissions(
      final Activity activity, final String[] permissions, final int requestCode) {
    if (activity == null || permissions == null || permissions.length == 0 || requestCode < 0) {
      return false;
    }
    return runOnMainThreadSync(
        new MainCallable() {
          @Override
          public boolean call() {
            if (Build.VERSION.SDK_INT < Build.VERSION_CODES.M) {
              final int[] grants = new int[permissions.length];
              for (int i = 0; i < permissions.length; ++i) {
                grants[i] = PackageManager.PERMISSION_GRANTED;
              }
              nativeDispatchRequestPermissionsResult(requestCode, permissions, grants);
              return true;
            }
            final ProxyFragment proxy = findOrAttachProxyFragment(activity);
            if (proxy == null) {
              return false;
            }
            try {
              proxy.requestPermissions(permissions, requestCode);
              return true;
            } catch (RuntimeException e) {
              return false;
            }
          }
        });
  }

  /**
   * Presents an {@link AlertDialog} on the main thread with optional text input,
   * checkbox, and progress bar, reporting dismissal via
   * {@link #nativeDispatchMessageDialogResult(long, int, String, boolean)}.
   */
  public static boolean showMessageDialog(
      final Activity activity,
      final long token,
      final String title,
      final String message,
      final String primaryLabel,
      final String secondaryLabel,
      final String closeLabel,
      final boolean inputEnabled,
      final String initialInput,
      final String checkboxLabel,
      final boolean checkboxChecked,
      final double progressValue) {
    if (activity == null || token == 0) {
      return false;
    }
    return runOnMainThreadSync(
        new MainCallable() {
          @Override
          public boolean call() {
            if (isActivityInvalid(activity)) {
              return false;
            }
            try {
              final ActiveMessageDialog entry = new ActiveMessageDialog();
              final AlertDialog.Builder builder = new AlertDialog.Builder(activity);
              if (title != null && !title.isEmpty()) {
                builder.setTitle(title);
              }
              if (message != null && !message.isEmpty()) {
                builder.setMessage(message);
              }

              final boolean hasCheckbox = checkboxLabel != null && !checkboxLabel.isEmpty();
              final boolean hasProgress = progressValue != -2.0;
              if (inputEnabled || hasCheckbox || hasProgress) {
                final LinearLayout container = new LinearLayout(activity);
                container.setOrientation(LinearLayout.VERTICAL);
                final int pad =
                    (int) (16 * activity.getResources().getDisplayMetrics().density);
                container.setPadding(pad, pad / 2, pad, 0);

                if (inputEnabled) {
                  final EditText edit = new EditText(activity);
                  if (initialInput != null) {
                    edit.setText(initialInput);
                  }
                  container.addView(edit);
                  entry.input = edit;
                }
                if (hasCheckbox) {
                  final CheckBox box = new CheckBox(activity);
                  box.setText(checkboxLabel);
                  box.setChecked(checkboxChecked);
                  container.addView(box);
                  entry.checkbox = box;
                }
                if (hasProgress) {
                  final ProgressBar bar =
                      new ProgressBar(
                          activity, null, android.R.attr.progressBarStyleHorizontal);
                  bar.setMax(1000);
                  applyProgress(bar, progressValue);
                  container.addView(bar);
                  entry.progress = bar;
                }
                builder.setView(container);
              }

              final Runnable settleClose =
                  new Runnable() {
                    @Override
                    public void run() {
                      settleMessageDialog(token, entry, 3);
                    }
                  };

              final boolean hasAnyButton =
                  (primaryLabel != null && !primaryLabel.isEmpty())
                      || (secondaryLabel != null && !secondaryLabel.isEmpty())
                      || (closeLabel != null && !closeLabel.isEmpty());

              if (primaryLabel != null && !primaryLabel.isEmpty()) {
                builder.setPositiveButton(
                    primaryLabel,
                    new DialogInterface.OnClickListener() {
                      @Override
                      public void onClick(DialogInterface d, int which) {
                        settleMessageDialog(token, entry, 1);
                      }
                    });
              }
              if (secondaryLabel != null && !secondaryLabel.isEmpty()) {
                builder.setNeutralButton(
                    secondaryLabel,
                    new DialogInterface.OnClickListener() {
                      @Override
                      public void onClick(DialogInterface d, int which) {
                        settleMessageDialog(token, entry, 2);
                      }
                    });
              }
              if (closeLabel != null && !closeLabel.isEmpty()) {
                builder.setNegativeButton(
                    closeLabel,
                    new DialogInterface.OnClickListener() {
                      @Override
                      public void onClick(DialogInterface d, int which) {
                        settleClose.run();
                      }
                    });
              } else if (!hasAnyButton) {
                builder.setPositiveButton(
                    "OK",
                    new DialogInterface.OnClickListener() {
                      @Override
                      public void onClick(DialogInterface d, int which) {
                        settleClose.run();
                      }
                    });
              }

              builder.setOnCancelListener(
                  new DialogInterface.OnCancelListener() {
                    @Override
                    public void onCancel(DialogInterface d) {
                      settleClose.run();
                    }
                  });
              builder.setOnDismissListener(
                  new DialogInterface.OnDismissListener() {
                    @Override
                    public void onDismiss(DialogInterface d) {
                      settleClose.run();
                    }
                  });

              final AlertDialog dialog = builder.create();
              entry.dialog = dialog;
              ACTIVE_DIALOGS.put(token, entry);
              dialog.show();
              return true;
            } catch (RuntimeException e) {
              ACTIVE_DIALOGS.remove(token);
              return false;
            }
          }
        });
  }

  public static boolean updateMessageDialog(
      final long token,
      final String title,
      final String message,
      final boolean inputEnabled,
      final String inputText,
      final String checkboxLabel,
      final boolean checkboxChecked,
      final double progressValue) {
    final ActiveMessageDialog entry = ACTIVE_DIALOGS.get(token);
    if (entry == null) {
      return false;
    }
    MAIN_HANDLER.post(
        new Runnable() {
          @Override
          public void run() {
            if (entry.dialog == null || !entry.dialog.isShowing()) {
              return;
            }
            if (title != null) {
              entry.dialog.setTitle(title);
            }
            if (message != null) {
              entry.dialog.setMessage(message);
            }
            if (entry.input != null) {
              entry.input.setVisibility(inputEnabled ? View.VISIBLE : View.GONE);
              if (inputText != null && !inputText.equals(entry.input.getText().toString())) {
                entry.input.setText(inputText);
              }
            }
            if (entry.checkbox != null) {
              final boolean visible = checkboxLabel != null && !checkboxLabel.isEmpty();
              entry.checkbox.setVisibility(visible ? View.VISIBLE : View.GONE);
              if (visible) {
                entry.checkbox.setText(checkboxLabel);
                entry.checkbox.setChecked(checkboxChecked);
              }
            }
            if (entry.progress != null) {
              applyProgress(entry.progress, progressValue);
            }
          }
        });
    return true;
  }

  public static boolean dismissMessageDialog(final long token) {
    final ActiveMessageDialog entry = ACTIVE_DIALOGS.get(token);
    if (entry == null) {
      return false;
    }
    MAIN_HANDLER.post(
        new Runnable() {
          @Override
          public void run() {
            if (entry.dialog != null && entry.dialog.isShowing()) {
              entry.dialog.dismiss();
            }
            settleMessageDialog(token, entry, 3);
          }
        });
    return true;
  }

  /**
   * Wraps {@code sendIntent} in an {@link Intent#createChooser} backed by a one-shot
   * {@link BroadcastReceiver} and {@link PendingIntent#getIntentSender()} (API 22+)
   * to capture {@link Intent#EXTRA_CHOSEN_COMPONENT} and report it via
   * {@link #nativeDispatchShareChosen(long, String)}.
   */
  public static Intent createShareChooserIntent(
      Context context, final long token, Intent sendIntent, String chooserTitle) {
    if (context == null || sendIntent == null) {
      return null;
    }
    final Context appContext =
        context.getApplicationContext() != null ? context.getApplicationContext() : context;
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.LOLLIPOP_MR1 || token == 0) {
      return null;
    }

    final String action = SHARE_CHOSEN_ACTION_PREFIX + token;
    final BroadcastReceiver receiver =
        new BroadcastReceiver() {
          @Override
          public void onReceive(Context c, Intent intent) {
            cancelShareChooserReceiver(appContext, token);
            String chosenTarget = "";
            if (intent != null) {
              try {
                final ComponentName component =
                    intent.getParcelableExtra(Intent.EXTRA_CHOSEN_COMPONENT);
                if (component != null) {
                  chosenTarget = component.flattenToShortString();
                }
              } catch (RuntimeException ignored) {
              }
            }
            nativeDispatchShareChosen(token, chosenTarget);
          }
        };

    final IntentFilter filter = new IntentFilter(action);
    boolean registered = false;
    try {
      if (Build.VERSION.SDK_INT >= 33) {
        final java.lang.reflect.Method registerMethod =
            Context.class.getMethod(
                "registerReceiver", BroadcastReceiver.class, IntentFilter.class, int.class);
        registerMethod.invoke(appContext, receiver, filter, RECEIVER_NOT_EXPORTED_FLAG);
      } else {
        appContext.registerReceiver(receiver, filter);
      }
      ACTIVE_SHARE_RECEIVERS.put(token, receiver);
      registered = true;
    } catch (Exception ignored) {
      registered = false;
    }

    if (!registered) {
      return null;
    }

    final Intent callbackIntent = new Intent(action);
    callbackIntent.setPackage(appContext.getPackageName());
    int piFlags = PendingIntent.FLAG_UPDATE_CURRENT;
    if (Build.VERSION.SDK_INT >= 31) {
      piFlags |= PENDING_INTENT_FLAG_MUTABLE;
    }
    final int requestCode = (int) (token & 0x7FFFFFFFL);
    final PendingIntent pi =
        PendingIntent.getBroadcast(appContext, requestCode, callbackIntent, piFlags);
    if (pi == null) {
      cancelShareChooserReceiver(appContext, token);
      return null;
    }
    return Intent.createChooser(sendIntent, chooserTitle, pi.getIntentSender());
  }

  /**
   * Unregisters any pending one-shot share-chooser {@link BroadcastReceiver} for {@code token}.
   */
  public static void cancelShareChooserReceiver(Context context, long token) {
    final BroadcastReceiver receiver = ACTIVE_SHARE_RECEIVERS.remove(token);
    if (receiver == null || context == null) {
      return;
    }
    final Context appContext =
        context.getApplicationContext() != null ? context.getApplicationContext() : context;
    try {
      appContext.unregisterReceiver(receiver);
    } catch (IllegalArgumentException ignored) {
    }
  }

  private static void applyProgress(ProgressBar bar, double progressValue) {
    if (progressValue == -2.0) {
      bar.setVisibility(View.GONE);
      return;
    }
    bar.setVisibility(View.VISIBLE);
    if (progressValue == -1.0) {
      bar.setIndeterminate(true);
    } else {
      bar.setIndeterminate(false);
      final double clamped = Math.max(0.0, Math.min(1.0, progressValue));
      bar.setProgress((int) Math.round(clamped * 1000.0));
    }
  }

  private static void settleMessageDialog(long token, ActiveMessageDialog entry, int result) {
    if (!entry.settled.compareAndSet(false, true)) {
      return;
    }
    ACTIVE_DIALOGS.remove(token);
    final String inputText =
        entry.input != null && entry.input.getText() != null
            ? entry.input.getText().toString()
            : "";
    final boolean checked = entry.checkbox != null && entry.checkbox.isChecked();
    nativeDispatchMessageDialogResult(token, result, inputText, checked);
  }

  private static void registerApplicationCallbacks(Application application) {
    application.registerActivityLifecycleCallbacks(
        new Application.ActivityLifecycleCallbacks() {
          @Override
          public void onActivityCreated(Activity activity, Bundle savedInstanceState) {
            nativeDispatchActivityLifecycle(activity, LIFECYCLE_CREATED);
            installWindowInsetsListener(activity);
            if (savedInstanceState == null && activity != null) {
              final Intent launchIntent = activity.getIntent();
              if (launchIntent != null
                  && (launchIntent.getFlags() & Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY) == 0) {
                nativeDispatchNewIntent(launchIntent, true);
              }
            }
          }

          @Override
          public void onActivityStarted(Activity activity) {
            nativeDispatchActivityLifecycle(activity, LIFECYCLE_STARTED);
          }

          @Override
          public void onActivityResumed(Activity activity) {
            nativeDispatchActivityLifecycle(activity, LIFECYCLE_RESUMED);
          }

          @Override
          public void onActivityPaused(Activity activity) {
            nativeDispatchActivityLifecycle(activity, LIFECYCLE_PAUSED);
          }

          @Override
          public void onActivityStopped(Activity activity) {
            nativeDispatchActivityLifecycle(activity, LIFECYCLE_STOPPED);
          }

          @Override
          public void onActivitySaveInstanceState(Activity activity, Bundle outState) {}

          @Override
          public void onActivityDestroyed(Activity activity) {
            nativeDispatchActivityLifecycle(activity, LIFECYCLE_DESTROYED);
          }
        });

    application.registerComponentCallbacks(
        new ComponentCallbacks2() {
          @Override
          public void onConfigurationChanged(Configuration newConfig) {
            if (newConfig != null) {
              nativeDispatchConfigurationChanged(newConfig);
            }
          }

          @Override
          public void onLowMemory() {
            nativeDispatchTrimMemory(ComponentCallbacks2.TRIM_MEMORY_COMPLETE);
          }

          @Override
          public void onTrimMemory(int level) {
            nativeDispatchTrimMemory(level);
          }
        });
  }

  private static boolean isActivityInvalid(Activity activity) {
    if (activity == null || activity.isFinishing()) {
      return true;
    }
    return Build.VERSION.SDK_INT >= Build.VERSION_CODES.JELLY_BEAN_MR1 && activity.isDestroyed();
  }

  private static ProxyFragment findOrAttachProxyFragment(Activity activity) {
    if (isActivityInvalid(activity)) {
      return null;
    }
    final android.app.FragmentManager fm = activity.getFragmentManager();
    if (fm == null) {
      return null;
    }
    android.app.Fragment existing = fm.findFragmentByTag(PROXY_FRAGMENT_TAG);
    if (existing instanceof ProxyFragment) {
      return (ProxyFragment) existing;
    }
    final ProxyFragment proxy = new ProxyFragment();
    try {
      fm.beginTransaction().add(proxy, PROXY_FRAGMENT_TAG).commitAllowingStateLoss();
      fm.executePendingTransactions();
      return proxy;
    } catch (IllegalStateException e) {
      return null;
    }
  }

  private interface MainCallable {
    boolean call();
  }

  private static boolean runOnMainThreadSync(final MainCallable callable) {
    if (Looper.myLooper() == Looper.getMainLooper()) {
      return callable.call();
    }
    final boolean[] result = new boolean[] {false};
    final CountDownLatch latch = new CountDownLatch(1);
    final boolean posted =
        MAIN_HANDLER.post(
            new Runnable() {
              @Override
              public void run() {
                try {
                  result[0] = callable.call();
                } finally {
                  latch.countDown();
                }
              }
            });
    if (!posted) {
      return false;
    }
    try {
      latch.await();
    } catch (InterruptedException e) {
      Thread.currentThread().interrupt();
      return false;
    }
    return result[0];
  }

  /**
   * Headless platform {@link Fragment} retained across configuration changes to
   * dispatch and intercept {@code startActivityForResult} /
   * {@code requestPermissions} without requiring AndroidX or host Activity
   * subclass overrides.
   */
  public static final class ProxyFragment extends android.app.Fragment {
    public ProxyFragment() {}

    @Override
    public void onCreate(Bundle savedInstanceState) {
      super.onCreate(savedInstanceState);
      setRetainInstance(true);
    }

    @Override
    public void onActivityResult(int requestCode, int resultCode, Intent data) {
      super.onActivityResult(requestCode, resultCode, data);
      nativeDispatchActivityResult(requestCode, resultCode, data);
    }

    @Override
    public void onRequestPermissionsResult(
        int requestCode, String[] permissions, int[] grantResults) {
      super.onRequestPermissionsResult(requestCode, permissions, grantResults);
      nativeDispatchRequestPermissionsResult(requestCode, permissions, grantResults);
    }
  }

  /**
   * Registers a default {@link ConnectivityManager.NetworkCallback} that forwards
   * network state changes to nativeapi's {@code NetworkMonitor}.
   */
  public static boolean registerDefaultNetworkCallback(Context context) {
    if (context == null || Build.VERSION.SDK_INT < Build.VERSION_CODES.LOLLIPOP) {
      return false;
    }
    synchronized (NETWORK_CALLBACK_LOCK) {
      if (sNetworkCallback != null) {
        return true;
      }
      final Object service = context.getSystemService(Context.CONNECTIVITY_SERVICE);
      if (!(service instanceof ConnectivityManager)) {
        return false;
      }
      final ConnectivityManager cm = (ConnectivityManager) service;
      final ConnectivityManager.NetworkCallback callback =
          new ConnectivityManager.NetworkCallback() {
            @Override
            public void onAvailable(Network network) {
              nativeOnNetworkChanged();
            }

            @Override
            public void onLost(Network network) {
              nativeOnNetworkChanged();
            }

            @Override
            public void onCapabilitiesChanged(
                Network network, NetworkCapabilities networkCapabilities) {
              nativeOnNetworkChanged();
            }

            @Override
            public void onBlockedStatusChanged(Network network, boolean blocked) {
              nativeOnNetworkChanged();
            }

            @Override
            public void onUnavailable() {
              nativeOnNetworkChanged();
            }
          };
      try {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
          cm.registerDefaultNetworkCallback(callback);
        } else {
          cm.registerNetworkCallback(new NetworkRequest.Builder().build(), callback);
        }
        sNetworkCallback = callback;
        return true;
      } catch (SecurityException e) {
        return false;
      } catch (RuntimeException e) {
        return false;
      }
    }
  }

  /**
   * Unregisters the active {@link ConnectivityManager.NetworkCallback}, if any.
   */
  public static void unregisterDefaultNetworkCallback(Context context) {
    final ConnectivityManager.NetworkCallback callback;
    synchronized (NETWORK_CALLBACK_LOCK) {
      callback = sNetworkCallback;
      sNetworkCallback = null;
    }
    if (callback == null
        || context == null
        || Build.VERSION.SDK_INT < Build.VERSION_CODES.LOLLIPOP) {
      return;
    }
    final Object service = context.getSystemService(Context.CONNECTIVITY_SERVICE);
    if (!(service instanceof ConnectivityManager)) {
      return;
    }
    try {
      ((ConnectivityManager) service).unregisterNetworkCallback(callback);
    } catch (RuntimeException ignored) {
      // Ignore already-unregistered callback errors during shutdown.
    }
  }

  private static native boolean nativeInitialize(Context applicationContext);

  private static native void nativeAttachActivity(Activity activity);

  private static native void nativeDetachActivity(Activity activity);

  private static native void nativeDispatchActivityLifecycle(Activity activity, int event);

  private static native boolean nativeDispatchNewIntent(Intent intent, boolean isLaunch);

  private static native void nativeDispatchConfigurationChanged(Configuration newConfig);

  private static native void nativeDispatchWindowInsets(
      Activity activity,
      double safeTop,
      double safeRight,
      double safeBottom,
      double safeLeft,
      double kbTop,
      double kbRight,
      double kbBottom,
      double kbLeft);
  private static native void nativeDispatchTrimMemory(int level);

  private static native void nativeDispatchDisplayEvent(int eventType, int displayId);

  private static native boolean nativeDispatchActivityResult(
      int requestCode, int resultCode, Intent data);

  private static native boolean nativeDispatchRequestPermissionsResult(
      int requestCode, String[] permissions, int[] grantResults);

  private static native void nativeDispatchMessageDialogResult(
      long token, int result, String inputText, boolean checkboxChecked);

  private static native void nativeDispatchShareChosen(long token, String chosenComponent);

  private static native void nativeOnNetworkChanged();
}
