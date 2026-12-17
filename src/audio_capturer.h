#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {
class Image;
namespace detail {
struct AudioApplication;
}

/**
 * @brief Immutable process snapshot from AudioCapturer::GetRunningApplications().
 * Refresh before starting capture. Identifiers can repeat across processes and
 * process IDs can be reused after exit.
 */
class RunningApplication {
 public:
  ~RunningApplication();
  RunningApplication(const RunningApplication&) = delete;
  RunningApplication& operator=(const RunningApplication&) = delete;
  RunningApplication(RunningApplication&&) = delete;
  RunningApplication& operator=(RunningApplication&&) = delete;

  /** @brief Returns the process ID used to select this source. */
  size_t GetProcessId() const;
  /** @brief Returns the bundle ID or platform application identifier, empty if unknown. */
  std::string GetIdentifier() const;
  /** @brief Returns the localized display name when available. */
  std::string GetName() const;
  /** @brief Returns the application icon, or nullptr if unavailable. */
  std::shared_ptr<Image> GetIcon() const;
  /** @brief Returns false when this was not the foreground app or focus is unknown. */
  bool IsFrontmost() const;

 private:
  friend class AudioCapturer;
  explicit RunningApplication(detail::AudioApplication application);
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

/** @brief Events delivered on the host UI loop. */
class AudioCaptureEvent : public Event {
 public:
  std::string GetTypeName() const override { return "AudioCaptureEvent"; }
};

/** @brief A chunk of 48 kHz signed 16-bit little-endian interleaved stereo PCM. */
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
 * @brief Streams system output or one application to the UI thread. No microphone
 * or video data is requested. Keep the capturer alive until the stopped event.
 * Use a new instance for each stream. Pausing discards incoming samples.
 *
 * @note Platform availability:
 * - macOS: ✅ ScreenCaptureKit on macOS 13+, subject to screen recording permission.
 * - Windows: ⚠️ WASAPI default output. Process trees and self exclusion require build 20348+.
 * - Linux: ⚠️ PipeWire output monitor or a selected playback stream. System-wide
 *   self exclusion is unavailable. Requires pw-cat, pw-dump and libjson-c.so.5.
 * - Android: ❌ Unsupported.
 * - iOS: ❌ Unsupported.
 * - OpenHarmony: ❌ Unsupported.
 *
 * @code
 * auto audio = std::make_shared<AudioCapturer>();
 * audio->AddListener<AudioCaptureSamplesEvent>([](const auto& e) {
 *   auto pcm = e.GetPcmBase64();
 * });
 * bool started = audio->Start(0, false);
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
  /** @brief Returns false when targeting a specific process is unavailable. */
  static bool IsApplicationCaptureSupported();
  /** @brief Returns false when system output cannot exclude the current process. */
  static bool IsOwnAudioExclusionSupported();
  /** @brief Lists regular macOS apps, visible Windows applications or Linux playback clients.
   * @return Empty when enumeration is unavailable. Does not request screen permission. */
  static std::vector<std::shared_ptr<RunningApplication>> GetRunningApplications();

  /** @brief Starts asynchronous capture. Never falls back from an app to system audio.
   * @param process_id Zero for system output, otherwise the selected process ID.
   * @param exclude_own_audio Exclude this application from system output.
   * @return false for unsupported options, invalid IDs, missing permission or reuse.
   * An accepted start ends with one stopped event unless the object is destroyed. */
  bool Start(size_t process_id, bool exclude_own_audio);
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

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};
}  // namespace nativeapi
