#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../src/audio_recorder.h"
#include "../src/audio_recorder_dsp.h"
#include "../src/audio_recorder_impl.h"
#include "../src/capi/audio_recorder_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/foundation/handle_table.h"
#include "../src/foundation/id_allocator.h"

namespace {

int g_checks = 0;

void Check(bool condition, const char* message) {
  ++g_checks;
  if (!condition) {
    std::cerr << "FAIL: " << message << std::endl;
    std::exit(1);
  }
}

uint16_t ReadU16LE(const uint8_t* p) {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t ReadU32LE(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

bool FileExists(const std::string& path) {
  std::error_code ec;
  return std::filesystem::exists(std::filesystem::u8path(path), ec);
}

std::string TempPath(const char* name) {
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
#if defined(_WIN32)
  const char* tmp = std::getenv("TEMP");
  std::string dir = tmp ? tmp : ".";
  return dir + "\\" + name + "_" + std::to_string(stamp) + ".wav";
#else
  return std::string("/tmp/") + name + "_" + std::to_string(stamp) + ".wav";
#endif
}

std::mutex g_queue_mutex;
std::vector<std::function<void()>> g_queued;

void Drain() {
  for (;;) {
    std::vector<std::function<void()>> batch;
    {
      std::lock_guard<std::mutex> lock(g_queue_mutex);
      batch.swap(g_queued);
    }
    if (batch.empty()) {
      return;
    }
    for (auto& fn : batch) {
      fn();
    }
  }
}

struct CListenerCapture {
  int event_count = 0;
  int release_count = 0;
};

void OnCEvent(const native_audio_recorder_event_t* event, void* user_data) {
  if (!event || !user_data) {
    return;
  }
  ++static_cast<CListenerCapture*>(user_data)->event_count;
}

void ReleaseCListenerCapture(void* user_data) {
  if (!user_data) {
    return;
  }
  ++static_cast<CListenerCapture*>(user_data)->release_count;
}

// ---------------------------------------------------------------------------
// 1. IdTypeTag 51 & HandleTable type safety
// ---------------------------------------------------------------------------
void TestIdTypeTagAndHandleTable() {
  using namespace nativeapi;
  static_assert(IdTypeTag<AudioRecorder>::value == 51, "AudioRecorder must occupy IdTypeTag slot 51");

  const auto id = IdAllocator::Allocate<AudioRecorder>();
  Check(IdAllocator::IsValid(id), "AudioRecorder allocated ID is valid");
  Check(IdAllocator::GetType(id) == 51u, "AudioRecorder ID carries type tag 51");

  auto rec = std::make_shared<AudioRecorder>();
  const auto handle = HandleTable::GetInstance().Insert(rec);
  Check(handle != kInvalidHandle, "HandleTable inserts AudioRecorder");
  Check(HandleTable::GetInstance().Resolve<AudioRecorder>(handle) == rec,
        "HandleTable resolves AudioRecorder handle");
  Check(HandleTable::GetInstance().Resolve<Window>(handle) == nullptr,
        "HandleTable rejects type-confused AudioRecorder handle as Window");
  Check(HandleTable::GetInstance().Release(handle), "HandleTable releases AudioRecorder handle");
  Check(HandleTable::GetInstance().Resolve<AudioRecorder>(handle) == nullptr,
        "Released AudioRecorder handle no longer resolves");
}

// ---------------------------------------------------------------------------
// 2. Lock-free SPSC ring buffer (wraparound, drop counter, multithreaded stress)
// ---------------------------------------------------------------------------
void TestSpscRingBuffer() {
  using namespace nativeapi::audio_recorder_dsp;

  // Single-threaded wraparound & overflow accounting.
  SpscPcmRingBuffer rb(1024);
  Check(rb.Capacity() == 1024, "ring buffer rounds to power-of-two capacity 1024");
  Check(rb.AvailableRead() == 0 && rb.AvailableWrite() == 1024, "initial ring buffer empty");

  std::vector<int16_t> in(700);
  for (size_t i = 0; i < in.size(); ++i) {
    in[i] = static_cast<int16_t>(i);
  }
  Check(rb.Push(in.data(), in.size()) == 700, "push 700 samples");
  Check(rb.AvailableRead() == 700 && rb.AvailableWrite() == 324, "available counts after push");

  // Push 500 more -> 324 accepted, 176 dropped.
  std::vector<int16_t> overflow_chunk(500, 42);
  Check(rb.Push(overflow_chunk.data(), overflow_chunk.size()) == 324,
        "partial push when near full");
  Check(rb.DroppedSamples() == 176, "drop counter tracks exact overflow sample count");

  std::vector<int16_t> out(600);
  Check(rb.Pop(out.data(), out.size()) == 600, "pop 600 samples");
  for (size_t i = 0; i < 600; ++i) {
    Check(out[i] == static_cast<int16_t>(i), "FIFO order preserved before wraparound");
  }

  // Push across wrap boundary.
  std::vector<int16_t> wrap(500);
  for (size_t i = 0; i < wrap.size(); ++i) {
    wrap[i] = static_cast<int16_t>(1000 + i);
  }
  Check(rb.Push(wrap.data(), wrap.size()) == 500, "push 500 across wrap boundary");
  std::vector<int16_t> drain(924);
  Check(rb.Pop(drain.data(), drain.size()) == 924, "pop remaining 924 samples across wrap");
  for (size_t i = 0; i < 100; ++i) {
    Check(drain[i] == static_cast<int16_t>(600 + i), "tail of first chunk intact");
  }
  for (size_t i = 0; i < 324; ++i) {
    Check(drain[100 + i] == 42, "partial overflow chunk intact");
  }
  for (size_t i = 0; i < 500; ++i) {
    Check(drain[424 + i] == static_cast<int16_t>(1000 + i), "wrapped chunk intact");
  }

  // Multithreaded SPSC stress test: 1,000,000 samples with no drops (large buffer) + strict order.
  SpscPcmRingBuffer mt_rb(65536);
  constexpr uint64_t kTotalSamples = 1000000;
  std::atomic<bool> producer_done{false};
  std::atomic<uint64_t> consumer_received{0};
  std::atomic<bool> data_corrupted{false};

  std::thread consumer([&]() {
    std::vector<int16_t> buf(1024);
    uint64_t expected_seq = 0;
    while (true) {
      const size_t n = mt_rb.Pop(buf.data(), buf.size());
      if (n > 0) {
        for (size_t i = 0; i < n; ++i) {
          const int16_t expected = static_cast<int16_t>((expected_seq * 17u) & 0x7FFFu);
          if (buf[i] != expected) {
            data_corrupted.store(true, std::memory_order_relaxed);
          }
          ++expected_seq;
        }
        consumer_received.fetch_add(n, std::memory_order_relaxed);
      } else if (producer_done.load(std::memory_order_acquire)) {
        if (mt_rb.AvailableRead() == 0) {
          break;
        }
      } else {
        std::this_thread::yield();
      }
    }
  });

  std::thread producer([&]() {
    std::vector<int16_t> burst(257);
    uint64_t seq = 0;
    while (seq < kTotalSamples) {
      const size_t count = static_cast<size_t>(std::min<uint64_t>(burst.size(), kTotalSamples - seq));
      for (size_t i = 0; i < count; ++i) {
        burst[i] = static_cast<int16_t>(((seq + i) * 17u) & 0x7FFFu);
      }
      size_t pushed = 0;
      while (pushed < count) {
        const size_t n = mt_rb.Push(burst.data() + pushed, count - pushed);
        pushed += n;
        if (n == 0) {
          std::this_thread::yield();
        }
      }
      seq += count;
    }
    producer_done.store(true, std::memory_order_release);
  });

  producer.join();
  consumer.join();
  Check(!data_corrupted.load(), "multithreaded SPSC stress had zero corrupted samples");
  Check(consumer_received.load() == kTotalSamples,
        "multithreaded SPSC consumer received all 1,000,000 samples");

  // Multithreaded deliberate overflow drop-counter accounting test.
  SpscPcmRingBuffer small_rb(1024);
  constexpr uint64_t kAttempted = 200000;
  std::atomic<bool> small_done{false};
  std::atomic<uint64_t> small_popped{0};
  std::atomic<uint64_t> small_pushed{0};

  std::thread slow_consumer([&]() {
    std::vector<int16_t> buf(256);
    while (!small_done.load(std::memory_order_acquire) || small_rb.AvailableRead() > 0) {
      const size_t n = small_rb.Pop(buf.data(), buf.size());
      small_popped.fetch_add(n, std::memory_order_relaxed);
      if (n == 0) {
        std::this_thread::yield();
      }
    }
  });
  std::thread fast_producer([&]() {
    std::vector<int16_t> burst(512, 1234);
    uint64_t rem = kAttempted;
    while (rem > 0) {
      const size_t chunk = static_cast<size_t>(std::min<uint64_t>(burst.size(), rem));
      small_pushed.fetch_add(small_rb.Push(burst.data(), chunk), std::memory_order_relaxed);
      rem -= chunk;
    }
    small_done.store(true, std::memory_order_release);
  });
  fast_producer.join();
  slow_consumer.join();
  Check(small_pushed.load() + small_rb.DroppedSamples() == kAttempted,
        "pushed + dropped == total attempted under concurrent overflow");
  Check(small_popped.load() == small_pushed.load(),
        "consumer drained exact number of pushed samples");
}

// ---------------------------------------------------------------------------
// 3. Peak / RMS dBFS metering math
// ---------------------------------------------------------------------------
void TestMeterMath() {
  using namespace nativeapi::audio_recorder_dsp;

  // Silence.
  std::vector<int16_t> silence(1024, 0);
  auto m_sil = ComputePcm16Meter(silence.data(), silence.size());
  Check(m_sil.peak_db == -120.0 && m_sil.rms_db == -120.0, "silence yields -120 dBFS");

  // Full-scale negative peak (-32768 -> 1.0 -> 0.0 dBFS).
  std::vector<int16_t> full_scale(256, -32768);
  auto m_fs = ComputePcm16Meter(full_scale.data(), full_scale.size());
  Check(std::abs(m_fs.peak_db - 0.0) < 1e-6 && std::abs(m_fs.rms_db - 0.0) < 1e-6,
        "full-scale DC -32768 yields 0.0 dBFS peak and RMS");

  // Half-scale 1 kHz sine wave @ 16 kHz (exact integer number of periods = 100 periods).
  constexpr size_t kSineSamples = 1600;
  std::vector<int16_t> sine(kSineSamples);
  constexpr double kPi = 3.14159265358979323846;
  for (size_t i = 0; i < kSineSamples; ++i) {
    const double phase = 2.0 * kPi * 1000.0 * static_cast<double>(i) / 16000.0;
    sine[i] = static_cast<int16_t>(std::round(0.5 * 32767.0 * std::sin(phase)));
  }
  auto m_sine = ComputePcm16Meter(sine.data(), sine.size());
  // Expected: peak ~ 20*log10(0.5) = -6.02 dBFS, rms ~ 20*log10(0.5 / sqrt(2)) = -9.03 dBFS.
  Check(std::abs(m_sine.peak_db - (-6.0206)) < 0.05, "half-scale sine peak ~ -6.02 dBFS");
  Check(std::abs(m_sine.rms_db - (-9.0309)) < 0.05, "half-scale sine RMS ~ -9.03 dBFS");
  Check(m_sine.peak_db >= m_sine.rms_db, "peak dBFS >= RMS dBFS");

  // Incremental MeterAccumulator matches single-shot calculation.
  MeterAccumulator acc;
  acc.Feed(sine.data(), 333);
  acc.Feed(sine.data() + 333, 667);
  acc.Feed(sine.data() + 1000, 600);
  Check(acc.SampleCount() == kSineSamples, "MeterAccumulator sample count matches");
  auto m_acc = acc.TakeReading();
  Check(std::abs(m_acc.peak_db - m_sine.peak_db) < 1e-9 &&
            std::abs(m_acc.rms_db - m_sine.rms_db) < 1e-9,
        "MeterAccumulator matches ComputePcm16Meter across chunk boundaries");
  Check(acc.SampleCount() == 0, "MeterAccumulator resets after TakeReading");

  // Edge cases: NaN, +/-inf, extreme values clamped to [-120.0, 0.0].
  Check(ClampDecibels(std::numeric_limits<double>::quiet_NaN()) == -120.0, "NaN clamps to -120");
  Check(ClampDecibels(-200.0) == -120.0, "-200 dBFS clamps to -120");
  Check(ClampDecibels(12.0) == 0.0, "+12 dBFS clamps to 0.0");
  Check(LinearAmplitudeToDb(-1.0) == -120.0, "negative amplitude clamps to -120");
  Check(LinearAmplitudeToDb(2.0) == 0.0, "amplitude > 1.0 clamps to 0.0");
}

// ---------------------------------------------------------------------------
// 4. Streaming WAV writer header patching + round-trip + AbortAndDelete
// ---------------------------------------------------------------------------
void TestStreamingWavWriter() {
  using namespace nativeapi::audio_recorder_dsp;

  const std::string wav_path = TempPath("nativeapi_wav_roundtrip");
  StreamingWavWriter writer;
  Check(writer.Open(wav_path, 16000, 1), "StreamingWavWriter opens file");
  Check(writer.IsOpen(), "writer is open");

  constexpr size_t kTotal = 16000;
  std::vector<int16_t> samples(kTotal);
  for (size_t i = 0; i < kTotal; ++i) {
    samples[i] = static_cast<int16_t>((i * 131u) % 65535u - 32768);
  }
  // Write in uneven chunks.
  size_t pos = 0;
  while (pos < kTotal) {
    const size_t step = std::min<size_t>(1021, kTotal - pos);
    Check(writer.WriteSamples(samples.data() + pos, step), "WriteSamples succeeds");
    pos += step;
  }
  Check(writer.DataBytesWritten() == kTotal * 2, "DataBytesWritten == 32000");
  Check(std::abs(writer.DurationSeconds() - 1.0) < 1e-9, "DurationSeconds == 1.0");
  Check(writer.Finalize(), "Finalize patches RIFF and data headers");
  Check(!writer.IsOpen(), "writer closed after Finalize");

  // Read back and verify RIFF/WAVE header + payload byte-for-byte.
  std::ifstream in(wav_path, std::ios::binary | std::ios::ate);
  Check(in.good(), "finalized WAV file readable");
  const auto file_size = static_cast<size_t>(in.tellg());
  Check(file_size == 44 + kTotal * 2, "WAV file size == 44 + data_bytes");
  in.seekg(0, std::ios::beg);
  std::vector<uint8_t> raw(file_size);
  in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(file_size));
  in.close();

  Check(std::memcmp(raw.data() + 0, "RIFF", 4) == 0, "RIFF chunk ID");
  Check(ReadU32LE(raw.data() + 4) == 36u + kTotal * 2u, "RIFF chunk size patched");
  Check(std::memcmp(raw.data() + 8, "WAVE", 4) == 0, "WAVE format");
  Check(std::memcmp(raw.data() + 12, "fmt ", 4) == 0, "fmt subchunk ID");
  Check(ReadU32LE(raw.data() + 16) == 16u, "PCM fmt size == 16");
  Check(ReadU16LE(raw.data() + 20) == 1u, "audio format == 1 (PCM)");
  Check(ReadU16LE(raw.data() + 22) == 1u, "channels == 1");
  Check(ReadU32LE(raw.data() + 24) == 16000u, "sample rate == 16000");
  Check(ReadU32LE(raw.data() + 28) == 32000u, "byte rate == 32000");
  Check(ReadU16LE(raw.data() + 32) == 2u, "block align == 2");
  Check(ReadU16LE(raw.data() + 34) == 16u, "bits per sample == 16");
  Check(std::memcmp(raw.data() + 36, "data", 4) == 0, "data subchunk ID");
  Check(ReadU32LE(raw.data() + 40) == kTotal * 2u, "data chunk size patched");
  Check(std::memcmp(raw.data() + 44, samples.data(), kTotal * 2) == 0,
        "PCM16 sample payload matches bit-for-bit");

  RemoveUtf8File(wav_path);
  Check(!FileExists(wav_path), "cleanup removed WAV roundtrip file");

  // AbortAndDelete deletes partial output file.
  const std::string cancel_path = TempPath("nativeapi_wav_cancel");
  StreamingWavWriter cancel_writer;
  Check(cancel_writer.Open(cancel_path, 44100, 2), "open cancel WAV file");
  Check(cancel_writer.WriteSamples(samples.data(), 512), "write partial samples");
  Check(FileExists(cancel_path), "partial WAV file exists before AbortAndDelete");
  cancel_writer.AbortAndDelete();
  Check(!cancel_writer.IsOpen(), "cancel_writer closed");
  Check(!FileExists(cancel_path), "AbortAndDelete removed partial file");
}

// ---------------------------------------------------------------------------
// 5. PcmConsumerSession end-to-end pipeline (stream + WAV + cancel)
// ---------------------------------------------------------------------------
void TestPcmConsumerPipeline() {
  using namespace nativeapi::audio_recorder_internal;

  // Stream mode: 16 kHz mono, 40 ms frames (640 samples -> 1280 bytes -> 1708 base64 chars),
  // 60 ms metering interval.
  {
    auto session = std::make_shared<PcmConsumerSession>();
    PcmConsumerSession::Config cfg;
    cfg.sample_rate = 16000;
    cfg.channels = 1;
    cfg.frame_duration_ms = 40;
    cfg.meter_interval_ms = 60;
    cfg.stream_samples = true;

    std::mutex cb_mutex;
    int total_frames = 0;
    int chunk_count = 0;
    int meter_count = 0;
    bool all_meters_in_range = true;
    bool all_b64_valid = true;

    PcmConsumerSession::Callbacks cbs;
    cbs.on_samples = [&](std::string b64, int sr, int ch, int frames) {
      std::lock_guard<std::mutex> lk(cb_mutex);
      ++chunk_count;
      total_frames += frames;
      if (sr != 16000 || ch != 1 || frames <= 0) {
        all_b64_valid = false;
      }
      const size_t expected_b64_len = ((static_cast<size_t>(frames) * 2u + 2u) / 3u) * 4u;
      if (b64.size() != expected_b64_len) {
        all_b64_valid = false;
      }
    };
    cbs.on_meter = [&](double peak_db, double rms_db) {
      std::lock_guard<std::mutex> lk(cb_mutex);
      ++meter_count;
      if (peak_db < -120.0 || peak_db > 0.0 || rms_db < -120.0 || rms_db > 0.0 ||
          peak_db < rms_db - 1e-6) {
        all_meters_in_range = false;
      }
    };

    Check(session->Start(cfg, std::move(cbs)), "PcmConsumerSession stream Start succeeds");

    // Simulate real-time producer pushing 16,000 samples (1.0 second) in 160-sample bursts.
    std::vector<int16_t> burst(160);
    for (int b = 0; b < 100; ++b) {
      for (size_t i = 0; i < burst.size(); ++i) {
        const double t = static_cast<double>(b * 160 + i) / 16000.0;
        burst[i] = static_cast<int16_t>(std::round(16000.0 * std::sin(2.0 * 3.14159265 * 440.0 * t)));
      }
      Check(session->ring_buffer.Push(burst.data(), burst.size()) == burst.size(),
            "producer burst pushed into SPSC ring");
    }

    Check(session->StopAndJoin(false), "PcmConsumerSession stream StopAndJoin succeeds");
    Check(total_frames == 16000, "stream emitted all 16,000 frames");
    Check(chunk_count == 25, "1.0s @ 40ms frames produces 25 chunks");
    Check(all_b64_valid, "all emitted Base64 sample chunks have exact expected length");
    Check(meter_count >= 15 && all_meters_in_range, "meter events emitted in [-120, 0] dBFS");
    Check(std::abs(session->GetDurationSeconds() - 1.0) < 1e-6, "stream duration == 1.0s");
  }

  // WAV cancel mode deletes partial output file.
  {
    const std::string cancel_wav = TempPath("nativeapi_pipeline_cancel");
    auto session = std::make_shared<PcmConsumerSession>();
    PcmConsumerSession::Config cfg;
    cfg.sample_rate = 16000;
    cfg.channels = 1;
    cfg.frame_duration_ms = 40;
    cfg.meter_interval_ms = 0;
    cfg.stream_samples = false;
    cfg.wav_output_path = cancel_wav;
    Check(session->Start(cfg, {}), "PcmConsumerSession WAV Start succeeds");
    std::vector<int16_t> samples(1600, 1000);
    session->ring_buffer.Push(samples.data(), samples.size());
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    Check(session->StopAndJoin(true), "PcmConsumerSession cancel StopAndJoin succeeds");
    Check(!FileExists(cancel_wav), "cancelled WAV pipeline deleted partial file");
  }
}

// ---------------------------------------------------------------------------
// 6. AudioRecorder state machine, event objects, and C ABI lifecycle
// ---------------------------------------------------------------------------
void TestStateMachineAndCAbi() {
  using namespace nativeapi;

  const auto ui_thread = std::this_thread::get_id();
  SetMainThreadDispatcher(
      [](std::function<void()> fn) {
        std::lock_guard<std::mutex> lock(g_queue_mutex);
        g_queued.push_back(std::move(fn));
        return true;
      },
      [ui_thread] { return std::this_thread::get_id() == ui_thread; });

  // Capability parity between C++ and C ABI.
  Check(AudioRecorder::IsSupported() == native_audio_recorder_is_supported(),
        "IsSupported matches C ABI");
  Check(AudioRecorder::IsFormatSupported(AudioRecordFormat::AacM4a) ==
            native_audio_recorder_is_format_supported(NATIVE_AUDIO_RECORD_FORMAT_AAC_M4A),
        "IsFormatSupported(AacM4a) matches C ABI");
  Check(AudioRecorder::IsFormatSupported(AudioRecordFormat::WavPcm16) ==
            native_audio_recorder_is_format_supported(NATIVE_AUDIO_RECORD_FORMAT_WAV_PCM16),
        "IsFormatSupported(WavPcm16) matches C ABI");
  Check(AudioRecorder::IsFormatSupported(AudioRecordFormat::OpusOgg) ==
            native_audio_recorder_is_format_supported(NATIVE_AUDIO_RECORD_FORMAT_OPUS_OGG),
        "IsFormatSupported(OpusOgg) matches C ABI");

#if defined(__APPLE__)
  Check(AudioRecorder::IsSupported(), "macOS AudioRecorder::IsSupported() is true");
  Check(AudioRecorder::IsFormatSupported(AudioRecordFormat::AacM4a),
        "macOS supports AacM4a");
  Check(AudioRecorder::IsFormatSupported(AudioRecordFormat::WavPcm16),
        "macOS supports WavPcm16");
  Check(!AudioRecorder::IsFormatSupported(AudioRecordFormat::OpusOgg),
        "macOS truthfully reports OpusOgg unsupported");
#endif

  // Default state & invalid transitions.
  AudioRecorder recorder;
  Check(recorder.GetState() == AudioRecorderState::Idle, "initial state is Idle");
  Check(!recorder.IsActive(), "initial IsActive is false");
  Check(recorder.GetDuration() == 0.0, "initial GetDuration is 0.0");
  Check(!recorder.Pause(), "Pause from Idle returns false");
  Check(!recorder.Resume(), "Resume from Idle returns false");
  Check(!recorder.Stop(), "Stop from Idle returns false");
  Check(!recorder.Cancel(), "Cancel from Idle returns false");

  // Option validation rejects bad parameters without leaving Idle.
  {
    AudioFileRecordOptions bad_file;
    bad_file.output_path = "";  // empty path
    Check(!recorder.StartToFile(bad_file), "empty output_path rejected");

    bad_file.output_path = "/tmp/invalid_sr.m4a";
    bad_file.sample_rate = 100;  // too low
    Check(!recorder.StartToFile(bad_file), "invalid sample_rate rejected");

    bad_file.sample_rate = 44100;
    bad_file.channels = 5;  // invalid channels
    Check(!recorder.StartToFile(bad_file), "invalid channels rejected");

    AudioStreamRecordOptions bad_stream;
    bad_stream.frame_duration_ms = 1;  // too short
    Check(!recorder.StartStream(bad_stream), "too-short frame_duration_ms rejected");
    Check(recorder.GetState() == AudioRecorderState::Idle, "state stays Idle after rejections");
  }

  // Event classes & C ABI event conversion round-trip.
  {
    AudioRecorderStartedEvent started;
    Check(started.GetTypeName() == "AudioRecorderStartedEvent", "Started type name");
    native_audio_recorder_event_t c_ev{};
    Check(to_c_audio_recorder_event(started, &c_ev) &&
              c_ev.type == NATIVE_AUDIO_RECORDER_EVENT_TYPE_STARTED,
          "Started converts to C event");
    free_c_audio_recorder_event(&c_ev);

    AudioRecorderSamplesEvent samples("AQIDBA==", 16000, 1, 640);
    Check(samples.GetPcmBase64() == "AQIDBA==" && samples.GetSampleRate() == 16000 &&
              samples.GetChannels() == 1 && samples.GetFrameCount() == 640,
          "Samples event getters");
    Check(samples.GetTypeName() == "AudioRecorderSamplesEvent", "Samples type name");
    Check(to_c_audio_recorder_event(samples, &c_ev) &&
              c_ev.type == NATIVE_AUDIO_RECORDER_EVENT_TYPE_SAMPLES &&
              std::strcmp(c_ev.data.samples.pcm_base64, "AQIDBA==") == 0 &&
              c_ev.data.samples.sample_rate == 16000 && c_ev.data.samples.channels == 1 &&
              c_ev.data.samples.frame_count == 640,
          "Samples converts to C event");
    free_c_audio_recorder_event(&c_ev);

    AudioRecorderMeterEvent meter(-6.5, -12.25);
    Check(meter.GetPeakDecibels() == -6.5 && meter.GetRmsDecibels() == -12.25,
          "Meter event getters");
    Check(to_c_audio_recorder_event(meter, &c_ev) &&
              c_ev.type == NATIVE_AUDIO_RECORDER_EVENT_TYPE_METER &&
              c_ev.data.meter.peak_decibels == -6.5 && c_ev.data.meter.rms_decibels == -12.25,
          "Meter converts to C event");
    free_c_audio_recorder_event(&c_ev);

    AudioRecorderCompletedEvent completed("/tmp/out.m4a", 10.5);
    Check(completed.GetFilePath() == "/tmp/out.m4a" && completed.GetDuration() == 10.5,
          "Completed event getters");
    Check(to_c_audio_recorder_event(completed, &c_ev) &&
              c_ev.type == NATIVE_AUDIO_RECORDER_EVENT_TYPE_COMPLETED &&
              std::strcmp(c_ev.data.completed.file_path, "/tmp/out.m4a") == 0 &&
              c_ev.data.completed.duration == 10.5,
          "Completed converts to C event");
    free_c_audio_recorder_event(&c_ev);

    AudioRecorderCancelledEvent cancelled;
    Check(cancelled.GetTypeName() == "AudioRecorderCancelledEvent", "Cancelled type name");
    Check(to_c_audio_recorder_event(cancelled, &c_ev) &&
              c_ev.type == NATIVE_AUDIO_RECORDER_EVENT_TYPE_CANCELLED,
          "Cancelled converts to C event");
    free_c_audio_recorder_event(&c_ev);

    AudioRecorderFailedEvent failed("microphone busy");
    Check(failed.GetMessage() == "microphone busy", "Failed event getter");
    Check(to_c_audio_recorder_event(failed, &c_ev) &&
              c_ev.type == NATIVE_AUDIO_RECORDER_EVENT_TYPE_FAILED &&
              std::strcmp(c_ev.data.failed.message, "microphone busy") == 0,
          "Failed converts to C event");
    free_c_audio_recorder_event(&c_ev);
  }

  // C ABI multi-instance handle lifecycle & listener user_data release.
  {
    const native_audio_recorder_t h1 = native_audio_recorder_create();
    const native_audio_recorder_t h2 = native_audio_recorder_create();
    Check(h1 != NATIVE_INVALID_AUDIO_RECORDER && h2 != NATIVE_INVALID_AUDIO_RECORDER && h1 != h2,
          "C ABI creates distinct multi-instance AudioRecorder handles");
    Check(native_audio_recorder_get_state(h1) == NATIVE_AUDIO_RECORDER_STATE_IDLE,
          "C ABI initial state is IDLE");
    Check(!native_audio_recorder_is_active(h1), "C ABI initial is_active is false");
    Check(native_audio_recorder_get_duration(h1) == 0.0, "C ABI initial duration is 0.0");

    CListenerCapture cap;
    const auto lid = native_audio_recorder_add_listener(h1, OnCEvent, &cap, ReleaseCListenerCapture);
    Check(lid != NATIVE_INVALID_LISTENER_ID, "C ABI add_listener succeeds");
    Check(native_audio_recorder_remove_listener(h1, lid), "C ABI remove_listener succeeds");
    Check(!native_audio_recorder_remove_listener(h1, lid), "duplicate remove_listener returns false");
    Drain();
    Check(cap.release_count == 1, "C ABI release_user_data called exactly once");

    native_audio_recorder_free(h1);
    native_audio_recorder_free(h2);
    // Double free and operations on released handle must be safe no-ops.
    native_audio_recorder_free(h1);
    Check(!native_audio_recorder_is_active(h1), "released handle is_active safely returns false");
    Check(native_audio_recorder_get_state(h1) == NATIVE_AUDIO_RECORDER_STATE_IDLE,
          "released handle get_state safely returns IDLE");
  }

  Drain();
  SetMainThreadDispatcher(nullptr, nullptr);
}

}  // namespace

int main() {
  TestIdTypeTagAndHandleTable();
  TestSpscRingBuffer();
  TestMeterMath();
  TestStreamingWavWriter();
  TestPcmConsumerPipeline();
  TestStateMachineAndCAbi();

  std::cout << "audio_recorder_test: PASS (" << g_checks << " checks)" << std::endl;
  return 0;
}
