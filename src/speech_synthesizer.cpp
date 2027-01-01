#include "speech_synthesizer_impl.h"

namespace nativeapi {

class SpeechVoice::Impl {
 public:
  Impl(std::string id, std::string name, std::string language)
      : id_(std::move(id)), name_(std::move(name)), language_(std::move(language)) {}

  std::string id_;
  std::string name_;
  std::string language_;
};

SpeechVoice::SpeechVoice(std::unique_ptr<Impl> impl) : pimpl_(std::move(impl)) {}

SpeechVoice::~SpeechVoice() = default;

std::string SpeechVoice::GetId() const {
  return pimpl_ ? pimpl_->id_ : std::string();
}

std::string SpeechVoice::GetName() const {
  return pimpl_ ? pimpl_->name_ : std::string();
}

std::string SpeechVoice::GetLanguage() const {
  return pimpl_ ? pimpl_->language_ : std::string();
}

namespace speech_synthesizer_internal {

std::shared_ptr<SpeechVoice> SpeechVoiceAccess::Create(std::string id,
                                                       std::string name,
                                                       std::string language) {
  auto impl = std::make_unique<SpeechVoice::Impl>(std::move(id), std::move(name),
                                                  std::move(language));
  return std::shared_ptr<SpeechVoice>(new SpeechVoice(std::move(impl)));
}

}  // namespace speech_synthesizer_internal

void SpeechSynthesizer::Impl::EmitStateChanged(SpeechSynthesizerState state) {
  if (owner) {
    owner->EmitAsync<SpeechSynthesizerStateChangedEvent>(state);
  }
}

void SpeechSynthesizer::Impl::EmitCompleted() {
  if (owner) {
    owner->EmitAsync<SpeechSynthesizerCompletedEvent>();
  }
}

void SpeechSynthesizer::Impl::EmitCancelled() {
  if (owner) {
    owner->EmitAsync<SpeechSynthesizerCancelledEvent>();
  }
}

void SpeechSynthesizer::Impl::EmitFailed(const std::string& message) {
  if (owner) {
    owner->EmitAsync<SpeechSynthesizerFailedEvent>(message);
  }
}

speech_synthesizer_internal::EventSink SpeechSynthesizer::Impl::MakeEventSink() {
  speech_synthesizer_internal::EventSink sink;
  sink.emit_state = [this](SpeechSynthesizerState state) { EmitStateChanged(state); };
  sink.emit_completed = [this]() { EmitCompleted(); };
  sink.emit_cancelled = [this]() { EmitCancelled(); };
  sink.emit_failed = [this](const std::string& message) { EmitFailed(message); };
  return sink;
}

SpeechSynthesizer::SpeechSynthesizer() : pimpl_(std::make_unique<Impl>(this)) {}

SpeechSynthesizer::~SpeechSynthesizer() {
  ShutdownEmitter();
  pimpl_.reset();
}

bool SpeechSynthesizer::Speak(const std::string& text, const SpeechSynthesisOptions& options) {
  try {
    if (!IsSupported() || !pimpl_ || text.empty()) {
      return false;
    }
    return pimpl_->Speak(text, speech_synthesizer_internal::NormalizeOptions(options));
  } catch (...) {
    return false;
  }
}

bool SpeechSynthesizer::Stop() {
  try {
    return IsSupported() && pimpl_ && pimpl_->Stop();
  } catch (...) {
    return false;
  }
}

bool SpeechSynthesizer::Pause() {
  try {
    return IsSupported() && pimpl_ && pimpl_->Pause();
  } catch (...) {
    return false;
  }
}

bool SpeechSynthesizer::Resume() {
  try {
    return IsSupported() && pimpl_ && pimpl_->Resume();
  } catch (...) {
    return false;
  }
}

bool SpeechSynthesizer::IsSpeaking() const {
  return GetState() == SpeechSynthesizerState::Speaking;
}

bool SpeechSynthesizer::IsPaused() const {
  return GetState() == SpeechSynthesizerState::Paused;
}

SpeechSynthesizerState SpeechSynthesizer::GetState() const {
  try {
    return pimpl_ ? pimpl_->GetState() : SpeechSynthesizerState::Idle;
  } catch (...) {
    return SpeechSynthesizerState::Idle;
  }
}

std::vector<std::shared_ptr<SpeechVoice>> SpeechSynthesizer::GetAvailableVoices() const {
  try {
    if (!IsSupported() || !pimpl_) {
      return {};
    }
    return pimpl_->GetAvailableVoices();
  } catch (...) {
    return {};
  }
}

}  // namespace nativeapi
