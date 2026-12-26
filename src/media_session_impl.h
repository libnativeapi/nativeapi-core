#pragma once

// Internal platform seam for MediaSession; not part of API_HEADERS or the C ABI.
#include "media_session.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>

namespace nativeapi {

class MediaSession::Impl {
 public:
  explicit Impl(MediaSession* owner);
  ~Impl();

  void SetMetadata(const NowPlayingMetadata& metadata);
  void SetPlaybackState(MediaPlaybackState state);
  MediaPlaybackState GetPlaybackState() const;
  void SetCommandEnabled(MediaRemoteCommand command, bool is_enabled);
  bool IsCommandEnabled(MediaRemoteCommand command) const;
  bool SetActive(bool is_active);
  bool IsActive() const;
  void Clear();
  void StartListening();
  void StopListening();

  void EmitRemoteCommand(MediaRemoteCommand command, double seek_position_seconds = 0.0);

  MediaSession* owner = nullptr;
  struct Platform;
  std::unique_ptr<Platform> platform;
};

namespace media_session_internal {

// Internal dispatch entry point for platform callbacks and portable unit tests.
void EmitRemoteCommand(MediaRemoteCommand command, double seek_position_seconds = 0.0);

constexpr bool IsValidCommand(MediaRemoteCommand command) {
  return command != MediaRemoteCommand::None &&
         static_cast<int>(command) >= static_cast<int>(MediaRemoteCommand::Play) &&
         static_cast<int>(command) <= static_cast<int>(MediaRemoteCommand::SeekTo);
}

constexpr uint32_t CommandMaskBit(MediaRemoteCommand command) {
  return IsValidCommand(command) ? (1u << static_cast<uint32_t>(command)) : 0u;
}

inline double SanitizeNonNegativeSeconds(double seconds) {
  if (!std::isfinite(seconds) || seconds < 0.0) {
    return 0.0;
  }
  return seconds;
}

inline double SanitizePlaybackRate(double rate) {
  if (!std::isfinite(rate) || rate < 0.0) {
    return 0.0;
  }
  return rate;
}

inline NowPlayingMetadata SanitizeMetadata(const NowPlayingMetadata& metadata) {
  NowPlayingMetadata clean = metadata;
  clean.duration_seconds = SanitizeNonNegativeSeconds(metadata.duration_seconds);
  clean.elapsed_seconds = SanitizeNonNegativeSeconds(metadata.elapsed_seconds);
  clean.playback_rate = SanitizePlaybackRate(metadata.playback_rate);
  return clean;
}

inline int64_t SecondsToMilliseconds(double seconds) {
  const double clamped = SanitizeNonNegativeSeconds(seconds);
  return static_cast<int64_t>(std::llround(clamped * 1000.0));
}

inline double MillisecondsToSeconds(int64_t milliseconds) {
  return milliseconds > 0 ? static_cast<double>(milliseconds) / 1000.0 : 0.0;
}

inline int64_t SecondsToMicroseconds(double seconds) {
  const double clamped = SanitizeNonNegativeSeconds(seconds);
  return static_cast<int64_t>(std::llround(clamped * 1000000.0));
}

inline double MicrosecondsToSeconds(int64_t microseconds) {
  return microseconds > 0 ? static_cast<double>(microseconds) / 1000000.0 : 0.0;
}

inline int64_t SecondsToHundredNanoseconds(double seconds) {
  const double clamped = SanitizeNonNegativeSeconds(seconds);
  return static_cast<int64_t>(std::llround(clamped * 10000000.0));
}

inline double HundredNanosecondsToSeconds(int64_t ticks) {
  return ticks > 0 ? static_cast<double>(ticks) / 10000000.0 : 0.0;
}

inline double EffectivePlaybackRate(MediaPlaybackState state, double configured_rate) {
  return state == MediaPlaybackState::Playing ? SanitizePlaybackRate(configured_rate) : 0.0;
}

// Android PlaybackState.STATE_* constants (android.media.session.PlaybackState).
inline int32_t AndroidPlaybackStateCode(MediaPlaybackState state) {
  switch (state) {
    case MediaPlaybackState::None:
      return 0;  // STATE_NONE
    case MediaPlaybackState::Stopped:
      return 1;  // STATE_STOPPED
    case MediaPlaybackState::Paused:
      return 2;  // STATE_PAUSED
    case MediaPlaybackState::Playing:
      return 3;  // STATE_PLAYING
    case MediaPlaybackState::Buffering:
      return 6;  // STATE_BUFFERING
  }
  return 0;
}

// Android PlaybackState.ACTION_* bitmask values.
inline uint64_t AndroidPlaybackActionsMask(uint32_t enabled_commands_mask) {
  uint64_t actions = 0;
  if (enabled_commands_mask & CommandMaskBit(MediaRemoteCommand::Stop))
    actions |= 1ULL << 0;  // ACTION_STOP (1)
  if (enabled_commands_mask & CommandMaskBit(MediaRemoteCommand::Pause))
    actions |= 1ULL << 1;  // ACTION_PAUSE (2)
  if (enabled_commands_mask & CommandMaskBit(MediaRemoteCommand::Play))
    actions |= 1ULL << 2;  // ACTION_PLAY (4)
  if (enabled_commands_mask & CommandMaskBit(MediaRemoteCommand::SeekBackward))
    actions |= 1ULL << 3;  // ACTION_REWIND (8)
  if (enabled_commands_mask & CommandMaskBit(MediaRemoteCommand::PreviousTrack))
    actions |= 1ULL << 4;  // ACTION_SKIP_TO_PREVIOUS (16)
  if (enabled_commands_mask & CommandMaskBit(MediaRemoteCommand::NextTrack))
    actions |= 1ULL << 5;  // ACTION_SKIP_TO_NEXT (32)
  if (enabled_commands_mask & CommandMaskBit(MediaRemoteCommand::SeekForward))
    actions |= 1ULL << 6;  // ACTION_FAST_FORWARD (64)
  if (enabled_commands_mask & CommandMaskBit(MediaRemoteCommand::SeekTo))
    actions |= 1ULL << 8;  // ACTION_SEEK_TO (256)
  if (enabled_commands_mask & CommandMaskBit(MediaRemoteCommand::TogglePlayPause))
    actions |= (1ULL << 9) | (1ULL << 1) | (1ULL << 2);  // ACTION_PLAY_PAUSE (512) + Play/Pause
  return actions;
}

// OpenHarmony @ohos.multimedia.avsession PlaybackState enum values.
inline int32_t OhosPlaybackStateCode(MediaPlaybackState state) {
  switch (state) {
    case MediaPlaybackState::None:
      return 0;  // PLAYBACK_STATE_INITIAL
    case MediaPlaybackState::Playing:
      return 2;  // PLAYBACK_STATE_PLAY
    case MediaPlaybackState::Paused:
      return 3;  // PLAYBACK_STATE_PAUSE
    case MediaPlaybackState::Stopped:
      return 4;  // PLAYBACK_STATE_STOP
    case MediaPlaybackState::Buffering:
      return 6;  // PLAYBACK_STATE_BUFFERING
  }
  return 0;
}

// MPRIS2 PlaybackStatus string values.
inline const char* MprisPlaybackStatus(MediaPlaybackState state) {
  switch (state) {
    case MediaPlaybackState::Playing:
      return "Playing";
    case MediaPlaybackState::Paused:
    case MediaPlaybackState::Buffering:
      return "Paused";
    case MediaPlaybackState::None:
    case MediaPlaybackState::Stopped:
    default:
      return "Stopped";
  }
}

// Builds a valid D-Bus bus-name segment (ASCII alphanumeric and underscore, non-digit start).
inline std::string SanitizeMprisBusSuffix(const std::string& raw) {
  std::string out;
  out.reserve(raw.size());
  for (unsigned char ch : raw) {
    if (std::isalnum(ch) || ch == '_') {
      out.push_back(static_cast<char>(ch));
    } else if (ch == '-' || ch == '.' || ch == ' ') {
      if (!out.empty() && out.back() != '_') {
        out.push_back('_');
      }
    }
  }
  while (!out.empty() && out.back() == '_') {
    out.pop_back();
  }
  if (out.empty()) {
    return "nativeapi";
  }
  if (std::isdigit(static_cast<unsigned char>(out.front()))) {
    out.insert(out.begin(), 'a');
  }
  return out;
}

}  // namespace media_session_internal

}  // namespace nativeapi
