#include "../../audio_session_impl.h"
#include "../../foundation/log.h"
#include "android_runtime.h"

#include <jni.h>

#include <atomic>
#include <cstdint>
#include <mutex>

namespace nativeapi {
namespace {

// Android AudioManager / AudioAttributes / AudioFocusRequest constants.
constexpr jint kAudioFocusGain = 1;
constexpr jint kAudioFocusGainTransient = 2;
constexpr jint kAudioFocusGainTransientMayDuck = 3;
constexpr jint kAudioFocusLoss = -1;
constexpr jint kAudioFocusLossTransient = -2;
constexpr jint kAudioFocusLossTransientCanDuck = -3;

constexpr jint kAudioFocusRequestGranted = 1;
constexpr jint kAudioFocusRequestDelayed = 2;

constexpr jint kStreamVoiceCall = 0;
constexpr jint kStreamMusic = 3;

constexpr jint kModeNormal = 0;
constexpr jint kModeInCommunication = 3;

constexpr jint kUsageMedia = 1;
constexpr jint kUsageVoiceCommunication = 2;
constexpr jint kUsageAssistanceNavigationGuidance = 12;

constexpr jint kContentTypeSpeech = 1;
constexpr jint kContentTypeMusic = 2;

constexpr jint kGetDevicesOutputs = 2;
constexpr jint kDeviceTypeBuiltinSpeaker = 2;

std::mutex g_helper_mutex;
jclass g_helper_class = nullptr;
bool g_helper_checked = false;

std::atomic<bool> g_was_interrupted{false};
std::atomic<bool> g_active_flag{false};
std::atomic<bool> g_speakerphone_flag{false};

int GetApiLevel(JNIEnv* env) {
  jclass cls = env->FindClass("android/os/Build$VERSION");
  if (android::ClearException(env) || !cls)
    return 0;
  jfieldID field = env->GetStaticFieldID(cls, "SDK_INT", "I");
  const int level =
      (!android::ClearException(env) && field) ? env->GetStaticIntField(cls, field) : 0;
  android::ClearException(env);
  env->DeleteLocalRef(cls);
  return level;
}

jobject GetAudioManager(JNIEnv* env, jobject context) {
  if (!env || !context)
    return nullptr;
  jclass context_cls = env->GetObjectClass(context);
  jmethodID get_service =
      context_cls
          ? env->GetMethodID(context_cls, "getSystemService",
                             "(Ljava/lang/String;)Ljava/lang/Object;")
          : nullptr;
  if (context_cls)
    env->DeleteLocalRef(context_cls);
  if (android::ClearException(env) || !get_service)
    return nullptr;
  jstring service_name = android::ToJavaString(env, "audio");
  if (!service_name)
    return nullptr;
  jobject audio_manager = env->CallObjectMethod(context, get_service, service_name);
  env->DeleteLocalRef(service_name);
  if (android::ClearException(env))
    return nullptr;
  return audio_manager;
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
          jstring class_name = android::ToJavaString(env, "dev.nativeapi.NativeApiAudioSession");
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
    jclass local = env->FindClass("dev/nativeapi/NativeApiAudioSession");
    if (!android::ClearException(env) && local) {
      found = static_cast<jclass>(env->NewGlobalRef(local));
      env->DeleteLocalRef(local);
    }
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

jobject CreateFocusListener(JNIEnv* env, jobject context) {
  jclass helper = GetHelperClass(env, context);
  if (!helper)
    return nullptr;
  jmethodID create = env->GetStaticMethodID(
      helper, "createFocusChangeListener",
      "()Landroid/media/AudioManager$OnAudioFocusChangeListener;");
  if (android::ClearException(env) || !create)
    return nullptr;
  jobject listener = env->CallStaticObjectMethod(helper, create);
  if (android::ClearException(env) || !listener)
    return nullptr;
  jobject global_ref = env->NewGlobalRef(listener);
  env->DeleteLocalRef(listener);
  return global_ref;
}

AudioRoute QueryRouteFromAudioManager(JNIEnv* env, jobject audio_manager) {
  if (!env || !audio_manager)
    return AudioRoute::Unknown;

  const int api = GetApiLevel(env);
  jclass am_cls = env->GetObjectClass(audio_manager);
  if (!am_cls)
    return AudioRoute::Unknown;

  if (api >= 31) {
    jmethodID get_comm =
        env->GetMethodID(am_cls, "getCommunicationDevice", "()Landroid/media/AudioDeviceInfo;");
    if (!android::ClearException(env) && get_comm) {
      jobject comm_dev = env->CallObjectMethod(audio_manager, get_comm);
      if (!android::ClearException(env) && comm_dev) {
        jclass dev_cls = env->GetObjectClass(comm_dev);
        jmethodID get_type = dev_cls ? env->GetMethodID(dev_cls, "getType", "()I") : nullptr;
        if (dev_cls)
          env->DeleteLocalRef(dev_cls);
        if (!android::ClearException(env) && get_type) {
          const jint type = env->CallIntMethod(comm_dev, get_type);
          if (!android::ClearException(env)) {
            const AudioRoute comm_route = audio_session_internal::ClassifyAndroidDeviceType(type);
            env->DeleteLocalRef(comm_dev);
            if (comm_route != AudioRoute::Unknown) {
              env->DeleteLocalRef(am_cls);
              return comm_route;
            }
          } else {
            env->DeleteLocalRef(comm_dev);
          }
        } else {
          env->DeleteLocalRef(comm_dev);
        }
      }
    }
  }

  if (g_speakerphone_flag.load(std::memory_order_acquire)) {
    env->DeleteLocalRef(am_cls);
    return AudioRoute::BuiltInSpeaker;
  }

  if (api >= 23) {
    jmethodID get_devices =
        env->GetMethodID(am_cls, "getDevices", "(I)[Landroid/media/AudioDeviceInfo;");
    if (!android::ClearException(env) && get_devices) {
      auto devices = static_cast<jobjectArray>(
          env->CallObjectMethod(audio_manager, get_devices, kGetDevicesOutputs));
      if (!android::ClearException(env) && devices) {
        const jsize count = env->GetArrayLength(devices);
        AudioRoute best = AudioRoute::Unknown;
        int best_priority = 0;
        jclass dev_cls = env->FindClass("android/media/AudioDeviceInfo");
        jmethodID get_type = dev_cls ? env->GetMethodID(dev_cls, "getType", "()I") : nullptr;
        if (!android::ClearException(env) && get_type) {
          for (jsize i = 0; i < count; ++i) {
            jobject dev = env->GetObjectArrayElement(devices, i);
            if (!dev)
              continue;
            const jint type = env->CallIntMethod(dev, get_type);
            env->DeleteLocalRef(dev);
            if (android::ClearException(env))
              continue;
            const AudioRoute candidate = audio_session_internal::ClassifyAndroidDeviceType(type);
            const int priority = audio_session_internal::RoutePriority(candidate);
            if (priority > best_priority) {
              best = candidate;
              best_priority = priority;
            }
          }
        }
        if (dev_cls)
          env->DeleteLocalRef(dev_cls);
        env->DeleteLocalRef(devices);
        env->DeleteLocalRef(am_cls);
        return best;
      }
    }
  }

  auto call_bool = [&](const char* name) {
    jmethodID mid = env->GetMethodID(am_cls, name, "()Z");
    if (android::ClearException(env) || !mid)
      return false;
    const jboolean val = env->CallBooleanMethod(audio_manager, mid);
    return !android::ClearException(env) && val == JNI_TRUE;
  };

  AudioRoute route = AudioRoute::BuiltInSpeaker;
  if (call_bool("isBluetoothA2dpOn") || call_bool("isBluetoothScoOn")) {
    route = AudioRoute::Bluetooth;
  } else if (call_bool("isWiredHeadsetOn")) {
    route = AudioRoute::WiredHeadset;
  } else if (call_bool("isSpeakerphoneOn")) {
    route = AudioRoute::BuiltInSpeaker;
  }
  env->DeleteLocalRef(am_cls);
  return route;
}

}  // namespace

struct AudioSession::Impl::Platform {
  mutable std::mutex mutex;
  AudioSessionCategory category = AudioSessionCategory::Ambient;
  bool duck_others = false;
  bool active = false;
  bool speakerphone_on = false;
  bool mode_changed_to_comm = false;

  jobject focus_listener = nullptr;
  jobject focus_request = nullptr;
  jobject monitor_handle = nullptr;
};

bool AudioSession::IsSupported() {
  return android::IsInitialized();
}

AudioSession::Impl::Impl(AudioSession* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

AudioSession::Impl::~Impl() {
  StopListening();
  android::Environment env;
  if (env) {
    std::lock_guard<std::mutex> lock(platform->mutex);
    if (platform->focus_request) {
      env.get()->DeleteGlobalRef(platform->focus_request);
      platform->focus_request = nullptr;
    }
    if (platform->focus_listener) {
      env.get()->DeleteGlobalRef(platform->focus_listener);
      platform->focus_listener = nullptr;
    }
  }
}

bool AudioSession::Impl::Configure(AudioSessionCategory category, bool duck_others) {
  bool was_active = false;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    platform->category = category;
    platform->duck_others = duck_others;
    was_active = platform->active;
  }
  if (was_active) {
    return SetActive(true);
  }
  return true;
}

AudioSessionCategory AudioSession::Impl::GetCategory() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->category;
}

bool AudioSession::Impl::SetActive(bool is_active) {
  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context)
    return false;

  JNIEnv* jni = env.get();
  jobject audio_manager = GetAudioManager(jni, context);
  if (!audio_manager)
    return false;

  AudioSessionCategory category;
  bool duck_others = false;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    category = platform->category;
    duck_others = platform->duck_others;
  }

  const int api = GetApiLevel(jni);
  jclass am_cls = jni->GetObjectClass(audio_manager);
  if (!am_cls) {
    jni->DeleteLocalRef(audio_manager);
    return false;
  }

  if (!is_active) {
    bool ok = true;
    jobject prev_request = nullptr;
    jobject listener = nullptr;
    bool restore_mode = false;
    {
      std::lock_guard<std::mutex> lock(platform->mutex);
      prev_request = platform->focus_request;
      platform->focus_request = nullptr;
      listener = platform->focus_listener;
      restore_mode = platform->mode_changed_to_comm;
      platform->mode_changed_to_comm = false;
    }

    if (api >= 26 && prev_request) {
      jmethodID abandon =
          jni->GetMethodID(am_cls, "abandonAudioFocusRequest", "(Landroid/media/AudioFocusRequest;)I");
      if (!android::ClearException(jni) && abandon) {
        const jint res = jni->CallIntMethod(audio_manager, abandon, prev_request);
        if (android::ClearException(jni))
          ok = false;
        else
          ok = (res == kAudioFocusRequestGranted);
      }
      jni->DeleteGlobalRef(prev_request);
    } else if (listener) {
      jmethodID abandon = jni->GetMethodID(
          am_cls, "abandonAudioFocus", "(Landroid/media/AudioManager$OnAudioFocusChangeListener;)I");
      if (!android::ClearException(jni) && abandon) {
        const jint res = jni->CallIntMethod(audio_manager, abandon, listener);
        if (android::ClearException(jni))
          ok = false;
        else
          ok = (res == kAudioFocusRequestGranted);
      }
    }

    if (restore_mode) {
      jmethodID set_mode = jni->GetMethodID(am_cls, "setMode", "(I)V");
      if (!android::ClearException(jni) && set_mode) {
        jni->CallVoidMethod(audio_manager, set_mode, kModeNormal);
        android::ClearException(jni);
      }
    }

    {
      std::lock_guard<std::mutex> lock(platform->mutex);
      platform->active = false;
    }
    g_active_flag.store(false, std::memory_order_release);
    g_was_interrupted.store(false, std::memory_order_release);
    jni->DeleteLocalRef(am_cls);
    jni->DeleteLocalRef(audio_manager);
    return ok;
  }

  // Ambient without ducking mixes passively without stealing focus from music apps.
  if (category == AudioSessionCategory::Ambient && !duck_others) {
    {
      std::lock_guard<std::mutex> lock(platform->mutex);
      platform->active = true;
    }
    g_active_flag.store(true, std::memory_order_release);
    jni->DeleteLocalRef(am_cls);
    jni->DeleteLocalRef(audio_manager);
    return true;
  }

  jint focus_gain = kAudioFocusGain;
  jint usage = kUsageMedia;
  jint content_type = kContentTypeMusic;
  jint stream_type = kStreamMusic;
  bool wants_comm_mode = false;

  switch (category) {
    case AudioSessionCategory::Ambient:
      focus_gain = kAudioFocusGainTransientMayDuck;
      usage = kUsageMedia;
      content_type = kContentTypeMusic;
      stream_type = kStreamMusic;
      break;
    case AudioSessionCategory::Playback:
      focus_gain = duck_others ? kAudioFocusGainTransientMayDuck : kAudioFocusGain;
      usage = kUsageMedia;
      content_type = kContentTypeMusic;
      stream_type = kStreamMusic;
      break;
    case AudioSessionCategory::Record:
      focus_gain = kAudioFocusGainTransient;
      usage = kUsageVoiceCommunication;
      content_type = kContentTypeSpeech;
      stream_type = kStreamVoiceCall;
      break;
    case AudioSessionCategory::PlayAndRecord:
      focus_gain = duck_others ? kAudioFocusGainTransientMayDuck : kAudioFocusGainTransient;
      usage = kUsageVoiceCommunication;
      content_type = kContentTypeSpeech;
      stream_type = kStreamVoiceCall;
      wants_comm_mode = true;
      break;
    case AudioSessionCategory::VoicePrompt:
      focus_gain = kAudioFocusGainTransientMayDuck;
      usage = kUsageAssistanceNavigationGuidance;
      content_type = kContentTypeSpeech;
      stream_type = kStreamMusic;
      break;
  }

  jobject listener = nullptr;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    if (!platform->focus_listener) {
      platform->focus_listener = CreateFocusListener(jni, context);
    }
    listener = platform->focus_listener;
  }

  bool granted = false;
  if (api >= 26) {
    jclass attr_builder_cls = jni->FindClass("android/media/AudioAttributes$Builder");
    jclass req_builder_cls = jni->FindClass("android/media/AudioFocusRequest$Builder");
    if (!android::ClearException(jni) && attr_builder_cls && req_builder_cls) {
      jmethodID attr_ctor = jni->GetMethodID(attr_builder_cls, "<init>", "()V");
      jmethodID set_usage =
          jni->GetMethodID(attr_builder_cls, "setUsage", "(I)Landroid/media/AudioAttributes$Builder;");
      jmethodID set_content = jni->GetMethodID(attr_builder_cls, "setContentType",
                                               "(I)Landroid/media/AudioAttributes$Builder;");
      jmethodID attr_build =
          jni->GetMethodID(attr_builder_cls, "build", "()Landroid/media/AudioAttributes;");

      jmethodID req_ctor = jni->GetMethodID(req_builder_cls, "<init>", "(I)V");
      jmethodID set_attrs =
          jni->GetMethodID(req_builder_cls, "setAudioAttributes",
                           "(Landroid/media/AudioAttributes;)Landroid/media/AudioFocusRequest$Builder;");
      jmethodID set_listener = jni->GetMethodID(
          req_builder_cls, "setOnAudioFocusChangeListener",
          "(Landroid/media/AudioManager$OnAudioFocusChangeListener;)Landroid/media/AudioFocusRequest$Builder;");
      jmethodID set_will_pause = jni->GetMethodID(
          req_builder_cls, "setWillPauseWhenDucked", "(Z)Landroid/media/AudioFocusRequest$Builder;");
      jmethodID req_build =
          jni->GetMethodID(req_builder_cls, "build", "()Landroid/media/AudioFocusRequest;");
      jmethodID request_focus =
          jni->GetMethodID(am_cls, "requestAudioFocus", "(Landroid/media/AudioFocusRequest;)I");

      if (!android::ClearException(jni) && attr_ctor && set_usage && set_content && attr_build &&
          req_ctor && set_attrs && req_build && request_focus) {
        jobject attr_builder = jni->NewObject(attr_builder_cls, attr_ctor);
        if (!android::ClearException(jni) && attr_builder) {
          jni->CallObjectMethod(attr_builder, set_usage, usage);
          jni->CallObjectMethod(attr_builder, set_content, content_type);
          jobject attrs = jni->CallObjectMethod(attr_builder, attr_build);
          jni->DeleteLocalRef(attr_builder);

          if (!android::ClearException(jni) && attrs) {
            jobject req_builder = jni->NewObject(req_builder_cls, req_ctor, focus_gain);
            if (!android::ClearException(jni) && req_builder) {
              jni->CallObjectMethod(req_builder, set_attrs, attrs);
              if (set_will_pause) {
                jni->CallObjectMethod(req_builder, set_will_pause, JNI_FALSE);
              }
              if (listener && set_listener) {
                jni->CallObjectMethod(req_builder, set_listener, listener);
              }
              jobject req = jni->CallObjectMethod(req_builder, req_build);
              jni->DeleteLocalRef(req_builder);
              if (!android::ClearException(jni) && req) {
                const jint res = jni->CallIntMethod(audio_manager, request_focus, req);
                if (!android::ClearException(jni) &&
                    (res == kAudioFocusRequestGranted || res == kAudioFocusRequestDelayed)) {
                  granted = true;
                  jobject old_req = nullptr;
                  {
                    std::lock_guard<std::mutex> lock(platform->mutex);
                    old_req = platform->focus_request;
                    platform->focus_request = jni->NewGlobalRef(req);
                  }
                  if (old_req) {
                    jni->DeleteGlobalRef(old_req);
                  }
                }
                jni->DeleteLocalRef(req);
              }
            }
            jni->DeleteLocalRef(attrs);
          }
        }
      }
    }
    if (attr_builder_cls)
      jni->DeleteLocalRef(attr_builder_cls);
    if (req_builder_cls)
      jni->DeleteLocalRef(req_builder_cls);
  } else {
    jmethodID request_focus = jni->GetMethodID(
        am_cls, "requestAudioFocus",
        "(Landroid/media/AudioManager$OnAudioFocusChangeListener;II)I");
    if (!android::ClearException(jni) && request_focus) {
      const jint res =
          jni->CallIntMethod(audio_manager, request_focus, listener, stream_type, focus_gain);
      if (!android::ClearException(jni) &&
          (res == kAudioFocusRequestGranted || res == kAudioFocusRequestDelayed)) {
        granted = true;
      }
    }
  }

  if (granted && wants_comm_mode) {
    jmethodID set_mode = jni->GetMethodID(am_cls, "setMode", "(I)V");
    if (!android::ClearException(jni) && set_mode) {
      jni->CallVoidMethod(audio_manager, set_mode, kModeInCommunication);
      if (!android::ClearException(jni)) {
        std::lock_guard<std::mutex> lock(platform->mutex);
        platform->mode_changed_to_comm = true;
      }
    }
  }

  if (granted) {
    std::lock_guard<std::mutex> lock(platform->mutex);
    platform->active = true;
    g_active_flag.store(true, std::memory_order_release);
  }

  jni->DeleteLocalRef(am_cls);
  jni->DeleteLocalRef(audio_manager);
  return granted;
}

bool AudioSession::Impl::IsActive() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->active && g_active_flag.load(std::memory_order_acquire);
}

bool AudioSession::Impl::SetSpeakerphoneOn(bool is_speakerphone_on) {
  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context)
    return false;

  JNIEnv* jni = env.get();
  jobject audio_manager = GetAudioManager(jni, context);
  if (!audio_manager)
    return false;

  const int api = GetApiLevel(jni);
  jclass am_cls = jni->GetObjectClass(audio_manager);
  if (!am_cls) {
    jni->DeleteLocalRef(audio_manager);
    return false;
  }

  bool ok = false;
  if (api >= 31) {
    if (is_speakerphone_on) {
      jmethodID get_avail =
          jni->GetMethodID(am_cls, "getAvailableCommunicationDevices", "()Ljava/util/List;");
      jmethodID set_comm = jni->GetMethodID(am_cls, "setCommunicationDevice",
                                            "(Landroid/media/AudioDeviceInfo;)Z");
      if (!android::ClearException(jni) && get_avail && set_comm) {
        jobject list = jni->CallObjectMethod(audio_manager, get_avail);
        if (!android::ClearException(jni) && list) {
          jclass list_cls = jni->GetObjectClass(list);
          jmethodID size_mid = list_cls ? jni->GetMethodID(list_cls, "size", "()I") : nullptr;
          jmethodID get_mid =
              list_cls ? jni->GetMethodID(list_cls, "get", "(I)Ljava/lang/Object;") : nullptr;
          jclass dev_cls = jni->FindClass("android/media/AudioDeviceInfo");
          jmethodID type_mid = dev_cls ? jni->GetMethodID(dev_cls, "getType", "()I") : nullptr;
          if (!android::ClearException(jni) && size_mid && get_mid && type_mid) {
            const jint count = jni->CallIntMethod(list, size_mid);
            for (jint i = 0; i < count; ++i) {
              jobject dev = jni->CallObjectMethod(list, get_mid, i);
              if (!dev)
                continue;
              const jint dev_type = jni->CallIntMethod(dev, type_mid);
              if (!android::ClearException(jni) && dev_type == kDeviceTypeBuiltinSpeaker) {
                const jboolean res = jni->CallBooleanMethod(audio_manager, set_comm, dev);
                ok = !android::ClearException(jni) && res == JNI_TRUE;
                jni->DeleteLocalRef(dev);
                break;
              }
              jni->DeleteLocalRef(dev);
            }
          }
          if (dev_cls)
            jni->DeleteLocalRef(dev_cls);
          if (list_cls)
            jni->DeleteLocalRef(list_cls);
          jni->DeleteLocalRef(list);
        }
      }
    } else {
      jmethodID clear_comm = jni->GetMethodID(am_cls, "clearCommunicationDevice", "()V");
      if (!android::ClearException(jni) && clear_comm) {
        jni->CallVoidMethod(audio_manager, clear_comm);
        ok = !android::ClearException(jni);
      }
    }
  } else {
    jmethodID set_speaker = jni->GetMethodID(am_cls, "setSpeakerphoneOn", "(Z)V");
    if (!android::ClearException(jni) && set_speaker) {
      jni->CallVoidMethod(audio_manager, set_speaker, is_speakerphone_on ? JNI_TRUE : JNI_FALSE);
      ok = !android::ClearException(jni);
    }
  }

  if (ok) {
    {
      std::lock_guard<std::mutex> lock(platform->mutex);
      platform->speakerphone_on = is_speakerphone_on;
    }
    g_speakerphone_flag.store(is_speakerphone_on, std::memory_order_release);
    const AudioRoute route = QueryRouteFromAudioManager(jni, audio_manager);
    EmitRouteChanged(AudioRouteChangeReason::Override, route);
  }

  jni->DeleteLocalRef(am_cls);
  jni->DeleteLocalRef(audio_manager);
  return ok;
}

bool AudioSession::Impl::IsSpeakerphoneOn() const {
  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    std::lock_guard<std::mutex> lock(platform->mutex);
    return platform->speakerphone_on;
  }

  JNIEnv* jni = env.get();
  jobject audio_manager = GetAudioManager(jni, context);
  if (!audio_manager) {
    std::lock_guard<std::mutex> lock(platform->mutex);
    return platform->speakerphone_on;
  }

  const int api = GetApiLevel(jni);
  jclass am_cls = jni->GetObjectClass(audio_manager);
  bool result = false;
  if (am_cls) {
    if (api >= 31) {
      jmethodID get_comm =
          jni->GetMethodID(am_cls, "getCommunicationDevice", "()Landroid/media/AudioDeviceInfo;");
      if (!android::ClearException(jni) && get_comm) {
        jobject comm_dev = jni->CallObjectMethod(audio_manager, get_comm);
        if (!android::ClearException(jni) && comm_dev) {
          jclass dev_cls = jni->GetObjectClass(comm_dev);
          jmethodID type_mid = dev_cls ? jni->GetMethodID(dev_cls, "getType", "()I") : nullptr;
          if (dev_cls)
            jni->DeleteLocalRef(dev_cls);
          if (!android::ClearException(jni) && type_mid) {
            const jint type = jni->CallIntMethod(comm_dev, type_mid);
            result = !android::ClearException(jni) && type == kDeviceTypeBuiltinSpeaker;
          }
          jni->DeleteLocalRef(comm_dev);
        }
      }
    } else {
      jmethodID is_speaker = jni->GetMethodID(am_cls, "isSpeakerphoneOn", "()Z");
      if (!android::ClearException(jni) && is_speaker) {
        const jboolean val = jni->CallBooleanMethod(audio_manager, is_speaker);
        result = !android::ClearException(jni) && val == JNI_TRUE;
      }
    }
    jni->DeleteLocalRef(am_cls);
  }
  jni->DeleteLocalRef(audio_manager);
  return result;
}

AudioRoute AudioSession::Impl::GetCurrentRoute() const {
  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context)
    return AudioRoute::Unknown;
  JNIEnv* jni = env.get();
  jobject audio_manager = GetAudioManager(jni, context);
  if (!audio_manager)
    return AudioRoute::Unknown;
  const AudioRoute route = QueryRouteFromAudioManager(jni, audio_manager);
  jni->DeleteLocalRef(audio_manager);
  return route;
}

void AudioSession::Impl::StartListening() {
  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context)
    return;

  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    if (platform->monitor_handle)
      return;
  }

  JNIEnv* jni = env.get();
  jclass helper = GetHelperClass(jni, context);
  if (!helper) {
    NATIVEAPI_LOG_WARN("AudioSession",
                       "dev.nativeapi.NativeApiAudioSession not found; route monitoring disabled");
    return;
  }
  jobject audio_manager = GetAudioManager(jni, context);
  if (!audio_manager)
    return;

  jmethodID start = jni->GetStaticMethodID(
      helper, "startRouteMonitoring",
      "(Landroid/content/Context;Landroid/media/AudioManager;)Ljava/lang/Object;");
  if (!android::ClearException(jni) && start) {
    jobject handle = jni->CallStaticObjectMethod(helper, start, context, audio_manager);
    if (!android::ClearException(jni) && handle) {
      jobject global_handle = jni->NewGlobalRef(handle);
      jni->DeleteLocalRef(handle);
      std::lock_guard<std::mutex> lock(platform->mutex);
      if (!platform->monitor_handle) {
        platform->monitor_handle = global_handle;
      } else {
        jni->DeleteGlobalRef(global_handle);
      }
    }
  }
  jni->DeleteLocalRef(audio_manager);
}

void AudioSession::Impl::StopListening() {
  jobject handle = nullptr;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    handle = platform->monitor_handle;
    platform->monitor_handle = nullptr;
  }
  if (!handle)
    return;

  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env)
    return;

  JNIEnv* jni = env.get();
  jclass helper = GetHelperClass(jni, context);
  jobject audio_manager = context ? GetAudioManager(jni, context) : nullptr;
  if (helper && context && audio_manager) {
    jmethodID stop = jni->GetStaticMethodID(
        helper, "stopRouteMonitoring",
        "(Landroid/content/Context;Landroid/media/AudioManager;Ljava/lang/Object;)V");
    if (!android::ClearException(jni) && stop) {
      jni->CallStaticVoidMethod(helper, stop, context, audio_manager, handle);
      android::ClearException(jni);
    }
  }
  if (audio_manager)
    jni->DeleteLocalRef(audio_manager);
  jni->DeleteGlobalRef(handle);
}

}  // namespace nativeapi

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiAudioSession_nativeOnAudioFocusChange(JNIEnv*,
                                                                  jclass,
                                                                  jint focus_change) {
  using namespace nativeapi;
  if (focus_change == kAudioFocusLossTransient) {
    g_was_interrupted.store(true, std::memory_order_release);
    audio_session_internal::EmitInterrupted(AudioInterruptionType::Began, false);
  } else if (focus_change == kAudioFocusLossTransientCanDuck) {
    g_was_interrupted.store(true, std::memory_order_release);
    audio_session_internal::EmitInterrupted(AudioInterruptionType::Began, false);
  } else if (focus_change == kAudioFocusGain) {
    if (g_was_interrupted.exchange(false, std::memory_order_acq_rel)) {
      audio_session_internal::EmitInterrupted(AudioInterruptionType::Ended, true);
    }
  } else if (focus_change == kAudioFocusLoss) {
    g_active_flag.store(false, std::memory_order_release);
    g_was_interrupted.store(false, std::memory_order_release);
    audio_session_internal::EmitInterrupted(AudioInterruptionType::Began, false);
    audio_session_internal::EmitInterrupted(AudioInterruptionType::Ended, false);
  }
}

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiAudioSession_nativeOnBecomingNoisy(JNIEnv*, jclass) {
  using namespace nativeapi;
  g_speakerphone_flag.store(false, std::memory_order_release);
  const AudioRoute route = AudioSession::GetInstance().GetCurrentRoute();
  audio_session_internal::EmitRouteChanged(AudioRouteChangeReason::OldDeviceUnavailable, route);
}

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiAudioSession_nativeOnAudioDevicesChanged(JNIEnv*,
                                                                     jclass,
                                                                     jboolean added) {
  using namespace nativeapi;
  const AudioRoute route = AudioSession::GetInstance().GetCurrentRoute();
  if (route != AudioRoute::BuiltInSpeaker) {
    g_speakerphone_flag.store(false, std::memory_order_release);
  }
  const AudioRouteChangeReason reason =
      added == JNI_TRUE ? AudioRouteChangeReason::NewDeviceAvailable
                        : AudioRouteChangeReason::OldDeviceUnavailable;
  audio_session_internal::EmitRouteChanged(reason, route);
}
