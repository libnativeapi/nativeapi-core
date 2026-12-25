#include "audio_session_impl.h"

#include <functional>
#include <mutex>

namespace nativeapi {

namespace {
std::mutex g_dispatch_mutex;
std::function<void(AudioInterruptionType, bool)> g_emit_interrupted;
std::function<void(AudioRouteChangeReason, AudioRoute)> g_emit_route_changed;
}  // namespace

void AudioSession::Impl::EmitInterrupted(AudioInterruptionType type, bool should_resume) {
  if (owner) {
    owner->EmitAsync<AudioSessionInterruptedEvent>(type, should_resume);
  }
}

void AudioSession::Impl::EmitRouteChanged(AudioRouteChangeReason reason,
                                          AudioRoute current_route) {
  if (owner) {
    owner->EmitAsync<AudioSessionRouteChangedEvent>(reason, current_route);
  }
}

AudioSession& AudioSession::GetInstance() {
  static AudioSession instance;
  return instance;
}

AudioSession::AudioSession() : pimpl_(std::make_unique<Impl>(this)) {
  std::lock_guard<std::mutex> lock(g_dispatch_mutex);
  g_emit_interrupted = [this](AudioInterruptionType type, bool should_resume) {
    if (pimpl_) {
      pimpl_->EmitInterrupted(type, should_resume);
    }
  };
  g_emit_route_changed = [this](AudioRouteChangeReason reason, AudioRoute route) {
    if (pimpl_) {
      pimpl_->EmitRouteChanged(reason, route);
    }
  };
}

AudioSession::~AudioSession() {
  ShutdownEmitter();
  {
    std::lock_guard<std::mutex> lock(g_dispatch_mutex);
    g_emit_interrupted = {};
    g_emit_route_changed = {};
  }
  if (pimpl_) {
    pimpl_->StopListening();
  }
}

bool AudioSession::Configure(AudioSessionCategory category, bool duck_others) {
  try {
    return IsSupported() && pimpl_ && pimpl_->Configure(category, duck_others);
  } catch (...) {
    return false;
  }
}

AudioSessionCategory AudioSession::GetCategory() const {
  try {
    return pimpl_ ? pimpl_->GetCategory() : AudioSessionCategory::Ambient;
  } catch (...) {
    return AudioSessionCategory::Ambient;
  }
}

bool AudioSession::SetActive(bool is_active) {
  try {
    return IsSupported() && pimpl_ && pimpl_->SetActive(is_active);
  } catch (...) {
    return false;
  }
}

bool AudioSession::IsActive() const {
  try {
    return pimpl_ && pimpl_->IsActive();
  } catch (...) {
    return false;
  }
}

bool AudioSession::SetSpeakerphoneOn(bool is_speakerphone_on) {
  try {
    return IsSupported() && pimpl_ && pimpl_->SetSpeakerphoneOn(is_speakerphone_on);
  } catch (...) {
    return false;
  }
}

bool AudioSession::IsSpeakerphoneOn() const {
  try {
    return pimpl_ && pimpl_->IsSpeakerphoneOn();
  } catch (...) {
    return false;
  }
}

AudioRoute AudioSession::GetCurrentRoute() const {
  try {
    return (IsSupported() && pimpl_) ? pimpl_->GetCurrentRoute() : AudioRoute::Unknown;
  } catch (...) {
    return AudioRoute::Unknown;
  }
}

void AudioSession::StartEventListening() {
  try {
    if (pimpl_) {
      pimpl_->StartListening();
    }
  } catch (...) {
  }
}

void AudioSession::StopEventListening() {
  try {
    if (pimpl_) {
      pimpl_->StopListening();
    }
  } catch (...) {
  }
}

namespace audio_session_internal {

void EmitInterrupted(AudioInterruptionType type, bool should_resume) {
  std::function<void(AudioInterruptionType, bool)> fn;
  {
    std::lock_guard<std::mutex> lock(g_dispatch_mutex);
    fn = g_emit_interrupted;
  }
  if (fn) {
    fn(type, should_resume);
  }
}

void EmitRouteChanged(AudioRouteChangeReason reason, AudioRoute current_route) {
  std::function<void(AudioRouteChangeReason, AudioRoute)> fn;
  {
    std::lock_guard<std::mutex> lock(g_dispatch_mutex);
    fn = g_emit_route_changed;
  }
  if (fn) {
    fn(reason, current_route);
  }
}

}  // namespace audio_session_internal

}  // namespace nativeapi
