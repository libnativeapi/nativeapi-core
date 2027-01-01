#pragma once

// Internal platform seam for SpeechRecognizer; not part of API_HEADERS or C ABI.
#include "speech_recognizer.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <string>

#include "foundation/dispatcher.h"

namespace nativeapi {

namespace speech_recognizer_internal {

inline double ClampAudioLevel(double level) {
  if (!std::isfinite(level)) return 0.0;
  return std::clamp(level, 0.0, 1.0);
}

// Normalizes linear RMS amplitude (typically in [0.0, 1.0]) into [0.0, 1.0]
// using a [-50 dBFS, 0 dBFS] perceptual floor.
inline double NormalizeLinearRms(double rms) {
  if (!std::isfinite(rms) || rms <= 1e-6) return 0.0;
  const double db = 20.0 * std::log10(rms);
  return ClampAudioLevel((db + 50.0) / 50.0);
}

// Normalizes Android SpeechRecognizer onRmsChanged(rmsdB) values (typically [-2, 10])
// into [0.0, 1.0].
inline double NormalizeAndroidRmsDb(double rms_db) {
  if (!std::isfinite(rms_db)) return 0.0;
  return ClampAudioLevel((rms_db + 2.0) / 12.0);
}

inline void DeliverAuthCallbackOnMainThread(
    std::function<void(const SpeechAuthorizationResult&)> callback,
    SpeechAuthorizationStatus status) {
  if (!callback) return;
  auto cb = std::make_shared<std::function<void(const SpeechAuthorizationResult&)>>(
      std::move(callback));
  SpeechAuthorizationResult result;
  result.status = status;
  auto task = [cb, result]() { (*cb)(result); };
  if (!RunOnMainThread(task)) {
    task();
  }
}

struct EventSink {
  std::function<void(const std::string&)> emit_partial;
  std::function<void(const std::string&)> emit_final;
  std::function<void(double)> emit_audio_level;
  std::function<void(const std::string&)> emit_interrupted;
  std::function<void(SpeechRecognizerErrorCode, const std::string&, const std::string&)>
      emit_failed;

  void Reset() {
    emit_partial = {};
    emit_final = {};
    emit_audio_level = {};
    emit_interrupted = {};
    emit_failed = {};
  }
};

}  // namespace speech_recognizer_internal

class SpeechRecognizer::Impl {
 public:
  explicit Impl(SpeechRecognizer* owner);
  ~Impl();

  SpeechAuthorizationStatus GetAuthorizationStatus() const;
  void RequestAuthorization(std::function<void(const SpeechAuthorizationResult&)> callback);
  bool Start(const SpeechRecognitionOptions& options);
  void Stop();
  void Cancel();
  bool IsListening() const;
  std::string GetTranscript() const;
  double GetAudioLevel() const;

  void EmitPartial(const std::string& transcript);
  void EmitFinal(const std::string& transcript);
  void EmitAudioLevel(double level);
  void EmitInterrupted(const std::string& partial_transcript);
  void EmitFailed(SpeechRecognizerErrorCode error_code,
                  const std::string& error_message,
                  const std::string& partial_transcript);
  speech_recognizer_internal::EventSink MakeEventSink();

  SpeechRecognizer* owner = nullptr;
  struct Platform;
  std::unique_ptr<Platform> platform;
};

}  // namespace nativeapi
