#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "foundation/color.h"
#include "foundation/event.h"
#include "foundation/event_emitter.h"
#include "foundation/geometry.h"
#include "foundation/id_allocator.h"
#include "foundation/native_object_provider.h"

namespace nativeapi {

class Image;
class EventRequest;
class Window;

/**
 * @typedef ViewId
 * @brief Unique identifier for a view instance. Shared by every View subclass.
 */
typedef IdAllocator::IdType ViewId;

/**
 * @brief How a View places its subviews.
 */
enum class ViewLayout {
  /**
   * Subviews keep the frame given by View::SetFrame(). The default.
   */
  Absolute,

  /**
   * Left to right. SetSpacing() separates neighbours, SetPadding() insets
   * the whole row from the container's edges.
   */
  Row,

  /**
   * Top to bottom, with the same knobs as Row.
   */
  Column
};

/**
 * @brief Cross-axis placement of a subview inside a Row or Column.
 */
enum class ViewAlignment {
  /**
   * The subview fills the cross axis. The default.
   */
  Stretch,

  /**
   * Top of a Row, left of a Column.
   */
  Start,

  /**
   * Centred on the cross axis.
   */
  Center,

  /**
   * Bottom of a Row, right of a Column.
   */
  End
};

/**
 * @brief Horizontal placement of text inside a Label or TextField.
 */
enum class TextAlignment {
  /**
   * Leading edge: left in left-to-right locales.
   */
  Start,

  /**
   * Centred.
   */
  Center,

  /**
   * Trailing edge: right in left-to-right locales.
   */
  End
};

/**
 * @brief Vertical placement of text inside a Label's content box.
 *
 * The vertical alignment reference box is the Label's inner content rectangle
 * (its frame inset by `TextLayoutMetrics::content_insets`), in logical points
 * with the origin at the Label's top-left corner and y growing downwards.
 */
enum class TextVerticalAlignment {
  /**
   * Aligns the top of the laid-out text block with the top of the content box.
   * The default.
   */
  Top,

  /**
   * Centres the laid-out text block vertically within the content box.
   */
  Center,

  /**
   * Aligns the bottom of the laid-out text block with the bottom of the
   * content box.
   */
  Bottom
};

/**
 * @brief Where an ellipsis is inserted when a Label or measured text overflows
 * its available line limit and width.
 *
 * `Tail` is the default (value 0) so existing callers that configure
 * `line_limit > 0` without selecting a truncation mode retain trailing-ellipsis
 * behaviour. When `line_limit <= 0` (unlimited lines), text wraps without
 * inserting an ellipsis regardless of truncation mode.
 */
enum class TextTruncationMode {
  /**
   * Truncate at the trailing edge of the final visible line (`prefix…`).
   * The default.
   */
  Tail,

  /**
   * Truncate at the leading edge of the final visible line (`…suffix`).
   */
  Head,

  /**
   * Truncate in the middle of the final visible line (`prefix…suffix`),
   * preserving both leading and trailing context whenever room permits.
   */
  Middle,

  /**
   * Do not insert an ellipsis; clip or stop at the line limit without
   * ellipsizing.
   */
  None
};

/**
 * @brief Mouse cursor shape associated with a View.
 *
 * Inherit defers to the enclosing parent view's cursor (or the platform
 * default arrow when no ancestor specifies a cursor).
 */
enum class ViewCursor {
  /** Inherit the parent view's cursor, or use the platform default. The default. */
  Inherit,
  /** Standard pointing arrow cursor. */
  Default,
  /** Interactive pointing hand (link / clickable control). */
  Pointer,
  /** Text I-beam insertion cursor. */
  Text,
  /** Crosshair selection cursor. */
  Crosshair,
  /** Open hand (grabbable). */
  Grab,
  /** Closed hand (actively dragging). */
  Grabbing,
  /** Horizontal resize cursor (left-right, e.g. vertical split divider). */
  ResizeHorizontal,
  /** Vertical resize cursor (up-down, e.g. horizontal split divider). */
  ResizeVertical,
  /** Action not allowed / forbidden cursor. */
  NotAllowed
};

/**
 * @brief A UTF-16 code-unit selection or caret range inside a TextField.
 *
 * `start` is the zero-based offset from the beginning of the text and `length`
 * is the number of selected code units (0 for a collapsed caret).
 */
struct TextRange {
  /** Zero-based start offset in UTF-16 code units. */
  size_t start = 0;
  /** Number of selected UTF-16 code units; 0 represents a caret. */
  size_t length = 0;
};

/**
 * @brief Options for measuring formatted text with View::MeasureText().
 *
 * All dimensions are in logical points. Non-positive values for `font_size`,
 * `font_weight`, `max_width`, or `line_limit` select platform defaults or
 * unconstrained layout.
 */
struct TextMeasureOptions {
  /** Font family name; empty string selects the platform default system font. */
  std::string font_family;
  /** Font size in logical points; values <= 0 use the platform default size. */
  double font_size = 0.0;
  /** Numeric font weight (100-900); values <= 0 use normal weight (400). */
  int font_weight = 400;
  /** Whether italic or oblique slant is applied. */
  bool italic = false;
  /** Maximum line width in logical points; values <= 0 disable wrapping. */
  double max_width = 0.0;
  /** Maximum number of lines; values <= 0 allow unlimited lines. */
  int line_limit = 0;
  /** Additional vertical spacing between lines in logical points. */
  double line_spacing = 0.0;
  /** Additional horizontal character spacing (tracking) in logical points. */
  double tracking = 0.0;
  /**
   * Where an ellipsis is inserted when text overflows `line_limit` and
   * `max_width` (`TextTruncationMode::Tail` by default). Ignored when
   * `line_limit <= 0`.
   */
  TextTruncationMode truncation_mode = TextTruncationMode::Tail;
};

/**
 * @brief Options for querying font typography metrics with View::MeasureFontMetrics().
 *
 * All dimensions are in logical points, matching TextMeasureOptions and
 * View::MeasureText(). Non-positive `font_size` selects the platform default
 * system font size; non-positive `font_weight` selects normal weight (400).
 */
struct FontMetricsOptions {
  /**
   * Font family name; empty string, "system-ui", or "sans-serif" selects the
   * platform default system font; "monospace" or "ui-monospace" selects the
   * system monospace font; "serif" or "ui-serif" selects the serif font.
   */
  std::string font_family;
  /** Font size in logical points; values <= 0 use the platform default size. */
  double font_size = 0.0;
  /** Numeric font weight (100-900); values <= 0 use normal weight (400). */
  int font_weight = 400;
  /** Whether italic or oblique slant is applied. */
  bool italic = false;
};

/**
 * @brief Vertical typography metrics for a resolved font, returned by View::MeasureFontMetrics().
 *
 * Units, sign, rounding, and natural line height:
 * - All metric values are in unrounded logical points (pt / DIPs), matching
 *   View::MeasureText(). Callers aligning to an integer pixel grid should apply
 *   rounding (such as `std::ceil(line_height)`) explicitly.
 * - `ascent`, `descent`, `leading`, `line_height`, `cap_height`, and `x_height`
 *   are all non-negative magnitudes (`>= 0.0`). In a top-down coordinate space
 *   (y down), the text baseline sits at `y = ascent` from the top of the line
 *   box and the bottom of descenders sits at `y = ascent + descent`.
 * - Natural single-line height is `line_height = ascent + descent + leading`.
 * - When an explicit (non-empty, non-generic) `font_family` is not installed
 *   and the platform substitutes another font, `valid` is `true`, `is_fallback`
 *   is `true`, and `resolved_family` holds the actually resolved family name.
 *   When the backend cannot resolve metrics at all, `valid` is `false`.
 */
struct FontMetrics {
  /** Whether native font metrics were successfully resolved. */
  bool valid = false;
  /**
   * True when an explicit requested `font_family` was not found and the
   * platform substituted a fallback font.
   */
  bool is_fallback = false;
  /** Actual font family name resolved by the platform (empty if invalid). */
  std::string resolved_family;
  /** Effective font size in logical points. */
  double font_size = 0.0;
  /** Distance from baseline to top of ascenders in logical points (>= 0). */
  double ascent = 0.0;
  /** Distance from baseline to bottom of descenders in logical points (>= 0). */
  double descent = 0.0;
  /** Recommended inter-line gap (leading) in logical points (>= 0). */
  double leading = 0.0;
  /** Natural single-line height (`ascent + descent + leading`) in logical points. */
  double line_height = 0.0;
  /** Height of uppercase letters above the baseline in logical points (>= 0, 0 if unavailable). */
  double cap_height = 0.0;
  /** Height of lowercase 'x' above the baseline in logical points (>= 0, 0 if unavailable). */
  double x_height = 0.0;
};

/**
 * @brief A single view frame update entry for View::SetFrames().
 */
struct ViewFrameUpdate {
  /** Identifier of the target view (from View::GetId()). */
  ViewId view_id = IdAllocator::kInvalidId;
  /** Target frame in logical points relative to the view's parent top-left. */
  Rectangle frame = {0.0, 0.0, 0.0, 0.0};
};

/**
 * @brief A styled segment of rich text for Label::SetTextRuns().
 */
struct TextRun {
  /** UTF-8 text content of this segment. */
  std::string text;
  /** Font family name; empty string inherits the label's font family. */
  std::string font_family;
  /** Font size in logical points; values <= 0 inherit the label's font size. */
  double font_size = 0.0;
  /** Numeric font weight (100-900); values <= 0 use normal weight (400). */
  int font_weight = 400;
  /** Whether italic or oblique slant is applied. */
  bool italic = false;
  /** Whether a single underline is drawn under this segment. */
  bool underline = false;
  /** Whether a strikethrough line is drawn through this segment. */
  bool strikethrough = false;
  /** Whether `foreground` overrides the label's text colour. */
  bool has_foreground = false;
  /** Segment text colour, applied only when `has_foreground` is true. */
  Color foreground = {0, 0, 0, 255};
  /** Additional character spacing (tracking) in logical points. */
  double tracking = 0.0;
  /** Optional caller-defined link identifier; < 0 means not a link. */
  int link_index = -1;
};

/**
 * @brief Which toolkit draws a view's controls.
 *
 * A view keeps the backend it was created with. Views of different backends
 * cannot be put in one tree: View::AddSubview() ignores such a subview.
 */
enum class ViewBackend {
  /**
   * The platform's own controls: AppKit on macOS, Win32 common controls on
   * Windows, GTK 3/4 on Linux, ArkUI on OpenHarmony.
   */
  Native,

  /**
   * WinUI 3 (Windows App SDK) XAML controls. Windows builds with
   * NATIVEAPI_ENABLE_WINUI3 only, where it is the default, as for menus. A
   * window's root view is then a XAML Island covering its content area, and
   * GetNativeObject() of a control returns its XAML element as an IInspectable*.
   */
  WinUI3
};

/**
 * @brief Options for backend-consistent text layout measurement with
 * View::MeasureTextLayout() and View::MeasureTextRunsLayout().
 *
 * Units and defaults:
 * - All spatial values (`font_size`, `max_width`, `line_height`, `line_spacing`,
 *   `tracking`) are in logical points (pt on macOS, DIPs at 96 DPI on Windows,
 *   logical pixels on Linux).
 * - Non-positive or non-finite values for `font_size`, `font_weight`,
 *   `max_width`, `line_limit`, `line_height`, or `scale_factor` select
 *   platform defaults or unconstrained layout.
 * - When passed to View::MeasureTextRunsLayout(), `font_family`, `font_size`,
 *   `font_weight`, `italic`, and `tracking` provide the inherited base style
 *   for any TextRun field left empty or non-positive, matching
 *   Label::SetTextRuns().
 */
struct TextLayoutOptions {
  /** Base font family name; empty string selects the platform default system font. */
  std::string font_family;
  /** Base font size in logical points; values <= 0 use the platform default size. */
  double font_size = 0.0;
  /** Base numeric font weight (100-900); values <= 0 use normal weight (400). */
  int font_weight = 400;
  /** Base italic or oblique slant applied when a run does not override it. */
  bool italic = false;
  /** Maximum wrapping width in logical points; values <= 0 disable wrapping. */
  double max_width = 0.0;
  /** Maximum number of lines; values <= 0 allow unlimited lines. */
  int line_limit = 0;
  /** Fixed line height in logical points before `line_spacing`; values <= 0 use natural height. */
  double line_height = 0.0;
  /** Additional vertical spacing between lines in logical points. */
  double line_spacing = 0.0;
  /** Base additional horizontal character spacing (tracking) in logical points. */
  double tracking = 0.0;
  /**
   * Target window backing scale factor (for example 1.0, 1.25, 1.5, or 2.0)
   * used by scale-sensitive backends (such as classic Win32/GDI HFONT hinting
   * and WinUI 3 layout rounding); values <= 0 use the primary display scale.
   */
  double scale_factor = 0.0;
  /** Horizontal text alignment applied when `max_width` is positive. */
  TextAlignment text_alignment = TextAlignment::Start;
};

/**
 * @brief Backend-consistent text layout, baseline, and ink overhang metrics
 * returned by View::MeasureTextLayout(), View::MeasureTextRunsLayout(), and
 * Label::GetTextLayoutMetrics().
 *
 * Units, coordinate origin, rounding, and failure semantics:
 * - **Units**: Every spatial field (`size`, `first_baseline`, `last_baseline`,
 *   `logical_bounds`, `ink_bounds`, `content_insets`, `clip_margins`) is in
 *   logical points (pt on macOS, DIPs at 96 DPI on Windows, logical pixels on
 *   Linux).
 * - **Coordinate origin**: Top-left corner with x growing right and y growing
 *   downwards. For static View::MeasureTextLayout() and
 *   View::MeasureTextRunsLayout(), `(0, 0)` is the top-left of the laid-out
 *   text block (`content_insets` is zero). For Label::GetTextLayoutMetrics(),
 *   `(0, 0)` is the top-left of the Label's frame, so `logical_bounds`,
 *   `ink_bounds`, `first_baseline`, and `last_baseline` include
 *   `content_insets`, horizontal `TextAlignment`, and `TextVerticalAlignment`.
 * - **Rounding**: Values reflect the actual rendering backend's coordinate
 *   grid without synthetic inflation — unrounded floating-point logical points
 *   on macOS (CoreText / TextKit) and Linux (Pango / `PANGO_SCALE`), exact
 *   device-pixel metrics divided by `scale_factor` on classic Win32/GDI, and
 *   WinUI 3 TextBlock / DirectWrite DIPs on WinUI 3.
 * - **Clipping margins**: `clip_margins` reports the non-negative distance
 *   (>= 0) on each edge by which actual glyph ink (`ink_bounds`) extends beyond
 *   `logical_bounds` (for example italic slant, tall accents, fallback glyph
 *   descenders, or GDI overhang). Normal upright text at natural line height
 *   has zero bottom descender clipping within `logical_bounds`.
 * - **Failure behavior**: Never throws. On unsupported backends (Android, iOS,
 *   OpenHarmony) or when native layout resolution fails, `valid` is `false` and
 *   all numeric fields are zeroed; fallback heuristics are never substituted as
 *   valid native metrics. For empty text on a supported backend, `valid` is
 *   `true`, `line_count` is `0`, and `size` / baselines are `0.0`.
 */
struct TextLayoutMetrics {
  /** Whether native layout metrics were resolved by the actual rendering backend. */
  bool valid = false;
  /** Actual rendering backend that produced these metrics. */
  ViewBackend backend = ViewBackend::Native;
  /** Effective backing scale factor used during layout (> 0 when valid). */
  double scale_factor = 1.0;
  /** Natural logical layout size (width, height) of the text block in logical points. */
  Size size{0.0, 0.0};
  /** Number of laid-out lines (0 when text is empty or invalid). */
  int line_count = 0;
  /** Y coordinate of the first line's baseline from origin (y down) in logical points. */
  double first_baseline = 0.0;
  /** Y coordinate of the last line's baseline from origin (y down) in logical points. */
  double last_baseline = 0.0;
  /** Logical bounding rectangle of the laid-out text block in query coordinates. */
  Rectangle logical_bounds{0.0, 0.0, 0.0, 0.0};
  /** Tight painted glyph ink bounding rectangle in query coordinates. */
  Rectangle ink_bounds{0.0, 0.0, 0.0, 0.0};
  /** Control-internal insets between the frame and the text alignment reference box. */
  EdgeInsets content_insets{0.0, 0.0, 0.0, 0.0};
  /** Non-negative per-edge overhang of glyph ink beyond `logical_bounds` in logical points. */
  EdgeInsets clip_margins{0.0, 0.0, 0.0, 0.0};
};

/**
 * @brief Indicates how glyph ink bounds in TextMetrics were obtained.
 */
enum class TextInkMetricsSource {
  /**
   * Glyph ink bounds are unavailable on this platform/backend or could not
   * be resolved. Do not interpret `ink_bounds` as a valid ink measurement.
   */
  Unavailable,

  /**
   * Measured directly from native glyph outlines or font-engine ink extents
   * (CoreText glyph path bounds on macOS, Pango ink extents on Linux,
   * DirectWrite glyph metrics on Windows WinUI 3 / DirectWrite, or Win32 GDI
   * rendered glyph extents on classic Win32).
   */
  NativeGlyphBounds,

  /**
   * Measured from native text-layout overhang metrics rather than per-glyph
   * tight bounding boxes.
   */
  NativeOverhang
};

/**
 * @brief Separate text layout box, glyph ink bounds, and anti-clipping safety
 *        margin returned by View::MeasureTextMetrics().
 *
 * Coordinate system and logical units:
 * - All coordinates, sizes, baselines, and insets are in unrounded logical
 *   points (pt on macOS, DIPs at 96 DPI on Windows, logical pixels on Linux),
 *   matching View::MeasureText() and View::MeasureFontMetrics().
 * - The coordinate origin `(0, 0)` is the top-left corner of the laid-out text
 *   layout box, with `+x` increasing to the right and `+y` increasing downward.
 * - `layout_bounds` always has `x == 0.0`, `y == 0.0`, `width >= 0.0`, and
 *   `height >= 0.0`. It represents the unrounded native typographic layout box
 *   (including leading/trailing spaces on unwrapped lines, line height, and
 *   inter-line `line_spacing`) without backend control protection padding.
 *
 * Ink bounds, negative offsets, and whitespace:
 * - `ink_bounds` is the unrounded tight bounding box of visible glyph ink in
 *   the same layout-box coordinate space, BEFORE control-frame clipping.
 * - Negative offsets are preserved: `ink_bounds.x < 0.0` when glyphs overhang
 *   to the left of the layout origin (for example italic `f` or `j`), and
 *   `ink_bounds.y < 0.0` when glyphs rise above the top edge of the layout box.
 * - Similarly, `ink_bounds.x + ink_bounds.width > layout_bounds.width` and
 *   `ink_bounds.y + ink_bounds.height > layout_bounds.height` indicate right
 *   and bottom (descender) overhang beyond the layout box.
 * - Text that occupies layout space without drawing visible ink (such as
 *   `"   "`, tabs, or empty strings) reports `has_ink == false` and
 *   `ink_bounds == {0, 0, 0, 0}` while preserving the non-zero `layout_bounds`
 *   for whitespace-only strings.
 * - When glyph ink cannot be measured natively on the active platform/backend,
 *   `ink_source == TextInkMetricsSource::Unavailable`, `has_ink == false`, and
 *   `ink_bounds == {0, 0, 0, 0}`.
 *
 * Pre-draw vs post-draw clipping semantics:
 * - `ink_bounds` reports pre-clip glyph ink of the laid-out lines after
 *   applying `max_width` wrapping and `line_limit` truncation (glyphs on lines
 *   dropped by `line_limit` are excluded).
 * - `ink_overhang` reports the non-negative protrusion of `ink_bounds` outside
 *   `layout_bounds` on each edge (`top`, `right`, `bottom`, `left`). If a
 *   control clips strictly to `layout_bounds`, clipping occurs iff any edge of
 *   `ink_overhang` is greater than zero, and `clipped_ink_bounds` is the
 *   post-clip intersection of `ink_bounds` with `layout_bounds`.
 * - `safety_margin` reports the recommended non-negative extra anti-clipping
 *   insets around `layout_bounds` (`ink_overhang` plus the active backend's
 *   control protection cushion: `{0, 2, 1, 0}` on classic Win32/GDI,
 *   `{0, 0.5, 0, 0}` on active WinUI 3 XAML TextBlock, `{0, 0, 0, 0}` on pure
 *   DirectWrite and macOS, `{0, 3, 0, 0}` on Linux Pango/GTK; zero for empty
 *   text).
 *
 * Rounding rules and MeasureText() compatibility:
 * - `layout_bounds`, `ink_bounds`, `clipped_ink_bounds`, `ink_overhang`,
 *   `first_baseline`, and `last_baseline` are unrounded logical-point values.
 * - `measured_size` holds the exact rounded/padded size returned by
 *   View::MeasureText() for the same inputs (`ceil(w) + 3` on Linux Pango,
 *   `ceil(w) + 2` / `ceil(h) + 1` on classic Win32/GDI, `ceil(w + 0.5)` /
 *   `ceil(h)` on WinUI 3 XAML, unrounded `usedRect` on macOS, each clamped to
 *   `max_width` when `max_width > 0`).
 *
 * Rasterization tolerances:
 * - Independent pixel scanning of rendered glyphs may differ from analytical
 *   outline/metric `ink_bounds` by ~0.5-1.5 device pixels (typically up to
 *   1-2 logical points at 1x scale, smaller at 2x HiDPI) due to anti-aliasing
 *   fringes, ClearType subpixel filtering, hinting, and synthetic oblique/bold
 *   rasterization.
 */
struct TextMetrics {
  /** Whether native text layout measurement succeeded. */
  bool valid = false;
  /** Actual view backend that produced these metrics (Native vs WinUI3). */
  ViewBackend backend = ViewBackend::Native;
  /** Provenance of `ink_bounds` (Unavailable when native ink metrics are unsupported). */
  TextInkMetricsSource ink_source = TextInkMetricsSource::Unavailable;
  /** True when at least one visible glyph produced non-empty ink bounds. */
  bool has_ink = false;
  /** True when `options.line_limit` truncated one or more laid-out lines. */
  bool is_truncated = false;
  /** Number of laid-out lines included in the measurement (0 for empty text). */
  int line_count = 0;
  /** First laid-out line baseline offset below `layout_bounds.y` in logical points (>= 0). */
  double first_baseline = 0.0;
  /** Last laid-out line baseline offset below `layout_bounds.y` in logical points (>= 0). */
  double last_baseline = 0.0;
  /** Unrounded native typographic layout box in logical points (`x == 0`, `y == 0`). */
  Rectangle layout_bounds = {0.0, 0.0, 0.0, 0.0};
  /**
   * Unrounded pre-clip visible glyph ink bounds in layout-box coordinates
   * (may carry negative `x`/`y` or extend past `layout_bounds`). Zero when `!has_ink`.
   */
  Rectangle ink_bounds = {0.0, 0.0, 0.0, 0.0};
  /**
   * Post-clip visible glyph ink bounds intersected with `layout_bounds`.
   * Zero when `!has_ink` or when ink lies entirely outside `layout_bounds`.
   */
  Rectangle clipped_ink_bounds = {0.0, 0.0, 0.0, 0.0};
  /**
   * Non-negative protrusion of `ink_bounds` outside `layout_bounds` on each
   * edge (`top`, `right`, `bottom`, `left`) in logical points.
   */
  EdgeInsets ink_overhang = {0.0, 0.0, 0.0, 0.0};
  /**
   * Recommended non-negative anti-clipping extra protection margin around
   * `layout_bounds` (`ink_overhang` + active backend control protection cushion)
   * in logical points.
   */
  EdgeInsets safety_margin = {0.0, 0.0, 0.0, 0.0};
  /**
   * Rounded/padded size matching View::MeasureText() for backward-compatibility
   * comparison.
   */
  Size measured_size = {0.0, 0.0};
};

/**
 * @brief Individual rendering or host capability queried on a View or ViewBackend.
 */
enum class ViewFeature {
  /**
   * Fixed line height on text controls (Label::SetLineHeight(),
   * TextView::SetLineHeight()).
   */
  FixedLineHeight,

  /**
   * Single-line and multi-line text truncation / ellipsization
   * (Label::SetLineLimit()).
   */
  TextTruncation,

  /**
   * Numeric font weight resolution across 100-900 on controls and text
   * measurement (Label::SetFontWeight(), View::MeasureFontMetrics()).
   */
  FontWeightResolution,

  /**
   * Clipping content and subviews to rounded corners
   * (View::SetCornerRadius() combined with View::SetClipToBounds()).
   */
  RoundedCornerClipping,

  /**
   * Anti-aliased vector, shape, and rounded-border rendering
   * (CanvasView paths/strokes and rounded container borders).
   */
  Antialiasing,

  /**
   * Region-cropped capture of a window or display via ScreenCapturer::Capture()
   * with ScreenCaptureOptions::crop_enabled. Reports backend capability only;
   * query ScreenCapturer::HasPermission() separately for capture authorization.
   */
  PartialCapture,

  /**
   * Coalesced asynchronous update / frame notification delivery via
   * View::RequestUpdate() and ViewUpdatingEvent.
   */
  FrameNotification
};

/**
 * @brief Degree of support for a ViewFeature on the active rendering backend
 *        and control or host context.
 */
enum class ViewFeatureSupport {
  /**
   * Support cannot be determined in the current host or runtime context (for
   * example, WinUI 3 before runtime startup has been attempted on this thread,
   * Linux before GTK/GDK display initialization, OpenHarmony before ArkTS host
   * initialization, an unbacked/destroyed native handle, or an unrecognized
   * ViewFeature value).
   */
  Unknown,

  /**
   * Implemented directly by the active rendering backend with the expected
   * native semantics.
   */
  Native,

  /**
   * Implemented through a partial, emulated, or platform-constrained fallback
   * (for example, WinUI 3 baseline-only line height, Win32 custom-painted
   * multi-line ellipsis or aliased HRGN corner regions, Linux GTK 4 in-process
   * window snapshot capture, or coalesced non-vsync update notifications).
   */
  Approximate,

  /**
   * The property or drawing state is accepted and retained for getters, but
   * has no rendering effect on this backend or control.
   */
  StoredOnly,

  /**
   * Not available on this platform, build configuration, runtime backend, or
   * control/thread state (including after WinUI 3 falls back to classic Win32).
   */
  Unavailable
};

/**
 * @brief Runtime text layout and resolved font diagnostics for a text-bearing View.
 *
 * Populated by View::GetDiagnostics() for text controls (Label, Button,
 * TextField, TextView) when native inspection is available. Raw text content,
 * user input, and password values are never included in diagnostics.
 *
 * Coordinate space and units:
 * - All lengths, baselines, and rectangles are in logical points (pt on
 *   macOS/iOS, DIPs at 96 DPI on Windows, logical pixels on Linux, vp on
 *   OpenHarmony) with y growing downwards.
 * - `first_baseline`, `last_baseline`, `ink_bounds`, and `layout_bounds` are
 *   relative to the view's own top-left corner (`{0, 0}`). Add
 *   `ViewDiagnostics::bounds_in_root` or `ViewDiagnostics::screen_bounds`
 *   origins to place them in root or screen space.
 * - Every metric group has an explicit `has_*` availability flag. When a
 *   platform backend does not expose a native metric (or masks a secure field),
 *   the flag is `false` and the field stays at its neutral default.
 */
struct ViewTextDiagnostics {
  /** True when this view is a text-bearing control (Label, Button, TextField, TextView). */
  bool is_text_control = false;
  /** True when native text/font diagnostics were queried from the control. */
  bool available = false;
  /**
   * True when the control masks sensitive input (e.g. a secure TextField).
   * Secure controls never report input content or glyph/line/ink geometry.
   */
  bool is_secure = false;

  /** Requested font family name, or empty string when using the platform default font. */
  std::string requested_font_family;
  /** True when `actual_font_family` was read from the native font/text engine. */
  bool has_actual_font_family = false;
  /** Actual resolved font family name used by the native renderer (empty if unavailable). */
  std::string actual_font_family;
  /** True when font fallback status was determined natively. */
  bool has_font_fallback = false;
  /** True when an explicit requested font family fell back to another family or glyph fallback occurred. */
  bool is_font_fallback = false;

  /** True when `actual_font_weight` was read from the native font/text engine. */
  bool has_actual_font_weight = false;
  /** Actual resolved numeric font weight in 100..900 (0 if unavailable). */
  int actual_font_weight = 0;

  /** True when `actual_font_size` was read from the native font/text engine. */
  bool has_actual_font_size = false;
  /** Actual effective font size in logical points (0.0 if unavailable). */
  double actual_font_size = 0.0;

  /** True when `line_count` was read natively. */
  bool has_line_count = false;
  /** Number of laid-out visual lines (0 when empty or unavailable). */
  int line_count = 0;

  /** True when `first_baseline` and `last_baseline` were read natively. */
  bool has_baselines = false;
  /** Distance from the view's top edge to the first line's baseline in logical points. */
  double first_baseline = 0.0;
  /** Distance from the view's top edge to the last line's baseline in logical points. */
  double last_baseline = 0.0;

  /** True when `ink_bounds` (tight glyph ink bounding box) was read natively. */
  bool has_ink_bounds = false;
  /** Tight glyph ink bounding box relative to the view's top-left corner in logical points. */
  Rectangle ink_bounds = {0.0, 0.0, 0.0, 0.0};

  /** True when `layout_bounds` (typographic text layout box) was read natively. */
  bool has_layout_bounds = false;
  /** Typographic text layout bounds relative to the view's top-left corner in logical points. */
  Rectangle layout_bounds = {0.0, 0.0, 0.0, 0.0};

  /** True when `is_truncated` was determined natively. */
  bool has_truncation = false;
  /** True when laid-out text is truncated by line limit, ellipsization, or view bounds clipping. */
  bool is_truncated = false;
};

/**
 * @brief Runtime geometry, backend, clipping, and text diagnostics for a View.
 *
 * Returned by View::GetDiagnostics(). Captures a read-only snapshot without
 * triggering native layout, focus changes, or input events.
 *
 * Coordinate origins and units:
 * - All coordinates and sizes are in logical points (pt on macOS/iOS, DIPs at
 *   96 DPI on Windows, logical pixels on Linux, vp on OpenHarmony) with y
 *   growing downwards.
 * - `requested_frame` and `actual_frame`: origin at the parent view's top-left
 *   corner (matching View::GetFrame()).
 * - `bounds_in_root`, `visible_bounds_in_root`, `parent_clip_bounds_in_root`,
 *   and `scroll_viewport_bounds_in_root`: origin at the owning window's content
 *   area top-left corner (matching View::GetBoundsInRoot()).
 * - `screen_bounds` and `visible_screen_bounds`: origin at the primary display's
 *   top-left corner in virtual-desktop logical coordinates (matching
 *   Window::ClientToScreen()).
 * - `text` baselines and ink/layout rectangles: origin at this view's own
 *   top-left corner.
 *
 * Clipping attribution:
 * - `clipped_by_parent`: trimmed by a non-scroll clipping ancestor (such as
 *   SetClipToBounds(true), Win32 parent HWND client bounds, or window content
 *   bounds).
 * - `clipped_by_scroll_viewport`: trimmed by one or more enclosing scroll
 *   viewports (including nested ScrollView containers).
 * - `clipped_by_self_overflow`: this view's own content (such as height-limited
 *   text or scrollable content) exceeds `actual_frame`.
 *
 * Windows backend separation:
 * - `requested_backend` records the default backend active when the view was
 *   created; `actual_backend` records the backend actually backing the view.
 *   If WinUI 3 initialization failed and fell back to Win32/GDI,
 *   `backend_fell_back` is `true`, `actual_backend` is `ViewBackend::Native`,
 *   `backend_name` is `"Win32/GDI"`, and all diagnostics reflect the Win32/GDI
 *   path rather than WinUI 3.
 */
struct ViewDiagnostics {
  /** True when the view currently wraps a live native object. */
  bool valid = false;
  /** True when the view is mounted inside a live window hierarchy (including inside scroll views). */
  bool mounted = false;
  /** True when this view and its ancestors in the window are visible. */
  bool is_visible = false;
  /** Unique identifier of the inspected view. */
  ViewId view_id = IdAllocator::kInvalidId;

  /** Backend requested when this view was created. */
  ViewBackend requested_backend = ViewBackend::Native;
  /** Backend actually backing this view at runtime. */
  ViewBackend actual_backend = ViewBackend::Native;
  /** True when `requested_backend != actual_backend` (for example WinUI 3 fell back to Win32). */
  bool backend_fell_back = false;
  /**
   * Concrete native rendering path name: `"AppKit"`, `"Win32/GDI"`,
   * `"WinUI3"`, `"GTK4"`, `"GTK3"`, `"ArkUI"`, or `"Unsupported"`.
   */
  std::string backend_name;

  /** True when `window_scale_factor` was read from the owning window. */
  bool has_window_scale_factor = false;
  /** Backing display scale factor of the owning window (e.g. 2.0 on Retina, 1.5 at 150% DPI; 0.0 if unmounted). */
  double window_scale_factor = 0.0;

  /** True when `requested_frame` is known (from SetFrame(), Row/Column layout, or root content size). */
  bool has_requested_frame = false;
  /** Last requested frame in parent-local logical points (parent top-left origin, y down). */
  Rectangle requested_frame = {0.0, 0.0, 0.0, 0.0};

  /** True when `actual_frame` was read from the native view. */
  bool has_actual_frame = false;
  /** Actual placed frame in parent-local logical points (parent top-left origin, y down). */
  Rectangle actual_frame = {0.0, 0.0, 0.0, 0.0};

  /** True when `bounds_in_root` was resolved relative to the root view. */
  bool has_bounds_in_root = false;
  /** Actual drawn bounds in window content-root logical points (root top-left origin, y down). */
  Rectangle bounds_in_root = {0.0, 0.0, 0.0, 0.0};

  /** True when `visible_bounds_in_root` was computed. */
  bool has_visible_bounds = false;
  /** Visible portion of `bounds_in_root` after parent and scroll viewport clipping (root top-left origin, y down). */
  Rectangle visible_bounds_in_root = {0.0, 0.0, 0.0, 0.0};

  /** True when `screen_bounds` was mapped via the owning window. */
  bool has_screen_bounds = false;
  /** Actual drawn bounds in virtual-desktop screen logical coordinates (primary display top-left, y down). */
  Rectangle screen_bounds = {0.0, 0.0, 0.0, 0.0};

  /** True when `visible_screen_bounds` was mapped via the owning window. */
  bool has_visible_screen_bounds = false;
  /** Visible region in virtual-desktop screen logical coordinates (primary display top-left, y down). */
  Rectangle visible_screen_bounds = {0.0, 0.0, 0.0, 0.0};

  /** True when a non-scroll clipping ancestor or the window content area trims `bounds_in_root`. */
  bool clipped_by_parent = false;
  /** True when `parent_clip_bounds_in_root` is populated. */
  bool has_parent_clip_bounds = false;
  /** Intersection of enclosing non-scroll clipping ancestors in root logical points. */
  Rectangle parent_clip_bounds_in_root = {0.0, 0.0, 0.0, 0.0};

  /** True when this view lies inside one or more scroll viewports. */
  bool inside_scroll_viewport = false;
  /** Number of enclosing scroll viewports (for example 2 inside nested ScrollViews). */
  int scroll_viewport_depth = 0;
  /** True when enclosing scroll viewport(s) trim `bounds_in_root`. */
  bool clipped_by_scroll_viewport = false;
  /** True when `scroll_viewport_bounds_in_root` is populated. */
  bool has_scroll_viewport_bounds = false;
  /** Intersection of all enclosing scroll viewports in root logical points. */
  Rectangle scroll_viewport_bounds_in_root = {0.0, 0.0, 0.0, 0.0};

  /** True when self content overflow could be evaluated for this view. */
  bool has_content_overflow = false;
  /** True when this view's own content overflows its own `actual_frame` horizontally or vertically. */
  bool clipped_by_self_overflow = false;
  /** True when this view's own content exceeds `actual_frame.width`. */
  bool overflows_horizontally = false;
  /** True when this view's own content exceeds `actual_frame.height`. */
  bool overflows_vertically = false;

  /** Runtime text layout and resolved font diagnostics (populated for text controls). */
  ViewTextDiagnostics text;
};

/**
 * @brief Native control kind supported by View::MeasureControl().
 */
enum class ControlKind {
  /** Standard push button (Button). Default value. */
  Button,
  /** Checkable button with a text label (Checkbox). */
  Checkbox,
  /** Single-selection dropdown picker (Picker). */
  Picker
};

/**
 * @brief Style and scalar content inputs for View::MeasureControl().
 *
 * Units:
 * - `font_size` is in logical points (pt on macOS, DIPs at 96 DPI on Windows,
 *   logical pixels on Linux), matching TextMeasureOptions and FontMetricsOptions.
 * - Non-positive `font_size` or `font_weight` selects the native control's
 *   platform default font size or weight under the active theme and settings.
 */
struct ControlMeasureOptions {
  /** Which native control kind to measure (Button, Checkbox, or Picker). */
  ControlKind kind = ControlKind::Button;
  /**
   * UTF-8 title for Button or label text for Checkbox. Ignored for Picker,
   * whose selectable option titles are passed via the `items` parameter of
   * View::MeasureControl().
   */
  std::string text;
  /**
   * Font family name; empty string, "system-ui", or "sans-serif" selects the
   * platform default UI font; "monospace" or "ui-monospace" selects the system
   * monospace font; "serif" or "ui-serif" selects the serif font.
   */
  std::string font_family;
  /** Font size in logical points; values <= 0 use the control's platform default. */
  double font_size = 0.0;
  /** Numeric font weight (100-900); values <= 0 use the control's platform default. */
  int font_weight = 0;
  /** Whether italic or oblique slant is applied. */
  bool italic = false;
  /** Checked state for Checkbox (ignored for Button and Picker). */
  bool checked = false;
  /**
   * Zero-based selected option index for Picker, or -1 for no selection.
   * Out-of-range indices are normalized to -1. Ignored for Button and Checkbox.
   */
  int selected_index = -1;
};

/**
 * @brief Native sizing metrics for a control, returned by View::MeasureControl().
 *
 * Units and coordinate space:
 * - All dimensions (`natural_size`, `minimum_size`, `content_insets`, and
 *   `baseline_from_top`) are in logical points (pt on macOS, DIPs at 96 DPI on
 *   Windows, logical pixels on Linux).
 * - Reference origin is the top-left corner `(0, 0)` of the control's outer
 *   frame, with x growing rightward and y growing downward (matching
 *   View::GetFrame() and View::GetIntrinsicSize()).
 * - `content_insets` reports the distances from the control's outer frame edges
 *   (`top`, `right`, `bottom`, `left`) to its inner content/title region as
 *   reported by the active native control/theme.
 * - `baseline_from_top` reports the vertical distance from the control's outer
 *   frame top edge (`y = 0`) down to its primary text baseline.
 *
 * Unavailable metric semantics:
 * - When the current platform or backend cannot natively measure the requested
 *   control, `valid` is `false`, `natural_size` and `minimum_size` are `{0, 0}`,
 *   `has_minimum_size`, `has_content_insets`, and `has_baseline` are `false`,
 *   `content_insets` is `{0, 0, 0, 0}`, and `baseline_from_top` is `-1.0`.
 * - When `valid` is `true` (`natural_size` was natively measured), individual
 *   sub-metrics that the backend cannot natively query report their matching
 *   `has_*` flag as `false` along with deterministic sentinel values:
 *   `minimum_size = {0, 0}`, `content_insets = {0, 0, 0, 0}`,
 *   `baseline_from_top = -1.0`.
 *
 * Backend rounding rules:
 * - macOS (AppKit): fractional or integer logical points as returned directly
 *   by `NSView.intrinsicContentSize` + `alignmentRectInsets` and `NSCell`.
 * - Windows Win32 (`ViewBackend::Native`): physical device pixels returned by
 *   `BCM_GETIDEALSIZE` / GDI / `uxtheme` divided by the window DPI scale factor
 *   (`scale_factor`, rounded to physical pixels by Win32).
 * - Windows WinUI 3 (`ViewBackend::WinUI3`): XAML effective pixels (DIPs)
 *   returned by WinUI 3 Fluent layout (`DesiredSize` / `VisualTreeHelper` /
 *   `TextBlock.BaselineOffset`), independent of Win32/GDI metrics.
 * - Linux (GTK 4 / GTK 3): integer logical pixels returned directly by
 *   `gtk_widget_measure` / `gtk_widget_get_preferred_*` and CSS box metrics.
 */
struct ControlMeasureResult {
  /** Whether native control measurement succeeded (`natural_size` is valid). */
  bool valid = false;
  /** Actual view backend that produced this measurement (Native or WinUI3). */
  ViewBackend backend = ViewBackend::Native;
  /** Natural outer frame size in logical points, matching View::GetIntrinsicSize(). */
  Size natural_size = {0.0, 0.0};
  /** True when the backend natively provides `minimum_size`; false otherwise. */
  bool has_minimum_size = false;
  /** Minimum outer frame size in logical points, or `{0, 0}` when unavailable. */
  Size minimum_size = {0.0, 0.0};
  /** True when the backend natively provides `content_insets`; false otherwise. */
  bool has_content_insets = false;
  /**
   * Outer-frame-to-content distances (`top`, `right`, `bottom`, `left`) in
   * logical points, or `{0, 0, 0, 0}` when unavailable.
   */
  EdgeInsets content_insets = {0.0, 0.0, 0.0, 0.0};
  /** True when the backend natively provides `baseline_from_top`; false otherwise. */
  bool has_baseline = false;
  /**
   * Primary text baseline offset from the outer frame top edge (`y = 0`) in
   * logical points, or `-1.0` when unavailable.
   */
  double baseline_from_top = -1.0;
  /** Effective display/window backing scale factor (> 0) used during measurement. */
  double scale_factor = 1.0;
};

/**
 * @brief Kind of pointer interaction reported by ViewPointerEvent.
 */
enum class ViewPointerEventKind {
  /** Primary button pressed down. */
  Down,
  /** Pointer moved while hovering or dragging. */
  Move,
  /** Primary button released. */
  Up,
  /** Pointer interaction was cancelled by the system. */
  Cancel,
  /** Pointer entered the view's hit-test area. */
  Enter,
  /** Pointer left the view's hit-test area. */
  Leave,
  /** Secondary (right) button pressed down. */
  SecondaryDown
};

/**
 * @brief Four-valued result of querying a native view or control state.
 *
 * Distinguishes a genuinely inactive (false) state from a state that does not
 * apply to the control kind (`NotApplicable`) and from a state that the active
 * platform or backend cannot read natively (`Unsupported`).
 */
enum class ViewStateValue {
  /** The active platform or backend cannot read this state natively, or the view is invalid. */
  Unsupported,
  /** This state does not apply to this kind of view or control. */
  NotApplicable,
  /** The state is supported, applicable, and currently inactive (false). */
  Inactive,
  /** The state is supported, applicable, and currently active (true). */
  Active
};

/**
 * @brief Snapshot of a view or control's presented interaction and control states.
 *
 * Returned by View::GetInteractionState() and delivered by
 * ViewInteractionStateChangedEvent without synthesizing input or mutating the
 * underlying native control.
 *
 * Control focus (`focused`) and window focus (`window_focused`) are reported
 * separately:
 * - `focused` indicates whether this control currently holds control-level
 *   keyboard focus within its window (first responder / focus widget). On
 *   macOS AppKit and Linux GTK, a control can remain its window's focused
 *   control while `window_focused` is `ViewStateValue::Inactive`. On Windows
 *   Win32 and WinUI 3, deactivating the window clears control focus.
 * - `window_focused` indicates whether the window hosting this view is
 *   currently active/key (`ViewStateValue::Inactive` when detached).
 *
 * Applicability by control kind on supported desktop backends:
 * - Button: `hovered`, `pressed`, `disabled`, `focused`, `window_focused`;
 *   `checked` and `selected` are `ViewStateValue::NotApplicable`.
 * - Checkbox: `hovered`, `pressed`, `disabled`, `focused`, `window_focused`,
 *   `checked`; `selected` is `ViewStateValue::NotApplicable`.
 * - Toggle: `hovered`, `pressed`, `disabled`, `focused`, `window_focused`,
 *   `checked`; `selected` is `ViewStateValue::NotApplicable`.
 * - Picker: `hovered`, `pressed` (`ViewStateValue::Unsupported` on classic
 *   Win32), `disabled`, `focused`, `window_focused`, `selected`; `checked` is
 *   `ViewStateValue::NotApplicable`.
 */
struct ViewInteractionState {
  /** Whether the pointer is currently hovering over this view or control. */
  ViewStateValue hovered = ViewStateValue::Unsupported;
  /** Whether this control is currently pressed or armed by pointer or keyboard input. */
  ViewStateValue pressed = ViewStateValue::Unsupported;
  /** Whether this view or control is currently disabled (not accepting input). */
  ViewStateValue disabled = ViewStateValue::Unsupported;
  /** Whether this control holds control-level keyboard focus within its window. */
  ViewStateValue focused = ViewStateValue::Unsupported;
  /** Whether the window hosting this view is currently the active or key window. */
  ViewStateValue window_focused = ViewStateValue::Unsupported;
  /** Whether a checkable control (Checkbox, Toggle) is currently checked or on. */
  ViewStateValue checked = ViewStateValue::Unsupported;
  /** Whether a selection control (Picker) currently has a selected item (selected index >= 0). */
  ViewStateValue selected = ViewStateValue::Unsupported;
};

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------

/**
 * @brief Base class for every view event. Carries the id of the view it
 * concerns.
 */
class ViewEvent : public Event {
 public:
  explicit ViewEvent(ViewId view_id) : view_id_(view_id) {}
  virtual ~ViewEvent() = default;

  ViewId GetViewId() const { return view_id_; }

  std::string GetTypeName() const override { return "ViewEvent"; }

 private:
  ViewId view_id_;
};

/**
 * @brief A focusable view gained keyboard focus (control-level focus).
 *
 * Distinct from application activation (`ApplicationActivatedEvent`) and
 * top-level window focus (`WindowFocusedEvent`). On Windows, Classic Win32
 * controls (`ViewBackend::Native`) emit this from native child HWND focus
 * (`EN_SETFOCUS` / `WM_SETFOCUS`) while WinUI 3 controls (`ViewBackend::WinUI3`)
 * emit it from XAML `GotFocus` within their own window's `XamlRoot`.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - AppKit first-responder focus notifications.
 * - Windows: ✅ Fully supported - Independently tracked per Win32 and WinUI 3 backend.
 * - Linux: ✅ Fully supported - GTK focus-in / `has-focus` notifications.
 * - Android: ❌ Not applicable - Views are unsupported.
 * - iOS: ❌ Not applicable - Views are unsupported.
 * - OpenHarmony: ✅ Supported - ArkUI focus events.
 */
class ViewFocusedEvent : public ViewEvent {
 public:
  explicit ViewFocusedEvent(ViewId view_id) : ViewEvent(view_id) {}

  std::string GetTypeName() const override { return "ViewFocusedEvent"; }
};

/**
 * @brief A focusable view lost keyboard focus (control-level blur).
 *
 * Distinct from application deactivation (`ApplicationDeactivatedEvent`) and
 * top-level window blur (`WindowBlurredEvent`). Once transitions settle,
 * `View::IsFocused()` returns false.
 *
 * @see ViewFocusedEvent for platform availability and Windows backend details.
 */
class ViewBlurredEvent : public ViewEvent {
 public:
  explicit ViewBlurredEvent(ViewId view_id) : ViewEvent(view_id) {}

  std::string GetTypeName() const override { return "ViewBlurredEvent"; }
};

/**
 * @brief A view or control's presented interaction state changed.
 *
 * Emitted when any field of View::GetInteractionState() changes while
 * listeners are attached to the view, including hover enter/leave, press
 * down/drag-out/release/cancel, enable/disable, control focus and window focus
 * transitions, and user or programmatic changes to checked or selected state.
 *
 * Observing this event does not synthesize input or alter control state.
 * Removing all listeners tears down native observation hooks cleanly.
 */
class ViewInteractionStateChangedEvent : public ViewEvent {
 public:
  ViewInteractionStateChangedEvent(ViewId view_id, ViewInteractionState state)
      : ViewEvent(view_id), state_(state) {}

  /** @brief Gets the updated interaction state snapshot. */
  ViewInteractionState GetState() const { return state_; }

  std::string GetTypeName() const override { return "ViewInteractionStateChangedEvent"; }

 private:
  ViewInteractionState state_;
};

/**
 * @brief A Button was activated by the mouse or the keyboard.
 */
class ButtonClickedEvent : public ViewEvent {
 public:
  explicit ButtonClickedEvent(ViewId view_id) : ViewEvent(view_id) {}

  std::string GetTypeName() const override { return "ButtonClickedEvent"; }
};

/**
 * @brief The text of a TextField changed through user input.
 *
 * Not emitted for TextField::SetText().
 */
class TextFieldChangedEvent : public ViewEvent {
 public:
  TextFieldChangedEvent(ViewId view_id, std::string text)
      : ViewEvent(view_id), text_(std::move(text)) {}

  std::string GetText() const { return text_; }

  std::string GetTypeName() const override { return "TextFieldChangedEvent"; }

 private:
  std::string text_;
};

/**
 * @brief Enter was pressed in a single-line TextField.
 */
class TextFieldSubmittedEvent : public ViewEvent {
 public:
  explicit TextFieldSubmittedEvent(ViewId view_id) : ViewEvent(view_id) {}

  std::string GetTypeName() const override { return "TextFieldSubmittedEvent"; }
};

/**
 * @brief A requested view update is ready to publish on the owning UI thread.
 *
 * Repeated RequestUpdate calls coalesce. Listeners publish their current state;
 * a request made by a listener is delivered in a later update, never recursively.
 */
class ViewUpdatingEvent : public ViewEvent {
 public:
  explicit ViewUpdatingEvent(ViewId view_id) : ViewEvent(view_id) {}
  std::string GetTypeName() const override { return "ViewUpdatingEvent"; }
};

/**
 * @brief A view's frame size changed after native layout or allocation.
 *
 * On a window's root view, emitted after any Row or Column subview layout pass
 * triggered by the resize has completed, so listeners reading GetFrame() on
 * subviews observe updated geometry.
 */
class ViewResizedEvent : public ViewEvent {
 public:
  ViewResizedEvent(ViewId view_id, Size new_size)
      : ViewEvent(view_id), new_size_(new_size) {}

  Size GetNewSize() const { return new_size_; }

  std::string GetTypeName() const override { return "ViewResizedEvent"; }

 private:
  Size new_size_;
};

/**
 * @brief A raw pointer event reported in owning root-view coordinates.
 *
 * Coordinates (`root_x`, `root_y`) are always in logical points relative to
 * the owning window's content view top-left corner (never local to a moving
 * child view). `modifiers` is a bitmask matching ModifierKey values.
 * `click_count` is 1 for a single click, 2 for a double click, etc. on Down,
 * SecondaryDown, and Up events, and 0 on Move, Enter, Leave, and Cancel.
 */
class ViewPointerEvent : public ViewEvent {
 public:
  ViewPointerEvent(ViewId view_id,
                   ViewPointerEventKind kind,
                   double root_x,
                   double root_y,
                   int modifiers = 0,
                   int click_count = 0)
      : ViewEvent(view_id),
        kind_(kind),
        root_x_(root_x),
        root_y_(root_y),
        modifiers_(modifiers),
        click_count_(click_count) {}

  ViewPointerEventKind GetKind() const { return kind_; }
  double GetRootX() const { return root_x_; }
  double GetRootY() const { return root_y_; }
  int GetModifiers() const { return modifiers_; }
  int GetClickCount() const { return click_count_; }

  std::string GetTypeName() const override { return "ViewPointerEvent"; }

 private:
  ViewPointerEventKind kind_;
  double root_x_;
  double root_y_;
  int modifiers_;
  int click_count_;
};

/**
 * @brief A pointer scroll / wheel event reported in root-view coordinates.
 *
 * Coordinates (`root_x`, `root_y`) are in logical points relative to the
 * owning window's content view top-left corner. `modifiers` is a bitmask
 * matching ModifierKey values.
 */
class ViewScrollEvent : public ViewEvent {
 public:
  ViewScrollEvent(ViewId view_id,
                  double root_x,
                  double root_y,
                  double delta_x,
                  double delta_y,
                  int modifiers = 0)
      : ViewEvent(view_id),
        root_x_(root_x),
        root_y_(root_y),
        delta_x_(delta_x),
        delta_y_(delta_y),
        modifiers_(modifiers) {}

  double GetRootX() const { return root_x_; }
  double GetRootY() const { return root_y_; }
  double GetDeltaX() const { return delta_x_; }
  double GetDeltaY() const { return delta_y_; }
  int GetModifiers() const { return modifiers_; }

  std::string GetTypeName() const override { return "ViewScrollEvent"; }

 private:
  double root_x_;
  double root_y_;
  double delta_x_;
  double delta_y_;
  int modifiers_;
};

/**
 * @brief A keyboard key-down or key-up event delivered to a listening view.
 *
 * On a window's root view (Window::GetContentView()), key events are delivered
 * in capture phase before focused child controls process them. Synchronous
 * listeners may call GetRequest()->Cancel() when IsCancelable() is true to
 * intercept and consume the key event.
 *
 * `modifiers` is a bitmask matching ModifierKey values.
 */
class ViewKeyEvent : public ViewEvent {
 public:
  ViewKeyEvent(ViewId view_id,
               int key_code,
               bool is_key_down,
               int modifiers = 0,
               std::string characters = "",
               std::shared_ptr<EventRequest> request = nullptr)
      : ViewEvent(view_id),
        key_code_(key_code),
        is_key_down_(is_key_down),
        modifiers_(modifiers),
        characters_(std::move(characters)),
        request_(std::move(request)) {}

  int GetKeyCode() const { return key_code_; }
  bool GetKeyDown() const { return is_key_down_; }
  bool IsKeyDown() const { return is_key_down_; }
  int GetModifiers() const { return modifiers_; }
  std::string GetCharacters() const { return characters_; }
  std::shared_ptr<EventRequest> GetRequest() const { return request_; }

  std::string GetTypeName() const override { return "ViewKeyEvent"; }

 private:
  int key_code_;
  bool is_key_down_;
  int modifiers_;
  std::string characters_;
  std::shared_ptr<EventRequest> request_;
};

/** @brief Return key handling outside marked text. */
enum class TextViewSubmitMode {
  Newline,       ///< Always insert a newline.
  Return,        ///< Plain Return submits. Shift+Return inserts a newline.
  CommandReturn, ///< Command+Return on macOS, Ctrl+Return elsewhere.
};

/** @brief User edits in a multiline editor. Programmatic SetText is silent. */
class TextViewChangedEvent : public ViewEvent {
 public:
  TextViewChangedEvent(ViewId id, std::string text) : ViewEvent(id), text_(std::move(text)) {}
  /** @brief Returns the new UTF-8 text. */
  std::string GetText() const { return text_; }
  std::string GetTypeName() const override { return "TextViewChangedEvent"; }
 private:
  std::string text_;
};

/** @brief The configured submit shortcut was pressed outside IME composition. */
class TextViewSubmittedEvent : public ViewEvent {
 public:
  using ViewEvent::ViewEvent;
  std::string GetTypeName() const override { return "TextViewSubmittedEvent"; }
};

/** @brief The measured document height changed after editing or wrapping. */
class TextViewContentHeightChangedEvent : public ViewEvent {
 public:
  TextViewContentHeightChangedEvent(ViewId id, double height) : ViewEvent(id), height_(height) {}
  /** @brief Returns the new content height in logical pixels. */
  double GetContentHeight() const { return height_; }
  std::string GetTypeName() const override { return "TextViewContentHeightChangedEvent"; }
 private:
  double height_;
};

/** @brief Cancel the request to replace the native paste with custom clipboard handling. */
class TextViewPasteRequestedEvent : public ViewEvent {
 public:
  TextViewPasteRequestedEvent(ViewId id, std::shared_ptr<EventRequest> request)
      : ViewEvent(id), request_(std::move(request)) {}
  /** @brief Returns the shared decision for this paste. */
  std::shared_ptr<EventRequest> GetRequest() const { return request_; }
  std::string GetTypeName() const override { return "TextViewPasteRequestedEvent"; }
 private:
  std::shared_ptr<EventRequest> request_;
};

/**
 * @brief Rendering pipeline stage guaranteed or reached for a view update.
 *
 * Values are ordered from least to most complete so callers can compare
 * reached stages against requested stages.
 */
enum class ViewFrameStage {
  /** No rendering stage could be confirmed (unsupported, unavailable, or aborted). */
  None,

  /** View layout and native geometry/property updates were committed on the UI thread. */
  LayoutCommitted,

  /** The native toolkit completed its draw/paint pass for the updated view tree. */
  Painted,

  /** The platform compositor confirmed presentation of the updated frame. */
  Presented,

  /** The presented frame is committed to the compositor surface and ready to capture. */
  Capturable
};

/**
 * @brief Terminal outcome reported by ViewFrameNotificationEvent.
 */
enum class ViewFrameNotificationStatus {
  /** Neutral default; never emitted for a real frame notification. */
  None,

  /** The update reached at least the requested stage as the latest committed frame. */
  Completed,

  /**
   * A newer update was committed in the same rendered frame before this update
   * was presented. GetPresentedUpdateId() identifies the newer update whose
   * pixels are on screen; callers should not attribute that frame to this
   * superseded update ID.
   */
  Coalesced,

  /** The owning window was hidden before the requested stage completed. */
  WindowHidden,

  /** The owning window was minimized before the requested stage completed. */
  WindowMinimized,

  /** The owning window was closed or destroyed before completion. */
  WindowClosed,

  /** The view is not attached to a live window or was removed before completion. */
  ViewDetached,

  /** The platform or backend does not support confirming the requested stage. */
  Unsupported,

  /**
   * The backend normally supports the requested stage, but the native
   * presentation or display-sync signal is currently unavailable (for example,
   * DWM composition disabled, asleep/inactive display, or missing frame clock).
   */
  Unavailable
};

/**
 * @brief Terminal notification for a frame update requested via
 *        View::RequestFrameNotification().
 *
 * Always delivered asynchronously on the owning main/UI thread (never
 * synchronously inside View::SetFrames(), View::EndUpdates(), or
 * View::RequestFrameNotification()), and at most once per update ID.
 *
 * Callers correlating screenshots (for example, with ScreenCapturer::Capture())
 * should check `GetStatus() == ViewFrameNotificationStatus::Completed` and
 * `GetUpdateId() == expected_id` before capturing. When multiple updates are
 * submitted before a native frame begins painting, earlier updates report
 * `ViewFrameNotificationStatus::Coalesced` with `GetPresentedUpdateId()` set
 * to the newer update ID actually rendered, preventing stale-frame attribution.
 */
class ViewFrameNotificationEvent : public ViewEvent {
 public:
  ViewFrameNotificationEvent(ViewId view_id,
                             uint64_t update_id,
                             uint64_t presented_update_id,
                             ViewBackend backend,
                             ViewFrameStage requested_stage,
                             ViewFrameStage reached_stage,
                             ViewFrameNotificationStatus status)
      : ViewEvent(view_id),
        update_id_(update_id),
        presented_update_id_(presented_update_id),
        backend_(backend),
        requested_stage_(requested_stage),
        reached_stage_(reached_stage),
        status_(status) {}

  /** @brief Gets the correlation token returned by View::RequestFrameNotification(). */
  uint64_t GetUpdateId() const { return update_id_; }

  /**
   * @brief Gets the latest update ID included in the rendered frame.
   *
   * Equals GetUpdateId() when status is Completed, is strictly greater than
   * GetUpdateId() when status is Coalesced, and is 0 when no frame stage was
   * reached (for example, WindowClosed or Unsupported on an unsupported platform).
   */
  uint64_t GetPresentedUpdateId() const { return presented_update_id_; }

  /** @brief Gets the view backend that produced this notification. */
  ViewBackend GetBackend() const { return backend_; }

  /** @brief Gets the minimum rendering stage requested by the caller. */
  ViewFrameStage GetRequestedStage() const { return requested_stage_; }

  /** @brief Gets the highest rendering stage natively confirmed by the backend. */
  ViewFrameStage GetReachedStage() const { return reached_stage_; }

  /** @brief Gets the terminal status of this frame notification. */
  ViewFrameNotificationStatus GetStatus() const { return status_; }

  std::string GetTypeName() const override { return "ViewFrameNotificationEvent"; }

 private:
  uint64_t update_id_;
  uint64_t presented_update_id_;
  ViewBackend backend_;
  ViewFrameStage requested_stage_;
  ViewFrameStage reached_stage_;
  ViewFrameNotificationStatus status_;
};

/**
 * @brief Emitted when the pointer enters a view's bounds.
 *
 * When View::SetInactiveHoverEnabled(true) is enabled on this view, macOS
 * configures an `NSTrackingActiveAlways` tracking area so this event is
 * reliably delivered even while the owning application or window is inactive
 * (such as floating bars or HUD overlays).
 */
class ViewMouseEnteredEvent : public ViewEvent {
 public:
  explicit ViewMouseEnteredEvent(ViewId view_id) : ViewEvent(view_id) {}

  std::string GetTypeName() const override { return "ViewMouseEnteredEvent"; }
};

/**
 * @brief Emitted when the pointer exits a view's bounds.
 *
 * Paired with ViewMouseEnteredEvent, including inactive-window tracking when
 * View::SetInactiveHoverEnabled(true) is enabled.
 */
class ViewMouseExitedEvent : public ViewEvent {
 public:
  explicit ViewMouseExitedEvent(ViewId view_id) : ViewEvent(view_id) {}

  std::string GetTypeName() const override { return "ViewMouseExitedEvent"; }
};

// ---------------------------------------------------------------------------
// View: the container and the base of every control
// ---------------------------------------------------------------------------

/**
 * @class View
 * @brief A rectangle inside a window that can hold other views.
 *
 * View on its own is a plain container. The controls (Label, Button,
 * TextField, ImageView) derive from it and add their own methods; everything
 * here — the subview tree, geometry, layout, visibility, focus — applies to
 * all of them. A window hands out its root view through
 * Window::GetContentView(); views are only ever shown by adding them, directly
 * or through parents, to such a root.
 *
 * Coordinates are logical points with the origin at the parent's top-left
 * corner and y growing downwards, like Window::SetBounds(). A parent whose
 * layout is Row or Column positions its subviews itself; SetFrame() then only
 * matters until the next layout pass.
 *
 * Ownership follows the tree: a parent keeps its subviews alive, a subview
 * refers to its parent weakly. Destroying a view created by this library
 * destroys its native control. A window's root view preserves the host-owned
 * content view; OpenHarmony mounts its own native tree inside a host-owned slot.
 *
 * @note Every method must be called on the main thread. Events are emitted
 * synchronously from the platform callback.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - AppKit views and controls
 * - Windows: ✅ Fully supported - Win32 common controls
 * - Linux: ✅ Fully supported - GTK 3 widgets
 * - Android: ❌ Not applicable - IsSupported() is false, every call is ignored
 * - iOS: ❌ Not applicable - IsSupported() is false, every call is ignored
 * - OpenHarmony: ⚠️ Native ArkUI controls on the initialized ArkTS UI thread;
 *   the host must attach a ContentSlot to its window. Tooltips are stored only.
 *   Password input is single-line; secure and multiline cannot be combined.
 *
 * @example
 * ```cpp
 * auto window = std::make_shared<Window>();
 * auto root = window->GetContentView();
 * root->SetLayout(ViewLayout::Column);
 * root->SetPadding(EdgeInsets::All(16));
 * root->SetSpacing(8);
 *
 * auto name = std::make_shared<TextField>();
 * name->SetPlaceholder("Username");
 * auto status = std::make_shared<Label>();
 * auto button = std::make_shared<Button>("Sign in");
 * button->AddListener<ButtonClickedEvent>([=](const ButtonClickedEvent&) {
 *   status->SetText("Signing in as " + name->GetText() + "...");
 * });
 *
 * root->AddSubview(name);
 * root->AddSubview(status);
 * root->AddSubview(button);
 * window->Show();
 * ```
 */
class View : public EventEmitter<ViewEvent>,
             public NativeObjectProvider,
             public std::enable_shared_from_this<View> {
 public:
  /**
   * @brief Checks if views are available on this platform.
   *
   * @return false on Android and iOS. On OpenHarmony, requires the initialized
   *         ArkTS UI thread and the native ArkUI node API; creating views also
   *         requires an attached host window and its UI context.
   */
  static bool IsSupported();

  /**
   * @brief Checks if a backend is available on this platform and build.
   *
   * @return true for Native wherever views are supported; true for WinUI3 only
   *         in a Windows build with NATIVEAPI_ENABLE_WINUI3. Whether the Windows
   *         App Runtime can actually start is known only when a view is created.
   */
  static bool IsBackendSupported(ViewBackend backend);

  /**
   * @brief Sets the backend of views created from now on, on every thread.
   *
   * Views that exist keep theirs.
   *
   * @return false, changing nothing, when @p backend is not supported.
   */
  static bool SetDefaultBackend(ViewBackend backend);

  /**
   * @brief Gets the backend new views are created with.
   *
   * @return WinUI3 in a Windows build with NATIVEAPI_ENABLE_WINUI3 until
   *         SetDefaultBackend() says otherwise; Native everywhere else.
   */
  static ViewBackend GetDefaultBackend();

  /**
   * @brief Queries the support level of @p feature for @p backend in the
   *        current host and runtime context.
   *
   * Unlike View::IsBackendSupported(), which reports build-level availability,
   * this query evaluates actual runtime backend capability without mutating
   * global backend state or forcing WinUI 3 runtime initialization:
   * - System and library versions: reflects macOS 14+ ScreenCaptureKit,
   *   Windows 10 2004+ Graphics Capture, Linux compile/runtime Pango 1.44+
   *   (numeric weights) and Pango 1.50+ (fixed line height), and Linux GTK 4
   *   (including GTK 4.6+ TextView line-height) vs GTK 3.
   * - Runtime backend fallback: on Windows builds with NATIVEAPI_ENABLE_WINUI3,
   *   querying ViewBackend::WinUI3 returns ViewFeatureSupport::Unknown until
   *   WinUI 3 runtime startup has been attempted on the calling thread,
   *   returns real WinUI 3 capabilities once active, and returns
   *   ViewFeatureSupport::Unavailable if startup failed and fell back to
   *   classic Win32. Classic Win32 (ViewBackend::Native) is evaluated
   *   independently of WinUI 3.
   * - Host state: returns ViewFeatureSupport::Unknown for rendering features
   *   when the platform UI host is not yet initialized (such as Linux with no
   *   active GdkDisplay or OpenHarmony before ArkTS UI initialization).
   * - Capture permission separation: ViewFeature::PartialCapture reports
   *   backend capture capability only and never reflects whether Screen
   *   Recording permission is granted; call ScreenCapturer::HasPermission()
   *   separately.
   * - Caching and invalidation: backend-level probes are cached per
   *   (invalidation epoch, backend, live host context token, feature) and
   *   automatically invalidated on View::SetDefaultBackend(), WinUI 3 runtime
   *   startup or fallback transitions, DPI or GTK font-settings changes,
   *   GdkDisplay lifecycle changes, OpenHarmony environment generation or UI
   *   thread transitions, and main-thread dispatcher changes.
   *
   * @param backend Rendering backend to inspect.
   * @param feature Capability to query.
   * @return Support level for @p feature on @p backend; returns
   *         ViewFeatureSupport::Unknown for an unrecognized @p feature and
   *         ViewFeatureSupport::Unavailable for an unsupported or unrecognized
   *         @p backend.
   *
   * @note Platform availability:
   * - macOS: ✅ AppKit/CoreText/CALayer/CoreGraphics on Native; PartialCapture
   *   requires macOS 14.0+; FrameNotification is Approximate (main-thread
   *   dispatch, not vsync). WinUI3 is Unavailable.
   * - Windows (Win32): ✅ Native backend reports real Win32/GDI/GDI+ limits
   *   (FixedLineHeight StoredOnly; TextTruncation, FontWeightResolution,
   *   RoundedCornerClipping, Antialiasing, and FrameNotification Approximate;
   *   PartialCapture Native on Windows 10 2004+ WGC).
   * - Windows (WinUI 3): ⚠️ Requires NATIVEAPI_ENABLE_WINUI3 and active runtime
   *   on the calling thread (Unknown before startup, Unavailable after fallback
   *   to Win32). When active: TextTruncation, FontWeightResolution, and
   *   Antialiasing Native; FixedLineHeight, RoundedCornerClipping, and
   *   FrameNotification (root views only) Approximate; PartialCapture Native on
   *   Windows 10 2004+ WGC.
   * - Linux: ⚠️ Requires an initialized GdkDisplay for rendering queries
   *   (Unknown before display init). GTK 4 supports RoundedCornerClipping
   *   Native and PartialCapture Approximate (in-process window snapshot); GTK 3
   *   reports RoundedCornerClipping StoredOnly and PartialCapture Unavailable.
   *   FixedLineHeight is Native with Pango 1.50+ (StoredOnly on older Pango);
   *   FontWeightResolution is Native with Pango 1.44+ (Approximate on older).
   * - Android: ❌ Views are unsupported - Returns Unavailable for valid features.
   * - iOS: ❌ Views are unsupported - Returns Unavailable for valid features.
   * - OpenHarmony: ⚠️ Returns Unknown for rendering features before ArkTS UI
   *   host initialization (PartialCapture and FrameNotification Unavailable).
   *   When active on the UI thread: RoundedCornerClipping and Antialiasing
   *   Native; TextTruncation, FontWeightResolution, and FrameNotification
   *   Approximate; FixedLineHeight StoredOnly; PartialCapture Unavailable.
   *
   * @see GetFeatureSupport() for control-specific runtime queries on a live View.
   */
  static ViewFeatureSupport GetBackendFeatureSupport(ViewBackend backend, ViewFeature feature);

  /**
   * @brief Begins a nested batch of view updates on the current UI thread.
   *
   * All views on this thread participate, including detached and borrowed views.
   * Layout is coalesced until the matching outermost EndUpdates(). Stored
   * properties change immediately; native geometry may lag until the batch ends.
   * Pair every call with EndUpdates() on the same thread, without pumping the
   * event loop inside the batch. This is not a rollback transaction.
   *
   * @note Platform availability:
   * - macOS: Fully supported - Coalesces the shared view layout.
   * - Windows: Fully supported - Also batches Win32 moves and defers geometry
   *   and visibility repaint; other control properties may update immediately.
   *   WinUI3 coalesces shared layout and uses its native rendering scheduler.
   * - Linux: Fully supported - Coalesces shared layout; GTK schedules painting.
   * - Android: Not applicable - Views are unsupported.
   * - iOS: Not applicable - Views are unsupported.
   * - OpenHarmony: Fully supported - Coalesces layout on the owning UI thread.
   */
  static void BeginUpdates();

  /**
   * @brief Ends a batch, applying pending layout at the outermost boundary.
   *
   * An unmatched call is ignored. Win32 repaint is scheduled, never forced
   * synchronously, so callers can finish publishing their own drawing first.
   * @param redraw Whether the outermost call requests Win32 geometry and
   *        visibility repaint. Pass false when a host renderer publishes its
   *        own damage. Inner calls do not change the outer call's choice.
   *        Other backends retain their native paint scheduling.
   * @see BeginUpdates() for platform availability and pairing requirements.
   */
  static void EndUpdates(bool redraw = true);

  /**
   * @brief Checks if this UI thread has an open view update batch.
   * @return true between BeginUpdates() and its matching EndUpdates().
   */
  static bool IsUpdating();

  /**
   * @brief Applies multiple view frames inside a single update transaction.
   *
   * Resolves each entry's `view_id` against currently live views and applies
   * SetFrame() inside a BeginUpdates() / EndUpdates() batch. Unknown or
   * already-destroyed view IDs are safely ignored.
   *
   * @param updates Frame updates to apply in order.
   */
  static void SetFrames(const std::vector<ViewFrameUpdate>& updates);

  /**
   * @brief Measures formatted text using the platform's native text engine.
   *
   * Uses the same text layout engine as native controls so width-driven
   * wrapping, line limits, truncation modes, spacing, and tracking match
   * on-screen rendering.
   *
   * @param text UTF-8 text to measure.
   * @param options Font, wrapping, line limit, truncation mode, spacing, and
   *        tracking options (all spatial dimensions in logical points).
   * @return Measured bounding size in logical points; {0, 0} when @p text is
   *         empty. Never throws; invalid option values are normalized to
   *         safe defaults.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - AppKit NSLayoutManager / CoreText
   * - Windows: ✅ Fully supported - WinUI 3 TextBlock measurement when active,
   *   GDI HFONT measurement on the classic Win32 backend (with DirectWrite /
   *   GDI+ fallback)
   * - Linux: ✅ Fully supported - Pango layout
   * - Android: ⚠️ Deterministic fallback estimation
   * - iOS: ⚠️ Deterministic fallback estimation
   * - OpenHarmony: ⚠️ ArkUI measureTextSize when UI host is active
   *   (truncation_mode not passed to ArkUI JS measureTextSize),
   *   deterministic fallback estimation otherwise
   */
  static Size MeasureText(const std::string& text, const TextMeasureOptions& options);

  /**
   * @brief Separately measures text layout box, tight glyph ink bounds,
   *        overhang, baseline offsets, and anti-clipping safety margin.
   *
   * Uses the active backend's native text engine without altering
   * View::MeasureText() compatibility. All coordinates and dimensions are in
   * unrounded logical points relative to the top-left `(0, 0)` of the layout
   * box (`+x` right, `+y` down). See TextMetrics for coordinate, negative
   * offset, pre-draw/post-draw clipping, rounding, and rasterization tolerance
   * contracts.
   *
   * On Windows, classic Win32/GDI (`ViewBackend::Native`) and WinUI 3
   * (`ViewBackend::WinUI3`) are measured independently and report their own
   * backend, layout box, ink bounds, and protection margins without mixing
   * Win32 GDI padding into WinUI 3.
   *
   * On platforms or backends where native text layout or glyph ink inspection
   * is unavailable, this method reports `valid == false` or
   * `ink_source == TextInkMetricsSource::Unavailable` explicitly rather than
   * fabricating estimated ink bounds.
   *
   * @param text UTF-8 text to measure.
   * @param options Font, wrapping, line limit, spacing, and tracking options.
   * @return Structured layout, ink, baseline, overhang, and safety-margin metrics.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - AppKit NSLayoutManager layout + CoreText glyph path ink bounds
   * - Windows: ✅ Fully supported - Independent Win32/GDI (`Native`) and WinUI 3 / DirectWrite (`WinUI3`) paths
   * - Linux: ✅ Fully supported - Pango layout logical & ink extents (`pango_layout_iter_get_line_extents`)
   * - Android: ❌ Not implemented - Returns invalid TextMetrics (`valid == false`, `ink_source == Unavailable`)
   * - iOS: ❌ Not implemented - Returns invalid TextMetrics (`valid == false`, `ink_source == Unavailable`)
   * - OpenHarmony: ⚠️ Layout box via ArkUI `measureTextSize` when UI host is active; glyph ink bounds unavailable (`ink_source == Unavailable`)
   *
   * @see MeasureText(), MeasureFontMetrics(), TextMetrics
   */
  static TextMetrics MeasureTextMetrics(const std::string& text, const TextMeasureOptions& options);

  /**
   * @brief Queries baseline, ascent, descent, and leading metrics for a font.
   *
   * Resolves the font using the same rules as View::MeasureText() so baseline
   * alignment across controls matches on-screen rendering. All metric values
   * are returned as unrounded, non-negative logical points; natural line height
   * is `ascent + descent + leading`.
   *
   * If an explicit `font_family` does not exist on the system, the platform
   * falls back to the default system font, sets `is_fallback = true`, and
   * populates `resolved_family` with the substituted family name. On
   * unsupported platforms or when native resolution fails, `valid` is `false`.
   *
   * @param options Font family, size, weight, and italic slant options.
   * @return Resolved font metrics in logical points.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - CoreText / AppKit NSFont metrics
   * - Windows: ✅ Fully supported - DirectWrite IDWriteFont metrics
   * - Linux: ✅ Fully supported - Pango font metrics
   * - Android: ❌ Not implemented - Returns invalid FontMetrics (`valid == false`)
   * - iOS: ❌ Not implemented - Returns invalid FontMetrics (`valid == false`)
   * - OpenHarmony: ❌ Not implemented - Returns invalid FontMetrics (`valid == false`)
   */
  static FontMetrics MeasureFontMetrics(const FontMetricsOptions& options);

  /**
   * @brief Measures plain text layout baselines, line count, logical bounds,
   * glyph ink bounds, and clipping margins using the active rendering backend.
   *
   * Uses the same native rendering engine, font selection, and backing scale
   * factor as Label controls created under the current default backend
   * (View::GetDefaultBackend()). All coordinates are in logical points with
   * origin `(0, 0)` at the top-left of the laid-out text block and y growing
   * downwards. See TextLayoutMetrics for rounding and failure semantics.
   *
   * @param text UTF-8 text to lay out and measure.
   * @param options Font, wrapping, line height/spacing, tracking, alignment,
   *        and scale options.
   * @return Native layout metrics (`valid == false` on unsupported backends or
   *         native engine failure; never estimated with fallback heuristics).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - AppKit TextKit (NSLayoutManager) and CoreText glyph bounds
   * - Windows: ✅ Fully supported - Classic Win32/GDI HFONT/GetGlyphOutlineW when
   *   ViewBackend::Native is active; WinUI 3 TextBlock and DirectWrite when
   *   ViewBackend::WinUI3 is active
   * - Linux: ✅ Fully supported - Pango PangoLayout / PangoLayoutIter ink and logical extents
   * - Android: ❌ Not implemented - Returns invalid TextLayoutMetrics (`valid == false`)
   * - iOS: ❌ Not implemented - Returns invalid TextLayoutMetrics (`valid == false`)
   * - OpenHarmony: ❌ Not implemented - Returns invalid TextLayoutMetrics (`valid == false`)
   */
  static TextLayoutMetrics MeasureTextLayout(const std::string& text,
                                             const TextLayoutOptions& options);

  /**
   * @brief Measures rich multi-styled text runs using the exact same TextRun
   * input schema as Label::SetTextRuns().
   *
   * Evaluates every run's font family, size, weight, italic slant, tracking,
   * fallback glyphs, and line wrapping through the active rendering backend
   * rather than estimating from a single base font. Run fields left empty or
   * non-positive inherit from @p options. All coordinates are in logical points
   * with origin `(0, 0)` at the top-left of the laid-out text block and y
   * growing downwards. See TextLayoutMetrics for rounding and failure semantics.
   *
   * @param runs Styled text segments in display order (same input as Label::SetTextRuns()).
   * @param options Base inherited font style, wrapping width, line limit,
   *        line height/spacing, tracking, alignment, and scale options.
   * @return Native rich-text layout metrics (`valid == false` on unsupported
   *         backends or native engine failure).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - NSAttributedString on TextKit / CoreText
   * - Windows: ✅ Fully supported - Per-run GDI HFONT layout on ViewBackend::Native;
   *   WinUI 3 TextBlock.Inlines() and DirectWrite per-run IDWriteTextLayout on
   *   ViewBackend::WinUI3
   * - Linux: ✅ Fully supported - PangoAttrList on PangoLayout
   * - Android: ❌ Not implemented - Returns invalid TextLayoutMetrics (`valid == false`)
   * - iOS: ❌ Not implemented - Returns invalid TextLayoutMetrics (`valid == false`)
   * - OpenHarmony: ❌ Not implemented - Returns invalid TextLayoutMetrics (`valid == false`)
   */
  static TextLayoutMetrics MeasureTextRunsLayout(const std::vector<TextRun>& runs,
                                                 const TextLayoutOptions& options);

  /**
   * @brief Queries native layout metrics for a control without requiring the
   * caller to create or attach a temporary control instance.
   *
   * Measures a `Button`, `Checkbox`, or `Picker` under the active theme,
   * system/requested font, and display scale of @p window (or the primary
   * display / application defaults when @p window is `nullptr`).
   *
   * Coordinate space, units, and unavailable metrics:
   * - All sizes, insets, and baseline offsets are in logical points with the
   *   origin at the top-left corner `(0, 0)` of the control's outer frame and
   *   y growing downwards.
   * - Inspect `ControlMeasureResult::valid` before using `natural_size`, and
   *   inspect `has_minimum_size`, `has_content_insets`, and `has_baseline`
   *   before using the corresponding metrics. Unavailable sub-metrics carry
   *   `false` with `{0, 0}`, `{0, 0, 0, 0}`, or `-1.0` respectively.
   * - Never mutates @p window, its subviews, keyboard focus, or visibility.
   * - On Windows, WinUI 3 and Win32 measurements remain strictly independent:
   *   the active backend of @p window (or `View::GetDefaultBackend()` when
   *   @p window has no content root yet) is measured and reported in
   *   `ControlMeasureResult::backend`. When WinUI 3 is active and measurement
   *   fails, `valid` is `false` rather than substituting Win32 metrics.
   * - Must be called on the main/UI thread. Call
   *   `View::ReleaseControlMeasureResources()` to release internal offscreen
   *   measurement resources when no longer needed.
   *
   * @param options Control kind, text/state, and font style inputs.
   * @param items Ordered UTF-8 option labels for `ControlKind::Picker` (empty
   *        for an empty picker; ignored for `Button` and `Checkbox`).
   * @param window Optional reference window providing theme, backend, and
   *        display scale context, or `nullptr` for application/primary-display
   *        defaults.
   * @return Native control sizing metrics in logical points.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - AppKit `NSButton` / `NSPopUpButton` metrics
   *   (`intrinsicContentSize` + `alignmentRectInsets`, `fittingSize`,
   *   `NSCell.titleRectForBounds:`, `firstBaselineOffsetFromTop`) under the
   *   window's effective `NSAppearance` and `backingScaleFactor`.
   * - Windows: ✅ Fully supported with separate WinUI 3 and Win32 backends -
   *   WinUI 3 measures live Fluent templates in a hidden offscreen
   *   `DesktopWindowXamlSource` (`DesiredSize`, visual-tree `ContentPresenter`
   *   or `Padding`+`BorderThickness`, `TextBlock.BaselineOffset`); Win32
   *   measures via `BCM_GETIDEALSIZE`, `uxtheme`, `GetComboBoxInfo`, and GDI
   *   `TEXTMETRICW` at the window's Per-Monitor V2 DPI (`has_minimum_size` is
   *   `false` on Win32 because common controls expose no distinct minimum size).
   * - Linux: ✅ Fully supported - GTK 4 `gtk_widget_measure` / GTK 3
   *   `gtk_widget_get_preferred_*_and_baseline_for_width` and `GtkStyleContext`
   *   padding+border inside a hidden offscreen `GtkWindow`.
   * - Android: ❌ Not implemented - Returns invalid result (`valid == false`).
   * - iOS: ❌ Not implemented - Returns invalid result (`valid == false`).
   * - OpenHarmony: ❌ Not implemented - Returns invalid result (`valid == false`).
   */
  static ControlMeasureResult MeasureControl(
      const ControlMeasureOptions& options,
      const std::vector<std::string>& items = {},
      std::shared_ptr<Window> window = nullptr);

  /**
   * @brief Releases internal offscreen resources and caches retained by
   * View::MeasureControl().
   *
   * Idempotent and safe to call at any time on the main/UI thread. Subsequent
   * calls to `View::MeasureControl()` lazily recreate measurement resources as
   * needed. Also invalidates cached text/font metrics.
   *
   * @note Platform availability:
   * - macOS: ✅ Releases cached offscreen AppKit probe controls.
   * - Windows: ✅ Destroys hidden Win32 probe HWNDs and closes any hidden
   *   WinUI 3 offscreen `DesktopWindowXamlSource` probe island.
   * - Linux: ✅ Destroys the hidden offscreen GTK probe `GtkWindow` and CSS provider.
   * - Android: ⚠️ No-op (control measurement is not implemented).
   * - iOS: ⚠️ No-op (control measurement is not implemented).
   * - OpenHarmony: ⚠️ No-op (control measurement is not implemented).
   */
  static void ReleaseControlMeasureResources();

  /**
   * @brief Requests a coalesced asynchronous ViewUpdatingEvent.
   *
   * Call on the owning UI thread. The view must have shared ownership. This
   * schedules state publication, not an animation or a continuous frame loop.
   * Destruction or CancelUpdate cancels delivery. Listeners must not pump events.
   * @return false if unsupported, not shared-owned, or scheduling failed.
   * @note Platform availability:
   * - macOS: Supported - Coalesced main-thread dispatch; AppKit owns painting.
   * - Windows: Supported for Win32 - Coalesced per UI thread using the observed
   *   desktop refresh period (60 Hz fallback), followed by pending native paint.
   *   Input may defer delivery. This is not a vsync or frame-rate guarantee.
   * - Linux: Supported - Coalesced main-thread dispatch; GTK owns painting.
   * - Android: Not applicable - Views are unsupported; returns false.
   * - iOS: Not applicable - Views are unsupported; returns false.
   * - OpenHarmony: Supported - Coalesced dispatch through the initialized UI host.
   */
  bool RequestUpdate();

  /** @brief Cancels this view's pending update without running its listeners. */
  void CancelUpdate();

  /**
   * @brief Checks if a requested update is awaiting delivery.
   * @return true after a successful RequestUpdate until delivery or cancellation.
   */
  bool IsUpdatePending() const;

  /**
   * @brief Gets the highest rendering stage this view's backend can natively
   *        guarantee for frame completion notifications in the current runtime.
   *
   * Call on the owning UI thread. The returned stage reflects this view's
   * actual backend (for example, Win32 vs WinUI 3 on Windows) and runtime
   * compositor availability without using fixed timers or estimates.
   *
   * @return The highest guaranteed ViewFrameStage, or ViewFrameStage::None when
   *         frame notifications are unsupported.
   *
   * @note Platform availability:
   * - macOS: ✅ Capturable when an active CoreVideo display is available (AppKit
   *   layout/display + Core Animation flush + post-commit CVDisplayLink sync);
   *   Painted if no active display sync is available.
   * - Windows: ✅ Win32 (Native) and WinUI 3 are tracked independently:
   *   Capturable when DWM composition is enabled (Win32 RedrawWindow + GdiFlush
   *   + off-thread DwmFlush; WinUI 3 UpdateLayout + CompositionTarget::Rendering
   *   + off-thread DwmFlush); Painted when DWM composition is unavailable.
   * - Linux: ⚠️ Painted (GTK 4 / GTK 3 GdkFrameClock after-paint; may report
   *   Presented when GdkFrameTimings reports compositor presentation time, but
   *   Capturable is not guaranteed).
   * - Android: ❌ None - Views are unsupported.
   * - iOS: ❌ None - Views are unsupported.
   * - OpenHarmony: ⚠️ LayoutCommitted - Native ArkUI NDK does not expose a
   *   public paint/presentation completion signal.
   */
  ViewFrameStage GetGuaranteedFrameStage() const;

  /**
   * @brief Requests a correlated one-shot ViewFrameNotificationEvent for the
   *        latest update committed to this view's window.
   *
   * Call on the owning main/UI thread after mutating views (such as via
   * View::SetFrames() or property setters), or inside a View::BeginUpdates() /
   * View::EndUpdates() transaction (in which case waiting begins only after the
   * outermost EndUpdates() completes). Empty updates (including an empty
   * View::SetFrames({})) still run a real native barrier and produce a
   * correlated notification.
   *
   * Ordering, coalescing, and fallback semantics:
   * - Callback thread: ViewFrameNotificationEvent is always delivered
   *   asynchronously on the owning main/UI thread (never blocking the UI thread
   *   on compositor waits, and never re-entering synchronously inside this call
   *   or EndUpdates()). If no main-thread dispatcher exists on the platform,
   *   fallback notifications are delivered inline rather than silently dropped.
   * - Correlation & stale-frame protection: Each accepted call returns a unique,
   *   monotonically increasing non-zero update ID. A native render/present
   *   cycle captures the latest revision when painting begins and never
   *   satisfies requests created after that point.
   * - Coalescing: Multiple updates submitted before the next native paint
   *   cycle begins share one fence; earlier IDs report
   *   ViewFrameNotificationStatus::Coalesced with GetPresentedUpdateId() set
   *   to the newer ID actually rendered, while the latest ID reports Completed.
   * - Multi-window independence: Tracking and native fences are scoped per
   *   window root view, so independent windows never block or satisfy each other.
   * - Fallback when presentation cannot be confirmed: The backend never fakes
   *   presentation with a fixed delay. If @p required_stage exceeds what the
   *   backend can natively confirm, the event explicitly reports Unsupported or
   *   Unavailable along with the highest natively confirmed GetReachedStage().
   * - Termination: Hiding, minimizing, or closing the owning window, detaching
   *   the view, cancelling via CancelFrameNotification(), or removing all
   *   listeners terminates waiting promptly without duplicate callbacks or
   *   resource leaks.
   *
   * @param required_stage Minimum ViewFrameStage required for Completed status
   *        (defaults to ViewFrameStage::Capturable). ViewFrameStage::None or an
   *        out-of-range value is rejected and returns 0.
   * @return A non-zero monotonic update ID correlated with the subsequent
   *         ViewFrameNotificationEvent, or 0 if @p required_stage is invalid or
   *         this view does not have shared ownership.
   *
   * @see GetGuaranteedFrameStage() for six-platform availability and stage guarantees.
   */
  uint64_t RequestFrameNotification(ViewFrameStage required_stage = ViewFrameStage::Capturable);

  /**
   * @brief Cancels a pending frame notification requested by update ID.
   *
   * Silent cancellation: guarantees no ViewFrameNotificationEvent will be
   * emitted for @p update_id and releases native observers once no pending
   * requests remain on the owning window.
   *
   * @param update_id Correlation token previously returned by
   *        RequestFrameNotification().
   * @return true if @p update_id was pending and has been cancelled; false if
   *         @p update_id is 0, unknown, or already completed/cancelled.
   *
   * @see GetGuaranteedFrameStage() for platform availability.
   */
  bool CancelFrameNotification(uint64_t update_id);

  /**
   * @brief Cancels all pending frame notifications requested on this view.
   *
   * Guarantees no further ViewFrameNotificationEvent will be emitted for
   * previously requested update IDs on this view, and tears down native frame
   * observers once no pending requests remain on the owning window.
   *
   * @see CancelFrameNotification() and GetGuaranteedFrameStage().
   */
  void CancelAllFrameNotifications();

  /**
   * @brief Checks if this view has any pending frame notifications awaiting delivery.
   *
   * @return true while at least one request from RequestFrameNotification() on
   *         this view has neither completed nor been cancelled.
   *
   * @see GetGuaranteedFrameStage() for platform availability.
   */
  bool HasPendingFrameNotifications() const;

  /**
   * @brief Creates an empty container.
   */
  View();

  /**
   * @brief Wraps an existing native view without taking ownership.
   *
   * @param native_view NSView* on macOS, HWND on Windows, GtkWidget* on Linux,
   *        ArkUI_NodeHandle on OpenHarmony (owning ArkTS UI thread only).
   *        Used by Window for its root view.
   */
  explicit View(void* native_view);

  virtual ~View();

  View(const View&) = delete;
  View& operator=(const View&) = delete;
  View(View&&) = delete;
  View& operator=(View&&) = delete;

  /**
   * @brief Gets the unique identifier of this view.
   *
   * @return The id, carried by every ViewEvent this view emits.
   */
  ViewId GetId() const;

  /**
   * @brief Gets the backend this view was created with.
   *
   * @return The default backend at creation time; Native if that was WinUI3
   *         but the Windows App Runtime could not start on this thread (a
   *         diagnostic is written to stderr once).
   */
  ViewBackend GetBackend() const;

  /**
   * @brief Queries the support level of @p feature for this specific view
   *        instance, reflecting its actual runtime backend, control kind,
   *        native handle validity, and host/thread state.
   *
   * Unlike View::GetBackendFeatureSupport(), this query inspects the live
   * control without caching stale per-instance state:
   * - Reflects runtime fallback: if WinUI 3 was requested but this view fell
   *   back to classic Win32 (GetBackend() == ViewBackend::Native), only classic
   *   Win32 capabilities are reported.
   * - Reflects control-specific differences: for example, TextView fixed line
   *   height is StoredOnly on WinUI 3 and Linux GTK 3 (Native on macOS and
   *   Linux GTK 4.6+), Win32 RoundedCornerClipping is Approximate on containers
   *   and StoredOnly on standard controls, Win32 Antialiasing is Native on
   *   CanvasView and Approximate on general containers, OpenHarmony CanvasView
   *   Antialiasing is StoredOnly while ArkUI controls are Native, and WinUI 3
   *   FrameNotification is Approximate on root views and Unavailable on
   *   non-root views.
   * - Reflects handle and thread state: returns ViewFeatureSupport::Unknown for
   *   rendering features if the native handle is null or destroyed, and
   *   ViewFeatureSupport::Unavailable for FrameNotification when scheduling
   *   cannot run on this view or calling thread.
   * - Capture permission separation: ViewFeature::PartialCapture reports
   *   backend capability only; check ScreenCapturer::HasPermission() separately
   *   for runtime authorization.
   *
   * @param feature Capability to query.
   * @return Support level on this view; returns ViewFeatureSupport::Unknown for
   *         an unrecognized @p feature.
   *
   * @see GetBackendFeatureSupport() for platform availability, version gates,
   *      and cache invalidation rules.
   */
  ViewFeatureSupport GetFeatureSupport(ViewFeature feature) const;

  // === Tree ===

  /**
   * @brief Appends a subview, on top of the existing ones.
   *
   * A view already inside another parent is removed from it first. Ignored
   * for nullptr, for this view itself, for one of its ancestors, and for a
   * view of another backend (GetBackend()).
   *
   * @param subview The view to add.
   */
  void AddSubview(std::shared_ptr<View> subview);

  /**
   * @brief Inserts a subview at @p index in the z-order and layout order.
   *
   * @param index Position in the subview list; clamped to the count.
   * @param subview The view to insert.
   */
  void InsertSubview(size_t index, std::shared_ptr<View> subview);

  /**
   * @brief Removes a subview. The caller's reference keeps it alive.
   *
   * @param subview The subview to remove.
   * @return true if @p subview was a direct subview and is now detached.
   */
  bool RemoveSubview(std::shared_ptr<View> subview);

  /**
   * @brief Removes the subview at @p index.
   *
   * @param index Position in the subview list.
   * @return false if @p index is out of range.
   */
  bool RemoveSubviewAt(size_t index);

  /**
   * @brief Removes every subview.
   */
  void ClearSubviews();

  /**
   * @brief Gets the number of direct subviews.
   *
   * @return The count.
   */
  size_t GetSubviewCount() const;

  /**
   * @brief Gets the subview at @p index.
   *
   * @param index Position in the subview list.
   * @return The subview, or nullptr if @p index is out of range.
   */
  std::shared_ptr<View> GetSubviewAt(size_t index) const;

  /**
   * @brief Gets every direct subview, bottom-most first.
   *
   * @return A copy of the subview list.
   */
  std::vector<std::shared_ptr<View>> GetSubviews() const;

  /**
   * @brief Gets the parent view.
   *
   * @return The parent, or nullptr for a root view or a detached view.
   */
  std::shared_ptr<View> GetParent() const;

  /**
   * @brief Gets the window this view is currently inside.
   *
   * @return The window, or nullptr while the view is not under a window's
   *         root view.
   */
  std::shared_ptr<Window> GetWindow() const;

  // === Geometry & layout ===

  /**
   * @brief Sets the frame, relative to the parent's top-left corner.
   *
   * Under a Row or Column parent the frame is overwritten by the next layout
   * pass; use SetPreferredSize() and SetFlex() there instead. Ignored on a
   * root view, whose frame follows the window's content area.
   *
   * @param frame Origin and size in logical points.
   */
  void SetFrame(Rectangle frame);

  /**
   * @brief Gets the current frame, relative to the parent's top-left corner.
   *
   * @return The frame in logical points, read from the native view.
   */
  Rectangle GetFrame() const;

  /**
   * @brief Gets the actual measured bounds relative to the root view's
   * top-left corner.
   *
   * Converts this view's native bounds into the coordinate space of its root
   * view (typically the owning window's content view) in logical points, with
   * the origin at the root's top-left corner and y growing downwards.
   *
   * @return The bounds in root coordinates, or {0, 0, 0, 0} when views are
   *         unsupported or the native handle is unavailable. For a root view
   *         itself, returns {0, 0, width, height}.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - AppKit convertRect:toView: with top-left y flip
   * - Windows: ✅ Fully supported - Win32 MapWindowPoints scaled by window DPI,
   *   and WinUI 3 TransformToVisual relative to the root Canvas
   * - Linux: ✅ Fully supported - GTK 4 gtk_widget_compute_bounds / GTK 3
   *   gtk_widget_translate_coordinates relative to the root GtkFixed
   * - Android: ❌ Not applicable - Returns {0, 0, 0, 0}
   * - iOS: ❌ Not applicable - Returns {0, 0, 0, 0}
   * - OpenHarmony: ⚠️ Accumulates native layout offsets along the parent chain
   */
  Rectangle GetBoundsInRoot() const;

  /**
   * @brief Captures a read-only snapshot of runtime geometry, backend,
   * clipping, and text/font diagnostics for this view.
   *
   * Reports requested vs. actual placed geometry, visible region after parent
   * and scroll viewport clipping, owning window scale factor, requested and
   * actual backends, and (for text controls) resolved font family, weight,
   * line count, first/last baselines, tight ink bounds, layout bounds, and
   * truncation.
   *
   * Coordinate origins and units:
   * - All coordinates and dimensions are in logical points (pt / DIPs / vp),
   *   with y growing downwards.
   * - `requested_frame` and `actual_frame` use the parent top-left origin.
   * - `*_in_root` rectangles use the owning window content area top-left origin.
   * - `screen_bounds` and `visible_screen_bounds` use the virtual-desktop
   *   primary display top-left origin (via Window::ClientToScreen()).
   * - `text` baselines and ink/layout rectangles use this view's top-left origin.
   *
   * Safety and privacy guarantees:
   * - Strictly read-only: never triggers native layout passes, focus changes,
   *   or synthetic input events.
   * - Never outputs raw text content, user input, or passwords. Secure fields
   *   report `text.is_secure == true` and omit line/baseline/ink/truncation metrics.
   * - Safe on detached, hidden, unsupported, or closed-window views: returns
   *   `valid == false` or `mounted == false` with unavailable fields explicitly
   *   marked via `has_* == false`.
   *
   * @return Runtime diagnostics snapshot for this view.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - AppKit NSView / NSScrollView / NSWindow
   *   geometry and CoreText / TextKit font, baseline, ink-bounds, and truncation
   *   diagnostics.
   * - Windows: ✅ Fully supported - Independent paths for classic Win32/GDI
   *   (HWND / GDI HFONT / GetTextFaceW / GetGlyphOutlineW) and WinUI 3
   *   (XAML VisualTree / TransformToVisual / XamlRoot scale / TextBlock /
   *   DirectWrite). Records both requested and actual backends so Win32
   *   fallbacks are never misattributed to WinUI 3.
   * - Linux: ✅ Fully supported - GTK 4 / GTK 3 widget bounds, GtkScrolledWindow
   *   viewport clipping, window scale factor, and live Pango font, baseline,
   *   ink-bounds, and ellipsization diagnostics.
   * - Android: ❌ Not applicable - Views are unsupported; returns `valid == false`.
   * - iOS: ❌ Not applicable - Views are unsupported; returns `valid == false`.
   * - OpenHarmony: ⚠️ Geometry, mount state, window scale factor, and parent
   *   clipping are reported from ArkUI nodes; text font/baseline/ink diagnostics
   *   are explicitly marked unavailable (`has_* == false`) because the public
   *   ArkUI C NDK does not expose resolved glyph layout metrics.
   */
  ViewDiagnostics GetDiagnostics() const;

  /**
   * @brief Sets the size a Row or Column parent should give this view.
   *
   * A zero width or height means "use the intrinsic size" on that axis.
   *
   * @param size The preferred size in logical points.
   */
  void SetPreferredSize(Size size);

  /**
   * @brief Gets the preferred size.
   *
   * @return The size set by SetPreferredSize(); zero by default.
   */
  Size GetPreferredSize() const;

  /**
   * @brief Gets the size the view wants to be when nothing stretches it.
   *
   * A Row or Column parent uses it on every axis where SetPreferredSize()
   * left 0, so nested rows and columns size to their content.
   *
   * @return The intrinsic size in logical points: the native control's own
   *         size; for a Row or Column container, what its visible subviews
   *         need at their preferred or intrinsic sizes, plus spacing and
   *         padding; zero for an Absolute container.
   */
  Size GetIntrinsicSize() const;

  /**
   * @brief Sets this view's share of the leftover main-axis space in a Row or
   * Column parent.
   *
   * @param flex 0 keeps the preferred or intrinsic size; a positive value
   *        takes leftover space in proportion to the other flex values.
   */
  void SetFlex(double flex);

  /**
   * @brief Gets the flex factor.
   *
   * @return The value set by SetFlex(); 0 by default.
   */
  double GetFlex() const;

  /**
   * @brief Sets the cross-axis placement inside a Row or Column parent.
   *
   * @param alignment Stretch by default.
   */
  void SetAlignment(ViewAlignment alignment);

  /**
   * @brief Gets the cross-axis placement.
   *
   * @return The alignment set by SetAlignment().
   */
  ViewAlignment GetAlignment() const;

  /**
   * @brief Sets how this view places its subviews.
   *
   * @param layout Absolute by default.
   */
  void SetLayout(ViewLayout layout);

  /**
   * @brief Gets how this view places its subviews.
   *
   * @return The layout set by SetLayout().
   */
  ViewLayout GetLayout() const;

  /**
   * @brief Sets the gap between neighbouring subviews of a Row or Column.
   *
   * @param spacing Gap in logical points; 0 by default.
   */
  void SetSpacing(double spacing);

  /**
   * @brief Gets the gap between neighbouring subviews.
   *
   * @return The spacing set by SetSpacing().
   */
  double GetSpacing() const;

  /**
   * @brief Sets the inset between this view's edges and its Row or Column
   * content.
   *
   * @param padding Insets in logical points; zero by default.
   */
  void SetPadding(EdgeInsets padding);

  /**
   * @brief Gets the inset between this view's edges and its content.
   *
   * @return The padding set by SetPadding().
   */
  EdgeInsets GetPadding() const;

  // === Appearance & state ===

  /**
   * @brief Sets whether the view is drawn. A hidden view takes no space in a
   * Row or Column.
   *
   * @param is_visible true to show, false to hide.
   */
  void SetVisible(bool is_visible);

  /**
   * @brief Checks if the view is visible.
   *
   * @return true unless hidden with SetVisible(false).
   */
  bool IsVisible() const;

  /**
   * @brief Sets whether the view accepts input.
   *
   * @param is_enabled false greys out a control and ignores its input.
   */
  void SetEnabled(bool is_enabled);

  /**
   * @brief Checks if the view accepts input.
   *
   * @return true unless disabled with SetEnabled(false).
   */
  bool IsEnabled() const;

  /**
   * @brief Sets the background colour.
   *
   * @param color The colour; a zero alpha restores the platform default.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Drawn by the view's layer
   * - Windows: ⚠️ Containers and labels only - Other controls keep the theme colour
   * - Linux: ⚠️ Applied through a CSS provider - The theme may override it
   * - Android: ❌ Not applicable - Always ignored
   * - iOS: ❌ Not applicable - Always ignored
   * - OpenHarmony: ✅ Native ArkUI background colour; zero alpha resets the attribute.
   */
  void SetBackgroundColor(Color color);

  /**
   * @brief Gets the background colour.
   *
   * @return The colour set by SetBackgroundColor(); transparent by default.
   */
  Color GetBackgroundColor() const;

  /**
   * @brief Sets the border colour and stroke width.
   *
   * The border stroke is drawn inset from the view's outer frame edges
   * (occupying `[0, width]` along each side) and follows GetCornerRadius()
   * using the effective clamped corner radius. Because the border lies within
   * the view's outer bounds and draws around/over clipped content, its outer
   * edge remains visible when SetClipToBounds(true) is enabled.
   *
   * @param color Border colour; a zero alpha hides the border.
   * @param width Border thickness in logical points; values <= 0 or non-finite
   *        hide the border.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - CALayer borderColor / borderWidth (drawn over
   *   layer content and subviews on containers, controls, and CanvasView)
   * - Windows: ⚠️ WinUI 3: ✅ Supported on containers, labels, CanvasView (top
   *   border overlay), and controls. Classic Win32: ⚠️ Supported on containers
   *   (GDI+ rounded stroke aligned to SetWindowRgn) and CanvasView; other
   *   native controls ignore SetBorder()
   * - Linux: ✅ Fully supported - CSS border via GtkCssProvider (GTK 4 & GTK 3)
   *   and Cairo border stroke on CanvasView
   * - Android: ⚠️ Stored only - Views are unsupported
   * - iOS: ⚠️ Stored only - Views are unsupported
   * - OpenHarmony: ✅ Native ArkUI NODE_BORDER_WIDTH / NODE_BORDER_COLOR
   */
  void SetBorder(const Color& color, double width);

  /**
   * @brief Gets the border colour.
   * @see SetBorder() for platform availability.
   */
  Color GetBorderColor() const;

  /**
   * @brief Gets the border width in logical points.
   * @see SetBorder() for platform availability.
   */
  double GetBorderWidth() const;

  /**
   * @brief Sets the corner radius in logical points.
   *
   * Non-positive or non-finite values restore square corners (`0.0`).
   * Visually, radii exceeding `min(width, height) / 2` are clamped uniformly
   * to `min(width, height) / 2` (forming a stadium capsule or circle rather
   * than a stretched ellipse); GetCornerRadius() retains the requested
   * non-negative value so subsequent frame resizes recompute the effective
   * clamped radius automatically.
   *
   * Scope of corner radius:
   * - Always rounds the view's own background (SetBackgroundColor()) and
   *   border (SetBorder()), even when IsClipToBounds() is false.
   * - Clips the view's own drawing content (such as CanvasView paths) and
   *   subviews to the rounded boundary only when SetClipToBounds(true) is
   *   enabled (except on classic Win32 containers, where SetWindowRgn clips
   *   child HWNDs whenever radius > 0).
   * - Specialized continuous-corner paths (such as SwiftUI squircles) remain
   *   the responsibility of upper layers via CanvasView::SetPath().
   *
   * @param radius Corner radius in logical points; values <= 0 restore square
   *        corners.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - CALayer cornerRadius (auto-clamped to
   *   min(w, h)/2); clips content and subviews when SetClipToBounds(true)
   * - Windows: ⚠️ WinUI 3: ✅ Supported on containers, labels, CanvasView, and
   *   controls (clamped to min(w, h)/2); pairs with Composition rounded clip
   *   when SetClipToBounds(true). Classic Win32: ⚠️ Containers use
   *   SetWindowRgn (clamped to min(w, h)/2), which always clips child HWNDs
   *   even when IsClipToBounds() is false; CanvasView rounds background/border
   *   and clips paths when SetClipToBounds(true); other controls ignore it
   * - Linux: ✅ Fully supported - GTK 4 CSS border-radius + GSK rounded clip
   *   and Cairo rounded clip on CanvasView; GTK 3 CSS border-radius on
   *   backgrounds/borders and Cairo rounded clip on CanvasView
   * - Android: ⚠️ Stored only - Views are unsupported
   * - iOS: ⚠️ Stored only - Views are unsupported
   * - OpenHarmony: ✅ Native ArkUI NODE_BORDER_RADIUS
   */
  void SetCornerRadius(double radius);

  /**
   * @brief Gets the corner radius in logical points.
   * @see SetCornerRadius() for platform availability.
   */
  double GetCornerRadius() const;

  /**
   * @brief Sets the view opacity, clamped to [0.0, 1.0].
   *
   * Applied once as a group opacity across the view's background, border,
   * drawing content (including CanvasView fills, gradients, and strokes), and
   * subviews without double-compositing. Restoring `1.0` removes intermediate
   * translucency cleanly. Non-finite values are ignored.
   *
   * @param opacity 0.0 is fully transparent; 1.0 is fully opaque (default).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - NSView alphaValue (CoreAnimation group opacity)
   * - Windows: ✅ Fully supported - WinUI 3 UIElement.Opacity; classic Win32
   *   WS_EX_LAYERED alpha (and atomic offscreen alpha blend on CanvasView)
   * - Linux: ✅ Fully supported - gtk_widget_set_opacity (GTK 4 & GTK 3)
   * - Android: ⚠️ Stored only - Views are unsupported
   * - iOS: ⚠️ Stored only - Views are unsupported
   * - OpenHarmony: ✅ Native ArkUI NODE_OPACITY
   */
  void SetOpacity(double opacity);

  /**
   * @brief Gets the view opacity in [0.0, 1.0].
   * @see SetOpacity() for platform availability.
   */
  double GetOpacity() const;

  /**
   * @brief Sets whether subviews and drawing content are clipped to this
   * view's bounds (respecting GetCornerRadius() when non-zero).
   *
   * When false (default), subviews may overflow the view's frame and rounded
   * corners on backends that allow unclipped children; the view's own
   * background and border remain bounded and rounded to GetCornerRadius().
   * When true, subviews and CanvasView drawing are clipped to the view's
   * effective rounded or rectangular bounds while keeping the border's outer
   * edge visible.
   *
   * Clipping is applied in the view's local coordinate space before
   * SetTransform(), so scaling and rotation transform the clipped silhouette
   * together with the view's content and subviews. Frame size changes update
   * the clip bounds automatically, and resetting to false removes any active
   * clip region completely.
   *
   * @param is_clip_to_bounds true to clip to bounds; false by default.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - CALayer masksToBounds (respects
   *   cornerRadius and applies before layer transform)
   * - Windows: ⚠️ WinUI 3: ✅ UIElement.Clip + CompositionGeometricClip
   *   (CompositionRoundedRectangleGeometry) applied before RenderTransform
   *   while keeping container borders visible. Classic Win32: ⚠️ Child HWNDs
   *   are always clipped by the OS to their parent HWND client rect and
   *   SetWindowRgn even when false; CanvasView honours SetClipToBounds for
   *   rounded clipping of its vector drawing
   * - Linux: ⚠️ GTK 4: ✅ gtk_widget_set_overflow(GTK_OVERFLOW_HIDDEN) clips
   *   subviews to the rounded padding box before CSS transform, and CanvasView
   *   clips in Cairo. GTK 3: ⚠️ Stored only for container subviews; CanvasView
   *   clips its Cairo drawing to rounded bounds when true
   * - Android: ⚠️ Stored only - Views are unsupported
   * - iOS: ⚠️ Stored only - Views are unsupported
   * - OpenHarmony: ✅ Native ArkUI NODE_CLIP (clips children to
   *   NODE_BORDER_RADIUS)
   */
  void SetClipToBounds(bool is_clip_to_bounds);

  /**
   * @brief Checks if subviews and content are clipped to bounds.
   * @see SetClipToBounds() for platform availability.
   */
  bool IsClipToBounds() const;

  /**
   * @brief Sets whether this view participates in pointer hit testing.
   *
   * When false, pointer events pass through to underlying views.
   *
   * @param is_hit_test_visible true by default.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - NSView hitTest: pass-through and event monitor filtering
   * - Windows: ✅ Fully supported - WinUI 3 UIElement.IsHitTestVisible and Win32 WM_NCHITTEST HTTRANSPARENT
   * - Linux: ⚠️ GTK 4 gtk_widget_set_can_target; event filtering on GTK 3
   * - Android: ⚠️ Stored only - Views are unsupported
   * - iOS: ⚠️ Stored only - Views are unsupported
   * - OpenHarmony: ✅ Native ArkUI NODE_HIT_TEST_BEHAVIOR
   */
  void SetHitTestVisible(bool is_hit_test_visible);

  /**
   * @brief Checks if this view participates in pointer hit testing.
   * @see SetHitTestVisible() for platform availability.
   */
  bool IsHitTestVisible() const;

  /**
   * @brief Sets whether this view receives hover events while its owning
   * application or window is inactive.
   *
   * Useful for non-activating floating windows (Window::SetNonActivating(true))
   * that need ViewPointerEventKind::Enter, Leave, and Move while the app is
   * in the background.
   *
   * @param is_inactive_hover_enabled true to track hover even when inactive;
   *        false by default.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - NSTrackingArea with NSTrackingActiveAlways
   * - Windows: ✅ Fully supported - Win32/WinUI 3 deliver hover to inactive windows natively
   * - Linux: ✅ Fully supported - GTK motion controllers deliver hover to inactive windows natively
   * - Android: ⚠️ Stored only - Views are unsupported
   * - iOS: ⚠️ Stored only - Views are unsupported
   * - OpenHarmony: ⚠️ Stored only
   */
  void SetInactiveHoverEnabled(bool is_inactive_hover_enabled);

  /**
   * @brief Checks if this view tracks hover events while inactive.
   * @see SetInactiveHoverEnabled() for platform availability.
   */
  bool IsInactiveHoverEnabled() const;

  /**
   * @brief Applies a drop shadow to this view.
   *
   * @param color Shadow colour (alpha controls shadow opacity).
   * @param radius Blur radius in logical points (>= 0).
   * @param offset_x Horizontal shadow offset in logical points.
   * @param offset_y Vertical shadow offset in logical points (positive downwards).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - CALayer shadowColor / shadowOpacity / shadowRadius / shadowOffset
   * - Windows: ⚠️ WinUI 3 ThemeShadow elevation; stored only on Win32 child HWNDs
   * - Linux: ✅ Fully supported - CSS box-shadow via GtkCssProvider
   * - Android: ⚠️ Stored only - Views are unsupported
   * - iOS: ⚠️ Stored only - Views are unsupported
   * - OpenHarmony: ⚠️ Stored only
   */
  void SetShadow(const Color& color, double radius, double offset_x, double offset_y);

  /**
   * @brief Removes any drop shadow applied by SetShadow().
   * @see SetShadow() for platform availability.
   */
  void ClearShadow();

  /**
   * @brief Checks if this view currently has a shadow configured.
   * @see SetShadow() for platform availability.
   */
  bool HasShadow() const;

  /**
   * @brief Applies a 2D scale and rotation transform centred on the view.
   *
   * Around the view's geometric centre (`50% 50%`), scaling (`scale_x`,
   * `scale_y`) is applied first along local axes, followed by clockwise
   * rotation (`rotation_degrees`). The transform is applied after local
   * clipping (SetClipToBounds() / SetCornerRadius()), so the clipped boundary
   * scales and rotates together with the view's background, border, and
   * subviews. Non-finite arguments are ignored.
   *
   * @param scale_x Horizontal scale factor (1.0 = unscaled).
   * @param scale_y Vertical scale factor (1.0 = unscaled).
   * @param rotation_degrees Clockwise rotation in degrees.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - CALayer CATransform3D (scale then clockwise
   *   rotation around view centre, applied after masksToBounds)
   * - Windows: ⚠️ WinUI 3: ✅ CompositeTransform around RenderTransformOrigin
   *   (0.5, 0.5) applied after local clip. Classic Win32: ❌ Stored only -
   *   Win32 child HWNDs do not support 2D affine transforms
   * - Linux: ⚠️ GTK 4: ✅ CSS `transform: rotate(...) scale(...)` around
   *   widget centre applied after overflow clip. GTK 3: ❌ Stored only
   * - Android: ⚠️ Stored only - Views are unsupported
   * - iOS: ⚠️ Stored only - Views are unsupported
   * - OpenHarmony: ✅ Native ArkUI NODE_SCALE / NODE_ROTATE
   */
  void SetTransform(double scale_x, double scale_y, double rotation_degrees);

  /**
   * @brief Resets the view transform to identity (scale 1, 1; rotation 0).
   * @see SetTransform() for platform availability.
   */
  void ResetTransform();

  /**
   * @brief Sets the tooltip shown when the pointer rests on the view.
   *
   * @param tooltip The text, or std::nullopt for none.
   * @note Platform availability:
   * - macOS: ✅ Native view tooltip.
   * - Windows: ✅ Native tooltip for the selected view backend.
   * - Linux: ✅ GTK tooltip.
   * - Android: ❌ Stores the value without displaying it.
   * - iOS: ❌ Stores the value without displaying it.
   * - OpenHarmony: ⚠️ Native hover events and an API 18+ nonmodal SDK popup.
   *   The ContentSlot host must supply the companion NativeTooltipHost adapter.
   *   Empty text or std::nullopt clears the display. Calls require the owning UI
   *   thread. Hidden/disabled/detached views do not show pending tips.
   */
  void SetTooltip(const std::optional<std::string>& tooltip);

  /**
   * @brief Gets the tooltip.
   *
   * @return The text set by SetTooltip(), or std::nullopt.
   */
  std::optional<std::string> GetTooltip() const;

  /**
   * @brief Sets the mouse cursor shown while the pointer is over this view.
   *
   * Pass ViewCursor::Inherit to clear this view's cursor override and fall back
   * to the nearest ancestor view's cursor (or the platform default). Moving
   * between nested views activates the innermost non-Inherit cursor; hiding,
   * detaching, or destroying a view or closing its window invalidates cursor
   * regions so no stale cursor override remains.
   *
   * @param cursor The cursor shape to display over this view.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - AppKit cursor rects and cursorUpdate tracking
   * - Windows: ✅ Fully supported - Win32 WM_SETCURSOR and WinUI 3 ProtectedCursor
   * - Linux: ✅ Fully supported - GTK 4 widget cursor and GTK 3 GdkWindow cursor
   * - Android: ❌ Not applicable - Views are unsupported
   * - iOS: ❌ Not applicable - Views are unsupported
   * - OpenHarmony: ❌ Not applicable - Stored only without changing the pointer cursor
   */
  void SetCursor(ViewCursor cursor);

  /**
   * @brief Gets the mouse cursor configured on this view.
   *
   * @return The cursor set by SetCursor(), or ViewCursor::Inherit by default.
   * @see SetCursor() for platform availability.
   */
  ViewCursor GetCursor() const;

  /**
   * @brief Sets the accessible name announced by assistive technologies.
   *
   * @param label The accessible label, or std::nullopt to restore the control's
   *        default accessible name.
   * @note Platform availability:
   * - macOS: ✅ Native NSAccessibility label.
   * - Windows: ✅ MSAA / UI Automation accessible name for Win32 and WinUI 3.
   * - Linux: ✅ ATK accessible object name.
   * - Android: ❌ Stores the value without applying it.
   * - iOS: ❌ Stores the value without applying it.
   * - OpenHarmony: ✅ Native ArkUI NODE_ACCESSIBILITY_TEXT attribute.
   */
  void SetAccessibilityLabel(const std::optional<std::string>& label);

  /**
   * @brief Gets the accessible name set on this view.
   *
   * @return The text set by SetAccessibilityLabel(), or std::nullopt.
   */
  std::optional<std::string> GetAccessibilityLabel() const;

  /**
   * @brief Gives the view keyboard focus. Ignored for views that cannot take
   * focus, such as a container or a label.
   */
  void Focus();

  /**
   * @brief Takes keyboard focus away from the view.
   */
  void Blur();

  /**
   * @brief Checks whether this view currently holds control-level keyboard focus.
   *
   * This is a strictly read-only query that never activates the application or
   * steals window/control focus. Control focus is distinct from top-level window
   * focus (`Window::IsFocused()`) and application activation
   * (`Application::IsActive()`):
   * - macOS: Checks whether this control (or its active field editor) is its
   *   `NSWindow.firstResponder`; a window remembers its first responder even
   *   when unfocused, so combine with `Window::IsFocused()` to know whether the
   *   control is actively receiving keyboard input.
   * - Windows (Classic Win32, `ViewBackend::Native`): Checks `GetFocus()` on
   *   the native child HWND (false when another window or app is focused).
   * - Windows (WinUI 3, `ViewBackend::WinUI3`): Checks that this control is the
   *   focused element in its `XamlRoot` AND its `FocusState` is not `Unfocused`
   *   (agrees with `ViewFocusedEvent` / `ViewBlurredEvent` across windows).
   * - Linux: Checks `gtk_widget_has_focus()` (GTK 3/4).
   *
   * @return true if this view currently holds control-level focus; false
   *         otherwise or on unsupported platforms.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported
   * - Windows: ✅ Fully supported - Independent Classic Win32 and WinUI 3 queries
   * - Linux: ✅ Fully supported
   * - Android: ❌ Not applicable - Always returns false
   * - iOS: ❌ Not applicable - Always returns false
   * - OpenHarmony: ✅ Supported
   */
  bool IsFocused() const;

  /**
   * @brief Queries the view or control's current presented interaction state.
   *
   * Reads native control state without synthesizing input or mutating the
   * control. Each field distinguishes `ViewStateValue::Inactive` (currently
   * false) from `ViewStateValue::NotApplicable` (state does not apply to this
   * control kind) and `ViewStateValue::Unsupported` (active platform or
   * backend cannot read this state natively, or the view is invalid). Control
   * focus (`focused`) and window focus (`window_focused`) are reported
   * separately.
   *
   * Transient `hovered` and `pressed` states never remain stale after control
   * reuse, hiding, disabling, detaching, window deactivation, or destruction.
   *
   * @return A ViewInteractionState snapshot describing the current presented
   *         states; all fields are `ViewStateValue::Unsupported` when views
   *         are unsupported or the native control is unavailable.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported (AppKit) - Button, Checkbox, Toggle, and Picker
   *   report hovered, pressed, disabled, focused (NSWindow.firstResponder),
   *   window_focused (NSWindow.isKeyWindow), and control-specific checked or
   *   selected states.
   * - Windows: ⚠️ Backend-specific - WinUI 3 fully supports Button, Checkbox,
   *   Toggle, and Picker (ButtonBase IsPointerOver/IsPressed, Control visual
   *   and pointer state, IsEnabled, FocusState, foreground window,
   *   IsChecked/IsOn, and SelectedIndex). Classic Win32 supports Button,
   *   Checkbox, and Toggle (WM_MOUSEMOVE/WM_MOUSELEAVE, BM_GETSTATE BST_PUSHED,
   *   IsWindowEnabled, GetFocus, GetForegroundWindow, BM_GETCHECK); classic
   *   Win32 Picker supports hovered, disabled, focused, window_focused, and
   *   selected (CB_GETCURSEL), and reports ViewStateValue::Unsupported for
   *   pressed.
   * - Linux: ✅ Fully supported (GTK 4 / GTK 3) - Button, Checkbox, Toggle, and
   *   Picker report hovered (PRELIGHT), pressed (GTK 4 ACTIVE / passive pointer
   *   tracking), disabled (INSENSITIVE), focused (toplevel focus widget
   *   independent of window activation), window_focused (gtk_window_is_active),
   *   and checked or selected states.
   * - Android: ❌ Not applicable - Views are unsupported; all fields return
   *   ViewStateValue::Unsupported.
   * - iOS: ❌ Not applicable - Views are unsupported; all fields return
   *   ViewStateValue::Unsupported.
   * - OpenHarmony: ⚠️ Partial - Native ArkUI nodes report hovered, disabled,
   *   focused, and window_focused where available and Unsupported for pressed;
   *   unbacked extended controls (Toggle, Checkbox, Picker) return Unsupported.
   */
  ViewInteractionState GetInteractionState() const;

 protected:
  /**
   * @brief Wraps the native control a subclass constructor created; the view
   * owns it. Not a public constructor: View(void*) never takes ownership.
   */
  struct NativeControl;
  explicit View(NativeControl control);

  void StartEventListening() override;
  void StopEventListening() override;
  void* GetNativeObjectInternal() const override;

  // The controls reach their native object through this; Impl itself is
  // private to the library (view_impl.h).
  class Impl;
  std::unique_ptr<Impl> pimpl_;

 private:
  friend class Window;
  friend struct ViewInternal;
};

// ---------------------------------------------------------------------------
// Controls
// ---------------------------------------------------------------------------

/**
 * @class Label
 * @brief Read-only text.
 *
 * @see View for tree, geometry, layout and platform availability.
 */
class Label : public View {
 public:
  /**
   * @brief Creates a label.
   *
   * @param text Initial text.
   */
  explicit Label(const std::string& text = "");
  virtual ~Label();

  /**
   * @brief Sets the text.
   *
   * @param text Any string; newlines start a new line.
   */
  void SetText(const std::string& text);

  /**
   * @brief Gets the text.
   *
   * @return The current text.
   */
  std::string GetText() const;

  /**
   * @brief Sets the text colour.
   *
   * @param color The colour; a zero alpha restores the platform default.
   */
  void SetTextColor(Color color);

  /**
   * @brief Gets the text colour.
   *
   * @return The colour set by SetTextColor(); transparent when at the default.
   */
  Color GetTextColor() const;

  /**
   * @brief Sets the font size.
   *
   * @param size Size in points; 0 restores the platform default.
   */
  void SetFontSize(double size);

  /**
   * @brief Gets the font size.
   *
   * @return The size in points; 0 while at the platform default.
   */
  double GetFontSize() const;

  /**
   * @brief Sets the font family name.
   *
   * @param family Family name (for example "Menlo" or "monospace"), or
   *        std::nullopt to restore the platform UI font.
   */
  void SetFontFamily(const std::optional<std::string>& family);

  /**
   * @brief Gets the font family name.
   *
   * @return The family set by SetFontFamily(), or std::nullopt for the default.
   */
  std::optional<std::string> GetFontFamily() const;

  /**
   * @brief Sets the numeric font weight.
   *
   * @param weight OpenType/CSS weight in 100..900 (400 regular, 700 bold);
   *        0 restores the platform default weight.
   */
  void SetFontWeight(int weight);

  /**
   * @brief Gets the numeric font weight.
   *
   * @return The weight in 100..900, or 0 while at the platform default.
   */
  int GetFontWeight() const;

  /**
   * @brief Sets the horizontal placement of the text.
   *
   * @param alignment Start by default.
   */
  void SetTextAlignment(TextAlignment alignment);

  /**
   * @brief Gets the horizontal placement of the text.
   *
   * @return The alignment set by SetTextAlignment().
   */
  TextAlignment GetTextAlignment() const;

  /**
   * @brief Sets the vertical placement of the text within the label's content box.
   *
   * The vertical alignment reference box is the label's frame inset by
   * `GetTextLayoutMetrics().content_insets` (origin at the label's top-left
   * corner, y growing downwards). Vertical offset is computed once for the
   * entire laid-out text block without per-line cumulative drift, and normal
   * line height preserves full descender clearance without clipping.
   *
   * @param alignment TextVerticalAlignment::Top by default.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Custom NSTextFieldCell drawing rect alignment
   * - Windows: ✅ Fully supported - WinUI 3 TextBlock placement inside its host
   *   Canvas; classic Win32/GDI custom label paint path
   * - Linux: ✅ Fully supported - GtkLabel yalign (0.0 / 0.5 / 1.0)
   * - Android: ⚠️ Stored only - Views are unsupported
   * - iOS: ⚠️ Stored only - Views are unsupported
   * - OpenHarmony: ⚠️ Stored only - Native vertical alignment is not applied
   */
  void SetTextVerticalAlignment(TextVerticalAlignment alignment);

  /**
   * @brief Gets the vertical placement of the text.
   *
   * @return The vertical alignment set by SetTextVerticalAlignment();
   *         TextVerticalAlignment::Top by default.
   * @see SetTextVerticalAlignment() for platform availability.
   */
  TextVerticalAlignment GetTextVerticalAlignment() const;

  /**
   * @brief Queries the actual rendered text layout, baselines, ink bounds,
   * content insets, and clipping margins of this label.
   *
   * Evaluates the label's current text or TextRun list, font, wrapping width,
   * line limit, line height, line spacing, tracking, horizontal alignment,
   * vertical alignment, border/control insets, rendering backend
   * (GetBackend()), and owning window scale factor.
   *
   * All returned coordinates are in logical points relative to the label's
   * frame top-left corner `(0, 0)` with y growing downwards. When the label
   * has not yet been given a positive frame width, layout is measured
   * unconstrained. See TextLayoutMetrics for rounding and failure semantics.
   *
   * @return Control-relative native layout metrics (`valid == false` on
   *         unsupported backends or when the native handle is unavailable).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - AppKit TextKit / CoreText matching NativeApiLabelCell
   * - Windows: ✅ Fully supported - Classic Win32/GDI layout at window DPI for
   *   ViewBackend::Native; WinUI 3 TextBlock + DirectWrite for ViewBackend::WinUI3
   * - Linux: ✅ Fully supported - GtkLabel PangoLayout extents and layout offsets
   * - Android: ❌ Not implemented - Returns invalid TextLayoutMetrics (`valid == false`)
   * - iOS: ❌ Not implemented - Returns invalid TextLayoutMetrics (`valid == false`)
   * - OpenHarmony: ❌ Not implemented - Returns invalid TextLayoutMetrics (`valid == false`)
   */
  TextLayoutMetrics GetTextLayoutMetrics() const;

  /**
   * @brief Sets the maximum number of lines displayed.
   *
   * @param limit Maximum line count; values <= 0 allow unlimited lines (default).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - NSTextField maximumNumberOfLines and TextKit layout
   * - Windows: ✅ Fully supported - WinUI 3 TextBlock.MaxLines and classic Win32 GDI
   *   custom paint subclass
   * - Linux: ✅ Fully supported - GtkLabel lines / Pango layout
   * - Android: ⚠️ Stored only - Views are unsupported
   * - iOS: ⚠️ Stored only - Views are unsupported
   * - OpenHarmony: ✅ Native ArkUI NODE_TEXT_MAX_LINES
   */
  void SetLineLimit(int limit);

  /**
   * @brief Gets the maximum line count (0 means unlimited).
   * @see SetLineLimit() for platform availability.
   */
  int GetLineLimit() const;

  /**
   * @brief Sets where an ellipsis is inserted when text overflows the label's
   * line limit and width.
   *
   * Truncation affects visual presentation only: GetText() always returns the
   * full untruncated UTF-8 text, and assistive technologies continue to
   * receive either the explicit SetAccessibilityLabel() override or the full
   * untruncated text. Changing width, font, tracking, line limit, text, or
   * truncation mode re-evaluates truncation cleanly without mutating the
   * stored text, and widening the label so the full text fits removes any
   * ellipsis. When GetLineLimit() is 0 (unlimited lines), text wraps normally
   * without ellipsizing. Invalid enum values are normalized to
   * TextTruncationMode::Tail.
   *
   * @param mode Truncation mode (`TextTruncationMode::Tail` by default).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Single-line without explicit newlines uses
   *   native NSTextField NSLineBreakByTruncatingHead / Middle / Tail /
   *   Clipping; multi-line Head / Middle and explicit-newline overflow use
   *   AppKit TextKit grapheme-safe layout while preserving GetText() and
   *   NSAccessibility value.
   * - Windows: ✅ Fully supported on both backends independently - WinUI 3
   *   uses native TextBlock TextTrimming (CharacterEllipsis / Clip) for
   *   single-paragraph Tail and None, and TextBlock-measured grapheme-safe
   *   display text for Head, Middle, and explicit-newline overflow while
   *   preserving GetText() and AutomationProperties.Name; classic Win32/GDI
   *   measures and draws grapheme-safe Tail / Head / Middle / None in its
   *   custom paint subclass while keeping full text on the HWND and MSAA/UIA.
   * - Linux: ✅ Fully supported - Single-paragraph Tail / Head / Middle use
   *   native GtkLabel Pango ellipsize modes; None and multi-paragraph newline
   *   overflow use Pango-measured grapheme-safe clamping while preserving
   *   GetText() and GTK/ATK accessible name.
   * - Android: ⚠️ Stored only - Views are unsupported.
   * - iOS: ⚠️ Stored only - Views are unsupported.
   * - OpenHarmony: ✅ Native ArkUI NODE_TEXT_OVERFLOW and
   *   NODE_TEXT_ELLIPSIS_MODE (start / center / end / clip) when line_limit > 0.
   */
  void SetTruncationMode(TextTruncationMode mode);

  /**
   * @brief Gets the truncation mode applied when text overflows the label's
   * line limit.
   *
   * @return The mode set by SetTruncationMode() (`TextTruncationMode::Tail` by
   *         default).
   * @see SetTruncationMode() for platform availability.
   */
  TextTruncationMode GetTruncationMode() const;

  /**
   * @brief Sets a fixed line height before additional line spacing.
   *
   * @param height Height in logical points. Zero restores natural line height.
   * Negative or non-finite values are ignored. The default is zero.
   *
   * A small height may cause glyphs to overlap or be clipped. This setting
   * affects the label, not independent calls to View::MeasureText.
   *
   * @note Platform availability:
   * - macOS: ✅ Fixed minimum and maximum paragraph line heights
   * - Windows: ⚠️ WinUI 3 baseline distance after the first line; stored only on
   *   classic Win32/GDI (which uses native font line height)
   * - Linux: ⚠️ Requires Pango 1.50 or newer. Stored only on older versions
   * - Android: ⚠️ No-op - Views are unsupported
   * - iOS: ⚠️ No-op - Views are unsupported
   * - OpenHarmony: ⚠️ Stored only
   */
  void SetLineHeight(double height);

  /**
   * @brief Gets the requested line height, or zero for automatic sizing.
   * @see SetLineHeight() for platform availability.
   */
  double GetLineHeight() const;

  /**
   * @brief Sets additional vertical spacing between lines in logical points.
   *
   * @param spacing Extra line spacing in logical points (0.0 by default).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - NSParagraphStyle lineSpacing
   * - Windows: ✅ Fully supported - WinUI 3 TextBlock.LineHeight; custom GDI layout
   *   on classic Win32/GDI
   * - Linux: ⚠️ Stored and applied when supported by Pango/GTK
   * - Android: ⚠️ Stored only - Views are unsupported
   * - iOS: ⚠️ Stored only - Views are unsupported
   * - OpenHarmony: ⚠️ Stored only
   */
  void SetLineSpacing(double spacing);

  /**
   * @brief Gets the additional line spacing in logical points.
   * @see SetLineSpacing() for platform availability.
   */
  double GetLineSpacing() const;

  /**
   * @brief Sets additional horizontal character spacing (tracking) in logical points.
   *
   * @param tracking Character spacing in logical points (0.0 by default).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - NSKernAttributeName
   * - Windows: ✅ Fully supported - WinUI 3 TextBlock.CharacterSpacing; custom GDI
   *   layout (`SetTextCharacterExtra` / `ExtTextOutW`) on classic Win32/GDI
   * - Linux: ✅ Fully supported - Pango letter-spacing attribute
   * - Android: ⚠️ Stored only - Views are unsupported
   * - iOS: ⚠️ Stored only - Views are unsupported
   * - OpenHarmony: ✅ Native ArkUI NODE_TEXT_LETTER_SPACING
   */
  void SetTracking(double tracking);

  /**
   * @brief Gets the character spacing (tracking) in logical points.
   * @see SetTracking() for platform availability.
   */
  double GetTracking() const;

  /**
   * @brief Displays rich multi-styled text composed from sequential runs.
   *
   * Replaces the label's content with the concatenation of @p runs, applying
   * each run's font, colour, decoration, and tracking attributes. Passing an
   * empty list clears the rich runs and sets empty text.
   *
   * @param runs Styled text segments in display order.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - NSAttributedString on NSTextField
   * - Windows: ✅ Fully supported - WinUI 3 TextBlock.Inlines(); custom GDI
   *   multi-run layout on classic Win32/GDI
   * - Linux: ✅ Fully supported - PangoAttrList on GtkLabel
   * - Android: ❌ Not applicable - Views are unsupported
   * - iOS: ❌ Not applicable - Views are unsupported
   * - OpenHarmony: ⚠️ Concatenated plain text via NODE_TEXT_CONTENT
   */
  void SetTextRuns(const std::vector<TextRun>& runs);

  /**
   * @brief Clears any rich text runs applied by SetTextRuns(), restoring plain
   * label text rendering.
   * @see SetTextRuns() for platform availability.
   */
  void ClearTextRuns();
};

/**
 * @class Button
 * @brief A push button. Emits ButtonClickedEvent.
 *
 * @see View for tree, geometry, layout and platform availability.
 */
class Button : public View {
 public:
  /**
   * @brief Creates a button.
   *
   * @param text Initial title.
   */
  explicit Button(const std::string& text = "");
  virtual ~Button();

  /**
   * @brief Sets the title.
   *
   * @param text The title.
   */
  void SetText(const std::string& text);

  /**
   * @brief Gets the title.
   *
   * @return The current title.
   */
  std::string GetText() const;

  /**
   * @brief Sets the font size.
   *
   * @param size Size in points; 0 restores the platform default.
   */
  void SetFontSize(double size);

  /**
   * @brief Gets the font size.
   *
   * @return The size in points; 0 while at the platform default.
   */
  double GetFontSize() const;

  /**
   * @brief Sets the font family name.
   *
   * @param family Family name (for example "Menlo" or "monospace"), or
   *        std::nullopt to restore the platform UI font.
   */
  void SetFontFamily(const std::optional<std::string>& family);

  /**
   * @brief Gets the font family name.
   *
   * @return The family set by SetFontFamily(), or std::nullopt for the default.
   */
  std::optional<std::string> GetFontFamily() const;

  /**
   * @brief Sets the numeric font weight.
   *
   * @param weight OpenType/CSS weight in 100..900 (400 regular, 700 bold);
   *        0 restores the platform default weight.
   */
  void SetFontWeight(int weight);

  /**
   * @brief Gets the numeric font weight.
   *
   * @return The weight in 100..900, or 0 while at the platform default.
   */
  int GetFontWeight() const;
};

/**
 * @class TextField
 * @brief Text entry. Emits TextFieldChangedEvent as the user types and
 * TextFieldSubmittedEvent on Enter (single-line only).
 *
 * @see View for tree, geometry, layout and platform availability.
 */
class TextField : public View {
 public:
  /**
   * @brief Creates a text field.
   *
   * @param text Initial text.
   */
  explicit TextField(const std::string& text = "");
  virtual ~TextField();

  /**
   * @brief Sets the text. Does not emit TextFieldChangedEvent.
   *
   * @param text The text.
   */
  void SetText(const std::string& text);

  /**
   * @brief Gets the text.
   *
   * @return The current text, including what the user has typed.
   */
  std::string GetText() const;

  /**
   * @brief Sets the text colour.
   *
   * @param color The colour; a zero alpha restores the platform default.
   */
  void SetTextColor(Color color);

  /**
   * @brief Gets the text colour.
   *
   * @return The colour set by SetTextColor(); transparent when at the default.
   */
  Color GetTextColor() const;

  /**
   * @brief Sets the font size.
   *
   * @param size Size in points; 0 restores the platform default.
   */
  void SetFontSize(double size);

  /**
   * @brief Gets the font size.
   *
   * @return The size in points; 0 while at the platform default.
   */
  double GetFontSize() const;

  /**
   * @brief Sets the font family name.
   *
   * @param family Family name (for example "Menlo" or "monospace"), or
   *        std::nullopt to restore the platform UI font.
   */
  void SetFontFamily(const std::optional<std::string>& family);

  /**
   * @brief Gets the font family name.
   *
   * @return The family set by SetFontFamily(), or std::nullopt for the default.
   */
  std::optional<std::string> GetFontFamily() const;

  /**
   * @brief Sets the numeric font weight.
   *
   * @param weight OpenType/CSS weight in 100..900 (400 regular, 700 bold);
   *        0 restores the platform default weight.
   */
  void SetFontWeight(int weight);

  /**
   * @brief Gets the numeric font weight.
   *
   * @return The weight in 100..900, or 0 while at the platform default.
   */
  int GetFontWeight() const;

  /**
   * @brief Sets the horizontal placement of the text.
   *
   * @param alignment Start by default.
   */
  void SetTextAlignment(TextAlignment alignment);

  /**
   * @brief Gets the horizontal placement of the text.
   *
   * @return The alignment set by SetTextAlignment().
   */
  TextAlignment GetTextAlignment() const;

  /**
   * @brief Sets the hint shown while the field is empty.
   *
   * @param placeholder The hint, or std::nullopt for none.
   */
  void SetPlaceholder(const std::optional<std::string>& placeholder);

  /**
   * @brief Gets the hint shown while the field is empty.
   *
   * @return The hint set by SetPlaceholder(), or std::nullopt.
   */
  std::optional<std::string> GetPlaceholder() const;

  /**
   * @brief Sets whether the user can change the text.
   *
   * @param is_editable false makes the field read-only but still selectable.
   */
  void SetEditable(bool is_editable);

  /**
   * @brief Checks if the user can change the text.
   *
   * @return true unless SetEditable(false) was called.
   */
  bool IsEditable() const;

  /**
   * @brief Sets password entry: the glyphs are masked.
   *
   * @param is_secure true to mask the text.
   * @note OpenHarmony ignores this call on a multi-line field; its public
   *       TextArea input types do not include password entry.
   */
  void SetSecure(bool is_secure);

  /**
   * @brief Checks if the text is masked.
   *
   * @return true after SetSecure(true).
   */
  bool IsSecure() const;

  /**
   * @brief Sets multi-line editing. Enter then inserts a newline instead of
   * emitting TextFieldSubmittedEvent.
   *
   * @param is_multiline true for a multi-line field.
   * @note OpenHarmony ignores enabling multi-line while secure input is active.
   *       Otherwise it replaces the native input node, preserving the View id,
   *       text, appearance and tree position. Native focus and selection reset.
   */
  void SetMultiline(bool is_multiline);

  /**
   * @brief Checks if the field is multi-line.
   *
   * @return true after SetMultiline(true).
   */
  bool IsMultiline() const;

  /**
   * @brief Sets whether the field draws its standard system border and bezel.
   *
   * @param is_bordered true for the standard border (the default), false for a
   *        chromeless field embedded inside custom host drawing.
   */
  void SetBordered(bool is_bordered);

  /**
   * @brief Checks if the field draws its standard system border.
   *
   * @return true unless SetBordered(false) was called.
   */
  bool IsBordered() const;

  /**
   * @brief Sets the text selection or caret position in UTF-16 code units.
   *
   * Out-of-bounds offsets are clamped to the current text length.
   *
   * @param range Start offset and selection length in UTF-16 code units.
   * @note Platform availability:
   * - macOS: ✅ Supported while the field is being edited (has an active field editor).
   * - Windows: ✅ Fully supported on Win32 and WinUI 3.
   * - Linux: ✅ Fully supported on single-line and multi-line fields.
   * - Android: ❌ Not applicable - Ignored.
   * - iOS: ❌ Not applicable - Ignored.
   * - OpenHarmony: ❌ Not implemented - Ignored.
   */
  void SetSelection(TextRange range);

  /**
   * @brief Gets the current text selection or caret range in UTF-16 code units.
   *
   * @return The selected range, or `{0, 0}` when unavailable.
   * @see SetSelection() for platform availability.
   */
  TextRange GetSelection() const;

  /**
   * @brief Checks if an input method (IME) composition is currently active.
   *
   * @return true while uncommitted IME preedit text is present, false otherwise.
   * @note Platform availability:
   * - macOS: ✅ Checks NSTextInputClient hasMarkedText on the active field editor.
   * - Windows: ✅ Checks IMM32 composition string on Win32; false on WinUI 3.
   * - Linux: ⚠️ Tracks GTK preedit state on single-line entries.
   * - Android: ❌ Always false.
   * - iOS: ❌ Always false.
   * - OpenHarmony: ❌ Always false.
   */
  bool IsComposing() const;
};

/**
 * @brief A wrapping, scrolling plain-text editor. Tab and Shift+Tab navigate
 * focus and Escape stays available to the host. Use SetAccessibilityLabel
 * for the spoken name and SetAccessibilityIdentifier for automation.
 *
 * @code
 * auto editor = std::make_shared<TextView>("Notes");
 * editor->SetSubmitMode(TextViewSubmitMode::CommandReturn);
 * editor->Focus();
 * editor->SelectAll();
 * @endcode
 *
 * @note Platform availability:
 * - macOS: ✅ NSTextView in a scrolling document.
 * - Windows: ⚠️ WinUI 3 TextBox or multiline EDIT with native line spacing.
 *   Classic EDIT uses system selection colors and lacks automation identifiers.
 * - Linux: ✅ GtkTextView with GTK 4. GTK 3 uses native line spacing.
 * - Android: ❌ No editor.
 * - iOS: ❌ No editor.
 * - OpenHarmony: ❌ No editor.
 */
class TextView : public View {
 public:
  /** @brief Creates a multiline editor with initial UTF-8 text. */
  explicit TextView(const std::string& text = "");
  ~TextView() override;
  TextView(const TextView&) = delete;
  TextView& operator=(const TextView&) = delete;
  TextView(TextView&&) = delete;
  TextView& operator=(TextView&&) = delete;

  /** @brief Replaces the document without emitting a user edit. */
  void SetText(const std::string& text);
  /** @brief Returns the UTF-8 document. */
  std::string GetText() const;
  /** @brief Sets whether typing and pasting are allowed. */
  void SetEditable(bool is_editable);
  /** @brief Returns whether typing and pasting are allowed. */
  bool IsEditable() const;
  /** @brief Sets whether read-only text can be focused and selected. */
  void SetSelectable(bool is_selectable);
  /** @brief Returns whether read-only text can be focused and selected. */
  bool IsSelectable() const;
  /** @brief Sets the font size in logical pixels, greater than zero. */
  void SetFontSize(double font_size);
  /** @brief Returns the font size in logical pixels, greater than zero. */
  double GetFontSize() const;
  /** @brief Sets the line height in logical pixels, zero for natural spacing. */
  void SetLineHeight(double line_height);
  /** @brief Returns the line height in logical pixels, zero for natural spacing. */
  double GetLineHeight() const;
  /** @brief Sets the selection background color. */
  void SetSelectionColor(Color selection_color);
  /** @brief Returns the selection background color. */
  Color GetSelectionColor() const;
  /** @brief Sets the hint, hidden during composition. */
  void SetPlaceholder(const std::optional<std::string>& placeholder);
  /** @brief Returns the hint, hidden during composition. */
  std::optional<std::string> GetPlaceholder() const;
  /** @brief Sets the hint text color. */
  void SetPlaceholderColor(Color placeholder_color);
  /** @brief Returns the hint text color. */
  Color GetPlaceholderColor() const;
  /** @brief Sets whether the hint wraps or truncates to one line. */
  void SetPlaceholderWrapped(bool is_placeholder_wrapped);
  /** @brief Returns whether the hint wraps or truncates to one line. */
  bool IsPlaceholderWrapped() const;
  /** @brief Sets which Return shortcut submits outside IME composition. */
  void SetSubmitMode(TextViewSubmitMode submit_mode);
  /** @brief Returns which Return shortcut submits outside IME composition. */
  TextViewSubmitMode GetSubmitMode() const;
  /** @brief Sets the automation identifier, independent of the accessibility label. */
  void SetAccessibilityIdentifier(const std::optional<std::string>& accessibility_identifier);
  /** @brief Returns the automation identifier, independent of the accessibility label. */
  std::optional<std::string> GetAccessibilityIdentifier() const;

  /** @brief Returns false when the input method has no marked text. */
  bool IsComposing() const;
  /** @brief Selects all text when selectable, including in read-only mode. */
  void SelectAll();
  /** @brief Returns the laid-out content height in logical pixels. */
  double GetContentHeight() const;
};

/**
 * @class ImageView
 * @brief Shows an Image, scaled to fit while keeping its aspect ratio.
 *
 * @see View for tree, geometry, layout and platform availability.
 */
class ImageView : public View {
 public:
  /**
   * @brief Creates an empty image view.
   */
  ImageView();
  virtual ~ImageView();

  /**
   * @brief Sets the image to show.
   *
   * @param image The image, or nullptr to show nothing.
   */
  void SetImage(std::shared_ptr<Image> image);

  /**
   * @brief Gets the image shown.
   *
   * @return The image set by SetImage(), or nullptr.
   */
  std::shared_ptr<Image> GetImage() const;
};

}  // namespace nativeapi
