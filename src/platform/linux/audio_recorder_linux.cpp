#include "../../audio_recorder_impl.h"
#include "../../foundation/log.h"

#include <dlfcn.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace nativeapi {
namespace {

// Minimal ABI definitions for dynamically loaded PulseAudio Simple (`libpulse-simple.so.0`).
struct pa_simple;

enum pa_stream_direction_t {
  PA_STREAM_NODIRECTION = 0,
  PA_STREAM_PLAYBACK = 1,
  PA_STREAM_RECORD = 2,
};

enum pa_sample_format_t {
  PA_SAMPLE_S16LE = 3,
};

struct pa_sample_spec {
  pa_sample_format_t format;
  uint32_t rate;
  uint8_t channels;
};

struct pa_buffer_attr {
  uint32_t maxlength;
  uint32_t tlength;
  uint32_t prebuf;
  uint32_t minreq;
  uint32_t fragsize;
};

struct PulseSimpleLib {
  void* handle = nullptr;
  pa_simple* (*simple_new)(const char*,
                           const char*,
                           pa_stream_direction_t,
                           const char*,
                           const char*,
                           const pa_sample_spec*,
                           const void*,
                           const pa_buffer_attr*,
                           int*) = nullptr;
  int (*simple_read)(pa_simple*, void*, size_t, int*) = nullptr;
  void (*simple_free)(pa_simple*) = nullptr;

  PulseSimpleLib() {
    handle = dlopen("libpulse-simple.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
      return;
    }
    simple_new = reinterpret_cast<decltype(simple_new)>(dlsym(handle, "pa_simple_new"));
    simple_read = reinterpret_cast<decltype(simple_read)>(dlsym(handle, "pa_simple_read"));
    simple_free = reinterpret_cast<decltype(simple_free)>(dlsym(handle, "pa_simple_free"));
  }

  bool Ready() const { return simple_new && simple_read && simple_free; }
};

// Minimal ABI definitions for dynamically loaded ALSA (`libasound.so.2`).
struct snd_pcm_t;
constexpr int kSndPcmStreamCapture = 1;
constexpr int kSndPcmFormatS16Le = 2;
constexpr int kSndPcmAccessRwInterleaved = 3;

struct AlsaLib {
  void* handle = nullptr;
  int (*pcm_open)(snd_pcm_t**, const char*, int, int) = nullptr;
  int (*pcm_set_params)(snd_pcm_t*, int, int, unsigned int, unsigned int, int, unsigned int) =
      nullptr;
  long (*pcm_readi)(snd_pcm_t*, void*, unsigned long) = nullptr;
  int (*pcm_recover)(snd_pcm_t*, int, int) = nullptr;
  int (*pcm_close)(snd_pcm_t*) = nullptr;

  AlsaLib() {
    handle = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
      return;
    }
    pcm_open = reinterpret_cast<decltype(pcm_open)>(dlsym(handle, "snd_pcm_open"));
    pcm_set_params =
        reinterpret_cast<decltype(pcm_set_params)>(dlsym(handle, "snd_pcm_set_params"));
    pcm_readi = reinterpret_cast<decltype(pcm_readi)>(dlsym(handle, "snd_pcm_readi"));
    pcm_recover = reinterpret_cast<decltype(pcm_recover)>(dlsym(handle, "snd_pcm_recover"));
    pcm_close = reinterpret_cast<decltype(pcm_close)>(dlsym(handle, "snd_pcm_close"));
  }

  bool Ready() const { return pcm_open && pcm_set_params && pcm_readi && pcm_recover && pcm_close; }
};

const PulseSimpleLib& GetPulseSimple() {
  static const PulseSimpleLib lib;
  return lib;
}

const AlsaLib& GetAlsa() {
  static const AlsaLib lib;
  return lib;
}

}  // namespace

struct AudioRecorder::Impl::Platform {
  std::shared_ptr<audio_recorder_internal::PcmConsumerSession> pcm_session;
  std::thread capture_thread;
  std::atomic<bool> capture_stop{false};
  std::string output_path;

  void JoinCaptureThread() {
    capture_stop.store(true, std::memory_order_release);
    if (capture_thread.joinable()) {
      if (capture_thread.get_id() == std::this_thread::get_id()) {
        capture_thread.detach();
      } else {
        capture_thread.join();
      }
    }
  }

  bool LaunchLinuxCapture(int sample_rate,
                          int channels,
                          int frame_duration_ms,
                          const std::shared_ptr<audio_recorder_internal::PcmConsumerSession>& session) {
    JoinCaptureThread();
    capture_stop.store(false, std::memory_order_release);

    std::mutex init_mutex;
    std::condition_variable init_cv;
    bool init_done = false;
    bool init_ok = false;

    const auto& pulse = GetPulseSimple();
    const auto& alsa = GetAlsa();
    if (!pulse.Ready() && !alsa.Ready()) {
      return false;
    }

    const size_t chunk_frames = static_cast<size_t>(
        std::clamp<int>((sample_rate * std::clamp(frame_duration_ms, 10, 40)) / 1000, 128, 2048));
    const size_t chunk_samples = chunk_frames * static_cast<size_t>(channels);

    capture_thread = std::thread([&, sample_rate, channels, session, chunk_frames, chunk_samples]() {
      // Pre-allocate read buffer ONCE before entering the capture loop.
      std::vector<int16_t> read_buf(chunk_samples, 0);

      auto signal_init = [&](bool ok) {
        {
          std::lock_guard<std::mutex> lock(init_mutex);
          init_ok = ok;
          init_done = true;
        }
        init_cv.notify_one();
      };

      if (pulse.Ready()) {
        pa_sample_spec spec{};
        spec.format = PA_SAMPLE_S16LE;
        spec.rate = static_cast<uint32_t>(sample_rate);
        spec.channels = static_cast<uint8_t>(channels);

        pa_buffer_attr attr{};
        attr.maxlength = static_cast<uint32_t>(-1);
        attr.tlength = static_cast<uint32_t>(-1);
        attr.prebuf = static_cast<uint32_t>(-1);
        attr.minreq = static_cast<uint32_t>(-1);
        attr.fragsize = static_cast<uint32_t>(chunk_samples * sizeof(int16_t));

        int pa_err = 0;
        pa_simple* pa = pulse.simple_new(nullptr, "nativeapi", PA_STREAM_RECORD, nullptr,
                                         "microphone", &spec, nullptr, &attr, &pa_err);
        if (pa) {
          signal_init(true);
          while (!capture_stop.load(std::memory_order_acquire)) {
            int read_err = 0;
            if (pulse.simple_read(pa, read_buf.data(), read_buf.size() * sizeof(int16_t),
                                  &read_err) < 0) {
              if (!capture_stop.load(std::memory_order_acquire)) {
                session->SignalBackendError();
              }
              break;
            }
            if (session->IsCapturingRealtime()) {
              session->ring_buffer.Push(read_buf.data(), read_buf.size());
            }
          }
          pulse.simple_free(pa);
          return;
        }
      }

      if (alsa.Ready()) {
        snd_pcm_t* pcm = nullptr;
        const unsigned int latency_us = static_cast<unsigned int>(
            std::clamp(frame_duration_ms, 10, 100) * 1000);
        if (alsa.pcm_open(&pcm, "default", kSndPcmStreamCapture, 0) == 0 && pcm) {
          if (alsa.pcm_set_params(pcm, kSndPcmFormatS16Le, kSndPcmAccessRwInterleaved,
                                  static_cast<unsigned int>(channels),
                                  static_cast<unsigned int>(sample_rate), 1, latency_us) == 0) {
            signal_init(true);
            while (!capture_stop.load(std::memory_order_acquire)) {
              long frames = alsa.pcm_readi(pcm, read_buf.data(),
                                           static_cast<unsigned long>(chunk_frames));
              if (frames < 0) {
                frames = alsa.pcm_recover(pcm, static_cast<int>(frames), 1);
                if (frames < 0) {
                  if (!capture_stop.load(std::memory_order_acquire)) {
                    session->SignalBackendError();
                  }
                  break;
                }
                continue;
              }
              if (frames > 0 && session->IsCapturingRealtime()) {
                session->ring_buffer.Push(
                    read_buf.data(),
                    static_cast<size_t>(frames) * static_cast<size_t>(channels));
              }
            }
            alsa.pcm_close(pcm);
            return;
          }
          alsa.pcm_close(pcm);
        }
      }

      signal_init(false);
    });

    {
      std::unique_lock<std::mutex> lock(init_mutex);
      init_cv.wait(lock, [&] { return init_done; });
    }
    if (!init_ok) {
      JoinCaptureThread();
      return false;
    }
    return true;
  }
};

bool AudioRecorder::Impl::PlatformIsSupported() {
  return GetPulseSimple().Ready() || GetAlsa().Ready();
}

bool AudioRecorder::Impl::PlatformIsFormatSupported(AudioRecordFormat format) {
  switch (format) {
    case AudioRecordFormat::WavPcm16:
      return PlatformIsSupported();
    case AudioRecordFormat::AacM4a:
    case AudioRecordFormat::OpusOgg:
      return false;
  }
  return false;
}

void AudioRecorder::Impl::PlatformInit() {
  platform = new Platform();
}

void AudioRecorder::Impl::PlatformDestroy() {
  if (!platform) {
    return;
  }
  platform->JoinCaptureThread();
  if (platform->pcm_session) {
    platform->pcm_session->StopAndJoin(true);
    platform->pcm_session.reset();
  }
  delete platform;
  platform = nullptr;
}

bool AudioRecorder::Impl::PlatformStartToFile(const AudioFileRecordOptions& options) {
  if (options.format != AudioRecordFormat::WavPcm16) {
    return false;
  }

  auto session = std::make_shared<audio_recorder_internal::PcmConsumerSession>();
  audio_recorder_internal::PcmConsumerSession::Config cfg;
  cfg.sample_rate = options.sample_rate;
  cfg.channels = options.channels;
  cfg.frame_duration_ms = 40;
  cfg.meter_interval_ms = options.meter_interval_ms;
  cfg.stream_samples = false;
  cfg.wav_output_path = options.output_path;

  audio_recorder_internal::PcmConsumerSession::Callbacks cbs;
  cbs.on_meter = [this](double peak_db, double rms_db) { EmitMeter(peak_db, rms_db); };
  cbs.on_error = [this](std::string msg) { EmitFailed(std::move(msg)); };

  if (!session->Start(cfg, std::move(cbs))) {
    return false;
  }

  if (!platform->LaunchLinuxCapture(options.sample_rate, options.channels, 20, session)) {
    session->StopAndJoin(true);
    return false;
  }

  platform->pcm_session = std::move(session);
  platform->output_path = options.output_path;
  return true;
}

bool AudioRecorder::Impl::PlatformStartStream(const AudioStreamRecordOptions& options) {
  auto session = std::make_shared<audio_recorder_internal::PcmConsumerSession>();
  audio_recorder_internal::PcmConsumerSession::Config cfg;
  cfg.sample_rate = options.sample_rate;
  cfg.channels = options.channels;
  cfg.frame_duration_ms = options.frame_duration_ms;
  cfg.meter_interval_ms = options.meter_interval_ms;
  cfg.stream_samples = true;

  audio_recorder_internal::PcmConsumerSession::Callbacks cbs;
  cbs.on_samples = [this](std::string pcm_b64, int sr, int ch, int frames) {
    EmitSamples(std::move(pcm_b64), sr, ch, frames);
  };
  cbs.on_meter = [this](double peak_db, double rms_db) { EmitMeter(peak_db, rms_db); };
  cbs.on_error = [this](std::string msg) { EmitFailed(std::move(msg)); };

  if (!session->Start(cfg, std::move(cbs))) {
    return false;
  }

  if (!platform->LaunchLinuxCapture(options.sample_rate, options.channels,
                                    options.frame_duration_ms, session)) {
    session->StopAndJoin(true);
    return false;
  }

  platform->pcm_session = std::move(session);
  platform->output_path.clear();
  return true;
}

bool AudioRecorder::Impl::PlatformPause() {
  if (!platform->pcm_session) {
    return false;
  }
  platform->pcm_session->SetPaused(true);
  return true;
}

bool AudioRecorder::Impl::PlatformResume() {
  if (!platform->pcm_session) {
    return false;
  }
  platform->pcm_session->SetPaused(false);
  return true;
}

bool AudioRecorder::Impl::PlatformStop(std::string& out_file_path,
                                       double& out_duration,
                                       std::string& out_error) {
  if (!platform->pcm_session) {
    return false;
  }
  platform->pcm_session->SetPaused(true);
  platform->JoinCaptureThread();
  const bool ok = platform->pcm_session->StopAndJoin(false);
  out_file_path = platform->output_path;
  out_duration = platform->pcm_session->GetDurationSeconds();
  if (!ok) {
    out_error = platform->pcm_session->GetErrorMessage();
  }
  platform->pcm_session.reset();
  platform->output_path.clear();
  return ok;
}

bool AudioRecorder::Impl::PlatformCancel() {
  if (platform->pcm_session) {
    platform->pcm_session->SetPaused(true);
  }
  platform->JoinCaptureThread();
  if (platform->pcm_session) {
    platform->pcm_session->StopAndJoin(true);
    platform->pcm_session.reset();
  }
  if (!platform->output_path.empty()) {
    audio_recorder_dsp::RemoveUtf8File(platform->output_path);
    platform->output_path.clear();
  }
  return true;
}

double AudioRecorder::Impl::PlatformGetDuration() const {
  return (platform && platform->pcm_session) ? platform->pcm_session->GetDurationSeconds() : 0.0;
}

}  // namespace nativeapi
