#pragma once

// Shared between view_linux.cpp and view_controls_linux.cpp: the platform half
// of View::Impl on GTK 3 / GTK 4 and the helpers that turn widget signals into events.

#include "gtk_compat_linux.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../../image.h"
#include "../../view_impl.h"
#include "font_resolution_linux.h"

namespace nativeapi {

/**
 * The GTK state of one View. `widget` is what View::Impl::native points at:
 * a GtkFixed for a plain container, the control itself for Label / Button /
 * TextField / ImageView, and the GtkScrolledWindow around a GtkTextView for a
 * multi-line TextField. The Platform holds one strong reference on `widget`
 * (the floating one sunk at creation for an owned control, an extra one for a
 * wrapped root) and drops it in its destructor.
 */
struct View::Impl::Platform {
  Platform(Impl* impl, GtkWidget* widget, bool owned);
  ~Platform();

  Platform(const Platform&) = delete;
  Platform& operator=(const Platform&) = delete;

  Impl* impl;
  GtkWidget* widget;
  /// The GtkTextView inside `widget` while a TextField is multi-line; owned by
  /// the scrolled window, never referenced separately.
  GtkTextView* text_view = nullptr;
  /// Pass-through overlay label showing the placeholder of a multi-line field.
  GtkLabel* placeholder_label = nullptr;
  GtkTextBuffer* placeholder_buffer = nullptr;
  gulong placeholder_buffer_changed_id = 0;
  bool listening = false;

  // Signal handler ids; 0 while not connected.
  gulong clicked_id = 0;
  gulong changed_id = 0;
  gulong activate_id = 0;
  gulong buffer_changed_id = 0;
  /// The GtkTextBuffer `buffer_changed_id` is connected on.
  GtkTextBuffer* hooked_buffer = nullptr;
  gulong focus_in_id = 0;
  gulong focus_out_id = 0;
  gulong state_flags_changed_id = 0;
  gulong inner_state_flags_changed_id = 0;
  GtkWidget* inner_state_widget = nullptr;
  gulong unmap_id = 0;
  gulong hierarchy_id = 0;
  GtkWidget* observed_window = nullptr;
  gulong window_active_id = 0;
  gulong window_focus_id = 0;
  bool state_hovered = false;
  bool state_pressed = false;
  bool state_press_tracking = false;
  bool last_window_active = false;
  bool suppress_stale_prelight = false;
#if NATIVEAPI_GTK4
  GtkEventController* focus_controller = nullptr;
  GtkWidget* focus_controller_widget = nullptr;
  GtkGesture* click_gesture = nullptr;
  GtkGesture* long_press_gesture = nullptr;
  GtkGesture* touch_drag_gesture = nullptr;
  GtkEventController* motion_controller = nullptr;
  GtkEventController* scroll_controller = nullptr;
  GtkEventController* key_controller = nullptr;
  GtkWidget* key_controller_widget = nullptr;
  GtkWidget* input_controller_widget = nullptr;
  GtkGesture* state_click_gesture = nullptr;
  GtkEventController* state_motion_controller = nullptr;
  GtkWidget* state_tracker_widget = nullptr;
  double last_root_x = 0.0;
  double last_root_y = 0.0;
  gulong resize_map_id = 0;
  gulong resize_unmap_id = 0;
  GdkFrameClock* resize_clock = nullptr;  // Held only while mapped.
  GdkSurface* scale_surface = nullptr;    // Held only while observing scale on GTK 4.12+.
  gulong surface_scale_id = 0;
#else
  gulong button_press_id = 0;
  gulong button_release_id = 0;
  gulong motion_notify_id = 0;
  gulong enter_notify_id = 0;
  gulong leave_notify_id = 0;
  gulong grab_broken_id = 0;
  gulong scroll_event_id = 0;
  gulong key_press_id = 0;
  gulong key_release_id = 0;
  int last_click_count = 1;
#endif
  gulong size_allocate_id = 0;
  gulong scale_factor_id = 0;
  double last_scale = 0.0;
  /// Idle source of a relayout the root's size-allocate asked for; 0 if none.
  guint relayout_source_id = 0;
  gulong draw_id = 0;
  /// The last size "size-allocate" reported on a root, so a pass that only
  /// moved the widget does not lay the tree out again.
  int last_width = -1;
  int last_height = -1;

  // Active native frame notification fence state (root views only).
  uint64_t frame_fence_token = 0;
  ViewFrameStage frame_fence_requested = ViewFrameStage::None;
  GdkFrameClock* frame_fence_clock = nullptr;
  gulong frame_fence_after_paint_id = 0;
  GtkWidget* frame_fence_toplevel = nullptr;
  gulong frame_fence_map_id = 0;
  gulong frame_fence_hide_id = 0;
  gulong frame_fence_unmap_id = 0;
  gulong frame_fence_destroy_id = 0;
#if NATIVEAPI_GTK4
  GdkSurface* frame_fence_surface = nullptr;
  gulong frame_fence_surface_state_id = 0;
#else
  gulong frame_fence_window_state_id = 0;
#endif

  // Everything a programmatic change should not report as user input.
  int suppress_changed = 0;

  // The stylesheet. One GtkCssProvider per view, selecting the widget by the
  // unique CSS name set at creation ("nativeapi-view-<id>"); rebuilt whenever
  // one of the styled values changes. A zero alpha / zero size drops the rule.
  GtkCssProvider* css_provider = nullptr;
  GtkWidget* css_widget = nullptr;  // where the provider is currently added
  GtkWidget* placeholder_css_widget = nullptr;
#if NATIVEAPI_GTK4
  GtkWidget* shadow_realize_widget = nullptr;
  gulong shadow_realize_id = 0;
#endif
  std::string last_css;
  std::string last_font_css;
  bool last_unbordered_field = false;
  bool last_has_border = false;
  int64_t last_border_width_cpx = 0;
#if NATIVEAPI_GTK4
  /// Integer CSS border inset currently subtracted from child GtkFixed
  /// coordinates so child frames stay in this container's border-box space.
  int applied_fixed_border_inset = 0;
#endif
  bool css_dirty = false;
  bool css_needs_resize = false;
  std::string label_text;
  int last_label_clamp_width = -1;
  bool label_display_clamped = false;
  Color background_color{0, 0, 0, 0};

  // ImageView: unscaled pixbuf cached from `impl->image`. GtkImage shows a copy
  // scaled to the frame; `scaled_width` / `scaled_height` remember which one.
  GdkPixbuf* pixbuf = nullptr;
  int scaled_width = 0;
  int scaled_height = 0;

  /// The widget that takes keyboard focus and receives the focus signals: the
  /// text view of a multi-line field, otherwise `widget`.
  GtkWidget* FocusWidget() const;
  /// The widget the stylesheet is attached to: same rule as FocusWidget().
  GtkWidget* StyleWidget() const;

  /// Swaps the native widget for `replacement`, keeping frame, parent,
  /// z-order, visibility, sensitivity, tooltip, stylesheet and the listening
  /// state. Used when a text field changes between single- and multi-line.
  void ReplaceWidget(GtkWidget* replacement,
                     GtkTextView* replacement_text_view,
                     GtkLabel* replacement_placeholder = nullptr);
  void SyncPlaceholderVisibility();
  /// (Re)connects the signals that produce ViewEvents on the current widget.
  void HookControl();
  void UnhookControl();
#if NATIVEAPI_GTK4
  /// Attaches or migrates the GTK 4 key controller. Root content views attach
  /// on their toplevel GtkWindow in capture phase so key events still arrive
  /// when no focusable child widget owns focus.
  void SyncKeyControllerTarget();
  void DetachKeyController();
#endif
  /// Installs / removes widget-level state tracking (hover/press/flags/unmap).
  void InstallStateTrackers();
  void RemoveStateTrackers();
  /// Installs / removes toplevel GtkWindow focus & activation observers.
  void UpdateWindowObservers();
  void RemoveWindowObservers();
  /// Regenerates and reloads the stylesheet (or defers it while View::IsUpdating()).
  void ApplyCss(bool affects_layout = true);
  /// Immediately flushes any deferred CSS update for this view.
  void FlushCss();
  /// Formats, deduplicates, and loads the stylesheet immediately.
  void ApplyCssNow();
  /// ImageView: replaces the GtkImage's pixbuf with one scaled proportionally
  /// into `width` x `height` (the unscaled one when either is zero).
  void ScaleImage(int width, int height);
  /// Label: re-synchronizes displayed text and Pango attributes against
  /// `label_text`, `text_runs`, `line_limit`, `truncation_mode`, and current frame width.
  void SyncLabelDisplay();
  /// Label: keeps GTK/ATK accessible name aligned with explicit accessibility_label
  /// or full original `label_text` when display text is clamped.
  void SyncLabelAccessibility();
  /// Refreshes scale-dependent caches (canvases, labels, images) across this
  /// view and all descendants after a window scale factor change.
  void RefreshForScaleChangeRecursive();
};

/// Maps cross-platform system UI font aliases to empty string so Pango
/// measurement, GTK CSS, and FontManager share the exact same family rules.
inline std::string NormalizeLinuxFontFamily(const std::string& family) {
  return linux_font::NormalizeLinuxFontFamily(family);
}

/// Disconnects `id` from `instance` if it is still connected, and zeroes it.
inline void DisconnectSignal(gpointer instance, gulong& id) {
  if (instance && id != 0 && g_signal_handler_is_connected(instance, id)) {
    g_signal_handler_disconnect(instance, id);
  }
  id = 0;
}

/// The text of a GtkEntry, or of the buffer behind a GtkTextView.
inline std::string ReadWidgetText(GtkWidget* widget, GtkTextView* text_view) {
  if (text_view) {
    GtkTextBuffer* buffer = gtk_text_view_get_buffer(text_view);
    if (!buffer) {
      return "";
    }
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    gchar* text = gtk_text_buffer_get_text(buffer, &start, &end, FALSE);
    std::string result(text ? text : "");
    g_free(text);
    return result;
  }
  if (widget && GTK_IS_ENTRY(widget)) {
#if NATIVEAPI_GTK4
    const gchar* text = gtk_editable_get_text(GTK_EDITABLE(widget));
#else
    const gchar* text = gtk_entry_get_text(GTK_ENTRY(widget));
#endif
    return text ? text : "";
  }
  return "";
}

inline gfloat ToGtkXAlign(TextAlignment alignment) {
  switch (alignment) {
    case TextAlignment::Center:
      return 0.5f;
    case TextAlignment::End:
      return 1.0f;
    case TextAlignment::Start:
    default:
      return 0.0f;
  }
}

inline TextAlignment FromGtkXAlign(gfloat xalign) {
  if (xalign >= 0.75f) {
    return TextAlignment::End;
  }
  if (xalign >= 0.25f) {
    return TextAlignment::Center;
  }
  return TextAlignment::Start;
}

inline GtkJustification ToGtkJustification(TextAlignment alignment) {
  switch (alignment) {
    case TextAlignment::Center:
      return GTK_JUSTIFY_CENTER;
    case TextAlignment::End:
      return GTK_JUSTIFY_RIGHT;
    case TextAlignment::Start:
    default:
      return GTK_JUSTIFY_LEFT;
  }
}

inline PangoEllipsizeMode ToPangoEllipsizeMode(TextTruncationMode mode) {
  switch (NormalizeTextTruncationMode(mode)) {
    case TextTruncationMode::Head:
      return PANGO_ELLIPSIZE_START;
    case TextTruncationMode::Middle:
      return PANGO_ELLIPSIZE_MIDDLE;
    case TextTruncationMode::None:
      return PANGO_ELLIPSIZE_NONE;
    case TextTruncationMode::Tail:
    default:
      return PANGO_ELLIPSIZE_END;
  }
}

inline TextAlignment FromGtkJustification(GtkJustification justification) {
  switch (justification) {
    case GTK_JUSTIFY_CENTER:
      return TextAlignment::Center;
    case GTK_JUSTIFY_RIGHT:
      return TextAlignment::End;
    default:
      return TextAlignment::Start;
  }
}

inline gfloat ToGtkYAlign(TextVerticalAlignment alignment) {
  switch (alignment) {
    case TextVerticalAlignment::Center:
      return 0.5f;
    case TextVerticalAlignment::Bottom:
      return 1.0f;
    case TextVerticalAlignment::Top:
    default:
      return 0.0f;
  }
}

inline PangoAlignment ToPangoAlignment(TextAlignment alignment) {
  switch (alignment) {
    case TextAlignment::Center:
      return PANGO_ALIGN_CENTER;
    case TextAlignment::End:
      return PANGO_ALIGN_RIGHT;
    case TextAlignment::Start:
    default:
      return PANGO_ALIGN_LEFT;
  }
}

/// Measures Pango layout baselines, line count, logical bounds, ink bounds, and
/// clipping margins for styled text runs using @p context (or the default
/// shared PangoContext when nullptr).
TextLayoutMetrics MeasurePangoTextRunsLayout(PangoContext* context,
                                             const std::vector<TextRun>& runs,
                                             const TextLayoutOptions& options,
                                             bool preserve_horizontal_origin);

}  // namespace nativeapi
