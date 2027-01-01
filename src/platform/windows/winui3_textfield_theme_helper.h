#pragma once

// Theme and contrast resolution helpers for WinUI 3 TextBox / PasswordBox
// placeholder brushes. Kept free of Win32/WinRT headers so the color and
// theme-precedence logic can be unit-tested on every host platform.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

#include "../../foundation/color.h"

namespace nativeapi {
namespace winui3_textfield_theme {

enum class PlaceholderRole {
  Normal,
  Focused,
  Disabled,
};

enum class ThemeHint {
  Default,
  Light,
  Dark,
};

struct PlaceholderPalette {
  Color normal;
  Color pointer_over;
  Color focused;
  Color disabled;
};

// ITU-R BT.601 luma (0..255), matching XamlView::SetBackgroundColor's dark/light check.
inline int ColorLuma(Color c) {
  return (static_cast<int>(c.r) * 299 + static_cast<int>(c.g) * 587 + static_cast<int>(c.b) * 114) /
         1000;
}

// Alpha-composites `fg` over an opaque background `bg`.
inline Color CompositeOver(Color fg, Color bg) {
  const double a = static_cast<double>(fg.a) / 255.0;
  const double inv = 1.0 - a;
  auto blend = [a, inv](unsigned char f, unsigned char b) -> unsigned char {
    const long v = std::lround(static_cast<double>(f) * a + static_cast<double>(b) * inv);
    return static_cast<unsigned char>((std::clamp)(v, 0L, 255L));
  };
  return Color::FromRGBA(blend(fg.r, bg.r), blend(fg.g, bg.g), blend(fg.b, bg.b), 255);
}

// Relative luminance per WCAG 2.x (0.0..1.0) for an opaque sRGB color.
inline double RelativeLuminance(Color c) {
  auto linearize = [](unsigned char ch) -> double {
    const double s = static_cast<double>(ch) / 255.0;
    return s <= 0.03928 ? (s / 12.92) : std::pow((s + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * linearize(c.r) + 0.7152 * linearize(c.g) + 0.0722 * linearize(c.b);
}

// WCAG 2.x contrast ratio (1.0..21.0) of `fg` composited over `bg` against `bg`.
inline double ContrastRatioOver(Color fg, Color bg) {
  const Color rendered = CompositeOver(fg, bg);
  const double l1 = RelativeLuminance(rendered);
  const double l2 = RelativeLuminance(bg);
  const double hi = (std::max)(l1, l2);
  const double lo = (std::min)(l1, l2);
  return (hi + 0.05) / (lo + 0.05);
}

// On dark surfaces the default secondary brush (#C5FFFFFF) is nearly as bright
// as entered text, and pure white at 55% alpha (#8CFFFFFF) lifts to 154 over
// #1F1F1F dark field fills vs 140 over #000000 plain backgrounds. Use #B2C8C8C8
// (200 gray at ~70% alpha) for idle/hover hints so plain dark fields stay at
// 140 and #1F1F1F rounded/password fields composite to 149 while retaining
// Fluent focused and disabled colors and the standard light palette.
// - Light: TextFillColorSecondary (#9E000000), Tertiary (#72000000), Disabled (#5C000000)
inline PlaceholderPalette DefaultPlaceholderPalette(bool is_dark) {
  if (is_dark) {
    return PlaceholderPalette{
        Color::FromRGBA(200, 200, 200, 0xB2),
        Color::FromRGBA(200, 200, 200, 0xB2),
        Color::FromRGBA(255, 255, 255, 0x8B),
        Color::FromRGBA(255, 255, 255, 0x5D),
    };
  }
  return PlaceholderPalette{
      Color::FromRGBA(0, 0, 0, 0x9E),
      Color::FromRGBA(0, 0, 0, 0x9E),
      Color::FromRGBA(0, 0, 0, 0x72),
      Color::FromRGBA(0, 0, 0, 0x5C),
  };
}

// Validates a candidate placeholder brush color resolved from a WinUI 3
// ThemeDictionary against the target theme. Rejects transparent or
// opposite-polarity brushes (such as Light #9E000000 / #5C000000 leaking into
// Dark mode, which become invisible over #000000 plain surfaces and near-black
// over #1F1F1F dark control fills) and falls back to the canonical Fluent token.
inline Color SelectPlaceholderColor(std::optional<Color> candidate,
                                    Color fallback,
                                    bool is_dark,
                                    PlaceholderRole role) {
  if (!candidate.has_value()) {
    return fallback;
  }
  const Color c = *candidate;
  // XamlControlsResources can supply TextFillColorSecondary directly or
  // via TextControlPlaceholderForeground. Only remap that stock token.
  // Preserve custom theme colors that pass the existing contrast checks.
  if (is_dark && role == PlaceholderRole::Normal && c.r == 255 && c.g == 255 &&
      c.b == 255 && c.a == 0xC5) {
    return fallback;
  }
  unsigned char min_alpha = 0x70;
  double min_dark_contrast = 4.5;
  double min_light_contrast = 4.5;
  switch (role) {
    case PlaceholderRole::Normal:
      min_alpha = 0x70;
      min_dark_contrast = 4.5;
      min_light_contrast = 4.5;
      break;
    case PlaceholderRole::Focused:
      min_alpha = 0x60;
      min_dark_contrast = 3.0;
      min_light_contrast = 3.0;
      break;
    case PlaceholderRole::Disabled:
      min_alpha = 0x48;
      min_dark_contrast = 2.5;
      min_light_contrast = 2.2;
      break;
  }
  if (c.a < min_alpha) {
    return fallback;
  }
  const int luma = ColorLuma(c);
  if (is_dark) {
    if (luma < 160) {
      return fallback;
    }
    const Color dark_plain_bg = Color::FromRGBA(0, 0, 0, 255);
    const Color dark_control_bg = Color::FromRGBA(0x1F, 0x1F, 0x1F, 255);
    if (ContrastRatioOver(c, dark_plain_bg) < min_dark_contrast ||
        ContrastRatioOver(c, dark_control_bg) < min_dark_contrast) {
      return fallback;
    }
  } else {
    if (luma > 128) {
      return fallback;
    }
    const Color light_bg = Color::FromRGBA(255, 255, 255, 255);
    if (ContrastRatioOver(c, light_bg) < min_light_contrast) {
      return fallback;
    }
  }
  return c;
}

inline PlaceholderPalette ResolvePlaceholderPalette(
    bool is_dark,
    std::optional<Color> normal_candidate,
    std::optional<Color> pointer_over_candidate,
    std::optional<Color> focused_candidate,
    std::optional<Color> disabled_candidate) {
  const PlaceholderPalette fallback = DefaultPlaceholderPalette(is_dark);
  return PlaceholderPalette{
      SelectPlaceholderColor(normal_candidate, fallback.normal, is_dark, PlaceholderRole::Normal),
      SelectPlaceholderColor(pointer_over_candidate, fallback.pointer_over, is_dark,
                             PlaceholderRole::Normal),
      SelectPlaceholderColor(focused_candidate, fallback.focused, is_dark,
                             PlaceholderRole::Focused),
      SelectPlaceholderColor(disabled_candidate, fallback.disabled, is_dark,
                             PlaceholderRole::Disabled),
  };
}

// Resolves whether a TextField should use Dark placeholder styling given:
// 1. Explicit root RequestedTheme override (Dark/Light, or Default if inheriting),
// 2. Live control ActualTheme when loaded (or unset if detached),
// 3. Fallback effective brightness (Dark/Light) from window/app/system settings.
inline bool ResolveTextFieldIsDark(ThemeHint root_requested_theme,
                                   std::optional<ThemeHint> control_actual_theme,
                                   bool fallback_is_dark) {
  if (root_requested_theme == ThemeHint::Dark) {
    return true;
  }
  if (root_requested_theme == ThemeHint::Light) {
    return false;
  }
  if (control_actual_theme.has_value()) {
    if (*control_actual_theme == ThemeHint::Dark) {
      return true;
    }
    if (*control_actual_theme == ThemeHint::Light) {
      return false;
    }
  }
  return fallback_is_dark;
}

}  // namespace winui3_textfield_theme
}  // namespace nativeapi
