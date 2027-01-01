#include "speech_recognizer_impl.h"

namespace nativeapi {

void SpeechRecognizer::Impl::EmitPartial(const std::string& transcript) {
  if (owner) {
    owner->EmitAsync<SpeechRecognitionPartialEvent>(transcript);
  }
}

void SpeechRecognizer::Impl::EmitFinal(const std::string& transcript) {
  if (owner) {
    owner->EmitAsync<SpeechRecognitionFinalEvent>(transcript);
  }
}

void SpeechRecognizer::Impl::EmitAudioLevel(double level) {
  if (owner) {
    owner->EmitAsync<SpeechRecognitionAudioLevelEvent>(
        speech_recognizer_internal::ClampAudioLevel(level));
  }
}

void SpeechRecognizer::Impl::EmitInterrupted(const std::string& partial_transcript) {
  if (owner) {
    owner->EmitAsync<SpeechRecognitionInterruptedEvent>(partial_transcript);
  }
}

void SpeechRecognizer::Impl::EmitFailed(SpeechRecognizerErrorCode error_code,
                                        const std::string& error_message,
                                        const std::string& partial_transcript) {
  if (owner) {
    owner->EmitAsync<SpeechRecognitionFailedEvent>(error_code, error_message, partial_transcript);
  }
}

speech_recognizer_internal::EventSink SpeechRecognizer::Impl::MakeEventSink() {
  speech_recognizer_internal::EventSink sink;
  sink.emit_partial = [this](const std::string& text) { EmitPartial(text); };
  sink.emit_final = [this](const std::string& text) { EmitFinal(text); };
  sink.emit_audio_level = [this](double level) { EmitAudioLevel(level); };
  sink.emit_interrupted = [this](const std::string& text) { EmitInterrupted(text); };
  sink.emit_failed = [this](SpeechRecognizerErrorCode code, const std::string& msg,
                            const std::string& partial) { EmitFailed(code, msg, partial); };
  return sink;
}

SpeechRecognizer::SpeechRecognizer() : pimpl_(std::make_unique<Impl>(this)) {}

SpeechRecognizer::~SpeechRecognizer() {
  ShutdownEmitter();
  pimpl_.reset();
}

SpeechAuthorizationStatus SpeechRecognizer::GetAuthorizationStatus() const {
  try {
    if (!IsSupported() || !pimpl_) {
      return SpeechAuthorizationStatus::Unavailable;
    }
    return pimpl_->GetAuthorizationStatus();
  } catch (...) {
    return SpeechAuthorizationStatus::Unavailable;
  }
}

void SpeechRecognizer::RequestAuthorization(
    std::function<void(const SpeechAuthorizationResult&)> callback) {
  try {
    if (!IsSupported() || !pimpl_) {
      speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
          std::move(callback), SpeechAuthorizationStatus::Unavailable);
      return;
    }
    pimpl_->RequestAuthorization(std::move(callback));
  } catch (...) {
    speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
        std::move(callback), SpeechAuthorizationStatus::Unavailable);
  }
}

bool SpeechRecognizer::Start(const SpeechRecognitionOptions& options) {
  try {
    if (!IsSupported() || !pimpl_) {
      return false;
    }
    return pimpl_->Start(options);
  } catch (...) {
    return false;
  }
}

void SpeechRecognizer::Stop() {
  try {
    if (pimpl_) {
      pimpl_->Stop();
    }
  } catch (...) {
  }
}

void SpeechRecognizer::Cancel() {
  try {
    if (pimpl_) {
      pimpl_->Cancel();
    }
  } catch (...) {
  }
}

bool SpeechRecognizer::IsListening() const {
  try {
    return pimpl_ && pimpl_->IsListening();
  } catch (...) {
    return false;
  }
}

std::string SpeechRecognizer::GetTranscript() const {
  try {
    return pimpl_ ? pimpl_->GetTranscript() : std::string();
  } catch (...) {
    return {};
  }
}

double SpeechRecognizer::GetAudioLevel() const {
  try {
    return pimpl_ ? speech_recognizer_internal::ClampAudioLevel(pimpl_->GetAudioLevel()) : 0.0;
  } catch (...) {
    return 0.0;
  }
}

}  // namespace nativeapi
