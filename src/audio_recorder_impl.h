#pragma once

// Internal platform seam for AudioRecorder; not part of API_HEADERS or the C ABI.

#include "audio_recorder.h"
#include "audio_recorder_dsp.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#if !defined(__wasi__)
#include <condition_variable>
#include <mutex>
#include <thread>
#endif

namespace nativeapi {

namespace audio_recorder_internal {

/**
 * @brief Consumer-thread pipeline shared by all platforms that push PCM16 into a lock-free SPSC
 * ring buffer (streaming capture, WAV file capture, and PCM-fed encoders such as Windows AAC).
 *
 * Real-time audio callbacks ONLY call IsCapturingRealtime() and ring_buffer.Push(...),
 * performing zero heap allocation, zero mutex locking, and zero blocking I/O.
 */
class PcmConsumerSession : public std::enable_shared_from_this<PcmConsumerSession> {
 public:
  struct Config {
    int sample_rate = 16000;
    int channels = 1;
    int frame_duration_ms = 40;
    int meter_interval_ms = 60;
    bool stream_samples = true;
    std::string wav_output_path;
    // Optional initializer called once at consumer-thread startup (returns false to abort Start).
    std::function<bool()> custom_init;
    // Optional sink called on the consumer thread with drained PCM16 samples (returns false on
    // fatal encoding/write error).
    std::function<bool(const int16_t*, size_t)> custom_sink;
    // Optional finalizer called on the consumer thread when stopping normally (not cancelling).
    std::function<bool()> custom_finalize;
    // Optional abort handler called on the consumer thread when cancelling or failing.
    std::function<void()> custom_abort;
  };

  struct Callbacks {
    std::function<void(std::string, int, int, int)> on_samples;
    std::function<void(double, double)> on_meter;
    std::function<void(std::string)> on_error;
  };

  PcmConsumerSession();
  ~PcmConsumerSession();

  PcmConsumerSession(const PcmConsumerSession&) = delete;
  PcmConsumerSession& operator=(const PcmConsumerSession&) = delete;

  /**
   * @brief Pre-allocates the lock-free SPSC ring buffer, opens any WAV output file, and launches
   * the dedicated consumer thread.
   */
  bool Start(const Config& config, Callbacks callbacks);

  /** @brief Called by the real-time audio callback (lock-free, allocation-free). */
  bool IsCapturingRealtime() const noexcept {
    return capturing_.load(std::memory_order_acquire) &&
           !stop_requested_.load(std::memory_order_acquire);
  }

  /** @brief Marks an asynchronous native backend error from any thread (lock-free). */
  void SignalBackendError() noexcept {
    backend_error_.store(true, std::memory_order_release);
  }

  void SetPaused(bool paused) noexcept {
    capturing_.store(!paused, std::memory_order_release);
  }

  /**
   * @brief Stops the consumer thread after the native audio producer has already stopped.
   * @param cancel If true, discards buffered audio and deletes any partial output file.
   * @return true if finalization succeeded (or cancel completed cleanly).
   */
  bool StopAndJoin(bool cancel);

  double GetDurationSeconds() const noexcept;
  double GetLatestPeakDb() const noexcept {
    return latest_peak_db_.load(std::memory_order_relaxed);
  }
  double GetLatestRmsDb() const noexcept {
    return latest_rms_db_.load(std::memory_order_relaxed);
  }
  bool HasFailed() const noexcept {
    return failed_.load(std::memory_order_acquire);
  }
  std::string GetErrorMessage() const;

  audio_recorder_dsp::SpscPcmRingBuffer ring_buffer;

 private:
#if !defined(__wasi__)
  void RunConsumerLoop();
  bool ProcessChunk(const int16_t* samples, size_t sample_count);
  void FlushRemainingStreamFrame();
#endif

  Config config_;
  Callbacks callbacks_;
#if !defined(__wasi__)
  audio_recorder_dsp::StreamingWavWriter wav_writer_;
  audio_recorder_dsp::MeterAccumulator meter_;
  std::vector<int16_t> frame_accum_;
  size_t target_frame_samples_ = 0;
  size_t target_meter_samples_ = 0;
#endif

  std::atomic<bool> capturing_{false};
  std::atomic<bool> stop_requested_{false};
  std::atomic<bool> cancel_requested_{false};
  std::atomic<bool> backend_error_{false};
  std::atomic<bool> failed_{false};
  std::atomic<uint64_t> total_frames_{0};
  std::atomic<double> latest_peak_db_{audio_recorder_dsp::kMinDecibels};
  std::atomic<double> latest_rms_db_{audio_recorder_dsp::kMinDecibels};

#if !defined(__wasi__)
  mutable std::mutex error_mutex_;
  std::string error_message_;
  std::mutex init_mutex_;
  std::condition_variable init_cv_;
  bool init_done_ = false;
  bool init_ok_ = true;
  std::thread consumer_thread_;
  bool finalization_ok_ = true;
#endif
};

}  // namespace audio_recorder_internal

class AudioRecorder::Impl {
 public:
  explicit Impl(AudioRecorder* owner);
  ~Impl();

  bool StartToFile(const AudioFileRecordOptions& options);
  bool StartStream(const AudioStreamRecordOptions& options);
  bool Pause();
  bool Resume();
  bool Stop();
  bool Cancel();
  void Shutdown();

  AudioRecorderState GetState() const;
  bool IsActive() const;
  double GetDuration() const;

  void EmitStarted();
  void EmitSamples(std::string pcm_base64, int sample_rate, int channels, int frame_count);
  void EmitMeter(double peak_db, double rms_db);
  void EmitCompleted(std::string file_path, double duration_seconds);
  void EmitCancelled();
  void EmitFailed(std::string message);

  // Platform-implemented hooks (defined in platform/<os>/audio_recorder_<os>.{cpp,mm}).
  static bool PlatformIsSupported();
  static bool PlatformIsFormatSupported(AudioRecordFormat format);
  void PlatformInit();
  void PlatformDestroy();
  bool PlatformStartToFile(const AudioFileRecordOptions& options);
  bool PlatformStartStream(const AudioStreamRecordOptions& options);
  bool PlatformPause();
  bool PlatformResume();
  bool PlatformStop(std::string& out_file_path, double& out_duration, std::string& out_error);
  bool PlatformCancel();
  double PlatformGetDuration() const;

  void SetState(AudioRecorderState next_state) noexcept {
    state_.store(next_state, std::memory_order_release);
  }

  AudioRecorder* owner = nullptr;
  std::atomic<AudioRecorderState> state_{AudioRecorderState::Idle};
  std::atomic<bool> shutting_down_{false};
#if !defined(__wasi__)
  mutable std::mutex api_mutex_;
#endif
  struct Platform;
  Platform* platform = nullptr;
};

}  // namespace nativeapi
