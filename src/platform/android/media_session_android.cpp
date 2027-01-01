#include "../../foundation/log.h"
#include "../../image.h"
#include "../../media_session_impl.h"
#include "android_runtime.h"

#include <jni.h>

#include <atomic>
#include <cstdint>
#include <mutex>

namespace nativeapi {
namespace {

constexpr jint kFlagHandlesMediaButtons = 1;
constexpr jint kFlagHandlesTransportControls = 2;

std::mutex g_helper_mutex;
jclass g_helper_class = nullptr;
bool g_helper_checked = false;

std::atomic<uint32_t> g_enabled_commands_mask{0};
std::atomic<int> g_playback_state{static_cast<int>(MediaPlaybackState::None)};

void DispatchJavaRemoteCommand(jint command_code, jdouble seek_position_seconds) {
  if (command_code < static_cast<jint>(MediaRemoteCommand::Play) ||
      command_code > static_cast<jint>(MediaRemoteCommand::SeekTo)) {
    return;
  }
  const uint32_t mask = g_enabled_commands_mask.load(std::memory_order_acquire);
  MediaRemoteCommand cmd = static_cast<MediaRemoteCommand>(command_code);

  // If TogglePlayPause arrived but only Play or Pause is enabled, translate cleanly.
  if (cmd == MediaRemoteCommand::TogglePlayPause &&
      !(mask & media_session_internal::CommandMaskBit(MediaRemoteCommand::TogglePlayPause))) {
    const auto state =
        static_cast<MediaPlaybackState>(g_playback_state.load(std::memory_order_acquire));
    if (state == MediaPlaybackState::Playing &&
        (mask & media_session_internal::CommandMaskBit(MediaRemoteCommand::Pause))) {
      cmd = MediaRemoteCommand::Pause;
    } else if (mask & media_session_internal::CommandMaskBit(MediaRemoteCommand::Play)) {
      cmd = MediaRemoteCommand::Play;
    }
  }

  // If Play/Pause arrived when only TogglePlayPause is enabled, translate cleanly.
  if ((cmd == MediaRemoteCommand::Play || cmd == MediaRemoteCommand::Pause) &&
      !(mask & media_session_internal::CommandMaskBit(cmd)) &&
      (mask & media_session_internal::CommandMaskBit(MediaRemoteCommand::TogglePlayPause))) {
    cmd = MediaRemoteCommand::TogglePlayPause;
  }

  if (mask & media_session_internal::CommandMaskBit(cmd)) {
    media_session_internal::EmitRemoteCommand(cmd, static_cast<double>(seek_position_seconds));
  }
}

void JNICALL NativeOnRemoteCommandImpl(JNIEnv*,
                                       jclass,
                                       jint command_code,
                                       jdouble seek_position_seconds) {
  DispatchJavaRemoteCommand(command_code, seek_position_seconds);
}

jclass GetHelperClass(JNIEnv* env, jobject context) {
  {
    std::lock_guard<std::mutex> lock(g_helper_mutex);
    if (g_helper_checked)
      return g_helper_class;
  }

  jclass found = nullptr;
  if (context) {
    jclass context_cls = env->GetObjectClass(context);
    jmethodID get_loader =
        context_cls ? env->GetMethodID(context_cls, "getClassLoader", "()Ljava/lang/ClassLoader;")
                    : nullptr;
    if (context_cls)
      env->DeleteLocalRef(context_cls);
    if (!android::ClearException(env) && get_loader) {
      jobject loader = env->CallObjectMethod(context, get_loader);
      if (!android::ClearException(env) && loader) {
        jclass loader_cls = env->GetObjectClass(loader);
        jmethodID load_class =
            loader_cls ? env->GetMethodID(loader_cls, "loadClass",
                                          "(Ljava/lang/String;)Ljava/lang/Class;")
                       : nullptr;
        if (loader_cls)
          env->DeleteLocalRef(loader_cls);
        if (!android::ClearException(env) && load_class) {
          jstring class_name = android::ToJavaString(env, "dev.nativeapi.NativeApiMediaSession");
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
    jclass local = env->FindClass("dev/nativeapi/NativeApiMediaSession");
    if (!android::ClearException(env) && local) {
      found = static_cast<jclass>(env->NewGlobalRef(local));
      env->DeleteLocalRef(local);
    }
  }

  if (found) {
    const JNINativeMethod method = {"nativeOnRemoteCommand", "(ID)V",
                                    reinterpret_cast<void*>(&NativeOnRemoteCommandImpl)};
    env->RegisterNatives(found, &method, 1);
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

jobject CreateMainLooperHandler(JNIEnv* env) {
  jclass looper_cls = env->FindClass("android/os/Looper");
  jclass handler_cls = env->FindClass("android/os/Handler");
  if (android::ClearException(env) || !looper_cls || !handler_cls) {
    if (looper_cls)
      env->DeleteLocalRef(looper_cls);
    if (handler_cls)
      env->DeleteLocalRef(handler_cls);
    return nullptr;
  }
  jmethodID get_main =
      env->GetStaticMethodID(looper_cls, "getMainLooper", "()Landroid/os/Looper;");
  jmethodID ctor = env->GetMethodID(handler_cls, "<init>", "(Landroid/os/Looper;)V");
  jobject handler = nullptr;
  if (!android::ClearException(env) && get_main && ctor) {
    jobject main_looper = env->CallStaticObjectMethod(looper_cls, get_main);
    if (!android::ClearException(env) && main_looper) {
      handler = env->NewObject(handler_cls, ctor, main_looper);
      android::ClearException(env);
      env->DeleteLocalRef(main_looper);
    }
  }
  env->DeleteLocalRef(looper_cls);
  env->DeleteLocalRef(handler_cls);
  return handler;
}

}  // namespace

struct MediaSession::Impl::Platform {
  std::mutex mutex;
  NowPlayingMetadata metadata;
  MediaPlaybackState playback_state = MediaPlaybackState::None;
  uint32_t enabled_commands = 0;
  bool active = false;

  jobject session = nullptr;   // GlobalRef<android.media.session.MediaSession>
  jobject callback = nullptr;  // GlobalRef<android.media.session.MediaSession$Callback>

  bool EnsureSessionLocked(JNIEnv* env, jobject context) {
    if (session)
      return true;
    if (!env || !context)
      return false;

    jclass session_cls = env->FindClass("android/media/session/MediaSession");
    if (android::ClearException(env) || !session_cls)
      return false;

    jmethodID ctor = env->GetMethodID(session_cls, "<init>",
                                      "(Landroid/content/Context;Ljava/lang/String;)V");
    jmethodID set_flags = env->GetMethodID(session_cls, "setFlags", "(I)V");
    jmethodID set_callback = env->GetMethodID(
        session_cls, "setCallback",
        "(Landroid/media/session/MediaSession$Callback;Landroid/os/Handler;)V");
    if (android::ClearException(env) || !ctor) {
      env->DeleteLocalRef(session_cls);
      return false;
    }

    jstring tag = android::ToJavaString(env, "nativeapi.media_session");
    jobject local_session = tag ? env->NewObject(session_cls, ctor, context, tag) : nullptr;
    if (tag)
      env->DeleteLocalRef(tag);
    if (android::ClearException(env) || !local_session) {
      env->DeleteLocalRef(session_cls);
      return false;
    }

    if (set_flags) {
      env->CallVoidMethod(local_session, set_flags,
                          kFlagHandlesMediaButtons | kFlagHandlesTransportControls);
      android::ClearException(env);
    }

    jclass helper = GetHelperClass(env, context);
    if (helper && set_callback) {
      jmethodID create_cb = env->GetStaticMethodID(
          helper, "createCallback", "()Landroid/media/session/MediaSession$Callback;");
      if (!android::ClearException(env) && create_cb) {
        jobject local_cb = env->CallStaticObjectMethod(helper, create_cb);
        if (!android::ClearException(env) && local_cb) {
          jobject main_handler = CreateMainLooperHandler(env);
          env->CallVoidMethod(local_session, set_callback, local_cb, main_handler);
          android::ClearException(env);
          if (main_handler)
            env->DeleteLocalRef(main_handler);
          callback = env->NewGlobalRef(local_cb);
          env->DeleteLocalRef(local_cb);
        }
      }
    }

    session = env->NewGlobalRef(local_session);
    env->DeleteLocalRef(local_session);
    env->DeleteLocalRef(session_cls);
    return session != nullptr;
  }

  void PushMetadataLocked(JNIEnv* env) {
    if (!env || !session)
      return;

    jclass session_cls = env->GetObjectClass(session);
    jmethodID set_metadata =
        session_cls
            ? env->GetMethodID(session_cls, "setMetadata", "(Landroid/media/MediaMetadata;)V")
            : nullptr;
    if (session_cls)
      env->DeleteLocalRef(session_cls);
    if (android::ClearException(env) || !set_metadata)
      return;

    jclass builder_cls = env->FindClass("android/media/MediaMetadata$Builder");
    if (android::ClearException(env) || !builder_cls)
      return;

    jmethodID ctor = env->GetMethodID(builder_cls, "<init>", "()V");
    jmethodID put_string =
        env->GetMethodID(builder_cls, "putString",
                         "(Ljava/lang/String;Ljava/lang/String;)Landroid/media/MediaMetadata$Builder;");
    jmethodID put_long =
        env->GetMethodID(builder_cls, "putLong",
                         "(Ljava/lang/String;J)Landroid/media/MediaMetadata$Builder;");
    jmethodID put_bitmap =
        env->GetMethodID(builder_cls, "putBitmap",
                         "(Ljava/lang/String;Landroid/graphics/Bitmap;)Landroid/media/MediaMetadata$Builder;");
    jmethodID build = env->GetMethodID(builder_cls, "build", "()Landroid/media/MediaMetadata;");
    if (android::ClearException(env) || !ctor || !put_string || !put_long || !build) {
      env->DeleteLocalRef(builder_cls);
      return;
    }

    jobject builder = env->NewObject(builder_cls, ctor);
    if (!android::ClearException(env) && builder) {
      auto put_str = [&](const char* key, const std::string& val) {
        if (val.empty())
          return;
        jstring jkey = android::ToJavaString(env, key);
        jstring jval = android::ToJavaString(env, val);
        if (jkey && jval) {
          jobject ret = env->CallObjectMethod(builder, put_string, jkey, jval);
          if (ret)
            env->DeleteLocalRef(ret);
          android::ClearException(env);
        }
        if (jkey)
          env->DeleteLocalRef(jkey);
        if (jval)
          env->DeleteLocalRef(jval);
      };

      put_str("android.media.metadata.TITLE", metadata.title);
      put_str("android.media.metadata.ARTIST", metadata.artist);
      put_str("android.media.metadata.ALBUM", metadata.album);

      if (metadata.duration_seconds > 0.0) {
        jstring jkey = android::ToJavaString(env, "android.media.metadata.DURATION");
        if (jkey) {
          const jlong duration_ms =
              static_cast<jlong>(media_session_internal::SecondsToMilliseconds(metadata.duration_seconds));
          jobject ret = env->CallObjectMethod(builder, put_long, jkey, duration_ms);
          if (ret)
            env->DeleteLocalRef(ret);
          android::ClearException(env);
          env->DeleteLocalRef(jkey);
        }
      }

      if (put_bitmap && metadata.artwork && metadata.artwork->GetNativeObject()) {
        jobject bitmap = static_cast<jobject>(metadata.artwork->GetNativeObject());
        for (const char* key :
             {"android.media.metadata.ALBUM_ART", "android.media.metadata.ART"}) {
          jstring jkey = android::ToJavaString(env, key);
          if (jkey) {
            jobject ret = env->CallObjectMethod(builder, put_bitmap, jkey, bitmap);
            if (ret)
              env->DeleteLocalRef(ret);
            android::ClearException(env);
            env->DeleteLocalRef(jkey);
          }
        }
      }

      jobject built = env->CallObjectMethod(builder, build);
      if (!android::ClearException(env) && built) {
        env->CallVoidMethod(session, set_metadata, built);
        android::ClearException(env);
        env->DeleteLocalRef(built);
      }
      env->DeleteLocalRef(builder);
    }
    env->DeleteLocalRef(builder_cls);
  }

  void PushPlaybackStateLocked(JNIEnv* env) {
    if (!env || !session)
      return;

    jclass session_cls = env->GetObjectClass(session);
    jmethodID set_state =
        session_cls ? env->GetMethodID(session_cls, "setPlaybackState",
                                       "(Landroid/media/session/PlaybackState;)V")
                    : nullptr;
    if (session_cls)
      env->DeleteLocalRef(session_cls);
    if (android::ClearException(env) || !set_state)
      return;

    jclass builder_cls = env->FindClass("android/media/session/PlaybackState$Builder");
    if (android::ClearException(env) || !builder_cls)
      return;

    jmethodID ctor = env->GetMethodID(builder_cls, "<init>", "()V");
    jmethodID set_st =
        env->GetMethodID(builder_cls, "setState",
                         "(IJF)Landroid/media/session/PlaybackState$Builder;");
    jmethodID set_actions =
        env->GetMethodID(builder_cls, "setActions",
                         "(J)Landroid/media/session/PlaybackState$Builder;");
    jmethodID build =
        env->GetMethodID(builder_cls, "build", "()Landroid/media/session/PlaybackState;");
    if (android::ClearException(env) || !ctor || !set_st || !set_actions || !build) {
      env->DeleteLocalRef(builder_cls);
      return;
    }

    jobject builder = env->NewObject(builder_cls, ctor);
    if (!android::ClearException(env) && builder) {
      const jint state_code =
          static_cast<jint>(media_session_internal::AndroidPlaybackStateCode(playback_state));
      const jlong position_ms =
          static_cast<jlong>(media_session_internal::SecondsToMilliseconds(metadata.elapsed_seconds));
      const jfloat speed = static_cast<jfloat>(
          media_session_internal::EffectivePlaybackRate(playback_state, metadata.playback_rate));
      jobject r1 = env->CallObjectMethod(builder, set_st, state_code, position_ms, speed);
      if (r1)
        env->DeleteLocalRef(r1);
      android::ClearException(env);

      const jlong actions =
          static_cast<jlong>(media_session_internal::AndroidPlaybackActionsMask(enabled_commands));
      jobject r2 = env->CallObjectMethod(builder, set_actions, actions);
      if (r2)
        env->DeleteLocalRef(r2);
      android::ClearException(env);

      jobject built = env->CallObjectMethod(builder, build);
      if (!android::ClearException(env) && built) {
        env->CallVoidMethod(session, set_state, built);
        android::ClearException(env);
        env->DeleteLocalRef(built);
      }
      env->DeleteLocalRef(builder);
    }
    env->DeleteLocalRef(builder_cls);
  }

  void PushNotificationLocked(JNIEnv* env, jobject context) {
    if (!env || !context)
      return;
    jclass helper = GetHelperClass(env, context);
    if (!helper)
      return;

    if (!active || !session) {
      jmethodID cancel =
          env->GetStaticMethodID(helper, "cancelNotification", "(Landroid/content/Context;)V");
      if (!android::ClearException(env) && cancel) {
        env->CallStaticVoidMethod(helper, cancel, context);
        android::ClearException(env);
      }
      return;
    }

    jclass session_cls = env->GetObjectClass(session);
    jmethodID get_token =
        session_cls
            ? env->GetMethodID(session_cls, "getSessionToken",
                               "()Landroid/media/session/MediaSession$Token;")
            : nullptr;
    if (session_cls)
      env->DeleteLocalRef(session_cls);
    if (android::ClearException(env) || !get_token)
      return;

    jobject token = env->CallObjectMethod(session, get_token);
    if (android::ClearException(env) || !token)
      return;

    jmethodID update = env->GetStaticMethodID(
        helper, "updateNotification",
        "(Landroid/content/Context;Landroid/media/session/MediaSession$Token;"
        "Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Landroid/graphics/Bitmap;ZJ)V");
    if (!android::ClearException(env) && update) {
      jstring jtitle = android::ToJavaString(env, metadata.title);
      jstring jartist = android::ToJavaString(env, metadata.artist);
      jstring jalbum = android::ToJavaString(env, metadata.album);
      jobject bitmap =
          (metadata.artwork && metadata.artwork->GetNativeObject())
              ? static_cast<jobject>(metadata.artwork->GetNativeObject())
              : nullptr;
      const jboolean is_playing =
          playback_state == MediaPlaybackState::Playing ? JNI_TRUE : JNI_FALSE;
      const jlong actions =
          static_cast<jlong>(media_session_internal::AndroidPlaybackActionsMask(enabled_commands));

      env->CallStaticVoidMethod(helper, update, context, token, jtitle, jartist, jalbum, bitmap,
                                is_playing, actions);
      android::ClearException(env);

      if (jtitle)
        env->DeleteLocalRef(jtitle);
      if (jartist)
        env->DeleteLocalRef(jartist);
      if (jalbum)
        env->DeleteLocalRef(jalbum);
    }
    env->DeleteLocalRef(token);
  }

  void ReleaseSessionLocked(JNIEnv* env, jobject context) {
    if (env && context) {
      jclass helper = GetHelperClass(env, context);
      if (helper) {
        jmethodID cancel =
            env->GetStaticMethodID(helper, "cancelNotification", "(Landroid/content/Context;)V");
        if (!android::ClearException(env) && cancel) {
          env->CallStaticVoidMethod(helper, cancel, context);
          android::ClearException(env);
        }
      }
    }
    if (env && session) {
      jclass session_cls = env->GetObjectClass(session);
      if (session_cls) {
        jmethodID set_active = env->GetMethodID(session_cls, "setActive", "(Z)V");
        if (!android::ClearException(env) && set_active) {
          env->CallVoidMethod(session, set_active, JNI_FALSE);
          android::ClearException(env);
        }
        jmethodID release = env->GetMethodID(session_cls, "release", "()V");
        if (!android::ClearException(env) && release) {
          env->CallVoidMethod(session, release);
          android::ClearException(env);
        }
        env->DeleteLocalRef(session_cls);
      }
      env->DeleteGlobalRef(session);
      session = nullptr;
    }
    if (env && callback) {
      env->DeleteGlobalRef(callback);
      callback = nullptr;
    }
  }
};

bool MediaSession::IsSupported() {
  return android::IsInitialized();
}

MediaSession::Impl::Impl(MediaSession* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

MediaSession::Impl::~Impl() {
  if (!platform)
    return;
  android::Environment scope;
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->active = false;
  if (scope) {
    platform->ReleaseSessionLocked(scope.get(), android::ApplicationContext());
  }
}

void MediaSession::Impl::SetMetadata(const NowPlayingMetadata& metadata) {
  if (!android::IsInitialized())
    return;
  android::Environment scope;
  if (!scope)
    return;
  jobject context = android::ApplicationContext();
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->metadata = metadata;
  if (platform->active || platform->session) {
    if (platform->EnsureSessionLocked(scope.get(), context)) {
      platform->PushMetadataLocked(scope.get());
      platform->PushPlaybackStateLocked(scope.get());
      if (platform->active) {
        platform->PushNotificationLocked(scope.get(), context);
      }
    }
  }
}

void MediaSession::Impl::SetPlaybackState(MediaPlaybackState state) {
  if (!android::IsInitialized())
    return;
  android::Environment scope;
  if (!scope)
    return;
  jobject context = android::ApplicationContext();
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->playback_state = state;
  g_playback_state.store(static_cast<int>(state), std::memory_order_release);
  if (platform->active || platform->session) {
    if (platform->EnsureSessionLocked(scope.get(), context)) {
      platform->PushPlaybackStateLocked(scope.get());
      if (platform->active) {
        platform->PushNotificationLocked(scope.get(), context);
      }
    }
  }
}

MediaPlaybackState MediaSession::Impl::GetPlaybackState() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->playback_state;
}

void MediaSession::Impl::SetCommandEnabled(MediaRemoteCommand command, bool is_enabled) {
  const uint32_t bit = media_session_internal::CommandMaskBit(command);
  if (!bit)
    return;
  android::Environment scope;
  jobject context = android::ApplicationContext();
  std::lock_guard<std::mutex> lock(platform->mutex);
  if (is_enabled) {
    platform->enabled_commands |= bit;
  } else {
    platform->enabled_commands &= ~bit;
  }
  g_enabled_commands_mask.store(platform->enabled_commands, std::memory_order_release);
  if (scope && (platform->active || platform->session)) {
    if (platform->EnsureSessionLocked(scope.get(), context)) {
      platform->PushPlaybackStateLocked(scope.get());
      if (platform->active) {
        platform->PushNotificationLocked(scope.get(), context);
      }
    }
  }
}

bool MediaSession::Impl::IsCommandEnabled(MediaRemoteCommand command) const {
  const uint32_t bit = media_session_internal::CommandMaskBit(command);
  if (!bit)
    return false;
  std::lock_guard<std::mutex> lock(platform->mutex);
  return (platform->enabled_commands & bit) != 0;
}

bool MediaSession::Impl::SetActive(bool is_active) {
  if (!android::IsInitialized())
    return false;
  android::Environment scope;
  if (!scope)
    return false;
  JNIEnv* env = scope.get();
  jobject context = android::ApplicationContext();
  if (!context)
    return false;

  std::lock_guard<std::mutex> lock(platform->mutex);
  if (is_active) {
    if (!platform->EnsureSessionLocked(env, context))
      return false;
    platform->active = true;
    platform->PushMetadataLocked(env);
    platform->PushPlaybackStateLocked(env);

    jclass session_cls = env->GetObjectClass(platform->session);
    jmethodID set_active =
        session_cls ? env->GetMethodID(session_cls, "setActive", "(Z)V") : nullptr;
    if (session_cls)
      env->DeleteLocalRef(session_cls);
    if (!android::ClearException(env) && set_active) {
      env->CallVoidMethod(platform->session, set_active, JNI_TRUE);
      if (android::ClearException(env)) {
        platform->active = false;
        return false;
      }
    }
    platform->PushNotificationLocked(env, context);
    return true;
  }

  platform->active = false;
  if (platform->session) {
    jclass session_cls = env->GetObjectClass(platform->session);
    jmethodID set_active =
        session_cls ? env->GetMethodID(session_cls, "setActive", "(Z)V") : nullptr;
    if (session_cls)
      env->DeleteLocalRef(session_cls);
    if (!android::ClearException(env) && set_active) {
      env->CallVoidMethod(platform->session, set_active, JNI_FALSE);
      android::ClearException(env);
    }
  }
  platform->PushNotificationLocked(env, context);
  return true;
}

bool MediaSession::Impl::IsActive() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->active;
}

void MediaSession::Impl::Clear() {
  android::Environment scope;
  jobject context = android::ApplicationContext();
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->metadata = NowPlayingMetadata{};
  platform->playback_state = MediaPlaybackState::None;
  platform->active = false;
  g_playback_state.store(static_cast<int>(MediaPlaybackState::None), std::memory_order_release);

  if (scope && platform->session) {
    JNIEnv* env = scope.get();
    jclass session_cls = env->GetObjectClass(platform->session);
    if (session_cls) {
      jmethodID set_metadata =
          env->GetMethodID(session_cls, "setMetadata", "(Landroid/media/MediaMetadata;)V");
      if (!android::ClearException(env) && set_metadata) {
        env->CallVoidMethod(platform->session, set_metadata, static_cast<jobject>(nullptr));
        android::ClearException(env);
      }
      jmethodID set_active = env->GetMethodID(session_cls, "setActive", "(Z)V");
      if (!android::ClearException(env) && set_active) {
        env->CallVoidMethod(platform->session, set_active, JNI_FALSE);
        android::ClearException(env);
      }
      env->DeleteLocalRef(session_cls);
    }
    platform->PushPlaybackStateLocked(env);
    platform->PushNotificationLocked(env, context);
  }
}

void MediaSession::Impl::StartListening() {}

void MediaSession::Impl::StopListening() {}

}  // namespace nativeapi

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiMediaSession_nativeOnRemoteCommand(JNIEnv*,
                                                               jclass,
                                                               jint command_code,
                                                               jdouble seek_position_seconds) {
  nativeapi::DispatchJavaRemoteCommand(command_code, seek_position_seconds);
}
