#pragma once

#include <memory>
#include <string>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

/**
 * @brief Lifecycle and playback state of an AudioPlayer instance.
 */
enum class AudioPlayerState {
  /** No media source is loaded or playback has been reset. */
  Idle,
  /** Media source metadata or initial stream buffers are loading asynchronously. */
  Loading,
  /** Media source is prepared and ready to start playback. */
  Ready,
  /** Audio is actively playing. */
  Playing,
  /** Playback is paused and can resume from the current position. */
  Paused,
  /** Playback reached the end of the media source (when not looping). */
  Completed,
  /** An unrecoverable source or decoder error occurred. */
  Error
};

/**
 * @brief Base class for all audio player events.
 */
class AudioPlayerEvent : public Event {
 public:
  std::string GetTypeName() const override { return "AudioPlayerEvent"; }
};

/**
 * @brief Emitted when an AudioPlayer transitions to a new lifecycle or playback state.
 */
class AudioPlayerStateChangedEvent : public AudioPlayerEvent {
 public:
  /**
   * @brief Constructs a state change event.
   * @param state The new player state.
   */
  explicit AudioPlayerStateChangedEvent(AudioPlayerState state) : state_(state) {}

  /** @brief Gets the player state after the transition. */
  AudioPlayerState GetState() const { return state_; }

  std::string GetTypeName() const override { return "AudioPlayerStateChangedEvent"; }

 private:
  AudioPlayerState state_;
};

/**
 * @brief Emitted when non-looping playback reaches the end of the current media source.
 */
class AudioPlayerCompletedEvent : public AudioPlayerEvent {
 public:
  std::string GetTypeName() const override { return "AudioPlayerCompletedEvent"; }
};

/**
 * @brief Emitted when asynchronous loading or playback encounters an error.
 */
class AudioPlayerFailedEvent : public AudioPlayerEvent {
 public:
  /**
   * @brief Constructs a failure event.
   * @param message Human-readable error description.
   */
  explicit AudioPlayerFailedEvent(std::string message) : message_(std::move(message)) {}

  /** @brief Gets the human-readable error description. */
  std::string GetMessage() const { return message_; }

  std::string GetTypeName() const override { return "AudioPlayerFailedEvent"; }

 private:
  std::string message_;
};

/**
 * @brief Lightweight multi-instance audio player for local files and streaming URLs.
 *
 * AudioPlayer wraps native platform audio playback engines without requiring a UI view:
 * - macOS / iOS: `AVPlayer` and `AVPlayerItem` with time-domain pitch preservation.
 * - Android: `android.media.MediaPlayer` with asynchronous preparation and `PlaybackParams`.
 * - OpenHarmony: `@ohos.multimedia.media` (`AVPlayer`) via N-API runtime bridge.
 * - Windows: Media Foundation `IMFMediaEngine` (audio-only mode).
 * - Linux: Dynamically loaded GStreamer `playbin` (`libgstreamer-1.0.so.0`).
 *
 * Multiple independent AudioPlayer instances can coexist and play concurrently.
 * Events are delivered asynchronously on the host UI thread.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - AVPlayer / AVPlayerItem (local files and HTTP/HTTPS streams)
 * - Windows: ✅ Fully supported - Media Foundation IMFMediaEngine (local files and HTTP/HTTPS streams)
 * - Linux: ⚠️ Runtime-dependent - Dynamically loads GStreamer 1.0 (`playbin`); IsSupported() is false when absent
 * - Android: ✅ Fully supported - Requires android_runtime initialization; MediaPlayer (`prepareAsync`, API 23+ speed)
 * - iOS: ✅ Fully supported - AVPlayer / AVPlayerItem (local files and HTTP/HTTPS streams)
 * - OpenHarmony: ✅ Fully supported - Requires N-API UI host initialization; `@ohos.multimedia.media` AVPlayer
 *
 * @code
 * auto player = std::make_shared<AudioPlayer>();
 * player->AddListener<AudioPlayerStateChangedEvent>(
 *     [](const AudioPlayerStateChangedEvent& event) {
 *       if (event.GetState() == AudioPlayerState::Ready) {
 *         // Source is prepared and ready to play.
 *       }
 *     });
 * player->AddListener<AudioPlayerCompletedEvent>(
 *     [](const AudioPlayerCompletedEvent&) {
 *       // Playback reached the end of the track.
 *     });
 * if (player->SetSourceFile("/path/to/voice.m4a")) {
 *   player->SetVolume(0.8);
 *   player->SetPlaybackRate(1.5);
 *   player->Play();
 * }
 * @endcode
 */
class AudioPlayer : public EventEmitter<AudioPlayerEvent> {
 public:
  /** @brief Checks if audio playback is supported on the current platform and runtime. */
  static bool IsSupported();

  /** @brief Creates a new independent audio player instance in AudioPlayerState::Idle. */
  AudioPlayer();
  ~AudioPlayer() override;

  AudioPlayer(const AudioPlayer&) = delete;
  AudioPlayer& operator=(const AudioPlayer&) = delete;
  AudioPlayer(AudioPlayer&&) = delete;
  AudioPlayer& operator=(AudioPlayer&&) = delete;

  /**
   * @brief Loads a local audio file asynchronously without blocking the UI thread.
   *
   * Immediately transitions to AudioPlayerState::Loading on success and emits
   * AudioPlayerStateChangedEvent(Ready) once prepared, or AudioPlayerFailedEvent on decode failure.
   *
   * @param file_path Absolute or relative filesystem path (or platform local URI such as `file://`
   *        or Android `content://`).
   * @return true if loading started; false if unsupported, @p file_path is empty, or the file
   *         cannot be accessed.
   */
  bool SetSourceFile(const std::string& file_path);

  /**
   * @brief Loads a remote streaming audio URL asynchronously without blocking the UI thread.
   *
   * Immediately transitions to AudioPlayerState::Loading on success and emits
   * AudioPlayerStateChangedEvent(Ready) once buffered, or AudioPlayerFailedEvent if the stream
   * cannot be opened or decoded.
   *
   * @param url Streaming media URL (for example, `https://example.com/audio.mp3`).
   * @return true if asynchronous loading started; false if unsupported or @p url is empty or
   *         malformed.
   */
  bool SetSourceUrl(const std::string& url);

  /**
   * @brief Starts or resumes audio playback.
   *
   * If called while AudioPlayerState::Loading, playback starts automatically once the source
   * transitions to Ready. If called while AudioPlayerState::Completed, restarts from 0.0 seconds.
   *
   * @return true if playback started, resumed, or was queued during loading; false if unsupported
   *         or no valid media source is loaded.
   */
  bool Play();

  /**
   * @brief Pauses active audio playback while preserving the current playback position.
   * @return true if playback was paused or already paused; false if unsupported or not currently
   *         playing/paused.
   */
  bool Pause();

  /**
   * @brief Stops playback and resets the playback position to 0.0 seconds.
   *
   * A prepared media source remains loaded in AudioPlayerState::Ready so Play() can restart it
   * without calling SetSourceFile() or SetSourceUrl() again. Stopping during Loading cancels
   * pending playback and returns to AudioPlayerState::Idle.
   *
   * @return true if playback or loading was stopped; false if unsupported or already Idle.
   */
  bool Stop();

  /**
   * @brief Seeks to a target playback position in seconds.
   *
   * Values exceeding the known media duration are clamped to the duration. If called while
   * Loading, the seek is applied once the source becomes Ready.
   *
   * @param position_seconds Non-negative target position in seconds.
   * @return true if the seek was accepted; false if unsupported, @p position_seconds is negative
   *         or non-finite, or no media source is loaded.
   */
  bool Seek(double position_seconds);

  /**
   * @brief Sets the output gain for this player instance.
   *
   * Values outside [0.0, 1.0] are clamped; NaN values are ignored.
   *
   * @param volume Output volume in the range 0.0 (muted) to 1.0 (full volume).
   */
  void SetVolume(double volume);

  /**
   * @brief Gets the configured output volume in the range 0.0 to 1.0.
   */
  double GetVolume() const;

  /**
   * @brief Sets the pitch-preserved playback speed multiplier.
   *
   * @param rate Playback speed multiplier in the range 0.5 to 2.0 (1.0 is normal speed).
   * @return true if the playback rate was accepted; false if unsupported or @p rate is outside
   *         [0.5, 2.0] or non-finite.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - AVPlayer rate with AVAudioTimePitchAlgorithmTimeDomain
   * - Windows: ✅ Fully supported - IMFMediaEngine SetDefaultPlaybackRate / SetPlaybackRate
   * - Linux: ⚠️ Best effort - GStreamer seek rate with optional scaletempo audio filter
   * - Android: ⚠️ API 23+ - Uses PlaybackParams.setSpeed(); returns false below API 23
   * - iOS: ✅ Fully supported - AVPlayer rate with AVAudioTimePitchAlgorithmTimeDomain
   * - OpenHarmony: ⚠️ Discrete/continuous - Uses setPlaybackRate when available, else nearest PlaybackSpeed preset
   */
  bool SetPlaybackRate(double rate);

  /**
   * @brief Gets the configured playback speed multiplier in the range 0.5 to 2.0.
   * @see SetPlaybackRate() for platform availability.
   */
  double GetPlaybackRate() const;

  /**
   * @brief Sets whether playback automatically loops when reaching the end of the source.
   * @param is_looping true to repeat indefinitely; false to stop and emit AudioPlayerCompletedEvent.
   */
  void SetLooping(bool is_looping);

  /**
   * @brief Checks if automatic looping is enabled.
   */
  bool IsLooping() const;

  /**
   * @brief Gets the total duration of the loaded media source in seconds.
   * @return Duration in seconds, or 0.0 if no source is loaded or duration is unknown (e.g. live stream).
   */
  double GetDuration() const;

  /**
   * @brief Gets the current playback position in seconds.
   * @return Position in seconds, or 0.0 if no source is loaded.
   */
  double GetPosition() const;

  /**
   * @brief Gets the current lifecycle and playback state of this player.
   */
  AudioPlayerState GetState() const;

  /**
   * @brief Checks if the player is currently in AudioPlayerState::Playing.
   */
  bool IsPlaying() const;

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
