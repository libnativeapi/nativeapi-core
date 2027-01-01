#include <cstdint>
#include <vector>

#include "../../foundation/log.h"
#include "../../haptics_impl.h"
#include "android_runtime.h"

namespace nativeapi {
namespace {

// Android SDK constants (verified against android.os.VibrationEffect,
// android.os.VibrationAttributes, and android.view.HapticFeedbackConstants).
constexpr jint kPermissionGranted = 0;

constexpr jint kEffectClick = 0;
constexpr jint kEffectDoubleClick = 1;
constexpr jint kEffectTick = 2;
constexpr jint kEffectHeavyClick = 5;
constexpr jint kDefaultAmplitude = -1;

constexpr jint kPrimitiveQuickRise = 4;
constexpr jint kPrimitiveSlowRise = 5;
constexpr jint kPrimitiveTick = 7;

constexpr jint kUsageTouch = 18;

constexpr jint kHapticLongPress = 0;
constexpr jint kHapticClockTick = 4;
constexpr jint kHapticContextClick = 6;
constexpr jint kHapticConfirm = 16;
constexpr jint kHapticReject = 17;

struct PrimitiveStep {
  jint id;
  jfloat scale;
  jint delay_ms;
};

int ApiLevel(JNIEnv* env) {
  static int cached = 0;
  if (cached > 0) {
    return cached;
  }
  jclass cls = env->FindClass("android/os/Build$VERSION");
  if (android::ClearException(env) || !cls) {
    return 0;
  }
  jfieldID field = env->GetStaticFieldID(cls, "SDK_INT", "I");
  if (android::ClearException(env) || !field) {
    env->DeleteLocalRef(cls);
    return 0;
  }
  jint level = env->GetStaticIntField(cls, field);
  env->DeleteLocalRef(cls);
  if (android::ClearException(env)) {
    return 0;
  }
  cached = static_cast<int>(level);
  return cached;
}

bool HasVibratePermission(JNIEnv* env, jobject context) {
  if (!env || !context) {
    return false;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) {
    return false;
  }
  const char* method_name =
      ApiLevel(env) >= 23 ? "checkSelfPermission" : "checkCallingOrSelfPermission";
  jmethodID check_method = env->GetMethodID(ctx_cls, method_name, "(Ljava/lang/String;)I");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !check_method) {
    return false;
  }
  jstring perm = android::ToJavaString(env, "android.permission.VIBRATE");
  if (!perm) {
    return false;
  }
  jint result = env->CallIntMethod(context, check_method, perm);
  env->DeleteLocalRef(perm);
  if (android::ClearException(env)) {
    return false;
  }
  return result == kPermissionGranted;
}

jobject AcquireVibrator(JNIEnv* env, jobject context) {
  if (!env || !context) {
    return nullptr;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) {
    return nullptr;
  }
  jmethodID get_service =
      env->GetMethodID(ctx_cls, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !get_service) {
    return nullptr;
  }

  // Android 12+ (API 31): prefer VibratorManager.getDefaultVibrator().
  if (ApiLevel(env) >= 31) {
    jstring mgr_key = android::ToJavaString(env, "vibrator_manager");
    if (mgr_key) {
      jobject manager = env->CallObjectMethod(context, get_service, mgr_key);
      env->DeleteLocalRef(mgr_key);
      if (!android::ClearException(env) && manager) {
        jclass mgr_cls = env->GetObjectClass(manager);
        if (!android::ClearException(env) && mgr_cls) {
          jmethodID get_default =
              env->GetMethodID(mgr_cls, "getDefaultVibrator", "()Landroid/os/Vibrator;");
          env->DeleteLocalRef(mgr_cls);
          if (!android::ClearException(env) && get_default) {
            jobject vibrator = env->CallObjectMethod(manager, get_default);
            env->DeleteLocalRef(manager);
            if (!android::ClearException(env) && vibrator) {
              return vibrator;
            }
          } else {
            env->DeleteLocalRef(manager);
          }
        } else {
          env->DeleteLocalRef(manager);
        }
      }
    }
  }

  // Fallback / API < 31: Context.VIBRATOR_SERVICE.
  jstring vib_key = android::ToJavaString(env, "vibrator");
  if (!vib_key) {
    return nullptr;
  }
  jobject vibrator = env->CallObjectMethod(context, get_service, vib_key);
  env->DeleteLocalRef(vib_key);
  if (android::ClearException(env)) {
    return nullptr;
  }
  return vibrator;
}

bool HasVibratorHardware(JNIEnv* env, jobject vibrator) {
  if (!env || !vibrator) {
    return false;
  }
  jclass cls = env->GetObjectClass(vibrator);
  if (android::ClearException(env) || !cls) {
    return false;
  }
  jmethodID has_vib = env->GetMethodID(cls, "hasVibrator", "()Z");
  env->DeleteLocalRef(cls);
  if (android::ClearException(env) || !has_vib) {
    return false;
  }
  jboolean result = env->CallBooleanMethod(vibrator, has_vib);
  if (android::ClearException(env)) {
    return false;
  }
  return result == JNI_TRUE;
}

bool HasAmplitudeControl(JNIEnv* env, jobject vibrator) {
  if (!env || !vibrator || ApiLevel(env) < 26) {
    return false;
  }
  jclass cls = env->GetObjectClass(vibrator);
  if (android::ClearException(env) || !cls) {
    return false;
  }
  jmethodID method = env->GetMethodID(cls, "hasAmplitudeControl", "()Z");
  env->DeleteLocalRef(cls);
  if (android::ClearException(env) || !method) {
    return false;
  }
  jboolean result = env->CallBooleanMethod(vibrator, method);
  if (android::ClearException(env)) {
    return false;
  }
  return result == JNI_TRUE;
}

bool ArePrimitivesSupported(JNIEnv* env,
                            jobject vibrator,
                            const std::vector<PrimitiveStep>& steps) {
  if (!env || !vibrator || steps.empty() || ApiLevel(env) < 30) {
    return false;
  }
  jclass cls = env->GetObjectClass(vibrator);
  if (android::ClearException(env) || !cls) {
    return false;
  }
  jmethodID method = env->GetMethodID(cls, "areAllPrimitivesSupported", "([I)Z");
  env->DeleteLocalRef(cls);
  if (android::ClearException(env) || !method) {
    return false;
  }
  jintArray ids = env->NewIntArray(static_cast<jsize>(steps.size()));
  if (android::ClearException(env) || !ids) {
    return false;
  }
  std::vector<jint> raw_ids;
  raw_ids.reserve(steps.size());
  for (const auto& step : steps) {
    raw_ids.push_back(step.id);
  }
  env->SetIntArrayRegion(ids, 0, static_cast<jsize>(raw_ids.size()), raw_ids.data());
  if (android::ClearException(env)) {
    env->DeleteLocalRef(ids);
    return false;
  }
  jboolean supported = env->CallBooleanMethod(vibrator, method, ids);
  env->DeleteLocalRef(ids);
  if (android::ClearException(env)) {
    return false;
  }
  return supported == JNI_TRUE;
}

bool PlayVibrationEffect(JNIEnv* env, jobject vibrator, jobject effect) {
  if (!env || !vibrator || !effect) {
    return false;
  }
  jclass vib_cls = env->GetObjectClass(vibrator);
  if (android::ClearException(env) || !vib_cls) {
    return false;
  }

  // Android 13+ (API 33): pass VibrationAttributes.createForUsage(USAGE_TOUCH) so
  // system "Touch feedback" settings govern haptics rather than ringer mode.
  if (ApiLevel(env) >= 33) {
    jclass attrs_cls = env->FindClass("android/os/VibrationAttributes");
    if (!android::ClearException(env) && attrs_cls) {
      jmethodID create_for_usage = env->GetStaticMethodID(
          attrs_cls, "createForUsage", "(I)Landroid/os/VibrationAttributes;");
      if (!android::ClearException(env) && create_for_usage) {
        jobject attrs = env->CallStaticObjectMethod(attrs_cls, create_for_usage, kUsageTouch);
        if (!android::ClearException(env) && attrs) {
          jmethodID vibrate_with_attrs = env->GetMethodID(
              vib_cls, "vibrate",
              "(Landroid/os/VibrationEffect;Landroid/os/VibrationAttributes;)V");
          if (!android::ClearException(env) && vibrate_with_attrs) {
            env->CallVoidMethod(vibrator, vibrate_with_attrs, effect, attrs);
            const bool threw = android::ClearException(env);
            env->DeleteLocalRef(attrs);
            env->DeleteLocalRef(attrs_cls);
            env->DeleteLocalRef(vib_cls);
            return !threw;
          }
          env->DeleteLocalRef(attrs);
        }
      }
      env->DeleteLocalRef(attrs_cls);
    }
  }

  jmethodID vibrate_method =
      env->GetMethodID(vib_cls, "vibrate", "(Landroid/os/VibrationEffect;)V");
  env->DeleteLocalRef(vib_cls);
  if (android::ClearException(env) || !vibrate_method) {
    return false;
  }
  env->CallVoidMethod(vibrator, vibrate_method, effect);
  return !android::ClearException(env);
}

bool TryPlayComposition(JNIEnv* env, jobject vibrator, const std::vector<PrimitiveStep>& steps) {
  if (!ArePrimitivesSupported(env, vibrator, steps)) {
    return false;
  }
  jclass effect_cls = env->FindClass("android/os/VibrationEffect");
  if (android::ClearException(env) || !effect_cls) {
    return false;
  }
  jmethodID start_comp = env->GetStaticMethodID(
      effect_cls, "startComposition", "()Landroid/os/VibrationEffect$Composition;");
  if (android::ClearException(env) || !start_comp) {
    env->DeleteLocalRef(effect_cls);
    return false;
  }
  jobject comp = env->CallStaticObjectMethod(effect_cls, start_comp);
  env->DeleteLocalRef(effect_cls);
  if (android::ClearException(env) || !comp) {
    return false;
  }

  jclass comp_cls = env->GetObjectClass(comp);
  if (android::ClearException(env) || !comp_cls) {
    env->DeleteLocalRef(comp);
    return false;
  }
  jmethodID add_primitive =
      env->GetMethodID(comp_cls, "addPrimitive", "(IFI)Landroid/os/VibrationEffect$Composition;");
  jmethodID compose = env->GetMethodID(comp_cls, "compose", "()Landroid/os/VibrationEffect;");
  env->DeleteLocalRef(comp_cls);
  if (android::ClearException(env) || !add_primitive || !compose) {
    env->DeleteLocalRef(comp);
    return false;
  }

  for (const auto& step : steps) {
    jobject next = env->CallObjectMethod(comp, add_primitive, step.id, step.scale, step.delay_ms);
    if (android::ClearException(env) || !next) {
      if (next) {
        env->DeleteLocalRef(next);
      }
      env->DeleteLocalRef(comp);
      return false;
    }
    env->DeleteLocalRef(comp);
    comp = next;
  }

  jobject effect = env->CallObjectMethod(comp, compose);
  env->DeleteLocalRef(comp);
  if (android::ClearException(env) || !effect) {
    return false;
  }

  const bool played = PlayVibrationEffect(env, vibrator, effect);
  env->DeleteLocalRef(effect);
  return played;
}

bool TryPlayPredefined(JNIEnv* env, jobject vibrator, jint effect_id) {
  if (!env || !vibrator || ApiLevel(env) < 29) {
    return false;
  }
  jclass effect_cls = env->FindClass("android/os/VibrationEffect");
  if (android::ClearException(env) || !effect_cls) {
    return false;
  }
  jmethodID create_predefined =
      env->GetStaticMethodID(effect_cls, "createPredefined", "(I)Landroid/os/VibrationEffect;");
  if (android::ClearException(env) || !create_predefined) {
    env->DeleteLocalRef(effect_cls);
    return false;
  }
  jobject effect = env->CallStaticObjectMethod(effect_cls, create_predefined, effect_id);
  env->DeleteLocalRef(effect_cls);
  if (android::ClearException(env) || !effect) {
    return false;
  }
  const bool played = PlayVibrationEffect(env, vibrator, effect);
  env->DeleteLocalRef(effect);
  return played;
}

bool TryPlayOneShot(JNIEnv* env, jobject vibrator, int64_t duration_ms, double intensity) {
  if (!env || !vibrator || duration_ms <= 0) {
    return false;
  }
  if (ApiLevel(env) >= 26) {
    jclass effect_cls = env->FindClass("android/os/VibrationEffect");
    if (android::ClearException(env) || !effect_cls) {
      return false;
    }
    jmethodID create_oneshot =
        env->GetStaticMethodID(effect_cls, "createOneShot", "(JI)Landroid/os/VibrationEffect;");
    if (android::ClearException(env) || !create_oneshot) {
      env->DeleteLocalRef(effect_cls);
      return false;
    }
    const jint amplitude = HasAmplitudeControl(env, vibrator)
                               ? static_cast<jint>(haptics_internal::IntensityToAndroidAmplitude(intensity))
                               : kDefaultAmplitude;
    jobject effect = env->CallStaticObjectMethod(effect_cls, create_oneshot,
                                                 static_cast<jlong>(duration_ms), amplitude);
    env->DeleteLocalRef(effect_cls);
    if (android::ClearException(env) || !effect) {
      return false;
    }
    const bool played = PlayVibrationEffect(env, vibrator, effect);
    env->DeleteLocalRef(effect);
    return played;
  }

  // Legacy API < 26 fallback.
  jclass vib_cls = env->GetObjectClass(vibrator);
  if (android::ClearException(env) || !vib_cls) {
    return false;
  }
  jmethodID vibrate_legacy = env->GetMethodID(vib_cls, "vibrate", "(J)V");
  env->DeleteLocalRef(vib_cls);
  if (android::ClearException(env) || !vibrate_legacy) {
    return false;
  }
  env->CallVoidMethod(vibrator, vibrate_legacy, static_cast<jlong>(duration_ms));
  return !android::ClearException(env);
}

// Zero-permission fallback via activity.getWindow().getDecorView().performHapticFeedback().
bool PerformDecorViewFallback(jint feedback_constant) {
  bool performed = false;
  android::RunSync([&] {
    android::Environment scope;
    if (!scope) {
      return;
    }
    JNIEnv* env = scope.get();
    jobject activity = android::AcquireCurrentActivity(env);
    if (!activity) {
      return;
    }

    jclass act_cls = env->GetObjectClass(activity);
    if (android::ClearException(env) || !act_cls) {
      env->DeleteLocalRef(activity);
      return;
    }
    jmethodID get_window = env->GetMethodID(act_cls, "getWindow", "()Landroid/view/Window;");
    env->DeleteLocalRef(act_cls);
    if (android::ClearException(env) || !get_window) {
      env->DeleteLocalRef(activity);
      return;
    }
    jobject window = env->CallObjectMethod(activity, get_window);
    env->DeleteLocalRef(activity);
    if (android::ClearException(env) || !window) {
      return;
    }

    jclass win_cls = env->GetObjectClass(window);
    if (android::ClearException(env) || !win_cls) {
      env->DeleteLocalRef(window);
      return;
    }
    jmethodID get_decor = env->GetMethodID(win_cls, "getDecorView", "()Landroid/view/View;");
    env->DeleteLocalRef(win_cls);
    if (android::ClearException(env) || !get_decor) {
      env->DeleteLocalRef(window);
      return;
    }
    jobject decor_view = env->CallObjectMethod(window, get_decor);
    env->DeleteLocalRef(window);
    if (android::ClearException(env) || !decor_view) {
      return;
    }

    jclass view_cls = env->GetObjectClass(decor_view);
    if (android::ClearException(env) || !view_cls) {
      env->DeleteLocalRef(decor_view);
      return;
    }
    jmethodID perform_haptic = env->GetMethodID(view_cls, "performHapticFeedback", "(I)Z");
    env->DeleteLocalRef(view_cls);
    if (android::ClearException(env) || !perform_haptic) {
      env->DeleteLocalRef(decor_view);
      return;
    }
    jboolean ok = env->CallBooleanMethod(decor_view, perform_haptic, feedback_constant);
    env->DeleteLocalRef(decor_view);
    if (!android::ClearException(env)) {
      performed = (ok == JNI_TRUE);
    }
  });
  return performed;
}

}  // namespace

struct Haptics::Impl::Platform {};

Haptics::Impl::Impl() : platform_(std::make_unique<Platform>()) {}

Haptics::Impl::~Impl() = default;

bool Haptics::IsSupported() {
  if (!android::IsInitialized()) {
    return false;
  }
  jobject app_ctx = android::ApplicationContext();
  if (!app_ctx) {
    return false;
  }
  android::Environment scope;
  if (!scope) {
    return false;
  }
  JNIEnv* env = scope.get();
  jobject vibrator = AcquireVibrator(env, app_ctx);
  if (vibrator) {
    const bool has_vib = HasVibratorHardware(env, vibrator);
    env->DeleteLocalRef(vibrator);
    return has_vib;
  }
  jobject activity = android::AcquireCurrentActivity(env);
  if (activity) {
    env->DeleteLocalRef(activity);
    return true;
  }
  return false;
}

bool Haptics::IsCustomVibrationSupported() {
  if (!android::IsInitialized()) {
    return false;
  }
  jobject app_ctx = android::ApplicationContext();
  if (!app_ctx) {
    return false;
  }
  android::Environment scope;
  if (!scope) {
    return false;
  }
  JNIEnv* env = scope.get();
  if (!HasVibratePermission(env, app_ctx)) {
    return false;
  }
  jobject vibrator = AcquireVibrator(env, app_ctx);
  if (!vibrator) {
    return false;
  }
  const bool supported = HasVibratorHardware(env, vibrator);
  env->DeleteLocalRef(vibrator);
  return supported;
}

void Haptics::Impl::Prepare() {}

bool Haptics::Impl::Impact(HapticImpactStyle style) {
  if (!android::IsInitialized()) {
    return false;
  }
  jobject app_ctx = android::ApplicationContext();
  if (!app_ctx) {
    return false;
  }
  android::Environment scope;
  if (!scope) {
    return false;
  }
  JNIEnv* env = scope.get();

  if (HasVibratePermission(env, app_ctx)) {
    jobject vibrator = AcquireVibrator(env, app_ctx);
    if (vibrator) {
      bool played = false;
      if (HasVibratorHardware(env, vibrator)) {
        switch (style) {
          case HapticImpactStyle::Light:
            played = TryPlayPredefined(env, vibrator, kEffectTick) ||
                     TryPlayOneShot(env, vibrator, 10, 0.25);
            break;
          case HapticImpactStyle::Medium:
            played = TryPlayPredefined(env, vibrator, kEffectClick) ||
                     TryPlayOneShot(env, vibrator, 18, 0.55);
            break;
          case HapticImpactStyle::Heavy:
            played = TryPlayPredefined(env, vibrator, kEffectHeavyClick) ||
                     TryPlayOneShot(env, vibrator, 30, 1.0);
            break;
          case HapticImpactStyle::Soft:
            played = TryPlayComposition(env, vibrator, {{kPrimitiveSlowRise, 0.5f, 0}}) ||
                     TryPlayPredefined(env, vibrator, kEffectTick) ||
                     TryPlayOneShot(env, vibrator, 20, 0.35);
            break;
          case HapticImpactStyle::Rigid:
            played = TryPlayComposition(env, vibrator, {{kPrimitiveQuickRise, 0.85f, 0}}) ||
                     TryPlayPredefined(env, vibrator, kEffectHeavyClick) ||
                     TryPlayOneShot(env, vibrator, 12, 0.85);
            break;
        }
      }
      env->DeleteLocalRef(vibrator);
      if (played) {
        return true;
      }
    }
  }

  jint constant = kHapticContextClick;
  switch (style) {
    case HapticImpactStyle::Light:
    case HapticImpactStyle::Soft:
      constant = kHapticClockTick;
      break;
    case HapticImpactStyle::Medium:
    case HapticImpactStyle::Rigid:
      constant = kHapticContextClick;
      break;
    case HapticImpactStyle::Heavy:
      constant = kHapticLongPress;
      break;
  }
  return PerformDecorViewFallback(constant);
}

bool Haptics::Impl::Notify(HapticNotificationType type) {
  if (!android::IsInitialized()) {
    return false;
  }
  jobject app_ctx = android::ApplicationContext();
  if (!app_ctx) {
    return false;
  }
  android::Environment scope;
  if (!scope) {
    return false;
  }
  JNIEnv* env = scope.get();

  if (HasVibratePermission(env, app_ctx)) {
    jobject vibrator = AcquireVibrator(env, app_ctx);
    if (vibrator) {
      bool played = false;
      if (HasVibratorHardware(env, vibrator)) {
        switch (type) {
          case HapticNotificationType::Success:
            played = TryPlayComposition(
                         env, vibrator,
                         {{kPrimitiveTick, 0.7f, 0}, {kPrimitiveQuickRise, 0.9f, 60}}) ||
                     TryPlayPredefined(env, vibrator, kEffectDoubleClick) ||
                     TryPlayOneShot(env, vibrator, 25, 0.7);
            break;
          case HapticNotificationType::Warning:
            played = TryPlayComposition(
                         env, vibrator,
                         {{kPrimitiveSlowRise, 0.75f, 0}, {kPrimitiveTick, 0.6f, 80}}) ||
                     TryPlayPredefined(env, vibrator, kEffectDoubleClick) ||
                     TryPlayOneShot(env, vibrator, 40, 0.8);
            break;
          case HapticNotificationType::Error:
            played = TryPlayComposition(env, vibrator,
                                        {{kPrimitiveTick, 1.0f, 0},
                                         {kPrimitiveTick, 1.0f, 55},
                                         {kPrimitiveQuickRise, 1.0f, 55}}) ||
                     TryPlayPredefined(env, vibrator, kEffectHeavyClick) ||
                     TryPlayOneShot(env, vibrator, 60, 1.0);
            break;
        }
      }
      env->DeleteLocalRef(vibrator);
      if (played) {
        return true;
      }
    }
  }

  const int api = ApiLevel(env);
  jint constant = kHapticContextClick;
  switch (type) {
    case HapticNotificationType::Success:
      constant = api >= 30 ? kHapticConfirm : kHapticContextClick;
      break;
    case HapticNotificationType::Warning:
      constant = kHapticContextClick;
      break;
    case HapticNotificationType::Error:
      constant = api >= 30 ? kHapticReject : kHapticLongPress;
      break;
  }
  return PerformDecorViewFallback(constant);
}

bool Haptics::Impl::SelectionChanged() {
  if (!android::IsInitialized()) {
    return false;
  }
  jobject app_ctx = android::ApplicationContext();
  if (!app_ctx) {
    return false;
  }
  android::Environment scope;
  if (!scope) {
    return false;
  }
  JNIEnv* env = scope.get();

  if (HasVibratePermission(env, app_ctx)) {
    jobject vibrator = AcquireVibrator(env, app_ctx);
    if (vibrator) {
      bool played = false;
      if (HasVibratorHardware(env, vibrator)) {
        played = TryPlayComposition(env, vibrator, {{kPrimitiveTick, 0.5f, 0}}) ||
                 TryPlayPredefined(env, vibrator, kEffectTick) ||
                 TryPlayOneShot(env, vibrator, 8, 0.3);
      }
      env->DeleteLocalRef(vibrator);
      if (played) {
        return true;
      }
    }
  }

  return PerformDecorViewFallback(kHapticClockTick);
}

bool Haptics::Impl::Vibrate(int64_t duration_ms, double intensity) {
  if (!android::IsInitialized()) {
    return false;
  }
  jobject app_ctx = android::ApplicationContext();
  if (!app_ctx) {
    return false;
  }
  android::Environment scope;
  if (!scope) {
    return false;
  }
  JNIEnv* env = scope.get();
  if (!HasVibratePermission(env, app_ctx)) {
    return false;
  }
  jobject vibrator = AcquireVibrator(env, app_ctx);
  if (!vibrator) {
    return false;
  }
  bool played = false;
  if (HasVibratorHardware(env, vibrator)) {
    played = TryPlayOneShot(env, vibrator, duration_ms, intensity);
  }
  env->DeleteLocalRef(vibrator);
  return played;
}

void Haptics::Impl::Cancel() {
  if (!android::IsInitialized()) {
    return;
  }
  jobject app_ctx = android::ApplicationContext();
  if (!app_ctx) {
    return;
  }
  android::Environment scope;
  if (!scope) {
    return;
  }
  JNIEnv* env = scope.get();
  if (!HasVibratePermission(env, app_ctx)) {
    return;
  }
  jobject vibrator = AcquireVibrator(env, app_ctx);
  if (!vibrator) {
    return;
  }
  jclass vib_cls = env->GetObjectClass(vibrator);
  if (!android::ClearException(env) && vib_cls) {
    jmethodID cancel_method = env->GetMethodID(vib_cls, "cancel", "()V");
    env->DeleteLocalRef(vib_cls);
    if (!android::ClearException(env) && cancel_method) {
      env->CallVoidMethod(vibrator, cancel_method);
      android::ClearException(env);
    }
  }
  env->DeleteLocalRef(vibrator);
}

}  // namespace nativeapi
