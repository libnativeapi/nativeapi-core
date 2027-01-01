#pragma once

#include <memory>
#include <string>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

class Image;

/**
 * @brief Playback state advertised to system media controls (lock screen, Dynamic Island,
 *        Live Window, notification shade, and desktop media applets).
 */
enum class MediaPlaybackState {
  /** No active playback session or state has been cleared. */
  None,
  /** Playback is stopped. */
  Stopped,
  /** Playback is paused at the current position. */
  Paused,
  /** Media is actively playing. */
  Playing,
  /** Media is loading or buffering before resuming playback. */
  Buffering
};

/**
 * @brief Remote media control commands triggered by lock screen controls, headsets,
 *        car stereos, or desktop media controllers.
 */
enum class MediaRemoteCommand {
  /** Sentinel / unknown command. */
  None,
  /** Start or resume playback. */
  Play,
  /** Pause playback. */
  Pause,
  /** Toggle between playing and paused states (e.g., single-click headset button). */
  TogglePlayPause,
  /** Stop playback. */
  Stop,
  /** Skip to the next track. */
  NextTrack,
  /** Return to the previous track. */
  PreviousTrack,
  /** Skip or scrub forward. */
  SeekForward,
  /** Skip or scrub backward. */
  SeekBackward,
  /** Seek to an absolute playback position in seconds. */
  SeekTo
};

/**
 * @brief Metadata describing the currently playing media item.
 */
struct NowPlayingMetadata {
  /** Track or episode title. */
  std::string title;
  /** Performing artist, author, or podcast host. */
  std::string artist;
  /** Album, series, or collection title. */
  std::string album;
  /** Total media duration in seconds (0.0 when unknown or live stream). */
  double duration_seconds = 0.0;
  /** Current elapsed playback position in seconds. */
  double elapsed_seconds = 0.0;
  /** Current playback speed multiplier (1.0 for normal speed). */
  double playback_rate = 1.0;
  /** Optional cover artwork image, or nullptr when absent. */
  std::shared_ptr<Image> artwork;
};

/**
 * @brief Base class for all media session events.
 */
class MediaSessionEvent : public Event {
 public:
  std::string GetTypeName() const override { return "MediaSessionEvent"; }
};

/**
 * @brief Emitted when the user triggers a remote media control command from the lock screen,
 *        notification card, Dynamic Island, headset, car stereo, or desktop media applet.
 */
class MediaRemoteCommandEvent : public MediaSessionEvent {
 public:
  /**
   * @brief Constructs a remote media command event.
   * @param command The remote command that was triggered.
   * @param seek_position_seconds Target position in seconds for MediaRemoteCommand::SeekTo
   *        (or skip interval in seconds when provided for seek commands); 0.0 otherwise.
   */
  explicit MediaRemoteCommandEvent(MediaRemoteCommand command, double seek_position_seconds = 0.0)
      : command_(command), seek_position_seconds_(seek_position_seconds) {}

  /** @brief Gets the triggered remote media command. */
  MediaRemoteCommand GetCommand() const { return command_; }

  /**
   * @brief Gets the requested seek position in seconds (used by MediaRemoteCommand::SeekTo).
   */
  double GetSeekPositionSeconds() const { return seek_position_seconds_; }

  std::string GetTypeName() const override { return "MediaRemoteCommandEvent"; }

 private:
  MediaRemoteCommand command_;
  double seek_position_seconds_;
};

/**
 * @brief Publishes now-playing metadata and playback state to system media controls and receives
 *        remote transport commands from lock screens, headsets, and desktop media applets.
 *
 * MediaSession wraps platform media control centers:
 * - iOS / macOS: `MediaPlayer.framework` (`MPNowPlayingInfoCenter` + `MPRemoteCommandCenter`).
 * - Android: Framework `android.media.session.MediaSession`, `MediaMetadata`, `PlaybackState`,
 *   and a `Notification.MediaStyle` notification card bound to the session token.
 * - OpenHarmony: `@ohos.multimedia.avsession` (`AVSession`) with automatic
 *   `backgroundTaskManager.startBackgroundRunning(AUDIO_PLAYBACK)` coordination while active
 *   and playing when `ohos.permission.KEEP_BACKGROUND_RUNNING` is declared.
 * - Windows: WinRT `SystemMediaTransportControls` (SMTC).
 * - Linux: MPRIS2 (`org.mpris.MediaPlayer2` / `org.mpris.MediaPlayer2.Player`) over GIO D-Bus.
 *
 * Events are delivered asynchronously on the host UI thread.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - MediaPlayer.framework MPNowPlayingInfoCenter & MPRemoteCommandCenter
 * - Windows: ✅ Fully supported - WinRT SystemMediaTransportControls (SMTC)
 * - Linux: ✅ Fully supported - MPRIS2 D-Bus interface (requires active session D-Bus)
 * - Android: ✅ Fully supported - Requires android_runtime initialization; framework MediaSession &
 *   Notification.MediaStyle card
 * - iOS: ✅ Fully supported - MediaPlayer.framework MPNowPlayingInfoCenter & MPRemoteCommandCenter
 * - OpenHarmony: ✅ Fully supported - Requires N-API UI host & Ability context; AVSession with
 *   optional background AUDIO_PLAYBACK continuous task
 *
 * @code
 * auto& session = MediaSession::GetInstance();
 * session.AddListener<MediaRemoteCommandEvent>(
 *     [](const MediaRemoteCommandEvent& event) {
 *       if (event.GetCommand() == MediaRemoteCommand::SeekTo) {
 *         double pos = event.GetSeekPositionSeconds();
 *         (void)pos;
 *       }
 *     });
 * session.SetCommandEnabled(MediaRemoteCommand::Play, true);
 * session.SetCommandEnabled(MediaRemoteCommand::Pause, true);
 * session.SetCommandEnabled(MediaRemoteCommand::NextTrack, true);
 * session.SetCommandEnabled(MediaRemoteCommand::SeekTo, true);
 *
 * NowPlayingMetadata meta;
 * meta.title = "Nocturne";
 * meta.artist = "Chopin";
 * meta.duration_seconds = 270.0;
 * session.SetMetadata(meta);
 * session.SetPlaybackState(MediaPlaybackState::Playing);
 * session.SetActive(true);
 * @endcode
 */
class MediaSession : public EventEmitter<MediaSessionEvent> {
 public:
  /** @brief Gets the process-wide media session singleton; callers do not own it. */
  static MediaSession& GetInstance();

  /** @brief Checks if media session integration is supported on the current platform/runtime. */
  static bool IsSupported();

  ~MediaSession() override;
  MediaSession(const MediaSession&) = delete;
  MediaSession& operator=(const MediaSession&) = delete;
  MediaSession(MediaSession&&) = delete;
  MediaSession& operator=(MediaSession&&) = delete;

  /**
   * @brief Publishes the currently playing track metadata and cover artwork.
   *
   * Negative or non-finite numeric fields are clamped to 0.0. Passing a null artwork pointer
   * clears any previously published artwork.
   *
   * @param metadata Now-playing metadata snapshot to display in system media controls.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Updates MPNowPlayingInfoCenter.nowPlayingInfo
   * - Windows: ✅ Fully supported - Updates SMTC DisplayUpdater music properties, thumbnail, and
   *   timeline
   * - Linux: ✅ Fully supported - Updates MPRIS2 Metadata and Position properties
   * - Android: ✅ Fully supported - Updates MediaSession MediaMetadata, PlaybackState position,
   *   and Notification.MediaStyle card
   * - iOS: ✅ Fully supported - Updates MPNowPlayingInfoCenter.nowPlayingInfo
   * - OpenHarmony: ✅ Fully supported - Calls AVSession.setAVMetadata with title, artist, album,
   *   duration, and PixelMap mediaImage
   */
  void SetMetadata(const NowPlayingMetadata& metadata);

  /**
   * @brief Sets the current playback state advertised to system media controls.
   *
   * @param state New playback state.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Updates MPNowPlayingInfoCenter playbackState and effective rate
   * - Windows: ✅ Fully supported - Updates SMTC PlaybackStatus
   * - Linux: ✅ Fully supported - Updates MPRIS2 PlaybackStatus property
   * - Android: ✅ Fully supported - Updates PlaybackState and Notification.MediaStyle ongoing flag
   * - iOS: ✅ Fully supported - Updates MPNowPlayingInfoCenter playbackState and effective rate
   * - OpenHarmony: ✅ Fully supported - Calls AVSession.setAVPlaybackState and manages optional
   *   AUDIO_PLAYBACK continuous background task while active and Playing
   */
  void SetPlaybackState(MediaPlaybackState state);

  /**
   * @brief Gets the last configured playback state.
   * @see SetPlaybackState() for platform availability.
   */
  MediaPlaybackState GetPlaybackState() const;

  /**
   * @brief Enables or disables a specific remote media command.
   *
   * Disabled commands are hidden or greyed out in system media control surfaces. Passing
   * MediaRemoteCommand::None is ignored.
   *
   * @param command Remote command to configure.
   * @param is_enabled true to accept and advertise the command; false to disable it.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Toggles the matching MPRemoteCommand.enabled flag and handler
   * - Windows: ✅ Fully supported - Toggles SMTC Is*Enabled flags and seek handler
   * - Linux: ✅ Fully supported - Updates MPRIS2 CanPlay/CanPause/CanGoNext/CanGoPrevious/CanSeek
   * - Android: ✅ Fully supported - Updates PlaybackState supported actions mask and notification
   *   buttons
   * - iOS: ✅ Fully supported - Toggles the matching MPRemoteCommand.enabled flag and handler
   * - OpenHarmony: ✅ Fully supported - Dynamically registers or unregisters AVSession on/off
   *   command listeners
   */
  void SetCommandEnabled(MediaRemoteCommand command, bool is_enabled);

  /**
   * @brief Checks if a specific remote media command is currently enabled.
   * @param command Remote command to query.
   * @return true if @p command is enabled; false if disabled, unsupported, or None.
   * @see SetCommandEnabled() for platform availability.
   */
  bool IsCommandEnabled(MediaRemoteCommand command) const;

  /**
   * @brief Activates or deactivates the system media session.
   *
   * @param is_active true to publish the session to system controls; false to deactivate and hide
   *        it.
   * @return true if the activation state was applied; false on unsupported platforms or when the
   *         platform media service fails to activate the session (for example, no D-Bus session
   *         bus on Linux or uninitialized mobile host runtime).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Publishes or withdraws now-playing info and command handlers
   * - Windows: ✅ Fully supported - Toggles SMTC IsEnabled
   * - Linux: ✅ Fully supported - Registers or unregisters the MPRIS2 D-Bus service name/object
   * - Android: ✅ Fully supported - Calls MediaSession.setActive and posts/cancels media
   *   notification
   * - iOS: ✅ Fully supported - Publishes or withdraws now-playing info and command handlers
   * - OpenHarmony: ✅ Fully supported - Calls AVSession.activate/deactivate and coordinates
   *   optional AUDIO_PLAYBACK background task
   */
  bool SetActive(bool is_active);

  /**
   * @brief Checks if the media session is currently active.
   * @see SetActive() for platform availability.
   */
  bool IsActive() const;

  /**
   * @brief Clears published metadata, resets playback state to MediaPlaybackState::None,
   *        deactivates the session, and dismisses system media cards.
   */
  void Clear();

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  MediaSession();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
