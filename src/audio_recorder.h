#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

/**
 * @brief Audio output container and codec format for file-based microphone recording.
 */
enum class AudioRecordFormat {
  /** Hardware/OS AAC encoded audio in an `.m4a` container (default for voice messages). */
  AacM4a,
  /** Uncompressed 16-bit signed little-endian PCM in a `.wav` container. */
  WavPcm16,
  /** Opus encoded audio in an `.ogg` container where supported by the OS codec. */
  OpusOgg
};

/**
 * @brief Lifecycle state of an AudioRecorder instance.
 */
enum class AudioRecorderState {
  /** No recording is in progress and the recorder is ready to start. */
  Idle,
  /** Actively capturing microphone audio. */
  Recording,
  /** Capture is temporarily paused and can be resumed, stopped, or cancelled. */
  Paused,
  /** Finalizing output or cleaning up after a stop or cancel request. */
  Stopping,
  /** The last recording session terminated due to an error. */
  Error
};

/**
 * @brief Configuration for file-based microphone recording.
 */
struct AudioFileRecordOptions {
  /** UTF-8 local file path where the recorded audio file will be written. */
  std::string output_path;
  /** Target container and codec format. */
  AudioRecordFormat format = AudioRecordFormat::AacM4a;
  /** Target sample rate in Hz (e.g. 16000, 44100, 48000). */
  int sample_rate = 44100;
  /** Number of audio channels (1 for mono, 2 for stereo). */
  int channels = 1;
  /** Target encoding bit rate in bits per second for compressed formats. */
  int bit_rate = 64000;
  /** Interval in milliseconds between AudioRecorderMeterEvent updates; 0 disables metering. */
  int meter_interval_ms = 60;
};

/**
 * @brief Configuration for low-latency PCM16 streaming microphone capture.
 */
struct AudioStreamRecordOptions {
  /** Target sample rate in Hz (e.g. 16000 for speech recognition / ASR). */
  int sample_rate = 16000;
  /** Number of audio channels (1 for mono, 2 for stereo). */
  int channels = 1;
  /** Duration of each emitted PCM chunk in milliseconds (e.g. 40 ms @ 16 kHz mono = 1280 bytes). */
  int frame_duration_ms = 40;
  /** Interval in milliseconds between AudioRecorderMeterEvent updates; 0 disables metering. */
  int meter_interval_ms = 60;
};

/**
 * @brief Base class for all microphone recorder events, delivered on the host UI thread.
 */
class AudioRecorderEvent : public Event {
 public:
  std::string GetTypeName() const override { return "AudioRecorderEvent"; }
};

/**
 * @brief Emitted when microphone capture has started successfully.
 */
class AudioRecorderStartedEvent : public AudioRecorderEvent {
 public:
  std::string GetTypeName() const override { return "AudioRecorderStartedEvent"; }
};

/**
 * @brief Emitted with a chunk of signed 16-bit little-endian interleaved PCM samples during streaming.
 */
class AudioRecorderSamplesEvent : public AudioRecorderEvent {
 public:
  /**
   * @brief Constructs a PCM samples event.
   * @param pcm_s16le_base64 Base64-encoded signed 16-bit little-endian interleaved PCM bytes.
   * @param sample_rate Sample rate of the PCM chunk in Hz.
   * @param channels Number of interleaved channels in the PCM chunk.
   * @param frame_count Number of audio frames (samples per channel) in the PCM chunk.
   */
  AudioRecorderSamplesEvent(std::string pcm_s16le_base64,
                            int sample_rate,
                            int channels,
                            int frame_count)
      : pcm_base64_(std::move(pcm_s16le_base64)),
        sample_rate_(sample_rate),
        channels_(channels),
        frame_count_(frame_count) {}

  /** @brief Gets the signed 16-bit little-endian PCM bytes encoded as Base64 without a data URI prefix. */
  std::string GetPcmBase64() const { return pcm_base64_; }

  /** @brief Gets the sample rate in Hz. */
  int GetSampleRate() const { return sample_rate_; }

  /** @brief Gets the number of interleaved audio channels. */
  int GetChannels() const { return channels_; }

  /** @brief Gets the number of audio frames (samples per channel) in this chunk. */
  int GetFrameCount() const { return frame_count_; }

  std::string GetTypeName() const override { return "AudioRecorderSamplesEvent"; }

 private:
  std::string pcm_base64_;
  int sample_rate_;
  int channels_;
  int frame_count_;
};

/**
 * @brief Emitted periodically with peak and RMS input levels in dBFS.
 */
class AudioRecorderMeterEvent : public AudioRecorderEvent {
 public:
  /**
   * @brief Constructs an audio level meter event.
   * @param peak_db Peak input level in dBFS, clamped to [-120.0, 0.0].
   * @param rms_db Root-mean-square input level in dBFS, clamped to [-120.0, 0.0].
   */
  AudioRecorderMeterEvent(double peak_db, double rms_db)
      : peak_db_(peak_db), rms_db_(rms_db) {}

  /** @brief Gets the peak input level in dBFS, in the range [-120.0, 0.0]. */
  double GetPeakDecibels() const { return peak_db_; }

  /** @brief Gets the RMS input level in dBFS, in the range [-120.0, 0.0]. */
  double GetRmsDecibels() const { return rms_db_; }

  std::string GetTypeName() const override { return "AudioRecorderMeterEvent"; }

 private:
  double peak_db_;
  double rms_db_;
};

/**
 * @brief Emitted when recording stops normally and any output file has been finalized.
 */
class AudioRecorderCompletedEvent : public AudioRecorderEvent {
 public:
  /**
   * @brief Constructs a recording completed event.
   * @param file_path Finalized output file path for file recording, or empty for stream recording.
   * @param duration_seconds Total recorded audio duration in seconds (excluding paused intervals).
   */
  AudioRecorderCompletedEvent(std::string file_path, double duration_seconds)
      : file_path_(std::move(file_path)), duration_seconds_(duration_seconds) {}

  /** @brief Gets the finalized output file path, or an empty string for streaming sessions. */
  std::string GetFilePath() const { return file_path_; }

  /** @brief Gets the recorded duration in seconds. */
  double GetDuration() const { return duration_seconds_; }

  std::string GetTypeName() const override { return "AudioRecorderCompletedEvent"; }

 private:
  std::string file_path_;
  double duration_seconds_;
};

/**
 * @brief Emitted when recording is aborted via Cancel() and any partial output file has been deleted.
 */
class AudioRecorderCancelledEvent : public AudioRecorderEvent {
 public:
  std::string GetTypeName() const override { return "AudioRecorderCancelledEvent"; }
};

/**
 * @brief Emitted when recording fails asynchronously (e.g. device lost, codec or I/O error).
 */
class AudioRecorderFailedEvent : public AudioRecorderEvent {
 public:
  /**
   * @brief Constructs a failure event.
   * @param message Human-readable diagnostic describing the failure.
   */
  explicit AudioRecorderFailedEvent(std::string message) : message_(std::move(message)) {}

  /** @brief Gets a human-readable diagnostic message. */
  std::string GetMessage() const { return message_; }

  std::string GetTypeName() const override { return "AudioRecorderFailedEvent"; }

 private:
  std::string message_;
};

/**
 * @brief Multi-instance cross-platform microphone recorder supporting compressed file recording
 * and low-latency PCM16 streaming capture.
 *
 * AudioRecorder wraps native microphone capture APIs across desktop and mobile platforms:
 * - macOS / iOS: `AVAudioRecorder` for file recording (AAC `.m4a` and PCM16 `.wav`) and
 *   `AVAudioEngine` + `AVAudioConverter` feeding a lock-free SPSC ring buffer for PCM16 streaming.
 * - Android: `MediaRecorder` for compressed files (AAC `.m4a`, Opus `.ogg` on API 29+) and
 *   dynamically loaded NDK `AAudio` (with `AudioRecord` fallback on API < 26) feeding a lock-free
 *   SPSC ring buffer for PCM16 streaming and `.wav` recording.
 * - OpenHarmony: `@ohos.multimedia.media.createAVRecorder` for AAC `.m4a` files and C NDK
 *   `OH_AudioCapturer` (`OHAudio`) feeding a lock-free SPSC ring buffer for PCM16 streaming and
 *   `.wav` recording.
 * - Windows: WASAPI capture (`IMMDeviceEnumerator` `eCapture`) feeding a lock-free SPSC ring
 *   buffer with Media Foundation `IMFSinkWriter` for AAC `.m4a` and streaming RIFF `.wav` output.
 * - Linux: Dynamically loaded PulseAudio Simple (`libpulse-simple.so.0`) or ALSA (`libasound.so.2`)
 *   feeding a lock-free SPSC ring buffer for PCM16 streaming and `.wav` output.
 *
 * Real-time OS audio callbacks never allocate memory, acquire mutexes, perform blocking I/O, or
 * dispatch events directly; a dedicated consumer thread drains the pre-allocated SPSC ring buffer,
 * computes Peak/RMS dBFS meters, writes files, and delivers events asynchronously via `EmitAsync`.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - AAC `.m4a`, WAV PCM16, and PCM16 streaming (OpusOgg unsupported); requires NSMicrophoneUsageDescription
 * - Windows: ✅ Fully supported - AAC `.m4a` (Media Foundation), WAV PCM16, and PCM16 streaming (OpusOgg unsupported)
 * - Linux: ⚠️ WAV & streaming only - PulseAudio Simple or ALSA when available at runtime; AacM4a and OpusOgg return false from IsFormatSupported()
 * - Android: ✅ Fully supported - AAC `.m4a`, WAV PCM16, Opus `.ogg` (API 29+), and PCM16 streaming; requires android.permission.RECORD_AUDIO
 * - iOS: ✅ Fully supported - AAC `.m4a`, WAV PCM16, and PCM16 streaming (OpusOgg unsupported); requires NSMicrophoneUsageDescription
 * - OpenHarmony: ✅ Fully supported - AAC `.m4a` (AVRecorder), WAV PCM16, and PCM16 streaming (OHAudio); requires ohos.permission.MICROPHONE
 *
 * @code
 * auto recorder = std::make_shared<AudioRecorder>();
 * recorder->AddListener<AudioRecorderMeterEvent>([](const AudioRecorderMeterEvent& event) {
 *   double peak = event.GetPeakDecibels();
 *   double rms = event.GetRmsDecibels();
 *   (void)peak;
 *   (void)rms;
 * });
 * AudioFileRecordOptions options;
 * options.output_path = "/tmp/voice_note.m4a";
 * options.format = AudioRecordFormat::AacM4a;
 * if (recorder->StartToFile(options)) {
 *   // Later call recorder->Stop() or recorder->Cancel().
 * }
 * @endcode
 */
class AudioRecorder : public EventEmitter<AudioRecorderEvent> {
 public:
  /**
   * @brief Checks if microphone recording is supported on the current platform and runtime.
   * @return true if a native capture backend is available; false on unsupported runtimes (e.g. WASI).
   */
  static bool IsSupported();

  /**
   * @brief Checks if a specific file recording container/codec format is supported on this platform.
   * @param format Format to query.
   * @return true if StartToFile() supports @p format on this platform; false otherwise.
   *
   * @note Platform availability:
   * - macOS: ✅ AacM4a and WavPcm16 supported; OpusOgg returns false
   * - Windows: ✅ AacM4a and WavPcm16 supported; OpusOgg returns false
   * - Linux: ⚠️ WavPcm16 supported when PulseAudio or ALSA is available; AacM4a and OpusOgg return false
   * - Android: ✅ AacM4a and WavPcm16 supported; OpusOgg supported on Android API 29+
   * - iOS: ✅ AacM4a and WavPcm16 supported; OpusOgg returns false
   * - OpenHarmony: ✅ AacM4a (when UI runtime initialized) and WavPcm16 (OHAudio) supported; OpusOgg returns false
   */
  static bool IsFormatSupported(AudioRecordFormat format);

  /** @brief Constructs an idle AudioRecorder instance. */
  AudioRecorder();

  /**
   * @brief Destroys the recorder, shutting down event delivery, stopping any active capture,
   * joining internal worker threads, and removing any unfinished partial output file.
   */
  ~AudioRecorder() override;

  AudioRecorder(const AudioRecorder&) = delete;
  AudioRecorder& operator=(const AudioRecorder&) = delete;
  AudioRecorder(AudioRecorder&&) = delete;
  AudioRecorder& operator=(AudioRecorder&&) = delete;

  /**
   * @brief Starts recording microphone audio to a file.
   * @param options Output path, format, sample rate, channel count, bit rate, and metering interval.
   * @return true if recording started; false if options are invalid, the format or platform is
   *         unsupported, another session is already active, or the native recorder failed to start.
   *
   * @note Platform availability:
   * - macOS: ✅ AVAudioRecorder for AacM4a and WavPcm16
   * - Windows: ✅ WASAPI capture with Media Foundation IMFSinkWriter (AacM4a) or streaming WAV writer
   * - Linux: ⚠️ PulseAudio/ALSA capture with streaming WAV writer (WavPcm16 only)
   * - Android: ✅ MediaRecorder for AacM4a/OpusOgg; AAudio/AudioRecord with streaming WAV writer for WavPcm16
   * - iOS: ✅ AVAudioRecorder for AacM4a and WavPcm16
   * - OpenHarmony: ✅ AVRecorder for AacM4a; OHAudio capturer with streaming WAV writer for WavPcm16
   */
  bool StartToFile(const AudioFileRecordOptions& options);

  /**
   * @brief Starts low-latency PCM16 streaming capture delivering AudioRecorderSamplesEvent chunks.
   * @param options Target sample rate, channel count, frame chunk duration, and metering interval.
   * @return true if streaming started; false if options are invalid, the platform is unsupported,
   *         another session is already active, or the native audio stream failed to start.
   *
   * @note Platform availability:
   * - macOS: ✅ AVAudioEngine inputNode + AVAudioConverter to S16LE via lock-free SPSC ring buffer
   * - Windows: ✅ WASAPI eCapture S16LE via lock-free SPSC ring buffer
   * - Linux: ⚠️ PulseAudio Simple or ALSA S16LE via lock-free SPSC ring buffer when available
   * - Android: ✅ NDK AAudio (API 26+) or AudioRecord fallback via lock-free SPSC ring buffer
   * - iOS: ✅ AVAudioEngine inputNode + AVAudioConverter to S16LE via lock-free SPSC ring buffer
   * - OpenHarmony: ✅ C NDK OHAudio OH_AudioCapturer S16LE via lock-free SPSC ring buffer
   */
  bool StartStream(const AudioStreamRecordOptions& options);

  /**
   * @brief Pauses an active recording session without finalizing the output.
   * @return true if transitioned from Recording to Paused; false if not currently Recording or if
   *         the native backend rejected pausing.
   */
  bool Pause();

  /**
   * @brief Resumes a previously paused recording session.
   * @return true if transitioned from Paused to Recording; false if not currently Paused or if the
   *         native backend failed to resume.
   */
  bool Resume();

  /**
   * @brief Stops recording, finalizes any output file, and emits AudioRecorderCompletedEvent.
   * @return true if a Recording or Paused session was stopped; false if no session was active.
   */
  bool Stop();

  /**
   * @brief Aborts recording immediately, deletes any partial output file (e.g. slide-to-cancel),
   * and emits AudioRecorderCancelledEvent.
   * @return true if a Recording or Paused session was cancelled; false if no session was active.
   */
  bool Cancel();

  /** @brief Gets the current recorder lifecycle state. */
  AudioRecorderState GetState() const;

  /** @brief Checks if a recording session is currently active (Recording or Paused). */
  bool IsActive() const;

  /**
   * @brief Gets the elapsed recorded audio duration in seconds (excluding paused intervals).
   * @return Recorded duration in seconds, or 0.0 when no audio has been recorded yet.
   */
  double GetDuration() const;

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
