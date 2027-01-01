#pragma once

#include <functional>
#include <memory>
#include <string>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

/**
 * @brief Combined microphone and speech-recognition authorization state.
 */
enum class SpeechAuthorizationStatus {
  /** Authorization has not been requested yet. */
  NotDetermined,
  /** Both microphone and speech recognition permissions are granted. */
  Authorized,
  /** One or more required permissions were denied or restricted by the user/system. */
  Denied,
  /** Speech recognition is unavailable on this platform or device configuration. */
  Unavailable
};

/**
 * @brief Result payload delivered by SpeechRecognizer::RequestAuthorization().
 */
struct SpeechAuthorizationResult {
  /** Combined microphone and speech recognition authorization status. */
  SpeechAuthorizationStatus status = SpeechAuthorizationStatus::Unavailable;
};

/**
 * @brief Categorized failure reason emitted by SpeechRecognitionFailedEvent.
 */
enum class SpeechRecognizerErrorCode {
  /** No error. */
  None,
  /** Microphone capture permission was denied or missing. */
  MicrophonePermissionDenied,
  /** OS speech recognition permission was denied or missing. */
  SpeechPermissionDenied,
  /** Speech recognition is not supported on this platform. */
  UnsupportedPlatform,
  /** Requested language locale is not supported by the recognizer. */
  LanguageUnsupported,
  /** Recognizer service is temporarily unavailable or busy. */
  RecognizerUnavailable,
  /** Audio input hardware or session could not be configured. */
  AudioInputUnavailable,
  /** Recognition session failed to start. */
  StartFailed,
  /** Audio session or route interruption terminated recognition. */
  Interrupted,
  /** Runtime recognition error reported by the platform engine. */
  RecognitionFailed
};

/**
 * @brief Configuration for a streaming speech recognition session.
 */
struct SpeechRecognitionOptions {
  /**
   * Optional BCP-47 language tag (for example `"en-US"` or `"zh-CN"`).
   * Empty uses the platform default locale.
   */
  std::string language;
  /** Whether intermediate partial transcripts should be emitted while speaking. */
  bool report_partial_results = true;
  /** Whether normalized `[0.0, 1.0]` RMS audio level events should be emitted. */
  bool enable_audio_level = true;
};

/**
 * @brief Base class for all speech recognizer events, delivered asynchronously.
 */
class SpeechRecognizerEvent : public Event {
 public:
  std::string GetTypeName() const override { return "SpeechRecognizerEvent"; }
};

/**
 * @brief Emitted with intermediate partial recognition text while listening.
 */
class SpeechRecognitionPartialEvent : public SpeechRecognizerEvent {
 public:
  /**
   * @brief Constructs a partial transcript event.
   * @param transcript Latest best-effort partial UTF-8 transcript.
   */
  explicit SpeechRecognitionPartialEvent(std::string transcript)
      : transcript_(std::move(transcript)) {}

  /** @brief Gets the partial UTF-8 transcript. */
  std::string GetTranscript() const { return transcript_; }

  std::string GetTypeName() const override { return "SpeechRecognitionPartialEvent"; }

 private:
  std::string transcript_;
};

/**
 * @brief Emitted when recognition produces a finalized transcript and stops listening.
 */
class SpeechRecognitionFinalEvent : public SpeechRecognizerEvent {
 public:
  /**
   * @brief Constructs a final transcript event.
   * @param transcript Finalized UTF-8 transcript.
   */
  explicit SpeechRecognitionFinalEvent(std::string transcript)
      : transcript_(std::move(transcript)) {}

  /** @brief Gets the finalized UTF-8 transcript. */
  std::string GetTranscript() const { return transcript_; }

  std::string GetTypeName() const override { return "SpeechRecognitionFinalEvent"; }

 private:
  std::string transcript_;
};

/**
 * @brief Emitted periodically with a normalized `[0.0, 1.0]` microphone RMS level.
 */
class SpeechRecognitionAudioLevelEvent : public SpeechRecognizerEvent {
 public:
  /**
   * @brief Constructs an audio level event.
   * @param level Normalized RMS audio level clamped to `[0.0, 1.0]`.
   */
  explicit SpeechRecognitionAudioLevelEvent(double level) : level_(level) {}

  /** @brief Gets the normalized audio level in `[0.0, 1.0]`. */
  double GetLevel() const { return level_; }

  std::string GetTypeName() const override { return "SpeechRecognitionAudioLevelEvent"; }

 private:
  double level_;
};

/**
 * @brief Emitted when an OS audio interruption or route reset terminates recognition.
 */
class SpeechRecognitionInterruptedEvent : public SpeechRecognizerEvent {
 public:
  /**
   * @brief Constructs an interruption event.
   * @param partial_transcript Best partial transcript captured before interruption, if any.
   */
  explicit SpeechRecognitionInterruptedEvent(std::string partial_transcript)
      : partial_transcript_(std::move(partial_transcript)) {}

  /** @brief Gets the partial transcript captured prior to the interruption. */
  std::string GetPartialTranscript() const { return partial_transcript_; }

  std::string GetTypeName() const override { return "SpeechRecognitionInterruptedEvent"; }

 private:
  std::string partial_transcript_;
};

/**
 * @brief Emitted when recognition fails asynchronously.
 */
class SpeechRecognitionFailedEvent : public SpeechRecognizerEvent {
 public:
  /**
   * @brief Constructs a recognition failure event.
   * @param error_code Categorized failure code.
   * @param error_message Human-readable diagnostic message.
   * @param partial_transcript Best partial transcript captured before the error, if any.
   */
  SpeechRecognitionFailedEvent(SpeechRecognizerErrorCode error_code,
                               std::string error_message,
                               std::string partial_transcript)
      : error_code_(error_code),
        error_message_(std::move(error_message)),
        partial_transcript_(std::move(partial_transcript)) {}

  /** @brief Gets the categorized failure code. */
  SpeechRecognizerErrorCode GetErrorCode() const { return error_code_; }

  /** @brief Gets the human-readable diagnostic message. */
  std::string GetErrorMessage() const { return error_message_; }

  /** @brief Gets the partial transcript captured before failure, if any. */
  std::string GetPartialTranscript() const { return partial_transcript_; }

  std::string GetTypeName() const override { return "SpeechRecognitionFailedEvent"; }

 private:
  SpeechRecognizerErrorCode error_code_;
  std::string error_message_;
  std::string partial_transcript_;
};

/**
 * @brief Optional cross-platform streaming speech recognizer with authorization
 *        checks, partial/final transcript callbacks, and normalized RMS metering.
 *
 * SpeechRecognizer wraps native mobile speech recognition services without
 * coupling to window or UI modules, so builds excluding `speech_recognizer`
 * via `ModuleFilter.cmake` pay zero binary size or framework dependencies:
 * - iOS: `SFSpeechRecognizer` (`Speech.framework`, weak-linked) + `AVAudioEngine`
 *   input tap for normalized RMS audio levels and `AVAudioSession` interruption
 *   handling. Requires `NSSpeechRecognitionUsageDescription` and
 *   `NSMicrophoneUsageDescription` in `Info.plist`.
 * - Android: `android.speech.SpeechRecognizer` (`RecognizerIntent`) with
 *   `android.permission.RECORD_AUDIO`.
 * - OpenHarmony: `@hms.ai.speechRecognizer` via the N-API UI runtime bridge
 *   with `ohos.permission.MICROPHONE`.
 *
 * @note Platform availability:
 * - macOS: ❌ Not supported - IsSupported() returns false; GetAuthorizationStatus() returns Unavailable
 * - Windows: ❌ Not supported - IsSupported() returns false; GetAuthorizationStatus() returns Unavailable
 * - Linux: ❌ Not supported - IsSupported() returns false; GetAuthorizationStatus() returns Unavailable
 * - Android: ✅ Fully supported - android.speech.SpeechRecognizer (requires android.permission.RECORD_AUDIO)
 * - iOS: ✅ Fully supported - SFSpeechRecognizer + AVAudioEngine (weak-linked Speech.framework)
 * - OpenHarmony: ✅ Fully supported - @hms.ai.speechRecognizer when N-API UI host is initialized
 *
 * @code
 * auto recognizer = std::make_shared<nativeapi::SpeechRecognizer>();
 * recognizer->AddListener<nativeapi::SpeechRecognitionPartialEvent>(
 *     [](const nativeapi::SpeechRecognitionPartialEvent& event) {
 *       auto text = event.GetTranscript();
 *       (void)text;
 *     });
 * recognizer->RequestAuthorization([recognizer](const nativeapi::SpeechAuthorizationResult& result) {
 *   if (result.status == nativeapi::SpeechAuthorizationStatus::Authorized) {
 *     nativeapi::SpeechRecognitionOptions options;
 *     options.language = "en-US";
 *     recognizer->Start(options);
 *   }
 * });
 * @endcode
 */
class SpeechRecognizer : public EventEmitter<SpeechRecognizerEvent> {
 public:
  /**
   * @brief Checks whether streaming speech recognition is supported on this platform and runtime.
   * @return true if a native speech recognition backend is available; false otherwise.
   */
  static bool IsSupported();

  /** @brief Creates a new idle SpeechRecognizer instance. */
  SpeechRecognizer();

  /** @brief Destroys the recognizer, cancelling any active session and shutting down events. */
  ~SpeechRecognizer() override;

  SpeechRecognizer(const SpeechRecognizer&) = delete;
  SpeechRecognizer& operator=(const SpeechRecognizer&) = delete;
  SpeechRecognizer(SpeechRecognizer&&) = delete;
  SpeechRecognizer& operator=(SpeechRecognizer&&) = delete;

  /**
   * @brief Queries the current combined microphone and speech authorization status without prompting.
   * @return Current authorization status, or Unavailable on unsupported platforms.
   */
  SpeechAuthorizationStatus GetAuthorizationStatus() const;

  /**
   * @brief Requests speech recognition and microphone permissions asynchronously.
   *
   * On platforms without native support, @p callback is invoked asynchronously
   * with `result.status == SpeechAuthorizationStatus::Unavailable`.
   *
   * @param callback Invoked once with the resulting authorization result.
   */
  void RequestAuthorization(std::function<void(const SpeechAuthorizationResult&)> callback);

  /**
   * @brief Starts a streaming speech recognition session.
   *
   * Any active session on this instance is cancelled before starting the new
   * session. If authorization is missing or startup fails, returns false and
   * may emit SpeechRecognitionFailedEvent with details.
   *
   * @param options Language locale, partial-result flag, and RMS level metering flag.
   * @return true if recognition started; false otherwise.
   */
  bool Start(const SpeechRecognitionOptions& options = {});

  /**
   * @brief Stops audio capture and requests a final transcript for the active session.
   */
  void Stop();

  /**
   * @brief Immediately aborts the active recognition session without finalizing.
   */
  void Cancel();

  /** @brief Returns true while a recognition session is actively listening. */
  bool IsListening() const;

  /** @brief Gets the latest partial or final UTF-8 transcript from the current/last session. */
  std::string GetTranscript() const;

  /** @brief Gets the latest normalized RMS audio level in `[0.0, 1.0]`. */
  double GetAudioLevel() const;

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
