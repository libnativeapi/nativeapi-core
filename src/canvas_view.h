#pragma once

#include <memory>
#include <vector>

#include "foundation/color.h"
#include "foundation/geometry.h"
#include "view.h"

namespace nativeapi {

/**
 * @brief One vector path command consumed by CanvasView::SetPath().
 *
 * Operation codes (`op`):
 * - `0`: MoveTo `(x1, y1)`
 * - `1`: LineTo `(x1, y1)`
 * - `2`: CubicTo control `(x1, y1)`, control `(x2, y2)`, end `(x3, y3)`
 * - `3`: ClosePath (coordinates ignored)
 *
 * All coordinates are logical points relative to the CanvasView's top-left
 * corner (x increasing right, y increasing down).
 */
struct PathCommand {
  /** Path operation code (`0`=Move, `1`=Line, `2`=Cubic, `3`=Close). */
  int op = 0;
  /** First x coordinate in logical points (target x for Move/Line, control 1 x for Cubic). */
  double x1 = 0.0;
  /** First y coordinate in logical points (target y for Move/Line, control 1 y for Cubic). */
  double y1 = 0.0;
  /** Second control point x coordinate for Cubic commands, in logical points. */
  double x2 = 0.0;
  /** Second control point y coordinate for Cubic commands, in logical points. */
  double y2 = 0.0;
  /** End point x coordinate for Cubic commands, in logical points. */
  double x3 = 0.0;
  /** End point y coordinate for Cubic commands, in logical points. */
  double y3 = 0.0;
};

/**
 * @brief One colour stop along a CanvasView gradient.
 */
struct GradientStop {
  /** RGBA colour at this stop. */
  Color color{0, 0, 0, 0};
  /** Normalized stop position clamped to the range `[0.0, 1.0]`. */
  double location = 0.0;
};

/**
 * @brief Cap style applied to open endpoints of a stroked path and dash segments.
 */
enum class StrokeLineCap {
  /** Ends each stroke flush at the path endpoint without extension. The default. */
  Butt,
  /** Extends each stroke endpoint with a semicircle of radius `width / 2`. */
  Round,
  /** Extends each stroke endpoint with a half-square of length `width / 2`. */
  Square
};

/**
 * @brief Join style applied where two consecutive stroked path segments meet.
 */
enum class StrokeLineJoin {
  /**
   * Extends the outer edges until they meet at a sharp point, falling back to a
   * bevel (or miter-limit clamp on WinUI 3) when the miter ratio exceeds
   * `miter_limit`. The default.
   */
  Miter,
  /** Joins segments with a circular arc of radius `width / 2`. */
  Round,
  /** Joins segments with a flat beveled corner. */
  Bevel
};

/**
 * @brief One alternating dash or gap length in a CanvasView stroke dash pattern.
 *
 * Even-indexed entries define painted dash lengths and odd-indexed entries
 * define unpainted gap lengths, both in logical points. Odd-length valid
 * sequences are duplicated once internally so the repeating cycle alternates
 * cleanly.
 */
struct StrokeDash {
  /** Length of this dash or gap segment in logical points (`>= 0`). */
  double length = 0.0;
};

/**
 * @brief Stroke geometry and styling parameters consumed by CanvasView::SetStrokeStyle().
 *
 * Units:
 * - `width`, `dash_phase`, and every `StrokeDash::length` are in logical points
 *   (pt on macOS, DIPs at 96 DPI on Windows, logical pixels on Linux), matching
 *   CanvasView::SetPath() coordinates.
 * - `miter_limit` is the dimensionless ratio `miter_length / width`
 *   (equivalently `1 / sin(theta / 2)` for interior join angle `theta`).
 *
 * Normalization and edge-case semantics:
 * - `width`: non-finite (`NaN`, `±Inf`) or `<= 0.0` clears the active stroke
 *   (same as `CanvasView::ClearStroke()`).
 * - `line_cap` / `line_join`: unrecognized values fall back to
 *   `StrokeLineCap::Butt` / `StrokeLineJoin::Miter`.
 * - `miter_limit`: non-finite values fall back to `10.0`; finite values `< 1.0`
 *   are clamped to `1.0`. When a miter join exceeds `miter_limit`, CoreGraphics,
 *   Cairo, and Win32 GDI+ (`LineJoinMiterClipped`) fall back to a bevel join;
 *   WinUI 3 XAML `Shapes::Path` applies `PenLineJoin::Miter` with
 *   `StrokeMiterLimit` (Direct2D miter clamping).
 * - `dashes` (passed to `SetStrokeStyle()`): an empty sequence produces a solid
 *   stroke. Any sequence containing a negative or non-finite length, or whose
 *   total repeating cycle length is non-finite or `< 0.05` logical points
 *   (including all-zero sequences), falls back to a solid stroke to prevent
 *   backend errors or infinite drawing. Zero-length dashes paired with a
 *   positive gap (for example `{0.0, 8.0}` with `StrokeLineCap::Round`) are
 *   preserved. Odd-length valid sequences are duplicated once to form an even
 *   repeating cycle.
 * - `dash_phase`: non-finite values are treated as `0.0`. When a dash pattern
 *   is active, `dash_phase` is normalized modulo the full repeating cycle
 *   length into `[0.0, cycle_length)`. For solid strokes, `dash_phase` is
 *   normalized to `0.0`.
 */
struct CanvasStrokeStyle {
  /** Stroke width in logical points; values `<= 0.0` or non-finite clear the stroke. */
  double width = 0.0;
  /** Cap style for open path endpoints and dash segments. */
  StrokeLineCap line_cap = StrokeLineCap::Butt;
  /** Join style for corners between connected path segments. */
  StrokeLineJoin line_join = StrokeLineJoin::Miter;
  /** Maximum miter-to-width ratio before beveling/clamping (`>= 1.0`, default `10.0`). */
  double miter_limit = 10.0;
  /** Starting offset into the dash pattern in logical points (default `0.0`). */
  double dash_phase = 0.0;
};

/**
 * @brief A vector path and gradient drawing surface subclassing View.
 *
 * CanvasView draws an optional path filled with a solid colour or a linear,
 * radial, or angular gradient, and optionally stroked with a solid colour.
 * When no path commands are set, fill and gradient operations cover the full
 * bounds of the view.
 *
 * All coordinates and widths are in logical points with a top-left origin
 * (x increasing right, y increasing down). Every method must be called on the
 * main thread.
 *
 * Inherited View appearance and boundary properties apply as follows:
 * - SetBackgroundColor(), SetBorder(), and SetCornerRadius() round the canvas
 *   background and inset border using the clamped corner radius
 *   `min(radius, min(width, height) / 2)`.
 * - SetClipToBounds(true) clips drawn vector fills, gradients, and strokes to
 *   the effective rounded or rectangular bounds while keeping the border outer
 *   edge visible. On macOS, classic Win32, and Linux, the canvas backing
 *   surface itself is inherently bounded by the CanvasView's own frame rect;
 *   when hosted inside a parent View, parent SetClipToBounds() controls
 *   whether an overflowing CanvasView is clipped to the parent's bounds.
 * - SetOpacity() composites the entire CanvasView once without double-applying
 *   alpha to fills, gradients, or strokes.
 * - SetTransform() scales then rotates the CanvasView around its centre after
 *   local clipping on backends that support view transforms.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - CoreGraphics (`CGContext`) path, stroke, and
 *   linear/radial/angular gradients; CoreAnimation cornerRadius/masksToBounds/
 *   transform/alphaValue.
 * - Windows: ✅ WinUI 3: XAML Path / WriteableBitmap with Grid background,
 *   cornerRadius, top border overlay, Composition rounded clip, RenderTransform,
 *   and Opacity. Classic Win32: GDI+ vector rendering with rounded background,
 *   border, rounded path clipping, and single-pass group opacity (no 2D
 *   transform on Win32 child HWNDs).
 * - Linux: ✅ Fully supported - Cairo rendering on `GtkDrawingArea` (GTK 4 and
 *   GTK 3) with rounded background/border/clip and single-pass widget opacity;
 *   GTK 4 also applies CSS transform.
 * - Android: ❌ Not applicable - State is recorded; no native drawing surface is created.
 * - iOS: ❌ Not applicable - State is recorded; no native drawing surface is created.
 * - OpenHarmony: ⚠️ Recorded state on an ArkUI container node; custom drawing is not rendered natively.
 */
class CanvasView : public View {
 public:
  /**
   * @brief Checks if this platform supports explicitly controlling CanvasView
   *        path fill and stroke anti-aliasing.
   *
   * @return true on platforms with a native CanvasView rendering backend that
   *         supports toggling anti-aliasing on and off (macOS, Windows Win32
   *         and WinUI 3, Linux); false on platforms without native CanvasView
   *         drawing (Android, iOS, OpenHarmony).
   *
   * @see SetAntialiased() for per-platform rendering details.
   */
  static bool IsAntialiasingControlSupported();

  /**
   * @brief Creates an empty CanvasView.
   */
  CanvasView();

  /**
   * @brief Destroys the CanvasView and detaches its native drawing callbacks.
   */
  ~CanvasView() override;

  CanvasView(const CanvasView&) = delete;
  CanvasView& operator=(const CanvasView&) = delete;
  CanvasView(CanvasView&&) = delete;
  CanvasView& operator=(CanvasView&&) = delete;

  /**
   * @brief Replaces the vector path geometry and requests a redraw.
   *
   * Passing an empty list clears the explicit path so fills cover the view's
   * bounding rectangle.
   *
   * @param commands Sequence of PathCommand entries in local logical points.
   * @param even_odd True to use the even-odd fill rule; false for non-zero winding.
   */
  void SetPath(const std::vector<PathCommand>& commands, bool even_odd = false);

  /**
   * @brief Sets a solid fill colour, replacing any active gradient, and requests a redraw.
   *
   * @param color Solid RGBA fill colour.
   */
  void SetFillColor(const Color& color);

  /**
   * @brief Clears any active solid fill or gradient and requests a redraw.
   */
  void ClearFill();

  /**
   * @brief Sets a solid stroke with default style parameters and requests a redraw.
   *
   * Equivalent to calling SetStrokeStyle() with `StrokeLineCap::Butt`,
   * `StrokeLineJoin::Miter`, `miter_limit = 10.0`, no dash pattern, and
   * `dash_phase = 0.0`, resetting any previously configured stroke style or
   * dashes. Non-positive or non-finite widths clear the stroke.
   *
   * @param color Stroke RGBA colour.
   * @param width Stroke width in logical points.
   */
  void SetStroke(const Color& color, double width);

  /**
   * @brief Sets the stroke colour, cap/join/miter style, and optional dash pattern,
   *        and requests a redraw.
   *
   * All lengths (`style.width`, `style.dash_phase`, and `StrokeDash::length`)
   * are in logical points. Non-positive or non-finite `style.width` clears the
   * active stroke (equivalent to ClearStroke()). See CanvasStrokeStyle for full
   * normalization rules for empty, zero, negative, non-finite, and micro-cycle
   * dash sequences as well as miter limit handling.
   *
   * @param color Stroke RGBA colour.
   * @param style Stroke width, line cap, line join, miter limit, and dash phase.
   * @param dashes Alternating dash and gap lengths in logical points; empty for a solid stroke.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - CoreGraphics (`CGContext`) native line cap, join, miter limit, and dash pattern.
   * - Windows: ✅ Fully supported - Classic Win32 uses GDI+ `Pen` (`LineJoinMiterClipped` for bevel fallback; note GDI+ has no `DashCapSquare`, so interior dash ends use flat caps when `StrokeLineCap::Square` is combined with dashes while open path endpoints stay square, and zero-length dash entries use a 1e-4 width epsilon). WinUI 3 uses XAML `Shapes::Path` (`StrokeStartLineCap`, `StrokeEndLineCap`, `StrokeDashCap`, `StrokeLineJoin`, `StrokeMiterLimit`, `StrokeDashArray`, and `StrokeDashOffset` converted to thickness multiples; `PenLineJoin::Miter` uses Direct2D miter limit clamping).
   * - Linux: ✅ Fully supported - Cairo (`cairo_t`) native line cap, join, miter limit, and dash pattern (GTK 4 and GTK 3).
   * - Android: ❌ Not applicable - Normalized stroke state is recorded; no native drawing surface is created.
   * - iOS: ❌ Not applicable - Normalized stroke state is recorded; no native drawing surface is created.
   * - OpenHarmony: ⚠️ Normalized stroke state is recorded on an ArkUI container node; custom drawing is not rendered natively.
   */
  void SetStrokeStyle(const Color& color,
                      const CanvasStrokeStyle& style,
                      const std::vector<StrokeDash>& dashes = {});

  /**
   * @brief Gets the normalized stroke geometry and style parameters.
   *
   * Returns default style values with `width == 0.0` when no stroke is active.
   *
   * @return Normalized CanvasStrokeStyle.
   * @see SetStrokeStyle() for platform availability and normalization rules.
   */
  CanvasStrokeStyle GetStrokeStyle() const;

  /**
   * @brief Gets the active stroke RGBA colour (transparent black when no stroke is active).
   *
   * @return Current stroke colour.
   */
  Color GetStrokeColor() const;

  /**
   * @brief Checks if an active stroke is currently configured.
   *
   * @return True when a positive-width stroke is active; false after ClearStroke() or ClearDrawing().
   */
  bool HasStroke() const;

  /**
   * @brief Gets the number of entries in the normalized repeating dash pattern.
   *
   * Returns `0` for solid strokes (including empty or invalid dash sequences)
   * and when no stroke is active. Valid odd-length sequences are doubled to an
   * even count.
   *
   * @return Number of normalized dash and gap entries.
   */
  size_t GetStrokeDashCount() const;

  /**
   * @brief Gets one length from the normalized repeating dash pattern in logical points.
   *
   * @param index Zero-based index into the normalized dash sequence.
   * @return Length in logical points, or `0.0` when `index` is out of range.
   */
  double GetStrokeDashAt(size_t index) const;

  /**
   * @brief Clears the active stroke, resets stroke style and dashes to defaults,
   *        and requests a redraw.
   */
  void ClearStroke();

  /**
   * @brief Sets a linear gradient fill, replacing any active fill, and requests a redraw.
   *
   * @param start Gradient start point in local logical points.
   * @param end Gradient end point in local logical points.
   * @param stops Ordered colour stops (locations clamped to `[0.0, 1.0]` and sorted).
   */
  void SetLinearGradient(Point start, Point end, const std::vector<GradientStop>& stops);

  /**
   * @brief Sets a radial gradient fill, replacing any active fill, and requests a redraw.
   *
   * @param center Gradient center point in local logical points.
   * @param start_radius Inner radius in logical points (clamped to `>= 0`).
   * @param end_radius Outer radius in logical points (clamped to `>= 0`).
   * @param stops Ordered colour stops (locations clamped to `[0.0, 1.0]` and sorted).
   */
  void SetRadialGradient(Point center,
                         double start_radius,
                         double end_radius,
                         const std::vector<GradientStop>& stops);

  /**
   * @brief Sets an angular (conic) gradient fill, replacing any active fill, and requests a redraw.
   *
   * Angles are measured in degrees clockwise from the positive x-axis (`+x`).
   *
   * @param center Gradient center point in local logical points.
   * @param start_angle_degrees Starting angle in degrees.
   * @param end_angle_degrees Ending angle in degrees.
   * @param stops Ordered colour stops (locations clamped to `[0.0, 1.0]` and sorted).
   */
  void SetAngularGradient(Point center,
                          double start_angle_degrees,
                          double end_angle_degrees,
                          const std::vector<GradientStop>& stops);

  /**
   * @brief Sets whether path fill, gradient clip, and stroke edges are
   *        anti-aliased, and requests a redraw.
   *
   * Anti-aliasing is enabled by default (`true`) so existing callers retain
   * smooth edge rendering. Toggling this option never alters, rounds, or
   * snaps the path coordinates passed to SetPath(); it controls only whether
   * the rendering backend applies edge anti-aliasing during rasterization.
   *
   * The setting applies to all vector drawing operations on this CanvasView:
   * solid fills (SetFillColor()), linear/radial/angular gradient fills clipped
   * to the path, and strokes (SetStroke()), for both straight segments and
   * cubic Bézier curves as well as the default full-bounds fill when no path
   * is set. It persists across path/fill/stroke updates, redraws, and
   * ClearDrawing() until changed again.
   *
   * When the active backend or platform cannot control or disable
   * anti-aliasing (or the native canvas surface is unavailable), this method
   * returns `false` and leaves IsAntialiased() unchanged (`true`).
   *
   * @param is_antialiased true to enable edge anti-aliasing (default); false
   *        to rasterize path fill and stroke edges without anti-aliasing
   *        (binary edge coverage, no extra edge blending).
   * @return true if the setting was applied (including when the requested
   *         value matches the current state on a supported backend); false if
   *         anti-aliasing control is unsupported on this platform/backend or
   *         the native canvas is unavailable.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - CoreGraphics `CGContextSetShouldAntialias`
   *   applied to path fills, gradient clips, and strokes.
   * - Windows: ✅ Fully supported - Classic Win32 uses GDI+
   *   `SmoothingModeAntiAlias` / `SmoothingModeNone` (with
   *   `PixelOffsetModeHighQuality`); WinUI 3 uses XAML `Shapes::Path` when
   *   enabled and a `RasterizationScale`-matched aliased `WriteableBitmap`
   *   rasterization path when disabled.
   * - Linux: ✅ Fully supported - Cairo `CAIRO_ANTIALIAS_DEFAULT` /
   *   `CAIRO_ANTIALIAS_NONE` on `GtkDrawingArea` (GTK 4 and GTK 3).
   * - Android: ❌ Not applicable - Always returns false; IsAntialiased()
   *   remains true.
   * - iOS: ❌ Not applicable - Always returns false; IsAntialiased() remains
   *   true.
   * - OpenHarmony: ❌ Not applicable - Always returns false; IsAntialiased()
   *   remains true.
   */
  bool SetAntialiased(bool is_antialiased);

  /**
   * @brief Checks if edge anti-aliasing is enabled for path fills and strokes.
   *
   * @return true when anti-aliasing is enabled (the default, and always true
   *         when disabling anti-aliasing is unsupported); false after a
   *         successful SetAntialiased(false).
   *
   * @see SetAntialiased() for scope and platform availability.
   */
  bool IsAntialiased() const;

  /**
   * @brief Clears the path, fill, gradient, and stroke and requests a redraw.
   *
   * The anti-aliasing preference configured via SetAntialiased() is preserved.
   */
  void ClearDrawing();

 private:
  struct State {
    static constexpr int kFillNone = 0;
    static constexpr int kFillSolid = 1;
    static constexpr int kFillLinear = 2;
    static constexpr int kFillRadial = 3;
    static constexpr int kFillAngular = 4;

    std::vector<PathCommand> commands;
    bool even_odd = false;

    int fill_kind = kFillNone;
    Color fill_color{0, 0, 0, 0};

    Point gradient_start{0.0, 0.0};
    Point gradient_end{0.0, 0.0};
    Point gradient_center{0.0, 0.0};
    double gradient_start_radius = 0.0;
    double gradient_end_radius = 0.0;
    double gradient_start_angle = 0.0;
    double gradient_end_angle = 360.0;
    std::vector<GradientStop> gradient_stops;

    bool has_stroke = false;
    Color stroke_color{0, 0, 0, 0};
    double stroke_width = 0.0;
    StrokeLineCap stroke_line_cap = StrokeLineCap::Butt;
    StrokeLineJoin stroke_line_join = StrokeLineJoin::Miter;
    double stroke_miter_limit = 10.0;
    double stroke_dash_phase = 0.0;
    std::vector<double> stroke_dashes;

    bool antialiased = true;

    void* platform_data = nullptr;
  };

  static constexpr size_t kGradientLutSize = 512;
  static Color SampleGradientColor(const std::vector<GradientStop>& stops, double t);
  static void BuildPremultipliedGradientLut(const std::vector<GradientStop>& stops,
                                            double opacity,
                                            bool bgra_order,
                                            uint32_t* out_lut);
  static double AngularFraction(double dx, double dy, double start_deg, double end_deg);
  static double RadialFraction(double dx, double dy, double start_radius, double end_radius);

  static View::NativeControl CreateNativeCanvas();
  void AttachNativeCanvas();
  void DetachNativeCanvas();
  void InvalidateNativeCanvas();
  bool IsNativeAntialiasingControlSupported() const;

  std::unique_ptr<State> state_;
};

}  // namespace nativeapi
