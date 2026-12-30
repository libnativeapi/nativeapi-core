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
   * @brief Sets the stroke colour and width and requests a redraw.
   *
   * Non-positive widths clear the stroke.
   *
   * @param color Stroke RGBA colour.
   * @param width Stroke width in logical points.
   */
  void SetStroke(const Color& color, double width);

  /**
   * @brief Clears the active stroke and requests a redraw.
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
   * @brief Clears the path, fill, gradient, and stroke and requests a redraw.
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

  std::unique_ptr<State> state_;
};

}  // namespace nativeapi
