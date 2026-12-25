#include "../../audio_recorder_impl.h"
#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>

#if __has_include(<ohaudio/native_audiocapturer.h>)
#include <ohaudio/native_audiocapturer.h>
#include <ohaudio/native_audiostreambuilder.h>
#define NATIVEAPI_HAS_OHAUDIO_HEADERS 1
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace nativeapi {
namespace {

#if !defined(NATIVEAPI_HAS_OHAUDIO_HEADERS)
// ABI-compatible fallback declarations for environments without OHAudio NDK headers.
struct OH_AudioStreamBuilderStruct;
struct OH_AudioCapturerStruct;
using OH_AudioStreamBuilder = OH_AudioStreamBuilderStruct;
using OH_AudioCapturer = OH_AudioCapturerStruct;
using OH_AudioStream_Result = int32_t;
using OH_AudioStream_Type = int32_t;
using OH_AudioStream_SampleFormat = int32_t;
using OH_AudioStream_EncodingType = int32_t;
using OH_AudioStream_SourceType = int32_t;
using OH_AudioStream_LatencyMode = int32_t;
using OH_AudioStream_Event = int32_t;
using OH_AudioInterrupt_ForceType = int32_t;
using OH_AudioInterrupt_Hint = int32_t;

constexpr OH_AudioStream_Result AUDIOSTREAM_SUCCESS = 0;
constexpr OH_AudioStream_Type AUDIOSTREAM_TYPE_CAPTURER = 2;
constexpr OH_AudioStream_SampleFormat AUDIOSTREAM_SAMPLE_S16LE = 1;
constexpr OH_AudioStream_EncodingType AUDIOSTREAM_ENCODING_TYPE_RAW = 0;
constexpr OH_AudioStream_SourceType AUDIOSTREAM_SOURCE_TYPE_MIC = 1;
constexpr OH_AudioStream_SourceType AUDIOSTREAM_SOURCE_TYPE_VOICE_COMMUNICATION = 7;
constexpr OH_AudioStream_LatencyMode AUDIOSTREAM_LATENCY_MODE_FAST = 1;

struct OH_AudioCapturer_Callbacks {
  int32_t (*OH_AudioCapturer_OnReadData)(OH_AudioCapturer* capturer,
                                         void* userData,
                                         void* buffer,
                                         int32_t length);
  int32_t (*OH_AudioCapturer_OnStreamEvent)(OH_AudioCapturer* capturer,
                                            void* userData,
                                            OH_AudioStream_Event event);
  int32_t (*OH_AudioCapturer_OnInterruptEvent)(OH_AudioCapturer* capturer,
                                               void* userData,
                                               OH_AudioInterrupt_ForceType type,
                                               OH_AudioInterrupt_Hint hint);
  int32_t (*OH_AudioCapturer_OnError)(OH_AudioCapturer* capturer,
                                      void* userData,
                                      OH_AudioStream_Result error);
};
#endif

struct OhAudioLib {
  void* handle = nullptr;
  OH_AudioStream_Result (*builder_create)(OH_AudioStreamBuilder**, OH_AudioStream_Type) = nullptr;
  OH_AudioStream_Result (*builder_set_rate)(OH_AudioStreamBuilder*, int32_t) = nullptr;
  OH_AudioStream_Result (*builder_set_channels)(OH_AudioStreamBuilder*, int32_t) = nullptr;
  OH_AudioStream_Result (*builder_set_format)(OH_AudioStreamBuilder*,
                                              OH_AudioStream_SampleFormat) = nullptr;
  OH_AudioStream_Result (*builder_set_encoding)(OH_AudioStreamBuilder*,
                                                OH_AudioStream_EncodingType) = nullptr;
  OH_AudioStream_Result (*builder_set_capturer_info)(OH_AudioStreamBuilder*,
                                                     OH_AudioStream_SourceType) = nullptr;
  OH_AudioStream_Result (*builder_set_latency)(OH_AudioStreamBuilder*,
                                               OH_AudioStream_LatencyMode) = nullptr;
  OH_AudioStream_Result (*builder_set_callbacks)(OH_AudioStreamBuilder*,
                                                 OH_AudioCapturer_Callbacks,
                                                 void*) = nullptr;
  OH_AudioStream_Result (*builder_generate)(OH_AudioStreamBuilder*, OH_AudioCapturer**) = nullptr;
  OH_AudioStream_Result (*builder_destroy)(OH_AudioStreamBuilder*) = nullptr;
  OH_AudioStream_Result (*capturer_start)(OH_AudioCapturer*) = nullptr;
  OH_AudioStream_Result (*capturer_pause)(OH_AudioCapturer*) = nullptr;
  OH_AudioStream_Result (*capturer_stop)(OH_AudioCapturer*) = nullptr;
  OH_AudioStream_Result (*capturer_release)(OH_AudioCapturer*) = nullptr;

  template <typename Fn>
  Fn Resolve(const char* name) {
    void* sym = handle ? dlsym(handle, name) : nullptr;
    if (!sym) {
      sym = dlsym(RTLD_DEFAULT, name);
    }
    return reinterpret_cast<Fn>(sym);
  }

  OhAudioLib() {
    handle = dlopen("libohaudio.so", RTLD_NOW | RTLD_LOCAL);
    builder_create = Resolve<decltype(builder_create)>("OH_AudioStreamBuilder_Create");
    builder_set_rate = Resolve<decltype(builder_set_rate)>("OH_AudioStreamBuilder_SetSamplingRate");
    builder_set_channels =
        Resolve<decltype(builder_set_channels)>("OH_AudioStreamBuilder_SetChannelCount");
    builder_set_format =
        Resolve<decltype(builder_set_format)>("OH_AudioStreamBuilder_SetSampleFormat");
    builder_set_encoding =
        Resolve<decltype(builder_set_encoding)>("OH_AudioStreamBuilder_SetEncodingType");
    builder_set_capturer_info =
        Resolve<decltype(builder_set_capturer_info)>("OH_AudioStreamBuilder_SetCapturerInfo");
    builder_set_latency =
        Resolve<decltype(builder_set_latency)>("OH_AudioStreamBuilder_SetLatencyMode");
    builder_set_callbacks =
        Resolve<decltype(builder_set_callbacks)>("OH_AudioStreamBuilder_SetCapturerCallback");
    builder_generate =
        Resolve<decltype(builder_generate)>("OH_AudioStreamBuilder_GenerateCapturer");
    builder_destroy = Resolve<decltype(builder_destroy)>("OH_AudioStreamBuilder_Destroy");
    capturer_start = Resolve<decltype(capturer_start)>("OH_AudioCapturer_Start");
    capturer_pause = Resolve<decltype(capturer_pause)>("OH_AudioCapturer_Pause");
    capturer_stop = Resolve<decltype(capturer_stop)>("OH_AudioCapturer_Stop");
    capturer_release = Resolve<decltype(capturer_release)>("OH_AudioCapturer_Release");
  }

  bool Ready() const {
    return builder_create && builder_set_rate && builder_set_channels && builder_set_format &&
           builder_set_callbacks && builder_generate && builder_destroy && capturer_start &&
           capturer_stop && capturer_release;
  }
};

const OhAudioLib& GetOhAudio() {
  static const OhAudioLib lib;
  return lib;
}

struct OhAudioCallbackContext {
  audio_recorder_internal::PcmConsumerSession* session = nullptr;
};

// Runs on OHAudio's high-priority real-time audio thread:
// ZERO heap allocations, ZERO mutex locks, ZERO N-API calls, ZERO EmitAsync!
int32_t OnOhAudioReadData(OH_AudioCapturer* /*capturer*/,
                          void* user_data,
                          void* buffer,
                          int32_t length) {
  auto* ctx = static_cast<OhAudioCallbackContext*>(user_data);
  if (!ctx || !ctx->session || !buffer || length <= 0) {
    return 0;
  }
  if (ctx->session->IsCapturingRealtime()) {
    const size_t sample_count = static_cast<size_t>(length) / sizeof(int16_t);
    ctx->session->ring_buffer.Push(static_cast<const int16_t*>(buffer), sample_count);
  }
  return 0;
}

int32_t OnOhAudioStreamEvent(OH_AudioCapturer*, void*, OH_AudioStream_Event) {
  return 0;
}

int32_t OnOhAudioInterruptEvent(OH_AudioCapturer*,
                                void*,
                                OH_AudioInterrupt_ForceType,
                                OH_AudioInterrupt_Hint) {
  return 0;
}

int32_t OnOhAudioError(OH_AudioCapturer*, void* user_data, OH_AudioStream_Result) {
  auto* ctx = static_cast<OhAudioCallbackContext*>(user_data);
  if (ctx && ctx->session) {
    ctx->session->SignalBackendError();
  }
  return 0;
}

constexpr int32_t kOhosAudioSourceMic = 1;

}  // namespace

struct AudioRecorder::Impl::Platform {
  enum class Mode { None, AvRecorderFile, OhAudioPcm };

  struct AvRecorderHandle {
    napi_env env = nullptr;
    napi_ref recorder_ref = nullptr;
    napi_ref error_cb_ref = nullptr;
    uint64_t generation = 0;
    uint64_t cleanup_token = 0;
    int fd = -1;
    std::string output_path;

    std::atomic<bool> active{true};
    std::atomic<bool> started{false};
    std::atomic<bool> pending_pause{false};
    std::atomic<bool> pending_stop{false};
    std::atomic<bool> pending_delete{false};
    std::atomic<bool> finalized{false};

    std::mutex cb_mutex;
    AudioRecorder::Impl* impl = nullptr;

    std::mutex done_mutex;
    std::condition_variable done_cv;
    bool done = false;
  };

  struct ErrorBox {
    std::shared_ptr<AvRecorderHandle> handle;
  };

  Mode mode = Mode::None;
  std::string output_path;

  // @ohos.multimedia.media AVRecorder state (AacM4a).
  std::mutex av_mutex;
  std::shared_ptr<AvRecorderHandle> av_handle;
  std::atomic<bool> av_paused{false};
  std::chrono::steady_clock::time_point av_segment_start{};
  double av_accumulated_seconds = 0.0;
  std::thread meter_thread;
  std::mutex meter_cv_mutex;
  std::condition_variable meter_cv;
  std::atomic<bool> meter_stop{false};

  // OHAudio C NDK state (WavPcm16 and StartStream).
  std::shared_ptr<audio_recorder_internal::PcmConsumerSession> pcm_session;
  std::unique_ptr<OhAudioCallbackContext> ohaudio_ctx;
  OH_AudioCapturer* ohaudio_capturer = nullptr;

  static void SignalDone(const std::shared_ptr<AvRecorderHandle>& h) {
    if (!h) {
      return;
    }
    {
      std::lock_guard<std::mutex> lock(h->done_mutex);
      h->done = true;
    }
    h->done_cv.notify_all();
  }

  static void NotifyFailure(const std::shared_ptr<AvRecorderHandle>& h, std::string msg) {
    if (!h) {
      return;
    }
    std::lock_guard<std::mutex> lock(h->cb_mutex);
    if (h->active.load(std::memory_order_acquire) && h->impl) {
      h->active.store(false, std::memory_order_release);
      h->impl->EmitFailed(std::move(msg));
    }
  }

  // Deletes N-API references and closes the output file descriptor (optionally deleting the file).
  // Safe both during normal Promise settlement and during AddEnvironmentCleanup (no JS calls!).
  static void ReleaseRefsAndCloseFd(const std::shared_ptr<AvRecorderHandle>& h,
                                    bool delete_file,
                                    bool remove_cleanup_hook) {
    if (!h) {
      return;
    }
    if (remove_cleanup_hook && h->cleanup_token) {
      const uint64_t tok = h->cleanup_token;
      h->cleanup_token = 0;
      ohos::RemoveEnvironmentCleanup(tok);
    }
    if (h->env) {
      napi_env env = h->env;
      if (h->error_cb_ref) {
        napi_delete_reference(env, h->error_cb_ref);
        h->error_cb_ref = nullptr;
      }
      if (h->recorder_ref) {
        napi_delete_reference(env, h->recorder_ref);
        h->recorder_ref = nullptr;
      }
      h->env = nullptr;
    }
    if (h->fd >= 0) {
      ::close(h->fd);
      h->fd = -1;
    }
    if (delete_file && !h->output_path.empty()) {
      audio_recorder_dsp::RemoveUtf8File(h->output_path);
    }
    SignalDone(h);
  }

  // Chains `release() -> ReleaseRefsAndCloseFd` on the OHOS UI thread so fd is closed only after
  // AVRecorder finishes flushing/releasing.
  static void ChainReleaseOnUi(napi_env env,
                               const std::shared_ptr<AvRecorderHandle>& h,
                               bool delete_file) {
    if (!h) {
      return;
    }
    if (ohos::EnvironmentGeneration() != h->generation || !h->recorder_ref) {
      ReleaseRefsAndCloseFd(h, delete_file, true);
      return;
    }
    napi_value recorder = nullptr;
    if (napi_get_reference_value(env, h->recorder_ref, &recorder) != napi_ok || !recorder) {
      ReleaseRefsAndCloseFd(h, delete_file, true);
      return;
    }
    napi_value promise = nullptr;
    if (!ohos::js::Call(env, recorder, "release", {}, promise) || !promise) {
      ReleaseRefsAndCloseFd(h, delete_file, true);
      return;
    }
    auto finish = [h, delete_file](napi_env, napi_value) {
      ReleaseRefsAndCloseFd(h, delete_file, true);
    };
    auto cancel = [h, delete_file]() { ReleaseRefsAndCloseFd(h, delete_file, false); };
    if (!ohos::AttachPromiseCallbacks(env, promise, finish, finish, cancel)) {
      ReleaseRefsAndCloseFd(h, delete_file, true);
    }
  }

  // Chains `stop() -> release() -> ReleaseRefsAndCloseFd` on the OHOS UI thread.
  static void ChainStopAndReleaseOnUi(napi_env env,
                                      const std::shared_ptr<AvRecorderHandle>& h,
                                      bool stop_first,
                                      bool delete_file) {
    if (!h) {
      return;
    }
    if (h->finalized.exchange(true, std::memory_order_acq_rel)) {
      return;
    }
    if (ohos::EnvironmentGeneration() != h->generation || !h->recorder_ref) {
      ReleaseRefsAndCloseFd(h, delete_file, true);
      return;
    }
    if (!stop_first || !h->started.load(std::memory_order_acquire)) {
      ChainReleaseOnUi(env, h, delete_file);
      return;
    }
    napi_value recorder = nullptr;
    if (napi_get_reference_value(env, h->recorder_ref, &recorder) != napi_ok || !recorder) {
      ReleaseRefsAndCloseFd(h, delete_file, true);
      return;
    }
    napi_value promise = nullptr;
    if (!ohos::js::Call(env, recorder, "stop", {}, promise) || !promise) {
      ChainReleaseOnUi(env, h, delete_file);
      return;
    }
    auto next = [h, delete_file](napi_env res_env, napi_value) {
      ChainReleaseOnUi(res_env, h, delete_file);
    };
    auto cancel = [h, delete_file]() { ReleaseRefsAndCloseFd(h, delete_file, false); };
    if (!ohos::AttachPromiseCallbacks(env, promise, next, next, cancel)) {
      ChainReleaseOnUi(env, h, delete_file);
    }
  }

  static napi_value OnAvRecorderError(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value arg = nullptr;
    void* data = nullptr;
    napi_get_cb_info(env, info, &argc, &arg, nullptr, &data);
    auto* box = static_cast<ErrorBox*>(data);
    if (!box || !box->handle) {
      return nullptr;
    }
    std::string msg = "AVRecorder error";
    if (argc >= 1 && arg) {
      std::string detail = ohos::js::StringProperty(env, arg, "message");
      if (!detail.empty()) {
        msg = std::move(detail);
      }
    }
    NotifyFailure(box->handle, std::move(msg));
    return nullptr;
  }

  void StopMeterThread() {
    meter_stop.store(true, std::memory_order_release);
    meter_cv.notify_all();
    if (meter_thread.joinable()) {
      if (meter_thread.get_id() == std::this_thread::get_id()) {
        meter_thread.detach();
      } else {
        meter_thread.join();
      }
    }
  }

  void ReleaseAvRecorder(bool stop_first, bool delete_file) {
    StopMeterThread();

    std::shared_ptr<AvRecorderHandle> h;
    {
      std::lock_guard<std::mutex> lock(av_mutex);
      h = std::move(av_handle);
      av_paused.store(false, std::memory_order_release);
    }
    if (!h) {
      return;
    }

    {
      std::lock_guard<std::mutex> lock(h->cb_mutex);
      h->active.store(false, std::memory_order_release);
      h->impl = nullptr;
    }
    h->pending_stop.store(stop_first, std::memory_order_release);
    h->pending_delete.store(delete_file, std::memory_order_release);

    const bool scheduled = ohos::WithEnvironment([h, stop_first, delete_file](napi_env env) {
      if (ohos::EnvironmentGeneration() != h->generation) {
        ReleaseRefsAndCloseFd(h, delete_file, false);
        return;
      }
      if (!h->recorder_ref) {
        // createAVRecorder() is still in flight; its resolve/reject callback will observe
        // !h->active and chain release + close(fd) immediately when it settles.
        return;
      }
      ChainStopAndReleaseOnUi(env, h, stop_first, delete_file);
    });

    if (!scheduled) {
      ReleaseRefsAndCloseFd(h, delete_file, true);
      return;
    }

    // Worker-thread callers wait for stop()->release()->close(fd) to settle so the .m4a file is
    // fully flushed before Stop() returns. UI-thread callers never block the Ability event loop.
    if (!IsMainThread()) {
      std::unique_lock<std::mutex> lock(h->done_mutex);
      h->done_cv.wait_for(lock, std::chrono::seconds(5), [h] { return h->done; });
    }
  }

  bool StartOhAudio(int sample_rate,
                    int channels,
                    bool voice_comm,
                    const std::shared_ptr<audio_recorder_internal::PcmConsumerSession>& session) {
    const auto& oh = GetOhAudio();
    if (!oh.Ready()) {
      return false;
    }

    OH_AudioStreamBuilder* builder = nullptr;
    if (oh.builder_create(&builder, AUDIOSTREAM_TYPE_CAPTURER) != AUDIOSTREAM_SUCCESS || !builder) {
      return false;
    }

    auto ctx = std::make_unique<OhAudioCallbackContext>();
    ctx->session = session.get();

    oh.builder_set_rate(builder, sample_rate);
    oh.builder_set_channels(builder, channels);
    oh.builder_set_format(builder, AUDIOSTREAM_SAMPLE_S16LE);
    if (oh.builder_set_encoding) {
      oh.builder_set_encoding(builder, AUDIOSTREAM_ENCODING_TYPE_RAW);
    }
    if (oh.builder_set_capturer_info) {
      oh.builder_set_capturer_info(
          builder,
          voice_comm ? AUDIOSTREAM_SOURCE_TYPE_VOICE_COMMUNICATION : AUDIOSTREAM_SOURCE_TYPE_MIC);
    }
    if (oh.builder_set_latency) {
      oh.builder_set_latency(builder, AUDIOSTREAM_LATENCY_MODE_FAST);
    }

    OH_AudioCapturer_Callbacks cbs{};
    cbs.OH_AudioCapturer_OnReadData = OnOhAudioReadData;
    cbs.OH_AudioCapturer_OnStreamEvent = OnOhAudioStreamEvent;
    cbs.OH_AudioCapturer_OnInterruptEvent = OnOhAudioInterruptEvent;
    cbs.OH_AudioCapturer_OnError = OnOhAudioError;
    oh.builder_set_callbacks(builder, cbs, ctx.get());

    OH_AudioCapturer* capturer = nullptr;
    const OH_AudioStream_Result gen_res = oh.builder_generate(builder, &capturer);
    oh.builder_destroy(builder);
    if (gen_res != AUDIOSTREAM_SUCCESS || !capturer) {
      NATIVEAPI_LOG_ERROR("AudioRecorder",
                          "OH_AudioStreamBuilder_GenerateCapturer failed: " << gen_res);
      return false;
    }

    const OH_AudioStream_Result start_res = oh.capturer_start(capturer);
    if (start_res != AUDIOSTREAM_SUCCESS) {
      NATIVEAPI_LOG_ERROR("AudioRecorder", "OH_AudioCapturer_Start failed: " << start_res);
      oh.capturer_release(capturer);
      return false;
    }

    ohaudio_ctx = std::move(ctx);
    ohaudio_capturer = capturer;
    mode = Mode::OhAudioPcm;
    return true;
  }

  void StopOhAudio() {
    if (pcm_session) {
      pcm_session->SetPaused(true);
    }
    if (ohaudio_capturer) {
      const auto& oh = GetOhAudio();
      if (oh.Ready()) {
        oh.capturer_stop(ohaudio_capturer);
        oh.capturer_release(ohaudio_capturer);
      }
      ohaudio_capturer = nullptr;
      ohaudio_ctx.reset();
    }
  }
};

bool AudioRecorder::Impl::PlatformIsSupported() {
  return ohos::IsInitialized() || GetOhAudio().Ready();
}

bool AudioRecorder::Impl::PlatformIsFormatSupported(AudioRecordFormat format) {
  switch (format) {
    case AudioRecordFormat::AacM4a:
      return ohos::IsInitialized();
    case AudioRecordFormat::WavPcm16:
      return GetOhAudio().Ready();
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
  if (platform->mode == Platform::Mode::AvRecorderFile) {
    platform->ReleaseAvRecorder(true, true);
  } else {
    platform->StopOhAudio();
    if (platform->pcm_session) {
      platform->pcm_session->StopAndJoin(true);
      platform->pcm_session.reset();
    }
  }
  platform->mode = Platform::Mode::None;
  delete platform;
  platform = nullptr;
}

bool AudioRecorder::Impl::PlatformStartToFile(const AudioFileRecordOptions& options) {
  if (options.format == AudioRecordFormat::WavPcm16) {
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
    if (!platform->StartOhAudio(options.sample_rate, options.channels, false, session)) {
      session->StopAndJoin(true);
      return false;
    }
    platform->pcm_session = std::move(session);
    platform->output_path = options.output_path;
    return true;
  }

  if (options.format != AudioRecordFormat::AacM4a || !ohos::IsInitialized()) {
    return false;
  }

  const uint64_t env_gen = ohos::EnvironmentGeneration();
  if (env_gen == 0) {
    return false;
  }

  const int fd = ::open(options.output_path.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) {
    return false;
  }

  auto h = std::make_shared<Platform::AvRecorderHandle>();
  h->impl = this;
  h->generation = env_gen;
  h->fd = fd;
  h->output_path = options.output_path;

  // Register environment cleanup hook BEFORE launching any Promise so teardown always deletes
  // napi_refs and closes fd without invoking JS on a dying napi_env.
  h->cleanup_token = ohos::AddEnvironmentCleanup(env_gen, [h]() {
    {
      std::lock_guard<std::mutex> lock(h->cb_mutex);
      h->active.store(false, std::memory_order_release);
      h->impl = nullptr;
    }
    h->cleanup_token = 0;
    Platform::ReleaseRefsAndCloseFd(h, h->pending_delete.load(std::memory_order_acquire), false);
  });
  if (h->cleanup_token == 0) {
    ::close(fd);
    h->fd = -1;
    audio_recorder_dsp::RemoveUtf8File(options.output_path);
    return false;
  }

  // Chain createAVRecorder() -> prepare(avConfig) -> start() asynchronously via
  // ohos::AttachPromiseCallbacks inside ohos::WithEnvironment so it works identically from both
  // the OHOS UI thread and worker threads without ever blocking the Ability event loop.
  const AudioFileRecordOptions opts_copy = options;
  bool submitted = false;
  ohos::WithEnvironment([h, opts_copy, &submitted](napi_env env) {
    if (ohos::EnvironmentGeneration() != h->generation) {
      return;
    }
    napi_value media_mod = nullptr;
    napi_value create_promise = nullptr;
    if (!ohos::js::Module(env, "@ohos.multimedia.media", media_mod) || !media_mod ||
        !ohos::js::Call(env, media_mod, "createAVRecorder", {}, create_promise) ||
        !create_promise) {
      return;
    }

    auto on_created = [h, opts_copy](napi_env cb_env, napi_value recorder) {
      if (ohos::EnvironmentGeneration() != h->generation || !recorder) {
        Platform::ReleaseRefsAndCloseFd(h, true, true);
        Platform::NotifyFailure(h, "Failed to create AVRecorder");
        return;
      }

      h->env = cb_env;
      if (napi_create_reference(cb_env, recorder, 1, &h->recorder_ref) != napi_ok ||
          !h->recorder_ref) {
        Platform::ReleaseRefsAndCloseFd(h, true, true);
        Platform::NotifyFailure(h, "Failed to retain AVRecorder reference");
        return;
      }

      // Subscribe to AVRecorder error events.
      auto box = std::make_unique<Platform::ErrorBox>(Platform::ErrorBox{h});
      napi_value err_cb = nullptr;
      if (napi_create_function(cb_env, "nativeapi.avRecorderError", NAPI_AUTO_LENGTH,
                               Platform::OnAvRecorderError, box.get(), &err_cb) == napi_ok &&
          err_cb &&
          napi_add_finalizer(
              cb_env, err_cb, box.get(),
              [](napi_env, void* p, void*) { delete static_cast<Platform::ErrorBox*>(p); },
              nullptr, nullptr) == napi_ok) {
        box.release();
        napi_value ev_name = ohos::js::CreateString(cb_env, "error");
        napi_value ignored = nullptr;
        if (ev_name && ohos::js::Call(cb_env, recorder, "on", {ev_name, err_cb}, ignored)) {
          napi_create_reference(cb_env, err_cb, 1, &h->error_cb_ref);
        }
      }

      if (!h->active.load(std::memory_order_acquire)) {
        Platform::ChainStopAndReleaseOnUi(cb_env, h, false,
                                          h->pending_delete.load(std::memory_order_acquire));
        return;
      }

      napi_value profile = nullptr;
      napi_value config = nullptr;
      if (napi_create_object(cb_env, &profile) != napi_ok ||
          napi_create_object(cb_env, &config) != napi_ok) {
        Platform::ChainStopAndReleaseOnUi(cb_env, h, false, true);
        Platform::NotifyFailure(h, "Failed to construct AVRecorder config");
        return;
      }

      auto set_i32 = [&](napi_value obj, const char* key, int32_t val) {
        napi_value v = nullptr;
        napi_create_int32(cb_env, val, &v);
        napi_set_named_property(cb_env, obj, key, v);
      };
      auto set_str = [&](napi_value obj, const char* key, const std::string& val) {
        napi_value v = ohos::js::CreateString(cb_env, val);
        if (v) {
          napi_set_named_property(cb_env, obj, key, v);
        }
      };

      set_i32(profile, "audioBitrate", opts_copy.bit_rate);
      set_i32(profile, "audioChannels", opts_copy.channels);
      set_str(profile, "audioCodec", "audio/mp4a-latm");
      set_i32(profile, "audioSampleRate", opts_copy.sample_rate);
      set_str(profile, "fileFormat", "m4a");

      set_i32(config, "audioSourceType", kOhosAudioSourceMic);
      napi_set_named_property(cb_env, config, "profile", profile);
      set_str(config, "url", "fd://" + std::to_string(h->fd));

      napi_value prep_promise = nullptr;
      if (!ohos::js::Call(cb_env, recorder, "prepare", {config}, prep_promise) || !prep_promise) {
        Platform::ChainStopAndReleaseOnUi(cb_env, h, false, true);
        Platform::NotifyFailure(h, "AVRecorder prepare() call failed");
        return;
      }

      auto on_prepared = [h](napi_env p_env, napi_value) {
        if (ohos::EnvironmentGeneration() != h->generation || !h->recorder_ref) {
          Platform::ReleaseRefsAndCloseFd(h, true, true);
          return;
        }
        if (!h->active.load(std::memory_order_acquire)) {
          Platform::ChainStopAndReleaseOnUi(p_env, h, false,
                                            h->pending_delete.load(std::memory_order_acquire));
          return;
        }
        napi_value rec = nullptr;
        napi_value start_promise = nullptr;
        if (napi_get_reference_value(p_env, h->recorder_ref, &rec) != napi_ok || !rec ||
            !ohos::js::Call(p_env, rec, "start", {}, start_promise) || !start_promise) {
          Platform::ChainStopAndReleaseOnUi(p_env, h, false, true);
          Platform::NotifyFailure(h, "AVRecorder start() call failed");
          return;
        }
        auto on_started = [h](napi_env s_env, napi_value) {
          h->started.store(true, std::memory_order_release);
          if (!h->active.load(std::memory_order_acquire)) {
            Platform::ChainStopAndReleaseOnUi(s_env, h,
                                              h->pending_stop.load(std::memory_order_acquire),
                                              h->pending_delete.load(std::memory_order_acquire));
            return;
          }
          if (h->pending_pause.load(std::memory_order_acquire) &&
              ohos::EnvironmentGeneration() == h->generation && h->recorder_ref) {
            napi_value cur_rec = nullptr;
            napi_value pause_promise = nullptr;
            if (napi_get_reference_value(s_env, h->recorder_ref, &cur_rec) == napi_ok && cur_rec &&
                ohos::js::Call(s_env, cur_rec, "pause", {}, pause_promise) && pause_promise) {
              ohos::AttachPromiseCallbacks(s_env, pause_promise, [](napi_env, napi_value) {},
                                           [](napi_env, napi_value) {});
            }
          }
        };
        auto on_start_reject = [h](napi_env s_env, napi_value) {
          Platform::ChainStopAndReleaseOnUi(s_env, h, false, true);
          Platform::NotifyFailure(h, "AVRecorder start() rejected");
        };
        auto on_start_cancel = [h]() { Platform::ReleaseRefsAndCloseFd(h, true, false); };
        if (!ohos::AttachPromiseCallbacks(p_env, start_promise, on_started, on_start_reject,
                                          on_start_cancel)) {
          Platform::ChainStopAndReleaseOnUi(p_env, h, false, true);
          Platform::NotifyFailure(h, "Failed to observe AVRecorder start()");
        }
      };

      auto on_prep_reject = [h](napi_env p_env, napi_value) {
        Platform::ChainStopAndReleaseOnUi(p_env, h, false, true);
        Platform::NotifyFailure(h, "AVRecorder prepare() rejected");
      };
      auto on_prep_cancel = [h]() { Platform::ReleaseRefsAndCloseFd(h, true, false); };
      if (!ohos::AttachPromiseCallbacks(cb_env, prep_promise, on_prepared, on_prep_reject,
                                        on_prep_cancel)) {
        Platform::ChainStopAndReleaseOnUi(cb_env, h, false, true);
        Platform::NotifyFailure(h, "Failed to observe AVRecorder prepare()");
      }
    };

    auto on_create_reject = [h](napi_env, napi_value) {
      Platform::ReleaseRefsAndCloseFd(h, true, true);
      Platform::NotifyFailure(h, "createAVRecorder() rejected");
    };
    auto on_create_cancel = [h]() { Platform::ReleaseRefsAndCloseFd(h, true, false); };
    submitted = ohos::AttachPromiseCallbacks(env, create_promise, on_created, on_create_reject,
                                             on_create_cancel);
  });

  if (!submitted) {
    Platform::ReleaseRefsAndCloseFd(h, true, true);
    return false;
  }

  {
    std::lock_guard<std::mutex> lock(platform->av_mutex);
    platform->av_handle = h;
    platform->output_path = options.output_path;
    platform->av_paused.store(false, std::memory_order_release);
    platform->av_accumulated_seconds = 0.0;
    platform->av_segment_start = std::chrono::steady_clock::now();
    platform->mode = Platform::Mode::AvRecorderFile;
  }

  if (options.meter_interval_ms > 0) {
    platform->meter_stop.store(false, std::memory_order_release);
    const int interval_ms = std::max(options.meter_interval_ms, 20);
    Platform* plat = platform;
    // Non-blocking periodic poster: wraps UI work in ohos::WithEnvironment (opening a proper
    // napi_handle_scope) and verifies EnvironmentGeneration() so local handles never leak and
    // Stop()/Cancel()/dtor on the UI thread can join meter_thread without deadlock.
    platform->meter_thread = std::thread([plat, h, interval_ms]() {
      while (!plat->meter_stop.load(std::memory_order_acquire) &&
             h->active.load(std::memory_order_acquire)) {
        {
          std::unique_lock<std::mutex> lk(plat->meter_cv_mutex);
          plat->meter_cv.wait_for(lk, std::chrono::milliseconds(interval_ms), [plat, h] {
            return plat->meter_stop.load(std::memory_order_acquire) ||
                   !h->active.load(std::memory_order_acquire);
          });
        }
        if (plat->meter_stop.load(std::memory_order_acquire) ||
            !h->active.load(std::memory_order_acquire)) {
          break;
        }
        if (plat->av_paused.load(std::memory_order_acquire) ||
            !h->started.load(std::memory_order_acquire)) {
          continue;
        }
        ohos::Post([h]() {
          ohos::WithEnvironment([h](napi_env env) {
            if (ohos::EnvironmentGeneration() != h->generation ||
                !h->active.load(std::memory_order_acquire) ||
                !h->started.load(std::memory_order_acquire) || !h->recorder_ref) {
              return;
            }
            napi_value recorder = nullptr;
            if (napi_get_reference_value(env, h->recorder_ref, &recorder) != napi_ok || !recorder) {
              return;
            }
            napi_value promise = nullptr;
            if (!ohos::js::Call(env, recorder, "getAudioCapturerMaxAmplitude", {}, promise) ||
                !promise) {
              return;
            }
            ohos::AttachPromiseCallbacks(
                env, promise,
                [h](napi_env res_env, napi_value val) {
                  if (!val) {
                    return;
                  }
                  int32_t amp = -1;
                  if (napi_get_value_int32(res_env, val, &amp) != napi_ok || amp < 0) {
                    return;
                  }
                  const double db =
                      audio_recorder_dsp::LinearAmplitudeToDb(static_cast<double>(amp) / 32767.0);
                  std::lock_guard<std::mutex> lock(h->cb_mutex);
                  if (h->active.load(std::memory_order_acquire) && h->impl) {
                    h->impl->EmitMeter(db, db);
                  }
                },
                [](napi_env, napi_value) {});
          });
        });
      }
    });
  }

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

  if (!platform->StartOhAudio(options.sample_rate, options.channels, true, session)) {
    session->StopAndJoin(true);
    return false;
  }

  platform->pcm_session = std::move(session);
  platform->output_path.clear();
  return true;
}

bool AudioRecorder::Impl::PlatformPause() {
  if (platform->mode == Platform::Mode::AvRecorderFile) {
    std::shared_ptr<Platform::AvRecorderHandle> h;
    {
      std::lock_guard<std::mutex> lock(platform->av_mutex);
      h = platform->av_handle;
      if (!h) {
        return false;
      }
      const auto now = std::chrono::steady_clock::now();
      platform->av_accumulated_seconds +=
          std::chrono::duration<double>(now - platform->av_segment_start).count();
      platform->av_paused.store(true, std::memory_order_release);
    }
    h->pending_pause.store(true, std::memory_order_release);
    if (h->started.load(std::memory_order_acquire)) {
      ohos::WithEnvironment([h](napi_env env) {
        if (ohos::EnvironmentGeneration() != h->generation ||
            !h->active.load(std::memory_order_acquire) || !h->recorder_ref) {
          return;
        }
        napi_value recorder = nullptr;
        napi_value promise = nullptr;
        if (napi_get_reference_value(env, h->recorder_ref, &recorder) == napi_ok && recorder &&
            ohos::js::Call(env, recorder, "pause", {}, promise) && promise) {
          ohos::AttachPromiseCallbacks(env, promise, [](napi_env, napi_value) {},
                                       [](napi_env, napi_value) {});
        }
      });
    }
    return true;
  }

  if (platform->pcm_session) {
    platform->pcm_session->SetPaused(true);
    if (platform->ohaudio_capturer) {
      const auto& oh = GetOhAudio();
      if (oh.capturer_pause) {
        oh.capturer_pause(platform->ohaudio_capturer);
      }
    }
    return true;
  }
  return false;
}

bool AudioRecorder::Impl::PlatformResume() {
  if (platform->mode == Platform::Mode::AvRecorderFile) {
    std::shared_ptr<Platform::AvRecorderHandle> h;
    {
      std::lock_guard<std::mutex> lock(platform->av_mutex);
      h = platform->av_handle;
      if (!h) {
        return false;
      }
      platform->av_segment_start = std::chrono::steady_clock::now();
      platform->av_paused.store(false, std::memory_order_release);
    }
    h->pending_pause.store(false, std::memory_order_release);
    if (h->started.load(std::memory_order_acquire)) {
      ohos::WithEnvironment([h](napi_env env) {
        if (ohos::EnvironmentGeneration() != h->generation ||
            !h->active.load(std::memory_order_acquire) || !h->recorder_ref) {
          return;
        }
        napi_value recorder = nullptr;
        napi_value promise = nullptr;
        if (napi_get_reference_value(env, h->recorder_ref, &recorder) == napi_ok && recorder &&
            ohos::js::Call(env, recorder, "resume", {}, promise) && promise) {
          ohos::AttachPromiseCallbacks(env, promise, [](napi_env, napi_value) {},
                                       [](napi_env, napi_value) {});
        }
      });
    }
    return true;
  }

  if (platform->pcm_session) {
    if (platform->ohaudio_capturer) {
      const auto& oh = GetOhAudio();
      if (oh.capturer_start) {
        oh.capturer_start(platform->ohaudio_capturer);
      }
    }
    platform->pcm_session->SetPaused(false);
    return true;
  }
  return false;
}

bool AudioRecorder::Impl::PlatformStop(std::string& out_file_path,
                                       double& out_duration,
                                       std::string& out_error) {
  if (platform->mode == Platform::Mode::AvRecorderFile) {
    out_duration = PlatformGetDuration();
    out_file_path = platform->output_path;
    platform->ReleaseAvRecorder(true, false);
    platform->output_path.clear();
    platform->mode = Platform::Mode::None;
    return true;
  }

  if (platform->pcm_session) {
    platform->StopOhAudio();
    const bool ok = platform->pcm_session->StopAndJoin(false);
    out_file_path = platform->output_path;
    out_duration = platform->pcm_session->GetDurationSeconds();
    if (!ok) {
      out_error = platform->pcm_session->GetErrorMessage();
    }
    platform->pcm_session.reset();
    platform->output_path.clear();
    platform->mode = Platform::Mode::None;
    return ok;
  }
  return false;
}

bool AudioRecorder::Impl::PlatformCancel() {
  if (platform->mode == Platform::Mode::AvRecorderFile) {
    platform->ReleaseAvRecorder(true, true);
    platform->output_path.clear();
    platform->av_accumulated_seconds = 0.0;
    platform->mode = Platform::Mode::None;
    return true;
  }

  platform->StopOhAudio();
  if (platform->pcm_session) {
    platform->pcm_session->StopAndJoin(true);
    platform->pcm_session.reset();
  }
  if (!platform->output_path.empty()) {
    audio_recorder_dsp::RemoveUtf8File(platform->output_path);
    platform->output_path.clear();
  }
  platform->mode = Platform::Mode::None;
  return true;
}

double AudioRecorder::Impl::PlatformGetDuration() const {
  if (!platform) {
    return 0.0;
  }
  if (platform->mode == Platform::Mode::AvRecorderFile) {
    std::lock_guard<std::mutex> lock(platform->av_mutex);
    double total = platform->av_accumulated_seconds;
    if (!platform->av_paused.load(std::memory_order_acquire) && platform->av_handle) {
      const auto now = std::chrono::steady_clock::now();
      total += std::chrono::duration<double>(now - platform->av_segment_start).count();
    }
    return total;
  }
  if (platform->pcm_session) {
    return platform->pcm_session->GetDurationSeconds();
  }
  return 0.0;
}

}  // namespace nativeapi
