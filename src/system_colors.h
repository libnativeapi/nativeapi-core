#pragma once

#include <memory>
#include <string>

#include "foundation/color.h"
#include "foundation/event.h"
#include "foundation/event_emitter.h"
#include "window.h"

namespace nativeapi {

/**
 * @brief Semantic system color roles resolved against window or system appearance.
 *
 * Each role corresponds to a native UI element color on the active platform
 * backend rather than a cross-platform theme simulation.
 */
enum class SystemColorRole {
  /** Primary foreground text color for standard body and label content. */
  PrimaryText,
  /** Secondary foreground text color for muted labels, captions, and metadata. */
  SecondaryText,
  /** Foreground text color for disabled controls and inactive items. */
  DisabledText,
  /** Primary window surface background color. */
  WindowBackground,
  /** Standard control surface fill color (buttons, inputs, panels). */
  ControlBackground,
  /** Hairline separator and divider stroke color. */
  Separator,
  /** User-configured operating system accent or tint color. */
  Accent,
  /** Selection highlight background color when the window or control is focused/active. */
  SelectedBackground,
  /** Foreground text color drawn over an active/focused selection highlight. */
  SelectedText,
  /** Selection highlight background color when the window or control is unfocused/inactive. */
  UnfocusedSelectedBackground,
  /** Foreground text color drawn over an unfocused/inactive selection highlight. */
  UnfocusedSelectedText,
  /** Keyboard focus indicator / focus ring stroke color. */
  FocusRing
};

/**
 * @brief Color space of resolved semantic colors in a SystemColorsSnapshot.
 */
enum class SystemColorSpace {
  /** Color space is unknown because the snapshot is invalid or unsupported. */
  Unknown,
  /** Standard sRGB (IEC 61966-2-1) color space using 8-bit straight RGBA channels. */
  SRGB
};

/**
 * @brief Provenance indicating how a semantic color entry was resolved.
 *
 * Callers can inspect this value to distinguish direct native per-window tokens
 * from high-contrast palettes, same-backend derivations, application/system-level
 * fallbacks, and missing roles.
 */
enum class SystemColorSource {
  /** The role is missing or unavailable on the active platform/backend. */
  Missing,
  /** Resolved directly from a native semantic or dynamic color token on the active backend. */
  Native,
  /** Resolved from the operating system's native high-contrast palette. */
  HighContrast,
  /** Derived from another native system color on the same backend because no dedicated token exists for this role. */
  Derived,
  /** Resolved from an application-level or system-level native source because per-window resolution is unavailable on this backend or theme. */
  SystemFallback
};

/**
 * @brief Toolkit backend used to sample semantic system colors.
 *
 * On Windows builds compiled with `NATIVEAPI_ENABLE_WINUI3`, classic Win32
 * (`Native`) and WinUI 3 (`WinUI3`) can be sampled independently.
 */
enum class SystemColorBackend {
  /** Automatically select the backend matching the queried window or platform default. */
  Auto,
  /** Platform native toolkit backend: AppKit on macOS, classic Win32/GDI/UxTheme on Windows, GTK on Linux. */
  Native,
  /** WinUI 3 (Windows App SDK) XAML theme resources (Windows builds with NATIVEAPI_ENABLE_WINUI3 only). */
  WinUI3
};

/**
 * @brief Reason a SystemColorsChangedEvent was emitted.
 */
enum class SystemColorChangeReason {
  /** Unknown, manual refresh, or combined system color change. */
  Unknown,
  /** Operating system or application light/dark theme changed. */
  Theme,
  /** Operating system accent or highlight color changed. */
  AccentColor,
  /** High-contrast or increased-contrast accessibility preference changed. */
  HighContrast,
  /** An observed window's activation or focus state changed. */
  WindowActivation,
  /** An observed window's per-window appearance override was applied or cleared. */
  WindowAppearance
};

/**
 * @brief A single resolved semantic system color with availability and provenance.
 *
 * Color space, alpha, and missing-value contract:
 * - `color` uses sRGB (`SystemColorSpace::SRGB`) with 8-bit straight
 *   (non-premultiplied) RGBA channels (`r`, `g`, `b`, `a` in `[0, 255]`).
 * - Native translucency is preserved in `color.a` (`0` = fully transparent,
 *   `255` = fully opaque). Callers should composite translucent colors over
 *   the appropriate surface rather than discarding alpha.
 * - When a role is unsupported or cannot be queried, `available` is `false`,
 *   `source` is `SystemColorSource::Missing`, and `color` is
 *   `Color::Transparent` (`{0, 0, 0, 0}`).
 */
struct SystemColorEntry {
  /** True when a color value was resolved; false when missing or unsupported. */
  bool available = false;
  /** Resolved straight-alpha sRGB color (`Color::Transparent` when unavailable). */
  Color color = {0, 0, 0, 0};
  /** Provenance indicating whether this value is native, high-contrast, derived, fallback, or missing. */
  SystemColorSource source = SystemColorSource::Missing;
};

/**
 * @brief Immutable snapshot of resolved semantic system colors for a window or system context.
 *
 * Color space, transparency, dynamic resolution, and missing values:
 * - All available entries are converted to sRGB (`color_space == SystemColorSpace::SRGB`)
 *   with 8-bit straight (non-premultiplied) RGBA components in `[0, 255]`.
 * - Dynamic colors (AppKit catalog `NSColor`s, WinUI 3 `ThemeResource` brushes,
 *   UxTheme colors, and GTK CSS theme colors) are resolved eagerly at query
 *   time in the target window's effective appearance (`effective_brightness`),
 *   high-contrast mode (`high_contrast`), and activation state (`window_active`).
 *   Re-query or subscribe to `SystemColorsChangedEvent` to react to subsequent changes.
 * - Missing or unsupported roles report `available == false`,
 *   `source == SystemColorSource::Missing`, and `color == {0, 0, 0, 0}`.
 * - When the platform or requested backend is unsupported, or the queried
 *   window is null/destroyed, `valid` is `false` and every entry is missing.
 */
struct SystemColorsSnapshot {
  /** True when the snapshot was resolved on a supported backend for a valid target. */
  bool valid = false;
  /** WindowId of the queried window, or 0 (`IdAllocator::kInvalidId`) for a system-level query. */
  WindowId window_id = IdAllocator::kInvalidId;
  /** Concrete backend used to sample these colors (`Native` or `WinUI3` when valid). */
  SystemColorBackend backend = SystemColorBackend::Auto;
  /** Color space of all available entries (`SRGB` when valid, `Unknown` otherwise). */
  SystemColorSpace color_space = SystemColorSpace::Unknown;
  /** Effective appearance resolved for this snapshot (`Light` or `Dark` when valid). */
  Brightness effective_brightness = Brightness::System;
  /** True when OS high-contrast / increased-contrast mode was active during sampling. */
  bool high_contrast = false;
  /** True when the queried window was active/focused at query time (false for system queries). */
  bool window_active = false;
  /**
   * True when the backend natively resolved colors in the queried window's
   * own appearance context without falling back to process-wide or system-wide theme colors.
   */
  bool per_window_appearance_supported = false;

  /** Primary foreground text color. */
  SystemColorEntry primary_text;
  /** Secondary foreground text color. */
  SystemColorEntry secondary_text;
  /** Disabled foreground text color. */
  SystemColorEntry disabled_text;
  /** Primary window surface background color. */
  SystemColorEntry window_background;
  /** Standard control surface background color. */
  SystemColorEntry control_background;
  /** Hairline separator / divider color. */
  SystemColorEntry separator;
  /** System accent / tint color. */
  SystemColorEntry accent;
  /** Active/focused selection highlight background color. */
  SystemColorEntry selected_background;
  /** Active/focused selection foreground text color. */
  SystemColorEntry selected_text;
  /** Unfocused/inactive selection highlight background color. */
  SystemColorEntry unfocused_selected_background;
  /** Unfocused/inactive selection foreground text color. */
  SystemColorEntry unfocused_selected_text;
  /** Keyboard focus indicator / focus ring stroke color. */
  SystemColorEntry focus_ring;

  /**
   * @brief Retrieves the color entry for a specific semantic role.
   * @param role Semantic color role to look up.
   * @return The corresponding SystemColorEntry, or a missing entry for unknown roles.
   */
  SystemColorEntry GetColor(SystemColorRole role) const;
};

/**
 * @brief Base class for system color change events.
 */
class SystemColorsEvent : public Event {
 public:
  virtual ~SystemColorsEvent() = default;

  std::string GetTypeName() const override { return "SystemColorsEvent"; }
};

/**
 * @brief Event emitted when system or observed-window semantic colors change.
 *
 * Emitted asynchronously on the main/UI thread whenever OS theme, accent color,
 * high-contrast settings, or an observed window's appearance override or
 * activation state produces a different resolved snapshot.
 */
class SystemColorsChangedEvent : public SystemColorsEvent {
 public:
  SystemColorsChangedEvent(WindowId window_id,
                           SystemColorChangeReason change_reason,
                           SystemColorsSnapshot snapshot)
      : window_id_(window_id),
        change_reason_(change_reason),
        snapshot_(std::move(snapshot)) {}

  /**
   * @brief Gets the affected window ID, or 0 (`IdAllocator::kInvalidId`) for a system-level change.
   * @return Affected WindowId, or 0 for system-level updates.
   */
  WindowId GetWindowId() const { return window_id_; }

  /**
   * @brief Gets the reason that triggered this color update.
   * @return SystemColorChangeReason describing what changed.
   */
  SystemColorChangeReason GetChangeReason() const { return change_reason_; }

  /**
   * @brief Gets the freshly resolved semantic color snapshot.
   * @return Updated SystemColorsSnapshot in sRGB.
   */
  SystemColorsSnapshot GetSnapshot() const { return snapshot_; }

  std::string GetTypeName() const override { return "SystemColorsChangedEvent"; }

 private:
  WindowId window_id_;
  SystemColorChangeReason change_reason_;
  SystemColorsSnapshot snapshot_;
};

/**
 * @brief Singleton querying platform semantic system colors per window and
 *        observing theme, accent, high-contrast, and appearance changes.
 *
 * Appearance precedence matches `Window::SetBrightness()`:
 * 1. Per-window override (`Window::SetBrightness()` set to `Light` or `Dark`)
 * 2. Application-level override (`Application::SetBrightness()` set to `Light` or `Dark`)
 * 3. Operating system appearance (when both window and application are `Brightness::System`)
 *
 * Platform data sources:
 * - macOS: AppKit dynamic catalog `NSColor` resolved inside each `NSWindow`'s
 *   `effectiveAppearance` via `performAsCurrentDrawingAppearance:` and converted
 *   to `NSColorSpace.sRGBColorSpace`. Observes `AppleInterfaceThemeChangedNotification`,
 *   `NSSystemColorsDidChangeNotification`, `AppleColorPreferencesChangedNotification`,
 *   `NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification`, and per-window
 *   `effectiveAppearance` KVO plus key/main/close notifications.
 * - Windows (Classic Win32 / `SystemColorBackend::Native`): Win32 `GetSysColor()`,
 *   UxTheme `OpenThemeData()` / `GetThemeColor()` (`Explorer::*` and `DarkMode_Explorer::*` /
 *   `DarkMode_ItemsView` / `DarkMode_CFD`), DWM/Explorer accent registry keys,
 *   and `SPI_GETHIGHCONTRAST`. Observes `WM_SETTINGCHANGE`, `WM_THEMECHANGED`,
 *   `WM_SYSCOLORCHANGE`, `WM_DWMCOLORIZATIONCOLORCHANGED`, HKCU theme/accent/high-contrast
 *   registry keys, and per-window `WM_ACTIVATE` / `WM_NCDESTROY`.
 * - Windows (WinUI 3 / `SystemColorBackend::WinUI3`): Windows App SDK 1.6 XAML
 *   `XamlControlsResources` `ThemeDictionaries` (`Light`, `Dark`/`Default`,
 *   `HighContrast`) resolved for each window's effective `ElementTheme`, plus
 *   `Windows.UI.ViewManagement.UISettings` accent values. Completely decoupled
 *   from classic Win32 sampling.
 * - Linux: GTK 4 / GTK 3 theme CSS named colors and widget style contexts,
 *   per-window `GtkCssProvider` named light/dark theme variants (without mutating
 *   global `GtkSettings`), XDG Desktop Portal `org.freedesktop.appearance`
 *   (`color-scheme`, `accent-color`, `contrast`), and GNOME GSettings `high-contrast`.
 *
 * Example usage:
 * @code
 * auto& colors = nativeapi::SystemColors::GetInstance();
 * if (nativeapi::SystemColors::IsSupported()) {
 *   auto window = std::make_shared<nativeapi::Window>();
 *   window->SetBrightness(nativeapi::Brightness::Dark);
 *   auto snap = colors.GetWindowSnapshot(window);
 *   if (snap.valid && snap.primary_text.available) {
 *     auto rgba = snap.primary_text.color.ToRGBA();
 *     (void)rgba;
 *   }
 *   colors.ObserveWindow(window);
 *   auto id = colors.AddListener<nativeapi::SystemColorsChangedEvent>(
 *       [](const nativeapi::SystemColorsChangedEvent& event) {
 *         auto updated = event.GetSnapshot();
 *         (void)updated;
 *       });
 *   colors.RemoveListener(id);
 *   colors.UnobserveWindow(window->GetId());
 * }
 * @endcode
 */
class SystemColors : public EventEmitter<SystemColorsEvent> {
 public:
  /**
   * @brief Checks if semantic system color queries are supported on this platform.
   * @return true if at least one backend can resolve native system colors; false otherwise.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - AppKit dynamic NSColor per NSWindow appearance
   * - Windows: ✅ Fully supported - Classic Win32/UxTheme and optional WinUI 3 backends
   * - Linux: ✅ Supported - GTK 4 / GTK 3 theme colors and XDG Desktop Portal settings
   * - Android: ❌ Not implemented - Always returns false
   * - iOS: ❌ Not implemented - Always returns false
   * - OpenHarmony: ❌ Not implemented - Always returns false
   */
  static bool IsSupported();

  /**
   * @brief Checks whether a specific system color backend is supported at runtime.
   * @param backend Backend to probe (`Auto`, `Native`, or `WinUI3`).
   * @return true if @p backend can resolve colors on this platform/build; false otherwise.
   *
   * @note Platform availability:
   * - macOS: ✅ `Auto` and `Native` supported; `WinUI3` returns false
   * - Windows: ✅ `Auto` and `Native` supported; `WinUI3` returns true only when built with `NATIVEAPI_ENABLE_WINUI3`
   * - Linux: ✅ `Auto` and `Native` supported; `WinUI3` returns false
   * - Android: ❌ Not implemented - Always returns false
   * - iOS: ❌ Not implemented - Always returns false
   * - OpenHarmony: ❌ Not implemented - Always returns false
   */
  static bool IsBackendSupported(SystemColorBackend backend);

  /**
   * @brief Checks whether the given backend natively resolves per-window light/dark overrides.
   * @param backend Backend to probe (defaults to `SystemColorBackend::Auto`).
   * @return true if per-window appearance overrides can be resolved independently of application/system theme; false otherwise.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported (macOS 10.14+)
   * - Windows: ✅ WinUI 3 resolves per-window ElementTheme; ⚠️ Classic Win32 resolves per-window DarkMode_* UxTheme where available and marks fallback roles with `SystemColorSource::SystemFallback`
   * - Linux: ⚠️ Partial - Uses per-window named GTK theme variants when available; falls back to display/system theme with `SystemColorSource::SystemFallback` otherwise
   * - Android: ❌ Not implemented - Always returns false
   * - iOS: ❌ Not implemented - Always returns false
   * - OpenHarmony: ❌ Not implemented - Always returns false
   */
  static bool IsPerWindowAppearanceSupported(
      SystemColorBackend backend = SystemColorBackend::Auto);

  /**
   * @brief Returns the singleton instance of SystemColors.
   * @return Reference to the process-wide SystemColors singleton.
   */
  static SystemColors& GetInstance();

  /**
   * @brief Destructor. Shuts down event delivery and stops all native monitoring.
   */
  virtual ~SystemColors();

  SystemColors(const SystemColors&) = delete;
  SystemColors& operator=(const SystemColors&) = delete;
  SystemColors(SystemColors&&) = delete;
  SystemColors& operator=(SystemColors&&) = delete;

  /**
   * @brief Resolves semantic system colors in the application/system appearance context.
   *
   * Uses `Application::SetBrightness()` if set, otherwise the OS system theme.
   * `window_id` is `0` (`IdAllocator::kInvalidId`) and `window_active` is `false`.
   *
   * @param backend Backend to sample (`Auto`, `Native`, or `WinUI3`).
   * @return Resolved snapshot; `valid` is `false` if unsupported or backend unavailable.
   * @see IsSupported() and IsBackendSupported() for platform availability.
   */
  SystemColorsSnapshot GetSystemSnapshot(
      SystemColorBackend backend = SystemColorBackend::Auto) const;

  /**
   * @brief Resolves semantic system colors in a specific window's effective appearance context.
   *
   * Respects `Window::SetBrightness()` > `Application::SetBrightness()` > system
   * appearance without leaking application-level colors onto windows with an
   * explicit per-window override. Also captures the window's live activation
   * state (`window_active`) and current high-contrast state (`high_contrast`).
   *
   * @param window Target window to query. Passing `nullptr` or a closed/destroyed
   *               window returns an invalid snapshot (`valid == false`).
   * @param backend Backend to sample (`Auto` picks the window's active backend;
   *                `Native` or `WinUI3` selects that backend explicitly on Windows).
   * @return Resolved snapshot in sRGB, or an invalid snapshot (`valid == false`)
   *         if @p window is null/destroyed or @p backend is unsupported.
   * @see IsSupported() and IsBackendSupported() for platform availability.
   */
  SystemColorsSnapshot GetWindowSnapshot(
      std::shared_ptr<Window> window,
      SystemColorBackend backend = SystemColorBackend::Auto) const;

  /**
   * @brief Convenience query returning a single semantic color entry at the system level.
   * @param role Semantic color role to query.
   * @param backend Backend to sample (defaults to `SystemColorBackend::Auto`).
   * @return Resolved SystemColorEntry, or a missing entry if unsupported.
   * @see GetSystemSnapshot() for color space, alpha, and platform availability.
   */
  SystemColorEntry GetSystemColor(
      SystemColorRole role,
      SystemColorBackend backend = SystemColorBackend::Auto) const;

  /**
   * @brief Convenience query returning a single semantic color entry for a specific window.
   * @param window Target window to query.
   * @param role Semantic color role to query.
   * @param backend Backend to sample (defaults to `SystemColorBackend::Auto`).
   * @return Resolved SystemColorEntry, or a missing entry if @p window is invalid or unsupported.
   * @see GetWindowSnapshot() for color space, alpha, and platform availability.
   */
  SystemColorEntry GetWindowColor(
      std::shared_ptr<Window> window,
      SystemColorRole role,
      SystemColorBackend backend = SystemColorBackend::Auto) const;

  /**
   * @brief Begins tracking a window for appearance, activation, and system theme changes.
   *
   * Holds only a weak reference to @p window so observation never extends window
   * lifetime. When the window is closed or destroyed, native observers are
   * detached automatically and no further events are emitted for its WindowId.
   * Subscribe via `AddListener<SystemColorsChangedEvent>()` to receive updates.
   *
   * @param window Live window to observe.
   * @param backend Backend used when re-sampling this window on changes.
   * @return true if the window is now observed; false if @p window is null,
   *         destroyed, or @p backend is unsupported.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Observes `effectiveAppearance` KVO, key/main activation, and close notifications
   * - Windows: ✅ Fully supported - Observes `WM_ACTIVATE`, `WM_NCDESTROY`, brightness overrides, and system theme/accent/high-contrast changes
   * - Linux: ✅ Supported - Observes GTK `notify::is-active`, `destroy`, brightness overrides, and portal/theme changes
   * - Android: ❌ Not implemented - Always returns false
   * - iOS: ❌ Not implemented - Always returns false
   * - OpenHarmony: ❌ Not implemented - Always returns false
   */
  bool ObserveWindow(std::shared_ptr<Window> window,
                     SystemColorBackend backend = SystemColorBackend::Auto);

  /**
   * @brief Stops tracking a previously observed window.
   * @param window_id WindowId of the window to stop observing.
   * @return true if the window was being observed and has been removed; false otherwise.
   * @see ObserveWindow() for platform availability.
   */
  bool UnobserveWindow(WindowId window_id);

  /**
   * @brief Checks whether a window is currently being observed for color changes.
   * @param window_id WindowId to query.
   * @return true if @p window_id is actively observed and still alive; false otherwise.
   * @see ObserveWindow() for platform availability.
   */
  bool IsObservingWindow(WindowId window_id) const;

  /**
   * @brief Re-queries system colors and all observed windows, emitting events on changes.
   *
   * Useful after external state mutations or in environments without a running
   * desktop notification daemon. Emits `SystemColorsChangedEvent` asynchronously
   * only for snapshots whose resolved values actually changed.
   *
   * @return true if system color querying succeeded; false if unsupported or failed.
   * @see IsSupported() for platform availability.
   */
  bool Refresh();

  /**
   * @brief Re-queries a specific window and emits a change event if its observed snapshot changed.
   *
   * If @p window is currently observed via ObserveWindow(), compares against its
   * cached snapshot and emits `SystemColorsChangedEvent` on changes.
   *
   * @param window Target window to refresh.
   * @param backend Backend to use when re-sampling @p window.
   * @return true if the window snapshot was successfully queried; false if @p window
   *         is null/destroyed or @p backend is unsupported.
   * @see GetWindowSnapshot() for platform availability.
   */
  bool RefreshWindow(std::shared_ptr<Window> window,
                     SystemColorBackend backend = SystemColorBackend::Auto);

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  SystemColors();

  friend struct SystemColorsInternal;
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
