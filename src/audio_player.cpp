#include "audio_player_impl.h"

namespace nativeapi {

void AudioPlayer::Impl::EmitStateChanged(AudioPlayerState state) {
  if (owner) {
    owner->EmitAsync<AudioPlayerStateChangedEvent>(state);
  }
}

void AudioPlayer::Impl::EmitCompleted() {
  if (owner) {
    owner->EmitAsync<AudioPlayerCompletedEvent>();
  }
}

void AudioPlayer::Impl::EmitFailed(const std::string& message) {
  if (owner) {
    owner->EmitAsync<AudioPlayerFailedEvent>(message);
  }
}

audio_player_internal::EventSink AudioPlayer::Impl::MakeEventSink() {
  audio_player_internal::EventSink sink;
  sink.emit_state = [this](AudioPlayerState state) { EmitStateChanged(state); };
  sink.emit_completed = [this]() { EmitCompleted(); };
  sink.emit_failed = [this](const std::string& message) { EmitFailed(message); };
  return sink;
}

AudioPlayer::AudioPlayer() : pimpl_(std::make_unique<Impl>(this)) {}

AudioPlayer::~AudioPlayer() {
  ShutdownEmitter();
  pimpl_.reset();
}

bool AudioPlayer::SetSourceFile(const std::string& file_path) {
  try {
    if (!IsSupported() || !pimpl_ || file_path.empty()) {
      return false;
    }
    return pimpl_->SetSourceFile(file_path);
  } catch (...) {
    return false;
  }
}

bool AudioPlayer::SetSourceUrl(const std::string& url) {
  try {
    if (!IsSupported() || !pimpl_ || !audio_player_internal::IsValidStreamingUrl(url)) {
      return false;
    }
    return pimpl_->SetSourceUrl(url);
  } catch (...) {
    return false;
  }
}

bool AudioPlayer::Play() {
  try {
    return IsSupported() && pimpl_ && pimpl_->Play();
  } catch (...) {
    return false;
  }
}

bool AudioPlayer::Pause() {
  try {
    return IsSupported() && pimpl_ && pimpl_->Pause();
  } catch (...) {
    return false;
  }
}

bool AudioPlayer::Stop() {
  try {
    return IsSupported() && pimpl_ && pimpl_->Stop();
  } catch (...) {
    return false;
  }
}

bool AudioPlayer::Seek(double position_seconds) {
  try {
    if (!IsSupported() || !pimpl_ ||
        !audio_player_internal::IsValidSeekPosition(position_seconds)) {
      return false;
    }
    return pimpl_->Seek(position_seconds);
  } catch (...) {
    return false;
  }
}

void AudioPlayer::SetVolume(double volume) {
  try {
    if (!pimpl_ || !audio_player_internal::IsValidVolume(volume)) {
      return;
    }
    pimpl_->SetVolume(audio_player_internal::ClampVolume(volume));
  } catch (...) {
  }
}

double AudioPlayer::GetVolume() const {
  try {
    return pimpl_ ? pimpl_->GetVolume() : 1.0;
  } catch (...) {
    return 1.0;
  }
}

bool AudioPlayer::SetPlaybackRate(double rate) {
  try {
    if (!IsSupported() || !pimpl_ || !audio_player_internal::IsValidPlaybackRate(rate)) {
      return false;
    }
    return pimpl_->SetPlaybackRate(rate);
  } catch (...) {
    return false;
  }
}

double AudioPlayer::GetPlaybackRate() const {
  try {
    return pimpl_ ? pimpl_->GetPlaybackRate() : 1.0;
  } catch (...) {
    return 1.0;
  }
}

void AudioPlayer::SetLooping(bool is_looping) {
  try {
    if (pimpl_) {
      pimpl_->SetLooping(is_looping);
    }
  } catch (...) {
  }
}

bool AudioPlayer::IsLooping() const {
  try {
    return pimpl_ && pimpl_->IsLooping();
  } catch (...) {
    return false;
  }
}

double AudioPlayer::GetDuration() const {
  try {
    return (IsSupported() && pimpl_) ? pimpl_->GetDuration() : 0.0;
  } catch (...) {
    return 0.0;
  }
}

double AudioPlayer::GetPosition() const {
  try {
    return (IsSupported() && pimpl_) ? pimpl_->GetPosition() : 0.0;
  } catch (...) {
    return 0.0;
  }
}

AudioPlayerState AudioPlayer::GetState() const {
  try {
    return pimpl_ ? pimpl_->GetState() : AudioPlayerState::Idle;
  } catch (...) {
    return AudioPlayerState::Idle;
  }
}

bool AudioPlayer::IsPlaying() const {
  return GetState() == AudioPlayerState::Playing;
}

}  // namespace nativeapi
