#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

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
 * @brief Singleton for enumerating installed font families and observing font
 *        installation and removal.
 *
 * Platform data sources:
 * - macOS: CoreText `CTFontManagerCopyAvailableFontFamilyNames()`, AppKit
 *   `NSFontManager` localized names and fixed-pitch traits, and
 *   `kCTFontManagerRegisteredFontsChangedNotification`.
 * - Windows: DirectWrite `IDWriteFactory::GetSystemFontCollection(..., TRUE)`
 *   (canonical en-US + user-locale display names) and `WM_FONTCHANGE` monitoring.
 * - Linux: Pango `pango_font_map_list_families()` and GLib `GFileMonitor` on
 *   user/system font directories.
 *
 * Failure and empty-list semantics:
 * - On unsupported platforms, `IsSupported()` returns `false`, `GetFamilies()`
 *   returns an empty vector, `HasFamily()` returns `false`, `GetFamilyInfo()`
 *   returns `is_available = false`, and `Refresh()` returns `false`.
 * - If a previously selected font family is uninstalled, `HasFamily()` returns
 *   `false`, `GetFamilyInfo()` returns `is_available = false`, and subscribers
 *   receive `FontListChangedEvent` listing it in `GetRemovedFamilies()`.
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
   * @brief Re-enumerates available system font families and updates the cache.
   *
   * If any families were installed or removed since the previous enumeration,
   * emits `FontListChangedEvent` asynchronously to registered listeners. On
   * enumeration failure, returns `false` and retains the previous cache.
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
