#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <windows.h>
#ifdef GetMessage
#undef GetMessage
#endif
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <wrl/client.h>
// clang-format on

#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "../../audio_recorder_impl.h"
#include "../../foundation/log.h"
#include "string_utils_windows.h"

namespace nativeapi {
namespace {

using Microsoft::WRL::ComPtr;

// Media Foundation AAC M4A sink writer driven strictly on the consumer thread (never the WASAPI
// real-time capture thread).
class MediaFoundationAacSink {
 public:
  MediaFoundationAacSink() = default;
  ~MediaFoundationAacSink() { Abort(); }

  bool Open(const std::string& path, int sample_rate, int channels, int bit_rate) {
    if (path.empty() || sample_rate <= 0 || (channels != 1 && channels != 2)) {
      return false;
    }
    output_path_ = path;
    sample_rate_ = sample_rate;
    channels_ = channels;

    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    com_initialized_ = SUCCEEDED(hr);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) {
      return false;
    }

    hr = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
    if (FAILED(hr)) {
      CleanupCom();
      return false;
    }
    mf_started_ = true;

    ComPtr<IMFAttributes> attrs;
    if (FAILED(MFCreateAttributes(&attrs, 2))) {
      Abort();
      return false;
    }
    attrs->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
    attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);

    std::wstring wide_path = StringToWString(path);
    if (FAILED(MFCreateSinkWriterFromURL(wide_path.c_str(), nullptr, attrs.Get(), &writer_))) {
      Abort();
      return false;
    }

    // Output media type: AAC.
    ComPtr<IMFMediaType> out_type;
    if (FAILED(MFCreateMediaType(&out_type)) ||
        FAILED(out_type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) ||
        FAILED(out_type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC)) ||
        FAILED(out_type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) ||
        FAILED(out_type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,
                                   static_cast<UINT32>(sample_rate))) ||
        FAILED(out_type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, static_cast<UINT32>(channels))) ||
        FAILED(out_type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,
                                   static_cast<UINT32>(std::max(bit_rate, 16000) / 8))) ||
        FAILED(out_type->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE, 0)) ||
        FAILED(out_type->SetUINT32(MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29)) ||
        FAILED(writer_->AddStream(out_type.Get(), &stream_index_))) {
      Abort();
      return false;
    }

    // Input media type: signed 16-bit PCM.
    const UINT32 block_align = static_cast<UINT32>(channels * 2);
    const UINT32 avg_bytes_per_sec = static_cast<UINT32>(sample_rate) * block_align;
    ComPtr<IMFMediaType> in_type;
    if (FAILED(MFCreateMediaType(&in_type)) ||
        FAILED(in_type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) ||
        FAILED(in_type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM)) ||
        FAILED(in_type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) ||
        FAILED(in_type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,
                                  static_cast<UINT32>(sample_rate))) ||
        FAILED(in_type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, static_cast<UINT32>(channels))) ||
        FAILED(in_type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, block_align)) ||
        FAILED(in_type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, avg_bytes_per_sec)) ||
        FAILED(writer_->SetInputMediaType(stream_index_, in_type.Get(), nullptr)) ||
        FAILED(writer_->BeginWriting())) {
      Abort();
      return false;
    }

    total_frames_written_ = 0;
    open_ = true;
    return true;
  }

  bool WriteSamples(const int16_t* samples, size_t sample_count) {
    if (!open_ || !writer_ || (!samples && sample_count > 0)) {
      return false;
    }
    if (sample_count == 0) {
      return true;
    }

    const DWORD byte_len = static_cast<DWORD>(sample_count * sizeof(int16_t));
    ComPtr<IMFMediaBuffer> buffer;
    if (FAILED(MFCreateMemoryBuffer(byte_len, &buffer))) {
      return false;
    }
    BYTE* dst = nullptr;
    if (FAILED(buffer->Lock(&dst, nullptr, nullptr))) {
      return false;
    }
    std::memcpy(dst, samples, byte_len);
    buffer->Unlock();
    buffer->SetCurrentLength(byte_len);

    ComPtr<IMFSample> sample;
    if (FAILED(MFCreateSample(&sample)) || FAILED(sample->AddBuffer(buffer.Get()))) {
      return false;
    }

    const uint64_t frames = sample_count / static_cast<size_t>(std::max(channels_, 1));
    const LONGLONG start_100ns =
        static_cast<LONGLONG>((total_frames_written_ * 10000000ULL) / sample_rate_);
    const LONGLONG dur_100ns = static_cast<LONGLONG>((frames * 10000000ULL) / sample_rate_);
    sample->SetSampleTime(start_100ns);
    sample->SetSampleDuration(dur_100ns);

    if (FAILED(writer_->WriteSample(stream_index_, sample.Get()))) {
      return false;
    }
    total_frames_written_ += frames;
    return true;
  }

  bool Finalize() {
    if (!open_) {
      return false;
    }
    open_ = false;
    const HRESULT hr = writer_ ? writer_->Finalize() : E_FAIL;
    writer_.Reset();
    ShutdownMfAndCom();
    return SUCCEEDED(hr);
  }

  void Abort() {
    open_ = false;
    writer_.Reset();
    ShutdownMfAndCom();
    if (!output_path_.empty()) {
      audio_recorder_dsp::RemoveUtf8File(output_path_);
      output_path_.clear();
    }
  }

 private:
  void CleanupCom() {
    if (com_initialized_) {
      CoUninitialize();
      com_initialized_ = false;
    }
  }

  void ShutdownMfAndCom() {
    if (mf_started_) {
      MFShutdown();
      mf_started_ = false;
    }
    CleanupCom();
  }

  ComPtr<IMFSinkWriter> writer_;
  DWORD stream_index_ = 0;
  std::string output_path_;
  int sample_rate_ = 0;
  int channels_ = 1;
  uint64_t total_frames_written_ = 0;
  bool open_ = false;
  bool mf_started_ = false;
  bool com_initialized_ = false;
};

}  // namespace

struct AudioRecorder::Impl::Platform {
  std::shared_ptr<audio_recorder_internal::PcmConsumerSession> pcm_session;
  std::shared_ptr<MediaFoundationAacSink> aac_sink;
  std::thread capture_thread;
  std::atomic<bool> capture_stop{false};
  std::atomic<bool> capture_ready{false};
  std::atomic<bool> capture_ok{false};
  HANDLE ready_event = nullptr;
  HANDLE stop_event = nullptr;
  std::string output_path;

  void JoinCaptureThread() {
    capture_stop.store(true, std::memory_order_release);
    if (stop_event) {
      SetEvent(stop_event);
    }
    if (capture_thread.joinable()) {
      if (capture_thread.get_id() == std::this_thread::get_id()) {
        capture_thread.detach();
      } else {
        capture_thread.join();
      }
    }
    if (ready_event) {
      CloseHandle(ready_event);
      ready_event = nullptr;
    }
    if (stop_event) {
      CloseHandle(stop_event);
      stop_event = nullptr;
    }
  }

  bool LaunchWasapiCapture(int sample_rate,
                           int channels,
                           const std::shared_ptr<audio_recorder_internal::PcmConsumerSession>& session) {
    JoinCaptureThread();
    capture_stop.store(false, std::memory_order_release);
    capture_ready.store(false, std::memory_order_release);
    capture_ok.store(false, std::memory_order_release);

    ready_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ready_event || !stop_event) {
      JoinCaptureThread();
      return false;
    }

    HANDLE ready_ev = ready_event;
    HANDLE stop_ev = stop_event;
    capture_thread = std::thread([this, sample_rate, channels, session, ready_ev, stop_ev]() {
      const HRESULT com_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
      const bool com_init = SUCCEEDED(com_hr);
      if (FAILED(com_hr) && com_hr != RPC_E_CHANGED_MODE) {
        capture_ready.store(true, std::memory_order_release);
        SetEvent(ready_ev);
        return;
      }

      auto cleanup_com = [&]() {
        if (com_init) {
          CoUninitialize();
        }
      };

      // All COM pointers MUST be destroyed before CoUninitialize() runs.
      {
        ComPtr<IMMDeviceEnumerator> enumerator;
        ComPtr<IMMDevice> device;
        ComPtr<IAudioClient> client;
        ComPtr<IAudioCaptureClient> capture;
        HANDLE audio_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);

        WAVEFORMATEX fmt{};
        fmt.wFormatTag = WAVE_FORMAT_PCM;
        fmt.nChannels = static_cast<WORD>(channels);
        fmt.nSamplesPerSec = static_cast<DWORD>(sample_rate);
        fmt.wBitsPerSample = 16;
        fmt.nBlockAlign = static_cast<WORD>(channels * 2);
        fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * fmt.nBlockAlign;

        const DWORD stream_flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                   AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY |
                                   AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
        const REFERENCE_TIME buffer_duration = 400000;  // 40 ms

        bool started = audio_event &&
                       SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                                  IID_PPV_ARGS(&enumerator))) &&
                       SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &device)) &&
                       SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                                  reinterpret_cast<void**>(client.GetAddressOf()))) &&
                       SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, stream_flags,
                                                    buffer_duration, 0, &fmt, nullptr)) &&
                       SUCCEEDED(client->SetEventHandle(audio_event)) &&
                       SUCCEEDED(client->GetService(IID_PPV_ARGS(&capture))) &&
                       SUCCEEDED(client->Start());

        if (!started) {
          if (audio_event) {
            CloseHandle(audio_event);
          }
          capture_ok.store(false, std::memory_order_release);
          capture_ready.store(true, std::memory_order_release);
          SetEvent(ready_ev);
        } else {
          // Pre-allocate silence scratch buffer BEFORE entering the real-time packet loop.
          UINT32 buf_frames = 0;
          client->GetBufferSize(&buf_frames);
          std::vector<int16_t> silence(
              std::max<size_t>(static_cast<size_t>(buf_frames) * static_cast<size_t>(channels),
                               4096u),
              0);

          capture_ok.store(true, std::memory_order_release);
          capture_ready.store(true, std::memory_order_release);
          SetEvent(ready_ev);

          HANDLE handles[2] = {stop_ev, audio_event};
          while (!capture_stop.load(std::memory_order_acquire)) {
            const DWORD wait_res = WaitForMultipleObjects(2, handles, FALSE, 100);
            if (wait_res == WAIT_OBJECT_0) {
              break;
            }
            UINT32 packet_frames = 0;
            if (FAILED(capture->GetNextPacketSize(&packet_frames))) {
              session->SignalBackendError();
              break;
            }
            while (packet_frames > 0 && !capture_stop.load(std::memory_order_acquire)) {
              BYTE* data = nullptr;
              UINT32 num_frames = 0;
              DWORD flags = 0;
              if (FAILED(capture->GetBuffer(&data, &num_frames, &flags, nullptr, nullptr))) {
                session->SignalBackendError();
                capture_stop.store(true, std::memory_order_release);
                break;
              }
              if (session->IsCapturingRealtime() && num_frames > 0) {
                const size_t sample_count =
                    static_cast<size_t>(num_frames) * static_cast<size_t>(channels);
                if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || !data) {
                  size_t rem = sample_count;
                  while (rem > 0) {
                    const size_t chunk = std::min(rem, silence.size());
                    session->ring_buffer.Push(silence.data(), chunk);
                    rem -= chunk;
                  }
                } else {
                  session->ring_buffer.Push(reinterpret_cast<const int16_t*>(data), sample_count);
                }
              }
              if (FAILED(capture->ReleaseBuffer(num_frames))) {
                session->SignalBackendError();
                capture_stop.store(true, std::memory_order_release);
                break;
              }
              if (FAILED(capture->GetNextPacketSize(&packet_frames))) {
                session->SignalBackendError();
                capture_stop.store(true, std::memory_order_release);
                break;
              }
            }
          }

          client->Stop();
          CloseHandle(audio_event);
        }
      }

      cleanup_com();
    });

    WaitForSingleObject(ready_event, 5000);
    if (!capture_ok.load(std::memory_order_acquire)) {
      JoinCaptureThread();
      return false;
    }
    return true;
  }
};

bool AudioRecorder::Impl::PlatformIsSupported() {
  return true;
}

bool AudioRecorder::Impl::PlatformIsFormatSupported(AudioRecordFormat format) {
  switch (format) {
    case AudioRecordFormat::AacM4a:
    case AudioRecordFormat::WavPcm16:
      return true;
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
  platform->aac_sink.reset();
  delete platform;
  platform = nullptr;
}

bool AudioRecorder::Impl::PlatformStartToFile(const AudioFileRecordOptions& options) {
  auto session = std::make_shared<audio_recorder_internal::PcmConsumerSession>();
  audio_recorder_internal::PcmConsumerSession::Config cfg;
  cfg.sample_rate = options.sample_rate;
  cfg.channels = options.channels;
  cfg.frame_duration_ms = 40;
  cfg.meter_interval_ms = options.meter_interval_ms;
  cfg.stream_samples = false;

  std::shared_ptr<MediaFoundationAacSink> aac_sink;
  if (options.format == AudioRecordFormat::WavPcm16) {
    cfg.wav_output_path = options.output_path;
  } else if (options.format == AudioRecordFormat::AacM4a) {
    aac_sink = std::make_shared<MediaFoundationAacSink>();
    const std::string out_path = options.output_path;
    const int sr = options.sample_rate;
    const int ch = options.channels;
    const int br = options.bit_rate;
    // Open, WriteSamples, Finalize, and Abort all execute on the same MTA consumer thread so COM
    // and Media Foundation apartment affinity are strictly balanced.
    cfg.custom_init = [aac_sink, out_path, sr, ch, br]() {
      return aac_sink->Open(out_path, sr, ch, br);
    };
    cfg.custom_sink = [aac_sink](const int16_t* samples, size_t count) {
      return aac_sink->WriteSamples(samples, count);
    };
    cfg.custom_finalize = [aac_sink]() { return aac_sink->Finalize(); };
    cfg.custom_abort = [aac_sink]() { aac_sink->Abort(); };
  } else {
    return false;
  }

  audio_recorder_internal::PcmConsumerSession::Callbacks cbs;
  cbs.on_meter = [this](double peak_db, double rms_db) { EmitMeter(peak_db, rms_db); };
  cbs.on_error = [this](std::string msg) { EmitFailed(std::move(msg)); };

  if (!session->Start(cfg, std::move(cbs))) {
    return false;
  }

  if (!platform->LaunchWasapiCapture(options.sample_rate, options.channels, session)) {
    session->StopAndJoin(true);
    return false;
  }

  platform->pcm_session = std::move(session);
  platform->aac_sink = std::move(aac_sink);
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

  if (!platform->LaunchWasapiCapture(options.sample_rate, options.channels, session)) {
    session->StopAndJoin(true);
    return false;
  }

  platform->pcm_session = std::move(session);
  platform->aac_sink.reset();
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
  platform->aac_sink.reset();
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
  platform->aac_sink.reset();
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
