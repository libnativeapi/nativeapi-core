#include "../../../speech_recognizer_impl.h"

namespace nativeapi {

struct SpeechRecognizer::Impl::Platform {};

bool SpeechRecognizer::IsSupported() {
  return false;
}

SpeechRecognizer::Impl::Impl(SpeechRecognizer* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

SpeechRecognizer::Impl::~Impl() = default;

SpeechAuthorizationStatus SpeechRecognizer::Impl::GetAuthorizationStatus() const {
  return SpeechAuthorizationStatus::Unavailable;
}

void SpeechRecognizer::Impl::RequestAuthorization(
    std::function<void(const SpeechAuthorizationResult&)> callback) {
  speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
      std::move(callback), SpeechAuthorizationStatus::Unavailable);
}

bool SpeechRecognizer::Impl::Start(const SpeechRecognitionOptions&) {
  return false;
}

void SpeechRecognizer::Impl::Stop() {}

void SpeechRecognizer::Impl::Cancel() {}

bool SpeechRecognizer::Impl::IsListening() const {
  return false;
}

std::string SpeechRecognizer::Impl::GetTranscript() const {
  return {};
}

double SpeechRecognizer::Impl::GetAudioLevel() const {
  return 0.0;
}

}  // namespace nativeapi
