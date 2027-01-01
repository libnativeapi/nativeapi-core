#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

/**
 * @brief Audio session usage category controlling focus coordination and mixing behavior.
 */
enum class AudioSessionCategory {
  /** Mix with other apps and respect the hardware mute switch. */
  Ambient,
  /** Primary media playback; interrupts other non-mixable audio when active. */
  Playback,
  /** Microphone capture only. */
  Record,
  /** Full-duplex voice communication or voice message preview with capture. */
  PlayAndRecord,
  /** Transient navigation or TTS prompt that ducks background music. */
  VoicePrompt
};

/**
 * @brief Active audio output route classification.
 */
enum class AudioRoute {
  /** The active audio output route could not be determined. */
  Unknown,
  /** Built-in phone receiver / earpiece. */
  BuiltInEarpiece,
  /** Built-in device loudspeaker. */
  BuiltInSpeaker,
  /** Wired headphones, headset, or analog line-out jack. */
  WiredHeadset,
  /** Bluetooth audio device (A2DP, HFP/SCO, BLE Audio, or hearing aid). */
  Bluetooth,
  /** USB audio headset, DAC, or accessory. */
  Usb,
  /** External digital or display audio output (HDMI, DisplayPort, AirPlay, CarPlay). */
  External
};

/**
 * @brief Lifecycle phase of an audio session interruption (such as a phone call or alarm).
 */
enum class AudioInterruptionType {
  /** The interruption has ended and audio playback or capture may resume. */
  Ended,
  /** The audio session was interrupted by another system or app audio source. */
  Began
};

/**
 * @brief Reason why the active audio output route changed.
 */
enum class AudioRouteChangeReason {
  /** Reason could not be determined or does not match a specific category. */
  Unknown,
  /** A new audio output device (such as headphones or Bluetooth) became available. */
  NewDeviceAvailable,
  /** The previously active audio output device was disconnected or became unavailable. */
  OldDeviceUnavailable,
  /** The audio session category or mode was reconfigured. */
  CategoryChange,
  /** The output route was explicitly overridden (for example, speakerphone toggle). */
  Override
};

/**
 * @brief Base class for all audio session events.
 */
class AudioSessionEvent : public Event {
 public:
  std::string GetTypeName() const override { return "AudioSessionEvent"; }
};

/**
 * @brief Emitted when the system interrupts or restores the application's audio session.
 */
class AudioSessionInterruptedEvent : public AudioSessionEvent {
 public:
  /**
   * @brief Constructs an interruption event.
   * @param type Whether the interruption began or ended.
   * @param should_resume Hint from the platform indicating whether playback should resume
   *        automatically when @p type is AudioInterruptionType::Ended.
   */
  AudioSessionInterruptedEvent(AudioInterruptionType type, bool should_resume)
      : interruption_type_(type), should_resume_(should_resume) {}

  /** @brief Gets whether the interruption began or ended. */
  AudioInterruptionType GetInterruptionType() const { return interruption_type_; }

  /** @brief Gets whether the platform recommends automatically resuming playback. */
  bool GetShouldResume() const { return should_resume_; }

  std::string GetTypeName() const override { return "AudioSessionInterruptedEvent"; }

 private:
  AudioInterruptionType interruption_type_;
  bool should_resume_;
};

/**
 * @brief Emitted when the active audio output route changes (for example, headset unplugged).
 */
class AudioSessionRouteChangedEvent : public AudioSessionEvent {
 public:
  /**
   * @brief Constructs a route change event.
   * @param reason Why the audio route changed.
   * @param current_route The newly active audio output route.
   */
  AudioSessionRouteChangedEvent(AudioRouteChangeReason reason, AudioRoute current_route)
      : reason_(reason), current_route_(current_route) {}

  /** @brief Gets the reason why the audio route changed. */
  AudioRouteChangeReason GetReason() const { return reason_; }

  /** @brief Gets the active audio output route after the change. */
  AudioRoute GetCurrentRoute() const { return current_route_; }

  std::string GetTypeName() const override { return "AudioSessionRouteChangedEvent"; }

 private:
  AudioRouteChangeReason reason_;
  AudioRoute current_route_;
};

/**
 * @brief Coordinates process-wide audio session focus, interruption recovery, and output routing.
 *
 * AudioSession wraps platform audio focus and route management APIs:
 * - iOS: `AVAudioSession` categories, options, speaker override, interruption and route
 *   change notifications.
 * - Android: `AudioManager` audio focus (`AudioFocusRequest` on API 26+),
 *   `ACTION_AUDIO_BECOMING_NOISY`, `AudioDeviceCallback`, and communication device routing
 *   (`setCommunicationDevice` on API 31+, `setSpeakerphoneOn` fallback).
 * - OpenHarmony: `@ohos.multimedia.audio` (`AudioSessionManager` and `AudioRoutingManager`).
 * - Desktop (macOS / Windows / Linux): default output route detection and device change
 *   monitoring (`CoreAudio` / `IMMDeviceEnumerator` / PipeWire-PulseAudio).
 *
 * Events are emitted asynchronously on the host UI thread.
 *
 * @note Platform availability:
 * - macOS: ⚠️ Route detection & change events - CoreAudio HAL default output detection and
 *   device/jack change notifications; Configure()/SetActive() record state; SetSpeakerphoneOn()
 *   returns false
 * - Windows: ⚠️ Route detection & change events - IMMDeviceEnumerator / IMMNotificationClient
 *   default render endpoint detection and change notifications; Configure()/SetActive() record
 *   state; SetSpeakerphoneOn() returns false
 * - Linux: ⚠️ Route detection & change events - PipeWire/PulseAudio (`pactl`) default sink
 *   detection and change monitoring when available; Configure()/SetActive() record state;
 *   SetSpeakerphoneOn() returns false
 * - Android: ✅ Fully supported - Requires android_runtime initialization; AudioManager focus,
 *   becoming-noisy & device callbacks, speaker/communication device routing
 * - iOS: ✅ Fully supported - AVAudioSession categories, options, activation, speaker override,
 *   interruption & route change notifications
 * - OpenHarmony: ✅ Fully supported - Requires N-API UI host initialization; AudioSessionManager
 *   (API 12+) and AudioRoutingManager without runtime permissions
 *
 * @code
 * auto& session = AudioSession::GetInstance();
 * session.AddListener<AudioSessionInterruptedEvent>(
 *     [](const AudioSessionInterruptedEvent& event) {
 *       if (event.GetInterruptionType() == AudioInterruptionType::Began) {
 *         // Pause playback while interrupted.
 *       } else if (event.GetShouldResume()) {
 *         // Resume playback.
 *       }
 *     });
 * session.AddListener<AudioSessionRouteChangedEvent>(
 *     [](const AudioSessionRouteChangedEvent& event) {
 *       if (event.GetReason() == AudioRouteChangeReason::OldDeviceUnavailable) {
 *         // Pause playback when headphones or Bluetooth disconnect.
 *       }
 *     });
 * session.Configure(AudioSessionCategory::Playback, false);
 * session.SetActive(true);
 * @endcode
 */
class AudioSession : public EventEmitter<AudioSessionEvent> {
 public:
  /** @brief Gets the process-wide audio session singleton; callers do not own it. */
  static AudioSession& GetInstance();

  /** @brief Checks if audio session management is supported on the current platform/runtime. */
  static bool IsSupported();

  ~AudioSession() override;
  AudioSession(const AudioSession&) = delete;
  AudioSession& operator=(const AudioSession&) = delete;
  AudioSession(AudioSession&&) = delete;
  AudioSession& operator=(AudioSession&&) = delete;

  /**
   * @brief Configures the audio session category and background-ducking policy.
   *
   * @param category Desired audio usage category.
   * @param duck_others If true, requests lowering the volume of other apps' audio instead of
   *        fully interrupting them where the platform supports ducking.
   * @return true if the configuration succeeded; false on unsupported platforms or when the
   *         platform audio service rejects the configuration.
   *
   * @note Platform availability:
   * - macOS: ⚠️ Recorded only - Stores category and ducking preference and returns true
   * - Windows: ⚠️ Recorded only - Stores category and ducking preference and returns true
   * - Linux: ⚠️ Recorded only - Stores category and ducking preference and returns true
   * - Android: ✅ Fully supported - Maps to AudioAttributes and AudioFocusRequest gain type
   * - iOS: ✅ Fully supported - Maps to AVAudioSessionCategory, mode, and options
   * - OpenHarmony: ✅ Fully supported - Maps to AudioConcurrencyMode on AudioSessionManager
   */
  bool Configure(AudioSessionCategory category, bool duck_others);

  /**
   * @brief Gets the currently configured audio session category.
   * @see Configure() for platform availability.
   */
  AudioSessionCategory GetCategory() const;

  /**
   * @brief Activates or deactivates the audio session and acquires or releases system audio focus.
   *
   * Deactivating notifies other apps that paused or ducked audio may resume.
   *
   * @param is_active true to activate the session and request focus; false to deactivate and
   *        release focus.
   * @return true if the activation state change succeeded; false on unsupported platforms or when
   *         the platform denies audio focus or fails to change session state.
   *
   * @note Platform availability:
   * - macOS: ⚠️ Recorded only - Updates active state and returns true
   * - Windows: ⚠️ Recorded only - Updates active state and returns true
   * - Linux: ⚠️ Recorded only - Updates active state and returns true
   * - Android: ✅ Fully supported - Calls AudioManager.requestAudioFocus / abandonAudioFocus
   * - iOS: ✅ Fully supported - Calls AVAudioSession setActive:withOptions:error:
   * - OpenHarmony: ✅ Fully supported - Calls AudioSessionManager activate/deactivateAudioSession
   */
  bool SetActive(bool is_active);

  /**
   * @brief Checks if the audio session is currently active.
   * @see SetActive() for platform availability.
   */
  bool IsActive() const;

  /**
   * @brief Routes audio output to the built-in loudspeaker or restores the default output route.
   *
   * Primarily used during voice calls or voice message playback to toggle between the earpiece
   * and loudspeaker.
   *
   * @param is_speakerphone_on true to force output to the built-in speaker; false to clear the
   *        speaker override and restore system default routing.
   * @return true if the speakerphone state was applied; false on desktop/unsupported platforms
   *         or if the platform rejected the route override.
   *
   * @note Platform availability:
   * - macOS: ❌ Not applicable - Desktop has no earpiece/speakerphone switch; always returns false
   * - Windows: ❌ Not applicable - Desktop has no earpiece/speakerphone switch; always returns false
   * - Linux: ❌ Not applicable - Desktop has no earpiece/speakerphone switch; always returns false
   * - Android: ✅ Fully supported - Uses setCommunicationDevice (API 31+) or setSpeakerphoneOn
   * - iOS: ✅ Fully supported - Uses AVAudioSession overrideOutputAudioPort:
   * - OpenHarmony: ✅ Fully supported - Uses AudioRoutingManager setCommunicationDevice(SPEAKER)
   */
  bool SetSpeakerphoneOn(bool is_speakerphone_on);

  /**
   * @brief Checks if output is currently forced to the built-in speakerphone.
   * @see SetSpeakerphoneOn() for platform availability.
   */
  bool IsSpeakerphoneOn() const;

  /**
   * @brief Gets the currently active audio output route.
   * @return The detected output route, or AudioRoute::Unknown if unavailable.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - CoreAudio default output device transport and data source
   * - Windows: ✅ Fully supported - IMMDeviceEnumerator default render endpoint inspection
   * - Linux: ⚠️ Best effort - Queries PipeWire/PulseAudio default sink via `pactl` when available
   * - Android: ✅ Fully supported - AudioManager active communication / output devices
   * - iOS: ✅ Fully supported - AVAudioSession currentRoute outputs
   * - OpenHarmony: ✅ Fully supported - AudioRoutingManager output device descriptors
   */
  AudioRoute GetCurrentRoute() const;

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  AudioSession();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
