#include "../../../audio_player_impl.h"

namespace nativeapi {

struct AudioPlayer::Impl::Platform {};

bool AudioPlayer::IsSupported() {
  return false;
}

AudioPlayer::Impl::Impl(AudioPlayer* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

AudioPlayer::Impl::~Impl() = default;

bool AudioPlayer::Impl::SetSourceFile(const std::string&) {
  return false;
}

bool AudioPlayer::Impl::SetSourceUrl(const std::string&) {
  return false;
}

bool AudioPlayer::Impl::Play() {
  return false;
}

bool AudioPlayer::Impl::Pause() {
  return false;
}

bool AudioPlayer::Impl::Stop() {
  return false;
}

bool AudioPlayer::Impl::Seek(double) {
  return false;
}

void AudioPlayer::Impl::SetVolume(double) {}

double AudioPlayer::Impl::GetVolume() const {
  return 1.0;
}

bool AudioPlayer::Impl::SetPlaybackRate(double) {
  return false;
}

double AudioPlayer::Impl::GetPlaybackRate() const {
  return 1.0;
}

void AudioPlayer::Impl::SetLooping(bool) {}

bool AudioPlayer::Impl::IsLooping() const {
  return false;
}

double AudioPlayer::Impl::GetDuration() const {
  return 0.0;
}

double AudioPlayer::Impl::GetPosition() const {
  return 0.0;
}

AudioPlayerState AudioPlayer::Impl::GetState() const {
  return AudioPlayerState::Idle;
}

}  // namespace nativeapi
