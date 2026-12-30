package dev.nativeapi;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;

import java.lang.ref.WeakReference;

/**
 * Zero-dependency transparent management Activity implementing the AppAuth
 * double-trampoline pattern for {@code WebAuthSession} on Android.
 *
 * <p>Declare with {@code android:launchMode="singleTask"} and a translucent
 * theme in the host app's {@code AndroidManifest.xml}. When OAuth redirects
 * arrive via {@link NativeApiWebAuthRedirectActivity} (or
 * {@link #createResponseHandlingIntent(Context, Uri)}), {@code FLAG_ACTIVITY_CLEAR_TOP |
 * FLAG_ACTIVITY_SINGLE_TOP} automatically pops and destroys the Custom Tab above
 * this Activity and delivers the redirect URI directly to {@code WebAuthSession}
 * without leaking to {@code ProtocolHandler}. When the user dismisses the Custom
 * Tab with Back or X, {@link #onResume()} runs without a redirect URI and
 * deterministically settles {@code WebAuthStatus.UserCanceled}.
 */
public final class NativeApiWebAuthManagementActivity extends Activity {
  public static final String EXTRA_AUTH_INTENT = "dev.nativeapi.webauth.EXTRA_AUTH_INTENT";
  public static final String EXTRA_SESSION_ID = "dev.nativeapi.webauth.EXTRA_SESSION_ID";

  private static final String STATE_AUTH_STARTED = "dev.nativeapi.webauth.STATE_AUTH_STARTED";
  private static final String STATE_SESSION_ID = "dev.nativeapi.webauth.STATE_SESSION_ID";

  private static final Object ACTIVE_LOCK = new Object();
  private static WeakReference<NativeApiWebAuthManagementActivity> sActiveInstance =
      new WeakReference<NativeApiWebAuthManagementActivity>(null);
  private static long sActiveSessionId = 0L;

  private boolean authStarted = false;
  private long sessionId = 0L;
  private Intent authIntent = null;

  /**
   * Creates an Intent that brings the running management Activity to the top,
   * clearing the Custom Tab above it and delivering {@code responseUri}.
   */
  public static Intent createResponseHandlingIntent(Context context, Uri responseUri) {
    Intent intent = new Intent(context, NativeApiWebAuthManagementActivity.class);
    intent.setData(responseUri);
    intent.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP);
    return intent;
  }

  /**
   * Called from native C++ when {@code WebAuthSession::Cancel()} is invoked
   * programmatically while the authentication browser is open.
   */
  public static void finishActiveSession(long targetSessionId) {
    final NativeApiWebAuthManagementActivity activity;
    synchronized (ACTIVE_LOCK) {
      if (targetSessionId != 0L && sActiveSessionId != targetSessionId) {
        return;
      }
      activity = sActiveInstance.get();
    }
    if (activity != null && !activity.isFinishing()) {
      activity.runOnUiThread(
          new Runnable() {
            @Override
            public void run() {
              if (!activity.isFinishing()) {
                activity.finish();
              }
            }
          });
    }
  }

  @Override
  protected void onCreate(Bundle savedInstanceState) {
    super.onCreate(savedInstanceState);
    if (savedInstanceState != null) {
      authStarted = savedInstanceState.getBoolean(STATE_AUTH_STARTED, false);
      sessionId = savedInstanceState.getLong(STATE_SESSION_ID, 0L);
    } else {
      extractFromIntent(getIntent());
    }
    synchronized (ACTIVE_LOCK) {
      sActiveInstance = new WeakReference<NativeApiWebAuthManagementActivity>(this);
      sActiveSessionId = sessionId;
    }
  }

  @Override
  protected void onNewIntent(Intent intent) {
    super.onNewIntent(intent);
    setIntent(intent);
  }

  @Override
  protected void onResume() {
    super.onResume();

    final Intent current = getIntent();
    final Uri responseUri = current != null ? current.getData() : null;
    if (responseUri != null) {
      nativeOnRedirect(sessionId, responseUri.toString());
      finish();
      return;
    }

    if (!authStarted) {
      if (authIntent == null) {
        nativeOnCanceled(sessionId);
        finish();
        return;
      }
      authStarted = true;
      try {
        startActivity(authIntent);
      } catch (RuntimeException e) {
        nativeOnCanceled(sessionId);
        finish();
      }
      return;
    }

    // Returned to the management Activity after starting the browser without any
    // redirect URI: the user pressed Back or closed the Custom Tab.
    nativeOnCanceled(sessionId);
    finish();
  }

  @Override
  protected void onSaveInstanceState(Bundle outState) {
    super.onSaveInstanceState(outState);
    outState.putBoolean(STATE_AUTH_STARTED, authStarted);
    outState.putLong(STATE_SESSION_ID, sessionId);
  }

  @Override
  protected void onDestroy() {
    synchronized (ACTIVE_LOCK) {
      if (sActiveInstance.get() == this) {
        sActiveInstance = new WeakReference<NativeApiWebAuthManagementActivity>(null);
        sActiveSessionId = 0L;
      }
    }
    super.onDestroy();
  }

  @SuppressWarnings("deprecation")
  private void extractFromIntent(Intent intent) {
    if (intent == null) {
      return;
    }
    sessionId = intent.getLongExtra(EXTRA_SESSION_ID, 0L);
    authIntent = intent.getParcelableExtra(EXTRA_AUTH_INTENT);
  }

  private static native boolean nativeOnRedirect(long sessionId, String uri);

  private static native void nativeOnCanceled(long sessionId);
}
