// clang-format off
#include <windows.h>
#include <dwmapi.h>
// clang-format on

#include "../../system_colors_impl.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "application_theme_windows.h"
#include "window_identity_windows.h"
#include "window_message_dispatcher.h"
#ifdef NATIVEAPI_ENABLE_WINUI3
#include "system_colors_winui3_windows.h"
#ifndef NATIVEAPI_EXCLUDE_VIEW
#include "../../view.h"
#endif
#endif

#pragma comment(lib, "dwmapi.lib")

namespace nativeapi {

namespace {

using OpenThemeDataFn = HANDLE(WINAPI*)(HWND, LPCWSTR);
using CloseThemeDataFn = HRESULT(WINAPI*)(HANDLE);
using GetThemeColorFn = HRESULT(WINAPI*)(HANDLE, int, int, int, COLORREF*);

struct UxThemeApi {
  HMODULE module = nullptr;
  OpenThemeDataFn open_theme_data = nullptr;
  CloseThemeDataFn close_theme_data = nullptr;
  GetThemeColorFn get_theme_color = nullptr;
};

const UxThemeApi& GetUxThemeApi() {
  static UxThemeApi api = []() {
    UxThemeApi loaded{};
    loaded.module = LoadLibraryW(L"uxtheme.dll");
    if (loaded.module) {
      loaded.open_theme_data =
          reinterpret_cast<OpenThemeDataFn>(GetProcAddress(loaded.module, "OpenThemeData"));
      loaded.close_theme_data =
          reinterpret_cast<CloseThemeDataFn>(GetProcAddress(loaded.module, "CloseThemeData"));
      loaded.get_theme_color =
          reinterpret_cast<GetThemeColorFn>(GetProcAddress(loaded.module, "GetThemeColor"));
    }
    return loaded;
  }();
  return api;
}

// Standard UxTheme property/part/state constants (avoiding vssym32.h SDK quirks).
constexpr int kTmtBorderColor = 3801;
constexpr int kTmtFillColor = 3802;
constexpr int kTmtTextColor = 3803;
constexpr int kTmtEdgeShadowColor = 3806;
constexpr int kTmtAccentColorHint = 3823;

constexpr int kLvpListItem = 1;
constexpr int kLissNormal = 1;
constexpr int kLissSelected = 3;
constexpr int kLissDisabled = 4;
constexpr int kLissSelectedNotFocus = 5;

constexpr int kBpPushButton = 1;
constexpr int kPbsNormal = 1;
constexpr int kPbsDisabled = 4;

constexpr int kEpEditBorderNoScroll = 6;
constexpr int kEpsnFocused = 3;

constexpr int kTextSecondaryText = 10;
constexpr int kTextInstruction = 2;

constexpr int kMenuPopupSeparator = 15;

Color ColorFromColorRef(COLORREF ref, unsigned char alpha = 255) {
  return Color::FromRGBA(GetRValue(ref), GetGValue(ref), GetBValue(ref), alpha);
}

SystemColorEntry MakeEntry(Color color, SystemColorSource source) {
  SystemColorEntry entry{};
  entry.available = true;
  entry.color = color;
  entry.source = source;
  return entry;
}

SystemColorEntry SysColorEntry(int index, SystemColorSource source) {
  return MakeEntry(ColorFromColorRef(GetSysColor(index)), source);
}

bool TryReadThemeColor(HWND hwnd,
                       const wchar_t* class_list,
                       int part_id,
                       int state_id,
                       int prop_id,
                       Color& out_color) {
  const auto& api = GetUxThemeApi();
  if (!api.open_theme_data || !api.close_theme_data || !api.get_theme_color) {
    return false;
  }
  HANDLE theme = api.open_theme_data(hwnd, class_list);
  if (!theme) {
    return false;
  }
  COLORREF ref = 0;
  const HRESULT hr = api.get_theme_color(theme, part_id, state_id, prop_id, &ref);
  api.close_theme_data(theme);
  if (FAILED(hr)) {
    return false;
  }
  out_color = ColorFromColorRef(ref);
  return true;
}

bool IsHighContrastActive() {
  HIGHCONTRASTW hc{};
  hc.cbSize = sizeof(hc);
  if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) != FALSE) {
    return (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
  }
  return false;
}

Brightness ResolveEffectiveBrightness(HWND hwnd) {
  if (hwnd && IsWindow(hwnd)) {
    const Brightness win_override = GetWindowBrightnessOverride(hwnd);
    if (win_override == Brightness::Light || win_override == Brightness::Dark) {
      return win_override;
    }
  }
  const Brightness app_override = application_brightness.load();
  if (app_override == Brightness::Light || app_override == Brightness::Dark) {
    return app_override;
  }
  return SystemPrefersDarkWindows() ? Brightness::Dark : Brightness::Light;
}

bool IsWindowActiveHwnd(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  HWND fg = GetForegroundWindow();
  if (fg == hwnd || (fg && GetAncestor(fg, GA_ROOT) == hwnd)) {
    return true;
  }
  HWND active = GetActiveWindow();
  return active == hwnd || (active && GetAncestor(active, GA_ROOT) == hwnd);
}

bool QueryWindowsAccentColor(Brightness effective_brightness, Color& out_color) {
  // Prefer AccentPalette (8 RGBA swatches: Light3, Light2, Light1, Accent, Dark1, ...).
  // Dark mode controls use AccentLight2 (index 1); Light mode uses Accent (index 3) or Dark1.
  BYTE palette[32] = {};
  DWORD palette_size = sizeof(palette);
  if (RegGetValueW(HKEY_CURRENT_USER,
                   L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                   L"AccentPalette", RRF_RT_REG_BINARY, nullptr, palette, &palette_size) ==
          ERROR_SUCCESS &&
      palette_size >= 16) {
    const size_t offset = effective_brightness == Brightness::Dark ? 4 : 12;
    out_color = Color::FromRGBA(palette[offset], palette[offset + 1], palette[offset + 2], 255);
    return true;
  }

  // HKCU\Software\Microsoft\Windows\DWM\AccentColor is stored as 0xAABBGGRR.
  DWORD accent_abgr = 0;
  DWORD size = sizeof(accent_abgr);
  if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"AccentColor",
                   RRF_RT_REG_DWORD, nullptr, &accent_abgr, &size) == ERROR_SUCCESS) {
    out_color = Color::FromRGBA(static_cast<unsigned char>(accent_abgr & 0xFF),
                                static_cast<unsigned char>((accent_abgr >> 8) & 0xFF),
                                static_cast<unsigned char>((accent_abgr >> 16) & 0xFF), 255);
    return true;
  }

  size = sizeof(accent_abgr);
  if (RegGetValueW(HKEY_CURRENT_USER,
                   L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                   L"AccentColorMenu", RRF_RT_REG_DWORD, nullptr, &accent_abgr,
                   &size) == ERROR_SUCCESS) {
    out_color = Color::FromRGBA(static_cast<unsigned char>(accent_abgr & 0xFF),
                                static_cast<unsigned char>((accent_abgr >> 8) & 0xFF),
                                static_cast<unsigned char>((accent_abgr >> 16) & 0xFF), 255);
    return true;
  }

  DWORD colorization_argb = 0;
  BOOL opaque = FALSE;
  if (SUCCEEDED(DwmGetColorizationColor(&colorization_argb, &opaque))) {
    out_color = Color::FromRGBA(static_cast<unsigned char>((colorization_argb >> 16) & 0xFF),
                                static_cast<unsigned char>((colorization_argb >> 8) & 0xFF),
                                static_cast<unsigned char>(colorization_argb & 0xFF), 255);
    return true;
  }

  return false;
}

bool QueryClassicWin32Snapshot(HWND hwnd,
                               WindowId window_id,
                               Brightness effective_brightness,
                               bool high_contrast,
                               bool window_active,
                               SystemColorsSnapshot& out_snapshot) {
  out_snapshot = SystemColorsSnapshot{};
  out_snapshot.valid = true;
  out_snapshot.window_id = window_id;
  out_snapshot.backend = SystemColorBackend::Native;
  out_snapshot.color_space = SystemColorSpace::SRGB;
  out_snapshot.effective_brightness = effective_brightness;
  out_snapshot.high_contrast = high_contrast;
  out_snapshot.window_active = window_active;

  if (high_contrast) {
    out_snapshot.per_window_appearance_supported = false;
    out_snapshot.primary_text = SysColorEntry(COLOR_WINDOWTEXT, SystemColorSource::HighContrast);
    out_snapshot.secondary_text = SysColorEntry(COLOR_WINDOWTEXT, SystemColorSource::Derived);
    out_snapshot.disabled_text = SysColorEntry(COLOR_GRAYTEXT, SystemColorSource::HighContrast);
    out_snapshot.window_background = SysColorEntry(COLOR_WINDOW, SystemColorSource::HighContrast);
    out_snapshot.control_background = SysColorEntry(COLOR_BTNFACE, SystemColorSource::HighContrast);
    out_snapshot.separator = SysColorEntry(COLOR_WINDOWFRAME, SystemColorSource::HighContrast);
    out_snapshot.accent = SysColorEntry(COLOR_HOTLIGHT, SystemColorSource::HighContrast);
    out_snapshot.selected_background =
        SysColorEntry(COLOR_HIGHLIGHT, SystemColorSource::HighContrast);
    out_snapshot.selected_text =
        SysColorEntry(COLOR_HIGHLIGHTTEXT, SystemColorSource::HighContrast);
    out_snapshot.unfocused_selected_background =
        SysColorEntry(COLOR_BTNFACE, SystemColorSource::Derived);
    out_snapshot.unfocused_selected_text = SysColorEntry(COLOR_BTNTEXT, SystemColorSource::Derived);
    out_snapshot.focus_ring = SysColorEntry(COLOR_WINDOWTEXT, SystemColorSource::Derived);
    return true;
  }

  Color accent{};
  const bool has_accent = QueryWindowsAccentColor(effective_brightness, accent);

  if (effective_brightness == Brightness::Dark) {
    bool any_dark_theme_resolved = false;
    Color c{};

    // Primary text via DarkMode UxTheme (ItemsView / Explorer ListView / Edit).
    if (TryReadThemeColor(hwnd, L"DarkMode_ItemsView", 0, 0, kTmtTextColor, c) ||
        TryReadThemeColor(hwnd, L"DarkMode_Explorer::ListView", kLvpListItem, kLissNormal,
                          kTmtTextColor, c) ||
        TryReadThemeColor(hwnd, L"DarkMode_CFD::Edit", 0, 0, kTmtTextColor, c)) {
      out_snapshot.primary_text = MakeEntry(c, SystemColorSource::Native);
      any_dark_theme_resolved = true;
    } else {
      out_snapshot.primary_text =
          SysColorEntry(COLOR_WINDOWTEXT, SystemColorSource::SystemFallback);
    }

    // Secondary text: Win32 DarkMode has no dedicated secondary-text UxTheme part.
    if (TryReadThemeColor(hwnd, L"DarkMode_Explorer::ListView", kLvpListItem, kLissDisabled,
                          kTmtTextColor, c) ||
        TryReadThemeColor(hwnd, L"DarkMode_Explorer::Button", kBpPushButton, kPbsDisabled,
                          kTmtTextColor, c)) {
      out_snapshot.secondary_text = MakeEntry(c, SystemColorSource::Derived);
      any_dark_theme_resolved = true;
    } else {
      out_snapshot.secondary_text =
          SysColorEntry(COLOR_GRAYTEXT, SystemColorSource::SystemFallback);
    }

    // Disabled text.
    if (TryReadThemeColor(hwnd, L"DarkMode_Explorer::Button", kBpPushButton, kPbsDisabled,
                          kTmtTextColor, c) ||
        TryReadThemeColor(hwnd, L"DarkMode_Explorer::ListView", kLvpListItem, kLissDisabled,
                          kTmtTextColor, c)) {
      out_snapshot.disabled_text = MakeEntry(c, SystemColorSource::Native);
      any_dark_theme_resolved = true;
    } else {
      out_snapshot.disabled_text = SysColorEntry(COLOR_GRAYTEXT, SystemColorSource::SystemFallback);
    }

    // Window background.
    if (TryReadThemeColor(hwnd, L"DarkMode_ItemsView", 0, 0, kTmtFillColor, c) ||
        TryReadThemeColor(hwnd, L"DarkMode_Explorer::TreeView", 0, 0, kTmtFillColor, c) ||
        TryReadThemeColor(hwnd, L"DarkMode_Explorer::ListView", 0, 0, kTmtFillColor, c)) {
      out_snapshot.window_background = MakeEntry(c, SystemColorSource::Native);
      any_dark_theme_resolved = true;
    } else {
      out_snapshot.window_background =
          SysColorEntry(COLOR_WINDOW, SystemColorSource::SystemFallback);
    }

    // Control background.
    if (TryReadThemeColor(hwnd, L"DarkMode_CFD::Edit", 0, 0, kTmtFillColor, c) ||
        TryReadThemeColor(hwnd, L"DarkMode_Explorer::Button", kBpPushButton, kPbsNormal,
                          kTmtFillColor, c) ||
        TryReadThemeColor(hwnd, L"DarkMode_CFD::Combobox", 0, 0, kTmtFillColor, c)) {
      out_snapshot.control_background = MakeEntry(c, SystemColorSource::Native);
      any_dark_theme_resolved = true;
    } else {
      out_snapshot.control_background =
          SysColorEntry(COLOR_BTNFACE, SystemColorSource::SystemFallback);
    }

    // Separator.
    if (TryReadThemeColor(hwnd, L"DarkMode_ImmersiveStart::Menu", kMenuPopupSeparator, 0,
                          kTmtFillColor, c) ||
        TryReadThemeColor(hwnd, L"DarkMode_Explorer::Menu", kMenuPopupSeparator, 0, kTmtFillColor,
                          c) ||
        TryReadThemeColor(hwnd, L"DarkMode_CFD::Edit", 0, 0, kTmtBorderColor, c)) {
      out_snapshot.separator = MakeEntry(c, SystemColorSource::Native);
      any_dark_theme_resolved = true;
    } else {
      out_snapshot.separator = SysColorEntry(COLOR_BTNSHADOW, SystemColorSource::SystemFallback);
    }

    // Accent.
    out_snapshot.accent = has_accent ? MakeEntry(accent, SystemColorSource::Native)
                                     : SysColorEntry(COLOR_HIGHLIGHT, SystemColorSource::Derived);

    // Focused / active selection.
    if (TryReadThemeColor(hwnd, L"DarkMode_Explorer::ListView", kLvpListItem, kLissSelected,
                          kTmtFillColor, c) ||
        TryReadThemeColor(hwnd, L"DarkMode_ItemsView::ListView", kLvpListItem, kLissSelected,
                          kTmtFillColor, c)) {
      out_snapshot.selected_background = MakeEntry(c, SystemColorSource::Native);
      any_dark_theme_resolved = true;
    } else {
      out_snapshot.selected_background =
          SysColorEntry(COLOR_HIGHLIGHT, SystemColorSource::SystemFallback);
    }

    if (TryReadThemeColor(hwnd, L"DarkMode_Explorer::ListView", kLvpListItem, kLissSelected,
                          kTmtTextColor, c) ||
        TryReadThemeColor(hwnd, L"DarkMode_ItemsView::ListView", kLvpListItem, kLissSelected,
                          kTmtTextColor, c)) {
      out_snapshot.selected_text = MakeEntry(c, SystemColorSource::Native);
      any_dark_theme_resolved = true;
    } else {
      out_snapshot.selected_text =
          SysColorEntry(COLOR_HIGHLIGHTTEXT, SystemColorSource::SystemFallback);
    }

    // Unfocused selection.
    if (TryReadThemeColor(hwnd, L"DarkMode_Explorer::ListView", kLvpListItem,
                          kLissSelectedNotFocus, kTmtFillColor, c) ||
        TryReadThemeColor(hwnd, L"DarkMode_ItemsView::ListView", kLvpListItem,
                          kLissSelectedNotFocus, kTmtFillColor, c)) {
      out_snapshot.unfocused_selected_background = MakeEntry(c, SystemColorSource::Native);
      any_dark_theme_resolved = true;
    } else if (out_snapshot.control_background.available &&
               out_snapshot.control_background.source == SystemColorSource::Native) {
      out_snapshot.unfocused_selected_background =
          MakeEntry(out_snapshot.control_background.color, SystemColorSource::Derived);
    } else {
      out_snapshot.unfocused_selected_background =
          SysColorEntry(COLOR_BTNFACE, SystemColorSource::SystemFallback);
    }

    if (TryReadThemeColor(hwnd, L"DarkMode_Explorer::ListView", kLvpListItem,
                          kLissSelectedNotFocus, kTmtTextColor, c) ||
        TryReadThemeColor(hwnd, L"DarkMode_ItemsView::ListView", kLvpListItem,
                          kLissSelectedNotFocus, kTmtTextColor, c)) {
      out_snapshot.unfocused_selected_text = MakeEntry(c, SystemColorSource::Native);
      any_dark_theme_resolved = true;
    } else if (out_snapshot.primary_text.available &&
               out_snapshot.primary_text.source == SystemColorSource::Native) {
      out_snapshot.unfocused_selected_text =
          MakeEntry(out_snapshot.primary_text.color, SystemColorSource::Derived);
    } else {
      out_snapshot.unfocused_selected_text =
          SysColorEntry(COLOR_BTNTEXT, SystemColorSource::SystemFallback);
    }

    // Focus ring.
    if (TryReadThemeColor(hwnd, L"DarkMode_CFD::Edit", kEpEditBorderNoScroll, kEpsnFocused,
                          kTmtBorderColor, c)) {
      out_snapshot.focus_ring = MakeEntry(c, SystemColorSource::Native);
      any_dark_theme_resolved = true;
    } else if (has_accent) {
      out_snapshot.focus_ring = MakeEntry(accent, SystemColorSource::Derived);
    } else {
      out_snapshot.focus_ring = SysColorEntry(COLOR_HIGHLIGHT, SystemColorSource::SystemFallback);
    }

    out_snapshot.per_window_appearance_supported = any_dark_theme_resolved;
    return true;
  }

  // Light mode classic Win32.
  out_snapshot.per_window_appearance_supported = true;
  out_snapshot.primary_text = SysColorEntry(COLOR_WINDOWTEXT, SystemColorSource::Native);

  Color c{};
  if (TryReadThemeColor(hwnd, L"TEXTSTYLE", kTextSecondaryText, 0, kTmtTextColor, c) ||
      TryReadThemeColor(hwnd, L"TEXTSTYLE", kTextInstruction, 0, kTmtTextColor, c)) {
    out_snapshot.secondary_text = MakeEntry(c, SystemColorSource::Native);
  } else {
    out_snapshot.secondary_text = SysColorEntry(COLOR_GRAYTEXT, SystemColorSource::Derived);
  }

  out_snapshot.disabled_text = SysColorEntry(COLOR_GRAYTEXT, SystemColorSource::Native);
  out_snapshot.window_background = SysColorEntry(COLOR_WINDOW, SystemColorSource::Native);
  out_snapshot.control_background = SysColorEntry(COLOR_BTNFACE, SystemColorSource::Native);

  if (TryReadThemeColor(hwnd, L"MENU", kMenuPopupSeparator, 0, kTmtFillColor, c) ||
      TryReadThemeColor(hwnd, L"LISTVIEW", 0, 0, kTmtEdgeShadowColor, c)) {
    out_snapshot.separator = MakeEntry(c, SystemColorSource::Native);
  } else {
    out_snapshot.separator = SysColorEntry(COLOR_BTNSHADOW, SystemColorSource::Native);
  }

  out_snapshot.accent = has_accent ? MakeEntry(accent, SystemColorSource::Native)
                                   : SysColorEntry(COLOR_HIGHLIGHT, SystemColorSource::Derived);

  out_snapshot.selected_background = SysColorEntry(COLOR_HIGHLIGHT, SystemColorSource::Native);
  out_snapshot.selected_text = SysColorEntry(COLOR_HIGHLIGHTTEXT, SystemColorSource::Native);

  if (TryReadThemeColor(hwnd, L"Explorer::ListView", kLvpListItem, kLissSelectedNotFocus,
                        kTmtFillColor, c)) {
    out_snapshot.unfocused_selected_background = MakeEntry(c, SystemColorSource::Native);
  } else {
    out_snapshot.unfocused_selected_background =
        SysColorEntry(COLOR_BTNFACE, SystemColorSource::Derived);
  }

  if (TryReadThemeColor(hwnd, L"Explorer::ListView", kLvpListItem, kLissSelectedNotFocus,
                        kTmtTextColor, c)) {
    out_snapshot.unfocused_selected_text = MakeEntry(c, SystemColorSource::Native);
  } else {
    out_snapshot.unfocused_selected_text = SysColorEntry(COLOR_BTNTEXT, SystemColorSource::Derived);
  }

  if (TryReadThemeColor(hwnd, L"EDIT", kEpEditBorderNoScroll, kEpsnFocused, kTmtBorderColor, c) ||
      TryReadThemeColor(hwnd, L"EDIT", kEpEditBorderNoScroll, kEpsnFocused, kTmtAccentColorHint,
                        c)) {
    out_snapshot.focus_ring = MakeEntry(c, SystemColorSource::Native);
  } else if (has_accent) {
    out_snapshot.focus_ring = MakeEntry(accent, SystemColorSource::Derived);
  } else {
    out_snapshot.focus_ring = SysColorEntry(COLOR_HIGHLIGHT, SystemColorSource::Derived);
  }

  return true;
}

bool ShouldUseWinUI3ForAuto(HWND hwnd) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (hwnd && IsWindow(hwnd)) {
    if (IsWinUI3WindowForSystemColors(hwnd)) {
      return true;
    }
  }
#ifndef NATIVEAPI_EXCLUDE_VIEW
  if (View::GetDefaultBackend() == ViewBackend::WinUI3) {
    return true;
  }
#endif
#else
  (void)hwnd;
#endif
  return false;
}

constexpr wchar_t kSystemColorsMonitorClass[] = L"NativeApiSystemColorsMonitorWindow";

}  // namespace

struct SystemColors::Impl::Platform {
  std::atomic<bool> running{false};
  HANDLE stop_event = nullptr;
  std::thread monitor_thread;

  std::mutex window_mutex;
  std::unordered_map<WindowId, int> window_handlers;

  static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
      auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
      return DefWindowProcW(hwnd, msg, wp, lp);
    }
    auto* impl = reinterpret_cast<SystemColorsInternal::Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!impl) {
      return DefWindowProcW(hwnd, msg, wp, lp);
    }
    if (msg == WM_DWMCOLORIZATIONCOLORCHANGED) {
      impl->NotifyPlatformSystemChanged(SystemColorChangeReason::AccentColor);
    } else if (msg == WM_SYSCOLORCHANGE) {
      impl->NotifyPlatformSystemChanged(SystemColorChangeReason::HighContrast);
    } else if (msg == WM_THEMECHANGED) {
      impl->NotifyPlatformSystemChanged(SystemColorChangeReason::Theme);
    } else if (msg == WM_SETTINGCHANGE) {
      const wchar_t* section = reinterpret_cast<const wchar_t*>(lp);
      if (!section || _wcsicmp(section, L"ImmersiveColorSet") == 0 ||
          _wcsicmp(section, L"WindowsThemeElement") == 0) {
        impl->NotifyPlatformSystemChanged(SystemColorChangeReason::Theme);
      } else if (_wcsicmp(section, L"HighContrast") == 0) {
        impl->NotifyPlatformSystemChanged(SystemColorChangeReason::HighContrast);
      }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
  }

  void StartSystemMonitor(SystemColorsInternal::Impl* impl) {
    if (running.exchange(true)) {
      return;
    }
    stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stop_event) {
      running.store(false);
      return;
    }
    monitor_thread = std::thread([this, impl]() { MonitorLoop(impl); });
  }

  void StopSystemMonitor() {
    if (!running.exchange(false)) {
      return;
    }
    if (stop_event) {
      SetEvent(stop_event);
    }
    if (monitor_thread.joinable()) {
      monitor_thread.join();
    }
    if (stop_event) {
      CloseHandle(stop_event);
      stop_event = nullptr;
    }
  }

  void MonitorLoop(SystemColorsInternal::Impl* impl) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kSystemColorsMonitorClass;
    RegisterClassExW(&wc);

    // Top-level hidden window (not HWND_MESSAGE) so broadcast WM_SETTINGCHANGE /
    // WM_SYSCOLORCHANGE / WM_DWMCOLORIZATIONCOLORCHANGED messages arrive.
    HWND hwnd = CreateWindowExW(0, kSystemColorsMonitorClass, L"", WS_OVERLAPPED, 0, 0, 0, 0,
                                nullptr, nullptr, wc.hInstance, impl);
    if (hwnd) {
      detail::MarkInternalWindow(hwnd);
    }

    struct WatchedKey {
      const wchar_t* path;
      SystemColorChangeReason reason;
      HKEY key = nullptr;
      HANDLE event = nullptr;
    };
    std::vector<WatchedKey> watched = {
        {L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
         SystemColorChangeReason::Theme},
        {L"Software\\Microsoft\\Windows\\DWM", SystemColorChangeReason::AccentColor},
        {L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
         SystemColorChangeReason::AccentColor},
        {L"Control Panel\\Accessibility\\HighContrast", SystemColorChangeReason::HighContrast},
    };

    std::vector<HANDLE> wait_handles;
    wait_handles.push_back(stop_event);
    std::vector<size_t> handle_to_key;

    for (size_t i = 0; i < watched.size(); ++i) {
      if (RegOpenKeyExW(HKEY_CURRENT_USER, watched[i].path, 0, KEY_NOTIFY, &watched[i].key) ==
          ERROR_SUCCESS) {
        watched[i].event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (watched[i].event) {
          RegNotifyChangeKeyValue(watched[i].key, FALSE, REG_NOTIFY_CHANGE_LAST_SET,
                                  watched[i].event, TRUE);
          wait_handles.push_back(watched[i].event);
          handle_to_key.push_back(i);
        } else {
          RegCloseKey(watched[i].key);
          watched[i].key = nullptr;
        }
      }
    }

    while (running.load(std::memory_order_acquire)) {
      const DWORD count = static_cast<DWORD>(wait_handles.size());
      const DWORD res = MsgWaitForMultipleObjects(count, wait_handles.data(), FALSE, INFINITE,
                                                  QS_ALLINPUT);
      if (res == WAIT_OBJECT_0 || !running.load(std::memory_order_acquire)) {
        break;
      }
      if (res > WAIT_OBJECT_0 && res < WAIT_OBJECT_0 + count) {
        const size_t key_idx = handle_to_key[static_cast<size_t>(res - WAIT_OBJECT_0 - 1)];
        RegNotifyChangeKeyValue(watched[key_idx].key, FALSE, REG_NOTIFY_CHANGE_LAST_SET,
                                watched[key_idx].event, TRUE);
        impl->NotifyPlatformSystemChanged(watched[key_idx].reason);
      } else if (res == WAIT_OBJECT_0 + count) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
          if (msg.message == WM_QUIT) {
            running.store(false, std::memory_order_release);
            break;
          }
          TranslateMessage(&msg);
          DispatchMessageW(&msg);
        }
      } else {
        break;
      }
    }

    for (auto& w : watched) {
      if (w.event) {
        CloseHandle(w.event);
      }
      if (w.key) {
        RegCloseKey(w.key);
      }
    }
    if (hwnd && IsWindow(hwnd)) {
      DestroyWindow(hwnd);
    }
  }

  void RemoveWindowHandler(WindowId window_id) {
    int handler_id = 0;
    {
      std::lock_guard<std::mutex> lock(window_mutex);
      auto it = window_handlers.find(window_id);
      if (it != window_handlers.end()) {
        handler_id = it->second;
        window_handlers.erase(it);
      }
    }
    if (handler_id != 0) {
      WindowMessageDispatcher::GetInstance().UnregisterHandler(handler_id);
    }
  }

  void RemoveAllWindowHandlers() {
    std::unordered_map<WindowId, int> copy;
    {
      std::lock_guard<std::mutex> lock(window_mutex);
      copy.swap(window_handlers);
    }
    auto& dispatcher = WindowMessageDispatcher::GetInstance();
    for (const auto& [id, handler_id] : copy) {
      (void)id;
      if (handler_id != 0) {
        dispatcher.UnregisterHandler(handler_id);
      }
    }
  }

  ~Platform() {
    StopSystemMonitor();
    RemoveAllWindowHandlers();
  }
};

SystemColors::Impl::Impl(SystemColors* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

SystemColors::Impl::~Impl() {
  ShutdownAll();
}

bool SystemColors::Impl::IsNativeSupported() {
  return true;
}

bool SystemColors::Impl::IsNativeBackendSupported(SystemColorBackend backend) {
  if (backend == SystemColorBackend::Auto || backend == SystemColorBackend::Native) {
    return true;
  }
#ifdef NATIVEAPI_ENABLE_WINUI3
  return backend == SystemColorBackend::WinUI3 && IsWinUI3SystemColorsSupported();
#else
  return false;
#endif
}

bool SystemColors::Impl::IsNativePerWindowAppearanceSupported(SystemColorBackend backend) {
  if (backend == SystemColorBackend::WinUI3) {
    return IsNativeBackendSupported(SystemColorBackend::WinUI3);
  }
  return backend == SystemColorBackend::Auto || backend == SystemColorBackend::Native;
}

bool SystemColors::Impl::QueryNativeSystemSnapshot(SystemColorBackend backend,
                                                   SystemColorsSnapshot& out_snapshot) {
  if (!IsNativeBackendSupported(backend)) {
    return false;
  }
  const Brightness effective = ResolveEffectiveBrightness(nullptr);
  const bool high_contrast = IsHighContrastActive();

#ifdef NATIVEAPI_ENABLE_WINUI3
  if (backend == SystemColorBackend::WinUI3) {
    return QueryWinUI3SystemColorsSnapshot(nullptr, IdAllocator::kInvalidId, effective,
                                           high_contrast, false, out_snapshot);
  }
  if (backend == SystemColorBackend::Auto && ShouldUseWinUI3ForAuto(nullptr)) {
    if (QueryWinUI3SystemColorsSnapshot(nullptr, IdAllocator::kInvalidId, effective, high_contrast,
                                        false, out_snapshot)) {
      return true;
    }
  }
#endif

  return QueryClassicWin32Snapshot(nullptr, IdAllocator::kInvalidId, effective, high_contrast,
                                   false, out_snapshot);
}

bool SystemColors::Impl::QueryNativeWindowSnapshot(const std::shared_ptr<Window>& window,
                                                   SystemColorBackend backend,
                                                   SystemColorsSnapshot& out_snapshot) {
  if (!window || !IsNativeBackendSupported(backend)) {
    return false;
  }
  HWND hwnd = static_cast<HWND>(window->GetNativeObject());
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  const WindowId window_id = window->GetId();
  const Brightness effective = ResolveEffectiveBrightness(hwnd);
  const bool high_contrast = IsHighContrastActive();
  const bool window_active = IsWindowActiveHwnd(hwnd);

#ifdef NATIVEAPI_ENABLE_WINUI3
  if (backend == SystemColorBackend::WinUI3) {
    return QueryWinUI3SystemColorsSnapshot(hwnd, window_id, effective, high_contrast, window_active,
                                           out_snapshot);
  }
  if (backend == SystemColorBackend::Auto && ShouldUseWinUI3ForAuto(hwnd)) {
    if (QueryWinUI3SystemColorsSnapshot(hwnd, window_id, effective, high_contrast, window_active,
                                        out_snapshot)) {
      return true;
    }
  }
#endif

  return QueryClassicWin32Snapshot(hwnd, window_id, effective, high_contrast, window_active,
                                   out_snapshot);
}

void SystemColors::Impl::StartNativeSystemListening() {
  if (platform) {
    platform->StartSystemMonitor(this);
  }
}

void SystemColors::Impl::StopNativeSystemListening() {
  if (platform) {
    platform->StopSystemMonitor();
  }
}

void SystemColors::Impl::StartNativeWindowListening(WindowId window_id,
                                                    const std::shared_ptr<Window>& window) {
  if (!platform || !window) {
    return;
  }
  HWND hwnd = static_cast<HWND>(window->GetNativeObject());
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  platform->RemoveWindowHandler(window_id);

  SystemColorsInternal::Impl* self = this;
  const int handler_id = WindowMessageDispatcher::GetInstance().RegisterHandler(
      hwnd, {WM_ACTIVATE, WM_NCDESTROY},
      [self, window_id](HWND, UINT msg, WPARAM, LPARAM) -> std::optional<LRESULT> {
        if (msg == WM_ACTIVATE) {
          self->NotifyPlatformWindowChanged(window_id, SystemColorChangeReason::WindowActivation);
        } else if (msg == WM_NCDESTROY) {
          self->NotifyPlatformWindowDestroyed(window_id);
        }
        return std::nullopt;
      });
  if (handler_id != 0) {
    std::lock_guard<std::mutex> lock(platform->window_mutex);
    platform->window_handlers[window_id] = handler_id;
  }
}

void SystemColors::Impl::StopNativeWindowListening(WindowId window_id) {
  if (platform) {
    platform->RemoveWindowHandler(window_id);
  }
}

void SystemColors::Impl::StopAllNativeWindowListening() {
  if (platform) {
    platform->RemoveAllWindowHandlers();
  }
}

}  // namespace nativeapi
