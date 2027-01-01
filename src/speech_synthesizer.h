#pragma once

#include <memory>
#include <string>
#include <vector>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

namespace speech_synthesizer_internal {
struct SpeechVoiceAccess;
}  // namespace speech_synthesizer_internal

/**
 * @brief Lifecycle state of a SpeechSynthesizer instance.
 */
enum class SpeechSynthesizerState {
  /** No utterance is currently active. */
  Idle,
  /** Actively synthesizing and playing speech audio. */
  Speaking,
  /** Speech playback is temporarily paused and can be resumed or stopped. */
  Paused
};

/**
 * @brief Parameters controlling a single text-to-speech utterance.
 */
struct SpeechSynthesisOptions {
  /**
   * Optional BCP-47 language tag (for example `"en-US"` or `"zh-CN"`).
   * Empty uses the platform default language.
   */
  std::string language;
  /**
   * Optional platform voice identifier returned by SpeechVoice::GetId().
   * Empty lets the platform select a default voice matching @ref language.
   */
  std::string voice_id;
  /**
   * Normalized speech rate multiplier in `[0.25, 4.0]` (`1.0` = normal speed).
   * Out-of-range values are clamped; non-finite values default to `1.0`.
   */
  double rate = 1.0;
  /**
   * Pitch multiplier in `[0.5, 2.0]` (`1.0` = neutral pitch).
   * Out-of-range values are clamped; non-finite values default to `1.0`.
   */
  double pitch = 1.0;
  /**
   * Output volume in `[0.0, 1.0]` (`1.0` = full volume).
   * Out-of-range values are clamped; non-finite values default to `1.0`.
   */
  double volume = 1.0;
};

/**
 * @brief Immutable descriptor for an installed system text-to-speech voice.
 */
class SpeechVoice {
 public:
  ~SpeechVoice();
  SpeechVoice(const SpeechVoice&) = delete;
  SpeechVoice& operator=(const SpeechVoice&) = delete;
  SpeechVoice(SpeechVoice&&) = delete;
  SpeechVoice& operator=(SpeechVoice&&) = delete;

  /** @brief Gets the platform-specific unique voice identifier. */
  std::string GetId() const;

  /** @brief Gets the human-readable display name of the voice. */
  std::string GetName() const;

  /** @brief Gets the BCP-47 language tag spoken by the voice (e.g. `"en-US"`). */
  std::string GetLanguage() const;

 private:
  class Impl;
  explicit SpeechVoice(std::unique_ptr<Impl> impl);
  friend struct speech_synthesizer_internal::SpeechVoiceAccess;
  std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief Base class for all speech synthesizer events, delivered asynchronously.
 */
class SpeechSynthesizerEvent : public Event {
 public:
  std::string GetTypeName() const override { return "SpeechSynthesizerEvent"; }
};

/**
 * @brief Emitted when a SpeechSynthesizer transitions between Idle, Speaking, and Paused.
 */
class SpeechSynthesizerStateChangedEvent : public SpeechSynthesizerEvent {
 public:
  /**
   * @brief Constructs a state change event.
   * @param state New synthesizer state.
   */
  explicit SpeechSynthesizerStateChangedEvent(SpeechSynthesizerState state) : state_(state) {}

  /** @brief Gets the synthesizer state after the transition. */
  SpeechSynthesizerState GetState() const { return state_; }

  std::string GetTypeName() const override { return "SpeechSynthesizerStateChangedEvent"; }

 private:
  SpeechSynthesizerState state_;
};

/**
 * @brief Emitted when the active utterance finishes speaking normally.
 */
class SpeechSynthesizerCompletedEvent : public SpeechSynthesizerEvent {
 public:
  std::string GetTypeName() const override { return "SpeechSynthesizerCompletedEvent"; }
};

/**
 * @brief Emitted when the active utterance is cancelled via Stop() or superseded by Speak().
 */
class SpeechSynthesizerCancelledEvent : public SpeechSynthesizerEvent {
 public:
  std::string GetTypeName() const override { return "SpeechSynthesizerCancelledEvent"; }
};

/**
 * @brief Emitted when speech synthesis fails asynchronously.
 */
class SpeechSynthesizerFailedEvent : public SpeechSynthesizerEvent {
 public:
  /**
   * @brief Constructs a failure event.
   * @param message Human-readable diagnostic describing the failure.
   */
  explicit SpeechSynthesizerFailedEvent(std::string message) : message_(std::move(message)) {}

  /** @brief Gets a human-readable diagnostic message. */
  std::string GetMessage() const { return message_; }

  std::string GetTypeName() const override { return "SpeechSynthesizerFailedEvent"; }

 private:
  std::string message_;
};

/**
 * @brief Optional cross-platform system text-to-speech synthesizer.
 *
 * SpeechSynthesizer wraps native OS speech synthesis APIs without coupling to
 * window or UI modules, so builds that exclude `speech_synthesizer` via
 * `ModuleFilter.cmake` pay zero binary size:
 * - iOS / macOS: `AVSpeechSynthesizer` (`AVFoundation`).
 * - Android: `android.speech.tts.TextToSpeech`.
 * - OpenHarmony: `@ohos.ai.textToSpeech` via the N-API UI runtime bridge.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - AVSpeechSynthesizer (AVFoundation)
 * - Windows: ❌ Not supported - IsSupported() returns false; methods are safe no-ops
 * - Linux: ❌ Not supported - IsSupported() returns false; methods are safe no-ops
 * - Android: ✅ Fully supported - android.speech.tts.TextToSpeech (Pause/Resume return false)
 * - iOS: ✅ Fully supported - AVSpeechSynthesizer (AVFoundation)
 * - OpenHarmony: ✅ Fully supported - @ohos.ai.textToSpeech when N-API UI host is initialized (Pause/Resume return false)
 *
 * @code
 * auto tts = std::make_shared<nativeapi::SpeechSynthesizer>();
 * if (nativeapi::SpeechSynthesizer::IsSupported()) {
 *   nativeapi::SpeechSynthesisOptions options;
 *   options.language = "en-US";
 *   options.rate = 1.0;
 *   tts->Speak("Hello from NativeAPI", options);
 * }
 * @endcode
 */
class SpeechSynthesizer : public EventEmitter<SpeechSynthesizerEvent> {
 public:
  /**
   * @brief Checks whether system text-to-speech is supported on this platform and runtime.
   * @return true if a native speech synthesis backend is available; false otherwise.
   */
  static bool IsSupported();

  /** @brief Creates a new idle SpeechSynthesizer instance. */
  SpeechSynthesizer();

  /** @brief Destroys the synthesizer, stopping any active utterance and shutting down events. */
  ~SpeechSynthesizer() override;

  SpeechSynthesizer(const SpeechSynthesizer&) = delete;
  SpeechSynthesizer& operator=(const SpeechSynthesizer&) = delete;
  SpeechSynthesizer(SpeechSynthesizer&&) = delete;
  SpeechSynthesizer& operator=(SpeechSynthesizer&&) = delete;

  /**
   * @brief Speaks UTF-8 text using the system synthesizer.
   *
   * Any currently active utterance on this instance is stopped before starting
   * the new utterance.
   *
   * @param text Non-empty UTF-8 text to synthesize.
   * @param options Optional language, voice, rate, pitch, and volume settings.
   * @return true if synthesis was accepted and started (or queued while the
   *         platform engine initializes); false if unsupported, @p text is empty,
   *         or the native engine rejected the request.
   */
  bool Speak(const std::string& text, const SpeechSynthesisOptions& options = {});

  /**
   * @brief Stops any active or paused utterance immediately.
   * @return true if an utterance was stopped; false if unsupported or already idle.
   */
  bool Stop();

  /**
   * @brief Pauses the active utterance if supported by the platform backend.
   * @return true if playback paused; false if unsupported or not currently speaking.
   */
  bool Pause();

  /**
   * @brief Resumes a paused utterance if supported by the platform backend.
   * @return true if playback resumed; false if unsupported or not currently paused.
   */
  bool Resume();

  /** @brief Returns true when GetState() == SpeechSynthesizerState::Speaking. */
  bool IsSpeaking() const;

  /** @brief Returns true when GetState() == SpeechSynthesizerState::Paused. */
  bool IsPaused() const;

  /** @brief Gets the current synthesizer lifecycle state. */
  SpeechSynthesizerState GetState() const;

  /**
   * @brief Lists system voices currently available to this synthesizer.
   * @return Installed voices, or an empty vector when unsupported or unavailable.
   */
  std::vector<std::shared_ptr<SpeechVoice>> GetAvailableVoices() const;

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
