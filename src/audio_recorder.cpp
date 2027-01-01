#include "audio_recorder_impl.h"

#include <algorithm>
#include <chrono>
#include <cstring>

namespace nativeapi {

namespace audio_recorder_internal {

PcmConsumerSession::PcmConsumerSession() = default;

PcmConsumerSession::~PcmConsumerSession() {
  StopAndJoin(true);
}

bool PcmConsumerSession::Start(const Config& config, Callbacks callbacks) {
#if defined(__wasi__)
  (void)config;
  (void)callbacks;
  return false;
#else
  StopAndJoin(true);

  if (config.sample_rate <= 0 || (config.channels != 1 && config.channels != 2)) {
    return false;
  }

  config_ = config;
  callbacks_ = std::move(callbacks);

  const size_t samples_per_sec =
      static_cast<size_t>(config_.sample_rate) * static_cast<size_t>(config_.channels);
  target_frame_samples_ =
      std::max<size_t>(static_cast<size_t>(config_.channels),
                       (samples_per_sec * static_cast<size_t>(std::max(config_.frame_duration_ms, 5))) /
                           1000u);
  // Align to channel boundary.
  target_frame_samples_ -= target_frame_samples_ % static_cast<size_t>(config_.channels);
  if (target_frame_samples_ == 0) {
    target_frame_samples_ = static_cast<size_t>(config_.channels);
  }

  if (config_.meter_interval_ms > 0) {
    target_meter_samples_ = std::max<size_t>(
        static_cast<size_t>(config_.channels),
        (samples_per_sec * static_cast<size_t>(config_.meter_interval_ms)) / 1000u);
  } else {
    target_meter_samples_ = 0;
  }

  // Pre-allocate at least 2 seconds of audio (or 16 frames) in the lock-free SPSC ring buffer.
  const size_t min_ring_samples =
      std::max<size_t>(samples_per_sec * 2u, target_frame_samples_ * 16u);
  ring_buffer.Reset(min_ring_samples);

  frame_accum_.clear();
  if (config_.stream_samples) {
    frame_accum_.reserve(target_frame_samples_ * 2u);
  }
  meter_.Reset();

  if (!config_.wav_output_path.empty()) {
    if (!wav_writer_.Open(config_.wav_output_path, config_.sample_rate, config_.channels)) {
      return false;
    }
  }

  total_frames_.store(0, std::memory_order_relaxed);
  latest_peak_db_.store(audio_recorder_dsp::kMinDecibels, std::memory_order_relaxed);
  latest_rms_db_.store(audio_recorder_dsp::kMinDecibels, std::memory_order_relaxed);
  stop_requested_.store(false, std::memory_order_relaxed);
  cancel_requested_.store(false, std::memory_order_relaxed);
  backend_error_.store(false, std::memory_order_relaxed);
  failed_.store(false, std::memory_order_relaxed);
  finalization_ok_ = true;
  {
    std::lock_guard<std::mutex> lock(error_mutex_);
    error_message_.clear();
  }

  {
    std::lock_guard<std::mutex> lock(init_mutex_);
    init_done_ = false;
    init_ok_ = true;
  }

  capturing_.store(true, std::memory_order_release);

  try {
    consumer_thread_ = std::thread([this] { RunConsumerLoop(); });
    if (config_.custom_init) {
      std::unique_lock<std::mutex> lock(init_mutex_);
      init_cv_.wait(lock, [this] { return init_done_; });
      if (!init_ok_) {
        lock.unlock();
        StopAndJoin(true);
        return false;
      }
    }
    return true;
  } catch (...) {
    capturing_.store(false, std::memory_order_release);
    wav_writer_.AbortAndDelete();
    return false;
  }
#endif
}

bool PcmConsumerSession::StopAndJoin(bool cancel) {
#if defined(__wasi__)
  (void)cancel;
  return true;
#else
  capturing_.store(false, std::memory_order_release);
  if (cancel) {
    cancel_requested_.store(true, std::memory_order_release);
  }
  stop_requested_.store(true, std::memory_order_release);

  if (consumer_thread_.joinable()) {
    if (consumer_thread_.get_id() == std::this_thread::get_id()) {
      consumer_thread_.detach();
    } else {
      consumer_thread_.join();
    }
  }

  return finalization_ok_ && !failed_.load(std::memory_order_acquire);
#endif
}

double PcmConsumerSession::GetDurationSeconds() const noexcept {
  if (config_.sample_rate <= 0) {
    return 0.0;
  }
  return static_cast<double>(total_frames_.load(std::memory_order_relaxed)) /
         static_cast<double>(config_.sample_rate);
}

std::string PcmConsumerSession::GetErrorMessage() const {
#if defined(__wasi__)
  return {};
#else
  std::lock_guard<std::mutex> lock(error_mutex_);
  return error_message_;
#endif
}

#if !defined(__wasi__)
void PcmConsumerSession::RunConsumerLoop() {
  if (config_.custom_init) {
    bool ok = false;
    try {
      ok = config_.custom_init();
    } catch (...) {
      ok = false;
    }
    {
      std::lock_guard<std::mutex> lock(init_mutex_);
      init_ok_ = ok;
      init_done_ = true;
    }
    init_cv_.notify_one();
    if (!ok) {
      finalization_ok_ = false;
      wav_writer_.AbortAndDelete();
      return;
    }
  }

  std::vector<int16_t> scratch(4096);

  auto record_failure = [&](std::string msg) {
    failed_.store(true, std::memory_order_release);
    {
      std::lock_guard<std::mutex> lock(error_mutex_);
      if (error_message_.empty()) {
        error_message_ = msg;
      }
    }
    if (callbacks_.on_error) {
      callbacks_.on_error(std::move(msg));
    }
  };

  while (true) {
    if (backend_error_.load(std::memory_order_acquire)) {
      record_failure("Native audio capture stream reported an error");
      break;
    }

    const bool cancel_now = cancel_requested_.load(std::memory_order_acquire);
    if (cancel_now) {
      break;
    }

    const size_t popped = ring_buffer.Pop(scratch.data(), scratch.size());
    if (popped > 0) {
      if (!ProcessChunk(scratch.data(), popped)) {
        record_failure("Audio output sink failed while writing samples");
        break;
      }
      continue;
    }

    if (stop_requested_.load(std::memory_order_acquire)) {
      // Drain once more after observing stop_requested_ to ensure nothing written before
      // producer shutdown is left behind.
      const size_t tail = ring_buffer.Pop(scratch.data(), scratch.size());
      if (tail > 0) {
        if (!ProcessChunk(scratch.data(), tail)) {
          record_failure("Audio output sink failed while draining samples");
          break;
        }
        continue;
      }
      break;
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(4));
  }

  const bool aborted =
      cancel_requested_.load(std::memory_order_acquire) || failed_.load(std::memory_order_acquire);
  if (aborted) {
    wav_writer_.AbortAndDelete();
    if (config_.custom_abort) {
      try {
        config_.custom_abort();
      } catch (...) {
      }
    }
    finalization_ok_ = !failed_.load(std::memory_order_acquire);
  } else {
    FlushRemainingStreamFrame();
    if (wav_writer_.IsOpen()) {
      if (!wav_writer_.Finalize()) {
        finalization_ok_ = false;
        record_failure("Failed to finalize WAV output file");
      }
    }
    if (config_.custom_finalize) {
      bool ok = false;
      try {
        ok = config_.custom_finalize();
      } catch (...) {
        ok = false;
      }
      if (!ok) {
        finalization_ok_ = false;
        record_failure("Failed to finalize encoded audio output file");
      }
    }
  }
}

bool PcmConsumerSession::ProcessChunk(const int16_t* samples, size_t sample_count) {
  if (!samples || sample_count == 0) {
    return true;
  }

  const size_t channels = static_cast<size_t>(std::max(config_.channels, 1));
  total_frames_.fetch_add(static_cast<uint64_t>(sample_count / channels),
                          std::memory_order_relaxed);

  if (wav_writer_.IsOpen()) {
    if (!wav_writer_.WriteSamples(samples, sample_count)) {
      return false;
    }
  }

  if (config_.custom_sink) {
    try {
      if (!config_.custom_sink(samples, sample_count)) {
        return false;
      }
    } catch (...) {
      return false;
    }
  }

  if (target_meter_samples_ > 0) {
    size_t offset = 0;
    while (offset < sample_count) {
      const size_t need =
          (meter_.SampleCount() < target_meter_samples_)
              ? (target_meter_samples_ - meter_.SampleCount())
              : target_meter_samples_;
      const size_t take = std::min(need, sample_count - offset);
      meter_.Feed(samples + offset, take);
      offset += take;
      if (meter_.SampleCount() >= target_meter_samples_) {
        const auto reading = meter_.TakeReading();
        latest_peak_db_.store(reading.peak_db, std::memory_order_relaxed);
        latest_rms_db_.store(reading.rms_db, std::memory_order_relaxed);
        if (callbacks_.on_meter) {
          callbacks_.on_meter(reading.peak_db, reading.rms_db);
        }
      }
    }
  }

  if (config_.stream_samples && callbacks_.on_samples) {
    frame_accum_.insert(frame_accum_.end(), samples, samples + sample_count);
    size_t consumed = 0;
    while ((frame_accum_.size() - consumed) >= target_frame_samples_) {
      const int16_t* frame_ptr = frame_accum_.data() + consumed;
      std::string encoded =
          audio_recorder_dsp::EncodePcm16Base64(frame_ptr, target_frame_samples_);
      const int frame_count = static_cast<int>(target_frame_samples_ / channels);
      callbacks_.on_samples(std::move(encoded), config_.sample_rate, config_.channels, frame_count);
      consumed += target_frame_samples_;
    }
    if (consumed > 0) {
      frame_accum_.erase(frame_accum_.begin(),
                         frame_accum_.begin() + static_cast<std::ptrdiff_t>(consumed));
    }
  }

  return true;
}

void PcmConsumerSession::FlushRemainingStreamFrame() {
  if (!config_.stream_samples || !callbacks_.on_samples || frame_accum_.empty()) {
    return;
  }
  const size_t channels = static_cast<size_t>(std::max(config_.channels, 1));
  const size_t aligned_samples = frame_accum_.size() - (frame_accum_.size() % channels);
  if (aligned_samples == 0) {
    return;
  }
  std::string encoded =
      audio_recorder_dsp::EncodePcm16Base64(frame_accum_.data(), aligned_samples);
  const int frame_count = static_cast<int>(aligned_samples / channels);
  callbacks_.on_samples(std::move(encoded), config_.sample_rate, config_.channels, frame_count);
  frame_accum_.clear();
}
#endif

}  // namespace audio_recorder_internal

AudioRecorder::Impl::Impl(AudioRecorder* owner) : owner(owner) {
  PlatformInit();
}

AudioRecorder::Impl::~Impl() {
  Shutdown();
  PlatformDestroy();
}

void AudioRecorder::Impl::EmitStarted() {
  if (owner && !shutting_down_.load(std::memory_order_acquire)) {
    owner->EmitAsync<AudioRecorderStartedEvent>();
  }
}

void AudioRecorder::Impl::EmitSamples(std::string pcm_base64,
                                      int sample_rate,
                                      int channels,
                                      int frame_count) {
  if (owner && !shutting_down_.load(std::memory_order_acquire)) {
    owner->EmitAsync<AudioRecorderSamplesEvent>(std::move(pcm_base64), sample_rate, channels,
                                                frame_count);
  }
}

void AudioRecorder::Impl::EmitMeter(double peak_db, double rms_db) {
  if (owner && !shutting_down_.load(std::memory_order_acquire)) {
    owner->EmitAsync<AudioRecorderMeterEvent>(audio_recorder_dsp::ClampDecibels(peak_db),
                                              audio_recorder_dsp::ClampDecibels(rms_db));
  }
}

void AudioRecorder::Impl::EmitCompleted(std::string file_path, double duration_seconds) {
  if (owner && !shutting_down_.load(std::memory_order_acquire)) {
    owner->EmitAsync<AudioRecorderCompletedEvent>(std::move(file_path), duration_seconds);
  }
}

void AudioRecorder::Impl::EmitCancelled() {
  if (owner && !shutting_down_.load(std::memory_order_acquire)) {
    owner->EmitAsync<AudioRecorderCancelledEvent>();
  }
}

void AudioRecorder::Impl::EmitFailed(std::string message) {
  SetState(AudioRecorderState::Error);
  if (owner && !shutting_down_.load(std::memory_order_acquire)) {
    owner->EmitAsync<AudioRecorderFailedEvent>(std::move(message));
  }
}

bool AudioRecorder::Impl::StartToFile(const AudioFileRecordOptions& options) {
#if !defined(__wasi__)
  std::lock_guard<std::mutex> lock(api_mutex_);
#endif
  if (shutting_down_.load(std::memory_order_acquire)) {
    return false;
  }
  const AudioRecorderState cur = state_.load(std::memory_order_acquire);
  if (cur != AudioRecorderState::Idle && cur != AudioRecorderState::Error) {
    return false;
  }
  if (!PlatformIsSupported() || !PlatformIsFormatSupported(options.format) ||
      !audio_recorder_dsp::ValidateFileRecordOptions(options)) {
    return false;
  }
  if (!PlatformStartToFile(options)) {
    SetState(AudioRecorderState::Idle);
    return false;
  }
  SetState(AudioRecorderState::Recording);
  EmitStarted();
  return true;
}

bool AudioRecorder::Impl::StartStream(const AudioStreamRecordOptions& options) {
#if !defined(__wasi__)
  std::lock_guard<std::mutex> lock(api_mutex_);
#endif
  if (shutting_down_.load(std::memory_order_acquire)) {
    return false;
  }
  const AudioRecorderState cur = state_.load(std::memory_order_acquire);
  if (cur != AudioRecorderState::Idle && cur != AudioRecorderState::Error) {
    return false;
  }
  if (!PlatformIsSupported() || !audio_recorder_dsp::ValidateStreamRecordOptions(options)) {
    return false;
  }
  if (!PlatformStartStream(options)) {
    SetState(AudioRecorderState::Idle);
    return false;
  }
  SetState(AudioRecorderState::Recording);
  EmitStarted();
  return true;
}

bool AudioRecorder::Impl::Pause() {
#if !defined(__wasi__)
  std::lock_guard<std::mutex> lock(api_mutex_);
#endif
  if (state_.load(std::memory_order_acquire) != AudioRecorderState::Recording) {
    return false;
  }
  if (!PlatformPause()) {
    return false;
  }
  SetState(AudioRecorderState::Paused);
  return true;
}

bool AudioRecorder::Impl::Resume() {
#if !defined(__wasi__)
  std::lock_guard<std::mutex> lock(api_mutex_);
#endif
  if (state_.load(std::memory_order_acquire) != AudioRecorderState::Paused) {
    return false;
  }
  if (!PlatformResume()) {
    return false;
  }
  SetState(AudioRecorderState::Recording);
  return true;
}

bool AudioRecorder::Impl::Stop() {
#if !defined(__wasi__)
  std::lock_guard<std::mutex> lock(api_mutex_);
#endif
  const AudioRecorderState cur = state_.load(std::memory_order_acquire);
  if (cur != AudioRecorderState::Recording && cur != AudioRecorderState::Paused) {
    return false;
  }
  SetState(AudioRecorderState::Stopping);
  std::string file_path;
  double duration = 0.0;
  std::string error_msg;
  const bool ok = PlatformStop(file_path, duration, error_msg);
  if (ok) {
    SetState(AudioRecorderState::Idle);
    EmitCompleted(std::move(file_path), duration);
  } else {
    EmitFailed(error_msg.empty() ? "Failed to finalize recording" : std::move(error_msg));
  }
  return ok;
}

bool AudioRecorder::Impl::Cancel() {
#if !defined(__wasi__)
  std::lock_guard<std::mutex> lock(api_mutex_);
#endif
  const AudioRecorderState cur = state_.load(std::memory_order_acquire);
  if (cur != AudioRecorderState::Recording && cur != AudioRecorderState::Paused) {
    return false;
  }
  SetState(AudioRecorderState::Stopping);
  PlatformCancel();
  SetState(AudioRecorderState::Idle);
  EmitCancelled();
  return true;
}

void AudioRecorder::Impl::Shutdown() {
  shutting_down_.store(true, std::memory_order_release);
#if !defined(__wasi__)
  std::lock_guard<std::mutex> lock(api_mutex_);
#endif
  const AudioRecorderState cur = state_.load(std::memory_order_acquire);
  if (cur == AudioRecorderState::Recording || cur == AudioRecorderState::Paused ||
      cur == AudioRecorderState::Stopping) {
    SetState(AudioRecorderState::Stopping);
    PlatformCancel();
    SetState(AudioRecorderState::Idle);
  }
}

AudioRecorderState AudioRecorder::Impl::GetState() const {
  return state_.load(std::memory_order_acquire);
}

bool AudioRecorder::Impl::IsActive() const {
  const AudioRecorderState cur = state_.load(std::memory_order_acquire);
  return cur == AudioRecorderState::Recording || cur == AudioRecorderState::Paused;
}

double AudioRecorder::Impl::GetDuration() const {
#if !defined(__wasi__)
  std::lock_guard<std::mutex> lock(api_mutex_);
#endif
  return PlatformGetDuration();
}

// ---------------------------------------------------------------------------
// Public AudioRecorder facade
// ---------------------------------------------------------------------------

bool AudioRecorder::IsSupported() {
  try {
    return Impl::PlatformIsSupported();
  } catch (...) {
    return false;
  }
}

bool AudioRecorder::IsFormatSupported(AudioRecordFormat format) {
  try {
    return Impl::PlatformIsSupported() && Impl::PlatformIsFormatSupported(format);
  } catch (...) {
    return false;
  }
}

AudioRecorder::AudioRecorder() : pimpl_(std::make_unique<Impl>(this)) {}

AudioRecorder::~AudioRecorder() {
  // Mandatory per specs/event-system.md §3.1: shut down emitter before stopping native audio
  // streams and joining consumer threads so no EmitAsync races with destruction.
  ShutdownEmitter();
  if (pimpl_) {
    pimpl_->Shutdown();
  }
}

bool AudioRecorder::StartToFile(const AudioFileRecordOptions& options) {
  try {
    return pimpl_ && pimpl_->StartToFile(options);
  } catch (...) {
    return false;
  }
}

bool AudioRecorder::StartStream(const AudioStreamRecordOptions& options) {
  try {
    return pimpl_ && pimpl_->StartStream(options);
  } catch (...) {
    return false;
  }
}

bool AudioRecorder::Pause() {
  try {
    return pimpl_ && pimpl_->Pause();
  } catch (...) {
    return false;
  }
}

bool AudioRecorder::Resume() {
  try {
    return pimpl_ && pimpl_->Resume();
  } catch (...) {
    return false;
  }
}

bool AudioRecorder::Stop() {
  try {
    return pimpl_ && pimpl_->Stop();
  } catch (...) {
    return false;
  }
}

bool AudioRecorder::Cancel() {
  try {
    return pimpl_ && pimpl_->Cancel();
  } catch (...) {
    return false;
  }
}

AudioRecorderState AudioRecorder::GetState() const {
  try {
    return pimpl_ ? pimpl_->GetState() : AudioRecorderState::Idle;
  } catch (...) {
    return AudioRecorderState::Idle;
  }
}

bool AudioRecorder::IsActive() const {
  try {
    return pimpl_ && pimpl_->IsActive();
  } catch (...) {
    return false;
  }
}

double AudioRecorder::GetDuration() const {
  try {
    return pimpl_ ? pimpl_->GetDuration() : 0.0;
  } catch (...) {
    return 0.0;
  }
}

}  // namespace nativeapi
