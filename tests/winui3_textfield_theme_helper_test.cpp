// Unit tests for WinUI 3 TextField placeholder palette, contrast validation,
// and effective dark/light theme resolution (src/platform/windows/winui3_textfield_theme_helper.h).
#include "../src/platform/windows/winui3_textfield_theme_helper.h"

#include <cstdio>
#include <optional>
#include <string>

using namespace nativeapi;
using namespace nativeapi::winui3_textfield_theme;

namespace {

int g_failures = 0;

void Check(bool ok, const std::string& what) {
  if (!ok) {
    std::printf("FAIL %s\n", what.c_str());
    ++g_failures;
  } else {
    std::printf("PASS %s\n", what.c_str());
  }
}

bool SameColor(Color a, Color b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

}  // namespace

int main() {
  const Color kBlack = Color::FromRGBA(0, 0, 0, 255);
  const Color kDarkControlBg = Color::FromRGBA(0x1F, 0x1F, 0x1F, 255);
  const Color kWhite = Color::FromRGBA(255, 255, 255, 255);

  // 1. Canonical Dark palette has clear contrast on both plain (#000000) and
  //    bordered (#1F1F1F) dark TextField / PasswordBox surfaces.
  {
    const PlaceholderPalette dark = DefaultPlaceholderPalette(/*is_dark=*/true);
    Check(ColorLuma(dark.normal) >= 200, "dark default normal placeholder is light");
    Check(ContrastRatioOver(dark.normal, kBlack) >= 4.5,
          "dark default normal placeholder contrast >= 4.5 over #000000 plain background");
    Check(ContrastRatioOver(dark.normal, kDarkControlBg) >= 4.5,
          "dark default normal placeholder contrast >= 4.5 over #1F1F1F control fill");
    Check(ContrastRatioOver(dark.pointer_over, kBlack) >= 4.5,
          "dark default pointer-over placeholder contrast >= 4.5 over #000000");
    Check(ContrastRatioOver(dark.focused, kBlack) >= 3.0 &&
              ContrastRatioOver(dark.focused, kDarkControlBg) >= 3.0,
          "dark default focused placeholder contrast >= 3.0 on dark surfaces");
    Check(ContrastRatioOver(dark.disabled, kBlack) >= 2.5 &&
              ContrastRatioOver(dark.disabled, kDarkControlBg) >= 2.5,
          "dark default disabled placeholder contrast >= 2.5 on dark surfaces");
  }

  // 2. Canonical Light palette preserves WinUI 3 Fluent Light tokens (#9E000000 / #5C000000).
  {
    const PlaceholderPalette light = DefaultPlaceholderPalette(/*is_dark=*/false);
    Check(ColorLuma(light.normal) <= 64, "light default normal placeholder is dark");
    Check(SameColor(CompositeOver(light.normal, kWhite), Color::FromRGBA(0x61, 0x61, 0x61, 255)),
          "light default normal composites to #616161 over #FFFFFF");
    Check(ContrastRatioOver(light.normal, kWhite) >= 4.5,
          "light default normal placeholder contrast >= 4.5 over #FFFFFF");
    Check(ContrastRatioOver(light.focused, kWhite) >= 3.0,
          "light default focused placeholder contrast >= 3.0 over #FFFFFF");
    Check(ContrastRatioOver(light.disabled, kWhite) >= 2.2,
          "light default disabled placeholder contrast >= 2.2 over #FFFFFF");
  }

  // 3. Leaked Light-theme brushes (#9E000000, #72000000, #5C000000) or transparent/low-contrast
  //    brushes are rejected in Dark mode and replaced with canonical Dark Fluent tokens.
  {
    const PlaceholderPalette dark_defaults = DefaultPlaceholderPalette(/*is_dark=*/true);
    const PlaceholderPalette light_defaults = DefaultPlaceholderPalette(/*is_dark=*/false);

    const PlaceholderPalette resolved_from_leaked_light = ResolvePlaceholderPalette(
        /*is_dark=*/true,
        light_defaults.normal,
        light_defaults.pointer_over,
        light_defaults.focused,
        light_defaults.disabled);
    Check(SameColor(resolved_from_leaked_light.normal, dark_defaults.normal),
          "dark mode rejects leaked light normal placeholder (#9E000000)");
    Check(SameColor(resolved_from_leaked_light.pointer_over, dark_defaults.pointer_over),
          "dark mode rejects leaked light pointer-over placeholder");
    Check(SameColor(resolved_from_leaked_light.focused, dark_defaults.focused),
          "dark mode rejects leaked light focused placeholder");
    Check(SameColor(resolved_from_leaked_light.disabled, dark_defaults.disabled),
          "dark mode rejects leaked light disabled placeholder (#5C000000)");

    const PlaceholderPalette resolved_from_bad_dark = ResolvePlaceholderPalette(
        /*is_dark=*/true,
        Color::FromRGBA(255, 255, 255, 0),     // fully transparent
        Color::FromRGBA(255, 255, 255, 0x20),  // too faint
        Color::FromRGBA(40, 40, 40, 255),      // dark gray on dark surface
        Color::FromRGBA(31, 31, 31, 255));     // identical to #1F1F1F fill
    Check(SameColor(resolved_from_bad_dark.normal, dark_defaults.normal) &&
              SameColor(resolved_from_bad_dark.pointer_over, dark_defaults.pointer_over) &&
              SameColor(resolved_from_bad_dark.focused, dark_defaults.focused) &&
              SameColor(resolved_from_bad_dark.disabled, dark_defaults.disabled),
          "dark mode rejects transparent, faint, and dark-luma candidates");
  }

  // 4. Leaked Dark-theme brushes are rejected in Light mode.
  {
    const PlaceholderPalette dark_defaults = DefaultPlaceholderPalette(/*is_dark=*/true);
    const PlaceholderPalette light_defaults = DefaultPlaceholderPalette(/*is_dark=*/false);

    const PlaceholderPalette resolved_from_leaked_dark = ResolvePlaceholderPalette(
        /*is_dark=*/false,
        dark_defaults.normal,
        dark_defaults.pointer_over,
        dark_defaults.focused,
        dark_defaults.disabled);
    Check(SameColor(resolved_from_leaked_dark.normal, light_defaults.normal) &&
              SameColor(resolved_from_leaked_dark.pointer_over, light_defaults.pointer_over) &&
              SameColor(resolved_from_leaked_dark.focused, light_defaults.focused) &&
              SameColor(resolved_from_leaked_dark.disabled, light_defaults.disabled),
          "light mode rejects leaked dark placeholders");
  }

  // The stock secondary token should give the same hint as no override:
  // exact 140 over #000000 plain surfaces and exact 149 over #1F1F1F rounded/password fills.
  {
    const Color stock = Color::FromRGBA(255, 255, 255, 0xC5);
    const auto dark = ResolvePlaceholderPalette(true, stock, stock, std::nullopt, std::nullopt);
    const Color plain = CompositeOver(dark.normal, kBlack);
    const Color bordered = CompositeOver(dark.normal, kDarkControlBg);
    Check(SameColor(plain, Color::FromRGBA(140, 140, 140, 255)) &&
              SameColor(dark.normal, dark.pointer_over),
          "dark idle and hover hints composite to exact 140 over #000000");
    Check(SameColor(bordered, Color::FromRGBA(149, 149, 149, 255)),
          "dark rounded/password hints composite to exact 149 over #1F1F1F");
    Check(dark.focused.a == 0x8B && dark.disabled.a == 0x5D,
          "focused and disabled fallback colors are unchanged");

    // Passing the resolved dark default back in is idempotent.
    const auto idempotent = ResolvePlaceholderPalette(
        true, dark.normal, dark.pointer_over, dark.focused, dark.disabled);
    Check(SameColor(idempotent.normal, dark.normal) &&
              SameColor(idempotent.pointer_over, dark.pointer_over) &&
              SameColor(idempotent.focused, dark.focused) &&
              SameColor(idempotent.disabled, dark.disabled),
          "resolved dark placeholder palette is idempotent");
  }

  // 5. Valid custom/native Fluent candidates passing contrast checks are preserved.
  {
    const Color custom_dark_normal = Color::FromRGBA(230, 232, 240, 0xC8);
    const Color custom_dark_white_alpha = Color::FromRGBA(255, 255, 255, 0xB0);
    const Color custom_dark_focused = Color::FromRGBA(220, 220, 225, 0x90);
    const Color custom_dark_disabled = Color::FromRGBA(235, 235, 235, 0x66);
    const PlaceholderPalette dark_custom = ResolvePlaceholderPalette(
        /*is_dark=*/true,
        custom_dark_normal,
        custom_dark_white_alpha,
        custom_dark_focused,
        custom_dark_disabled);
    Check(SameColor(dark_custom.normal, custom_dark_normal) &&
              SameColor(dark_custom.pointer_over, custom_dark_white_alpha) &&
              SameColor(dark_custom.focused, custom_dark_focused) &&
              SameColor(dark_custom.disabled, custom_dark_disabled),
          "dark mode preserves valid high-contrast native dictionary tokens");

    const Color custom_light_normal = Color::FromRGBA(20, 20, 24, 0xA8);
    const Color custom_light_focused = Color::FromRGBA(24, 24, 24, 0x7A);
    const Color custom_light_disabled = Color::FromRGBA(30, 30, 30, 0x60);
    const PlaceholderPalette light_custom = ResolvePlaceholderPalette(
        /*is_dark=*/false,
        custom_light_normal,
        custom_light_normal,
        custom_light_focused,
        custom_light_disabled);
    Check(SameColor(light_custom.normal, custom_light_normal) &&
              SameColor(light_custom.focused, custom_light_focused) &&
              SameColor(light_custom.disabled, custom_light_disabled),
          "light mode preserves valid high-contrast native dictionary tokens");
  }

  // 6. Missing candidates fall back cleanly to canonical palettes.
  {
    const PlaceholderPalette dark_missing =
        ResolvePlaceholderPalette(true, std::nullopt, std::nullopt, std::nullopt, std::nullopt);
    const PlaceholderPalette dark_defaults = DefaultPlaceholderPalette(true);
    Check(SameColor(dark_missing.normal, dark_defaults.normal) &&
              SameColor(dark_missing.disabled, dark_defaults.disabled),
          "missing dark candidates fall back to canonical dark palette");
  }

  // 7. Theme resolution precedence: explicit root RequestedTheme > loaded ActualTheme > fallback.
  {
    Check(ResolveTextFieldIsDark(ThemeHint::Dark, ThemeHint::Light, false),
          "explicit Dark root overrides stale Light control ActualTheme and Light fallback");
    Check(!ResolveTextFieldIsDark(ThemeHint::Light, ThemeHint::Dark, true),
          "explicit Light root overrides stale Dark control ActualTheme and Dark fallback");
    Check(ResolveTextFieldIsDark(ThemeHint::Default, ThemeHint::Dark, false),
          "Default root defers to loaded Dark ActualTheme");
    Check(!ResolveTextFieldIsDark(ThemeHint::Default, ThemeHint::Light, true),
          "Default root defers to loaded Light ActualTheme");
    Check(ResolveTextFieldIsDark(ThemeHint::Default, std::nullopt, true),
          "detached control with Default root defers to Dark fallback brightness");
    Check(!ResolveTextFieldIsDark(ThemeHint::Default, std::nullopt, false),
          "detached control with Default root defers to Light fallback brightness");
    Check(ResolveTextFieldIsDark(ThemeHint::Default, ThemeHint::Default, true),
          "Default ActualTheme defers to Dark fallback brightness");
  }

  return g_failures == 0 ? 0 : 1;
}
