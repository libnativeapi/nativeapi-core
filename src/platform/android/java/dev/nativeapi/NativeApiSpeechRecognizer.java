package dev.nativeapi;

import android.content.Context;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.speech.RecognitionListener;
import android.speech.RecognizerIntent;
import android.speech.SpeechRecognizer;
import java.util.ArrayList;

/**
 * Lightweight, zero-third-party-dependency Android SpeechRecognizer bridge for
 * nativeapi's {@code SpeechRecognizer} module.
 *
 * <p>All {@link SpeechRecognizer} operations are marshalled onto the Android
 * main looper as required by the platform API.
 */
public final class NativeApiSpeechRecognizer {
  private final Context appContext;
  private final long instanceId;
  private final Handler mainHandler = new Handler(Looper.getMainLooper());
  private SpeechRecognizer recognizer;
  private boolean listening;
  private boolean released;
  private boolean enableAudioLevel = true;
  private long sessionId = 0;

  public NativeApiSpeechRecognizer(Context context, long instanceId) {
    Context app = context != null ? context.getApplicationContext() : null;
    this.appContext = app != null ? app : context;
    this.instanceId = instanceId;
  }

  public static boolean isAvailable(Context context) {
    if (context == null) {
      return false;
    }
    try {
      return SpeechRecognizer.isRecognitionAvailable(context);
    } catch (Throwable ignored) {
      return false;
    }
  }

  public boolean start(
      final String language,
      final boolean reportPartialResults,
      final boolean enableLevel) {
    if (appContext == null || !isAvailable(appContext)) {
      return false;
    }
    mainHandler.post(
        new Runnable() {
          @Override
          public void run() {
            if (released) {
              return;
            }
            startOnMainThread(language, reportPartialResults, enableLevel);
          }
        });
    return true;
  }

  private void startOnMainThread(
      String language, boolean reportPartialResults, boolean enableLevel) {
    cancelOnMainThread();
    final long currentSession = ++sessionId;
    enableAudioLevel = enableLevel;

    try {
      recognizer = SpeechRecognizer.createSpeechRecognizer(appContext);
      if (recognizer == null) {
        nativeOnError(instanceId, SpeechRecognizer.ERROR_CLIENT, "Failed to create SpeechRecognizer");
        return;
      }
      recognizer.setRecognitionListener(
          new RecognitionListener() {
            @Override
            public void onReadyForSpeech(Bundle params) {}

            @Override
            public void onBeginningOfSpeech() {}

            @Override
            public void onRmsChanged(float rmsdB) {
              if (released || currentSession != sessionId || !enableAudioLevel) {
                return;
              }
              nativeOnRmsChanged(instanceId, rmsdB);
            }

            @Override
            public void onBufferReceived(byte[] buffer) {}

            @Override
            public void onEndOfSpeech() {}

            @Override
            public void onError(int error) {
              if (released || currentSession != sessionId) {
                return;
              }
              listening = false;
              destroyRecognizerOnMainThread();
              nativeOnError(instanceId, error, "Android SpeechRecognizer error (code=" + error + ")");
            }

            @Override
            public void onResults(Bundle results) {
              if (released || currentSession != sessionId) {
                return;
              }
              listening = false;
              String text = extractBestTranscript(results);
              destroyRecognizerOnMainThread();
              nativeOnFinal(instanceId, text);
            }

            @Override
            public void onPartialResults(Bundle partialResults) {
              if (released || currentSession != sessionId) {
                return;
              }
              String text = extractBestTranscript(partialResults);
              if (text != null && !text.isEmpty()) {
                nativeOnPartial(instanceId, text);
              }
            }

            @Override
            public void onEvent(int eventType, Bundle params) {}
          });

      Intent intent = new Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH);
      intent.putExtra(
          RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM);
      intent.putExtra(RecognizerIntent.EXTRA_PARTIAL_RESULTS, reportPartialResults);
      intent.putExtra(RecognizerIntent.EXTRA_MAX_RESULTS, 1);
      if (language != null && !language.isEmpty()) {
        intent.putExtra(RecognizerIntent.EXTRA_LANGUAGE, language);
        intent.putExtra(RecognizerIntent.EXTRA_LANGUAGE_PREFERENCE, language);
      }

      listening = true;
      recognizer.startListening(intent);
    } catch (Throwable t) {
      listening = false;
      destroyRecognizerOnMainThread();
      String msg = t.getMessage() != null ? t.getMessage() : "Failed to start SpeechRecognizer";
      nativeOnError(instanceId, SpeechRecognizer.ERROR_CLIENT, msg);
    }
  }

  public void stop() {
    mainHandler.post(
        new Runnable() {
          @Override
          public void run() {
            if (released || recognizer == null || !listening) {
              return;
            }
            listening = false;
            try {
              recognizer.stopListening();
            } catch (Throwable ignored) {
            }
          }
        });
  }

  public void cancel() {
    mainHandler.post(
        new Runnable() {
          @Override
          public void run() {
            cancelOnMainThread();
          }
        });
  }

  public void release() {
    released = true;
    mainHandler.post(
        new Runnable() {
          @Override
          public void run() {
            cancelOnMainThread();
          }
        });
  }

  private void cancelOnMainThread() {
    ++sessionId;
    listening = false;
    destroyRecognizerOnMainThread();
  }

  private void destroyRecognizerOnMainThread() {
    if (recognizer != null) {
      try {
        recognizer.cancel();
      } catch (Throwable ignored) {
      }
      try {
        recognizer.destroy();
      } catch (Throwable ignored) {
      }
      recognizer = null;
    }
  }

  private static String extractBestTranscript(Bundle bundle) {
    if (bundle == null) {
      return "";
    }
    ArrayList<String> matches = bundle.getStringArrayList(SpeechRecognizer.RESULTS_RECOGNITION);
    if (matches == null || matches.isEmpty()) {
      return "";
    }
    String best = matches.get(0);
    return best != null ? best : "";
  }

  private static native void nativeOnPartial(long instanceId, String transcript);

  private static native void nativeOnFinal(long instanceId, String transcript);

  private static native void nativeOnRmsChanged(long instanceId, float rmsDb);

  private static native void nativeOnError(long instanceId, int errorCode, String message);
}
