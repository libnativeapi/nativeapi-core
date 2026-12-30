#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

/**
 * @brief Status of a native font match query returned by FontManager::ResolveFont().
 */
enum class FontMatchStatus {
  /** Native font match resolution is unavailable or failed on this backend. */
  Unavailable,
  /** A native font face was resolved by the active platform text engine. */
  Resolved
};

/**
 * @brief Granularity at which the active backend inspects font substitution
 *        and missing-glyph fallback.
 */
enum class FontFallbackGranularity {
  /** Fallback inspection is unavailable on this platform or backend. */
  Unavailable,
  /** Fallback is determined at the font-family substitution level only. */
  Family,
  /** Fallback is determined at the font-face level (family, weight, and style). */
  Face,
  /**
   * Fallback is determined per character / glyph run, distinguishing primary
   * face selection from missing-glyph substitution on sample text.
   */
  GlyphRun
};

/**
 * @brief How a font family matches requested numeric weights (100-900) on the
 *        active backend.
 */
enum class FontWeightMatchingMode {
  /** Weight matching capability cannot be determined on this backend. */
  Unavailable,
  /**
   * Discrete installed faces only; requested weights snap to the closest
   * installed face (or apply synthetic emboldening where supported).
   */
  DiscreteFaces,
  /**
   * Continuous variable-font weight axis (`wght`) within `[min_weight, max_weight]`;
   * weights outside the axis clamp to the nearest supported endpoint.
   */
  VariableAxis
};

/**
 * @brief Metadata for a single available font family.
 *
 * Relationship between `display_name` and `name`:
 * - `name` is the canonical, renderable font family name accepted by text
 *   rendering and measurement APIs (such as `View::MeasureText()`,
 *   `View::MeasureFontMetrics()`, and `Label::SetFontFamily()`).
 * - `display_name` is the localized user-facing label intended for UI font
 *   pickers. When the platform has no distinct localized name for the current
 *   locale, `display_name` equals `name`.
 * - Each family appears once regardless of how many weights, widths, or italic
 *   faces are installed for that family.
 */
struct FontFamilyInfo {
  /** Canonical renderable family name (empty when unavailable). */
  std::string name;
  /** Localized user-facing display name (equals `name` if not localized). */
  std::string display_name;
  /** True when the font family is fixed-pitch / monospaced. */
  bool is_monospace = false;
  /** True when this family is present in the system's current font list. */
  bool is_available = false;
};

/**
 * @brief Request parameters for FontManager::ResolveFont().
 *
 * Units and normalization:
 * - `font_size` is in logical points (pt on macOS, DIPs at 96 DPI on Windows,
 *   logical pixels on Linux). Values <= 0 or non-finite select the active
 *   backend's default system UI font size.
 * - `font_weight` is an OpenType/CSS numeric weight in `[100, 900]` (400 =
 *   Regular, 700 = Bold). Values <= 0 default to 400; positive values outside
 *   `[100, 900]` are clamped.
 * - `sample_text` is optional UTF-8 text. When non-empty and the backend
 *   supports `FontFallbackGranularity::GlyphRun`, the resolver also checks
 *   whether any glyphs require a secondary fallback font beyond the primary
 *   matched face.
 */
struct FontMatchOptions {
  /**
   * Requested font family name. Empty string, `"system-ui"`, or `"sans-serif"`
   * selects the platform UI font; `"monospace"` or `"ui-monospace"` selects
   * the system monospace font; `"serif"` or `"ui-serif"` selects the serif font.
   */
  std::string font_family;
  /** Requested font size in logical points; values <= 0 use the backend default. */
  double font_size = 0.0;
  /** Requested numeric font weight in `[100, 900]`; values <= 0 default to 400. */
  int font_weight = 400;
  /** Whether italic or oblique slant is requested. */
  bool italic = false;
  /** Optional UTF-8 sample text used to inspect per-glyph missing-character fallback. */
  std::string sample_text;
};

/**
 * @brief Actual font face, weight, and fallback result returned by
 *        FontManager::ResolveFont().
 *
 * Unavailable semantics:
 * - When the platform or active backend cannot reliably inspect the resolved
 *   font face, `status` is `FontMatchStatus::Unavailable` and `is_available`
 *   is `false`. Callers must check `is_available` rather than assuming fallback
 *   values.
 *
 * Fallback flags:
 * - `is_family_fallback`: true when an explicit (non-empty, non-generic)
 *   `requested_family` was not installed and the backend substituted another
 *   font family.
 * - `is_weight_approximated`: true when `resolved_weight` differs from
 *   `requested_weight`, or synthetic emboldening (`is_synthetic_bold`) was
 *   applied because no native face or variable axis matched `requested_weight`.
 * - `is_glyph_fallback`: true when `sample_text` was provided, the backend
 *   supports `FontFallbackGranularity::GlyphRun`, and at least one character
 *   fell back to a secondary font (`glyph_fallback_families`).
 * - `is_fallback`: true when any of `is_family_fallback`,
 *   `is_weight_approximated`, `is_glyph_fallback`, `is_synthetic_bold`, or
 *   `is_synthetic_italic` is true.
 */
struct FontMatchResult {
  /** Whether resolution succeeded natively or is unavailable on this backend. */
  FontMatchStatus status = FontMatchStatus::Unavailable;
  /** Convenience flag equal to `status == FontMatchStatus::Resolved`. */
  bool is_available = false;
  /** Active text backend that performed resolution (e.g. `"CoreText"`, `"DirectWrite/WinUI3"`, `"Win32/GDI"`, `"Pango/GTK4"`, `"Pango/GTK3"`). */
  std::string backend;
  /** Original requested font family name (may be empty or a generic alias). */
  std::string requested_family;
  /** Actual resolved canonical font family name (empty when unavailable). */
  std::string resolved_family;
  /** Actual resolved font face or style name (e.g. `"Regular"`, `"Semibold"`, `"Bold Italic"`). */
  std::string resolved_face;
  /** Unique PostScript or full face identifier when reliably available (empty otherwise). */
  std::string postscript_name;
  /** Effective font size in logical points (> 0 when resolved). */
  double font_size = 0.0;
  /** Normalized requested numeric font weight in `[100, 900]`. */
  int requested_weight = 400;
  /** Actual resolved numeric font weight reported by the native face (0 when unavailable). */
  int resolved_weight = 0;
  /** Whether italic or oblique slant was requested. */
  bool requested_italic = false;
  /** Whether the resolved face is italic or oblique (native or synthesized). */
  bool resolved_italic = false;
  /** True when the resolved face is backed by a variable font with a `wght` axis on this backend. */
  bool is_variable_font = false;
  /** True when the backend applies synthetic emboldening to approximate the requested weight. */
  bool is_synthetic_bold = false;
  /** True when the backend applies synthetic obliquing/slanted rendering for italic. */
  bool is_synthetic_italic = false;
  /** True when an explicit requested family was missing and substituted by another family. */
  bool is_family_fallback = false;
  /** True when the resolved face's native weight differs from `requested_weight` or is synthesized. */
  bool is_weight_approximated = false;
  /** True when one or more characters in `sample_text` fell back to a secondary font. */
  bool is_glyph_fallback = false;
  /** True when any family substitution, weight approximation, synthesis, or glyph fallback occurred. */
  bool is_fallback = false;
  /** Granularity at which fallback was inspected by this backend. */
  FontFallbackGranularity fallback_granularity = FontFallbackGranularity::Unavailable;
  /** Distinct secondary family names used for missing glyphs in `sample_text` (empty if none or unavailable). */
  std::vector<std::string> glyph_fallback_families;
};

/**
 * @brief Metadata for a single concrete font face within a font family,
 *        returned by FontManager::GetFamilyFaceAt().
 */
struct FontFaceInfo {
  /** True when this face entry is valid and populated from native font data. */
  bool is_available = false;
  /** Canonical font family name this face belongs to. */
  std::string family_name;
  /** Face or style name within the family (e.g. `"Light"`, `"Regular"`, `"Semibold Italic"`). */
  std::string face_name;
  /** PostScript or unique native face identifier when reliably available (empty otherwise). */
  std::string postscript_name;
  /** Native numeric OpenType/CSS weight of this face (typically 100-900; 0 if unknown). */
  int weight = 0;
  /** True when this face is natively italic or oblique. */
  bool italic = false;
  /** True when this face exposes a variable weight (`wght`) axis on the active backend. */
  bool is_variable = false;
  /** Minimum weight supported by this face (equals `weight` for static faces). */
  int min_weight = 0;
  /** Maximum weight supported by this face (equals `weight` for static faces). */
  int max_weight = 0;
};

/**
 * @brief Supported weights, variable-font range, and fallback granularity for
 *        a font family on the active backend, returned by
 *        FontManager::GetFamilyCapabilities().
 *
 * Generic aliases (`""`, `"system-ui"`, `"sans-serif"`, `"monospace"`,
 * `"ui-monospace"`, `"serif"`, `"ui-serif"`) resolve to the active backend's
 * concrete system family. Explicit non-generic family names that are not
 * installed return `is_available == false`.
 */
struct FontFamilyCapabilities {
  /** True when the family exists and its capabilities were queried natively. */
  bool is_available = false;
  /** Active backend that reported these capabilities. */
  std::string backend;
  /** Original requested font family name. */
  std::string requested_family;
  /** Resolved canonical font family name (empty when unavailable). */
  std::string resolved_family;
  /** How this family matches requested weights (discrete faces vs variable axis). */
  FontWeightMatchingMode weight_matching_mode = FontWeightMatchingMode::Unavailable;
  /** True when the family supports a continuous variable weight (`wght`) axis on this backend. */
  bool is_variable_weight = false;
  /** Minimum natively supported numeric weight (100-900; 0 when unavailable). */
  int min_weight = 0;
  /** Maximum natively supported numeric weight (100-900; 0 when unavailable). */
  int max_weight = 0;
  /** True when the family has at least one native italic or oblique face. */
  bool supports_italic = false;
  /** Granularity at which substitution and missing-glyph fallback are inspected. */
  FontFallbackGranularity fallback_granularity = FontFallbackGranularity::Unavailable;
  /** Number of distinct installed faces queryable via FontManager::GetFamilyFaceAt(). */
  size_t face_count = 0;
  /** Ordered face names corresponding 1:1 with indices `0 .. face_count - 1`. */
  std::vector<std::string> face_names;
};

/**
 * @brief Base class for font manager events.
 */
class FontManagerEvent : public Event {
 public:
  virtual ~FontManagerEvent() = default;

  std::string GetTypeName() const override { return "FontManagerEvent"; }
};

/**
 * @brief Emitted when the set of available system font families changes.
 *
 * Carries the canonical renderable family names that were added or removed
 * since the previous snapshot.
 */
class FontListChangedEvent : public FontManagerEvent {
 public:
  FontListChangedEvent(std::vector<std::string> added_families,
                       std::vector<std::string> removed_families)
      : added_families_(std::move(added_families)),
        removed_families_(std::move(removed_families)) {}

  /**
   * @brief Returns canonical family names newly available since the previous snapshot.
   */
  std::vector<std::string> GetAddedFamilies() const { return added_families_; }

  /**
   * @brief Returns canonical family names removed since the previous snapshot.
   */
  std::vector<std::string> GetRemovedFamilies() const { return removed_families_; }

  std::string GetTypeName() const override { return "FontListChangedEvent"; }

 private:
  std::vector<std::string> added_families_;
  std::vector<std::string> removed_families_;
};

/**
 * @brief Singleton for enumerating installed font families, inspecting actual
 *        resolved font faces/weights/fallback outcomes, and observing font
 *        installation and removal.
 *
 * Platform data sources:
 * - macOS: CoreText (`CTFontManagerCopyAvailableFontFamilyNames()`,
 *   `CTFontCopyVariationAxes()`, `CTFontCopyTable(kCTFontTableOS2)`, `CTLine`
 *   run fallback inspection), AppKit `NSFont` / `NSFontManager`, and
 *   `kCTFontManagerRegisteredFontsChangedNotification`.
 * - Windows: DirectWrite (`IDWriteFactory::GetSystemFontCollection(..., TRUE)`,
 *   `IDWriteFontFamily::GetFirstMatchingFont()`, `IDWriteFontFace5` variation
 *   axes, `IDWriteFontFallback::MapCharacters()`), classic Win32/GDI face
 *   realization (`IDWriteGdiInterop::ConvertFontToLOGFONT`, `GetTextFaceW`,
 *   `GetOutlineTextMetricsW`) when `ViewBackend::Native` is active, and
 *   `WM_FONTCHANGE` monitoring.
 * - Linux: Pango (`pango_font_map_list_families()`, `pango_font_map_load_font()`,
 *   `pango_layout_get_iter()` run inspection, optional HarfBuzz `wght` axis
 *   inspection) and GLib `GFileMonitor` on user/system font directories.
 *
 * Failure and empty-list semantics:
 * - On unsupported platforms, `IsSupported()` and `IsFontMatchingSupported()`
 *   return `false`, `GetFamilies()` returns an empty vector, `HasFamily()`
 *   returns `false`, `GetFamilyInfo()` returns `is_available = false`,
 *   `ResolveFont()` returns `status = FontMatchStatus::Unavailable`,
 *   `GetFamilyCapabilities()` and `GetFamilyFaceAt()` return
 *   `is_available = false`, and `Refresh()` returns `false`.
 * - If a previously selected font family is uninstalled, `HasFamily()` returns
 *   `false`, `GetFamilyInfo()` returns `is_available = false`, and subscribers
 *   receive `FontListChangedEvent` listing it in `GetRemovedFamilies()`.
 * - Calling `Refresh()` (or receiving a native font-change notification) clears
 *   cached font match, capability, and view text/font metrics caches so
 *   subsequent queries observe updated system fonts.
 * - If a platform enumeration call fails transiently, `Refresh()` returns
 *   `false` and preserves the previously cached font list rather than treating
 *   the failure as all fonts being removed.
 *
 * Example usage:
 * @code
 * auto& fonts = nativeapi::FontManager::GetInstance();
 * if (nativeapi::FontManager::IsSupported()) {
 *   for (const auto& name : fonts.GetFamilies()) {
 *     auto info = fonts.GetFamilyInfo(name);
 *     (void)info.display_name;
 *   }
 *   if (nativeapi::FontManager::IsFontMatchingSupported()) {
 *     nativeapi::FontMatchOptions req;
 *     req.font_family = "system-ui";
 *     req.font_size = 13.0;
 *     req.font_weight = 600;
 *     req.sample_text = "Hello";
 *     auto matched = fonts.ResolveFont(req);
 *     auto caps = fonts.GetFamilyCapabilities(req.font_family);
 *     (void)matched.resolved_weight;
 *     (void)caps.is_variable_weight;
 *   }
 *   auto id = fonts.AddListener<nativeapi::FontListChangedEvent>(
 *       [](const nativeapi::FontListChangedEvent& event) {
 *         (void)event.GetAddedFamilies();
 *         (void)event.GetRemovedFamilies();
 *       });
 *   fonts.Refresh();
 *   fonts.RemoveListener(id);
 * }
 * @endcode
 */
class FontManager : public EventEmitter<FontManagerEvent> {
 public:
  /**
   * @brief Checks if system font family enumeration is supported on this platform.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - CoreText & AppKit NSFontManager
   * - Windows: ✅ Fully supported - DirectWrite system font collection & WM_FONTCHANGE
   * - Linux: ✅ Fully supported - Pango font map & font directory monitoring
   * - Android: ❌ Not implemented - Returns false
   * - iOS: ❌ Not implemented - Returns false
   * - OpenHarmony: ❌ Not implemented - Returns false
   */
  static bool IsSupported();

  /**
   * @brief Checks if native font face matching and weight capability inspection
   *        (`ResolveFont()`, `GetFamilyCapabilities()`, `GetFamilyFaceAt()`)
   *        are supported on this platform.
   *
   * @return True when the platform can reliably report resolved font faces,
   *         weights, and fallback status; false when unsupported.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - CoreText / AppKit face, variation axis, and CTLine glyph fallback inspection
   * - Windows: ✅ Fully supported - DirectWrite (WinUI 3) and DirectWrite + GDI realization (Win32/GDI), with IDWriteFontFallback glyph inspection
   * - Linux: ✅ Fully supported - Pango font loading, face inspection, and PangoLayout run fallback inspection
   * - Android: ❌ Not implemented - Returns false; queries return Unavailable
   * - iOS: ❌ Not implemented - Returns false; queries return Unavailable
   * - OpenHarmony: ❌ Not implemented - Returns false; queries return Unavailable
   */
  static bool IsFontMatchingSupported();

  /**
   * @brief Returns the singleton instance of FontManager.
   */
  static FontManager& GetInstance();

  /**
   * @brief Destructor. Shuts down event delivery and stops native font monitoring.
   */
  virtual ~FontManager();

  FontManager(const FontManager&) = delete;
  FontManager& operator=(const FontManager&) = delete;
  FontManager(FontManager&&) = delete;
  FontManager& operator=(FontManager&&) = delete;

  /**
   * @brief Returns deduplicated, sorted canonical renderable font family names.
   *
   * Multiple weights, widths, or italic faces of the same family are collapsed
   * to a single entry. Returns an empty vector if no fonts are enumerable or
   * the backend is unsupported.
   */
  std::vector<std::string> GetFamilies() const;

  /**
   * @brief Returns a map from canonical renderable family name to localized display name.
   *
   * Returns an empty map if no fonts are enumerable or the backend is unsupported.
   */
  std::map<std::string, std::string> GetFamilyDisplayNames() const;

  /**
   * @brief Returns metadata for a specific font family.
   *
   * Matches exact canonical names first, then falls back to case-insensitive
   * matching on canonical and display names. When the family is not installed
   * (or was removed), returns a `FontFamilyInfo` with `is_available == false`.
   *
   * @param family_name Canonical or display name of the font family.
   * @return Metadata struct for the family.
   */
  FontFamilyInfo GetFamilyInfo(const std::string& family_name) const;

  /**
   * @brief Checks whether a font family is currently available on the system.
   *
   * @param family_name Canonical or display name of the font family.
   * @return True if the family is present in the current enumerated list.
   */
  bool HasFamily(const std::string& family_name) const;

  /**
   * @brief Resolves the actual font family, face, weight, and fallback outcome
   *        for a font request using the active backend's native text engine.
   *
   * Uses the same font resolution path as `View::MeasureText()`,
   * `View::MeasureFontMetrics()`, and native label rendering on the active
   * backend (for example, DirectWrite on WinUI 3 vs GDI realization on classic
   * Win32/GDI). On unsupported backends or when resolution fails, returns
   * `status == FontMatchStatus::Unavailable` (`is_available == false`).
   *
   * @param options Requested family, logical size in points, numeric weight
   *                (100-900), italic flag, and optional UTF-8 sample text.
   * @return Resolved face, weight, and fallback details, or an unavailable
   *         result when native resolution cannot be performed reliably.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - CoreText / AppKit resolution with CTLine per-glyph fallback inspection
   * - Windows: ✅ Fully supported - DirectWrite (WinUI 3) or DirectWrite + GDI realization (Win32/GDI) with IDWriteFontFallback inspection
   * - Linux: ✅ Fully supported - Pango font loading and PangoLayout per-glyph fallback inspection
   * - Android: ❌ Not implemented - Returns FontMatchStatus::Unavailable
   * - iOS: ❌ Not implemented - Returns FontMatchStatus::Unavailable
   * - OpenHarmony: ❌ Not implemented - Returns FontMatchStatus::Unavailable
   */
  FontMatchResult ResolveFont(const FontMatchOptions& options) const;

  /**
   * @brief Queries supported weights, variable-font range, italic support, and
   *        fallback granularity for a font family on the active backend.
   *
   * Generic aliases (`""`, `"system-ui"`, `"sans-serif"`, `"monospace"`,
   * `"ui-monospace"`, `"serif"`, `"ui-serif"`) resolve to the active backend's
   * concrete system family. Explicit non-generic family names that are not
   * installed return `is_available == false`.
   *
   * @param family_name Canonical family name, localized display name, or generic alias.
   * @return Family weight and fallback capabilities (`is_available == false` when
   *         the family is missing or the backend is unsupported).
   *
   * @see ResolveFont() for platform availability.
   */
  FontFamilyCapabilities GetFamilyCapabilities(const std::string& family_name) const;

  /**
   * @brief Returns detailed metadata for one installed face of a font family.
   *
   * Face indices are zero-based in `[0, GetFamilyCapabilities(family_name).face_count)`
   * and ordered by ascending numeric weight, upright before italic, then face name.
   *
   * @param family_name Canonical family name, localized display name, or generic alias.
   * @param index Zero-based face index within the family.
   * @return Face metadata with `is_available == false` if the family is missing,
   *         `index` is out of range, or the backend is unsupported.
   *
   * @see ResolveFont() for platform availability.
   */
  FontFaceInfo GetFamilyFaceAt(const std::string& family_name, size_t index) const;

  /**
   * @brief Re-enumerates available system font families and invalidates font
   *        resolution, capability, and text/font metrics caches.
   *
   * If any families were installed or removed since the previous enumeration,
   * emits `FontListChangedEvent` asynchronously to registered listeners. On
   * enumeration failure, returns `false` and retains the previous family cache.
   *
   * @return True if enumeration succeeded; false if unsupported or failed.
   */
  bool Refresh();

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  FontManager();

  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
