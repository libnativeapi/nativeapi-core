#pragma once
#include <memory>
#include "foundation/geometry.h"
#include "placement.h"

namespace nativeapi {

// Forward declaration
class Window;

/**
 * @brief Result of computing an anchored popup's screen layout.
 *
 * Holds the final clamped popup rectangle, the effective placement after
 * primary-axis flip evaluation, and the projected arrow offset along the
 * popup edge facing the anchor.
 */
struct PopupLayoutResult {
  /** Final popup bounds in screen logical points. */
  Rectangle bounds{0.0, 0.0, 0.0, 0.0};

  /** Effective placement after flip evaluation. */
  Placement resolved_edge = Placement::Top;

  /** Logical offset of the arrow along the anchor axis from popup origin. */
  double arrow_offset = 0.0;

  /** True when the primary axis flipped to the opposite edge. */
  bool flipped = false;
};

/**
 * @brief Strategy for determining where to position UI elements.
 *
 * PositioningStrategy defines how to calculate the position for UI elements
 * such as menus, tooltips, or popovers. It supports various positioning modes:
 * - Absolute: Fixed screen coordinates
 * - CursorPosition: Current mouse cursor position
 * - Relative: Position relative to a rectangle
 *
 * @example
 * ```cpp
 * // Position menu at absolute screen coordinates
 * menu->Open(PositioningStrategy::Absolute({100, 200}));
 *
 * // Position menu at current mouse location
 * menu->Open(PositioningStrategy::CursorPosition());
 *
 * // Position menu relative to a rectangle with offset
 * Rectangle buttonRect = button->GetBounds();
 * menu->Open(PositioningStrategy::Relative(buttonRect, {0, 10}));
 * ```
 */
class PositioningStrategy {
 public:
  /**
   * @brief Type of positioning strategy.
   */
  enum class Type {
    /**
     * Position at fixed screen coordinates.
     */
    Absolute,

    /**
     * Position at current mouse cursor location.
     */
    CursorPosition,

    /**
     * Position relative to a rectangle.
     */
    Relative
  };

  /**
   * @brief Create a strategy for absolute positioning at fixed coordinates.
   *
   * @param point Point in screen coordinates
   * @return PositioningStrategy configured for absolute positioning
   *
   * @example
   * ```cpp
   * auto strategy = PositioningStrategy::Absolute({100, 200});
   * menu->Open(strategy, Placement::Bottom);
   * ```
   */
  static PositioningStrategy Absolute(const Point& point);

  /**
   * @brief Create a strategy for positioning at current mouse location.
   *
   * @return PositioningStrategy configured to use mouse cursor position
   *
   * @example
   * ```cpp
   * auto strategy = PositioningStrategy::CursorPosition();
   * contextMenu->Open(strategy, Placement::BottomStart);
   * ```
   */
  static PositioningStrategy CursorPosition();

  /**
   * @brief Create a strategy for positioning relative to a rectangle.
   *
   * @param rect Rectangle in screen coordinates to position relative to
   * @param offset Optional offset point to apply to the position (default: {0, 0})
   * @return PositioningStrategy configured for rectangle-relative positioning
   *
   * @example
   * ```cpp
   * Rectangle buttonRect = button->GetBounds();
   * // Position at bottom of button (no offset)
   * auto strategy = PositioningStrategy::Relative(buttonRect, {0, 0});
   * menu->Open(strategy);
   *
   * // Position at bottom of button with 10px vertical offset
   * auto strategy2 = PositioningStrategy::Relative(buttonRect, {0, 10});
   * menu->Open(strategy2);
   * ```
   */
  static PositioningStrategy Relative(const Rectangle& rect, const Point& offset = {0, 0});

  /**
   * @brief Create a strategy for positioning relative to a window.
   *
   * @param window Window to position relative to
   * @param offset Optional offset point to apply to the position (default: {0, 0})
   * @return PositioningStrategy configured for window-relative positioning
   *
   * This method retains the shared window and obtains its content bounds
   * dynamically when GetRelativeRectangle() is called. Copies retain the same
   * wrapper. Explicit native window closure still invalidates the bounds.
   * A nullptr window produces an empty relative rectangle and no window reference.
   *
   * @example
   * ```cpp
   * auto window = std::make_shared<Window>();
   * // Position menu at bottom of window (no offset)
   * auto strategy = PositioningStrategy::Relative(window, {0, 0});
   * menu->Open(strategy);
   *
   * // Position menu at bottom of window with 10px vertical offset
   * auto strategy2 = PositioningStrategy::Relative(window, {0, 10});
   * menu->Open(strategy2);
   * ```
   */
  static PositioningStrategy Relative(std::shared_ptr<Window> window, Point offset = {0, 0});

  /**
   * @brief Computes screen bounds, resolved edge, and arrow offset for an anchored popup.
   *
   * Places a popup relative to @p anchor_screen_rect along @p preferred_placement
   * separated by @p gap, flips the primary axis (preserving cross-axis alignment)
   * when the preferred side overflows the safe work area and the opposite side
   * fits or offers strictly more space, clamps the result on both axes within
   * @p work_area inset by @p margin, and projects the anchor center onto the
   * popup's anchor-facing edge for @c arrow_offset.
   *
   * All coordinates and sizes are in virtual desktop logical points with a
   * top-left origin (x increasing right, y increasing down) and may be negative
   * on secondary displays positioned left of or above the primary display.
   * When the popup exceeds the inset work area on an axis, it is anchored to
   * that axis's safe origin while preserving its requested width or height.
   *
   * @param anchor_screen_rect Anchor bounds in screen logical points.
   * @param popup_size Desired popup dimensions in logical points.
   * @param preferred_placement Preferred primary edge and cross-axis alignment.
   * @param work_area Target display work area in screen logical points.
   * @param margin Minimum inset kept from every edge of @p work_area, in logical points.
   * @param gap Separation between the anchor edge and the popup edge, in logical points.
   * @return Resolved popup layout including clamped bounds, effective placement,
   *         clamped arrow offset along the anchor edge, and whether a flip occurred.
   *
   * @code
   * Rectangle anchor{400.0, 720.0, 80.0, 28.0};
   * Size popup{240.0, 160.0};
   * Rectangle work_area{0.0, 0.0, 1440.0, 900.0};
   * PopupLayoutResult layout = PositioningStrategy::ComputeAnchoredPopupLayout(
   *     anchor, popup, Placement::BottomStart, work_area);
   * @endcode
   */
  static PopupLayoutResult ComputeAnchoredPopupLayout(
      const Rectangle& anchor_screen_rect,
      const Size& popup_size,
      Placement preferred_placement,
      const Rectangle& work_area,
      double margin = 4.0,
      double gap = 6.0);

  /**
   * @brief Get the type of this positioning strategy.
   *
   * @return The Type enum value indicating the strategy type
   */
  Type GetType() const { return type_; }

  /**
   * @brief Get the absolute position (for Absolute type).
   *
   * @return Point containing x,y coordinates
   * @note Only valid when GetType() == Type::Absolute
   */
  Point GetAbsolutePosition() const { return absolute_position_; }

  /**
   * @brief Get the relative rectangle (for Relative type).
   *
   * @return Rectangle in screen coordinates
   * @note Only valid when GetType() == Type::Relative
   * @note If the strategy was created with a Window, this will return the
   *       window's current bounds (obtained dynamically).
   */
  Rectangle GetRelativeRectangle() const;

  /**
   * @brief Get the relative offset point (for Relative type).
   *
   * @return Point containing x,y relative offset
   * @note Only valid when GetType() == Type::Relative
   */
  Point GetRelativeOffset() const { return relative_offset_; }

  /**
   * @brief Get the relative window (for Relative type created with Window).
   *
   * @return Shared window wrapper, or nullptr if not set
   * @note Only valid when GetType() == Type::Relative and strategy was created with a Window
   */
  std::shared_ptr<Window> GetRelativeWindow() const { return relative_window_; }

 private:
  /**
   * @brief Private constructor - use static factory methods instead.
   */
  PositioningStrategy(Type type);

  Type type_;
  Point absolute_position_;
  Rectangle relative_rect_;
  Point relative_offset_;
  std::shared_ptr<Window> relative_window_;
};

}  // namespace nativeapi
