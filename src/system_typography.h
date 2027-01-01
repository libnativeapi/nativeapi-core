#pragma once

#include <memory>
#include <string>
#include <vector>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

/**
 * @brief Standard control size tiers for system-aligned UI controls.
 *
 * `Regular` is the default neutral tier. Not every operating system defines
 * native metrics for all five tiers; callers can inspect
 * `ControlSizingMetrics::is_native_tier` or
 * `SystemTypography::GetSupportedControlSizes()` to distinguish native OS
 * tiers from scaled fallback tiers.
 */
enum class ControlSize {
  /** Standard default control size tier. */
  Regular,
  /** Most compact control size tier (native on macOS). */
  Mini,
  /** Compact control size tier (native on macOS). */
  Small,
  /** Prominent control size tier (native on macOS). */
  Large,
  /** Extra-large control size tier (native on macOS 26+). */
  ExtraLarge
};

/**
 * @brief Description of a system preferred font.
 *
 * Units and scaling:
 * - `size` is in logical points (pt on macOS, DIPs at 96 DPI on Windows,
 *   logical pixels on Linux).
 * - `size` already incorporates the system's user text scaling where
 *   applicable. Callers must NOT multiply `size` by `display_scale_factor` or
 *   `text_scale_factor` again.
 */
struct SystemFontInfo {
  /** Preferred font family name (empty when unavailable). */
  std::string family_name;
  /** Preferred font size in logical points (> 0 when valid). */
  double size = 0.0;
  /** Numeric font weight in the range 100-900 (400 = Regular). */
  int weight = 400;
  /** Whether italic or oblique slant is active. */
  bool italic = false;
};

/**
 * @brief Recommended font size and height metrics for a control size tier.
 *
 * All dimensions are in logical points (pt / DIPs), decoupled from backing
 * pixel density so callers never double-apply display scaling.
 *
 * Missing-tier semantics:
 * - On platforms that do not natively define a requested `ControlSize` tier
 *   (for example `Mini`, `Small`, `Large`, or `ExtraLarge` on Windows/Linux,
 *   or `ExtraLarge` on macOS releases prior to macOS 26), `GetControlSizing()`
 *   still returns deterministic scaled values derived from the nearest native
 *   tier and sets `is_native_tier = false`.
 */
struct ControlSizingMetrics {
  /** The control size tier these metrics describe. */
  ControlSize control_size = ControlSize::Regular;
  /** True when the OS natively defines this tier; false when synthesized. */
  bool is_native_tier = false;
  /** Recommended control label font size in logical points. */
  double font_size = 0.0;
  /** Recommended standard single-line control height in logical points. */
  double standard_height = 0.0;
  /** Recommended minimum usable control height in logical points. */
  double min_height = 0.0;
};

/**
 * @brief Snapshot of the operating system's preferred fonts and scaling factors.
 */
struct SystemTypographySnapshot {
  /** True when system typography was successfully read from the OS. */
  bool valid = false;
  /** System preferred body / UI font. */
  SystemFontInfo body_font;
  /** System preferred label font. */
  SystemFontInfo label_font;
  /** System preferred monospaced / fixed-pitch font. */
  SystemFontInfo monospace_font;
  /**
   * User accessibility text scaling multiplier relative to the platform
   * baseline (1.0 = 100%). Informational only: font sizes in this snapshot
   * already reflect user text preferences.
   */
  double text_scale_factor = 1.0;
  /**
   * Primary display backing scale factor (e.g., 2.0 on Retina, 1.5 at 150%
   * Windows DPI). Informational only for pixel snapping; do not multiply
   * logical font sizes or control heights by this value.
   */
  double display_scale_factor = 1.0;
};

/**
 * @brief Base class for system typography change events.
 */
class SystemTypographyEvent : public Event {
 public:
  virtual ~SystemTypographyEvent() = default;

  std::string GetTypeName() const override { return "SystemTypographyEvent"; }
};

/**
 * @brief Emitted when system preferred fonts, text scale, or display settings change.
 */
class SystemTypographyChangedEvent : public SystemTypographyEvent {
 public:
  explicit SystemTypographyChangedEvent(SystemTypographySnapshot snapshot)
      : snapshot_(std::move(snapshot)) {}

  /**
   * @brief Returns the updated system typography snapshot.
   */
  SystemTypographySnapshot GetSnapshot() const { return snapshot_; }

  std::string GetTypeName() const override { return "SystemTypographyChangedEvent"; }

 private:
  SystemTypographySnapshot snapshot_;
};

/**
 * @brief Singleton providing system preferred fonts, control sizing tiers, and
 *        live change notifications.
 *
 * Platform data sources:
 * - macOS: AppKit `NSFont` (`systemFontOfSize:`, `labelFontOfSize:`,
 *   `monospacedSystemFontOfSize:weight:`, `systemFontSizeForControlSize:`),
 *   `NSButton` intrinsic heights per `NSControlSize`, `NSScreen.backingScaleFactor`,
 *   and AppKit/Workspace notifications.
 * - Windows: Win32 `SystemParametersInfoW(SPI_GETNONCLIENTMETRICS)`,
 *   `GetDpiForSystem()`, Windows Accessibility `TextScaleFactor`, and
 *   `WM_SETTINGCHANGE` / `WM_DPICHANGED` / `WM_DISPLAYCHANGE` monitoring.
 * - Linux: GTK `GtkSettings` (`gtk-font-name`, `gtk-xft-dpi`) and Pango font
 *   descriptions, with GObject property change signals.
 *
 * Example usage:
 * @code
 * auto& typography = nativeapi::SystemTypography::GetInstance();
 * if (nativeapi::SystemTypography::IsSupported()) {
 *   auto body = typography.GetBodyFont();
 *   auto regular = typography.GetControlSizing(nativeapi::ControlSize::Regular);
 *   auto listener_id = typography.AddListener<nativeapi::SystemTypographyChangedEvent>(
 *       [](const nativeapi::SystemTypographyChangedEvent& event) {
 *         auto snap = event.GetSnapshot();
 *         (void)snap;
 *       });
 *   typography.RemoveListener(listener_id);
 * }
 * @endcode
 */
class SystemTypography : public EventEmitter<SystemTypographyEvent> {
 public:
  /**
   * @brief Checks if system typography queries are supported on this platform.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - AppKit NSFont & NSControlSize metrics
   * - Windows: ✅ Fully supported - Win32 NonClientMetrics & Accessibility scale
   * - Linux: ✅ Fully supported - GTK Settings / Pango defaults
   * - Android: ✅ Supported - Reads Configuration.fontScale, fontWeightAdjustment, DisplayMetrics.density, and observes Configuration changes
   * - iOS: ✅ Fully supported - Reads UIFont preferredFontForTextStyle, UIFontMetrics Dynamic Type scale, and observes UIContentSizeCategoryDidChangeNotification
   * - OpenHarmony: ✅ Supported - Reads context.config.fontSizeScale, primary display density, and observes onConfigurationUpdate
   */
  static bool IsSupported();

  /**
   * @brief Returns the singleton instance of SystemTypography.
   */
  static SystemTypography& GetInstance();

  /**
   * @brief Destructor. Shuts down event delivery and stops native monitoring.
   */
  virtual ~SystemTypography();

  SystemTypography(const SystemTypography&) = delete;
  SystemTypography& operator=(const SystemTypography&) = delete;
  SystemTypography(SystemTypography&&) = delete;
  SystemTypography& operator=(SystemTypography&&) = delete;

  /**
   * @brief Returns the current cached snapshot of system preferred fonts and scale factors.
   *
   * Lazily queries the OS on first call. On unsupported platforms or when
   * querying fails, `snapshot.valid` is `false`.
   */
  SystemTypographySnapshot GetSnapshot() const;

  /**
   * @brief Returns the system preferred body font.
   *
   * Equivalent to `GetSnapshot().body_font`.
   */
  SystemFontInfo GetBodyFont() const;

  /**
   * @brief Returns font size and height metrics for the requested control size tier.
   *
   * Dimensions are in logical points. When a tier is not natively defined by
   * the current OS, `is_native_tier` is `false` and deterministic scaled values
   * are returned. On unsupported platforms, returns zeroed metrics.
   *
   * @param size Control size tier to query.
   * @return Control sizing metrics in logical points.
   */
  ControlSizingMetrics GetControlSizing(ControlSize size) const;

  /**
   * @brief Returns the list of control size tiers natively defined by the OS.
   *
   * Empty on unsupported platforms.
   */
  std::vector<ControlSize> GetSupportedControlSizes() const;

  /**
   * @brief Re-reads system font and display settings from the OS.
   *
   * If any value in the snapshot or control sizing changed since the last
   * query, emits `SystemTypographyChangedEvent` asynchronously to registered
   * listeners. On failure, the previously cached snapshot is preserved.
   *
   * @return True if the OS query succeeded; false if unsupported or query failed.
   */
  bool Refresh();

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  SystemTypography();

  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
