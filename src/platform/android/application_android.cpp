#include "../../application.h"
#include "../shared/application_environment_posix.inl"
#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../window_manager.h"
#include "../shared/application_mobile_utils.h"
#include "android_runtime.h"

#include <android/api-level.h>
#include <jni.h>

#include <mutex>
#include <optional>
#include <string>
#include <utility>

namespace nativeapi {
namespace {

constexpr jint kUiModeNightMask = 0x30;
constexpr jint kUiModeNightNo = 0x10;
constexpr jint kUiModeNightYes = 0x20;

std::string SafeFromJavaString(JNIEnv* env, jstring value) {
  if (!env || !value) {
    return "";
  }
  try {
    return android::FromJavaString(env, value);
  } catch (...) {
    android::ClearException(env);
    return "";
  }
}

Brightness ReadBrightnessFromConfig(JNIEnv* env, jobject config) {
  if (!env || !config) {
    return Brightness::System;
  }
  jclass config_cls = env->GetObjectClass(config);
  if (android::ClearException(env) || !config_cls) {
    return Brightness::System;
  }
  jfieldID ui_mode_field = env->GetFieldID(config_cls, "uiMode", "I");
  env->DeleteLocalRef(config_cls);
  if (android::ClearException(env) || !ui_mode_field) {
    return Brightness::System;
  }
  const jint ui_mode = env->GetIntField(config, ui_mode_field);
  if (android::ClearException(env)) {
    return Brightness::System;
  }
  const jint night = ui_mode & kUiModeNightMask;
  if (night == kUiModeNightYes) {
    return Brightness::Dark;
  }
  if (night == kUiModeNightNo) {
    return Brightness::Light;
  }
  return Brightness::System;
}

std::string LocaleObjectToTag(JNIEnv* env, jobject locale_obj) {
  if (!env || !locale_obj) {
    return "";
  }
  jclass locale_cls = env->GetObjectClass(locale_obj);
  if (android::ClearException(env) || !locale_cls) {
    return "";
  }
  std::string raw;
  jmethodID to_tag = env->GetMethodID(locale_cls, "toLanguageTag", "()Ljava/lang/String;");
  if (!android::ClearException(env) && to_tag) {
    auto tag = static_cast<jstring>(env->CallObjectMethod(locale_obj, to_tag));
    if (!android::ClearException(env) && tag) {
      raw = SafeFromJavaString(env, tag);
      env->DeleteLocalRef(tag);
    }
  }
  if (raw.empty()) {
    jmethodID to_string = env->GetMethodID(locale_cls, "toString", "()Ljava/lang/String;");
    if (!android::ClearException(env) && to_string) {
      auto str = static_cast<jstring>(env->CallObjectMethod(locale_obj, to_string));
      if (!android::ClearException(env) && str) {
        raw = SafeFromJavaString(env, str);
        env->DeleteLocalRef(str);
      }
    }
  }
  env->DeleteLocalRef(locale_cls);
  return detail::NormalizeBcp47Locale(raw);
}

std::vector<std::string> ReadLocalesFromConfig(JNIEnv* env,
                                               jobject config,
                                               bool first_only = false) {
  std::vector<std::string> raw;
  if (!env || !config) {
    return raw;
  }
  jclass config_cls = env->GetObjectClass(config);
  if (android::ClearException(env) || !config_cls) {
    if (config_cls) {
      env->DeleteLocalRef(config_cls);
    }
    return raw;
  }

  if (android_get_device_api_level() >= 24) {
    jmethodID get_locales =
        env->GetMethodID(config_cls, "getLocales", "()Landroid/os/LocaleList;");
    if (!android::ClearException(env) && get_locales) {
      jobject locale_list = env->CallObjectMethod(config, get_locales);
      if (!android::ClearException(env) && locale_list) {
        jclass list_cls = env->GetObjectClass(locale_list);
        if (!android::ClearException(env) && list_cls) {
          jmethodID size_method = env->GetMethodID(list_cls, "size", "()I");
          if (!android::ClearException(env) && size_method) {
            jmethodID get_item =
                env->GetMethodID(list_cls, "get", "(I)Ljava/util/Locale;");
            if (!android::ClearException(env) && get_item) {
              const jint count = env->CallIntMethod(locale_list, size_method);
              if (!android::ClearException(env) && count > 0) {
                const jint limit = first_only ? 1 : count;
                raw.reserve(static_cast<size_t>(limit));
                for (jint i = 0; i < limit; ++i) {
                  jobject item = env->CallObjectMethod(locale_list, get_item, i);
                  if (android::ClearException(env)) {
                    if (item) {
                      env->DeleteLocalRef(item);
                    }
                    break;
                  }
                  if (item) {
                    std::string tag = LocaleObjectToTag(env, item);
                    env->DeleteLocalRef(item);
                    if (!tag.empty()) {
                      raw.push_back(std::move(tag));
                    }
                  }
                }
              }
            }
          }
        }
        if (list_cls) {
          env->DeleteLocalRef(list_cls);
        }
      }
      if (locale_list) {
        env->DeleteLocalRef(locale_list);
      }
    }
  }

  if (raw.empty()) {
    jfieldID locale_field = env->GetFieldID(config_cls, "locale", "Ljava/util/Locale;");
    if (!android::ClearException(env) && locale_field) {
      jobject locale_obj = env->GetObjectField(config, locale_field);
      if (!android::ClearException(env) && locale_obj) {
        std::string tag = LocaleObjectToTag(env, locale_obj);
        if (!tag.empty()) {
          raw.push_back(std::move(tag));
        }
      }
      if (locale_obj) {
        env->DeleteLocalRef(locale_obj);
      }
    }
  }
  env->DeleteLocalRef(config_cls);
  return raw;
}

std::string ReadLocaleFromConfig(JNIEnv* env, jobject config) {
  auto locales = ReadLocalesFromConfig(env, config, true);
  return locales.empty() ? "" : std::move(locales.front());
}

jobject AcquireContextConfig(JNIEnv* env, jobject context) {
  if (!env || !context) {
    return nullptr;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) {
    return nullptr;
  }
  jmethodID get_resources =
      env->GetMethodID(ctx_cls, "getResources", "()Landroid/content/res/Resources;");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !get_resources) {
    return nullptr;
  }
  jobject resources = env->CallObjectMethod(context, get_resources);
  if (android::ClearException(env) || !resources) {
    return nullptr;
  }
  jclass res_cls = env->GetObjectClass(resources);
  jmethodID get_config =
      res_cls ? env->GetMethodID(res_cls, "getConfiguration", "()Landroid/content/res/Configuration;")
              : nullptr;
  if (res_cls) {
    env->DeleteLocalRef(res_cls);
  }
  jobject config = nullptr;
  if (!android::ClearException(env) && get_config) {
    config = env->CallObjectMethod(resources, get_config);
    if (android::ClearException(env)) {
      config = nullptr;
    }
  }
  env->DeleteLocalRef(resources);
  return config;
}

Brightness QueryAndroidSystemBrightness() {
  android::Environment env;
  if (!env) {
    return Brightness::System;
  }
  jobject context = android::ApplicationContext();
  if (!context) {
    return Brightness::System;
  }
  if (jobject config = AcquireContextConfig(env.get(), context)) {
    const Brightness from_config = ReadBrightnessFromConfig(env.get(), config);
    env.get()->DeleteLocalRef(config);
    if (from_config != Brightness::System) {
      return from_config;
    }
  }

  // Fallback to UiModeManager.getNightMode()
  jclass ctx_cls = env.get()->GetObjectClass(context);
  jmethodID get_service =
      ctx_cls ? env.get()->GetMethodID(ctx_cls, "getSystemService",
                                       "(Ljava/lang/String;)Ljava/lang/Object;")
              : nullptr;
  if (ctx_cls) {
    env.get()->DeleteLocalRef(ctx_cls);
  }
  if (android::ClearException(env.get()) || !get_service) {
    return Brightness::System;
  }
  jstring svc_name = env.get()->NewStringUTF("uimode");
  if (android::ClearException(env.get()) || !svc_name) {
    return Brightness::System;
  }
  jobject uimode = env.get()->CallObjectMethod(context, get_service, svc_name);
  env.get()->DeleteLocalRef(svc_name);
  if (android::ClearException(env.get()) || !uimode) {
    return Brightness::System;
  }
  jclass uimode_cls = env.get()->GetObjectClass(uimode);
  jmethodID get_night =
      uimode_cls ? env.get()->GetMethodID(uimode_cls, "getNightMode", "()I") : nullptr;
  if (uimode_cls) {
    env.get()->DeleteLocalRef(uimode_cls);
  }
  Brightness result = Brightness::System;
  if (!android::ClearException(env.get()) && get_night) {
    const jint mode = env.get()->CallIntMethod(uimode, get_night);
    if (!android::ClearException(env.get())) {
      if (mode == 2) {  // MODE_NIGHT_YES
        result = Brightness::Dark;
      } else if (mode == 1) {  // MODE_NIGHT_NO
        result = Brightness::Light;
      }
    }
  }
  env.get()->DeleteLocalRef(uimode);
  return result;
}

std::string QueryAndroidSystemLocale() {
  android::Environment env;
  if (!env) {
    return "";
  }
  if (jobject context = android::ApplicationContext()) {
    if (jobject config = AcquireContextConfig(env.get(), context)) {
      std::string from_config = ReadLocaleFromConfig(env.get(), config);
      env.get()->DeleteLocalRef(config);
      if (!from_config.empty()) {
        return from_config;
      }
    }
  }

  // Fallback to java.util.Locale.getDefault()
  jclass locale_cls = env.get()->FindClass("java/util/Locale");
  if (android::ClearException(env.get()) || !locale_cls) {
    return "";
  }
  jmethodID get_default =
      env.get()->GetStaticMethodID(locale_cls, "getDefault", "()Ljava/util/Locale;");
  std::string result;
  if (!android::ClearException(env.get()) && get_default) {
    jobject def_locale = env.get()->CallStaticObjectMethod(locale_cls, get_default);
    if (!android::ClearException(env.get()) && def_locale) {
      result = LocaleObjectToTag(env.get(), def_locale);
      env.get()->DeleteLocalRef(def_locale);
    }
  }
  env.get()->DeleteLocalRef(locale_cls);
  return result;
}

std::vector<std::string> QueryAndroidPreferredLanguages() {
  std::vector<std::string> raw;
  android::Environment env;
  if (env) {
    if (jobject context = android::ApplicationContext()) {
      if (jobject config = AcquireContextConfig(env.get(), context)) {
        raw = ReadLocalesFromConfig(env.get(), config);
        env.get()->DeleteLocalRef(config);
      }
    }
  }
  auto languages = detail::NormalizePreferredLanguages(raw);
  if (!languages.empty()) {
    return languages;
  }
  return detail::NormalizePreferredLanguages({}, QueryAndroidSystemLocale());
}

bool ApplyAndroidAppBrightness(Brightness brightness) {
  auto apply_on_ui = [brightness]() -> bool {
    android::Environment env;
    if (!env) {
      return false;
    }
    jobject context = android::ApplicationContext();
    if (!context) {
      return false;
    }

    // 1. Prefer UiModeManager.setApplicationNightMode (API 31+, zero AndroidX dependency).
    if (android_get_device_api_level() >= 31) {
      jclass ctx_cls = env.get()->GetObjectClass(context);
      jmethodID get_service =
          ctx_cls ? env.get()->GetMethodID(ctx_cls, "getSystemService",
                                           "(Ljava/lang/String;)Ljava/lang/Object;")
                  : nullptr;
      if (ctx_cls) {
        env.get()->DeleteLocalRef(ctx_cls);
      }
      if (!android::ClearException(env.get()) && get_service) {
        jstring svc_name = env.get()->NewStringUTF("uimode");
        jobject uimode = svc_name ? env.get()->CallObjectMethod(context, get_service, svc_name)
                                  : nullptr;
        if (svc_name) {
          env.get()->DeleteLocalRef(svc_name);
        }
        if (!android::ClearException(env.get()) && uimode) {
          jclass uimode_cls = env.get()->GetObjectClass(uimode);
          jmethodID set_app_mode =
              uimode_cls ? env.get()->GetMethodID(uimode_cls, "setApplicationNightMode", "(I)V")
                         : nullptr;
          if (uimode_cls) {
            env.get()->DeleteLocalRef(uimode_cls);
          }
          if (!android::ClearException(env.get()) && set_app_mode) {
            // UiModeManager: MODE_NIGHT_AUTO = 0 (system), MODE_NIGHT_NO = 1, MODE_NIGHT_YES = 2
            jint mode = 0;
            if (brightness == Brightness::Light) {
              mode = 1;
            } else if (brightness == Brightness::Dark) {
              mode = 2;
            }
            env.get()->CallVoidMethod(uimode, set_app_mode, mode);
            const bool ok = !android::ClearException(env.get());
            env.get()->DeleteLocalRef(uimode);
            if (ok) {
              return true;
            }
          } else {
            env.get()->DeleteLocalRef(uimode);
          }
        }
      }
    }

    // 2. Fallback to AndroidX AppCompatDelegate.setDefaultNightMode when present in app ClassLoader.
    if (jclass appcompat =
            android::LoadAppClass(env.get(), "androidx.appcompat.app.AppCompatDelegate")) {
      jmethodID set_default = env.get()->GetStaticMethodID(appcompat, "setDefaultNightMode", "(I)V");
      if (!android::ClearException(env.get()) && set_default) {
        // MODE_NIGHT_FOLLOW_SYSTEM = -1, MODE_NIGHT_NO = 1, MODE_NIGHT_YES = 2
        jint mode = -1;
        if (brightness == Brightness::Light) {
          mode = 1;
        } else if (brightness == Brightness::Dark) {
          mode = 2;
        }
        env.get()->CallStaticVoidMethod(appcompat, set_default, mode);
        const bool ok = !android::ClearException(env.get());
        env.get()->DeleteLocalRef(appcompat);
        return ok;
      }
      env.get()->DeleteLocalRef(appcompat);
    }

    return false;
  };

  if (IsMainThread()) {
    return apply_on_ui();
  }
  bool ok = false;
  if (!android::RunSync([&] { ok = apply_on_ui(); })) {
    return false;
  }
  return ok;
}

detail::AndroidLifecyclePhaseMachine::Step ToMachineStep(android::ActivityLifecycle event) {
  using Step = detail::AndroidLifecyclePhaseMachine::Step;
  switch (event) {
    case android::ActivityLifecycle::Created:
      return Step::Created;
    case android::ActivityLifecycle::Started:
      return Step::Started;
    case android::ActivityLifecycle::Resumed:
      return Step::Resumed;
    case android::ActivityLifecycle::Paused:
      return Step::Paused;
    case android::ActivityLifecycle::Stopped:
      return Step::Stopped;
    case android::ActivityLifecycle::Destroyed:
      return Step::Destroyed;
  }
  return Step::Created;
}

}  // namespace

class Application::Impl {
 public:
  explicit Impl(Application* app) : app_(app) {
    last_brightness_ = QueryAndroidSystemBrightness();
    last_locale_ = QueryAndroidSystemLocale();
    RegisterHandlers();
  }

  ~Impl() { UnregisterHandlers(); }

  ApplicationLifecyclePhase GetPhase() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!has_lifecycle_events_ && android::IsActive()) {
      return ApplicationLifecyclePhase::Active;
    }
    return phase_machine_.CurrentPhase();
  }

 private:
  void DispatchOnMain(std::function<void()> work) {
    if (!work) {
      return;
    }
    if (IsMainThread()) {
      work();
    } else {
      (void)RunOnMainThread(std::move(work));
    }
  }

  void RegisterHandlers() {
    lifecycle_token_ = android::AddActivityLifecycleHandler(
        [this](JNIEnv*, jobject, android::ActivityLifecycle event) {
          detail::AndroidLifecyclePhaseMachine::Transition transition;
          {
            std::lock_guard<std::mutex> lock(mutex_);
            has_lifecycle_events_ = true;
            transition = phase_machine_.Apply(ToMachineStep(event));
          }
          if (!transition.emit_activated && !transition.emit_deactivated &&
              transition.phases.empty()) {
            return;
          }
          DispatchOnMain([this, transition = std::move(transition)] {
            if (transition.emit_activated) {
              app_->Emit<ApplicationActivatedEvent>();
            }
            if (transition.emit_deactivated) {
              app_->Emit<ApplicationDeactivatedEvent>();
            }
            for (const auto phase : transition.phases) {
              app_->Emit<ApplicationLifecyclePhaseChangedEvent>(phase);
            }
          });
        });

    config_token_ =
        android::AddConfigurationChangedHandler([this](JNIEnv* env, jobject new_config) {
          if (!env || !new_config) {
            return;
          }
          const Brightness current_brightness = ReadBrightnessFromConfig(env, new_config);
          std::string current_locale = ReadLocaleFromConfig(env, new_config);

          std::optional<Brightness> brightness_event;
          std::optional<std::string> locale_event;
          {
            std::lock_guard<std::mutex> lock(mutex_);
            if (current_brightness != Brightness::System &&
                current_brightness != last_brightness_) {
              last_brightness_ = current_brightness;
              brightness_event = current_brightness;
            }
            if (!current_locale.empty() && current_locale != last_locale_) {
              last_locale_ = current_locale;
              locale_event = std::move(current_locale);
            }
          }

          if (brightness_event || locale_event) {
            DispatchOnMain([this, brightness_event, locale_event = std::move(locale_event)] {
              if (brightness_event) {
                app_->Emit<ApplicationSystemBrightnessChangedEvent>(*brightness_event);
              }
              if (locale_event) {
                app_->Emit<ApplicationLocaleChangedEvent>(*locale_event);
              }
            });
          }
        });

    trim_memory_token_ = android::AddTrimMemoryHandler([this](JNIEnv*, int level) {
      auto mapped = detail::AndroidTrimMemoryToPressureLevel(level);
      if (!mapped) {
        return;
      }
      const MemoryPressureLevel pressure = *mapped;
      DispatchOnMain([this, pressure] {
        app_->Emit<ApplicationMemoryWarningEvent>(pressure);
      });
    });
  }

  void UnregisterHandlers() {
    if (lifecycle_token_ != 0) {
      android::RemoveActivityLifecycleHandler(lifecycle_token_);
      lifecycle_token_ = 0;
    }
    if (config_token_ != 0) {
      android::RemoveConfigurationChangedHandler(config_token_);
      config_token_ = 0;
    }
    if (trim_memory_token_ != 0) {
      android::RemoveTrimMemoryHandler(trim_memory_token_);
      trim_memory_token_ = 0;
    }
  }

  Application* app_;
  mutable std::mutex mutex_;
  bool has_lifecycle_events_ = false;
  detail::AndroidLifecyclePhaseMachine phase_machine_;
  Brightness last_brightness_ = Brightness::System;
  std::string last_locale_;
  uint64_t lifecycle_token_ = 0;
  uint64_t config_token_ = 0;
  uint64_t trim_memory_token_ = 0;
};

Application::Application()
    : pimpl_(std::make_unique<Impl>(this)), initialized_(true), running_(true), exit_code_(0) {}

Application::~Application() {
  ShutdownEmitter();
  InvalidateQuitRequest();
}

int Application::Run() { return 0; }
int Application::Run(std::shared_ptr<Window>) { return 0; }
void Application::Quit(int) {}
void Application::PerformQuit(int exit_code) { Quit(exit_code); }

bool Application::IsActive() const {
  return GetLifecyclePhase() == ApplicationLifecyclePhase::Active;
}

ApplicationLifecyclePhase Application::GetLifecyclePhase() const {
  return pimpl_->GetPhase();
}

bool Application::SetBrightness(Brightness brightness) {
  return ApplyAndroidAppBrightness(brightness);
}

Brightness Application::GetSystemBrightness() const {
  return QueryAndroidSystemBrightness();
}

std::string Application::GetSystemLocale() const {
  return QueryAndroidSystemLocale();
}

std::vector<std::string> Application::GetPreferredLanguages() const {
  return QueryAndroidPreferredLanguages();
}

#define NATIVEAPI_APPLICATION_CUSTOM_LIFECYCLE
#define NATIVEAPI_APPLICATION_CUSTOM_ACTIVE
#define NATIVEAPI_APPLICATION_CUSTOM_LIFECYCLE_PHASE
#define NATIVEAPI_APPLICATION_CUSTOM_BRIGHTNESS
#define NATIVEAPI_APPLICATION_CUSTOM_SYSTEM_BRIGHTNESS
#define NATIVEAPI_APPLICATION_CUSTOM_LOCALE
#include "../shared/stubs/application_noop.inl"

}  // namespace nativeapi
