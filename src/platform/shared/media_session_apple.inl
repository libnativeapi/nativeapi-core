// Shared Apple (macOS + iOS) implementation of MediaSession using MediaPlayer.framework.
// ARC and MRC safe. Included by media_session_macos.mm and media_session_ios.mm.

#import <Foundation/Foundation.h>
#import <MediaPlayer/MediaPlayer.h>
#import <TargetConditionals.h>

#if TARGET_OS_IPHONE
#import <UIKit/UIKit.h>
#else
#import <AppKit/AppKit.h>
#endif

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>

#include "../../image.h"
#include "../../media_session_impl.h"

namespace nativeapi {
namespace {

inline void* RetainObjc(id obj) {
  if (!obj)
    return nullptr;
#if __has_feature(objc_arc)
  return (__bridge_retained void*)obj;
#else
  return (void*)[obj retain];
#endif
}

inline void ReleaseObjc(void* ptr) {
  if (!ptr)
    return;
#if __has_feature(objc_arc)
  id obj = (__bridge_transfer id)ptr;
  (void)obj;
#else
  [(id)ptr release];
#endif
}

void RunOnAppleMain(std::function<void()> fn) {
  if ([NSThread isMainThread]) {
    @autoreleasepool {
      fn();
    }
    return;
  }
  auto box = std::make_shared<std::function<void()>>(std::move(fn));
  dispatch_async(dispatch_get_main_queue(), ^{
    @autoreleasepool {
      (*box)();
    }
  });
}

NSString* ToNSString(const std::string& value) {
  return [NSString stringWithUTF8String:value.c_str()];
}

#if TARGET_OS_IPHONE
MPMediaItemArtwork* MakeMediaArtwork(const std::shared_ptr<Image>& artwork) {
  if (!artwork)
    return nil;
  UIImage* src = (__bridge UIImage*)artwork->GetNativeObject();
  if (!src)
    return nil;
  CGSize bounds = src.size;
  if (bounds.width <= 0 || bounds.height <= 0) {
    const Size s = artwork->GetSize();
    bounds = CGSizeMake(s.width > 0 ? s.width : 1.0, s.height > 0 ? s.height : 1.0);
  }
  if (@available(iOS 10.0, *)) {
    MPMediaItemArtwork* mp_artwork =
        [[MPMediaItemArtwork alloc] initWithBoundsSize:bounds
                                        requestHandler:^UIImage* _Nonnull(CGSize /*size*/) {
                                          return src;
                                        }];
#if !__has_feature(objc_arc)
    return [mp_artwork autorelease];
#else
    return mp_artwork;
#endif
  }
  return nil;
}
#else
MPMediaItemArtwork* MakeMediaArtwork(const std::shared_ptr<Image>& artwork) {
  if (!artwork)
    return nil;
  NSImage* src = (__bridge NSImage*)artwork->GetNativeObject();
  if (!src)
    return nil;
  NSSize bounds = src.size;
  if (bounds.width <= 0 || bounds.height <= 0) {
    const Size s = artwork->GetSize();
    bounds = NSMakeSize(s.width > 0 ? s.width : 1.0, s.height > 0 ? s.height : 1.0);
  }
  if (@available(macOS 10.13.2, *)) {
    NSImage* img_copy = [src copy];
    if (!img_copy)
      return nil;
#if !__has_feature(objc_arc)
    [img_copy autorelease];
#endif
    MPMediaItemArtwork* mp_artwork =
        [[MPMediaItemArtwork alloc] initWithBoundsSize:bounds
                                        requestHandler:^NSImage* _Nonnull(CGSize /*size*/) {
                                          return img_copy;
                                        }];
#if !__has_feature(objc_arc)
    return [mp_artwork autorelease];
#else
    return mp_artwork;
#endif
  }
  return nil;
}
#endif

struct CommandTokens {
  void* play = nullptr;
  void* pause = nullptr;
  void* toggle = nullptr;
  void* stop = nullptr;
  void* next = nullptr;
  void* previous = nullptr;
  void* skip_forward = nullptr;
  void* seek_forward = nullptr;
  void* skip_backward = nullptr;
  void* seek_backward = nullptr;
  void* change_position = nullptr;
};

struct AppleMediaState {
  std::mutex mutex;
  std::atomic<bool> alive{true};

  NowPlayingMetadata metadata;
  MediaPlaybackState playback_state = MediaPlaybackState::None;
  uint32_t enabled_commands = 0;
  bool active = false;
  bool listening = false;
  CommandTokens tokens;
};

bool CommandEnabledInMask(uint32_t mask, MediaRemoteCommand cmd) {
  return (mask & media_session_internal::CommandMaskBit(cmd)) != 0;
}

void SyncCommand(MPRemoteCommand* command,
                 void*& token_slot,
                 bool should_enable,
                 const std::shared_ptr<AppleMediaState>& state,
                 MediaRemoteCommand cmd_kind) {
  if (!command)
    return;
  if (should_enable) {
    if (!token_slot) {
      std::weak_ptr<AppleMediaState> weak_state = state;
      id token = [command
          addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent* event) {
            auto locked = weak_state.lock();
            if (!locked || !locked->alive.load(std::memory_order_acquire))
              return MPRemoteCommandHandlerStatusCommandFailed;

            double seek_seconds = 0.0;
            if (cmd_kind == MediaRemoteCommand::SeekTo) {
              if ([event isKindOfClass:[MPChangePlaybackPositionCommandEvent class]]) {
                MPChangePlaybackPositionCommandEvent* pos_event =
                    (MPChangePlaybackPositionCommandEvent*)event;
                seek_seconds = pos_event.positionTime;
              }
            } else if (cmd_kind == MediaRemoteCommand::SeekForward ||
                       cmd_kind == MediaRemoteCommand::SeekBackward) {
              if ([event isKindOfClass:[MPSkipIntervalCommandEvent class]]) {
                MPSkipIntervalCommandEvent* skip_event = (MPSkipIntervalCommandEvent*)event;
                seek_seconds = skip_event.interval;
              } else if ([event isKindOfClass:[MPSeekCommandEvent class]]) {
                MPSeekCommandEvent* seek_event = (MPSeekCommandEvent*)event;
                if (seek_event.type != MPSeekCommandEventTypeBeginSeeking) {
                  return MPRemoteCommandHandlerStatusSuccess;
                }
              }
            }

            media_session_internal::EmitRemoteCommand(cmd_kind, seek_seconds);
            return MPRemoteCommandHandlerStatusSuccess;
          }];
      token_slot = RetainObjc(token);
    }
    command.enabled = YES;
  } else {
    command.enabled = NO;
    if (token_slot) {
      [command removeTarget:(__bridge id)token_slot];
      ReleaseObjc(token_slot);
      token_slot = nullptr;
    }
  }
}

void ApplyNowPlayingOnMain(const std::shared_ptr<AppleMediaState>& state) {
  if (!state || !state->alive.load(std::memory_order_acquire))
    return;

  NowPlayingMetadata metadata;
  MediaPlaybackState playback_state = MediaPlaybackState::None;
  bool active = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    metadata = state->metadata;
    playback_state = state->playback_state;
    active = state->active;
  }

  if (@available(macOS 10.12.2, iOS 10.0, *)) {
    MPNowPlayingInfoCenter* center = [MPNowPlayingInfoCenter defaultCenter];
    if (!center)
      return;

    if (!active) {
      center.nowPlayingInfo = nil;
      if (@available(macOS 10.12.2, iOS 13.0, *)) {
        center.playbackState = MPNowPlayingPlaybackStateUnknown;
      }
      return;
    }

    NSMutableDictionary<NSString*, id>* info = [NSMutableDictionary dictionary];
    if (!metadata.title.empty()) {
      info[MPMediaItemPropertyTitle] = ToNSString(metadata.title);
    }
    if (!metadata.artist.empty()) {
      info[MPMediaItemPropertyArtist] = ToNSString(metadata.artist);
    }
    if (!metadata.album.empty()) {
      info[MPMediaItemPropertyAlbumTitle] = ToNSString(metadata.album);
    }
    if (metadata.duration_seconds > 0.0) {
      info[MPMediaItemPropertyPlaybackDuration] = @(metadata.duration_seconds);
    }
    info[MPNowPlayingInfoPropertyElapsedPlaybackTime] = @(metadata.elapsed_seconds);
    info[MPNowPlayingInfoPropertyPlaybackRate] =
        @(media_session_internal::EffectivePlaybackRate(playback_state, metadata.playback_rate));
    info[MPNowPlayingInfoPropertyDefaultPlaybackRate] =
        @(metadata.playback_rate > 0.0 ? metadata.playback_rate : 1.0);

    MPMediaItemArtwork* mp_artwork = MakeMediaArtwork(metadata.artwork);
    if (mp_artwork) {
      info[MPMediaItemPropertyArtwork] = mp_artwork;
    }

    center.nowPlayingInfo = info;

    if (@available(macOS 10.12.2, iOS 13.0, *)) {
      switch (playback_state) {
        case MediaPlaybackState::Playing:
          center.playbackState = MPNowPlayingPlaybackStatePlaying;
          break;
        case MediaPlaybackState::Paused:
        case MediaPlaybackState::Buffering:
          center.playbackState = MPNowPlayingPlaybackStatePaused;
          break;
        case MediaPlaybackState::Stopped:
          center.playbackState = MPNowPlayingPlaybackStateStopped;
          break;
        case MediaPlaybackState::None:
        default:
          center.playbackState = MPNowPlayingPlaybackStateUnknown;
          break;
      }
    }
  }
}

void ApplyCommandsOnMain(const std::shared_ptr<AppleMediaState>& state, bool force_clear = false) {
  if (!state)
    return;

  uint32_t mask = 0;
  bool active = false;
  if (!force_clear && state->alive.load(std::memory_order_acquire)) {
    std::lock_guard<std::mutex> lock(state->mutex);
    mask = state->enabled_commands;
    active = state->active;
  }

  if (@available(macOS 10.12.2, iOS 10.0, *)) {
    MPRemoteCommandCenter* center = [MPRemoteCommandCenter sharedCommandCenter];
    if (!center)
      return;

    const bool enable_all = !force_clear && active;
    SyncCommand(center.playCommand, state->tokens.play,
                enable_all && CommandEnabledInMask(mask, MediaRemoteCommand::Play), state,
                MediaRemoteCommand::Play);
    SyncCommand(center.pauseCommand, state->tokens.pause,
                enable_all && CommandEnabledInMask(mask, MediaRemoteCommand::Pause), state,
                MediaRemoteCommand::Pause);
    SyncCommand(center.togglePlayPauseCommand, state->tokens.toggle,
                enable_all && CommandEnabledInMask(mask, MediaRemoteCommand::TogglePlayPause),
                state, MediaRemoteCommand::TogglePlayPause);
    SyncCommand(center.stopCommand, state->tokens.stop,
                enable_all && CommandEnabledInMask(mask, MediaRemoteCommand::Stop), state,
                MediaRemoteCommand::Stop);
    SyncCommand(center.nextTrackCommand, state->tokens.next,
                enable_all && CommandEnabledInMask(mask, MediaRemoteCommand::NextTrack), state,
                MediaRemoteCommand::NextTrack);
    SyncCommand(center.previousTrackCommand, state->tokens.previous,
                enable_all && CommandEnabledInMask(mask, MediaRemoteCommand::PreviousTrack), state,
                MediaRemoteCommand::PreviousTrack);

    const bool seek_fwd = enable_all && CommandEnabledInMask(mask, MediaRemoteCommand::SeekForward);
    if (seek_fwd && center.skipForwardCommand.preferredIntervals.count == 0) {
      center.skipForwardCommand.preferredIntervals = @[ @15 ];
    }
    SyncCommand(center.skipForwardCommand, state->tokens.skip_forward, seek_fwd, state,
                MediaRemoteCommand::SeekForward);
    SyncCommand(center.seekForwardCommand, state->tokens.seek_forward, seek_fwd, state,
                MediaRemoteCommand::SeekForward);

    const bool seek_bwd =
        enable_all && CommandEnabledInMask(mask, MediaRemoteCommand::SeekBackward);
    if (seek_bwd && center.skipBackwardCommand.preferredIntervals.count == 0) {
      center.skipBackwardCommand.preferredIntervals = @[ @15 ];
    }
    SyncCommand(center.skipBackwardCommand, state->tokens.skip_backward, seek_bwd, state,
                MediaRemoteCommand::SeekBackward);
    SyncCommand(center.seekBackwardCommand, state->tokens.seek_backward, seek_bwd, state,
                MediaRemoteCommand::SeekBackward);

    SyncCommand(center.changePlaybackPositionCommand, state->tokens.change_position,
                enable_all && CommandEnabledInMask(mask, MediaRemoteCommand::SeekTo), state,
                MediaRemoteCommand::SeekTo);
  }
}

}  // namespace

struct MediaSession::Impl::Platform {
  std::shared_ptr<AppleMediaState> state = std::make_shared<AppleMediaState>();
};

bool MediaSession::IsSupported() {
#if TARGET_OS_IPHONE
  return true;
#else
  if (@available(macOS 10.12.2, *)) {
    return true;
  }
  return false;
#endif
}

MediaSession::Impl::Impl(MediaSession* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

MediaSession::Impl::~Impl() {
  if (!platform || !platform->state)
    return;
  auto state = platform->state;
  state->alive.store(false, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->active = false;
    state->listening = false;
  }
  RunOnAppleMain([state]() {
    ApplyCommandsOnMain(state, /*force_clear=*/true);
    if (@available(macOS 10.12.2, iOS 10.0, *)) {
      MPNowPlayingInfoCenter* center = [MPNowPlayingInfoCenter defaultCenter];
      if (center) {
        center.nowPlayingInfo = nil;
        if (@available(macOS 10.12.2, iOS 13.0, *)) {
          center.playbackState = MPNowPlayingPlaybackStateUnknown;
        }
      }
    }
  });
}

void MediaSession::Impl::SetMetadata(const NowPlayingMetadata& metadata) {
  auto state = platform->state;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->metadata = metadata;
  }
  RunOnAppleMain([state]() { ApplyNowPlayingOnMain(state); });
}

void MediaSession::Impl::SetPlaybackState(MediaPlaybackState playback_state) {
  auto state = platform->state;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->playback_state = playback_state;
  }
  RunOnAppleMain([state]() { ApplyNowPlayingOnMain(state); });
}

MediaPlaybackState MediaSession::Impl::GetPlaybackState() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->playback_state;
}

void MediaSession::Impl::SetCommandEnabled(MediaRemoteCommand command, bool is_enabled) {
  const uint32_t bit = media_session_internal::CommandMaskBit(command);
  if (!bit)
    return;
  auto state = platform->state;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (is_enabled) {
      state->enabled_commands |= bit;
    } else {
      state->enabled_commands &= ~bit;
    }
  }
  RunOnAppleMain([state]() { ApplyCommandsOnMain(state); });
}

bool MediaSession::Impl::IsCommandEnabled(MediaRemoteCommand command) const {
  const uint32_t bit = media_session_internal::CommandMaskBit(command);
  if (!bit)
    return false;
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return (platform->state->enabled_commands & bit) != 0;
}

bool MediaSession::Impl::SetActive(bool is_active) {
  if (!MediaSession::IsSupported())
    return false;
  auto state = platform->state;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->active = is_active;
  }
  RunOnAppleMain([state]() {
    ApplyCommandsOnMain(state);
    ApplyNowPlayingOnMain(state);
  });
  return true;
}

bool MediaSession::Impl::IsActive() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->active;
}

void MediaSession::Impl::Clear() {
  auto state = platform->state;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->metadata = NowPlayingMetadata{};
    state->playback_state = MediaPlaybackState::None;
    state->active = false;
  }
  RunOnAppleMain([state]() {
    ApplyCommandsOnMain(state, /*force_clear=*/true);
    ApplyNowPlayingOnMain(state);
  });
}

void MediaSession::Impl::StartListening() {
  auto state = platform->state;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->listening = true;
  }
  RunOnAppleMain([state]() { ApplyCommandsOnMain(state); });
}

void MediaSession::Impl::StopListening() {
  auto state = platform->state;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->listening = false;
  }
}

}  // namespace nativeapi
