#include "../../../media_session_impl.h"

namespace nativeapi {

struct MediaSession::Impl::Platform {};

bool MediaSession::IsSupported() {
  return false;
}

MediaSession::Impl::Impl(MediaSession* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

MediaSession::Impl::~Impl() = default;

void MediaSession::Impl::SetMetadata(const NowPlayingMetadata&) {}

void MediaSession::Impl::SetPlaybackState(MediaPlaybackState) {}

MediaPlaybackState MediaSession::Impl::GetPlaybackState() const {
  return MediaPlaybackState::None;
}

void MediaSession::Impl::SetCommandEnabled(MediaRemoteCommand, bool) {}

bool MediaSession::Impl::IsCommandEnabled(MediaRemoteCommand) const {
  return false;
}

bool MediaSession::Impl::SetActive(bool) {
  return false;
}

bool MediaSession::Impl::IsActive() const {
  return false;
}

void MediaSession::Impl::Clear() {}

void MediaSession::Impl::StartListening() {}

void MediaSession::Impl::StopListening() {}

}  // namespace nativeapi
