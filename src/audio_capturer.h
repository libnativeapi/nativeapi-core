#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "application.h"
#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {
class Image;

/**
 * @brief Configuration for an AudioCapturer stream.
 *
 * Configures the target audio source (system output, a specific process ID, or
 * all processes matching an application identifier), output PCM format (signed
 * 16-bit little-endian interleaved PCM), and callback delivery thread.
 */
struct AudioCaptureOptions {
  /**
   * Target process ID, or 0 for system output (or application_identifier filtering).
   * Cannot be combined with a non-empty `application_identifier`.
   */
  size_t process_id = 0;

  /**
   * Target application identifier for multi-process application filtering, or empty
   * to target `process_id` / system output:
   * - macOS: application bundle identifier (e.g. `com.google.Chrome`), matching all
   *   running processes belonging to that bundle and its helper bundles.
   * - Windows: executable filename (e.g. `chrome.exe`) or full executable path,
   *   resolved to the root process of the matching process tree.
   * - Linux: PipeWire `application.name`, `node.name`, or process binary name
   *   (case-insensitive match against active PipeWire playback streams).
   */
  std::string application_identifier;

  /** Exclude this application from system output capture. */
  bool exclude_own_audio = false;

  /** Output sample rate in Hz (e.g. 16000, 24000, 44100, 48000). Valid range: [8000, 192000]. */
  int sample_rate = 48000;

  /** Output channel count: 1 (mono) or 2 (stereo). */
  int channel_count = 2;

  /**
   * When true, deliver raw PCM callbacks directly on the capture/audio thread without
   * marshaling to the UI main thread. When false, deliver on the host UI thread.
   */
  bool deliver_on_audio_thread = false;
};

/** @brief Events delivered on the host UI loop. */
class AudioCaptureEvent : public Event {
 public:
  std::string GetTypeName() const override { return "AudioCaptureEvent"; }
};

/** @brief A chunk of signed 16-bit little-endian interleaved PCM (48 kHz stereo by default). */
class AudioCaptureSamplesEvent : public AudioCaptureEvent {
 public:
  explicit AudioCaptureSamplesEvent(std::string pcm) : pcm_(std::move(pcm)) {}
  /** @brief Returns the PCM bytes as Base64 without a data URI prefix. */
  std::string GetPcmBase64() const { return pcm_; }
  std::string GetTypeName() const override { return "AudioCaptureSamplesEvent"; }

 private:
  std::string pcm_;
};

/** @brief The stream ended, including source loss and permission errors. */
class AudioCaptureStoppedEvent : public AudioCaptureEvent {
 public:
  explicit AudioCaptureStoppedEvent(std::string message) : message_(std::move(message)) {}
  /** @brief Returns an error description, empty for an explicit stop. */
  std::string GetMessage() const { return message_; }
  std::string GetTypeName() const override { return "AudioCaptureStoppedEvent"; }

 private:
  std::string message_;
};

/**
 * @brief Streams system output or one application's audio. No microphone or video
 * data is requested. Keep the capturer alive until the stopped event. Use a new
 * instance for each stream. Pausing discards incoming samples.
 *
 * When a raw PCM callback is installed via SetPcmCallback(), incoming audio frames
 * are delivered directly as raw Int16LE PCM byte buffers without Base64 encoding
 * (either on the audio thread when `AudioCaptureOptions::deliver_on_audio_thread`
 * is true, or on the UI thread otherwise), and Base64 AudioCaptureSamplesEvent
 * emission is skipped. AudioCaptureStoppedEvent continues to be delivered when the
 * stream ends.
 *
 * @note Platform availability:
 * - macOS: ✅ ScreenCaptureKit on macOS 13+, subject to screen recording permission;
 *   supports configurable sample rate/channels, raw PCM callbacks, and multi-process
 *   Bundle ID filtering (including Chromium/Electron helper processes).
 * - Windows: ⚠️ WASAPI default output with configurable sample rate/channels and
 *   raw PCM callbacks. Process trees, application-identifier filtering, and self
 *   exclusion require build 20348+.
 * - Linux: ⚠️ PipeWire output monitor or selected playback stream (by PID or
 *   application identifier) with configurable sample rate/channels and raw PCM
 *   callbacks. System-wide self exclusion is unavailable. Requires pw-cat, pw-dump
 *   and libjson-c.so.5.
 * - Android: ❌ Unsupported.
 * - iOS: ❌ Unsupported.
 * - OpenHarmony: ❌ Unsupported.
 *
 * @code
 * auto audio = std::make_shared<AudioCapturer>();
 * audio->SetPcmCallback([](std::vector<uint8_t> pcm) {
 *   // Raw 16 kHz mono Int16LE PCM bytes on the audio thread.
 * });
 * AudioCaptureOptions options;
 * options.application_identifier = "com.google.Chrome";
 * options.sample_rate = 16000;
 * options.channel_count = 1;
 * options.deliver_on_audio_thread = true;
 * bool started = audio->StartWithOptions(options);
 * @endcode
 */
class AudioCapturer : public EventEmitter<AudioCaptureEvent> {
 public:
  AudioCapturer();
  ~AudioCapturer() override;
  AudioCapturer(const AudioCapturer&) = delete;
  AudioCapturer& operator=(const AudioCapturer&) = delete;
  AudioCapturer(AudioCapturer&&) = delete;
  AudioCapturer& operator=(AudioCapturer&&) = delete;

  /** @brief Returns false if no output capture backend or UI dispatcher is available. */
  static bool IsSupported();
  /** @brief Returns false when targeting a specific process or application is unavailable. */
  static bool IsApplicationCaptureSupported();
  /** @brief Returns false when system output cannot exclude the current process. */
  static bool IsOwnAudioExclusionSupported();
  /** @brief Lists regular macOS apps, visible Windows applications or Linux playback clients.
   * @return Empty when enumeration is unavailable. Does not request screen permission. */
  static std::vector<std::shared_ptr<RunningApplication>> GetRunningApplications();

  /**
   * @brief Installs a raw PCM byte-stream callback for incoming audio chunks.
   *
   * Each invocation receives signed 16-bit little-endian interleaved PCM bytes
   * matching the configured sample rate and channel count, bypassing Base64
   * encoding and AudioCaptureSamplesEvent emission.
   *
   * @param callback Receiver invoked with raw PCM bytes (empty clears the callback).
   * @return false if capture has already started; true otherwise.
   */
  bool SetPcmCallback(std::function<void(std::vector<uint8_t>)> callback);

  /**
   * @brief Clears any installed raw PCM byte-stream callback.
   * @return false if capture has already started; true otherwise.
   */
  bool ClearPcmCallback();

  /** @brief Starts asynchronous 48 kHz stereo capture. Never falls back from an app to system audio.
   * @param process_id Zero for system output, otherwise the selected process ID.
   * @param exclude_own_audio Exclude this application from system output.
   * @return false for unsupported options, invalid IDs, missing permission or reuse.
   * An accepted start ends with one stopped event unless the object is destroyed. */
  bool Start(size_t process_id, bool exclude_own_audio);

  /**
   * @brief Starts asynchronous capture with explicit format, target, and threading options.
   *
   * Never falls back from an application target to system audio.
   *
   * @param options Stream target (`process_id` or `application_identifier`), PCM
   *        sample rate and channel count, self exclusion, and callback thread.
   * @return false for invalid options (sample rate outside [8000, 192000], channel
   *         count other than 1 or 2, both process_id and application_identifier set,
   *         or embedded NUL in application_identifier), unsupported capabilities,
   *         missing permission, or reuse.
   */
  bool StartWithOptions(const AudioCaptureOptions& options);

  /** @brief Suspends sample delivery. Returns false unless actively capturing. */
  bool Pause();
  /** @brief Resumes delivery. Returns false unless paused. */
  bool Resume();
  /** @brief Requests shutdown. Returns false before start or after a previous stop. */
  bool Stop();
  /** @brief Returns false before start, during shutdown or after capture ends. */
  bool IsActive() const;
  /** @brief Returns false unless sample delivery is paused. */
  bool IsPaused() const;
  /** @brief Returns the configured output sample rate in Hz (default 48000). */
  int GetSampleRate() const;
  /** @brief Returns the configured output channel count (1 = mono, 2 = stereo, default 2). */
  int GetChannelCount() const;

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};
}  // namespace nativeapi
