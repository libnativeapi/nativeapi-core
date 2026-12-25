#include <sensors/vibrator.h>

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstring>

#include "../../foundation/log.h"
#include "../../haptics_impl.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace nativeapi {
namespace {

napi_value NoopVibratorCallback(napi_env env, napi_callback_info) {
  napi_value undefined = nullptr;
  napi_get_undefined(env, &undefined);
  return undefined;
}

bool SetStringProperty(napi_env env, napi_value obj, const char* key, const char* val) {
  napi_value str = nullptr;
  if (napi_create_string_utf8(env, val, std::strlen(val), &str) != napi_ok) {
    return false;
  }
  return napi_set_named_property(env, obj, key, str) == napi_ok;
}

bool SetIntProperty(napi_env env, napi_value obj, const char* key, int32_t val) {
  napi_value num = nullptr;
  if (napi_create_int32(env, val, &num) != napi_ok) {
    return false;
  }
  return napi_set_named_property(env, obj, key, num) == napi_ok;
}

bool PlayDurationNdk(int64_t duration_ms) {
  if (duration_ms <= 0) {
    return false;
  }
  const int32_t clamped_ms =
      static_cast<int32_t>(std::min<int64_t>(duration_ms, static_cast<int64_t>(INT32_MAX)));
  Vibrator_Attribute attr{};
  attr.usage = VIBRATOR_USAGE_TOUCH;
  const int32_t ret = OH_Vibrator_PlayVibration(clamped_ms, attr);
  if (ret != 0) {
    NATIVEAPI_LOG_WARN("Haptics", "OH_Vibrator_PlayVibration failed, code=" << ret);
    return false;
  }
  return true;
}

// Triggers an OpenHarmony system preset haptic effect via @ohos.vibrator when the
// ArkTS UI environment is initialized. Returns false if unavailable, unsupported,
// or rejected (e.g., missing ohos.permission.VIBRATE).
bool TryPlayPresetViaNapi(const char* effect_id, int32_t intensity) {
  if (!effect_id || !ohos::IsInitialized()) {
    return false;
  }
  bool submitted = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value mod = nullptr;
    if (!ohos::js::Module(env, "@ohos.vibrator", mod)) {
      return;
    }

    // Check effect support synchronously when API 12+ isSupportEffectSync is present.
    napi_value effect_id_js = nullptr;
    if (napi_create_string_utf8(env, effect_id, std::strlen(effect_id), &effect_id_js) != napi_ok) {
      ohos::js::ClearException(env);
      return;
    }
    napi_value support_fn = nullptr;
    if (ohos::js::Property(env, mod, "isSupportEffectSync", support_fn)) {
      napi_valuetype fn_type = napi_undefined;
      if (napi_typeof(env, support_fn, &fn_type) == napi_ok && fn_type == napi_function) {
        napi_value supported_val = nullptr;
        if (ohos::js::Call(env, mod, "isSupportEffectSync", {effect_id_js}, supported_val)) {
          bool is_supported = false;
          if (napi_get_value_bool(env, supported_val, &is_supported) == napi_ok && !is_supported) {
            return;
          }
        }
      }
    }

    napi_value effect = nullptr;
    napi_value attribute = nullptr;
    napi_value callback = nullptr;
    if (napi_create_object(env, &effect) != napi_ok ||
        napi_create_object(env, &attribute) != napi_ok ||
        napi_create_function(env, "noop", NAPI_AUTO_LENGTH, NoopVibratorCallback, nullptr,
                             &callback) != napi_ok) {
      ohos::js::ClearException(env);
      return;
    }

    if (!SetStringProperty(env, effect, "type", "preset") ||
        !SetStringProperty(env, effect, "effectId", effect_id) ||
        !SetIntProperty(env, effect, "count", 1) ||
        !SetIntProperty(env, effect, "intensity", std::clamp(intensity, 1, 100)) ||
        !SetIntProperty(env, attribute, "id", 0) ||
        !SetStringProperty(env, attribute, "usage", "touch")) {
      ohos::js::ClearException(env);
      return;
    }

    napi_value result = nullptr;
    submitted = ohos::js::Call(env, mod, "startVibration", {effect, attribute, callback}, result);
  });
  return submitted;
}

bool HasVibratorMotor() {
  if (!ohos::IsInitialized()) {
    return true;
  }
  bool checked = false;
  bool has_motor = true;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value mod = nullptr;
    if (!ohos::js::Module(env, "@ohos.vibrator", mod)) {
      return;
    }
    napi_value info_fn = nullptr;
    if (!ohos::js::Property(env, mod, "getVibratorInfoSync", info_fn)) {
      return;
    }
    napi_valuetype fn_type = napi_undefined;
    if (napi_typeof(env, info_fn, &fn_type) != napi_ok || fn_type != napi_function) {
      return;
    }
    napi_value list = nullptr;
    if (!ohos::js::Call(env, mod, "getVibratorInfoSync", {}, list)) {
      return;
    }
    bool is_array = false;
    if (napi_is_array(env, list, &is_array) == napi_ok && is_array) {
      uint32_t length = 0;
      if (napi_get_array_length(env, list, &length) == napi_ok) {
        checked = true;
        has_motor = (length > 0);
      }
    }
  });
  return checked ? has_motor : true;
}

}  // namespace

struct Haptics::Impl::Platform {};

Haptics::Impl::Impl() : platform_(std::make_unique<Platform>()) {}

Haptics::Impl::~Impl() = default;

bool Haptics::IsSupported() {
  return HasVibratorMotor();
}

bool Haptics::IsCustomVibrationSupported() {
  return HasVibratorMotor();
}

void Haptics::Impl::Prepare() {}

bool Haptics::Impl::Impact(HapticImpactStyle style) {
  const char* effect_id = "haptic.effect.hard";
  int32_t intensity = 80;
  int64_t fallback_ms = 20;
  switch (style) {
    case HapticImpactStyle::Light:
      effect_id = "haptic.effect.soft";
      intensity = 50;
      fallback_ms = 12;
      break;
    case HapticImpactStyle::Medium:
      effect_id = "haptic.effect.hard";
      intensity = 80;
      fallback_ms = 20;
      break;
    case HapticImpactStyle::Heavy:
      effect_id = "haptic.effect.sharp";
      intensity = 100;
      fallback_ms = 30;
      break;
    case HapticImpactStyle::Soft:
      effect_id = "haptic.effect.soft";
      intensity = 40;
      fallback_ms = 16;
      break;
    case HapticImpactStyle::Rigid:
      effect_id = "haptic.effect.sharp";
      intensity = 90;
      fallback_ms = 15;
      break;
  }
  return TryPlayPresetViaNapi(effect_id, intensity) || PlayDurationNdk(fallback_ms);
}

bool Haptics::Impl::Notify(HapticNotificationType type) {
  const char* effect_id = "haptic.notice.success";
  int64_t fallback_ms = 25;
  switch (type) {
    case HapticNotificationType::Success:
      effect_id = "haptic.notice.success";
      fallback_ms = 25;
      break;
    case HapticNotificationType::Warning:
      effect_id = "haptic.notice.warning";
      fallback_ms = 40;
      break;
    case HapticNotificationType::Error:
      effect_id = "haptic.notice.fail";
      fallback_ms = 60;
      break;
  }
  return TryPlayPresetViaNapi(effect_id, 100) || PlayDurationNdk(fallback_ms);
}

bool Haptics::Impl::SelectionChanged() {
  return TryPlayPresetViaNapi("haptic.clock.timer", 60) || PlayDurationNdk(8);
}

bool Haptics::Impl::Vibrate(int64_t duration_ms, double) {
  return PlayDurationNdk(duration_ms);
}

void Haptics::Impl::Cancel() {
  const int32_t ret = OH_Vibrator_Cancel();
  if (ret != 0) {
    NATIVEAPI_LOG_WARN("Haptics", "OH_Vibrator_Cancel failed, code=" << ret);
  }
}

}  // namespace nativeapi
