#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>

asm(".linker_option \"-framework\", \"AVFoundation\"");

#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../../speech_synthesizer_impl.h"

namespace nativeapi {
namespace {

struct AppleSpeechSynthState {
  explicit AppleSpeechSynthState(speech_synthesizer_internal::EventSink event_sink)
      : sink(std::move(event_sink)) {}

  speech_synthesizer_internal::EventSink sink;
  mutable std::mutex mutex;
  bool alive = true;
  SpeechSynthesizerState state = SpeechSynthesizerState::Idle;
  // Weak identity pointer (compared by pointer equality only, never dereferenced)
  // of the utterance currently owned by this instance so stale delegate callbacks
  // from a superseded utterance do not overwrite the new utterance's state.
  const void* active_utterance = nullptr;
};

float MapNormalizedRateToAV(double normalized_rate) {
  const double clamped = speech_synthesizer_internal::NormalizeRate(normalized_rate);
  const double min_r = static_cast<double>(AVSpeechUtteranceMinimumSpeechRate);
  const double def_r = static_cast<double>(AVSpeechUtteranceDefaultSpeechRate);
  const double max_r = static_cast<double>(AVSpeechUtteranceMaximumSpeechRate);
  double mapped = def_r;
  if (clamped < 1.0) {
    const double t = (clamped - speech_synthesizer_internal::kMinRate) /
                     (1.0 - speech_synthesizer_internal::kMinRate);
    mapped = min_r + t * (def_r - min_r);
  } else if (clamped > 1.0) {
    const double t = (clamped - 1.0) / (speech_synthesizer_internal::kMaxRate - 1.0);
    mapped = def_r + t * (max_r - def_r);
  }
  return static_cast<float>(std::clamp(mapped, min_r, max_r));
}

std::string NSStringToStd(NSString* str) {
  if (!str) return {};
  const char* utf8 = [str UTF8String];
  return utf8 ? std::string(utf8) : std::string();
}

}  // namespace
}  // namespace nativeapi

@interface NativeApiSpeechSynthesizerDelegate : NSObject <AVSpeechSynthesizerDelegate>
@property(nonatomic) std::weak_ptr<nativeapi::AppleSpeechSynthState> state;
@end

@implementation NativeApiSpeechSynthesizerDelegate

- (void)speechSynthesizer:(AVSpeechSynthesizer*)synthesizer
    didStartSpeechUtterance:(AVSpeechUtterance*)utterance {
  (void)synthesizer;
  auto state = self.state.lock();
  if (!state) return;
  bool emit_state = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || state->active_utterance != (__bridge const void*)utterance) return;
    if (state->state != nativeapi::SpeechSynthesizerState::Speaking) {
      state->state = nativeapi::SpeechSynthesizerState::Speaking;
      emit_state = true;
    }
  }
  if (emit_state && state->sink.emit_state) {
    state->sink.emit_state(nativeapi::SpeechSynthesizerState::Speaking);
  }
}

- (void)speechSynthesizer:(AVSpeechSynthesizer*)synthesizer
    didPauseSpeechUtterance:(AVSpeechUtterance*)utterance {
  (void)synthesizer;
  auto state = self.state.lock();
  if (!state) return;
  bool emit_state = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || state->active_utterance != (__bridge const void*)utterance) return;
    if (state->state != nativeapi::SpeechSynthesizerState::Paused) {
      state->state = nativeapi::SpeechSynthesizerState::Paused;
      emit_state = true;
    }
  }
  if (emit_state && state->sink.emit_state) {
    state->sink.emit_state(nativeapi::SpeechSynthesizerState::Paused);
  }
}

- (void)speechSynthesizer:(AVSpeechSynthesizer*)synthesizer
    didContinueSpeechUtterance:(AVSpeechUtterance*)utterance {
  (void)synthesizer;
  auto state = self.state.lock();
  if (!state) return;
  bool emit_state = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || state->active_utterance != (__bridge const void*)utterance) return;
    if (state->state != nativeapi::SpeechSynthesizerState::Speaking) {
      state->state = nativeapi::SpeechSynthesizerState::Speaking;
      emit_state = true;
    }
  }
  if (emit_state && state->sink.emit_state) {
    state->sink.emit_state(nativeapi::SpeechSynthesizerState::Speaking);
  }
}

- (void)speechSynthesizer:(AVSpeechSynthesizer*)synthesizer
    didFinishSpeechUtterance:(AVSpeechUtterance*)utterance {
  (void)synthesizer;
  auto state = self.state.lock();
  if (!state) return;
  bool emit_state = false;
  bool emit_completed = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || state->active_utterance != (__bridge const void*)utterance) return;
    state->active_utterance = nullptr;
    if (state->state != nativeapi::SpeechSynthesizerState::Idle) {
      state->state = nativeapi::SpeechSynthesizerState::Idle;
      emit_state = true;
    }
    emit_completed = true;
  }
  if (emit_state && state->sink.emit_state) {
    state->sink.emit_state(nativeapi::SpeechSynthesizerState::Idle);
  }
  if (emit_completed && state->sink.emit_completed) {
    state->sink.emit_completed();
  }
}

- (void)speechSynthesizer:(AVSpeechSynthesizer*)synthesizer
    didCancelSpeechUtterance:(AVSpeechUtterance*)utterance {
  (void)synthesizer;
  auto state = self.state.lock();
  if (!state) return;
  bool emit_state = false;
  bool emit_cancelled = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive) return;
    if (state->active_utterance == (__bridge const void*)utterance) {
      state->active_utterance = nullptr;
      if (state->state != nativeapi::SpeechSynthesizerState::Idle) {
        state->state = nativeapi::SpeechSynthesizerState::Idle;
        emit_state = true;
      }
      emit_cancelled = true;
    }
  }
  if (emit_state && state->sink.emit_state) {
    state->sink.emit_state(nativeapi::SpeechSynthesizerState::Idle);
  }
  if (emit_cancelled && state->sink.emit_cancelled) {
    state->sink.emit_cancelled();
  }
}

@end

namespace nativeapi {

struct SpeechSynthesizer::Impl::Platform {
  AVSpeechSynthesizer* synthesizer = nil;
  NativeApiSpeechSynthesizerDelegate* delegate = nil;
  std::shared_ptr<AppleSpeechSynthState> state;

  ~Platform() {
    if (state) {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->alive = false;
      state->active_utterance = nullptr;
      state->sink.Reset();
    }
    if (synthesizer) {
      synthesizer.delegate = nil;
      [synthesizer stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
#if !__has_feature(objc_arc)
      [synthesizer release];
#endif
      synthesizer = nil;
    }
    if (delegate) {
#if !__has_feature(objc_arc)
      [delegate release];
#endif
      delegate = nil;
    }
  }
};

bool SpeechSynthesizer::IsSupported() {
  return true;
}

SpeechSynthesizer::Impl::Impl(SpeechSynthesizer* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {
  platform->state = std::make_shared<AppleSpeechSynthState>(MakeEventSink());
  platform->delegate = [[NativeApiSpeechSynthesizerDelegate alloc] init];
  platform->delegate.state = platform->state;
  platform->synthesizer = [[AVSpeechSynthesizer alloc] init];
  platform->synthesizer.delegate = platform->delegate;
}

SpeechSynthesizer::Impl::~Impl() = default;

bool SpeechSynthesizer::Impl::Speak(const std::string& text,
                                    const SpeechSynthesisOptions& options) {
  if (!platform || !platform->synthesizer || !platform->state) {
    return false;
  }

  @autoreleasepool {
    NSString* ns_text = [NSString stringWithUTF8String:text.c_str()];
    if (!ns_text || ns_text.length == 0) {
      return false;
    }

    if ([platform->synthesizer isSpeaking] || [platform->synthesizer isPaused]) {
      {
        std::lock_guard<std::mutex> lock(platform->state->mutex);
        platform->state->active_utterance = nullptr;
      }
      [platform->synthesizer stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
    }

    AVSpeechUtterance* utterance = [AVSpeechUtterance speechUtteranceWithString:ns_text];
    if (!utterance) {
      return false;
    }

    AVSpeechSynthesisVoice* voice = nil;
    if (!options.voice_id.empty()) {
      NSString* ns_id = [NSString stringWithUTF8String:options.voice_id.c_str()];
      if (ns_id) {
        voice = [AVSpeechSynthesisVoice voiceWithIdentifier:ns_id];
      }
    }
    if (!voice && !options.language.empty()) {
      NSString* ns_lang = [NSString stringWithUTF8String:options.language.c_str()];
      if (ns_lang) {
        voice = [AVSpeechSynthesisVoice voiceWithLanguage:ns_lang];
      }
    }
    if (voice) {
      utterance.voice = voice;
    }

    utterance.rate = MapNormalizedRateToAV(options.rate);
    utterance.pitchMultiplier = static_cast<float>(options.pitch);
    utterance.volume = static_cast<float>(options.volume);

    bool emit_speaking = false;
    {
      std::lock_guard<std::mutex> lock(platform->state->mutex);
      platform->state->active_utterance = (__bridge const void*)utterance;
      if (platform->state->state != SpeechSynthesizerState::Speaking) {
        platform->state->state = SpeechSynthesizerState::Speaking;
        emit_speaking = platform->state->alive;
      }
    }

    [platform->synthesizer speakUtterance:utterance];
    if (emit_speaking) {
      EmitStateChanged(SpeechSynthesizerState::Speaking);
    }
    return true;
  }
}

bool SpeechSynthesizer::Impl::Stop() {
  if (!platform || !platform->synthesizer || !platform->state) {
    return false;
  }

  bool was_active = false;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    was_active = platform->state->state != SpeechSynthesizerState::Idle ||
                 platform->state->active_utterance != nullptr;
  }

  const BOOL stopped = [platform->synthesizer stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
  bool emit_idle = false;
  bool emit_cancelled = false;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    if (platform->state->active_utterance != nullptr ||
        platform->state->state != SpeechSynthesizerState::Idle) {
      platform->state->active_utterance = nullptr;
      platform->state->state = SpeechSynthesizerState::Idle;
      emit_idle = platform->state->alive;
      emit_cancelled = platform->state->alive && was_active;
    }
  }
  if (emit_idle) {
    EmitStateChanged(SpeechSynthesizerState::Idle);
  }
  if (emit_cancelled) {
    EmitCancelled();
  }
  return stopped || was_active;
}

bool SpeechSynthesizer::Impl::Pause() {
  if (!platform || !platform->synthesizer || !platform->state) {
    return false;
  }
  if (GetState() != SpeechSynthesizerState::Speaking) {
    return false;
  }
  const BOOL paused = [platform->synthesizer pauseSpeakingAtBoundary:AVSpeechBoundaryImmediate];
  if (!paused) {
    return false;
  }
  bool emit_paused = false;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    if (platform->state->state != SpeechSynthesizerState::Paused) {
      platform->state->state = SpeechSynthesizerState::Paused;
      emit_paused = platform->state->alive;
    }
  }
  if (emit_paused) {
    EmitStateChanged(SpeechSynthesizerState::Paused);
  }
  return true;
}

bool SpeechSynthesizer::Impl::Resume() {
  if (!platform || !platform->synthesizer || !platform->state) {
    return false;
  }
  if (GetState() != SpeechSynthesizerState::Paused) {
    return false;
  }
  const BOOL resumed = [platform->synthesizer continueSpeaking];
  if (!resumed) {
    return false;
  }
  bool emit_speaking = false;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    if (platform->state->state != SpeechSynthesizerState::Speaking) {
      platform->state->state = SpeechSynthesizerState::Speaking;
      emit_speaking = platform->state->alive;
    }
  }
  if (emit_speaking) {
    EmitStateChanged(SpeechSynthesizerState::Speaking);
  }
  return true;
}

SpeechSynthesizerState SpeechSynthesizer::Impl::GetState() const {
  if (!platform || !platform->state) {
    return SpeechSynthesizerState::Idle;
  }
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->state;
}

std::vector<std::shared_ptr<SpeechVoice>> SpeechSynthesizer::Impl::GetAvailableVoices() const {
  std::vector<std::shared_ptr<SpeechVoice>> voices;
  @autoreleasepool {
    NSArray<AVSpeechSynthesisVoice*>* system_voices = [AVSpeechSynthesisVoice speechVoices];
    voices.reserve(system_voices.count);
    for (AVSpeechSynthesisVoice* voice in system_voices) {
      voices.push_back(speech_synthesizer_internal::SpeechVoiceAccess::Create(
          NSStringToStd(voice.identifier), NSStringToStd(voice.name),
          NSStringToStd(voice.language)));
    }
  }
  return voices;
}

}  // namespace nativeapi
