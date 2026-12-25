#include "../../../audio_session_impl.h"

namespace nativeapi {

struct AudioSession::Impl::Platform {};

bool AudioSession::IsSupported() {
  return false;
}

AudioSession::Impl::Impl(AudioSession* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

AudioSession::Impl::~Impl() = default;

bool AudioSession::Impl::Configure(AudioSessionCategory, bool) {
  return false;
}

AudioSessionCategory AudioSession::Impl::GetCategory() const {
  return AudioSessionCategory::Ambient;
}

bool AudioSession::Impl::SetActive(bool) {
  return false;
}

bool AudioSession::Impl::IsActive() const {
  return false;
}

bool AudioSession::Impl::SetSpeakerphoneOn(bool) {
  return false;
}

bool AudioSession::Impl::IsSpeakerphoneOn() const {
  return false;
}

AudioRoute AudioSession::Impl::GetCurrentRoute() const {
  return AudioRoute::Unknown;
}

void AudioSession::Impl::StartListening() {}

void AudioSession::Impl::StopListening() {}

}  // namespace nativeapi
