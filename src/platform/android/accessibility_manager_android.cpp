#include "../../accessibility_manager.h"
#include "../../foundation/dispatcher.h"
#include "android_runtime.h"

#include <android/api-level.h>
#include <jni.h>

#include <cmath>
#include <mutex>
#include <string>

namespace nativeapi {
namespace {

bool PreferencesEqual(const AccessibilityDisplayPreferences& a,
                      const AccessibilityDisplayPreferences& b) {
  return a.increase_contrast == b.increase_contrast &&
         a.reduce_transparency == b.reduce_transparency &&
         a.reduce_motion == b.reduce_motion &&
         a.has_text_scale == b.has_text_scale &&
         std::fabs(a.text_scale - b.text_scale) < 1e-6;
}

jobject AcquireSystemService(JNIEnv* env, jobject context, const char* service_name) {
  if (!env || !context || !service_name) {
    return nullptr;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  jmethodID get_service =
      ctx_cls ? env->GetMethodID(ctx_cls, "getSystemService",
                                 "(Ljava/lang/String;)Ljava/lang/Object;")
              : nullptr;
  if (ctx_cls) {
    env->DeleteLocalRef(ctx_cls);
  }
  if (android::ClearException(env) || !get_service) {
    return nullptr;
  }
  jstring jname = env->NewStringUTF(service_name);
  if (android::ClearException(env) || !jname) {
    return nullptr;
  }
  jobject svc = env->CallObjectMethod(context, get_service, jname);
  env->DeleteLocalRef(jname);
  if (android::ClearException(env)) {
    return nullptr;
  }
  return svc;
}

bool ReadSettingsGlobalFloat(JNIEnv* env, jobject cr, const char* key, float& out_value) {
  if (!env || !cr || !key) {
    return false;
  }
  jclass cls = env->FindClass("android/provider/Settings$Global");
  if (android::ClearException(env) || !cls) {
    return false;
  }
  jmethodID get_float = env->GetStaticMethodID(
      cls, "getFloat", "(Landroid/content/ContentResolver;Ljava/lang/String;F)F");
  if (android::ClearException(env) || !get_float) {
    env->DeleteLocalRef(cls);
    return false;
  }
  jstring jkey = env->NewStringUTF(key);
  if (android::ClearException(env) || !jkey) {
    env->DeleteLocalRef(cls);
    return false;
  }
  const jfloat val = env->CallStaticFloatMethod(cls, get_float, cr, jkey, 1.0f);
  env->DeleteLocalRef(jkey);
  env->DeleteLocalRef(cls);
  if (android::ClearException(env)) {
    return false;
  }
  out_value = static_cast<float>(val);
  return true;
}

bool ReadSettingsInt(JNIEnv* env,
                     jobject cr,
                     const char* settings_cls_name,
                     const char* key,
                     int default_val,
                     int& out_value) {
  if (!env || !cr || !settings_cls_name || !key) {
    return false;
  }
  jclass cls = env->FindClass(settings_cls_name);
  if (android::ClearException(env) || !cls) {
    return false;
  }
  jmethodID get_int = env->GetStaticMethodID(
      cls, "getInt", "(Landroid/content/ContentResolver;Ljava/lang/String;I)I");
  if (android::ClearException(env) || !get_int) {
    env->DeleteLocalRef(cls);
    return false;
  }
  jstring jkey = env->NewStringUTF(key);
  if (android::ClearException(env) || !jkey) {
    env->DeleteLocalRef(cls);
    return false;
  }
  const jint val = env->CallStaticIntMethod(cls, get_int, cr, jkey, static_cast<jint>(default_val));
  env->DeleteLocalRef(jkey);
  env->DeleteLocalRef(cls);
  if (android::ClearException(env)) {
    return false;
  }
  out_value = static_cast<int>(val);
  return true;
}

AccessibilityDisplayPreferences ReadAndroidDisplayPreferences(JNIEnv* env, jobject override_config) {
  AccessibilityDisplayPreferences prefs;
  if (!env) {
    return prefs;
  }
  jobject context = android::ApplicationContext();
  if (!context) {
    return prefs;
  }

  // 1. Configuration.fontScale
  jobject config = override_config;
  bool release_config = false;
  if (!config) {
    jclass ctx_cls = env->GetObjectClass(context);
    jmethodID get_res =
        ctx_cls ? env->GetMethodID(ctx_cls, "getResources", "()Landroid/content/res/Resources;")
                : nullptr;
    if (ctx_cls) env->DeleteLocalRef(ctx_cls);
    if (!android::ClearException(env) && get_res) {
      jobject res = env->CallObjectMethod(context, get_res);
      if (!android::ClearException(env) && res) {
        jclass res_cls = env->GetObjectClass(res);
        jmethodID get_cfg =
            res_cls ? env->GetMethodID(res_cls, "getConfiguration",
                                       "()Landroid/content/res/Configuration;")
                    : nullptr;
        if (res_cls) env->DeleteLocalRef(res_cls);
        if (!android::ClearException(env) && get_cfg) {
          config = env->CallObjectMethod(res, get_cfg);
          if (!android::ClearException(env) && config) {
            release_config = true;
          } else {
            config = nullptr;
          }
        }
        env->DeleteLocalRef(res);
      }
    }
  }

  if (config) {
    jclass cfg_cls = env->GetObjectClass(config);
    jfieldID font_scale_field = cfg_cls ? env->GetFieldID(cfg_cls, "fontScale", "F") : nullptr;
    if (cfg_cls) env->DeleteLocalRef(cfg_cls);
    if (!android::ClearException(env) && font_scale_field) {
      const jfloat scale = env->GetFloatField(config, font_scale_field);
      if (!android::ClearException(env) && scale > 0.0f) {
        prefs.has_text_scale = true;
        prefs.text_scale = static_cast<double>(scale);
      }
    }
    if (release_config) {
      env->DeleteLocalRef(config);
    }
  }

  // 2. Settings.Global.ANIMATOR_DURATION_SCALE -> reduce_motion
  jclass ctx_cls = env->GetObjectClass(context);
  jmethodID get_cr =
      ctx_cls
          ? env->GetMethodID(ctx_cls, "getContentResolver", "()Landroid/content/ContentResolver;")
          : nullptr;
  if (ctx_cls) env->DeleteLocalRef(ctx_cls);
  jobject cr = (!android::ClearException(env) && get_cr) ? env->CallObjectMethod(context, get_cr)
                                                         : nullptr;
  if (android::ClearException(env)) {
    cr = nullptr;
  }

  if (cr) {
    float anim_scale = 1.0f;
    if (ReadSettingsGlobalFloat(env, cr, "animator_duration_scale", anim_scale)) {
      prefs.reduce_motion = anim_scale <= 0.0f ? AccessibilityPreferenceState::Enabled
                                               : AccessibilityPreferenceState::Disabled;
    }

    int high_text_contrast = 0;
    if (ReadSettingsInt(env, cr, "android/provider/Settings$Secure", "high_text_contrast_enabled",
                        0, high_text_contrast)) {
      prefs.increase_contrast = high_text_contrast != 0 ? AccessibilityPreferenceState::Enabled
                                                        : AccessibilityPreferenceState::Disabled;
    }

    if (android_get_device_api_level() >= 31) {
      int disable_blurs = 0;
      if (ReadSettingsInt(env, cr, "android/provider/Settings$Global", "disable_window_blurs", 0,
                          disable_blurs)) {
        prefs.reduce_transparency = disable_blurs != 0 ? AccessibilityPreferenceState::Enabled
                                                       : AccessibilityPreferenceState::Disabled;
      }
    }

    env->DeleteLocalRef(cr);
  }

  // 3. API 34+ UiModeManager.getContrast() refines increase_contrast
  if (android_get_device_api_level() >= 34 &&
      prefs.increase_contrast != AccessibilityPreferenceState::Enabled) {
    if (jobject uimode = AcquireSystemService(env, context, "uimode")) {
      jclass uimode_cls = env->GetObjectClass(uimode);
      jmethodID get_contrast =
          uimode_cls ? env->GetMethodID(uimode_cls, "getContrast", "()F") : nullptr;
      if (uimode_cls) env->DeleteLocalRef(uimode_cls);
      if (!android::ClearException(env) && get_contrast) {
        const jfloat contrast = env->CallFloatMethod(uimode, get_contrast);
        if (!android::ClearException(env)) {
          prefs.increase_contrast = contrast >= 0.5f ? AccessibilityPreferenceState::Enabled
                                                     : AccessibilityPreferenceState::Disabled;
        }
      }
      env->DeleteLocalRef(uimode);
    }
  }

  return prefs;
}

AccessibilityDisplayPreferences ReadAndroidDisplayPreferences() {
  android::Environment env;
  if (!env) {
    return AccessibilityDisplayPreferences{};
  }
  return ReadAndroidDisplayPreferences(env.get(), nullptr);
}

}  // namespace

class AccessibilityManager::Impl {
 public:
  explicit Impl(AccessibilityManager* owner) : owner_(owner) {}

  ~Impl() { Stop(); }

  void Start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (listening_) {
      return;
    }
    listening_ = true;
    last_snapshot_ = ReadAndroidDisplayPreferences();

    config_token_ =
        android::AddConfigurationChangedHandler([this](JNIEnv* env, jobject new_config) {
          HandleChange(ReadAndroidDisplayPreferences(env, new_config));
        });
    lifecycle_token_ = android::AddActivityLifecycleHandler(
        [this](JNIEnv* env, jobject, android::ActivityLifecycle event) {
          if (event == android::ActivityLifecycle::Resumed) {
            HandleChange(ReadAndroidDisplayPreferences(env, nullptr));
          }
        });
  }

  void Stop() {
    uint64_t cfg_token = 0;
    uint64_t lc_token = 0;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!listening_) {
        return;
      }
      listening_ = false;
      cfg_token = config_token_;
      lc_token = lifecycle_token_;
      config_token_ = 0;
      lifecycle_token_ = 0;
    }
    if (cfg_token != 0) {
      android::RemoveConfigurationChangedHandler(cfg_token);
    }
    if (lc_token != 0) {
      android::RemoveActivityLifecycleHandler(lc_token);
    }
  }

 private:
  void HandleChange(const AccessibilityDisplayPreferences& current) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!listening_ || PreferencesEqual(current, last_snapshot_)) {
        return;
      }
      last_snapshot_ = current;
    }
    if (IsMainThread()) {
      owner_->Emit<AccessibilityDisplayPreferencesChangedEvent>(current);
    } else {
      owner_->EmitAsync<AccessibilityDisplayPreferencesChangedEvent>(current);
    }
  }

  AccessibilityManager* owner_;
  std::mutex mutex_;
  bool listening_ = false;
  AccessibilityDisplayPreferences last_snapshot_;
  uint64_t config_token_ = 0;
  uint64_t lifecycle_token_ = 0;
};

AccessibilityManager::AccessibilityManager()
    : pimpl_(std::make_unique<Impl>(this)), enabled_(false) {}

AccessibilityManager::~AccessibilityManager() {
  ShutdownEmitter();
}

void AccessibilityManager::Enable() {
  // Android apps cannot programmatically enable system accessibility services.
}

bool AccessibilityManager::IsEnabled() {
  android::Environment env;
  if (!env) {
    return false;
  }
  jobject context = android::ApplicationContext();
  if (!context) {
    return false;
  }
  jobject am = AcquireSystemService(env.get(), context, "accessibility");
  if (!am) {
    return false;
  }
  jclass am_cls = env.get()->GetObjectClass(am);
  jmethodID is_touch =
      am_cls ? env.get()->GetMethodID(am_cls, "isTouchExplorationEnabled", "()Z") : nullptr;
  if (am_cls) {
    env.get()->DeleteLocalRef(am_cls);
  }
  bool enabled = false;
  if (!android::ClearException(env.get()) && is_touch) {
    const jboolean val = env.get()->CallBooleanMethod(am, is_touch);
    if (!android::ClearException(env.get())) {
      enabled = (val == JNI_TRUE);
    }
  }
  env.get()->DeleteLocalRef(am);
  return enabled;
}

bool AccessibilityManager::IsDisplayPreferencesSupported() {
  return true;
}

bool AccessibilityManager::OpenPermissionSettings() {
  return false;
}

AccessibilityDisplayPreferences AccessibilityManager::GetDisplayPreferences() const {
  return ReadAndroidDisplayPreferences();
}

void AccessibilityManager::StartEventListening() {
  pimpl_->Start();
}

void AccessibilityManager::StopEventListening() {
  pimpl_->Stop();
}

bool AccessibilityManager::IsAnnouncementSupported() {
  return true;
}

bool AccessibilityManager::Announce(const std::string& message,
                                    AccessibilityAnnouncementPriority /*priority*/) {
  if (message.empty() || !android::IsInitialized()) {
    return false;
  }

  auto dispatch_announcement = [message]() -> bool {
    android::Environment env;
    if (!env) {
      return false;
    }
    jobject context = android::ApplicationContext();
    if (!context) {
      return false;
    }

    jstring jmsg = android::ToJavaString(env.get(), message);
    if (!jmsg) {
      return false;
    }

    // 1. Prefer View.announceForAccessibility on the current Activity's decorView.
    bool dispatched = false;
    if (jobject activity = android::AcquireCurrentActivity(env.get())) {
      jclass act_cls = env.get()->GetObjectClass(activity);
      jmethodID get_window =
          act_cls ? env.get()->GetMethodID(act_cls, "getWindow", "()Landroid/view/Window;")
                  : nullptr;
      if (act_cls) env.get()->DeleteLocalRef(act_cls);
      if (!android::ClearException(env.get()) && get_window) {
        jobject window = env.get()->CallObjectMethod(activity, get_window);
        if (!android::ClearException(env.get()) && window) {
          jclass win_cls = env.get()->GetObjectClass(window);
          jmethodID get_decor =
              win_cls ? env.get()->GetMethodID(win_cls, "getDecorView", "()Landroid/view/View;")
                      : nullptr;
          if (win_cls) env.get()->DeleteLocalRef(win_cls);
          if (!android::ClearException(env.get()) && get_decor) {
            jobject decor = env.get()->CallObjectMethod(window, get_decor);
            if (!android::ClearException(env.get()) && decor) {
              jclass view_cls = env.get()->GetObjectClass(decor);
              jmethodID announce_m =
                  view_cls ? env.get()->GetMethodID(view_cls, "announceForAccessibility",
                                                    "(Ljava/lang/CharSequence;)V")
                           : nullptr;
              if (view_cls) env.get()->DeleteLocalRef(view_cls);
              if (!android::ClearException(env.get()) && announce_m) {
                env.get()->CallVoidMethod(decor, announce_m, jmsg);
                dispatched = !android::ClearException(env.get());
              }
              env.get()->DeleteLocalRef(decor);
            }
          }
          env.get()->DeleteLocalRef(window);
        }
      }
      env.get()->DeleteLocalRef(activity);
    }

    // 2. Fallback to AccessibilityManager.sendAccessibilityEvent(TYPE_ANNOUNCEMENT)
    if (!dispatched) {
      if (jobject am = AcquireSystemService(env.get(), context, "accessibility")) {
        jclass am_cls = env.get()->GetObjectClass(am);
        jmethodID is_enabled_m =
            am_cls ? env.get()->GetMethodID(am_cls, "isEnabled", "()Z") : nullptr;
        jmethodID send_event_m =
            am_cls ? env.get()->GetMethodID(
                         am_cls, "sendAccessibilityEvent",
                         "(Landroid/view/accessibility/AccessibilityEvent;)V")
                   : nullptr;
        if (am_cls) env.get()->DeleteLocalRef(am_cls);

        if (!android::ClearException(env.get()) && is_enabled_m && send_event_m) {
          const jboolean am_enabled = env.get()->CallBooleanMethod(am, is_enabled_m);
          if (!android::ClearException(env.get())) {
            if (am_enabled == JNI_FALSE) {
              // No assistive technology active: silently accept like macOS/Windows.
              dispatched = true;
            } else {
              jclass ev_cls = env.get()->FindClass("android/view/accessibility/AccessibilityEvent");
              jmethodID obtain_m =
                  ev_cls ? env.get()->GetStaticMethodID(
                               ev_cls, "obtain",
                               "(I)Landroid/view/accessibility/AccessibilityEvent;")
                         : nullptr;
              if (!android::ClearException(env.get()) && ev_cls && obtain_m) {
                constexpr jint kTypeAnnouncement = 16384;  // TYPE_ANNOUNCEMENT (0x4000)
                jobject ev = env.get()->CallStaticObjectMethod(ev_cls, obtain_m, kTypeAnnouncement);
                if (!android::ClearException(env.get()) && ev) {
                  jmethodID get_text =
                      env.get()->GetMethodID(ev_cls, "getText", "()Ljava/util/List;");
                  if (!android::ClearException(env.get()) && get_text) {
                    jobject text_list = env.get()->CallObjectMethod(ev, get_text);
                    if (!android::ClearException(env.get()) && text_list) {
                      jclass list_cls = env.get()->GetObjectClass(text_list);
                      jmethodID add_m =
                          list_cls ? env.get()->GetMethodID(list_cls, "add", "(Ljava/lang/Object;)Z")
                                   : nullptr;
                      if (list_cls) env.get()->DeleteLocalRef(list_cls);
                      if (!android::ClearException(env.get()) && add_m) {
                        env.get()->CallBooleanMethod(text_list, add_m, jmsg);
                        android::ClearException(env.get());
                      }
                      env.get()->DeleteLocalRef(text_list);
                    }
                  }
                  env.get()->CallVoidMethod(am, send_event_m, ev);
                  dispatched = !android::ClearException(env.get());
                  env.get()->DeleteLocalRef(ev);
                }
              }
              if (ev_cls) env.get()->DeleteLocalRef(ev_cls);
            }
          }
        }
        env.get()->DeleteLocalRef(am);
      }
    }

    env.get()->DeleteLocalRef(jmsg);
    return dispatched;
  };

  if (IsMainThread()) {
    return dispatch_announcement();
  }
  return android::Post([dispatch_announcement] { (void)dispatch_announcement(); });
}

}  // namespace nativeapi
