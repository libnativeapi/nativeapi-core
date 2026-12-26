#include "media_session_impl.h"

#include <functional>
#include <mutex>

namespace nativeapi {

namespace {
std::mutex g_dispatch_mutex;
std::function<void(MediaRemoteCommand, double)> g_emit_remote_command;
}  // namespace

void MediaSession::Impl::EmitRemoteCommand(MediaRemoteCommand command,
                                           double seek_position_seconds) {
  if (owner && media_session_internal::IsValidCommand(command)) {
    owner->EmitAsync<MediaRemoteCommandEvent>(
        command, media_session_internal::SanitizeNonNegativeSeconds(seek_position_seconds));
  }
}

MediaSession& MediaSession::GetInstance() {
  static MediaSession instance;
  return instance;
}

MediaSession::MediaSession() : pimpl_(std::make_unique<Impl>(this)) {
  std::lock_guard<std::mutex> lock(g_dispatch_mutex);
  g_emit_remote_command = [this](MediaRemoteCommand command, double seek_position_seconds) {
    if (pimpl_) {
      pimpl_->EmitRemoteCommand(command, seek_position_seconds);
    }
  };
}

MediaSession::~MediaSession() {
  ShutdownEmitter();
  {
    std::lock_guard<std::mutex> lock(g_dispatch_mutex);
    g_emit_remote_command = {};
  }
  if (pimpl_) {
    pimpl_->StopListening();
  }
}

void MediaSession::SetMetadata(const NowPlayingMetadata& metadata) {
  try {
    if (IsSupported() && pimpl_) {
      pimpl_->SetMetadata(media_session_internal::SanitizeMetadata(metadata));
    }
  } catch (...) {
  }
}

void MediaSession::SetPlaybackState(MediaPlaybackState state) {
  try {
    if (IsSupported() && pimpl_) {
      pimpl_->SetPlaybackState(state);
    }
  } catch (...) {
  }
}

MediaPlaybackState MediaSession::GetPlaybackState() const {
  try {
    return (IsSupported() && pimpl_) ? pimpl_->GetPlaybackState() : MediaPlaybackState::None;
  } catch (...) {
    return MediaPlaybackState::None;
  }
}

void MediaSession::SetCommandEnabled(MediaRemoteCommand command, bool is_enabled) {
  try {
    if (IsSupported() && pimpl_ && media_session_internal::IsValidCommand(command)) {
      pimpl_->SetCommandEnabled(command, is_enabled);
    }
  } catch (...) {
  }
}

bool MediaSession::IsCommandEnabled(MediaRemoteCommand command) const {
  try {
    return IsSupported() && pimpl_ && media_session_internal::IsValidCommand(command) &&
           pimpl_->IsCommandEnabled(command);
  } catch (...) {
    return false;
  }
}

bool MediaSession::SetActive(bool is_active) {
  try {
    return IsSupported() && pimpl_ && pimpl_->SetActive(is_active);
  } catch (...) {
    return false;
  }
}

bool MediaSession::IsActive() const {
  try {
    return IsSupported() && pimpl_ && pimpl_->IsActive();
  } catch (...) {
    return false;
  }
}

void MediaSession::Clear() {
  try {
    if (IsSupported() && pimpl_) {
      pimpl_->Clear();
    }
  } catch (...) {
  }
}

void MediaSession::StartEventListening() {
  try {
    if (pimpl_) {
      pimpl_->StartListening();
    }
  } catch (...) {
  }
}

void MediaSession::StopEventListening() {
  try {
    if (pimpl_) {
      pimpl_->StopListening();
    }
  } catch (...) {
  }
}

namespace media_session_internal {

void EmitRemoteCommand(MediaRemoteCommand command, double seek_position_seconds) {
  std::function<void(MediaRemoteCommand, double)> fn;
  {
    std::lock_guard<std::mutex> lock(g_dispatch_mutex);
    fn = g_emit_remote_command;
  }
  if (fn) {
    fn(command, seek_position_seconds);
  }
}

}  // namespace media_session_internal

}  // namespace nativeapi
