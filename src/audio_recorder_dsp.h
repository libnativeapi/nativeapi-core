#pragma once

// Portable DSP, lock-free SPSC ring buffer, dBFS amplitude metering, streaming WAV writer,
// and option validation helpers for AudioRecorder. Not part of API_HEADERS or the C ABI.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef GetMessage
#undef GetMessage
#endif
#endif

#include "audio_recorder.h"
#include "foundation/base64.h"

namespace nativeapi::audio_recorder_dsp {

constexpr double kMinDecibels = -120.0;
constexpr double kMaxDecibels = 0.0;

/**
 * @brief Peak and RMS audio amplitude levels in dBFS, clamped to [-120.0, 0.0].
 */
struct AudioMeterReading {
  double peak_db = kMinDecibels;
  double rms_db = kMinDecibels;
};

/**
 * @brief Converts a normalized linear amplitude in [0.0, +inf) to dBFS in [-120.0, 0.0].
 */
inline double LinearAmplitudeToDb(double amplitude) {
  if (!std::isfinite(amplitude) || amplitude <= 1e-6) {
    return kMinDecibels;
  }
  const double db = 20.0 * std::log10(amplitude);
  if (!std::isfinite(db)) {
    return kMinDecibels;
  }
  return std::clamp(db, kMinDecibels, kMaxDecibels);
}

/**
 * @brief Clamps an arbitrary dBFS measurement (e.g. from AVAudioRecorder) into [-120.0, 0.0].
 */
inline double ClampDecibels(double db) {
  if (!std::isfinite(db)) {
    return kMinDecibels;
  }
  return std::clamp(db, kMinDecibels, kMaxDecibels);
}

/**
 * @brief Computes peak and RMS dBFS levels over signed 16-bit PCM samples.
 */
inline AudioMeterReading ComputePcm16Meter(const int16_t* samples, size_t count) {
  AudioMeterReading reading;
  if (!samples || count == 0) {
    return reading;
  }
  double peak = 0.0;
  double sum_sq = 0.0;
  constexpr double kScale = 1.0 / 32768.0;
  for (size_t i = 0; i < count; ++i) {
    const double normalized = static_cast<double>(samples[i]) * kScale;
    const double abs_val = std::abs(normalized);
    if (abs_val > peak) {
      peak = abs_val;
    }
    sum_sq += normalized * normalized;
  }
  const double rms = std::sqrt(sum_sq / static_cast<double>(count));
  reading.peak_db = LinearAmplitudeToDb(peak);
  reading.rms_db = LinearAmplitudeToDb(rms);
  return reading;
}

/**
 * @brief Incremental meter accumulator used by the consumer thread across chunk boundaries.
 */
class MeterAccumulator {
 public:
  void Reset() {
    peak_ = 0.0;
    sum_sq_ = 0.0;
    sample_count_ = 0;
  }

  void Feed(const int16_t* samples, size_t count) {
    if (!samples || count == 0) {
      return;
    }
    constexpr double kScale = 1.0 / 32768.0;
    for (size_t i = 0; i < count; ++i) {
      const double normalized = static_cast<double>(samples[i]) * kScale;
      const double abs_val = std::abs(normalized);
      if (abs_val > peak_) {
        peak_ = abs_val;
      }
      sum_sq_ += normalized * normalized;
    }
    sample_count_ += count;
  }

  size_t SampleCount() const { return sample_count_; }

  AudioMeterReading TakeReading() {
    AudioMeterReading reading;
    if (sample_count_ > 0) {
      const double rms = std::sqrt(sum_sq_ / static_cast<double>(sample_count_));
      reading.peak_db = LinearAmplitudeToDb(peak_);
      reading.rms_db = LinearAmplitudeToDb(rms);
    }
    Reset();
    return reading;
  }

 private:
  double peak_ = 0.0;
  double sum_sq_ = 0.0;
  size_t sample_count_ = 0;
};

/**
 * @brief Encodes signed 16-bit little-endian PCM samples to Base64 without a data URI prefix.
 */
inline std::string EncodePcm16Base64(const int16_t* samples, size_t sample_count) {
  if (!samples || sample_count == 0) {
    return {};
  }
  return nativeapi::detail::Base64(reinterpret_cast<const unsigned char*>(samples),
                                   sample_count * sizeof(int16_t));
}

/**
 * @brief Wait-free Single-Producer Single-Consumer (SPSC) ring buffer for PCM16 samples.
 *
 * Pre-allocated via Reset() BEFORE starting the real-time audio stream.
 * Push() is strictly lock-free, wait-free, allocation-free, and noexcept so it is safe to call
 * directly from OS high-priority real-time audio callbacks (CoreAudio/AVAudioEngine, AAudio,
 * OHAudio, WASAPI, PulseAudio/ALSA).
 */
class SpscPcmRingBuffer {
 public:
  explicit SpscPcmRingBuffer(size_t min_capacity_samples = 65536) { Reset(min_capacity_samples); }

  /**
   * @brief Reallocates (if needed) to a power-of-two capacity >= min_capacity_samples and resets indices.
   * Must only be called when neither producer nor consumer is running.
   */
  void Reset(size_t min_capacity_samples) {
    size_t cap = 1024;
    const size_t target = std::max<size_t>(min_capacity_samples, 1024);
    while (cap < target && cap < (size_t{1} << 26)) {
      cap <<= 1;
    }
    buffer_.assign(cap, 0);
    capacity_ = cap;
    mask_ = cap - 1;
    write_pos_.store(0, std::memory_order_relaxed);
    read_pos_.store(0, std::memory_order_relaxed);
    dropped_samples_.store(0, std::memory_order_relaxed);
  }

  /**
   * @brief Pushes up to @p count samples into the ring buffer from the producer thread.
   * Never allocates, never blocks, never locks. Samples that do not fit are counted in
   * DroppedSamples() rather than blocking the real-time audio thread.
   * @return Number of samples actually written.
   */
  size_t Push(const int16_t* samples, size_t count) noexcept {
    if (!samples || count == 0 || capacity_ == 0) {
      return 0;
    }
    const size_t w = write_pos_.load(std::memory_order_relaxed);
    const size_t r = read_pos_.load(std::memory_order_acquire);
    const size_t used = w - r;
    const size_t avail = (used < capacity_) ? (capacity_ - used) : 0;
    const size_t to_write = (count < avail) ? count : avail;

    if (to_write < count) {
      dropped_samples_.fetch_add(static_cast<uint64_t>(count - to_write),
                                 std::memory_order_relaxed);
    }
    if (to_write == 0) {
      return 0;
    }

    const size_t idx = w & mask_;
    const size_t first = std::min(to_write, capacity_ - idx);
    std::memcpy(buffer_.data() + idx, samples, first * sizeof(int16_t));
    const size_t second = to_write - first;
    if (second > 0) {
      std::memcpy(buffer_.data(), samples + first, second * sizeof(int16_t));
    }

    write_pos_.store(w + to_write, std::memory_order_release);
    return to_write;
  }

  /**
   * @brief Pops up to @p max_count samples from the ring buffer on the consumer thread.
   * @return Number of samples actually read.
   */
  size_t Pop(int16_t* out, size_t max_count) noexcept {
    if (!out || max_count == 0 || capacity_ == 0) {
      return 0;
    }
    const size_t r = read_pos_.load(std::memory_order_relaxed);
    const size_t w = write_pos_.load(std::memory_order_acquire);
    const size_t avail = w - r;
    const size_t to_read = (max_count < avail) ? max_count : avail;
    if (to_read == 0) {
      return 0;
    }

    const size_t idx = r & mask_;
    const size_t first = std::min(to_read, capacity_ - idx);
    std::memcpy(out, buffer_.data() + idx, first * sizeof(int16_t));
    const size_t second = to_read - first;
    if (second > 0) {
      std::memcpy(out + first, buffer_.data(), second * sizeof(int16_t));
    }

    read_pos_.store(r + to_read, std::memory_order_release);
    return to_read;
  }

  /** @brief Discards all currently unread samples from the consumer side. */
  void ClearConsumer() noexcept {
    const size_t w = write_pos_.load(std::memory_order_acquire);
    read_pos_.store(w, std::memory_order_release);
  }

  size_t Capacity() const noexcept { return capacity_; }

  size_t AvailableRead() const noexcept {
    const size_t w = write_pos_.load(std::memory_order_acquire);
    const size_t r = read_pos_.load(std::memory_order_acquire);
    return w - r;
  }

  size_t AvailableWrite() const noexcept {
    const size_t used = AvailableRead();
    return (used < capacity_) ? (capacity_ - used) : 0;
  }

  uint64_t DroppedSamples() const noexcept {
    return dropped_samples_.load(std::memory_order_relaxed);
  }

 private:
  std::vector<int16_t> buffer_;
  size_t capacity_ = 0;
  size_t mask_ = 0;

  alignas(64) std::atomic<size_t> write_pos_{0};
  alignas(64) std::atomic<size_t> read_pos_{0};
  alignas(64) std::atomic<uint64_t> dropped_samples_{0};
};

/**
 * @brief Deletes a file at a UTF-8 path, ignoring missing-file errors.
 */
inline bool RemoveUtf8File(const std::string& path) {
  if (path.empty()) {
    return false;
  }
#if defined(_WIN32)
  const int wide_len =
      MultiByteToWideChar(CP_UTF8, 0, path.c_str(), static_cast<int>(path.size()), nullptr, 0);
  if (wide_len <= 0) {
    return false;
  }
  std::wstring wide(static_cast<size_t>(wide_len), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, path.c_str(), static_cast<int>(path.size()), wide.data(),
                      wide_len);
  return DeleteFileW(wide.c_str()) != 0;
#else
  return std::remove(path.c_str()) == 0;
#endif
}

/**
 * @brief Streaming 16-bit signed little-endian PCM RIFF/WAVE file writer.
 *
 * Writes a placeholder 44-byte RIFF header on Open(), streams PCM16 chunks in WriteSamples(),
 * and patches the RIFF and data chunk sizes on Finalize(). Supports AbortAndDelete() for
 * slide-to-cancel semantics.
 */
class StreamingWavWriter {
 public:
  StreamingWavWriter() = default;
  ~StreamingWavWriter() { CloseHandleOnly(); }

  StreamingWavWriter(const StreamingWavWriter&) = delete;
  StreamingWavWriter& operator=(const StreamingWavWriter&) = delete;

  bool Open(const std::string& path, int sample_rate, int channels) {
    CloseHandleOnly();
    if (path.empty() || sample_rate <= 0 || (channels != 1 && channels != 2)) {
      return false;
    }

    FILE* fp = OpenUtf8Write(path);
    if (!fp) {
      return false;
    }

    uint8_t header[44];
    WriteWavHeader(header, static_cast<uint32_t>(sample_rate), static_cast<uint16_t>(channels), 0);
    if (std::fwrite(header, 1, sizeof(header), fp) != sizeof(header)) {
      std::fclose(fp);
      RemoveUtf8File(path);
      return false;
    }

    file_ = fp;
    path_ = path;
    sample_rate_ = sample_rate;
    channels_ = channels;
    data_bytes_ = 0;
    return true;
  }

  bool WriteSamples(const int16_t* samples, size_t sample_count) {
    if (!file_ || (!samples && sample_count > 0)) {
      return false;
    }
    if (sample_count == 0) {
      return true;
    }
    const uint64_t byte_count = static_cast<uint64_t>(sample_count) * sizeof(int16_t);
    constexpr uint64_t kMaxWavDataBytes = uint64_t{0xFFFFFFFFu} - 36u;
    if (data_bytes_ > kMaxWavDataBytes || byte_count > (kMaxWavDataBytes - data_bytes_)) {
      return false;
    }
    if (std::fwrite(samples, sizeof(int16_t), sample_count, file_) != sample_count) {
      return false;
    }
    data_bytes_ += byte_count;
    return true;
  }

  bool Finalize() {
    if (!file_) {
      return false;
    }
    const uint32_t data_size = static_cast<uint32_t>(data_bytes_);
    const uint32_t riff_size = 36u + data_size;

    uint8_t riff_le[4];
    uint8_t data_le[4];
    PutU32LE(riff_le, riff_size);
    PutU32LE(data_le, data_size);

    bool ok = true;
    if (std::fseek(file_, 4, SEEK_SET) != 0 || std::fwrite(riff_le, 1, 4, file_) != 4) {
      ok = false;
    }
    if (ok && (std::fseek(file_, 40, SEEK_SET) != 0 || std::fwrite(data_le, 1, 4, file_) != 4)) {
      ok = false;
    }
    if (std::fflush(file_) != 0) {
      ok = false;
    }
    if (std::fclose(file_) != 0) {
      ok = false;
    }
    file_ = nullptr;
    return ok;
  }

  void AbortAndDelete() {
    CloseHandleOnly();
    if (!path_.empty()) {
      RemoveUtf8File(path_);
      path_.clear();
    }
    data_bytes_ = 0;
  }

  bool IsOpen() const { return file_ != nullptr; }
  const std::string& Path() const { return path_; }
  uint64_t DataBytesWritten() const { return data_bytes_; }

  double DurationSeconds() const {
    if (sample_rate_ <= 0 || channels_ <= 0) {
      return 0.0;
    }
    const double bytes_per_sec = static_cast<double>(sample_rate_) * channels_ * sizeof(int16_t);
    return static_cast<double>(data_bytes_) / bytes_per_sec;
  }

  static void WriteWavHeader(uint8_t header[44],
                             uint32_t sample_rate,
                             uint16_t channels,
                             uint32_t data_bytes) {
    const uint16_t bits_per_sample = 16;
    const uint16_t block_align = static_cast<uint16_t>(channels * (bits_per_sample / 8));
    const uint32_t byte_rate = sample_rate * block_align;
    const uint32_t riff_size = 36u + data_bytes;

    std::memcpy(header + 0, "RIFF", 4);
    PutU32LE(header + 4, riff_size);
    std::memcpy(header + 8, "WAVE", 4);
    std::memcpy(header + 12, "fmt ", 4);
    PutU32LE(header + 16, 16u);
    PutU16LE(header + 20, 1u);  // PCM
    PutU16LE(header + 22, channels);
    PutU32LE(header + 24, sample_rate);
    PutU32LE(header + 28, byte_rate);
    PutU16LE(header + 32, block_align);
    PutU16LE(header + 34, bits_per_sample);
    std::memcpy(header + 36, "data", 4);
    PutU32LE(header + 40, data_bytes);
  }

 private:
  static void PutU16LE(uint8_t* dst, uint16_t v) {
    dst[0] = static_cast<uint8_t>(v & 0xFFu);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
  }

  static void PutU32LE(uint8_t* dst, uint32_t v) {
    dst[0] = static_cast<uint8_t>(v & 0xFFu);
    dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    dst[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    dst[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
  }

  static FILE* OpenUtf8Write(const std::string& path) {
#if defined(_WIN32)
    const int wide_len =
        MultiByteToWideChar(CP_UTF8, 0, path.c_str(), static_cast<int>(path.size()), nullptr, 0);
    if (wide_len <= 0) {
      return nullptr;
    }
    std::wstring wide(static_cast<size_t>(wide_len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), static_cast<int>(path.size()), wide.data(),
                        wide_len);
    FILE* fp = nullptr;
    if (_wfopen_s(&fp, wide.c_str(), L"wb") != 0) {
      return nullptr;
    }
    return fp;
#else
    return std::fopen(path.c_str(), "wb");
#endif
  }

  void CloseHandleOnly() {
    if (file_) {
      std::fclose(file_);
      file_ = nullptr;
    }
  }

  FILE* file_ = nullptr;
  std::string path_;
  int sample_rate_ = 0;
  int channels_ = 0;
  uint64_t data_bytes_ = 0;
};

/**
 * @brief Validates AudioFileRecordOptions before starting platform capture.
 */
inline bool ValidateFileRecordOptions(const AudioFileRecordOptions& options) {
  if (options.output_path.empty()) {
    return false;
  }
  if (options.sample_rate < 8000 || options.sample_rate > 192000) {
    return false;
  }
  if (options.channels < 1 || options.channels > 2) {
    return false;
  }
  if (options.bit_rate < 8000 || options.bit_rate > 512000) {
    return false;
  }
  if (options.meter_interval_ms < 0) {
    return false;
  }
  return true;
}

/**
 * @brief Validates AudioStreamRecordOptions before starting platform capture.
 */
inline bool ValidateStreamRecordOptions(const AudioStreamRecordOptions& options) {
  if (options.sample_rate < 8000 || options.sample_rate > 192000) {
    return false;
  }
  if (options.channels < 1 || options.channels > 2) {
    return false;
  }
  if (options.frame_duration_ms < 5 || options.frame_duration_ms > 2000) {
    return false;
  }
  if (options.meter_interval_ms < 0) {
    return false;
  }
  return true;
}

}  // namespace nativeapi::audio_recorder_dsp
