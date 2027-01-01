#include "../../speech_synthesizer_impl.h"
#include "android_runtime.h"

#include <jni.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace nativeapi {
namespace {

struct AndroidSpeechSynthState {
  explicit AndroidSpeechSynthState(speech_synthesizer_internal::EventSink event_sink, int64_t id)
      : sink(std::move(event_sink)), instance_id(id) {}

  speech_synthesizer_internal::EventSink sink;
  int64_t instance_id = 0;

  mutable std::mutex mutex;
  bool alive = true;
  SpeechSynthesizerState state = SpeechSynthesizerState::Idle;
  jobject helper = nullptr;  // GlobalRef to dev.nativeapi.NativeApiSpeechSynthesizer
};

std::atomic<int64_t> g_next_id{1};
std::mutex g_registry_mutex;
std::unordered_map<int64_t, std::weak_ptr<AndroidSpeechSynthState>> g_instances;

std::mutex g_class_mutex;
jclass g_helper_class = nullptr;
bool g_class_checked = false;

std::shared_ptr<AndroidSpeechSynthState> FindInstance(int64_t id) {
  std::lock_guard<std::mutex> lock(g_registry_mutex);
  auto it = g_instances.find(id);
  return it != g_instances.end() ? it->second.lock() : nullptr;
}

void JNICALL NativeOnStart(JNIEnv*, jclass, jlong instance_id) {
  auto state = FindInstance(static_cast<int64_t>(instance_id));
  if (!state) return;
  bool emit = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive) return;
    if (state->state != SpeechSynthesizerState::Speaking) {
      state->state = SpeechSynthesizerState::Speaking;
      emit = true;
    }
  }
  if (emit && state->sink.emit_state) {
    state->sink.emit_state(SpeechSynthesizerState::Speaking);
  }
}

void JNICALL NativeOnDone(JNIEnv*, jclass, jlong instance_id) {
  auto state = FindInstance(static_cast<int64_t>(instance_id));
  if (!state) return;
  bool emit_idle = false;
  bool emit_done = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive) return;
    if (state->state != SpeechSynthesizerState::Idle) {
      state->state = SpeechSynthesizerState::Idle;
      emit_idle = true;
    }
    emit_done = true;
  }
  if (emit_idle && state->sink.emit_state) {
    state->sink.emit_state(SpeechSynthesizerState::Idle);
  }
  if (emit_done && state->sink.emit_completed) {
    state->sink.emit_completed();
  }
}

void JNICALL NativeOnCancelled(JNIEnv*, jclass, jlong instance_id) {
  auto state = FindInstance(static_cast<int64_t>(instance_id));
  if (!state) return;
  bool emit_idle = false;
  bool emit_cancelled = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive) return;
    if (state->state != SpeechSynthesizerState::Idle) {
      state->state = SpeechSynthesizerState::Idle;
      emit_idle = true;
    }
    emit_cancelled = true;
  }
  if (emit_idle && state->sink.emit_state) {
    state->sink.emit_state(SpeechSynthesizerState::Idle);
  }
  if (emit_cancelled && state->sink.emit_cancelled) {
    state->sink.emit_cancelled();
  }
}

void JNICALL NativeOnError(JNIEnv* env, jclass, jlong instance_id, jstring jmsg) {
  auto state = FindInstance(static_cast<int64_t>(instance_id));
  if (!state) return;
  const std::string msg = android::FromJavaString(env, jmsg);
  bool emit_idle = false;
  bool emit_failed = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive) return;
    if (state->state != SpeechSynthesizerState::Idle) {
      state->state = SpeechSynthesizerState::Idle;
      emit_idle = true;
    }
    emit_failed = true;
  }
  if (emit_idle && state->sink.emit_state) {
    state->sink.emit_state(SpeechSynthesizerState::Idle);
  }
  if (emit_failed && state->sink.emit_failed) {
    state->sink.emit_failed(msg.empty() ? "TextToSpeech error" : msg);
  }
}

jclass GetHelperClass(JNIEnv* env) {
  {
    std::lock_guard<std::mutex> lock(g_class_mutex);
    if (g_class_checked) {
      return g_helper_class;
    }
  }
  jclass local = android::LoadAppClass(env, "dev.nativeapi.NativeApiSpeechSynthesizer");
  jclass global = nullptr;
  if (local) {
    global = static_cast<jclass>(env->NewGlobalRef(local));
    env->DeleteLocalRef(local);
  }
  if (global) {
    static const JNINativeMethod kMethods[] = {
        {"nativeOnStart", "(J)V", reinterpret_cast<void*>(&NativeOnStart)},
        {"nativeOnDone", "(J)V", reinterpret_cast<void*>(&NativeOnDone)},
        {"nativeOnCancelled", "(J)V", reinterpret_cast<void*>(&NativeOnCancelled)},
        {"nativeOnError", "(JLjava/lang/String;)V", reinterpret_cast<void*>(&NativeOnError)},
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

jobject EnsureHelper(JNIEnv* env, const std::shared_ptr<AndroidSpeechSynthState>& state) {
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (state->helper) {
      return state->helper;
    }
  }
  jobject context = android::ApplicationContext();
  jclass cls = GetHelperClass(env);
  if (!context || !cls) {
    return nullptr;
  }
  jmethodID ctor = env->GetMethodID(cls, "<init>", "(Landroid/content/Context;J)V");
  if (android::ClearException(env) || !ctor) {
    return nullptr;
  }
  jobject local = env->NewObject(cls, ctor, context, static_cast<jlong>(state->instance_id));
  if (android::ClearException(env) || !local) {
    return nullptr;
  }
  jobject global = env->NewGlobalRef(local);
  env->DeleteLocalRef(local);
  if (!global) {
    return nullptr;
  }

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

struct SpeechSynthesizer::Impl::Platform {
  std::shared_ptr<AndroidSpeechSynthState> state;

  ~Platform() {
    if (!state) return;
    jobject helper_to_release = nullptr;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->alive = false;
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

bool SpeechSynthesizer::IsSupported() {
  return android::IsInitialized() && android::ApplicationContext() != nullptr;
}

SpeechSynthesizer::Impl::Impl(SpeechSynthesizer* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {
  const int64_t id = g_next_id.fetch_add(1, std::memory_order_relaxed);
  platform->state = std::make_shared<AndroidSpeechSynthState>(MakeEventSink(), id);
  {
    std::lock_guard<std::mutex> lock(g_registry_mutex);
    g_instances[id] = platform->state;
  }
  if (IsSupported()) {
    android::Environment env;
    if (env) {
      EnsureHelper(env.get(), platform->state);
    }
  }
}

SpeechSynthesizer::Impl::~Impl() = default;

bool SpeechSynthesizer::Impl::Speak(const std::string& text,
                                    const SpeechSynthesisOptions& options) {
  if (!platform || !platform->state) return false;
  android::Environment env;
  if (!env) return false;
  jclass cls = GetHelperClass(env.get());
  jobject helper = EnsureHelper(env.get(), platform->state);
  if (!cls || !helper) return false;

  jmethodID speak_m = env.get()->GetMethodID(
      cls, "speak", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;FFF)Z");
  if (android::ClearException(env.get()) || !speak_m) {
    return false;
  }

  jstring jtext = android::ToJavaString(env.get(), text);
  jstring jlang = android::ToJavaString(env.get(), options.language);
  jstring jvoice = android::ToJavaString(env.get(), options.voice_id);
  const jboolean ok = env.get()->CallBooleanMethod(
      helper, speak_m, jtext, jlang, jvoice, static_cast<jfloat>(options.rate),
      static_cast<jfloat>(options.pitch), static_cast<jfloat>(options.volume));
  android::ClearException(env.get());
  if (jtext) env.get()->DeleteLocalRef(jtext);
  if (jlang) env.get()->DeleteLocalRef(jlang);
  if (jvoice) env.get()->DeleteLocalRef(jvoice);

  if (ok == JNI_TRUE) {
    bool emit_speaking = false;
    {
      std::lock_guard<std::mutex> lock(platform->state->mutex);
      if (platform->state->state != SpeechSynthesizerState::Speaking) {
        platform->state->state = SpeechSynthesizerState::Speaking;
        emit_speaking = platform->state->alive;
      }
    }
    if (emit_speaking) {
      EmitStateChanged(SpeechSynthesizerState::Speaking);
    }
    return true;
  }
  return false;
}

bool SpeechSynthesizer::Impl::Stop() {
  if (!platform || !platform->state) return false;
  android::Environment env;
  if (!env) return false;
  jclass cls = GetHelperClass(env.get());
  jobject helper = nullptr;
  bool was_active = false;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    helper = platform->state->helper;
    was_active = platform->state->state != SpeechSynthesizerState::Idle;
  }
  if (!cls || !helper) return false;
  jmethodID stop_m = env.get()->GetMethodID(cls, "stop", "()Z");
  if (android::ClearException(env.get()) || !stop_m) {
    return false;
  }
  const jboolean stopped = env.get()->CallBooleanMethod(helper, stop_m);
  android::ClearException(env.get());

  bool emit_idle = false;
  bool emit_cancelled = false;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    if (platform->state->state != SpeechSynthesizerState::Idle) {
      platform->state->state = SpeechSynthesizerState::Idle;
      emit_idle = platform->state->alive;
      emit_cancelled = platform->state->alive && was_active;
    }
  }
  if (emit_idle) {
    EmitStateChanged(SpeechSynthesizerState::Idle);
  }
  if (emit_cancelled) {
    EmitCancelled();
  }
  return stopped == JNI_TRUE || was_active;
}

bool SpeechSynthesizer::Impl::Pause() {
  // android.speech.tts.TextToSpeech does not provide pause/resume.
  return false;
}

bool SpeechSynthesizer::Impl::Resume() {
  // android.speech.tts.TextToSpeech does not provide pause/resume.
  return false;
}

SpeechSynthesizerState SpeechSynthesizer::Impl::GetState() const {
  if (!platform || !platform->state) return SpeechSynthesizerState::Idle;
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->state;
}

std::vector<std::shared_ptr<SpeechVoice>> SpeechSynthesizer::Impl::GetAvailableVoices() const {
  std::vector<std::shared_ptr<SpeechVoice>> result;
  if (!platform || !platform->state) return result;
  android::Environment env;
  if (!env) return result;
  jclass cls = GetHelperClass(env.get());
  jobject helper = EnsureHelper(env.get(), platform->state);
  if (!cls || !helper) return result;

  jmethodID voices_m = env.get()->GetMethodID(cls, "getVoices", "()[Ljava/lang/String;");
  if (android::ClearException(env.get()) || !voices_m) {
    return result;
  }
  jobjectArray arr = static_cast<jobjectArray>(env.get()->CallObjectMethod(helper, voices_m));
  if (android::ClearException(env.get()) || !arr) {
    return result;
  }
  const jsize len = env.get()->GetArrayLength(arr);
  result.reserve(static_cast<size_t>(len / 3));
  for (jsize i = 0; i + 2 < len; i += 3) {
    jstring jid = static_cast<jstring>(env.get()->GetObjectArrayElement(arr, i));
    jstring jname = static_cast<jstring>(env.get()->GetObjectArrayElement(arr, i + 1));
    jstring jlang = static_cast<jstring>(env.get()->GetObjectArrayElement(arr, i + 2));
    result.push_back(speech_synthesizer_internal::SpeechVoiceAccess::Create(
        android::FromJavaString(env.get(), jid), android::FromJavaString(env.get(), jname),
        android::FromJavaString(env.get(), jlang)));
    if (jid) env.get()->DeleteLocalRef(jid);
    if (jname) env.get()->DeleteLocalRef(jname);
    if (jlang) env.get()->DeleteLocalRef(jlang);
  }
  env.get()->DeleteLocalRef(arr);
  return result;
}

}  // namespace nativeapi
