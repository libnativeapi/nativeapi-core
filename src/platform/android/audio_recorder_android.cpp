#include "../../audio_recorder_impl.h"
#include "../../foundation/log.h"
#include "android_runtime.h"

#include <aaudio/AAudio.h>
#include <dlfcn.h>
#include <jni.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace nativeapi {
namespace {

// Android MediaRecorder constants.
constexpr jint kAudioSourceMic = 1;
constexpr jint kOutputFormatMpeg4 = 2;
constexpr jint kOutputFormatOgg = 11;  // API 29+
constexpr jint kAudioEncoderAac = 3;
constexpr jint kAudioEncoderOpus = 7;  // API 29+

// Android AudioFormat / AudioRecord constants (API < 26 fallback).
constexpr jint kChannelInMono = 16;
constexpr jint kChannelInStereo = 12;
constexpr jint kEncodingPcm16Bit = 2;

// RAII local-reference frame ensuring zero local-ref leaks on long-lived JNI threads.
class ScopedLocalFrame {
 public:
  ScopedLocalFrame(JNIEnv* env, jint capacity) : env_(env) {
    if (env_ && env_->PushLocalFrame(capacity) == JNI_OK) {
      pushed_ = true;
    } else if (env_) {
      android::ClearException(env_);
    }
  }
  ~ScopedLocalFrame() {
    if (env_ && pushed_) {
      env_->PopLocalFrame(nullptr);
    }
  }
  ScopedLocalFrame(const ScopedLocalFrame&) = delete;
  ScopedLocalFrame& operator=(const ScopedLocalFrame&) = delete;
  explicit operator bool() const { return pushed_; }

 private:
  JNIEnv* env_ = nullptr;
  bool pushed_ = false;
};

jclass CheckedFindClass(JNIEnv* env, const char* name) {
  if (!env) {
    return nullptr;
  }
  jclass cls = env->FindClass(name);
  if (android::ClearException(env)) {
    return nullptr;
  }
  return cls;
}

jmethodID CheckedGetMethodID(JNIEnv* env, jclass cls, const char* name, const char* sig) {
  if (!env || !cls) {
    return nullptr;
  }
  jmethodID mid = env->GetMethodID(cls, name, sig);
  if (android::ClearException(env)) {
    return nullptr;
  }
  return mid;
}

jmethodID CheckedGetStaticMethodID(JNIEnv* env, jclass cls, const char* name, const char* sig) {
  if (!env || !cls) {
    return nullptr;
  }
  jmethodID mid = env->GetStaticMethodID(cls, name, sig);
  if (android::ClearException(env)) {
    return nullptr;
  }
  return mid;
}

int GetAndroidApiLevel(JNIEnv* env) {
  if (!env) {
    return 0;
  }
  ScopedLocalFrame frame(env, 8);
  if (!frame) {
    return 0;
  }
  jclass cls = CheckedFindClass(env, "android/os/Build$VERSION");
  if (!cls) {
    return 0;
  }
  jfieldID field = env->GetStaticFieldID(cls, "SDK_INT", "I");
  if (android::ClearException(env) || !field) {
    return 0;
  }
  const int level = env->GetStaticIntField(cls, field);
  if (android::ClearException(env)) {
    return 0;
  }
  return level;
}

int CachedAndroidApiLevel() {
  static std::atomic<int> cached{0};
  int level = cached.load(std::memory_order_acquire);
  if (level > 0) {
    return level;
  }
  android::Environment env;
  if (!env) {
    return 0;
  }
  level = GetAndroidApiLevel(env.get());
  if (level > 0) {
    cached.store(level, std::memory_order_release);
  }
  return level;
}

// Dynamically loaded libaaudio.so so binaries remain compatible with Android API 24-25.
struct AAudioLib {
  void* handle = nullptr;
  aaudio_result_t (*create_builder)(AAudioStreamBuilder**) = nullptr;
  void (*set_direction)(AAudioStreamBuilder*, aaudio_direction_t) = nullptr;
  void (*set_sample_rate)(AAudioStreamBuilder*, int32_t) = nullptr;
  void (*set_channel_count)(AAudioStreamBuilder*, int32_t) = nullptr;
  void (*set_format)(AAudioStreamBuilder*, aaudio_format_t) = nullptr;
  void (*set_performance_mode)(AAudioStreamBuilder*, aaudio_performance_mode_t) = nullptr;
  void (*set_sharing_mode)(AAudioStreamBuilder*, aaudio_sharing_mode_t) = nullptr;
  void (*set_input_preset)(AAudioStreamBuilder*, aaudio_input_preset_t) = nullptr;
  void (*set_data_callback)(AAudioStreamBuilder*, AAudioStream_dataCallback, void*) = nullptr;
  void (*set_error_callback)(AAudioStreamBuilder*, AAudioStream_errorCallback, void*) = nullptr;
  aaudio_result_t (*open_stream)(AAudioStreamBuilder*, AAudioStream**) = nullptr;
  aaudio_result_t (*delete_builder)(AAudioStreamBuilder*) = nullptr;
  aaudio_result_t (*request_start)(AAudioStream*) = nullptr;
  aaudio_result_t (*request_pause)(AAudioStream*) = nullptr;
  aaudio_result_t (*request_stop)(AAudioStream*) = nullptr;
  aaudio_result_t (*close_stream)(AAudioStream*) = nullptr;

  AAudioLib() {
    handle = dlopen("libaaudio.so", RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
      return;
    }
    create_builder = reinterpret_cast<decltype(create_builder)>(
        dlsym(handle, "AAudio_createStreamBuilder"));
    set_direction = reinterpret_cast<decltype(set_direction)>(
        dlsym(handle, "AAudioStreamBuilder_setDirection"));
    set_sample_rate = reinterpret_cast<decltype(set_sample_rate)>(
        dlsym(handle, "AAudioStreamBuilder_setSampleRate"));
    set_channel_count = reinterpret_cast<decltype(set_channel_count)>(
        dlsym(handle, "AAudioStreamBuilder_setChannelCount"));
    set_format =
        reinterpret_cast<decltype(set_format)>(dlsym(handle, "AAudioStreamBuilder_setFormat"));
    set_performance_mode = reinterpret_cast<decltype(set_performance_mode)>(
        dlsym(handle, "AAudioStreamBuilder_setPerformanceMode"));
    set_sharing_mode = reinterpret_cast<decltype(set_sharing_mode)>(
        dlsym(handle, "AAudioStreamBuilder_setSharingMode"));
    set_input_preset = reinterpret_cast<decltype(set_input_preset)>(
        dlsym(handle, "AAudioStreamBuilder_setInputPreset"));
    set_data_callback = reinterpret_cast<decltype(set_data_callback)>(
        dlsym(handle, "AAudioStreamBuilder_setDataCallback"));
    set_error_callback = reinterpret_cast<decltype(set_error_callback)>(
        dlsym(handle, "AAudioStreamBuilder_setErrorCallback"));
    open_stream =
        reinterpret_cast<decltype(open_stream)>(dlsym(handle, "AAudioStreamBuilder_openStream"));
    delete_builder =
        reinterpret_cast<decltype(delete_builder)>(dlsym(handle, "AAudioStreamBuilder_delete"));
    request_start =
        reinterpret_cast<decltype(request_start)>(dlsym(handle, "AAudioStream_requestStart"));
    request_pause =
        reinterpret_cast<decltype(request_pause)>(dlsym(handle, "AAudioStream_requestPause"));
    request_stop =
        reinterpret_cast<decltype(request_stop)>(dlsym(handle, "AAudioStream_requestStop"));
    close_stream =
        reinterpret_cast<decltype(close_stream)>(dlsym(handle, "AAudioStream_close"));
  }

  bool Ready() const {
    return create_builder && set_direction && set_sample_rate && set_channel_count && set_format &&
           set_data_callback && open_stream && delete_builder && request_start && request_stop &&
           close_stream;
  }
};

const AAudioLib& GetAAudio() {
  static const AAudioLib lib;
  return lib;
}

struct AAudioCallbackContext {
  audio_recorder_internal::PcmConsumerSession* session = nullptr;
  int channels = 1;
};

// Runs on AAudio's high-priority real-time audio thread:
// ZERO heap allocations, ZERO mutex locks, ZERO JNI calls, ZERO EmitAsync!
aaudio_data_callback_result_t OnAAudioData(AAudioStream* /*stream*/,
                                           void* user_data,
                                           void* audio_data,
                                           int32_t num_frames) {
  auto* ctx = static_cast<AAudioCallbackContext*>(user_data);
  if (!ctx || !ctx->session || !audio_data || num_frames <= 0) {
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
  }
  if (ctx->session->IsCapturingRealtime()) {
    const size_t sample_count =
        static_cast<size_t>(num_frames) * static_cast<size_t>(ctx->channels);
    ctx->session->ring_buffer.Push(static_cast<const int16_t*>(audio_data), sample_count);
  }
  return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

void OnAAudioError(AAudioStream* /*stream*/, void* user_data, aaudio_result_t /*error*/) {
  auto* ctx = static_cast<AAudioCallbackContext*>(user_data);
  if (ctx && ctx->session) {
    ctx->session->SignalBackendError();
  }
}

void CallVoidNoArg(JNIEnv* env, jobject obj, const char* method_name) {
  if (!env || !obj) {
    return;
  }
  jclass cls = env->GetObjectClass(obj);
  if (android::ClearException(env) || !cls) {
    return;
  }
  jmethodID mid = env->GetMethodID(cls, method_name, "()V");
  env->DeleteLocalRef(cls);
  if (!android::ClearException(env) && mid) {
    env->CallVoidMethod(obj, mid);
    android::ClearException(env);
  }
}

}  // namespace

struct AudioRecorder::Impl::Platform {
  enum class Mode { None, MediaRecorderFile, AAudioPcm, AudioRecordPcm };

  Mode mode = Mode::None;
  std::string output_path;

  // MediaRecorder state (AacM4a / OpusOgg).
  std::mutex mr_mutex;
  jobject media_recorder = nullptr;
  std::thread meter_thread;
  std::mutex meter_cv_mutex;
  std::condition_variable meter_cv;
  std::atomic<bool> meter_stop{false};
  std::atomic<bool> mr_paused{false};
  std::chrono::steady_clock::time_point mr_segment_start{};
  double mr_accumulated_seconds = 0.0;

  // PCM pipeline state (AAudio or AudioRecord fallback).
  std::shared_ptr<audio_recorder_internal::PcmConsumerSession> pcm_session;
  std::unique_ptr<AAudioCallbackContext> aaudio_ctx;
  AAudioStream* aaudio_stream = nullptr;

  // AudioRecord fallback reader thread (API < 26).
  std::thread audio_record_thread;
  std::atomic<bool> audio_record_stop{false};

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

  void ReleaseMediaRecorder(bool stop_first, bool delete_file) {
    StopMeterThread();

    jobject rec = nullptr;
    std::string path;
    {
      std::lock_guard<std::mutex> lock(mr_mutex);
      rec = media_recorder;
      media_recorder = nullptr;
      path = output_path;
      mr_paused.store(false, std::memory_order_release);
    }

    if (rec) {
      android::Environment env;
      if (env) {
        JNIEnv* jni = env.get();
        if (stop_first) {
          CallVoidNoArg(jni, rec, "stop");
        }
        CallVoidNoArg(jni, rec, "reset");
        CallVoidNoArg(jni, rec, "release");
        jni->DeleteGlobalRef(rec);
      }
    }

    if (delete_file && !path.empty()) {
      audio_recorder_dsp::RemoveUtf8File(path);
    }
  }

  void StopPcmBackend() {
    if (pcm_session) {
      pcm_session->SetPaused(true);
    }

    if (aaudio_stream) {
      const auto& aa = GetAAudio();
      if (aa.Ready()) {
        aa.request_stop(aaudio_stream);
        aa.close_stream(aaudio_stream);
      }
      aaudio_stream = nullptr;
      aaudio_ctx.reset();
    }

    audio_record_stop.store(true, std::memory_order_release);
    if (audio_record_thread.joinable()) {
      if (audio_record_thread.get_id() == std::this_thread::get_id()) {
        audio_record_thread.detach();
      } else {
        audio_record_thread.join();
      }
    }
  }

  bool StartAAudio(int sample_rate,
                   int channels,
                   const std::shared_ptr<audio_recorder_internal::PcmConsumerSession>& session) {
    const auto& aa = GetAAudio();
    if (!aa.Ready()) {
      return false;
    }

    AAudioStreamBuilder* builder = nullptr;
    if (aa.create_builder(&builder) != AAUDIO_OK || !builder) {
      return false;
    }

    auto ctx = std::make_unique<AAudioCallbackContext>();
    ctx->session = session.get();
    ctx->channels = channels;

    aa.set_direction(builder, AAUDIO_DIRECTION_INPUT);
    aa.set_sample_rate(builder, sample_rate);
    aa.set_channel_count(builder, channels);
    aa.set_format(builder, AAUDIO_FORMAT_PCM_I16);
    if (aa.set_performance_mode) {
      aa.set_performance_mode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    }
    if (aa.set_sharing_mode) {
      aa.set_sharing_mode(builder, AAUDIO_SHARING_MODE_SHARED);
    }
    if (aa.set_input_preset) {
      aa.set_input_preset(builder, AAUDIO_INPUT_PRESET_VOICE_RECOGNITION);
    }
    aa.set_data_callback(builder, OnAAudioData, ctx.get());
    if (aa.set_error_callback) {
      aa.set_error_callback(builder, OnAAudioError, ctx.get());
    }

    AAudioStream* stream = nullptr;
    const aaudio_result_t open_res = aa.open_stream(builder, &stream);
    aa.delete_builder(builder);
    if (open_res != AAUDIO_OK || !stream) {
      NATIVEAPI_LOG_WARN("AudioRecorder", "AAudio openStream failed: " << open_res);
      return false;
    }

    const aaudio_result_t start_res = aa.request_start(stream);
    if (start_res != AAUDIO_OK) {
      NATIVEAPI_LOG_WARN("AudioRecorder", "AAudio requestStart failed: " << start_res);
      aa.close_stream(stream);
      return false;
    }

    aaudio_ctx = std::move(ctx);
    aaudio_stream = stream;
    mode = Mode::AAudioPcm;
    return true;
  }

  bool StartAudioRecordFallback(
      int sample_rate,
      int channels,
      int frame_duration_ms,
      const std::shared_ptr<audio_recorder_internal::PcmConsumerSession>& session) {
    if (!android::IsInitialized()) {
      return false;
    }

    audio_record_stop.store(false, std::memory_order_release);
    std::mutex init_mutex;
    std::condition_variable init_cv;
    bool init_done = false;
    bool init_ok = false;

    const jint channel_config = (channels == 2) ? kChannelInStereo : kChannelInMono;
    const jint chunk_samples = std::max<jint>(
        channels * 128, (sample_rate * channels * std::clamp(frame_duration_ms, 10, 60)) / 1000);

    audio_record_thread = std::thread([&, sample_rate, channel_config, chunk_samples, session]() {
      auto signal_init = [&](bool ok) {
        {
          std::lock_guard<std::mutex> lock(init_mutex);
          init_ok = ok;
          init_done = true;
        }
        init_cv.notify_one();
      };

      android::Environment env;
      if (!env) {
        signal_init(false);
        return;
      }
      JNIEnv* jni = env.get();
      ScopedLocalFrame frame(jni, 16);
      if (!frame) {
        signal_init(false);
        return;
      }

      jclass ar_cls = CheckedFindClass(jni, "android/media/AudioRecord");
      jmethodID get_min =
          ar_cls ? CheckedGetStaticMethodID(jni, ar_cls, "getMinBufferSize", "(III)I") : nullptr;
      jmethodID ctor = get_min ? CheckedGetMethodID(jni, ar_cls, "<init>", "(IIIII)V") : nullptr;
      jmethodID start_rec =
          ctor ? CheckedGetMethodID(jni, ar_cls, "startRecording", "()V") : nullptr;
      jmethodID read_mid =
          start_rec ? CheckedGetMethodID(jni, ar_cls, "read", "([SII)I") : nullptr;
      jmethodID stop_mid = read_mid ? CheckedGetMethodID(jni, ar_cls, "stop", "()V") : nullptr;
      jmethodID release_mid =
          stop_mid ? CheckedGetMethodID(jni, ar_cls, "release", "()V") : nullptr;
      jmethodID get_state =
          release_mid ? CheckedGetMethodID(jni, ar_cls, "getState", "()I") : nullptr;

      if (!get_state) {
        signal_init(false);
        return;
      }

      jint min_bytes = jni->CallStaticIntMethod(ar_cls, get_min, sample_rate, channel_config,
                                                kEncodingPcm16Bit);
      if (android::ClearException(jni) || min_bytes <= 0) {
        signal_init(false);
        return;
      }

      const jint buffer_bytes =
          std::max<jint>(min_bytes * 2, chunk_samples * static_cast<jint>(sizeof(int16_t)) * 4);
      jobject recorder = jni->NewObject(ar_cls, ctor, kAudioSourceMic, sample_rate, channel_config,
                                        kEncodingPcm16Bit, buffer_bytes);
      if (android::ClearException(jni) || !recorder) {
        signal_init(false);
        return;
      }

      const jint state = jni->CallIntMethod(recorder, get_state);
      if (android::ClearException(jni) || state != 1 /* STATE_INITIALIZED */) {
        jni->CallVoidMethod(recorder, release_mid);
        android::ClearException(jni);
        signal_init(false);
        return;
      }

      jni->CallVoidMethod(recorder, start_rec);
      if (android::ClearException(jni)) {
        jni->CallVoidMethod(recorder, release_mid);
        android::ClearException(jni);
        signal_init(false);
        return;
      }

      // Pre-allocate Java short[] and native scratch buffer ONCE before entering the read loop.
      jshortArray java_buf = jni->NewShortArray(chunk_samples);
      if (android::ClearException(jni) || !java_buf) {
        jni->CallVoidMethod(recorder, stop_mid);
        android::ClearException(jni);
        jni->CallVoidMethod(recorder, release_mid);
        android::ClearException(jni);
        signal_init(false);
        return;
      }
      std::vector<int16_t> native_buf(static_cast<size_t>(chunk_samples), 0);

      signal_init(true);

      while (!audio_record_stop.load(std::memory_order_acquire)) {
        const jint read_count =
            jni->CallIntMethod(recorder, read_mid, java_buf, 0, chunk_samples);
        if (android::ClearException(jni) || read_count < 0) {
          if (!audio_record_stop.load(std::memory_order_acquire)) {
            session->SignalBackendError();
          }
          break;
        }
        if (read_count > 0 && session->IsCapturingRealtime()) {
          jni->GetShortArrayRegion(java_buf, 0, read_count,
                                   reinterpret_cast<jshort*>(native_buf.data()));
          if (!android::ClearException(jni)) {
            session->ring_buffer.Push(native_buf.data(), static_cast<size_t>(read_count));
          }
        }
      }

      jni->CallVoidMethod(recorder, stop_mid);
      android::ClearException(jni);
      jni->CallVoidMethod(recorder, release_mid);
      android::ClearException(jni);
    });

    {
      std::unique_lock<std::mutex> lock(init_mutex);
      init_cv.wait(lock, [&] { return init_done; });
    }
    if (!init_ok) {
      audio_record_stop.store(true, std::memory_order_release);
      if (audio_record_thread.joinable()) {
        audio_record_thread.join();
      }
      return false;
    }
    mode = Mode::AudioRecordPcm;
    return true;
  }
};

bool AudioRecorder::Impl::PlatformIsSupported() {
  return android::IsInitialized();
}

bool AudioRecorder::Impl::PlatformIsFormatSupported(AudioRecordFormat format) {
  if (!PlatformIsSupported()) {
    return false;
  }
  switch (format) {
    case AudioRecordFormat::AacM4a:
    case AudioRecordFormat::WavPcm16:
      return true;
    case AudioRecordFormat::OpusOgg:
      return CachedAndroidApiLevel() >= 29;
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
  if (platform->mode == Platform::Mode::MediaRecorderFile) {
    platform->ReleaseMediaRecorder(true, true);
  } else {
    platform->StopPcmBackend();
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
    if (!platform->StartAAudio(options.sample_rate, options.channels, session) &&
        !platform->StartAudioRecordFallback(options.sample_rate, options.channels, 40, session)) {
      session->StopAndJoin(true);
      return false;
    }
    platform->pcm_session = std::move(session);
    platform->output_path = options.output_path;
    return true;
  }

  // Compressed file recording (AacM4a / OpusOgg) via android.media.MediaRecorder.
  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    return false;
  }
  JNIEnv* jni = env.get();
  ScopedLocalFrame frame(jni, 32);
  if (!frame) {
    return false;
  }
  const int api = GetAndroidApiLevel(jni);
  if (options.format == AudioRecordFormat::OpusOgg && api < 29) {
    return false;
  }

  jclass mr_cls = CheckedFindClass(jni, "android/media/MediaRecorder");
  if (!mr_cls) {
    return false;
  }

  jobject mr_local = nullptr;
  if (api >= 31) {
    jmethodID ctor_ctx = CheckedGetMethodID(jni, mr_cls, "<init>", "(Landroid/content/Context;)V");
    if (ctor_ctx) {
      mr_local = jni->NewObject(mr_cls, ctor_ctx, context);
      if (android::ClearException(jni)) {
        mr_local = nullptr;
      }
    }
  }
  if (!mr_local) {
    jmethodID ctor = CheckedGetMethodID(jni, mr_cls, "<init>", "()V");
    if (ctor) {
      mr_local = jni->NewObject(mr_cls, ctor);
      if (android::ClearException(jni)) {
        mr_local = nullptr;
      }
    }
  }
  if (!mr_local) {
    return false;
  }

  auto fail_mr = [&]() -> bool {
    CallVoidNoArg(jni, mr_local, "reset");
    CallVoidNoArg(jni, mr_local, "release");
    audio_recorder_dsp::RemoveUtf8File(options.output_path);
    return false;
  };

  auto call_int = [&](const char* name, jint value) -> bool {
    jmethodID mid = CheckedGetMethodID(jni, mr_cls, name, "(I)V");
    if (!mid) {
      return false;
    }
    jni->CallVoidMethod(mr_local, mid, value);
    return !android::ClearException(jni);
  };

  const jint out_fmt =
      (options.format == AudioRecordFormat::OpusOgg) ? kOutputFormatOgg : kOutputFormatMpeg4;
  const jint encoder =
      (options.format == AudioRecordFormat::OpusOgg) ? kAudioEncoderOpus : kAudioEncoderAac;

  if (!call_int("setAudioSource", kAudioSourceMic) || !call_int("setOutputFormat", out_fmt) ||
      !call_int("setAudioEncoder", encoder) ||
      !call_int("setAudioSamplingRate", options.sample_rate) ||
      !call_int("setAudioChannels", options.channels) ||
      !call_int("setAudioEncodingBitRate", options.bit_rate)) {
    return fail_mr();
  }

  jmethodID set_out_file = CheckedGetMethodID(jni, mr_cls, "setOutputFile", "(Ljava/lang/String;)V");
  if (!set_out_file) {
    return fail_mr();
  }
  jstring jpath = android::ToJavaString(jni, options.output_path);
  if (android::ClearException(jni) || !jpath) {
    return fail_mr();
  }
  jni->CallVoidMethod(mr_local, set_out_file, jpath);
  if (android::ClearException(jni)) {
    return fail_mr();
  }

  jmethodID prepare_mid = CheckedGetMethodID(jni, mr_cls, "prepare", "()V");
  if (!prepare_mid) {
    return fail_mr();
  }
  jmethodID start_mid = CheckedGetMethodID(jni, mr_cls, "start", "()V");
  if (!start_mid) {
    return fail_mr();
  }
  jni->CallVoidMethod(mr_local, prepare_mid);
  if (android::ClearException(jni)) {
    return fail_mr();
  }
  jni->CallVoidMethod(mr_local, start_mid);
  if (android::ClearException(jni)) {
    return fail_mr();
  }

  jobject mr_global = jni->NewGlobalRef(mr_local);
  if (android::ClearException(jni) || !mr_global) {
    return fail_mr();
  }

  {
    std::lock_guard<std::mutex> lock(platform->mr_mutex);
    platform->media_recorder = mr_global;
    platform->output_path = options.output_path;
    platform->mr_paused.store(false, std::memory_order_release);
    platform->mr_accumulated_seconds = 0.0;
    platform->mr_segment_start = std::chrono::steady_clock::now();
    platform->mode = Platform::Mode::MediaRecorderFile;
  }

  if (options.meter_interval_ms > 0) {
    platform->meter_stop.store(false, std::memory_order_release);
    const int interval_ms = std::max(options.meter_interval_ms, 15);
    Platform* plat = platform;
    AudioRecorder::Impl* self = this;
    platform->meter_thread = std::thread([plat, self, interval_ms]() {
      android::Environment worker_env;
      if (!worker_env) {
        return;
      }
      JNIEnv* wjni = worker_env.get();
      jmethodID get_amp = nullptr;
      {
        ScopedLocalFrame lookup_frame(wjni, 8);
        if (!lookup_frame) {
          return;
        }
        jclass cls = CheckedFindClass(wjni, "android/media/MediaRecorder");
        if (!cls) {
          return;
        }
        get_amp = CheckedGetMethodID(wjni, cls, "getMaxAmplitude", "()I");
      }
      if (!get_amp) {
        return;
      }

      while (!plat->meter_stop.load(std::memory_order_acquire)) {
        {
          std::unique_lock<std::mutex> lk(plat->meter_cv_mutex);
          plat->meter_cv.wait_for(lk, std::chrono::milliseconds(interval_ms),
                                  [plat] { return plat->meter_stop.load(std::memory_order_acquire); });
        }
        if (plat->meter_stop.load(std::memory_order_acquire)) {
          break;
        }
        if (plat->mr_paused.load(std::memory_order_acquire)) {
          continue;
        }
        jint amp = -1;
        {
          std::lock_guard<std::mutex> lock(plat->mr_mutex);
          if (plat->media_recorder) {
            amp = wjni->CallIntMethod(plat->media_recorder, get_amp);
            if (android::ClearException(wjni)) {
              amp = -1;
            }
          }
        }
        if (amp >= 0) {
          const double db =
              audio_recorder_dsp::LinearAmplitudeToDb(static_cast<double>(amp) / 32767.0);
          self->EmitMeter(db, db);
        }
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

  if (!platform->StartAAudio(options.sample_rate, options.channels, session) &&
      !platform->StartAudioRecordFallback(options.sample_rate, options.channels,
                                          options.frame_duration_ms, session)) {
    session->StopAndJoin(true);
    return false;
  }

  platform->pcm_session = std::move(session);
  platform->output_path.clear();
  return true;
}

bool AudioRecorder::Impl::PlatformPause() {
  if (platform->mode == Platform::Mode::MediaRecorderFile) {
    android::Environment env;
    if (!env) {
      return false;
    }
    JNIEnv* jni = env.get();
    ScopedLocalFrame frame(jni, 8);
    if (!frame) {
      return false;
    }
    std::lock_guard<std::mutex> lock(platform->mr_mutex);
    if (!platform->media_recorder) {
      return false;
    }
    jclass cls = jni->GetObjectClass(platform->media_recorder);
    if (android::ClearException(jni) || !cls) {
      return false;
    }
    jmethodID mid = CheckedGetMethodID(jni, cls, "pause", "()V");
    if (!mid) {
      return false;
    }
    jni->CallVoidMethod(platform->media_recorder, mid);
    if (android::ClearException(jni)) {
      return false;
    }
    const auto now = std::chrono::steady_clock::now();
    platform->mr_accumulated_seconds +=
        std::chrono::duration<double>(now - platform->mr_segment_start).count();
    platform->mr_paused.store(true, std::memory_order_release);
    return true;
  }

  if (platform->pcm_session) {
    platform->pcm_session->SetPaused(true);
    if (platform->aaudio_stream) {
      const auto& aa = GetAAudio();
      if (aa.request_pause) {
        aa.request_pause(platform->aaudio_stream);
      }
    }
    return true;
  }
  return false;
}

bool AudioRecorder::Impl::PlatformResume() {
  if (platform->mode == Platform::Mode::MediaRecorderFile) {
    android::Environment env;
    if (!env) {
      return false;
    }
    JNIEnv* jni = env.get();
    ScopedLocalFrame frame(jni, 8);
    if (!frame) {
      return false;
    }
    std::lock_guard<std::mutex> lock(platform->mr_mutex);
    if (!platform->media_recorder) {
      return false;
    }
    jclass cls = jni->GetObjectClass(platform->media_recorder);
    if (android::ClearException(jni) || !cls) {
      return false;
    }
    jmethodID mid = CheckedGetMethodID(jni, cls, "resume", "()V");
    if (!mid) {
      return false;
    }
    jni->CallVoidMethod(platform->media_recorder, mid);
    if (android::ClearException(jni)) {
      return false;
    }
    platform->mr_segment_start = std::chrono::steady_clock::now();
    platform->mr_paused.store(false, std::memory_order_release);
    return true;
  }

  if (platform->pcm_session) {
    if (platform->aaudio_stream) {
      const auto& aa = GetAAudio();
      if (aa.request_start) {
        aa.request_start(platform->aaudio_stream);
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
  if (platform->mode == Platform::Mode::MediaRecorderFile) {
    out_duration = PlatformGetDuration();
    out_file_path = platform->output_path;
    platform->ReleaseMediaRecorder(true, false);
    platform->output_path.clear();
    platform->mode = Platform::Mode::None;
    return true;
  }

  if (platform->pcm_session) {
    platform->StopPcmBackend();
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
  if (platform->mode == Platform::Mode::MediaRecorderFile) {
    platform->ReleaseMediaRecorder(true, true);
    platform->output_path.clear();
    platform->mr_accumulated_seconds = 0.0;
    platform->mode = Platform::Mode::None;
    return true;
  }

  platform->StopPcmBackend();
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
  if (platform->mode == Platform::Mode::MediaRecorderFile) {
    std::lock_guard<std::mutex> lock(platform->mr_mutex);
    double total = platform->mr_accumulated_seconds;
    if (!platform->mr_paused.load(std::memory_order_acquire) && platform->media_recorder) {
      const auto now = std::chrono::steady_clock::now();
      total += std::chrono::duration<double>(now - platform->mr_segment_start).count();
    }
    return total;
  }
  if (platform->pcm_session) {
    return platform->pcm_session->GetDurationSeconds();
  }
  return 0.0;
}

}  // namespace nativeapi
