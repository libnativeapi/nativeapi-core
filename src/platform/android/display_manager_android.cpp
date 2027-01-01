#include "../../display_manager.h"
#include "../../foundation/dispatcher.h"
#include "android_runtime.h"

#include <jni.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace nativeapi {
namespace {

constexpr int kDefaultDisplayId = 0;
constexpr int kDisplayEventAdded = 0;
constexpr int kDisplayEventRemoved = 1;
constexpr int kDisplayEventChanged = 2;

void* EncodeDisplayToken(int display_id) {
  return reinterpret_cast<void*>(static_cast<uintptr_t>(display_id) + 1);
}

std::string DisplayKey(int display_id) {
  return "android_display_" + std::to_string(display_id);
}

struct AndroidDisplayListenerState {
  std::mutex mutex;
  uint64_t display_token = 0;
  uint64_t config_token = 0;
  bool listening = false;
};

AndroidDisplayListenerState& ListenerState() {
  static AndroidDisplayListenerState state;
  return state;
}

void RegisterNativeHostDisplayListener(bool enable) {
  android::Environment env;
  if (!env) {
    return;
  }
  jobject context = android::ApplicationContext();
  if (!context) {
    return;
  }
  jclass host_cls = android::AcquireHostClass(env.get());
  if (!host_cls) {
    return;
  }
  if (enable) {
    jmethodID method =
        env.get()->GetStaticMethodID(host_cls, "registerDisplayListener", "(Landroid/content/Context;)Z");
    if (!android::ClearException(env.get()) && method) {
      env.get()->CallStaticBooleanMethod(host_cls, method, context);
      android::ClearException(env.get());
    }
  } else {
    jmethodID method = env.get()->GetStaticMethodID(host_cls, "unregisterDisplayListener",
                                                    "(Landroid/content/Context;)V");
    if (!android::ClearException(env.get()) && method) {
      env.get()->CallStaticVoidMethod(host_cls, method, context);
      android::ClearException(env.get());
    }
  }
  env.get()->DeleteLocalRef(host_cls);
}

}  // namespace

DisplayManager::DisplayManager() = default;

DisplayManager::~DisplayManager() {
  ShutdownEmitter();
  StopEventListening();
}

bool DisplayManager::EnumerateNativeDisplays(std::vector<NativeDisplayInfo>& natives) {
  natives.clear();
  android::Environment env;
  if (!env) {
    return false;
  }
  jobject context = android::ApplicationContext();
  if (!context) {
    return false;
  }

  jclass ctx_cls = env.get()->GetObjectClass(context);
  jmethodID get_service =
      ctx_cls ? env.get()->GetMethodID(ctx_cls, "getSystemService",
                                       "(Ljava/lang/String;)Ljava/lang/Object;")
              : nullptr;
  if (ctx_cls) {
    env.get()->DeleteLocalRef(ctx_cls);
  }
  if (android::ClearException(env.get()) || !get_service) {
    return false;
  }

  jstring svc_name = env.get()->NewStringUTF("display");
  jobject dm = svc_name ? env.get()->CallObjectMethod(context, get_service, svc_name) : nullptr;
  if (svc_name) {
    env.get()->DeleteLocalRef(svc_name);
  }
  if (android::ClearException(env.get()) || !dm) {
    return false;
  }

  jclass dm_cls = env.get()->GetObjectClass(dm);
  jmethodID get_displays =
      dm_cls ? env.get()->GetMethodID(dm_cls, "getDisplays", "()[Landroid/view/Display;")
             : nullptr;
  if (dm_cls) {
    env.get()->DeleteLocalRef(dm_cls);
  }
  if (android::ClearException(env.get()) || !get_displays) {
    env.get()->DeleteLocalRef(dm);
    return false;
  }

  auto arr = static_cast<jobjectArray>(env.get()->CallObjectMethod(dm, get_displays));
  env.get()->DeleteLocalRef(dm);
  if (android::ClearException(env.get()) || !arr) {
    return false;
  }

  const jsize count = env.get()->GetArrayLength(arr);
  if (android::ClearException(env.get())) {
    env.get()->DeleteLocalRef(arr);
    return false;
  }

  jclass display_cls = env.get()->FindClass("android/view/Display");
  jmethodID get_id =
      display_cls ? env.get()->GetMethodID(display_cls, "getDisplayId", "()I") : nullptr;
  if (display_cls) {
    env.get()->DeleteLocalRef(display_cls);
  }
  if (android::ClearException(env.get()) || !get_id) {
    env.get()->DeleteLocalRef(arr);
    return false;
  }

  for (jsize i = 0; i < count; ++i) {
    jobject display = env.get()->GetObjectArrayElement(arr, i);
    if (android::ClearException(env.get()) || !display) {
      continue;
    }
    const jint display_id = env.get()->CallIntMethod(display, get_id);
    env.get()->DeleteLocalRef(display);
    if (android::ClearException(env.get())) {
      continue;
    }
    const int id = static_cast<int>(display_id);
    natives.push_back({DisplayKey(id), EncodeDisplayToken(id), id == kDefaultDisplayId});
  }

  env.get()->DeleteLocalRef(arr);
  return true;
}

Point DisplayManager::GetCursorPosition() {
  return Point{0.0, 0.0};
}

void DisplayManager::StartEventListening() {
  auto& state = ListenerState();
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.listening) {
      return;
    }
    state.listening = true;
  }

  // Prime cache so Added/Removed diffs are accurate.
  GetAll();

  auto on_display_event = CreateGuardedCallback<int, int>(
      std::function<void(int, int)>([this](int event_type, int display_id) {
        if (event_type == kDisplayEventAdded || event_type == kDisplayEventRemoved) {
          HandleDisplaysChanged();
          return;
        }
        if (event_type == kDisplayEventChanged) {
          std::vector<NativeDisplayInfo> natives;
          if (!EnumerateNativeDisplays(natives)) {
            return;
          }
          auto displays = Reconcile(natives, nullptr, nullptr);
          const std::string key = DisplayKey(display_id);
          for (size_t i = 0; i < natives.size(); ++i) {
            if (natives[i].key == key) {
              Emit<DisplayChangedEvent>(displays[i]);
              break;
            }
          }
        }
      }));

  auto on_config_changed = CreateGuardedCallback<>(std::function<void()>([this]() {
    if (auto primary = GetPrimary()) {
      Emit<DisplayChangedEvent>(primary);
    }
  }));

  const uint64_t display_token =
      android::AddDisplayEventHandler([on_display_event](JNIEnv*, int event_type, int display_id) {
        if (IsMainThread()) {
          on_display_event(event_type, display_id);
        } else {
          (void)RunOnMainThread([on_display_event, event_type, display_id] {
            on_display_event(event_type, display_id);
          });
        }
      });

  const uint64_t config_token =
      android::AddConfigurationChangedHandler([on_config_changed](JNIEnv*, jobject) {
        if (IsMainThread()) {
          on_config_changed();
        } else {
          (void)RunOnMainThread([on_config_changed] { on_config_changed(); });
        }
      });

  {
    std::lock_guard<std::mutex> lock(state.mutex);
    state.display_token = display_token;
    state.config_token = config_token;
  }

  RegisterNativeHostDisplayListener(true);
}

void DisplayManager::StopEventListening() {
  auto& state = ListenerState();
  uint64_t display_token = 0;
  uint64_t config_token = 0;
  {
    std::lock_guard<std::mutex> lock(state.mutex);
    if (!state.listening) {
      return;
    }
    state.listening = false;
    display_token = state.display_token;
    config_token = state.config_token;
    state.display_token = 0;
    state.config_token = 0;
  }

  if (display_token != 0) {
    android::RemoveDisplayEventHandler(display_token);
  }
  if (config_token != 0) {
    android::RemoveConfigurationChangedHandler(config_token);
  }
  RegisterNativeHostDisplayListener(false);
}

}  // namespace nativeapi
