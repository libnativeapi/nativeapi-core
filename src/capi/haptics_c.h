// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"

#if _WIN32
#define FFI_PLUGIN_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#define FFI_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define FFI_PLUGIN_EXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  NATIVE_HAPTIC_IMPACT_STYLE_MEDIUM = 0,
  NATIVE_HAPTIC_IMPACT_STYLE_LIGHT = 1,
  NATIVE_HAPTIC_IMPACT_STYLE_HEAVY = 2,
  NATIVE_HAPTIC_IMPACT_STYLE_SOFT = 3,
  NATIVE_HAPTIC_IMPACT_STYLE_RIGID = 4,
} native_haptic_impact_style_t;

typedef enum {
  NATIVE_HAPTIC_NOTIFICATION_TYPE_SUCCESS = 0,
  NATIVE_HAPTIC_NOTIFICATION_TYPE_WARNING = 1,
  NATIVE_HAPTIC_NOTIFICATION_TYPE_ERROR = 2,
} native_haptic_notification_type_t;

FFI_PLUGIN_EXPORT
bool native_haptics_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_haptics_is_custom_vibration_supported(void);

FFI_PLUGIN_EXPORT
void native_haptics_prepare(void);

FFI_PLUGIN_EXPORT
bool native_haptics_impact(native_haptic_impact_style_t style);

FFI_PLUGIN_EXPORT
bool native_haptics_notify(native_haptic_notification_type_t type);

FFI_PLUGIN_EXPORT
bool native_haptics_selection_changed(void);

FFI_PLUGIN_EXPORT
bool native_haptics_vibrate(long long duration_ms, double intensity);

FFI_PLUGIN_EXPORT
void native_haptics_cancel(void);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../haptics.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_haptic_impact_style_t to_c_haptic_impact_style(nativeapi::HapticImpactStyle value);
inline nativeapi::HapticImpactStyle to_cpp_haptic_impact_style(native_haptic_impact_style_t value);
inline native_haptic_notification_type_t to_c_haptic_notification_type(nativeapi::HapticNotificationType value);
inline nativeapi::HapticNotificationType to_cpp_haptic_notification_type(native_haptic_notification_type_t value);

inline native_haptic_impact_style_t to_c_haptic_impact_style(nativeapi::HapticImpactStyle value) {
  switch (value) {
    case nativeapi::HapticImpactStyle::Medium:
      return NATIVE_HAPTIC_IMPACT_STYLE_MEDIUM;
    case nativeapi::HapticImpactStyle::Light:
      return NATIVE_HAPTIC_IMPACT_STYLE_LIGHT;
    case nativeapi::HapticImpactStyle::Heavy:
      return NATIVE_HAPTIC_IMPACT_STYLE_HEAVY;
    case nativeapi::HapticImpactStyle::Soft:
      return NATIVE_HAPTIC_IMPACT_STYLE_SOFT;
    case nativeapi::HapticImpactStyle::Rigid:
      return NATIVE_HAPTIC_IMPACT_STYLE_RIGID;
    default:
      return NATIVE_HAPTIC_IMPACT_STYLE_MEDIUM;
  }
}

inline nativeapi::HapticImpactStyle to_cpp_haptic_impact_style(native_haptic_impact_style_t value) {
  switch (value) {
    case NATIVE_HAPTIC_IMPACT_STYLE_MEDIUM:
      return nativeapi::HapticImpactStyle::Medium;
    case NATIVE_HAPTIC_IMPACT_STYLE_LIGHT:
      return nativeapi::HapticImpactStyle::Light;
    case NATIVE_HAPTIC_IMPACT_STYLE_HEAVY:
      return nativeapi::HapticImpactStyle::Heavy;
    case NATIVE_HAPTIC_IMPACT_STYLE_SOFT:
      return nativeapi::HapticImpactStyle::Soft;
    case NATIVE_HAPTIC_IMPACT_STYLE_RIGID:
      return nativeapi::HapticImpactStyle::Rigid;
    default:
      return static_cast<nativeapi::HapticImpactStyle>(value);
  }
}

inline native_haptic_notification_type_t to_c_haptic_notification_type(nativeapi::HapticNotificationType value) {
  switch (value) {
    case nativeapi::HapticNotificationType::Success:
      return NATIVE_HAPTIC_NOTIFICATION_TYPE_SUCCESS;
    case nativeapi::HapticNotificationType::Warning:
      return NATIVE_HAPTIC_NOTIFICATION_TYPE_WARNING;
    case nativeapi::HapticNotificationType::Error:
      return NATIVE_HAPTIC_NOTIFICATION_TYPE_ERROR;
    default:
      return NATIVE_HAPTIC_NOTIFICATION_TYPE_SUCCESS;
  }
}

inline nativeapi::HapticNotificationType to_cpp_haptic_notification_type(native_haptic_notification_type_t value) {
  switch (value) {
    case NATIVE_HAPTIC_NOTIFICATION_TYPE_SUCCESS:
      return nativeapi::HapticNotificationType::Success;
    case NATIVE_HAPTIC_NOTIFICATION_TYPE_WARNING:
      return nativeapi::HapticNotificationType::Warning;
    case NATIVE_HAPTIC_NOTIFICATION_TYPE_ERROR:
      return nativeapi::HapticNotificationType::Error;
    default:
      return static_cast<nativeapi::HapticNotificationType>(value);
  }
}

#endif  // __cplusplus
