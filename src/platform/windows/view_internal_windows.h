#pragma once

// Shared between view_windows.cpp and view_controls_windows.cpp: the platform
// half of View::Impl and the Win32 glue that turns control notifications into
// events.

// clang-format off
#include <windows.h>
#include <commctrl.h>
// clang-format on
#include <atomic>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../../image.h"
#include "../../pixel_rounding.h"
#include "../../view_impl.h"
#include "dpi_utils_windows.h"
#include "string_utils_windows.h"
#include "view_winui3_windows.h"

namespace nativeapi {

/// Window class of a plain container View. Registered once, on first use.
extern const wchar_t* const kViewContainerClass;
/// Window class of a layered ImageView. Registered once, on first use.
extern const wchar_t* const kViewImageClass;
/// Window property marking a container HWND (e.g. ScrollView viewport) as an
/// opaque erase surface even when its own background color is transparent.
extern const wchar_t* const kViewOpaqueSurfaceProperty;
/// Window property marking a scrollable HWND (ScrollView / VirtualList) so
/// ancestor/child wheel routing can target it under the cursor.
extern const wchar_t* const kViewWheelScrollableProperty;
/// Window property storing an opaque/translucent background colour as 0xAARRGGBB
/// on containers and solid-fill background CanvasViews.
extern const wchar_t* const kViewBackgroundProperty;
/// Window property pointing to the owning View::Impl.
extern const wchar_t* const kViewImplProperty;
/// Window property marking a BUTTON HWND that renders as a pill Toggle switch.
extern const wchar_t* const kViewToggleSwitchProperty;
/// Custom message asking a layered child (CanvasView / ImageView) to refresh
/// its DWM surface after reparenting, DPI change, or opacity change.
constexpr UINT kMsgRefreshLayered = WM_APP + 0x41;

/// What the wrapped HWND is. Decided once from its window class and style;
/// a control that rebuilds its HWND (TextField) keeps its kind.
enum class ViewKind {
  /// A NativeApiView container, or an HWND of some other class the library
  /// wraps without owning (a window's client area).
  Container,
  Label,
  Button,
  TextField,
  ImageView,
  Canvas,
  Toggle,
  Checkbox,
  Picker,
  Slider,
  ProgressBar,
  Separator,
  ScrollView,
  VirtualList,
};

struct View::Impl::Platform {
  Platform(Impl* impl, HWND hwnd);
  ~Platform();

  Platform(const Platform&) = delete;
  Platform& operator=(const Platform&) = delete;

  Impl* impl;
  HWND hwnd;
  ViewKind kind = ViewKind::Container;
  bool listening = false;
  /// Set for a WinUI 3 view, whose `hwnd` is then null: every seam function
  /// and control method forwards to it first (NATIVEAPI_VIEW_XAML).
  std::unique_ptr<XamlView> xaml;

  /// Handler on the parent HWND that answers WM_CTLCOLOR* for this control.
  /// Registered while the control sits under a parent of the library's.
  int color_handler_id = 0;
  /// Handler on the parent HWND that turns WM_COMMAND notifications into
  /// events. Registered only while listening.
  int command_handler_id = 0;
  /// A second WM_COMMAND handler on the host window, for text fields only: an
  /// EDIT remembers the parent it was created under (the host) and keeps
  /// sending EN_* notifications there after SetParent(); a BUTTON asks
  /// GetParent() each time. Matching on the control's HWND keeps one
  /// notification from being handled twice.
  int host_command_handler_id = 0;
  /// The parent the two handlers above are registered on.
  HWND hooked_parent = nullptr;
  /// Root views only: the WM_SIZE / WM_DPICHANGED handler on the window.
  int resize_handler_id = 0;
  /// Top-level window activation handler for clearing transient hover/press and
  /// observing window_focused transitions.
  HWND observed_root_window = nullptr;
  int window_activate_handler_id = 0;
  /// Active native frame notification window-lifecycle handler on root HWND.
  int frame_window_handler_id = 0;
  /// Cancellation token for an in-flight off-thread DwmFlush() wait.
  std::shared_ptr<std::atomic<bool>> frame_dwm_cancel;
  /// Whether the Enter-key subclass is installed on an EDIT control.
  bool subclassed = false;
  /// Whether the custom GDI paint subclass is installed on a STATIC Label.
  bool label_paint_subclassed = false;
  /// Whether the input / hit-test subclass is installed on this HWND.
  bool input_subclassed = false;
  bool pointer_inside = false;
  bool pointer_captured = false;
  bool suppress_stale_transient = false;
  bool suppress_next_char = false;
  ULONGLONG last_click_time = 0;
  double last_click_x = 0.0;
  double last_click_y = 0.0;
  bool last_click_secondary = false;
  int last_click_count = 0;

  /// The control's font: the system message font at the control's DPI, or one
  /// of `font_size` points. Always owned here.
  HFONT font = nullptr;
  /// The brush handed back from WM_CTLCOLOR*, rebuilt when its colour changes.
  HBRUSH color_brush = nullptr;
  COLORREF color_brush_color = 0;
  /// Tooltip control for this view, created on the first SetTooltip.
  HWND tooltip_hwnd = nullptr;

  bool has_acc_name = false;
  /// Set around a programmatic WM_SETTEXT so EN_CHANGE does not become a
  /// TextFieldChangedEvent.
  bool suppress_change = false;
  /// Multiline EDIT controls receive no EM_SETCUEBANNER support from Win32;
  /// EditSubclassProc paints their placeholder while empty and not composing.
  bool ime_composing = false;
  bool multiline_cue_drawn = false;

  // ImageView: the bitmap rendered from `impl->image` at the frame size.
  HBITMAP bitmap = nullptr;

  /// Registers the colour handler, and the command handler while listening,
  /// on the current parent. Idempotent; a no-op while detached.
  void HookParent();
  /// Unregisters both parent handlers.
  void UnhookParent();
  /// Installs / removes the Enter-key subclass on an EDIT control.
  void Subclass();
  void Unsubclass();
  /// Installs / removes the custom GDI paint subclass on a Label that uses
  /// rich runs, tracking, line spacing, or line-limit ellipsis.
  void UpdateLabelPaintSubclass();
  void RemoveLabelPaintSubclass();
  /// Installs / removes the raw input and hit-test subclass on `hwnd`.
  void UpdateInputSubclass();
  void RemoveInputSubclass();
  /// Installs / removes top-level WM_ACTIVATE observation on the root HWND.
  void UpdateWindowActivateHook();
  void RemoveWindowActivateHook();
  /// Updates the rounded-corner window region on a NativeApiView container.
  void UpdateCornerRegion();
  /// (Re)creates `font` for the control's current DPI and sends WM_SETFONT.
  void ApplyFont();
  /// Swaps the native control for `replacement`, keeping frame, parent,
  /// z-order, visibility, tooltip, font and the listening state. Used when a
  /// text field changes a style that cannot be toggled after creation.
  void ReplaceHwnd(HWND replacement);
  /// ImageView: renders `image` into `bitmap` at the control's size and shows
  /// it. Called when the image, the frame or the background changes.
  void RenderImage();
  /// The brush a WM_CTLCOLOR* reply hands back for `color`.
  HBRUSH BrushFor(COLORREF color);
  /// Answers WM_CTLCOLORSTATIC / WM_CTLCOLOREDIT for this control: sets the
  /// text colour on `hdc` and returns the background brush.
  HBRUSH OnControlColor(HDC hdc);
  /// Turns a WM_COMMAND notification `code` from this control into an event.
  /// The view may be destroyed by a listener: nothing runs after the Emit.
  void OnCommand(UINT code);
  /// Re-applies the font (and the rendered image) at the current DPI, here
  /// and in every subview. Called after a reparent and on WM_DPICHANGED.
  void RefreshFontsRecursive();
  void DestroyTooltip();
};

/// The DPI scale of `hwnd`, never zero.
inline double ScaleFor(HWND hwnd) {
  return pixel_rounding::SafeScaleFactor(GetScaleFactorForWindow(hwnd));
}

inline int ToPixels(double points, double scale) {
  return static_cast<int>(pixel_rounding::SnapCoordinateToPixel(points, scale));
}

inline RECT ToPixelRect(Rectangle rect, double scale) {
  const auto px = pixel_rounding::SnapRectToPixels(rect, scale);
  return RECT{static_cast<LONG>(px.left), static_cast<LONG>(px.top), static_cast<LONG>(px.right),
              static_cast<LONG>(px.bottom)};
}

inline COLORREF ToColorRef(Color color) {
  return RGB(color.r, color.g, color.b);
}

inline COLORREF BlendColorOver(Color fg, COLORREF bg) {
  if (fg.a == 255) {
    return RGB(fg.r, fg.g, fg.b);
  }
  if (fg.a == 0) {
    return bg;
  }
  const int a = fg.a;
  const int inv = 255 - a;
  return RGB((fg.r * a + GetRValue(bg) * inv + 127) / 255,
             (fg.g * a + GetGValue(bg) * inv + 127) / 255,
             (fg.b * a + GetBValue(bg) * inv + 127) / 255);
}

/// Encodes a non-zero-alpha Color as 0xAARRGGBB for `kViewBackgroundProperty`.
uintptr_t EncodeArgbColor(Color color);
/// Ensures GDI+ is initialized once for custom Win32 drawing.
bool EnsureGdiPlusStarted();

/// The colour a control with no background of its own shows through to: the
/// alpha-composited ancestor and underlying ZStack sibling colours over the
/// window's background (including `hwnd`'s own background if it is a container).
COLORREF EffectiveBackgroundColor(HWND hwnd);
/// The composited background strictly behind `hwnd` (excluding `hwnd`'s own
/// background property, including visible siblings behind `hwnd` and behind
/// each ancestor that contain `hwnd`'s centre).
COLORREF EffectiveBackgroundBehind(HWND hwnd);
/// Invalidates `hwnd`'s rectangle on the nearest opaque ancestor so transparent
/// containers and labels redraw without ghosting or trails.
void InvalidateOpaqueAncestor(HWND hwnd);
/// Creates a layered HWND for ImageView (true per-pixel alpha over ZStack siblings).
HWND CreateLayeredImageViewHwnd();

/// Reads the control's text as UTF-8 with LF line endings.
std::string WindowTextUtf8(HWND hwnd);
/// Sets the control's text from UTF-8, turning LF into CRLF for EDIT controls.
void SetWindowTextUtf8(HWND hwnd, const std::string& text);
/// Ensures comctl32 has registered the classes the views use.
void EnsureCommonControls();

/// Measures multi-run text layout using DirectWrite (per-run font family,
/// size, weight, italic, tracking, line metrics, and overhang ink bounds).
TextLayoutMetrics MeasureWindowsDirectWriteTextRunsLayout(
    const std::vector<TextRun>& runs,
    const TextLayoutOptions& options,
    ViewBackend report_backend,
    bool preserve_horizontal_origin);

/// Measures multi-run text layout using classic Win32 GDI (HFONT, TEXTMETRICW,
/// GetTextExtentPoint32W, GetGlyphOutlineW / GetCharABCWidthsW), matching
/// LabelPaintSubclassProc pixel-for-pixel at the target scale factor.
TextLayoutMetrics MeasureWin32GdiTextRunsLayout(HDC hdc_opt,
                                                const std::vector<TextRun>& runs,
                                                const TextLayoutOptions& options,
                                                bool preserve_horizontal_origin);

}  // namespace nativeapi
