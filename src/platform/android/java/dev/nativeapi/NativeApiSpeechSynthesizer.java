package dev.nativeapi;

import android.content.Context;
import android.os.Build;
import android.os.Bundle;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import android.speech.tts.Voice;
import java.util.ArrayList;
import java.util.Locale;
import java.util.Set;
import java.util.concurrent.atomic.AtomicLong;

/**
 * Lightweight, zero-third-party-dependency Android TextToSpeech bridge for
 * nativeapi's {@code SpeechSynthesizer} module.
 */
public final class NativeApiSpeechSynthesizer {
  private static final AtomicLong NEXT_UTTERANCE_SEQ = new AtomicLong(1);

  private final long instanceId;
  private final Object lock = new Object();
  private TextToSpeech tts;
  private boolean initialized;
  private boolean initFailed;
  private boolean released;
  private String activeUtteranceId;

  // Queued utterance if speak() is invoked before TextToSpeech.OnInitListener fires.
  private PendingUtterance pending;

  private static final class PendingUtterance {
    final String text;
    final String language;
    final String voiceId;
    final float rate;
    final float pitch;
    final float volume;

    PendingUtterance(
        String text, String language, String voiceId, float rate, float pitch, float volume) {
      this.text = text;
      this.language = language;
      this.voiceId = voiceId;
      this.rate = rate;
      this.pitch = pitch;
      this.volume = volume;
    }
  }

  public NativeApiSpeechSynthesizer(Context context, long instanceId) {
    this.instanceId = instanceId;
    if (context == null) {
      this.initFailed = true;
      return;
    }
    Context appContext = context.getApplicationContext();
    if (appContext == null) {
      appContext = context;
    }
    this.tts =
        new TextToSpeech(
            appContext,
            new TextToSpeech.OnInitListener() {
              @Override
              public void onInit(int status) {
                PendingUtterance toRun = null;
                boolean notifyError = false;
                synchronized (lock) {
                  if (released) {
                    return;
                  }
                  if (status == TextToSpeech.SUCCESS) {
                    initialized = true;
                    installListenerLocked();
                    toRun = pending;
                    pending = null;
                  } else {
                    initFailed = true;
                    notifyError = pending != null;
                    pending = null;
                  }
                }
                if (toRun != null) {
                  speakInternal(
                      toRun.text,
                      toRun.language,
                      toRun.voiceId,
                      toRun.rate,
                      toRun.pitch,
                      toRun.volume);
                } else if (notifyError) {
                  nativeOnError(NativeApiSpeechSynthesizer.this.instanceId,
                      "Android TextToSpeech failed to initialize");
                }
              }
            });
  }

  private void installListenerLocked() {
    if (tts == null) {
      return;
    }
    tts.setOnUtteranceProgressListener(
        new UtteranceProgressListener() {
          @Override
          public void onStart(String utteranceId) {
            synchronized (lock) {
              if (released || activeUtteranceId == null || !activeUtteranceId.equals(utteranceId)) {
                return;
              }
            }
            nativeOnStart(instanceId);
          }

          @Override
          public void onDone(String utteranceId) {
            synchronized (lock) {
              if (released || activeUtteranceId == null || !activeUtteranceId.equals(utteranceId)) {
                return;
              }
              activeUtteranceId = null;
            }
            nativeOnDone(instanceId);
          }

          @Override
          @SuppressWarnings("deprecation")
          public void onError(String utteranceId) {
            handleUtteranceError(utteranceId, "TextToSpeech synthesis error");
          }

          @Override
          public void onError(String utteranceId, int errorCode) {
            handleUtteranceError(utteranceId, "TextToSpeech synthesis error (code=" + errorCode + ")");
          }

          @Override
          public void onStop(String utteranceId, boolean interrupted) {
            synchronized (lock) {
              if (released || activeUtteranceId == null || !activeUtteranceId.equals(utteranceId)) {
                return;
              }
              activeUtteranceId = null;
            }
            nativeOnCancelled(instanceId);
          }
        });
  }

  private void handleUtteranceError(String utteranceId, String message) {
    synchronized (lock) {
      if (released || activeUtteranceId == null || !activeUtteranceId.equals(utteranceId)) {
        return;
      }
      activeUtteranceId = null;
    }
    nativeOnError(instanceId, message);
  }

  public boolean speak(
      String text, String language, String voiceId, float rate, float pitch, float volume) {
    if (text == null || text.isEmpty()) {
      return false;
    }
    synchronized (lock) {
      if (released || initFailed || tts == null) {
        return false;
      }
      if (!initialized) {
        pending = new PendingUtterance(text, language, voiceId, rate, pitch, volume);
        return true;
      }
    }
    return speakInternal(text, language, voiceId, rate, pitch, volume);
  }

  private boolean speakInternal(
      String text, String language, String voiceId, float rate, float pitch, float volume) {
    synchronized (lock) {
      if (released || !initialized || tts == null) {
        return false;
      }
      try {
        if (voiceId != null && !voiceId.isEmpty() && Build.VERSION.SDK_INT >= 21) {
          Set<Voice> voices = tts.getVoices();
          if (voices != null) {
            for (Voice voice : voices) {
              if (voice != null && voiceId.equals(voice.getName())) {
                tts.setVoice(voice);
                break;
              }
            }
          }
        } else if (language != null && !language.isEmpty()) {
          Locale locale =
              Build.VERSION.SDK_INT >= 21
                  ? Locale.forLanguageTag(language)
                  : new Locale(language);
          if (locale != null) {
            tts.setLanguage(locale);
          }
        }
        tts.setSpeechRate(rate);
        tts.setPitch(pitch);
        String utteranceId = "ntap_tts_" + NEXT_UTTERANCE_SEQ.getAndIncrement();
        activeUtteranceId = utteranceId;
        int result;
        if (Build.VERSION.SDK_INT >= 21) {
          Bundle params = new Bundle();
          params.putFloat(TextToSpeech.Engine.KEY_PARAM_VOLUME, volume);
          result = tts.speak(text, TextToSpeech.QUEUE_FLUSH, params, utteranceId);
        } else {
          java.util.HashMap<String, String> params = new java.util.HashMap<String, String>();
          params.put(TextToSpeech.Engine.KEY_PARAM_UTTERANCE_ID, utteranceId);
          params.put(TextToSpeech.Engine.KEY_PARAM_VOLUME, Float.toString(volume));
          @SuppressWarnings("deprecation")
          int legacyResult = tts.speak(text, TextToSpeech.QUEUE_FLUSH, params);
          result = legacyResult;
        }
        if (result != TextToSpeech.SUCCESS) {
          activeUtteranceId = null;
          return false;
        }
        return true;
      } catch (Throwable t) {
        activeUtteranceId = null;
        return false;
      }
    }
  }

  public boolean stop() {
    boolean hadWork = false;
    synchronized (lock) {
      if (pending != null) {
        pending = null;
        hadWork = true;
      }
      if (activeUtteranceId != null) {
        activeUtteranceId = null;
        hadWork = true;
      }
      if (tts != null && initialized && !released) {
        try {
          if (tts.stop() == TextToSpeech.SUCCESS) {
            hadWork = true;
          }
        } catch (Throwable ignored) {
        }
      }
    }
    return hadWork;
  }

  /**
   * Returns a flat string array of [id0, name0, language0, id1, name1, language1, ...].
   */
  public String[] getVoices() {
    synchronized (lock) {
      if (released || !initialized || tts == null || Build.VERSION.SDK_INT < 21) {
        return new String[0];
      }
      try {
        Set<Voice> voices = tts.getVoices();
        if (voices == null || voices.isEmpty()) {
          return new String[0];
        }
        ArrayList<String> out = new ArrayList<String>(voices.size() * 3);
        for (Voice voice : voices) {
          if (voice == null) {
            continue;
          }
          String name = voice.getName() != null ? voice.getName() : "";
          Locale locale = voice.getLocale();
          String lang = locale != null ? locale.toLanguageTag() : "";
          out.add(name);
          out.add(name);
          out.add(lang);
        }
        return out.toArray(new String[0]);
      } catch (Throwable ignored) {
        return new String[0];
      }
    }
  }

  public void release() {
    TextToSpeech toShutdown;
    synchronized (lock) {
      released = true;
      pending = null;
      activeUtteranceId = null;
      toShutdown = tts;
      tts = null;
    }
    if (toShutdown != null) {
      try {
        toShutdown.setOnUtteranceProgressListener(null);
        toShutdown.stop();
        toShutdown.shutdown();
      } catch (Throwable ignored) {
      }
    }
  }

  private static native void nativeOnStart(long instanceId);

  private static native void nativeOnDone(long instanceId);

  private static native void nativeOnCancelled(long instanceId);

  private static native void nativeOnError(long instanceId, String message);
}
