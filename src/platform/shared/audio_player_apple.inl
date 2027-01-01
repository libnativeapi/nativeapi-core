#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <Foundation/Foundation.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include "../../audio_player_impl.h"
#include "../../foundation/log.h"

namespace nativeapi {
namespace {

template <typename T>
T RetainObj(T value) {
#if !__has_feature(objc_arc)
  [value retain];
#endif
  return value;
}

template <typename T>
void ReleaseObj(T value) {
#if !__has_feature(objc_arc)
  [value release];
#else
  (void)value;
#endif
}

static void* kAudioPlayerItemStatusContext = &kAudioPlayerItemStatusContext;
static void* kAudioPlayerItemDurationContext = &kAudioPlayerItemDurationContext;
static void* kAudioPlayerTimeControlStatusContext = &kAudioPlayerTimeControlStatusContext;

double SafeCMTimeSeconds(CMTime time) {
  if (!CMTIME_IS_VALID(time) || CMTIME_IS_INDEFINITE(time) || !CMTIME_IS_NUMERIC(time)) {
    return 0.0;
  }
  const double seconds = CMTimeGetSeconds(time);
  if (!std::isfinite(seconds) || seconds < 0.0) {
    return 0.0;
  }
  return seconds;
}

std::string NSStringToStdString(NSString* str) {
  if (!str) {
    return {};
  }
  const char* utf8 = [str UTF8String];
  return utf8 ? std::string(utf8) : std::string();
}

void ApplyDefaultRate(AVPlayer* player, float rate) {
  if (!player) {
    return;
  }
#if (defined(__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 130000) || \
    (defined(__IPHONE_OS_VERSION_MAX_ALLOWED) && __IPHONE_OS_VERSION_MAX_ALLOWED >= 160000)
  if (@available(macOS 13.0, iOS 16.0, *)) {
    player.defaultRate = rate;
  }
#endif
}

struct AppleAudioPlayerState {
  explicit AppleAudioPlayerState(audio_player_internal::EventSink event_sink)
      : sink(std::move(event_sink)) {}

  audio_player_internal::EventSink sink;
  mutable std::mutex mutex;
  bool alive = true;
  uint64_t generation = 0;

  AudioPlayerState state = AudioPlayerState::Idle;
  double volume = 1.0;
  double playback_rate = 1.0;
  bool is_looping = false;
  double duration = 0.0;

  bool item_ready = false;
  bool pending_play = false;
  bool has_pending_seek = false;
  double pending_seek_seconds = 0.0;
  bool has_seek_override = false;
  double seek_override_seconds = 0.0;
  uint64_t seek_seq = 0;

  AVPlayer* player = nil;
  AVPlayerItem* observed_item = nil;
  id did_end_observer = nil;
  id failed_end_observer = nil;
  id kvo_observer = nil;
  bool observing_player = false;

  void TransitionLocked(AudioPlayerState next, bool& should_emit) {
    if (state != next) {
      state = next;
      should_emit = alive;
    } else {
      should_emit = false;
    }
  }
};

}  // namespace
}  // namespace nativeapi

@interface NativeApiAudioPlayerObserver : NSObject {
  std::weak_ptr<nativeapi::AppleAudioPlayerState> _state;
}
- (instancetype)initWithState:(std::weak_ptr<nativeapi::AppleAudioPlayerState>)state;
- (void)clearState;
@end

@implementation NativeApiAudioPlayerObserver

- (instancetype)initWithState:(std::weak_ptr<nativeapi::AppleAudioPlayerState>)state {
  self = [super init];
  if (self) {
    _state = std::move(state);
  }
  return self;
}

- (void)clearState {
  _state.reset();
}

- (void)observeValueForKeyPath:(NSString*)keyPath
                      ofObject:(id)object
                        change:(NSDictionary<NSKeyValueChangeKey, id>*)change
                       context:(void*)context {
  (void)change;
  auto shared = _state.lock();
  if (!shared) {
    return;
  }

  if (context == nativeapi::kAudioPlayerItemDurationContext) {
    AVPlayerItem* item = static_cast<AVPlayerItem*>(object);
    double dur = nativeapi::SafeCMTimeSeconds(item.duration);
    if (dur <= 0.0 && item.asset) {
      dur = nativeapi::SafeCMTimeSeconds(item.asset.duration);
    }
    std::lock_guard<std::mutex> lock(shared->mutex);
    if (shared->alive && shared->observed_item == item && dur > 0.0) {
      shared->duration = dur;
    }
    return;
  }

  if (context == nativeapi::kAudioPlayerItemStatusContext) {
    AVPlayerItem* item = static_cast<AVPlayerItem*>(object);
    const AVPlayerItemStatus status = item.status;
    if (status == AVPlayerItemStatusUnknown) {
      return;
    }

    if (status == AVPlayerItemStatusReadyToPlay) {
      double dur = nativeapi::SafeCMTimeSeconds(item.duration);
      if (dur <= 0.0 && item.asset) {
        dur = nativeapi::SafeCMTimeSeconds(item.asset.duration);
      }

      AVPlayer* player = nil;
      double volume = 1.0;
      double rate = 1.0;
      bool should_play = false;
      bool has_seek = false;
      double seek_target = 0.0;
      uint64_t seek_seq = 0;
      bool emit_state = false;
      nativeapi::AudioPlayerState new_state = nativeapi::AudioPlayerState::Ready;
      std::function<void(nativeapi::AudioPlayerState)> emit_state_fn;

      {
        std::lock_guard<std::mutex> lock(shared->mutex);
        if (!shared->alive || shared->observed_item != item) {
          return;
        }
        if (dur > 0.0) {
          shared->duration = dur;
        }
        if (shared->item_ready) {
          return;
        }
        shared->item_ready = true;
        player = nativeapi::RetainObj(shared->player);
        volume = shared->volume;
        rate = shared->playback_rate;
        should_play = shared->pending_play;
        shared->pending_play = false;
        if (shared->has_pending_seek) {
          has_seek = true;
          seek_target =
              nativeapi::audio_player_internal::ClampSeekPosition(shared->pending_seek_seconds,
                                                                  shared->duration);
          shared->has_pending_seek = false;
          shared->has_seek_override = true;
          shared->seek_override_seconds = seek_target;
          seek_seq = ++shared->seek_seq;
        }
        new_state =
            should_play ? nativeapi::AudioPlayerState::Playing : nativeapi::AudioPlayerState::Ready;
        shared->TransitionLocked(new_state, emit_state);
        if (emit_state) {
          emit_state_fn = shared->sink.emit_state;
        }
      }

      if (player) {
        player.volume = static_cast<float>(volume);
        nativeapi::ApplyDefaultRate(player, static_cast<float>(rate));
        if (has_seek) {
          std::weak_ptr<nativeapi::AppleAudioPlayerState> weak_state = shared;
          CMTime target_time = CMTimeMakeWithSeconds(seek_target, 600);
          [player seekToTime:target_time
              toleranceBefore:kCMTimeZero
               toleranceAfter:kCMTimeZero
            completionHandler:^(BOOL) {
              auto s = weak_state.lock();
              if (!s) {
                return;
              }
              std::lock_guard<std::mutex> lock(s->mutex);
              if (s->seek_seq == seek_seq) {
                s->has_seek_override = false;
              }
            }];
        }
        if (should_play) {
          [player play];
          player.rate = static_cast<float>(rate);
        }
        nativeapi::ReleaseObj(player);
      }

      if (emit_state_fn) {
        emit_state_fn(new_state);
      }
      return;
    }

    if (status == AVPlayerItemStatusFailed) {
      std::string message = nativeapi::NSStringToStdString(item.error.localizedDescription);
      if (message.empty()) {
        message = "Failed to load audio source";
      }
      bool emit_state = false;
      std::function<void(nativeapi::AudioPlayerState)> emit_state_fn;
      std::function<void(const std::string&)> emit_failed_fn;
      {
        std::lock_guard<std::mutex> lock(shared->mutex);
        if (!shared->alive || shared->observed_item != item) {
          return;
        }
        shared->item_ready = false;
        shared->pending_play = false;
        shared->has_pending_seek = false;
        shared->has_seek_override = false;
        shared->TransitionLocked(nativeapi::AudioPlayerState::Error, emit_state);
        if (emit_state) {
          emit_state_fn = shared->sink.emit_state;
        }
        emit_failed_fn = shared->sink.emit_failed;
      }
      if (emit_state_fn) {
        emit_state_fn(nativeapi::AudioPlayerState::Error);
      }
      if (emit_failed_fn) {
        emit_failed_fn(message);
      }
      return;
    }
    return;
  }

  if (context == nativeapi::kAudioPlayerTimeControlStatusContext) {
    AVPlayer* player = static_cast<AVPlayer*>(object);
    const AVPlayerTimeControlStatus tcs = player.timeControlStatus;
    bool emit_state = false;
    nativeapi::AudioPlayerState next_state = nativeapi::AudioPlayerState::Idle;
    std::function<void(nativeapi::AudioPlayerState)> emit_state_fn;
    {
      std::lock_guard<std::mutex> lock(shared->mutex);
      if (!shared->alive || shared->player != player || !shared->item_ready) {
        return;
      }
      if (tcs == AVPlayerTimeControlStatusPlaying &&
          shared->state == nativeapi::AudioPlayerState::Paused) {
        next_state = nativeapi::AudioPlayerState::Playing;
        shared->TransitionLocked(next_state, emit_state);
        if (emit_state) {
          emit_state_fn = shared->sink.emit_state;
        }
      }
    }
    if (emit_state_fn) {
      emit_state_fn(next_state);
    }
    return;
  }

  [super observeValueForKeyPath:keyPath ofObject:object change:change context:context];
}

@end

namespace nativeapi {

struct AudioPlayer::Impl::Platform {
  explicit Platform(AudioPlayer::Impl* owner_impl)
      : state(std::make_shared<AppleAudioPlayerState>(owner_impl->MakeEventSink())) {}

  std::shared_ptr<AppleAudioPlayerState> state;

  static void DetachItemObservers(AVPlayerItem* item,
                                  id observer,
                                  id did_end_obs,
                                  id failed_end_obs) {
    NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
    if (did_end_obs) {
      [center removeObserver:did_end_obs];
      ReleaseObj(did_end_obs);
    }
    if (failed_end_obs) {
      [center removeObserver:failed_end_obs];
      ReleaseObj(failed_end_obs);
    }
    if (item && observer) {
      @try {
        [item removeObserver:observer
                  forKeyPath:@"status"
                     context:kAudioPlayerItemStatusContext];
      } @catch (NSException*) {
      }
      @try {
        [item removeObserver:observer
                  forKeyPath:@"duration"
                     context:kAudioPlayerItemDurationContext];
      } @catch (NSException*) {
      }
    }
    if (item) {
      ReleaseObj(item);
    }
  }

  void EnsurePlayerCreated() {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || state->player) {
      return;
    }
    AVPlayer* player = [[AVPlayer alloc] init];
    player.actionAtItemEnd = AVPlayerActionAtItemEndNone;
    player.volume = static_cast<float>(state->volume);
    ApplyDefaultRate(player, static_cast<float>(state->playback_rate));

    NativeApiAudioPlayerObserver* observer =
        [[NativeApiAudioPlayerObserver alloc] initWithState:state];
    [player addObserver:observer
             forKeyPath:@"timeControlStatus"
                options:NSKeyValueObservingOptionNew
                context:kAudioPlayerTimeControlStatusContext];

    state->player = player;
    state->kvo_observer = observer;
    state->observing_player = true;
  }

  bool LoadUrl(NSURL* url) {
    if (!url) {
      return false;
    }
    @autoreleasepool {
      EnsurePlayerCreated();

      AVPlayer* player = nil;
      AVPlayerItem* old_item = nil;
      id old_did_end = nil;
      id old_failed_end = nil;
      id observer = nil;
      uint64_t new_gen = 0;
      bool emit_loading = false;
      std::function<void(AudioPlayerState)> emit_loading_fn;

      AVPlayerItem* new_item = [[AVPlayerItem alloc] initWithURL:url];
      if (!new_item) {
        return false;
      }
      new_item.audioTimePitchAlgorithm = AVAudioTimePitchAlgorithmTimeDomain;

      {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (!state->alive || !state->player || !state->kvo_observer) {
          ReleaseObj(new_item);
          return false;
        }
        old_item = state->observed_item;
        old_did_end = state->did_end_observer;
        old_failed_end = state->failed_end_observer;
        state->observed_item = nil;
        state->did_end_observer = nil;
        state->failed_end_observer = nil;

        new_gen = ++state->generation;
        state->item_ready = false;
        state->pending_play = false;
        state->has_pending_seek = false;
        state->has_seek_override = false;
        state->duration = 0.0;
        state->TransitionLocked(AudioPlayerState::Loading, emit_loading);
        if (emit_loading) {
          emit_loading_fn = state->sink.emit_state;
        }

        player = RetainObj(state->player);
        observer = RetainObj(state->kvo_observer);
      }

      // Detach old item observers outside mutex to avoid lock inversion with AVFoundation.
      DetachItemObservers(old_item, observer, old_did_end, old_failed_end);

      // Pause existing playback before swapping items.
      [player pause];

      // Attach notification observers for the new item.
      NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
      std::weak_ptr<AppleAudioPlayerState> weak_state = state;

      id did_end = [center addObserverForName:AVPlayerItemDidPlayToEndTimeNotification
                                       object:new_item
                                        queue:nil
                                   usingBlock:^(NSNotification* note) {
                                     (void)note;
                                     auto s = weak_state.lock();
                                     if (!s) {
                                       return;
                                     }
                                     AVPlayer* p = nil;
                                     bool looping = false;
                                     bool emit_completed = false;
                                     bool emit_state = false;
                                     std::function<void(AudioPlayerState)> emit_state_fn;
                                     std::function<void()> emit_completed_fn;
                                     {
                                       std::lock_guard<std::mutex> lock(s->mutex);
                                       if (!s->alive || s->generation != new_gen) {
                                         return;
                                       }
                                       looping = s->is_looping;
                                       if (looping) {
                                         p = RetainObj(s->player);
                                       } else {
                                         s->has_seek_override = false;
                                         s->TransitionLocked(AudioPlayerState::Completed,
                                                             emit_state);
                                         emit_completed = s->alive;
                                         if (emit_state) emit_state_fn = s->sink.emit_state;
                                         if (emit_completed) emit_completed_fn = s->sink.emit_completed;
                                       }
                                     }
                                     if (looping && p) {
                                       [p seekToTime:kCMTimeZero
                                           toleranceBefore:kCMTimeZero
                                            toleranceAfter:kCMTimeZero
                                         completionHandler:^(BOOL) {
                                           auto s2 = weak_state.lock();
                                           if (!s2) {
                                             return;
                                           }
                                           AVPlayer* p2 = nil;
                                           double r2 = 1.0;
                                           {
                                             std::lock_guard<std::mutex> lock(s2->mutex);
                                             if (!s2->alive || s2->generation != new_gen ||
                                                 s2->state != AudioPlayerState::Playing) {
                                               return;
                                             }
                                             p2 = RetainObj(s2->player);
                                             r2 = s2->playback_rate;
                                           }
                                           if (p2) {
                                             [p2 play];
                                             p2.rate = static_cast<float>(r2);
                                             ReleaseObj(p2);
                                           }
                                         }];
                                       ReleaseObj(p);
                                     } else {
                                       if (emit_state_fn) {
                                         emit_state_fn(AudioPlayerState::Completed);
                                       }
                                       if (emit_completed_fn) {
                                         emit_completed_fn();
                                       }
                                     }
                                   }];

      id failed_end = [center addObserverForName:AVPlayerItemFailedToPlayToEndTimeNotification
                                          object:new_item
                                           queue:nil
                                      usingBlock:^(NSNotification* note) {
                                        auto s = weak_state.lock();
                                        if (!s) {
                                          return;
                                        }
                                        NSError* err =
                                            note.userInfo[AVPlayerItemFailedToPlayToEndTimeErrorKey];
                                        std::string msg =
                                            NSStringToStdString(err.localizedDescription);
                                        if (msg.empty()) {
                                          msg = "Audio playback failed before reaching end";
                                        }
                                        bool emit_state = false;
                                        std::function<void(AudioPlayerState)> emit_state_fn;
                                        std::function<void(const std::string&)> emit_failed_fn;
                                        {
                                          std::lock_guard<std::mutex> lock(s->mutex);
                                          if (!s->alive || s->generation != new_gen) {
                                            return;
                                          }
                                          s->TransitionLocked(AudioPlayerState::Error, emit_state);
                                          if (emit_state) emit_state_fn = s->sink.emit_state;
                                          emit_failed_fn = s->sink.emit_failed;
                                        }
                                        if (emit_state_fn) {
                                          emit_state_fn(AudioPlayerState::Error);
                                        }
                                        if (emit_failed_fn) {
                                          emit_failed_fn(msg);
                                        }
                                      }];

      did_end = RetainObj(did_end);
      failed_end = RetainObj(failed_end);

      // Register new item in state before adding KVO so synchronous initial KVO callbacks see it.
      bool committed = false;
      {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->alive && state->generation == new_gen) {
          state->observed_item = new_item;
          state->did_end_observer = did_end;
          state->failed_end_observer = failed_end;
          committed = true;
        }
      }

      if (!committed) {
        [center removeObserver:did_end];
        [center removeObserver:failed_end];
        ReleaseObj(did_end);
        ReleaseObj(failed_end);
        ReleaseObj(new_item);
        ReleaseObj(observer);
        ReleaseObj(player);
        return false;
      }

      if (emit_loading_fn) {
        emit_loading_fn(AudioPlayerState::Loading);
      }

      [new_item addObserver:observer
                 forKeyPath:@"duration"
                    options:NSKeyValueObservingOptionNew | NSKeyValueObservingOptionInitial
                    context:kAudioPlayerItemDurationContext];
      [new_item addObserver:observer
                 forKeyPath:@"status"
                    options:NSKeyValueObservingOptionNew | NSKeyValueObservingOptionInitial
                    context:kAudioPlayerItemStatusContext];

      [player replaceCurrentItemWithPlayerItem:new_item];

      ReleaseObj(observer);
      ReleaseObj(player);
      return true;
    }
  }

  void Shutdown() {
    @autoreleasepool {
      AVPlayer* player = nil;
      AVPlayerItem* item = nil;
      id did_end = nil;
      id failed_end = nil;
      NativeApiAudioPlayerObserver* observer = nil;
      bool observing_player = false;

      {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->alive = false;
        state->sink.Reset();
        ++state->generation;
        player = state->player;
        item = state->observed_item;
        did_end = state->did_end_observer;
        failed_end = state->failed_end_observer;
        observer = static_cast<NativeApiAudioPlayerObserver*>(state->kvo_observer);
        observing_player = state->observing_player;

        state->player = nil;
        state->observed_item = nil;
        state->did_end_observer = nil;
        state->failed_end_observer = nil;
        state->kvo_observer = nil;
        state->observing_player = false;
      }

      if (observer) {
        [observer clearState];
      }
      if (player) {
        [player pause];
        [player replaceCurrentItemWithPlayerItem:nil];
      }
      DetachItemObservers(item, observer, did_end, failed_end);
      if (player && observer && observing_player) {
        @try {
          [player removeObserver:observer
                      forKeyPath:@"timeControlStatus"
                         context:kAudioPlayerTimeControlStatusContext];
        } @catch (NSException*) {
        }
      }
      if (player) {
        ReleaseObj(player);
      }
      if (observer) {
        ReleaseObj(observer);
      }
    }
  }
};

bool AudioPlayer::IsSupported() {
  return true;
}

AudioPlayer::Impl::Impl(AudioPlayer* owner)
    : owner(owner), platform(std::make_unique<Platform>(this)) {}

AudioPlayer::Impl::~Impl() {
  if (platform) {
    platform->Shutdown();
  }
}

bool AudioPlayer::Impl::SetSourceFile(const std::string& file_path) {
  @autoreleasepool {
    NSString* raw = [NSString stringWithUTF8String:file_path.c_str()];
    if (!raw || raw.length == 0) {
      return false;
    }
    NSURL* url = nil;
    if (audio_player_internal::StartsWithCaseInsensitive(file_path, "file://")) {
      url = [NSURL URLWithString:raw];
      if (!url || !url.isFileURL) {
        return false;
      }
    } else {
      url = [NSURL fileURLWithPath:raw];
    }
    if (!url || !url.path) {
      return false;
    }
    BOOL is_dir = NO;
    if (![[NSFileManager defaultManager] fileExistsAtPath:url.path isDirectory:&is_dir] || is_dir) {
      return false;
    }
    return platform->LoadUrl(url);
  }
}

bool AudioPlayer::Impl::SetSourceUrl(const std::string& url) {
  @autoreleasepool {
    NSString* raw = [NSString stringWithUTF8String:url.c_str()];
    if (!raw || raw.length == 0) {
      return false;
    }
    NSURL* ns_url = [NSURL URLWithString:raw];
    if (!ns_url || !ns_url.scheme || ns_url.scheme.length == 0) {
      return false;
    }
    return platform->LoadUrl(ns_url);
  }
}

bool AudioPlayer::Impl::Play() {
  @autoreleasepool {
    AVPlayer* player = nil;
    bool restart_from_zero = false;
    double volume = 1.0;
    double rate = 1.0;
    bool emit_state = false;
    uint64_t seek_seq = 0;

    {
      std::lock_guard<std::mutex> lock(platform->state->mutex);
      auto& s = *platform->state;
      if (!s.alive) {
        return false;
      }
      if (s.state == AudioPlayerState::Idle || s.state == AudioPlayerState::Error) {
        return false;
      }
      if (s.state == AudioPlayerState::Loading) {
        s.pending_play = true;
        return true;
      }
      if (s.state == AudioPlayerState::Playing) {
        return true;
      }
      restart_from_zero = (s.state == AudioPlayerState::Completed);
      if (restart_from_zero) {
        s.has_seek_override = true;
        s.seek_override_seconds = 0.0;
        seek_seq = ++s.seek_seq;
      }
      player = RetainObj(s.player);
      volume = s.volume;
      rate = s.playback_rate;
      s.TransitionLocked(AudioPlayerState::Playing, emit_state);
    }

    if (!player) {
      return false;
    }

    player.volume = static_cast<float>(volume);
    ApplyDefaultRate(player, static_cast<float>(rate));

    if (restart_from_zero) {
      std::weak_ptr<AppleAudioPlayerState> weak_state = platform->state;
      [player seekToTime:kCMTimeZero
          toleranceBefore:kCMTimeZero
           toleranceAfter:kCMTimeZero
        completionHandler:^(BOOL) {
          auto s = weak_state.lock();
          if (!s) {
            return;
          }
          std::lock_guard<std::mutex> lock(s->mutex);
          if (s->seek_seq == seek_seq) {
            s->has_seek_override = false;
          }
        }];
    }
    [player play];
    player.rate = static_cast<float>(rate);
    ReleaseObj(player);

    if (emit_state) {
      EmitStateChanged(AudioPlayerState::Playing);
    }
    return true;
  }
}

bool AudioPlayer::Impl::Pause() {
  @autoreleasepool {
    AVPlayer* player = nil;
    bool emit_state = false;
    {
      std::lock_guard<std::mutex> lock(platform->state->mutex);
      auto& s = *platform->state;
      s.pending_play = false;
      if (s.state == AudioPlayerState::Paused) {
        return true;
      }
      if (s.state != AudioPlayerState::Playing) {
        return false;
      }
      player = RetainObj(s.player);
      s.TransitionLocked(AudioPlayerState::Paused, emit_state);
    }
    if (player) {
      [player pause];
      ReleaseObj(player);
    }
    if (emit_state) {
      EmitStateChanged(AudioPlayerState::Paused);
    }
    return true;
  }
}

bool AudioPlayer::Impl::Stop() {
  @autoreleasepool {
    AVPlayer* player = nil;
    AVPlayerItem* detach_item = nil;
    id detach_did_end = nil;
    id detach_failed_end = nil;
    id observer = nil;
    bool cancel_loading = false;
    bool emit_state = false;
    AudioPlayerState next_state = AudioPlayerState::Ready;
    uint64_t seek_seq = 0;

    {
      std::lock_guard<std::mutex> lock(platform->state->mutex);
      auto& s = *platform->state;
      if (s.state == AudioPlayerState::Idle) {
        return false;
      }
      s.pending_play = false;
      s.has_pending_seek = false;

      if (s.state == AudioPlayerState::Loading || s.state == AudioPlayerState::Error) {
        cancel_loading = true;
        ++s.generation;
        s.item_ready = false;
        s.duration = 0.0;
        s.has_seek_override = false;
        detach_item = s.observed_item;
        detach_did_end = s.did_end_observer;
        detach_failed_end = s.failed_end_observer;
        s.observed_item = nil;
        s.did_end_observer = nil;
        s.failed_end_observer = nil;
        observer = RetainObj(s.kvo_observer);
        player = RetainObj(s.player);
        next_state = AudioPlayerState::Idle;
        s.TransitionLocked(next_state, emit_state);
      } else {
        player = RetainObj(s.player);
        s.has_seek_override = true;
        s.seek_override_seconds = 0.0;
        seek_seq = ++s.seek_seq;
        next_state = AudioPlayerState::Ready;
        s.TransitionLocked(next_state, emit_state);
      }
    }

    if (cancel_loading) {
      if (player) {
        [player pause];
        [player replaceCurrentItemWithPlayerItem:nil];
        ReleaseObj(player);
      }
      Platform::DetachItemObservers(detach_item, observer, detach_did_end, detach_failed_end);
      if (observer) {
        ReleaseObj(observer);
      }
    } else if (player) {
      [player pause];
      std::weak_ptr<AppleAudioPlayerState> weak_state = platform->state;
      [player seekToTime:kCMTimeZero
          toleranceBefore:kCMTimeZero
           toleranceAfter:kCMTimeZero
        completionHandler:^(BOOL) {
          auto s = weak_state.lock();
          if (!s) {
            return;
          }
          std::lock_guard<std::mutex> lock(s->mutex);
          if (s->seek_seq == seek_seq) {
            s->has_seek_override = false;
          }
        }];
      ReleaseObj(player);
    }

    if (emit_state) {
      EmitStateChanged(next_state);
    }
    return true;
  }
}

bool AudioPlayer::Impl::Seek(double position_seconds) {
  @autoreleasepool {
    AVPlayer* player = nil;
    double clamped = position_seconds;
    bool emit_state = false;
    uint64_t seek_seq = 0;

    {
      std::lock_guard<std::mutex> lock(platform->state->mutex);
      auto& s = *platform->state;
      if (s.state == AudioPlayerState::Idle || s.state == AudioPlayerState::Error) {
        return false;
      }
      if (s.state == AudioPlayerState::Loading) {
        s.has_pending_seek = true;
        s.pending_seek_seconds = position_seconds;
        return true;
      }
      clamped = audio_player_internal::ClampSeekPosition(position_seconds, s.duration);
      s.has_seek_override = true;
      s.seek_override_seconds = clamped;
      seek_seq = ++s.seek_seq;
      if (s.state == AudioPlayerState::Completed) {
        s.TransitionLocked(AudioPlayerState::Paused, emit_state);
      }
      player = RetainObj(s.player);
    }

    if (player) {
      std::weak_ptr<AppleAudioPlayerState> weak_state = platform->state;
      CMTime target = CMTimeMakeWithSeconds(clamped, 600);
      [player seekToTime:target
          toleranceBefore:kCMTimeZero
           toleranceAfter:kCMTimeZero
        completionHandler:^(BOOL) {
          auto s = weak_state.lock();
          if (!s) {
            return;
          }
          std::lock_guard<std::mutex> lock(s->mutex);
          if (s->seek_seq == seek_seq) {
            s->has_seek_override = false;
          }
        }];
      ReleaseObj(player);
    }

    if (emit_state) {
      EmitStateChanged(AudioPlayerState::Paused);
    }
    return true;
  }
}

void AudioPlayer::Impl::SetVolume(double volume) {
  @autoreleasepool {
    AVPlayer* player = nil;
    {
      std::lock_guard<std::mutex> lock(platform->state->mutex);
      platform->state->volume = volume;
      player = RetainObj(platform->state->player);
    }
    if (player) {
      player.volume = static_cast<float>(volume);
      ReleaseObj(player);
    }
  }
}

double AudioPlayer::Impl::GetVolume() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->volume;
}

bool AudioPlayer::Impl::SetPlaybackRate(double rate) {
  @autoreleasepool {
    AVPlayer* player = nil;
    bool playing = false;
    {
      std::lock_guard<std::mutex> lock(platform->state->mutex);
      platform->state->playback_rate = rate;
      playing = (platform->state->state == AudioPlayerState::Playing);
      player = RetainObj(platform->state->player);
    }
    if (player) {
      ApplyDefaultRate(player, static_cast<float>(rate));
      if (playing) {
        player.rate = static_cast<float>(rate);
      }
      ReleaseObj(player);
    }
    return true;
  }
}

double AudioPlayer::Impl::GetPlaybackRate() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->playback_rate;
}

void AudioPlayer::Impl::SetLooping(bool is_looping) {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  platform->state->is_looping = is_looping;
}

bool AudioPlayer::Impl::IsLooping() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->is_looping;
}

double AudioPlayer::Impl::GetDuration() const {
  @autoreleasepool {
    AVPlayerItem* item = nil;
    double cached = 0.0;
    {
      std::lock_guard<std::mutex> lock(platform->state->mutex);
      cached = platform->state->duration;
      if (cached > 0.0) {
        return cached;
      }
      item = RetainObj(platform->state->observed_item);
    }
    if (item) {
      double dur = SafeCMTimeSeconds(item.duration);
      if (dur <= 0.0 && item.asset) {
        dur = SafeCMTimeSeconds(item.asset.duration);
      }
      ReleaseObj(item);
      if (dur > 0.0) {
        std::lock_guard<std::mutex> lock(platform->state->mutex);
        if (platform->state->observed_item) {
          platform->state->duration = dur;
        }
        return dur;
      }
    }
    return 0.0;
  }
}

double AudioPlayer::Impl::GetPosition() const {
  @autoreleasepool {
    AVPlayer* player = nil;
    double duration = 0.0;
    {
      std::lock_guard<std::mutex> lock(platform->state->mutex);
      const auto& s = *platform->state;
      if (s.state == AudioPlayerState::Idle || s.state == AudioPlayerState::Error) {
        return 0.0;
      }
      if (s.state == AudioPlayerState::Loading) {
        return s.has_pending_seek ? s.pending_seek_seconds : 0.0;
      }
      if (s.has_seek_override) {
        return s.seek_override_seconds;
      }
      if (s.state == AudioPlayerState::Completed) {
        return s.duration;
      }
      duration = s.duration;
      player = RetainObj(s.player);
    }
    if (!player) {
      return 0.0;
    }
    double pos = SafeCMTimeSeconds([player currentTime]);
    ReleaseObj(player);
    if (duration > 0.0 && pos > duration) {
      pos = duration;
    }
    return pos;
  }
}

AudioPlayerState AudioPlayer::Impl::GetState() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->state;
}

}  // namespace nativeapi
