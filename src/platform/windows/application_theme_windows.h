#pragma once

#include <dwmapi.h>
#include <windows.h>

#include <atomic>
#include <cstdint>

#include "../../application.h"

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE_BEFORE_20H1
#define DWMWA_USE_IMMERSIVE_DARK_MODE_BEFORE_20H1 19
#endif

namespace nativeapi {

// Shared by the Windows application and menu implementations. Keep the user's
// choice, rather than a resolved color, so System follows later OS changes.
inline std::atomic<Brightness> application_brightness{Brightness::System};

inline constexpr const wchar_t* kWindowBrightnessProperty = L"NativeAPIWindowBrightness";

inline bool SystemPrefersDarkWindows() {
  DWORD value = 1;
  DWORD size = sizeof(value);
  LSTATUS status = RegGetValueW(
      HKEY_CURRENT_USER,
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
      L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size);
  return status == ERROR_SUCCESS && value == 0;
}

inline Brightness GetWindowBrightnessOverride(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return Brightness::System;
  }
  uintptr_t stored = reinterpret_cast<uintptr_t>(GetPropW(hwnd, kWindowBrightnessProperty));
  if (stored == static_cast<uintptr_t>(Brightness::Light)) {
    return Brightness::Light;
  }
  if (stored == static_cast<uintptr_t>(Brightness::Dark)) {
    return Brightness::Dark;
  }
  return Brightness::System;
}

inline bool ApplyDwmBrightnessToHwnd(HWND hwnd, Brightness effective_brightness) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  BOOL dark = FALSE;
  switch (effective_brightness) {
    case Brightness::Dark:
      dark = TRUE;
      break;
    case Brightness::Light:
      dark = FALSE;
      break;
    case Brightness::System:
    default: {
      Brightness app_b = application_brightness.load();
      if (app_b == Brightness::Dark) {
        dark = TRUE;
      } else if (app_b == Brightness::Light) {
        dark = FALSE;
      } else {
        dark = SystemPrefersDarkWindows() ? TRUE : FALSE;
      }
      break;
    }
  }
  HRESULT hr =
      DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
  if (FAILED(hr)) {
    hr = DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE_BEFORE_20H1, &dark,
                               sizeof(dark));
  }
  return SUCCEEDED(hr);
}

inline bool SetWindowBrightnessOverride(HWND hwnd, Brightness brightness) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  if (brightness == Brightness::System) {
    RemovePropW(hwnd, kWindowBrightnessProperty);
    return ApplyDwmBrightnessToHwnd(hwnd, Brightness::System);
  }
  SetPropW(hwnd, kWindowBrightnessProperty,
           reinterpret_cast<HANDLE>(static_cast<uintptr_t>(brightness)));
  return ApplyDwmBrightnessToHwnd(hwnd, brightness);
}

}  // namespace nativeapi
