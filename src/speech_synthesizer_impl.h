#pragma once

// Internal platform seam for SpeechSynthesizer; not part of API_HEADERS or C ABI.
#include "speech_synthesizer.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace nativeapi {

namespace speech_synthesizer_internal {

inline constexpr double kMinRate = 0.25;
inline constexpr double kMaxRate = 4.0;
inline constexpr double kMinPitch = 0.5;
inline constexpr double kMaxPitch = 2.0;
inline constexpr double kMinVolume = 0.0;
inline constexpr double kMaxVolume = 1.0;

inline double NormalizeRate(double rate) {
  if (!std::isfinite(rate)) return 1.0;
  return std::clamp(rate, kMinRate, kMaxRate);
}

inline double NormalizePitch(double pitch) {
  if (!std::isfinite(pitch)) return 1.0;
  return std::clamp(pitch, kMinPitch, kMaxPitch);
}

inline double NormalizeVolume(double volume) {
  if (!std::isfinite(volume)) return 1.0;
  return std::clamp(volume, kMinVolume, kMaxVolume);
}

inline SpeechSynthesisOptions NormalizeOptions(const SpeechSynthesisOptions& options) {
  SpeechSynthesisOptions out = options;
  out.rate = NormalizeRate(options.rate);
  out.pitch = NormalizePitch(options.pitch);
  out.volume = NormalizeVolume(options.volume);
  return out;
}

struct EventSink {
  std::function<void(SpeechSynthesizerState)> emit_state;
  std::function<void()> emit_completed;
  std::function<void()> emit_cancelled;
  std::function<void(const std::string&)> emit_failed;

  void Reset() {
    emit_state = {};
    emit_completed = {};
    emit_cancelled = {};
    emit_failed = {};
  }
};

struct SpeechVoiceAccess {
  static std::shared_ptr<SpeechVoice> Create(std::string id,
                                             std::string name,
                                             std::string language);
};

}  // namespace speech_synthesizer_internal

class SpeechSynthesizer::Impl {
 public:
  explicit Impl(SpeechSynthesizer* owner);
  ~Impl();

  bool Speak(const std::string& text, const SpeechSynthesisOptions& options);
  bool Stop();
  bool Pause();
  bool Resume();
  SpeechSynthesizerState GetState() const;
  std::vector<std::shared_ptr<SpeechVoice>> GetAvailableVoices() const;

  void EmitStateChanged(SpeechSynthesizerState state);
  void EmitCompleted();
  void EmitCancelled();
  void EmitFailed(const std::string& message);
  speech_synthesizer_internal::EventSink MakeEventSink();

  SpeechSynthesizer* owner = nullptr;
  struct Platform;
  std::unique_ptr<Platform> platform;
};

}  // namespace nativeapi
