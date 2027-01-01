#include "../../../speech_synthesizer_impl.h"

namespace nativeapi {

struct SpeechSynthesizer::Impl::Platform {};

bool SpeechSynthesizer::IsSupported() {
  return false;
}

SpeechSynthesizer::Impl::Impl(SpeechSynthesizer* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

SpeechSynthesizer::Impl::~Impl() = default;

bool SpeechSynthesizer::Impl::Speak(const std::string&, const SpeechSynthesisOptions&) {
  return false;
}

bool SpeechSynthesizer::Impl::Stop() {
  return false;
}

bool SpeechSynthesizer::Impl::Pause() {
  return false;
}

bool SpeechSynthesizer::Impl::Resume() {
  return false;
}

SpeechSynthesizerState SpeechSynthesizer::Impl::GetState() const {
  return SpeechSynthesizerState::Idle;
}

std::vector<std::shared_ptr<SpeechVoice>> SpeechSynthesizer::Impl::GetAvailableVoices() const {
  return {};
}

}  // namespace nativeapi
