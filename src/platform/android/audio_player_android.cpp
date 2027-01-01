#include "../../audio_player_impl.h"
#include "../../foundation/log.h"
#include "android_runtime.h"

#include <jni.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace nativeapi {
namespace {

constexpr jint kUsageMedia = 1;
constexpr jint kContentTypeMusic = 2;

struct AndroidAudioPlayerState {
  explicit AndroidAudioPlayerState(audio_player_internal::EventSink event_sink, int64_t id)
      : sink(std::move(event_sink)), instance_id(id) {}

  audio_player_internal::EventSink sink;
  int64_t instance_id = 0;

  mutable std::mutex mutex;
  bool alive = true;
  bool prepared = false;
  bool pending_play = false;
  bool has_pending_seek = false;
  double pending_seek_seconds = 0.0;
  bool has_seek_override = false;
  double seek_override_seconds = 0.0;

  AudioPlayerState state = AudioPlayerState::Idle;
  double volume = 1.0;
  double playback_rate = 1.0;
  bool is_looping = false;
  double duration = 0.0;

  jobject media_player = nullptr;  // GlobalRef

  void TransitionLocked(AudioPlayerState next, bool& should_emit) {
    if (state != next) {
      state = next;
      should_emit = alive;
    } else {
      should_emit = false;
    }
  }
};

std::atomic<int64_t> g_next_instance_id{1};
std::mutex g_registry_mutex;
std::unordered_map<int64_t, std::weak_ptr<AndroidAudioPlayerState>> g_instances;

std::mutex g_helper_mutex;
jclass g_helper_class = nullptr;
bool g_helper_checked = false;

std::shared_ptr<AndroidAudioPlayerState> FindInstance(int64_t id) {
  std::lock_guard<std::mutex> lock(g_registry_mutex);
  auto it = g_instances.find(id);
  if (it == g_instances.end()) {
    return nullptr;
  }
  return it->second.lock();
}

int GetApiLevel(JNIEnv* env) {
  jclass cls = env->FindClass("android/os/Build$VERSION");
  if (android::ClearException(env) || !cls) {
    return 0;
  }
  jfieldID field = env->GetStaticFieldID(cls, "SDK_INT", "I");
  const int level =
      (!android::ClearException(env) && field) ? env->GetStaticIntField(cls, field) : 0;
  android::ClearException(env);
  env->DeleteLocalRef(cls);
  return level;
}

void HandlePrepared(int64_t instance_id, int duration_ms);
void HandleCompletion(int64_t instance_id);
void HandleError(int64_t instance_id, int what, int extra);
void HandleSeekComplete(int64_t instance_id);

void JNICALL NativeOnPrepared(JNIEnv*, jclass, jlong instance_id, jint duration_ms) {
  HandlePrepared(static_cast<int64_t>(instance_id), static_cast<int>(duration_ms));
}

void JNICALL NativeOnCompletion(JNIEnv*, jclass, jlong instance_id) {
  HandleCompletion(static_cast<int64_t>(instance_id));
}

void JNICALL NativeOnError(JNIEnv*, jclass, jlong instance_id, jint what, jint extra) {
  HandleError(static_cast<int64_t>(instance_id), static_cast<int>(what), static_cast<int>(extra));
}

void JNICALL NativeOnSeekComplete(JNIEnv*, jclass, jlong instance_id) {
  HandleSeekComplete(static_cast<int64_t>(instance_id));
}

jclass GetHelperClass(JNIEnv* env, jobject context) {
  {
    std::lock_guard<std::mutex> lock(g_helper_mutex);
    if (g_helper_checked) {
      return g_helper_class;
    }
  }

  jclass found = nullptr;
  if (context) {
    jclass context_cls = env->GetObjectClass(context);
    jmethodID get_loader =
        context_cls ? env->GetMethodID(context_cls, "getClassLoader", "()Ljava/lang/ClassLoader;")
                    : nullptr;
    if (context_cls) {
      env->DeleteLocalRef(context_cls);
    }
    if (!android::ClearException(env) && get_loader) {
      jobject loader = env->CallObjectMethod(context, get_loader);
      if (!android::ClearException(env) && loader) {
        jclass loader_cls = env->GetObjectClass(loader);
        jmethodID load_class =
            loader_cls ? env->GetMethodID(loader_cls, "loadClass",
                                          "(Ljava/lang/String;)Ljava/lang/Class;")
                       : nullptr;
        if (loader_cls) {
          env->DeleteLocalRef(loader_cls);
        }
        if (!android::ClearException(env) && load_class) {
          jstring class_name = android::ToJavaString(env, "dev.nativeapi.NativeApiAudioPlayer");
          if (class_name) {
            jobject loaded = env->CallObjectMethod(loader, load_class, class_name);
            env->DeleteLocalRef(class_name);
            if (!android::ClearException(env) && loaded) {
              found = static_cast<jclass>(env->NewGlobalRef(loaded));
              env->DeleteLocalRef(loaded);
            }
          }
        }
        env->DeleteLocalRef(loader);
      }
    }
  }

  if (!found) {
    jclass local = env->FindClass("dev/nativeapi/NativeApiAudioPlayer");
    if (!android::ClearException(env) && local) {
      found = static_cast<jclass>(env->NewGlobalRef(local));
      env->DeleteLocalRef(local);
    }
  }

  if (found) {
    static const JNINativeMethod kMethods[] = {
        {"nativeOnPrepared", "(JI)V", reinterpret_cast<void*>(&NativeOnPrepared)},
        {"nativeOnCompletion", "(J)V", reinterpret_cast<void*>(&NativeOnCompletion)},
        {"nativeOnError", "(JII)V", reinterpret_cast<void*>(&NativeOnError)},
        {"nativeOnSeekComplete", "(J)V", reinterpret_cast<void*>(&NativeOnSeekComplete)},
    };
    env->RegisterNatives(found, kMethods,
                         static_cast<jint>(sizeof(kMethods) / sizeof(kMethods[0])));
    android::ClearException(env);
  }

  std::lock_guard<std::mutex> lock(g_helper_mutex);
  if (!g_helper_checked) {
    g_helper_class = found;
    g_helper_checked = true;
  } else if (found) {
    env->DeleteGlobalRef(found);
  }
  return g_helper_class;
}

void ApplyAudioAttributes(JNIEnv* env, jobject mp) {
  if (!env || !mp || GetApiLevel(env) < 21) {
    return;
  }
  jclass builder_cls = env->FindClass("android/media/AudioAttributes$Builder");
  if (android::ClearException(env) || !builder_cls) {
    return;
  }
  jmethodID ctor = env->GetMethodID(builder_cls, "<init>", "()V");
  jmethodID set_usage =
      env->GetMethodID(builder_cls, "setUsage", "(I)Landroid/media/AudioAttributes$Builder;");
  jmethodID set_content = env->GetMethodID(builder_cls, "setContentType",
                                           "(I)Landroid/media/AudioAttributes$Builder;");
  jmethodID build = env->GetMethodID(builder_cls, "build", "()Landroid/media/AudioAttributes;");
  if (android::ClearException(env) || !ctor || !set_usage || !set_content || !build) {
    env->DeleteLocalRef(builder_cls);
    return;
  }

  jobject builder = env->NewObject(builder_cls, ctor);
  if (!android::ClearException(env) && builder) {
    jobject b1 = env->CallObjectMethod(builder, set_usage, kUsageMedia);
    if (!android::ClearException(env) && b1) {
      env->DeleteLocalRef(b1);
    }
    jobject b2 = env->CallObjectMethod(builder, set_content, kContentTypeMusic);
    if (!android::ClearException(env) && b2) {
      env->DeleteLocalRef(b2);
    }
    jobject attrs = env->CallObjectMethod(builder, build);
    if (!android::ClearException(env) && attrs) {
      jclass mp_cls = env->GetObjectClass(mp);
      jmethodID set_attrs =
          mp_cls ? env->GetMethodID(mp_cls, "setAudioAttributes",
                                    "(Landroid/media/AudioAttributes;)V")
                 : nullptr;
      if (mp_cls) {
        env->DeleteLocalRef(mp_cls);
      }
      if (!android::ClearException(env) && set_attrs) {
        env->CallVoidMethod(mp, set_attrs, attrs);
        android::ClearException(env);
      }
      env->DeleteLocalRef(attrs);
    }
    env->DeleteLocalRef(builder);
  }
  env->DeleteLocalRef(builder_cls);
}

void ApplyVolumeOnPlayer(JNIEnv* env, jobject mp, double volume) {
  if (!env || !mp) {
    return;
  }
  jclass cls = env->GetObjectClass(mp);
  jmethodID mid = cls ? env->GetMethodID(cls, "setVolume", "(FF)V") : nullptr;
  if (cls) {
    env->DeleteLocalRef(cls);
  }
  if (!android::ClearException(env) && mid) {
    const jfloat vol = static_cast<jfloat>(volume);
    env->CallVoidMethod(mp, mid, vol, vol);
    android::ClearException(env);
  }
}

void ApplyLoopingOnPlayer(JNIEnv* env, jobject mp, bool looping) {
  if (!env || !mp) {
    return;
  }
  jclass cls = env->GetObjectClass(mp);
  jmethodID mid = cls ? env->GetMethodID(cls, "setLooping", "(Z)V") : nullptr;
  if (cls) {
    env->DeleteLocalRef(cls);
  }
  if (!android::ClearException(env) && mid) {
    env->CallVoidMethod(mp, mid, looping ? JNI_TRUE : JNI_FALSE);
    android::ClearException(env);
  }
}

bool ApplyPlaybackRateOnPlayer(JNIEnv* env, jobject mp, double rate) {
  if (!env || !mp || GetApiLevel(env) < 23) {
    return false;
  }
  jclass mp_cls = env->GetObjectClass(mp);
  jmethodID get_params =
      mp_cls ? env->GetMethodID(mp_cls, "getPlaybackParams", "()Landroid/media/PlaybackParams;")
             : nullptr;
  jmethodID set_params =
      mp_cls ? env->GetMethodID(mp_cls, "setPlaybackParams", "(Landroid/media/PlaybackParams;)V")
             : nullptr;
  if (mp_cls) {
    env->DeleteLocalRef(mp_cls);
  }
  if (android::ClearException(env) || !get_params || !set_params) {
    return false;
  }

  jobject params = env->CallObjectMethod(mp, get_params);
  if (android::ClearException(env) || !params) {
    jclass params_cls = env->FindClass("android/media/PlaybackParams");
    if (android::ClearException(env) || !params_cls) {
      return false;
    }
    jmethodID ctor = env->GetMethodID(params_cls, "<init>", "()V");
    params = (!android::ClearException(env) && ctor) ? env->NewObject(params_cls, ctor) : nullptr;
    env->DeleteLocalRef(params_cls);
    if (android::ClearException(env) || !params) {
      return false;
    }
  }

  jclass params_cls = env->GetObjectClass(params);
  jmethodID set_speed = params_cls ? env->GetMethodID(params_cls, "setSpeed",
                                                      "(F)Landroid/media/PlaybackParams;")
                                   : nullptr;
  jmethodID set_pitch = params_cls ? env->GetMethodID(params_cls, "setPitch",
                                                      "(F)Landroid/media/PlaybackParams;")
                                   : nullptr;
  if (params_cls) {
    env->DeleteLocalRef(params_cls);
  }
  if (android::ClearException(env) || !set_speed) {
    env->DeleteLocalRef(params);
    return false;
  }

  jobject updated = env->CallObjectMethod(params, set_speed, static_cast<jfloat>(rate));
  if (!android::ClearException(env) && updated) {
    env->DeleteLocalRef(updated);
  }
  if (set_pitch) {
    jobject pitched = env->CallObjectMethod(params, set_pitch, 1.0f);
    if (!android::ClearException(env) && pitched) {
      env->DeleteLocalRef(pitched);
    }
  }

  env->CallVoidMethod(mp, set_params, params);
  const bool ok = !android::ClearException(env);
  env->DeleteLocalRef(params);
  return ok;
}

void CallVoidNoArg(JNIEnv* env, jobject obj, const char* method_name) {
  if (!env || !obj) {
    return;
  }
  jclass cls = env->GetObjectClass(obj);
  jmethodID mid = cls ? env->GetMethodID(cls, method_name, "()V") : nullptr;
  if (cls) {
    env->DeleteLocalRef(cls);
  }
  if (!android::ClearException(env) && mid) {
    env->CallVoidMethod(obj, mid);
    android::ClearException(env);
  }
}

void SeekOnPlayer(JNIEnv* env, jobject mp, double seconds) {
  if (!env || !mp) {
    return;
  }
  jclass cls = env->GetObjectClass(mp);
  jmethodID mid = cls ? env->GetMethodID(cls, "seekTo", "(I)V") : nullptr;
  if (cls) {
    env->DeleteLocalRef(cls);
  }
  if (!android::ClearException(env) && mid) {
    const jint ms = static_cast<jint>(std::llround(seconds * 1000.0));
    env->CallVoidMethod(mp, mid, ms < 0 ? 0 : ms);
    android::ClearException(env);
  }
}

void HandlePrepared(int64_t instance_id, int duration_ms) {
  auto state = FindInstance(instance_id);
  if (!state) {
    return;
  }

  android::Environment env;
  double volume = 1.0;
  double rate = 1.0;
  bool looping = false;
  bool should_play = false;
  bool has_seek = false;
  double seek_seconds = 0.0;
  bool emit_state = false;
  AudioPlayerState next_state = AudioPlayerState::Ready;
  std::function<void(AudioPlayerState)> emit_state_fn;
  jobject local_mp = nullptr;

  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || !state->media_player) {
      return;
    }
    state->prepared = true;
    state->duration = duration_ms > 0 ? static_cast<double>(duration_ms) / 1000.0 : 0.0;
    volume = state->volume;
    rate = state->playback_rate;
    looping = state->is_looping;
    should_play = state->pending_play;
    state->pending_play = false;
    if (state->has_pending_seek) {
      has_seek = true;
      seek_seconds =
          audio_player_internal::ClampSeekPosition(state->pending_seek_seconds, state->duration);
      state->has_pending_seek = false;
      state->has_seek_override = true;
      state->seek_override_seconds = seek_seconds;
    }
    next_state = should_play ? AudioPlayerState::Playing : AudioPlayerState::Ready;
    state->TransitionLocked(next_state, emit_state);
    if (emit_state) {
      emit_state_fn = state->sink.emit_state;
    }
    if (env) {
      local_mp = env.get()->NewLocalRef(state->media_player);
    }
  }

  if (env && local_mp) {
    JNIEnv* jni = env.get();
    ApplyVolumeOnPlayer(jni, local_mp, volume);
    ApplyLoopingOnPlayer(jni, local_mp, looping);
    if (has_seek) {
      SeekOnPlayer(jni, local_mp, seek_seconds);
    }
    if (should_play) {
      CallVoidNoArg(jni, local_mp, "start");
      if (std::fabs(rate - 1.0) > 1e-6) {
        ApplyPlaybackRateOnPlayer(jni, local_mp, rate);
      }
    }
    jni->DeleteLocalRef(local_mp);
  }

  if (emit_state_fn) {
    emit_state_fn(next_state);
  }
}

void HandleCompletion(int64_t instance_id) {
  auto state = FindInstance(instance_id);
  if (!state) {
    return;
  }

  bool emit_state = false;
  bool emit_completed = false;
  std::function<void(AudioPlayerState)> emit_state_fn;
  std::function<void()> emit_completed_fn;

  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || state->is_looping) {
      return;
    }
    state->has_seek_override = false;
    state->TransitionLocked(AudioPlayerState::Completed, emit_state);
    emit_completed = state->alive;
    if (emit_state) emit_state_fn = state->sink.emit_state;
    if (emit_completed) emit_completed_fn = state->sink.emit_completed;
  }

  if (emit_state_fn) {
    emit_state_fn(AudioPlayerState::Completed);
  }
  if (emit_completed_fn) {
    emit_completed_fn();
  }
}

void HandleError(int64_t instance_id, int what, int extra) {
  auto state = FindInstance(instance_id);
  if (!state) {
    return;
  }

  bool emit_state = false;
  std::function<void(AudioPlayerState)> emit_state_fn;
  std::function<void(const std::string&)> emit_failed_fn;

  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive) {
      return;
    }
    state->prepared = false;
    state->pending_play = false;
    state->has_pending_seek = false;
    state->has_seek_override = false;
    state->TransitionLocked(AudioPlayerState::Error, emit_state);
    if (emit_state) emit_state_fn = state->sink.emit_state;
    emit_failed_fn = state->sink.emit_failed;
  }

  if (emit_state_fn) {
    emit_state_fn(AudioPlayerState::Error);
  }
  if (emit_failed_fn) {
    emit_failed_fn("Android MediaPlayer error (what=" + std::to_string(what) +
                   ", extra=" + std::to_string(extra) + ")");
  }
}

void HandleSeekComplete(int64_t instance_id) {
  auto state = FindInstance(instance_id);
  if (!state) {
    return;
  }
  std::lock_guard<std::mutex> lock(state->mutex);
  state->has_seek_override = false;
}

}  // namespace

struct AudioPlayer::Impl::Platform {
  explicit Platform(AudioPlayer::Impl* owner_impl)
      : state(std::make_shared<AndroidAudioPlayerState>(
            owner_impl->MakeEventSink(),
            g_next_instance_id.fetch_add(1, std::memory_order_relaxed))) {
    std::lock_guard<std::mutex> lock(g_registry_mutex);
    g_instances[state->instance_id] = state;
  }

  ~Platform() {
    Shutdown();
  }

  std::shared_ptr<AndroidAudioPlayerState> state;

  jobject EnsureMediaPlayerLocked(JNIEnv* env) {
    if (state->media_player) {
      return state->media_player;
    }
    jclass mp_cls = env->FindClass("android/media/MediaPlayer");
    if (android::ClearException(env) || !mp_cls) {
      return nullptr;
    }
    jmethodID ctor = env->GetMethodID(mp_cls, "<init>", "()V");
    jobject local = (!android::ClearException(env) && ctor) ? env->NewObject(mp_cls, ctor) : nullptr;
    env->DeleteLocalRef(mp_cls);
    if (android::ClearException(env) || !local) {
      return nullptr;
    }
    jobject global = env->NewGlobalRef(local);
    env->DeleteLocalRef(local);
    if (!global) {
      return nullptr;
    }

    jobject context = android::ApplicationContext();
    jclass helper = GetHelperClass(env, context);
    if (helper) {
      jmethodID attach = env->GetStaticMethodID(
          helper, "attachListeners", "(Landroid/media/MediaPlayer;J)V");
      if (!android::ClearException(env) && attach) {
        env->CallStaticVoidMethod(helper, attach, global,
                                  static_cast<jlong>(state->instance_id));
        android::ClearException(env);
      }
    }

    state->media_player = global;
    return global;
  }

  bool PrepareSource(const std::string& source, bool is_file) {
    android::Environment env;
    if (!env) {
      return false;
    }
    JNIEnv* jni = env.get();
    jobject context = android::ApplicationContext();

    bool emit_loading = false;
    std::function<void(AudioPlayerState)> emit_loading_fn;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      if (!state->alive) {
        return false;
      }
      jobject mp = EnsureMediaPlayerLocked(jni);
      if (!mp) {
        return false;
      }

      CallVoidNoArg(jni, mp, "reset");
      state->prepared = false;
      state->pending_play = false;
      state->has_pending_seek = false;
      state->has_seek_override = false;
      state->duration = 0.0;

      ApplyAudioAttributes(jni, mp);
      ApplyVolumeOnPlayer(jni, mp, state->volume);
      ApplyLoopingOnPlayer(jni, mp, state->is_looping);

      jclass mp_cls = jni->GetObjectClass(mp);
      if (!mp_cls) {
        return false;
      }

      bool data_source_ok = false;
      if (is_file &&
          (audio_player_internal::StartsWithCaseInsensitive(source, "content://") ||
           audio_player_internal::StartsWithCaseInsensitive(source, "file://"))) {
        jclass uri_cls = jni->FindClass("android/net/Uri");
        jmethodID parse_mid =
            uri_cls ? jni->GetStaticMethodID(uri_cls, "parse",
                                             "(Ljava/lang/String;)Landroid/net/Uri;")
                    : nullptr;
        jmethodID set_ds = jni->GetMethodID(
            mp_cls, "setDataSource", "(Landroid/content/Context;Landroid/net/Uri;)V");
        if (!android::ClearException(jni) && uri_cls && parse_mid && set_ds && context) {
          jstring jstr = android::ToJavaString(jni, source);
          if (jstr) {
            jobject uri = jni->CallStaticObjectMethod(uri_cls, parse_mid, jstr);
            jni->DeleteLocalRef(jstr);
            if (!android::ClearException(jni) && uri) {
              jni->CallVoidMethod(mp, set_ds, context, uri);
              data_source_ok = !android::ClearException(jni);
              jni->DeleteLocalRef(uri);
            }
          }
        }
        if (uri_cls) {
          jni->DeleteLocalRef(uri_cls);
        }
      } else {
        jmethodID set_ds = jni->GetMethodID(mp_cls, "setDataSource", "(Ljava/lang/String;)V");
        if (!android::ClearException(jni) && set_ds) {
          jstring jstr = android::ToJavaString(jni, source);
          if (jstr) {
            jni->CallVoidMethod(mp, set_ds, jstr);
            data_source_ok = !android::ClearException(jni);
            jni->DeleteLocalRef(jstr);
          }
        }
      }

      if (!data_source_ok) {
        jni->DeleteLocalRef(mp_cls);
        return false;
      }

      // Mandatory non-blocking prepareAsync().
      jmethodID prepare_async = jni->GetMethodID(mp_cls, "prepareAsync", "()V");
      jni->DeleteLocalRef(mp_cls);
      if (android::ClearException(jni) || !prepare_async) {
        return false;
      }

      state->TransitionLocked(AudioPlayerState::Loading, emit_loading);
      if (emit_loading) {
        emit_loading_fn = state->sink.emit_state;
      }
      jni->CallVoidMethod(mp, prepare_async);
      if (android::ClearException(jni)) {
        state->state = AudioPlayerState::Error;
        return false;
      }
    }

    if (emit_loading_fn) {
      emit_loading_fn(AudioPlayerState::Loading);
    }
    return true;
  }

  void Shutdown() {
    {
      std::lock_guard<std::mutex> lock(g_registry_mutex);
      g_instances.erase(state->instance_id);
    }

    jobject mp = nullptr;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->alive = false;
      state->sink.Reset();
      state->prepared = false;
      mp = state->media_player;
      state->media_player = nullptr;
    }

    if (!mp) {
      return;
    }

    android::Environment env;
    if (env) {
      JNIEnv* jni = env.get();
      jobject context = android::ApplicationContext();
      jclass helper = GetHelperClass(jni, context);
      if (helper) {
        jmethodID detach = env.get()->GetStaticMethodID(
            helper, "detachListeners", "(Landroid/media/MediaPlayer;)V");
        if (!android::ClearException(jni) && detach) {
          jni->CallStaticVoidMethod(helper, detach, mp);
          android::ClearException(jni);
        }
      }
      // Always release() MediaPlayer to prevent AudioTrack handle exhaustion.
      CallVoidNoArg(jni, mp, "release");
      jni->DeleteGlobalRef(mp);
    }
  }
};

bool AudioPlayer::IsSupported() {
  return android::IsInitialized();
}

AudioPlayer::Impl::Impl(AudioPlayer* owner)
    : owner(owner), platform(std::make_unique<Platform>(this)) {}

AudioPlayer::Impl::~Impl() = default;

bool AudioPlayer::Impl::SetSourceFile(const std::string& file_path) {
  if (!audio_player_internal::StartsWithCaseInsensitive(file_path, "content://") &&
      !audio_player_internal::StartsWithCaseInsensitive(file_path, "file://")) {
    struct stat st {};
    if (stat(file_path.c_str(), &st) != 0 || S_ISDIR(st.st_mode)) {
      return false;
    }
  }
  return platform->PrepareSource(file_path, true);
}

bool AudioPlayer::Impl::SetSourceUrl(const std::string& url) {
  return platform->PrepareSource(url, false);
}

bool AudioPlayer::Impl::Play() {
  android::Environment env;
  if (!env) {
    return false;
  }
  JNIEnv* jni = env.get();

  bool emit_state = false;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    auto& s = *platform->state;
    if (!s.alive || s.state == AudioPlayerState::Idle || s.state == AudioPlayerState::Error) {
      return false;
    }
    if (s.state == AudioPlayerState::Loading) {
      s.pending_play = true;
      return true;
    }
    if (s.state == AudioPlayerState::Playing) {
      return true;
    }
    if (!s.media_player || !s.prepared) {
      return false;
    }
    if (s.state == AudioPlayerState::Completed) {
      SeekOnPlayer(jni, s.media_player, 0.0);
    }
    ApplyVolumeOnPlayer(jni, s.media_player, s.volume);
    ApplyLoopingOnPlayer(jni, s.media_player, s.is_looping);
    CallVoidNoArg(jni, s.media_player, "start");
    if (std::fabs(s.playback_rate - 1.0) > 1e-6) {
      ApplyPlaybackRateOnPlayer(jni, s.media_player, s.playback_rate);
    }
    s.TransitionLocked(AudioPlayerState::Playing, emit_state);
  }

  if (emit_state) {
    EmitStateChanged(AudioPlayerState::Playing);
  }
  return true;
}

bool AudioPlayer::Impl::Pause() {
  android::Environment env;
  if (!env) {
    return false;
  }
  JNIEnv* jni = env.get();

  bool emit_state = false;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    auto& s = *platform->state;
    s.pending_play = false;
    if (s.state == AudioPlayerState::Paused) {
      return true;
    }
    if (s.state != AudioPlayerState::Playing || !s.media_player) {
      return false;
    }
    CallVoidNoArg(jni, s.media_player, "pause");
    s.TransitionLocked(AudioPlayerState::Paused, emit_state);
  }

  if (emit_state) {
    EmitStateChanged(AudioPlayerState::Paused);
  }
  return true;
}

bool AudioPlayer::Impl::Stop() {
  android::Environment env;
  if (!env) {
    return false;
  }
  JNIEnv* jni = env.get();

  bool emit_state = false;
  AudioPlayerState next_state = AudioPlayerState::Ready;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    auto& s = *platform->state;
    if (s.state == AudioPlayerState::Idle) {
      return false;
    }
    s.pending_play = false;
    s.has_pending_seek = false;

    if (s.state == AudioPlayerState::Loading || s.state == AudioPlayerState::Error || !s.prepared) {
      if (s.media_player) {
        CallVoidNoArg(jni, s.media_player, "reset");
      }
      s.prepared = false;
      s.duration = 0.0;
      s.has_seek_override = false;
      next_state = AudioPlayerState::Idle;
      s.TransitionLocked(next_state, emit_state);
    } else {
      if (s.state == AudioPlayerState::Playing) {
        CallVoidNoArg(jni, s.media_player, "pause");
      }
      s.has_seek_override = true;
      s.seek_override_seconds = 0.0;
      SeekOnPlayer(jni, s.media_player, 0.0);
      next_state = AudioPlayerState::Ready;
      s.TransitionLocked(next_state, emit_state);
    }
  }

  if (emit_state) {
    EmitStateChanged(next_state);
  }
  return true;
}

bool AudioPlayer::Impl::Seek(double position_seconds) {
  android::Environment env;
  if (!env) {
    return false;
  }
  JNIEnv* jni = env.get();

  bool emit_state = false;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    auto& s = *platform->state;
    if (s.state == AudioPlayerState::Idle || s.state == AudioPlayerState::Error) {
      return false;
    }
    if (s.state == AudioPlayerState::Loading || !s.prepared) {
      s.has_pending_seek = true;
      s.pending_seek_seconds = position_seconds;
      return true;
    }
    if (!s.media_player) {
      return false;
    }
    const double clamped =
        audio_player_internal::ClampSeekPosition(position_seconds, s.duration);
    s.has_seek_override = true;
    s.seek_override_seconds = clamped;
    SeekOnPlayer(jni, s.media_player, clamped);
    if (s.state == AudioPlayerState::Completed) {
      s.TransitionLocked(AudioPlayerState::Paused, emit_state);
    }
  }

  if (emit_state) {
    EmitStateChanged(AudioPlayerState::Paused);
  }
  return true;
}

void AudioPlayer::Impl::SetVolume(double volume) {
  android::Environment env;
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  platform->state->volume = volume;
  if (env && platform->state->media_player) {
    ApplyVolumeOnPlayer(env.get(), platform->state->media_player, volume);
  }
}

double AudioPlayer::Impl::GetVolume() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->volume;
}

bool AudioPlayer::Impl::SetPlaybackRate(double rate) {
  android::Environment env;
  if (!env || GetApiLevel(env.get()) < 23) {
    return false;
  }

  std::lock_guard<std::mutex> lock(platform->state->mutex);
  auto& s = *platform->state;
  s.playback_rate = rate;
  // Applying PlaybackParams while paused can auto-start MediaPlayer on Android;
  // apply immediately only while actively playing, otherwise Play() applies it.
  if (s.media_player && s.prepared && s.state == AudioPlayerState::Playing) {
    return ApplyPlaybackRateOnPlayer(env.get(), s.media_player, rate);
  }
  return true;
}

double AudioPlayer::Impl::GetPlaybackRate() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->playback_rate;
}

void AudioPlayer::Impl::SetLooping(bool is_looping) {
  android::Environment env;
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  platform->state->is_looping = is_looping;
  if (env && platform->state->media_player) {
    ApplyLoopingOnPlayer(env.get(), platform->state->media_player, is_looping);
  }
}

bool AudioPlayer::Impl::IsLooping() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->is_looping;
}

double AudioPlayer::Impl::GetDuration() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->duration;
}

double AudioPlayer::Impl::GetPosition() const {
  android::Environment env;
  jobject local_mp = nullptr;
  double duration = 0.0;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    const auto& s = *platform->state;
    if (s.state == AudioPlayerState::Idle || s.state == AudioPlayerState::Error) {
      return 0.0;
    }
    if (s.state == AudioPlayerState::Loading || !s.prepared) {
      return s.has_pending_seek ? s.pending_seek_seconds : 0.0;
    }
    if (s.has_seek_override) {
      return s.seek_override_seconds;
    }
    if (s.state == AudioPlayerState::Completed) {
      return s.duration;
    }
    duration = s.duration;
    if (env && s.media_player) {
      local_mp = env.get()->NewLocalRef(s.media_player);
    }
  }

  if (!env || !local_mp) {
    return 0.0;
  }
  JNIEnv* jni = env.get();
  jclass cls = jni->GetObjectClass(local_mp);
  jmethodID mid = cls ? jni->GetMethodID(cls, "getCurrentPosition", "()I") : nullptr;
  if (cls) {
    jni->DeleteLocalRef(cls);
  }
  if (android::ClearException(jni) || !mid) {
    jni->DeleteLocalRef(local_mp);
    return 0.0;
  }
  const jint pos_ms = jni->CallIntMethod(local_mp, mid);
  jni->DeleteLocalRef(local_mp);
  if (android::ClearException(jni) || pos_ms < 0) {
    return 0.0;
  }
  double pos = static_cast<double>(pos_ms) / 1000.0;
  if (duration > 0.0 && pos > duration) {
    pos = duration;
  }
  return pos;
}

AudioPlayerState AudioPlayer::Impl::GetState() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->state;
}

}  // namespace nativeapi

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiAudioPlayer_nativeOnPrepared(JNIEnv* env,
                                                         jclass cls,
                                                         jlong instance_id,
                                                         jint duration_ms) {
  nativeapi::NativeOnPrepared(env, cls, instance_id, duration_ms);
}

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiAudioPlayer_nativeOnCompletion(JNIEnv* env,
                                                           jclass cls,
                                                           jlong instance_id) {
  nativeapi::NativeOnCompletion(env, cls, instance_id);
}

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiAudioPlayer_nativeOnError(JNIEnv* env,
                                                      jclass cls,
                                                      jlong instance_id,
                                                      jint what,
                                                      jint extra) {
  nativeapi::NativeOnError(env, cls, instance_id, what, extra);
}

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiAudioPlayer_nativeOnSeekComplete(JNIEnv* env,
                                                             jclass cls,
                                                             jlong instance_id) {
  nativeapi::NativeOnSeekComplete(env, cls, instance_id);
}
