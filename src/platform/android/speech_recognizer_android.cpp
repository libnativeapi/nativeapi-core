#include "../../speech_recognizer_impl.h"
#include "android_runtime.h"

#include <jni.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace nativeapi {
namespace {

// android.speech.SpeechRecognizer error constants.
constexpr int kAndroidErrorAudio = 3;
constexpr int kAndroidErrorClient = 5;
constexpr int kAndroidErrorNoMatch = 7;
constexpr int kAndroidErrorRecognizerBusy = 8;
constexpr int kAndroidErrorInsufficientPermissions = 9;
constexpr int kAndroidErrorLanguageNotSupported = 12;
constexpr int kAndroidErrorLanguageUnavailable = 13;

SpeechRecognizerErrorCode MapAndroidError(int error) {
  switch (error) {
    case kAndroidErrorInsufficientPermissions:
      return SpeechRecognizerErrorCode::MicrophonePermissionDenied;
    case kAndroidErrorAudio:
      return SpeechRecognizerErrorCode::AudioInputUnavailable;
    case kAndroidErrorRecognizerBusy:
      return SpeechRecognizerErrorCode::RecognizerUnavailable;
    case kAndroidErrorLanguageNotSupported:
    case kAndroidErrorLanguageUnavailable:
      return SpeechRecognizerErrorCode::LanguageUnsupported;
    case kAndroidErrorClient:
      return SpeechRecognizerErrorCode::StartFailed;
    default:
      return SpeechRecognizerErrorCode::RecognitionFailed;
  }
}

struct AndroidSpeechRecState {
  explicit AndroidSpeechRecState(speech_recognizer_internal::EventSink event_sink, int64_t id)
      : sink(std::move(event_sink)), instance_id(id) {}

  speech_recognizer_internal::EventSink sink;
  int64_t instance_id = 0;

  mutable std::mutex mutex;
  bool alive = true;
  bool is_listening = false;
  std::string transcript;
  double audio_level = 0.0;
  jobject helper = nullptr;  // GlobalRef to dev.nativeapi.NativeApiSpeechRecognizer
};

std::atomic<int64_t> g_next_id{1};
std::mutex g_registry_mutex;
std::unordered_map<int64_t, std::weak_ptr<AndroidSpeechRecState>> g_instances;

std::mutex g_class_mutex;
jclass g_helper_class = nullptr;
bool g_class_checked = false;

std::shared_ptr<AndroidSpeechRecState> FindInstance(int64_t id) {
  std::lock_guard<std::mutex> lock(g_registry_mutex);
  auto it = g_instances.find(id);
  return it != g_instances.end() ? it->second.lock() : nullptr;
}

void JNICALL NativeOnPartial(JNIEnv* env, jclass, jlong instance_id, jstring jtext) {
  auto state = FindInstance(static_cast<int64_t>(instance_id));
  if (!state) return;
  const std::string text = android::FromJavaString(env, jtext);
  bool emit = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive) return;
    state->transcript = text;
    emit = true;
  }
  if (emit && state->sink.emit_partial) {
    state->sink.emit_partial(text);
  }
}

void JNICALL NativeOnFinal(JNIEnv* env, jclass, jlong instance_id, jstring jtext) {
  auto state = FindInstance(static_cast<int64_t>(instance_id));
  if (!state) return;
  const std::string text = android::FromJavaString(env, jtext);
  bool emit = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive) return;
    state->is_listening = false;
    state->audio_level = 0.0;
    if (!text.empty()) {
      state->transcript = text;
    }
    emit = true;
  }
  if (emit && state->sink.emit_final) {
    state->sink.emit_final(text);
  }
}

void JNICALL NativeOnRmsChanged(JNIEnv*, jclass, jlong instance_id, jfloat rms_db) {
  auto state = FindInstance(static_cast<int64_t>(instance_id));
  if (!state) return;
  const double level = speech_recognizer_internal::NormalizeAndroidRmsDb(static_cast<double>(rms_db));
  bool emit = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || !state->is_listening) return;
    state->audio_level = level;
    emit = true;
  }
  if (emit && state->sink.emit_audio_level) {
    state->sink.emit_audio_level(level);
  }
}

void JNICALL NativeOnError(JNIEnv* env, jclass, jlong instance_id, jint error_code, jstring jmsg) {
  auto state = FindInstance(static_cast<int64_t>(instance_id));
  if (!state) return;
  const std::string msg = android::FromJavaString(env, jmsg);
  std::string partial;
  bool emit_final = false;
  bool emit_failed = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive) return;
    state->is_listening = false;
    state->audio_level = 0.0;
    partial = state->transcript;
    if (error_code == kAndroidErrorNoMatch && !partial.empty()) {
      emit_final = true;
    } else {
      emit_failed = true;
    }
  }
  if (emit_final && state->sink.emit_final) {
    state->sink.emit_final(partial);
  } else if (emit_failed && state->sink.emit_failed) {
    state->sink.emit_failed(MapAndroidError(static_cast<int>(error_code)),
                            msg.empty() ? "Android SpeechRecognizer error" : msg, partial);
  }
}

jclass GetHelperClass(JNIEnv* env) {
  {
    std::lock_guard<std::mutex> lock(g_class_mutex);
    if (g_class_checked) {
      return g_helper_class;
    }
  }
  jclass local = android::LoadAppClass(env, "dev.nativeapi.NativeApiSpeechRecognizer");
  jclass global = nullptr;
  if (local) {
    global = static_cast<jclass>(env->NewGlobalRef(local));
    env->DeleteLocalRef(local);
  }
  if (global) {
    static const JNINativeMethod kMethods[] = {
        {"nativeOnPartial", "(JLjava/lang/String;)V", reinterpret_cast<void*>(&NativeOnPartial)},
        {"nativeOnFinal", "(JLjava/lang/String;)V", reinterpret_cast<void*>(&NativeOnFinal)},
        {"nativeOnRmsChanged", "(JF)V", reinterpret_cast<void*>(&NativeOnRmsChanged)},
        {"nativeOnError", "(JILjava/lang/String;)V", reinterpret_cast<void*>(&NativeOnError)},
    };
    env->RegisterNatives(global, kMethods,
                         static_cast<jint>(sizeof(kMethods) / sizeof(kMethods[0])));
    android::ClearException(env);
  }
  std::lock_guard<std::mutex> lock(g_class_mutex);
  if (!g_class_checked) {
    g_helper_class = global;
    g_class_checked = true;
  } else if (global) {
    env->DeleteGlobalRef(global);
  }
  return g_helper_class;
}

bool HasRecordAudioPermission(JNIEnv* env) {
  jobject context = android::ApplicationContext();
  if (!env || !context) return false;
  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) return false;
  jmethodID check_m =
      env->GetMethodID(ctx_cls, "checkSelfPermission", "(Ljava/lang/String;)I");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !check_m) {
    // Pre-API 23 installs grant manifest permissions automatically.
    return true;
  }
  jstring perm = android::ToJavaString(env, "android.permission.RECORD_AUDIO");
  const jint res = env->CallIntMethod(context, check_m, perm);
  android::ClearException(env);
  if (perm) env->DeleteLocalRef(perm);
  return res == 0;  // PackageManager.PERMISSION_GRANTED
}

bool IsAndroidRecognitionAvailable(JNIEnv* env) {
  jobject context = android::ApplicationContext();
  jclass cls = GetHelperClass(env);
  if (!env || !context || !cls) return false;
  jmethodID avail_m =
      env->GetStaticMethodID(cls, "isAvailable", "(Landroid/content/Context;)Z");
  if (android::ClearException(env) || !avail_m) return false;
  const jboolean avail = env->CallStaticBooleanMethod(cls, avail_m, context);
  android::ClearException(env);
  return avail == JNI_TRUE;
}

jobject EnsureHelper(JNIEnv* env, const std::shared_ptr<AndroidSpeechRecState>& state) {
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (state->helper) return state->helper;
  }
  jobject context = android::ApplicationContext();
  jclass cls = GetHelperClass(env);
  if (!context || !cls) return nullptr;
  jmethodID ctor = env->GetMethodID(cls, "<init>", "(Landroid/content/Context;J)V");
  if (android::ClearException(env) || !ctor) return nullptr;
  jobject local = env->NewObject(cls, ctor, context, static_cast<jlong>(state->instance_id));
  if (android::ClearException(env) || !local) return nullptr;
  jobject global = env->NewGlobalRef(local);
  env->DeleteLocalRef(local);
  if (!global) return nullptr;

  std::lock_guard<std::mutex> lock(state->mutex);
  if (!state->alive || state->helper) {
    jmethodID release_m = env->GetMethodID(cls, "release", "()V");
    if (!android::ClearException(env) && release_m) {
      env->CallVoidMethod(global, release_m);
      android::ClearException(env);
    }
    env->DeleteGlobalRef(global);
    return state->helper;
  }
  state->helper = global;
  return state->helper;
}

}  // namespace

struct SpeechRecognizer::Impl::Platform {
  std::shared_ptr<AndroidSpeechRecState> state;

  ~Platform() {
    if (!state) return;
    jobject helper_to_release = nullptr;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->alive = false;
      state->is_listening = false;
      state->sink.Reset();
      helper_to_release = state->helper;
      state->helper = nullptr;
    }
    {
      std::lock_guard<std::mutex> lock(g_registry_mutex);
      g_instances.erase(state->instance_id);
    }
    if (helper_to_release) {
      android::Environment env;
      if (env) {
        jclass cls = GetHelperClass(env.get());
        if (cls) {
          jmethodID release_m = env.get()->GetMethodID(cls, "release", "()V");
          if (!android::ClearException(env.get()) && release_m) {
            env.get()->CallVoidMethod(helper_to_release, release_m);
            android::ClearException(env.get());
          }
        }
        env.get()->DeleteGlobalRef(helper_to_release);
      }
    }
  }
};

bool SpeechRecognizer::IsSupported() {
  if (!android::IsInitialized() || !android::ApplicationContext()) return false;
  android::Environment env;
  return env && IsAndroidRecognitionAvailable(env.get());
}

SpeechRecognizer::Impl::Impl(SpeechRecognizer* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {
  const int64_t id = g_next_id.fetch_add(1, std::memory_order_relaxed);
  platform->state = std::make_shared<AndroidSpeechRecState>(MakeEventSink(), id);
  std::lock_guard<std::mutex> lock(g_registry_mutex);
  g_instances[id] = platform->state;
}

SpeechRecognizer::Impl::~Impl() = default;

SpeechAuthorizationStatus SpeechRecognizer::Impl::GetAuthorizationStatus() const {
  if (!android::IsInitialized()) return SpeechAuthorizationStatus::Unavailable;
  android::Environment env;
  if (!env || !IsAndroidRecognitionAvailable(env.get())) {
    return SpeechAuthorizationStatus::Unavailable;
  }
  return HasRecordAudioPermission(env.get()) ? SpeechAuthorizationStatus::Authorized
                                             : SpeechAuthorizationStatus::NotDetermined;
}

void SpeechRecognizer::Impl::RequestAuthorization(
    std::function<void(const SpeechAuthorizationResult&)> callback) {
  if (!android::IsInitialized()) {
    speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
        std::move(callback), SpeechAuthorizationStatus::Unavailable);
    return;
  }
  android::Environment env;
  if (!env || !IsAndroidRecognitionAvailable(env.get())) {
    speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
        std::move(callback), SpeechAuthorizationStatus::Unavailable);
    return;
  }
  if (HasRecordAudioPermission(env.get())) {
    speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
        std::move(callback), SpeechAuthorizationStatus::Authorized);
    return;
  }

  auto shared_cb =
      std::make_shared<std::function<void(const SpeechAuthorizationResult&)>>(std::move(callback));
  const int req_code = android::AllocatePermissionsRequest(
      [shared_cb](JNIEnv*, const std::vector<std::string>&, const std::vector<int>& grants) {
        const bool granted = !grants.empty() && grants[0] == 0;
        speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
            *shared_cb,
            granted ? SpeechAuthorizationStatus::Authorized : SpeechAuthorizationStatus::Denied);
      });
  if (req_code < 0 ||
      !android::RequestPermissions(env.get(), {"android.permission.RECORD_AUDIO"}, req_code)) {
    if (req_code >= 0) {
      android::CancelPermissionsRequest(req_code);
    }
    speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
        *shared_cb, SpeechAuthorizationStatus::Denied);
  }
}

bool SpeechRecognizer::Impl::Start(const SpeechRecognitionOptions& options) {
  if (!platform || !platform->state || !android::IsInitialized()) return false;
  android::Environment env;
  if (!env || !IsAndroidRecognitionAvailable(env.get())) {
    EmitFailed(SpeechRecognizerErrorCode::RecognizerUnavailable,
               "Android SpeechRecognizer is unavailable on this device", "");
    return false;
  }
  if (!HasRecordAudioPermission(env.get())) {
    EmitFailed(SpeechRecognizerErrorCode::MicrophonePermissionDenied,
               "RECORD_AUDIO permission not granted", "");
    return false;
  }

  jclass cls = GetHelperClass(env.get());
  jobject helper = EnsureHelper(env.get(), platform->state);
  if (!cls || !helper) return false;

  jmethodID start_m = env.get()->GetMethodID(cls, "start", "(Ljava/lang/String;ZZ)Z");
  if (android::ClearException(env.get()) || !start_m) return false;

  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    platform->state->transcript.clear();
    platform->state->audio_level = 0.0;
    platform->state->is_listening = true;
  }

  jstring jlang = android::ToJavaString(env.get(), options.language);
  const jboolean started = env.get()->CallBooleanMethod(
      helper, start_m, jlang,
      options.report_partial_results ? JNI_TRUE : JNI_FALSE,
      options.enable_audio_level ? JNI_TRUE : JNI_FALSE);
  android::ClearException(env.get());
  if (jlang) env.get()->DeleteLocalRef(jlang);

  if (started != JNI_TRUE) {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    platform->state->is_listening = false;
    return false;
  }
  return true;
}

void SpeechRecognizer::Impl::Stop() {
  if (!platform || !platform->state) return;
  jobject helper = nullptr;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    helper = platform->state->helper;
    platform->state->is_listening = false;
    platform->state->audio_level = 0.0;
  }
  if (!helper) return;
  android::Environment env;
  if (!env) return;
  jclass cls = GetHelperClass(env.get());
  if (!cls) return;
  jmethodID stop_m = env.get()->GetMethodID(cls, "stop", "()V");
  if (!android::ClearException(env.get()) && stop_m) {
    env.get()->CallVoidMethod(helper, stop_m);
    android::ClearException(env.get());
  }
}

void SpeechRecognizer::Impl::Cancel() {
  if (!platform || !platform->state) return;
  jobject helper = nullptr;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    helper = platform->state->helper;
    platform->state->is_listening = false;
    platform->state->audio_level = 0.0;
  }
  if (!helper) return;
  android::Environment env;
  if (!env) return;
  jclass cls = GetHelperClass(env.get());
  if (!cls) return;
  jmethodID cancel_m = env.get()->GetMethodID(cls, "cancel", "()V");
  if (!android::ClearException(env.get()) && cancel_m) {
    env.get()->CallVoidMethod(helper, cancel_m);
    android::ClearException(env.get());
  }
}

bool SpeechRecognizer::Impl::IsListening() const {
  if (!platform || !platform->state) return false;
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->is_listening;
}

std::string SpeechRecognizer::Impl::GetTranscript() const {
  if (!platform || !platform->state) return {};
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->transcript;
}

double SpeechRecognizer::Impl::GetAudioLevel() const {
  if (!platform || !platform->state) return 0.0;
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->audio_level;
}

}  // namespace nativeapi
