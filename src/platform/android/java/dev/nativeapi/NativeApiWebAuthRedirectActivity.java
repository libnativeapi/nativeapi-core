package dev.nativeapi;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

/**
 * Companion redirect trampoline Activity for {@link NativeApiWebAuthManagementActivity}.
 *
 * <p>Declare the OAuth callback {@code <intent-filter>} (custom scheme or HTTPS App Link)
 * on this Activity in the host app's {@code AndroidManifest.xml}. When the browser
 * redirects to the callback URI, this Activity immediately forwards the URI to
 * {@link NativeApiWebAuthManagementActivity#createResponseHandlingIntent} (clearing the
 * Custom Tab above it) and finishes itself without touching {@code ProtocolHandler}.
 */
public final class NativeApiWebAuthRedirectActivity extends Activity {
  @Override
  protected void onCreate(Bundle savedInstanceState) {
    super.onCreate(savedInstanceState);
    final Intent incoming = getIntent();
    if (incoming != null && incoming.getData() != null) {
      startActivity(
          NativeApiWebAuthManagementActivity.createResponseHandlingIntent(
              this, incoming.getData()));
    }
    finish();
  }
}
