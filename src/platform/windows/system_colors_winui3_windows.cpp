#include "system_colors_winui3_windows.h"

// clang-format off
#include <windows.h>
// clang-format on
#undef GetCurrentTime

#include <algorithm>
#include <cmath>
#include <initializer_list>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <winrt/Windows.UI.h>

#include "../../foundation/log.h"
#ifndef NATIVEAPI_EXCLUDE_VIEW
#include "../../view.h"
#include "view_winui3_windows.h"
#endif
#include "winui3_runtime_windows.h"

namespace nativeapi {

namespace {

namespace X = winrt::Microsoft::UI::Xaml;
namespace M = X::Media;
using winrt::Windows::Foundation::IInspectable;

Color FromWinRTColor(winrt::Windows::UI::Color c, double opacity = 1.0) {
  const double clamped = (std::clamp)(opacity, 0.0, 1.0);
  const long alpha = std::lround(static_cast<double>(c.A) * clamped);
  return Color::FromRGBA(c.R, c.G, c.B,
                         static_cast<unsigned char>((std::clamp)(alpha, 0L, 255L)));
}

bool ExtractInspectableColor(IInspectable const& obj, Color& out_color) {
  if (!obj) {
    return false;
  }
  if (auto brush = obj.try_as<M::SolidColorBrush>()) {
    out_color = FromWinRTColor(brush.Color(), brush.Opacity());
    return true;
  }
  if (auto raw_color = obj.try_as<winrt::Windows::UI::Color>()) {
    out_color = FromWinRTColor(*raw_color);
    return true;
  }
  return false;
}

bool LookupInDictionaryDirect(X::ResourceDictionary const& dict,
                              winrt::hstring const& key,
                              Color& out_color) {
  if (!dict) {
    return false;
  }
  auto boxed_key = winrt::box_value(key);
  if (auto found = dict.TryLookup(boxed_key)) {
    if (ExtractInspectableColor(found, out_color)) {
      return true;
    }
  }
  return false;
}

bool LookupInThemeDictionary(X::ResourceDictionary const& dict,
                             winrt::hstring const& theme_key,
                             winrt::hstring const& resource_key,
                             Color& out_color,
                             int depth = 0) {
  if (!dict || depth > 8) {
    return false;
  }
  auto themes = dict.ThemeDictionaries();
  if (themes) {
    auto boxed_theme = winrt::box_value(theme_key);
    if (auto theme_obj = themes.TryLookup(boxed_theme)) {
      if (auto theme_dict = theme_obj.try_as<X::ResourceDictionary>()) {
        if (LookupInDictionaryDirect(theme_dict, resource_key, out_color)) {
          return true;
        }
      }
    }
  }
  auto merged = dict.MergedDictionaries();
  if (merged) {
    const uint32_t count = merged.Size();
    for (uint32_t i = count; i > 0; --i) {
      if (LookupInThemeDictionary(merged.GetAt(i - 1), theme_key, resource_key, out_color,
                                  depth + 1)) {
        return true;
      }
    }
  }
  return false;
}

bool LookupTopLevelResource(X::ResourceDictionary const& dict,
                            winrt::hstring const& resource_key,
                            Color& out_color,
                            int depth = 0) {
  if (!dict || depth > 8) {
    return false;
  }
  if (LookupInDictionaryDirect(dict, resource_key, out_color)) {
    return true;
  }
  auto merged = dict.MergedDictionaries();
  if (merged) {
    const uint32_t count = merged.Size();
    for (uint32_t i = count; i > 0; --i) {
      if (LookupTopLevelResource(merged.GetAt(i - 1), resource_key, out_color, depth + 1)) {
        return true;
      }
    }
  }
  return false;
}

SystemColorEntry ResolveWinUI3Entry(X::ResourceDictionary const& root_resources,
                                    X::ResourceDictionary const& app_resources,
                                    const wchar_t* primary_theme,
                                    const wchar_t* secondary_theme,
                                    std::initializer_list<const wchar_t*> keys,
                                    bool allow_top_level,
                                    SystemColorSource found_source) {
  SystemColorEntry entry{};
  auto try_dict = [&](X::ResourceDictionary const& dict) -> bool {
    if (!dict) {
      return false;
    }
    for (const wchar_t* key_str : keys) {
      winrt::hstring key(key_str);
      Color resolved{};
      if (primary_theme &&
          LookupInThemeDictionary(dict, winrt::hstring(primary_theme), key, resolved)) {
        entry.available = true;
        entry.color = resolved;
        entry.source = found_source;
        return true;
      }
      if (secondary_theme &&
          LookupInThemeDictionary(dict, winrt::hstring(secondary_theme), key, resolved)) {
        entry.available = true;
        entry.color = resolved;
        entry.source = found_source;
        return true;
      }
      if (allow_top_level && LookupTopLevelResource(dict, key, resolved)) {
        entry.available = true;
        entry.color = resolved;
        entry.source = found_source;
        return true;
      }
    }
    return false;
  };

  if (root_resources && try_dict(root_resources)) {
    return entry;
  }
  (void)try_dict(app_resources);
  return entry;
}

bool QueryUISettingsAccent(Brightness effective_brightness, Color& out_color) {
  try {
    winrt::Windows::UI::ViewManagement::UISettings settings;
    const auto accent_type =
        effective_brightness == Brightness::Dark
            ? winrt::Windows::UI::ViewManagement::UIColorType::AccentLight2
            : winrt::Windows::UI::ViewManagement::UIColorType::AccentDark1;
    out_color = FromWinRTColor(settings.GetColorValue(accent_type));
    return true;
  } catch (...) {
    return false;
  }
}

}  // namespace

#ifndef NATIVEAPI_EXCLUDE_VIEW
namespace detail {
bool TryGetWinUI3RootCanvas(HWND window,
                            winrt::Microsoft::UI::Xaml::Controls::Canvas& out_canvas,
                            double& out_scale);
}  // namespace detail
#endif

bool IsWinUI3SystemColorsSupported() {
  return true;
}

bool IsWinUI3WindowForSystemColors(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
#ifndef NATIVEAPI_EXCLUDE_VIEW
  return XamlView::HasRootForWindow(hwnd);
#else
  return false;
#endif
}

bool QueryWinUI3SystemColorsSnapshot(HWND hwnd,
                                     WindowId window_id,
                                     Brightness effective_brightness,
                                     bool high_contrast,
                                     bool window_active,
                                     SystemColorsSnapshot& out_snapshot) {
  try {
    InitializeWinUI3();
    auto app = X::Application::Current();
    if (!app) {
      return false;
    }
    X::ResourceDictionary app_resources = app.Resources();
    if (!app_resources) {
      return false;
    }

    X::ResourceDictionary root_resources{nullptr};
#ifndef NATIVEAPI_EXCLUDE_VIEW
    if (hwnd && IsWindow(hwnd)) {
      X::Controls::Canvas canvas{nullptr};
      double scale = 1.0;
      if (detail::TryGetWinUI3RootCanvas(hwnd, canvas, scale) && canvas) {
        root_resources = canvas.Resources();
      }
    }
#endif

    // In WinUI 3 XamlControlsResources, Dark theme entries live under "Dark" or
    // "Default", Light entries under "Light", and High Contrast under "HighContrast".
    const wchar_t* primary_theme = L"Light";
    const wchar_t* secondary_theme = nullptr;
    if (high_contrast) {
      primary_theme = L"HighContrast";
    } else if (effective_brightness == Brightness::Dark) {
      primary_theme = L"Dark";
      secondary_theme = L"Default";
    }

    const SystemColorSource source =
        high_contrast ? SystemColorSource::HighContrast : SystemColorSource::Native;

    out_snapshot = SystemColorsSnapshot{};
    out_snapshot.valid = true;
    out_snapshot.window_id = window_id;
    out_snapshot.backend = SystemColorBackend::WinUI3;
    out_snapshot.color_space = SystemColorSpace::SRGB;
    out_snapshot.effective_brightness = effective_brightness;
    out_snapshot.high_contrast = high_contrast;
    out_snapshot.window_active = window_active;
    out_snapshot.per_window_appearance_supported = true;

    out_snapshot.primary_text = ResolveWinUI3Entry(
        root_resources, app_resources, primary_theme, secondary_theme,
        {L"TextFillColorPrimaryBrush", L"TextFillColorPrimary",
         L"SystemControlForegroundBaseHighBrush", L"SystemColorWindowTextColor"},
        false, source);

    out_snapshot.secondary_text = ResolveWinUI3Entry(
        root_resources, app_resources, primary_theme, secondary_theme,
        {L"TextFillColorSecondaryBrush", L"TextFillColorSecondary",
         L"SystemControlForegroundBaseMediumBrush", L"SystemColorWindowTextColor"},
        false, source);

    out_snapshot.disabled_text = ResolveWinUI3Entry(
        root_resources, app_resources, primary_theme, secondary_theme,
        {L"TextFillColorDisabledBrush", L"TextFillColorDisabled",
         L"SystemControlDisabledBaseMediumLowBrush", L"SystemColorGrayTextColor"},
        false, source);

    out_snapshot.window_background = ResolveWinUI3Entry(
        root_resources, app_resources, primary_theme, secondary_theme,
        {L"ApplicationPageBackgroundThemeBrush", L"SolidBackgroundFillColorBaseBrush",
         L"SolidBackgroundFillColorBase", L"SystemColorWindowColor"},
        false, source);

    out_snapshot.control_background = ResolveWinUI3Entry(
        root_resources, app_resources, primary_theme, secondary_theme,
        {L"ControlFillColorDefaultBrush", L"ControlFillColorDefault",
         L"SystemControlBackgroundAltHighBrush", L"SystemColorButtonFaceColor"},
        false, source);

    out_snapshot.separator = ResolveWinUI3Entry(
        root_resources, app_resources, primary_theme, secondary_theme,
        {L"DividerStrokeColorDefaultBrush", L"DividerStrokeColorDefault",
         L"CardStrokeColorDefaultBrush", L"SystemColorWindowTextColor"},
        false, source);

    out_snapshot.accent = ResolveWinUI3Entry(
        root_resources, app_resources, primary_theme, secondary_theme,
        {L"AccentFillColorDefaultBrush", L"AccentFillColorDefault",
         L"SystemControlHighlightAccentBrush", L"SystemAccentColor"},
        true, source);
    if (!out_snapshot.accent.available) {
      Color ui_accent{};
      if (QueryUISettingsAccent(effective_brightness, ui_accent)) {
        out_snapshot.accent.available = true;
        out_snapshot.accent.color = ui_accent;
        out_snapshot.accent.source = source;
      }
    }

    out_snapshot.selected_background = ResolveWinUI3Entry(
        root_resources, app_resources, primary_theme, secondary_theme,
        {L"TextControlSelectionHighlightColor", L"AccentFillColorSelectedTextBackgroundBrush",
         L"SystemControlHighlightAccentBrush", L"SystemColorHighlightColor"},
        true, source);

    out_snapshot.selected_text = ResolveWinUI3Entry(
        root_resources, app_resources, primary_theme, secondary_theme,
        {L"TextOnAccentFillColorSelectedTextBrush", L"TextOnAccentFillColorPrimaryBrush",
         L"SystemControlHighlightAltChromeWhiteBrush", L"SystemColorHighlightTextColor"},
        false, source);

    out_snapshot.unfocused_selected_background = ResolveWinUI3Entry(
        root_resources, app_resources, primary_theme, secondary_theme,
        {L"SubtleFillColorSecondaryBrush", L"SubtleFillColorSecondary",
         L"SystemControlBackgroundListLowBrush", L"SystemColorButtonFaceColor"},
        false, source);

    out_snapshot.unfocused_selected_text = ResolveWinUI3Entry(
        root_resources, app_resources, primary_theme, secondary_theme,
        {L"TextFillColorPrimaryBrush", L"TextFillColorPrimary", L"SystemColorButtonTextColor"},
        false, source);

    out_snapshot.focus_ring = ResolveWinUI3Entry(
        root_resources, app_resources, primary_theme, secondary_theme,
        {L"FocusStrokeColorOuterBrush", L"FocusStrokeColorOuter",
         L"SystemControlFocusVisualPrimaryBrush", L"SystemColorWindowTextColor"},
        false, source);

    return true;
  } catch (const winrt::hresult_error& e) {
    NATIVEAPI_LOG_WARN("SystemColors",
                       "WinUI3 system colors query failed: " << winrt::to_string(e.message()));
    return false;
  } catch (...) {
    NATIVEAPI_LOG_WARN("SystemColors", "WinUI3 system colors query failed unexpectedly");
    return false;
  }
}

}  // namespace nativeapi
