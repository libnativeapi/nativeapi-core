// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
#include "string_utils_c.h"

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
  NATIVE_DEVICE_FORM_FACTOR_UNKNOWN = 0,
  NATIVE_DEVICE_FORM_FACTOR_DESKTOP = 1,
  NATIVE_DEVICE_FORM_FACTOR_PHONE = 2,
  NATIVE_DEVICE_FORM_FACTOR_TABLET = 3,
  NATIVE_DEVICE_FORM_FACTOR_FOLDABLE = 4,
  NATIVE_DEVICE_FORM_FACTOR_WEARABLE = 5,
  NATIVE_DEVICE_FORM_FACTOR_TV = 6,
} native_device_form_factor_t;

typedef enum {
  NATIVE_DESKTOP_ENVIRONMENT_UNKNOWN = 0,
  NATIVE_DESKTOP_ENVIRONMENT_GNOME = 1,
  NATIVE_DESKTOP_ENVIRONMENT_KDE = 2,
  NATIVE_DESKTOP_ENVIRONMENT_UBUNTU = 3,
  NATIVE_DESKTOP_ENVIRONMENT_HYPRLAND = 4,
  NATIVE_DESKTOP_ENVIRONMENT_OMARCHY = 5,
  NATIVE_DESKTOP_ENVIRONMENT_XFCE = 6,
  NATIVE_DESKTOP_ENVIRONMENT_CINNAMON = 7,
  NATIVE_DESKTOP_ENVIRONMENT_MATE = 8,
  NATIVE_DESKTOP_ENVIRONMENT_LXQT = 9,
  NATIVE_DESKTOP_ENVIRONMENT_UNITY = 10,
} native_desktop_environment_t;

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_device_info_get_name(void);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_device_info_get_model(void);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_device_info_get_manufacturer(void);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_device_info_get_os_name(void);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_device_info_get_os_version(void);

FFI_PLUGIN_EXPORT
int native_device_info_get_os_api_level(void);

FFI_PLUGIN_EXPORT
native_device_form_factor_t native_device_info_get_form_factor(void);

FFI_PLUGIN_EXPORT
native_desktop_environment_t native_device_info_get_desktop_environment(void);

FFI_PLUGIN_EXPORT
native_desktop_environment_t native_device_info_resolve_desktop_environment(native_string_list_t environment, const char* os_name);

FFI_PLUGIN_EXPORT
bool native_device_info_is_touch_input_detection_supported(void);

FFI_PLUGIN_EXPORT
bool native_device_info_has_touch_input(void);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_device_info_get_kernel_version(void);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_device_info_get_architecture(void);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../device_info.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_device_form_factor_t to_c_device_form_factor(nativeapi::DeviceFormFactor value);
inline nativeapi::DeviceFormFactor to_cpp_device_form_factor(native_device_form_factor_t value);
inline native_desktop_environment_t to_c_desktop_environment(nativeapi::DesktopEnvironment value);
inline nativeapi::DesktopEnvironment to_cpp_desktop_environment(native_desktop_environment_t value);

inline native_device_form_factor_t to_c_device_form_factor(nativeapi::DeviceFormFactor value) {
  switch (value) {
    case nativeapi::DeviceFormFactor::Unknown:
      return NATIVE_DEVICE_FORM_FACTOR_UNKNOWN;
    case nativeapi::DeviceFormFactor::Desktop:
      return NATIVE_DEVICE_FORM_FACTOR_DESKTOP;
    case nativeapi::DeviceFormFactor::Phone:
      return NATIVE_DEVICE_FORM_FACTOR_PHONE;
    case nativeapi::DeviceFormFactor::Tablet:
      return NATIVE_DEVICE_FORM_FACTOR_TABLET;
    case nativeapi::DeviceFormFactor::Foldable:
      return NATIVE_DEVICE_FORM_FACTOR_FOLDABLE;
    case nativeapi::DeviceFormFactor::Wearable:
      return NATIVE_DEVICE_FORM_FACTOR_WEARABLE;
    case nativeapi::DeviceFormFactor::Tv:
      return NATIVE_DEVICE_FORM_FACTOR_TV;
    default:
      return NATIVE_DEVICE_FORM_FACTOR_UNKNOWN;
  }
}

inline nativeapi::DeviceFormFactor to_cpp_device_form_factor(native_device_form_factor_t value) {
  switch (value) {
    case NATIVE_DEVICE_FORM_FACTOR_UNKNOWN:
      return nativeapi::DeviceFormFactor::Unknown;
    case NATIVE_DEVICE_FORM_FACTOR_DESKTOP:
      return nativeapi::DeviceFormFactor::Desktop;
    case NATIVE_DEVICE_FORM_FACTOR_PHONE:
      return nativeapi::DeviceFormFactor::Phone;
    case NATIVE_DEVICE_FORM_FACTOR_TABLET:
      return nativeapi::DeviceFormFactor::Tablet;
    case NATIVE_DEVICE_FORM_FACTOR_FOLDABLE:
      return nativeapi::DeviceFormFactor::Foldable;
    case NATIVE_DEVICE_FORM_FACTOR_WEARABLE:
      return nativeapi::DeviceFormFactor::Wearable;
    case NATIVE_DEVICE_FORM_FACTOR_TV:
      return nativeapi::DeviceFormFactor::Tv;
    default:
      return static_cast<nativeapi::DeviceFormFactor>(value);
  }
}

inline native_desktop_environment_t to_c_desktop_environment(nativeapi::DesktopEnvironment value) {
  switch (value) {
    case nativeapi::DesktopEnvironment::Unknown:
      return NATIVE_DESKTOP_ENVIRONMENT_UNKNOWN;
    case nativeapi::DesktopEnvironment::Gnome:
      return NATIVE_DESKTOP_ENVIRONMENT_GNOME;
    case nativeapi::DesktopEnvironment::Kde:
      return NATIVE_DESKTOP_ENVIRONMENT_KDE;
    case nativeapi::DesktopEnvironment::Ubuntu:
      return NATIVE_DESKTOP_ENVIRONMENT_UBUNTU;
    case nativeapi::DesktopEnvironment::Hyprland:
      return NATIVE_DESKTOP_ENVIRONMENT_HYPRLAND;
    case nativeapi::DesktopEnvironment::Omarchy:
      return NATIVE_DESKTOP_ENVIRONMENT_OMARCHY;
    case nativeapi::DesktopEnvironment::Xfce:
      return NATIVE_DESKTOP_ENVIRONMENT_XFCE;
    case nativeapi::DesktopEnvironment::Cinnamon:
      return NATIVE_DESKTOP_ENVIRONMENT_CINNAMON;
    case nativeapi::DesktopEnvironment::Mate:
      return NATIVE_DESKTOP_ENVIRONMENT_MATE;
    case nativeapi::DesktopEnvironment::Lxqt:
      return NATIVE_DESKTOP_ENVIRONMENT_LXQT;
    case nativeapi::DesktopEnvironment::Unity:
      return NATIVE_DESKTOP_ENVIRONMENT_UNITY;
    default:
      return NATIVE_DESKTOP_ENVIRONMENT_UNKNOWN;
  }
}

inline nativeapi::DesktopEnvironment to_cpp_desktop_environment(native_desktop_environment_t value) {
  switch (value) {
    case NATIVE_DESKTOP_ENVIRONMENT_UNKNOWN:
      return nativeapi::DesktopEnvironment::Unknown;
    case NATIVE_DESKTOP_ENVIRONMENT_GNOME:
      return nativeapi::DesktopEnvironment::Gnome;
    case NATIVE_DESKTOP_ENVIRONMENT_KDE:
      return nativeapi::DesktopEnvironment::Kde;
    case NATIVE_DESKTOP_ENVIRONMENT_UBUNTU:
      return nativeapi::DesktopEnvironment::Ubuntu;
    case NATIVE_DESKTOP_ENVIRONMENT_HYPRLAND:
      return nativeapi::DesktopEnvironment::Hyprland;
    case NATIVE_DESKTOP_ENVIRONMENT_OMARCHY:
      return nativeapi::DesktopEnvironment::Omarchy;
    case NATIVE_DESKTOP_ENVIRONMENT_XFCE:
      return nativeapi::DesktopEnvironment::Xfce;
    case NATIVE_DESKTOP_ENVIRONMENT_CINNAMON:
      return nativeapi::DesktopEnvironment::Cinnamon;
    case NATIVE_DESKTOP_ENVIRONMENT_MATE:
      return nativeapi::DesktopEnvironment::Mate;
    case NATIVE_DESKTOP_ENVIRONMENT_LXQT:
      return nativeapi::DesktopEnvironment::Lxqt;
    case NATIVE_DESKTOP_ENVIRONMENT_UNITY:
      return nativeapi::DesktopEnvironment::Unity;
    default:
      return static_cast<nativeapi::DesktopEnvironment>(value);
  }
}

#endif  // __cplusplus
