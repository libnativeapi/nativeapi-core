#pragma once

// Internal platform seam for AudioPlayer; not part of API_HEADERS or the C ABI.
#include "audio_player.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <memory>
#include <string>

namespace nativeapi {

namespace audio_player_internal {

struct EventSink {
  std::function<void(AudioPlayerState)> emit_state;
  std::function<void()> emit_completed;
  std::function<void(const std::string&)> emit_failed;

  void Reset() {
    emit_state = {};
    emit_completed = {};
    emit_failed = {};
  }
};

}  // namespace audio_player_internal

class AudioPlayer::Impl {
 public:
  explicit Impl(AudioPlayer* owner);
  ~Impl();

  bool SetSourceFile(const std::string& file_path);
  bool SetSourceUrl(const std::string& url);
  bool Play();
  bool Pause();
  bool Stop();
  bool Seek(double position_seconds);

  void SetVolume(double volume);
  double GetVolume() const;
  bool SetPlaybackRate(double rate);
  double GetPlaybackRate() const;
  void SetLooping(bool is_looping);
  bool IsLooping() const;

  double GetDuration() const;
  double GetPosition() const;
  AudioPlayerState GetState() const;

  void EmitStateChanged(AudioPlayerState state);
  void EmitCompleted();
  void EmitFailed(const std::string& message);
  audio_player_internal::EventSink MakeEventSink();

  AudioPlayer* owner = nullptr;
  struct Platform;
  std::unique_ptr<Platform> platform;
};

namespace audio_player_internal {

inline constexpr double kMinVolume = 0.0;
inline constexpr double kMaxVolume = 1.0;
inline constexpr double kMinPlaybackRate = 0.5;
inline constexpr double kMaxPlaybackRate = 2.0;

inline bool IsValidVolume(double volume) {
  return std::isfinite(volume);
}

inline double ClampVolume(double volume) {
  if (!std::isfinite(volume)) {
    return kMaxVolume;
  }
  return std::clamp(volume, kMinVolume, kMaxVolume);
}

inline bool IsValidPlaybackRate(double rate) {
  return std::isfinite(rate) && rate >= kMinPlaybackRate && rate <= kMaxPlaybackRate;
}

inline bool IsValidSeekPosition(double position_seconds) {
  return std::isfinite(position_seconds) && position_seconds >= 0.0;
}

inline double ClampSeekPosition(double position_seconds, double duration_seconds) {
  if (!std::isfinite(position_seconds) || position_seconds < 0.0) {
    return 0.0;
  }
  if (std::isfinite(duration_seconds) && duration_seconds > 0.0 &&
      position_seconds > duration_seconds) {
    return duration_seconds;
  }
  return position_seconds;
}

inline bool HasUrlScheme(const std::string& value) {
  const std::size_t pos = value.find("://");
  if (pos == std::string::npos || pos == 0) {
    return false;
  }
  for (std::size_t i = 0; i < pos; ++i) {
    const unsigned char ch = static_cast<unsigned char>(value[i]);
    const bool valid =
        std::isalnum(ch) || ch == '+' || ch == '-' || ch == '.';
    if (!valid) {
      return false;
    }
    if (i == 0 && !std::isalpha(ch)) {
      return false;
    }
  }
  return pos + 3 < value.size();
}

inline bool IsValidStreamingUrl(const std::string& url) {
  if (!HasUrlScheme(url)) {
    return false;
  }
  for (unsigned char ch : url) {
    if (std::isspace(ch) || ch < 0x20) {
      return false;
    }
  }
  return true;
}

inline bool StartsWithCaseInsensitive(const std::string& text, const char* prefix) {
  std::size_t i = 0;
  while (prefix[i] != '\0') {
    if (i >= text.size()) {
      return false;
    }
    if (std::tolower(static_cast<unsigned char>(text[i])) !=
        std::tolower(static_cast<unsigned char>(prefix[i]))) {
      return false;
    }
    ++i;
  }
  return true;
}

// Maps continuous rate in [0.5, 2.0] to the nearest OHOS media.PlaybackSpeed preset name.
inline const char* NearestOhosPlaybackSpeedName(double rate) {
  struct Preset {
    double value;
    const char* name;
  };
  static constexpr Preset kPresets[] = {
      {0.50, "SPEED_FORWARD_0_50_X"},
      {0.75, "SPEED_FORWARD_0_75_X"},
      {1.00, "SPEED_FORWARD_1_00_X"},
      {1.25, "SPEED_FORWARD_1_25_X"},
      {1.50, "SPEED_FORWARD_1_50_X"},
      {1.75, "SPEED_FORWARD_1_75_X"},
      {2.00, "SPEED_FORWARD_2_00_X"},
  };
  const Preset* best = &kPresets[2];  // 1.00x default
  double best_diff = std::fabs(rate - best->value);
  for (const auto& preset : kPresets) {
    const double diff = std::fabs(rate - preset.value);
    if (diff < best_diff) {
      best = &preset;
      best_diff = diff;
    }
  }
  return best->name;
}

}  // namespace audio_player_internal

}  // namespace nativeapi
