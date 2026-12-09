#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "view.h"

namespace nativeapi {

/**
 * @brief Emitted when a ScrollView's scroll offset changes through scrolling.
 *
 * Only observed natively while at least one listener or scrolled handler is
 * attached, ensuring zero per-frame cross-layer overhead when unobserved.
 */
class ScrollViewScrolledEvent : public ViewEvent {
 public:
  ScrollViewScrolledEvent(ViewId view_id, double offset_x, double offset_y)
      : ViewEvent(view_id), offset_x_(offset_x), offset_y_(offset_y) {}

  /** @brief Gets the horizontal scroll offset in logical points. */
  double GetOffsetX() const { return offset_x_; }

  /** @brief Gets the vertical scroll offset in logical points. */
  double GetOffsetY() const { return offset_y_; }

  std::string GetTypeName() const override { return "ScrollViewScrolledEvent"; }

 private:
  double offset_x_;
  double offset_y_;
};

/**
 * @class ScrollView
 * @brief Scrollable viewport hosting an explicitly sized content canvas.
 *
 * Add scrolled child views to GetContentView() and set the total scrollable
 * extent via SetContentSize(). Non-scrolling axes never expand the parent
 * container. Scroll change notifications are attached lazily only while a
 * listener or SetScrolledHandler() callback is installed.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - AppKit NSScrollView with flipped document view
 * - Windows: ✅ Fully supported - WinUI 3 ScrollViewer + Canvas, or Win32 scroll container
 * - Linux: ✅ Fully supported - GTK GtkScrolledWindow (GTK_POLICY_EXTERNAL on disabled axis,
 *   propagate_natural_width/height disabled) + GtkFixed content canvas
 * - Android: ❌ Not applicable - Stores state only
 * - iOS: ❌ Not applicable - Stores state only
 * - OpenHarmony: ❌ Not supported - Stores state only
 */
class ScrollView : public View {
 public:
  /** @brief Creates a vertically scrollable ScrollView with default indicators. */
  ScrollView();
  virtual ~ScrollView();

  /**
   * @brief Gets the internal content canvas view that hosts scrolled children.
   *
   * Its frame is managed by SetContentSize(). Add child views to this canvas
   * rather than directly to the ScrollView viewport.
   *
   * @return The owned content canvas view.
   */
  std::shared_ptr<View> GetContentView() const;

  /**
   * @brief Sets the logical size of the internal scrollable content canvas.
   * @param size Content width and height in logical points (clamped >= 0).
   */
  void SetContentSize(Size size);

  /**
   * @brief Gets the logical size of the internal scrollable content canvas.
   * @return Content size in logical points.
   */
  Size GetContentSize() const;

  /**
   * @brief Enables or disables horizontal and vertical scrolling independently.
   * @param horizontal true to allow horizontal scrolling.
   * @param vertical true to allow vertical scrolling.
   */
  void SetScrollAxes(bool horizontal, bool vertical);

  /**
   * @brief Checks if horizontal scrolling is enabled.
   * @return true if horizontal scrolling is enabled.
   */
  bool IsHorizontalScrollEnabled() const;

  /**
   * @brief Checks if vertical scrolling is enabled.
   * @return true if vertical scrolling is enabled.
   */
  bool IsVerticalScrollEnabled() const;

  /**
   * @brief Sets whether scrollbars / scroll indicators are visible.
   * @param show true to show indicators on enabled axes, false to hide them.
   */
  void SetShowsScrollIndicators(bool show);

  /**
   * @brief Gets whether scroll indicators are configured to be shown.
   * @return true if indicators are shown.
   */
  bool GetShowsScrollIndicators() const;

  /**
   * @brief Programmatically scrolls to a logical offset from top-left.
   * @param offset Desired scroll offset in logical points (clamped to scrollable bounds).
   * @param animated true to animate the scroll transition where supported.
   */
  void SetScrollOffset(Point offset, bool animated = false);

  /**
   * @brief Gets the current scroll offset from the content canvas top-left.
   * @return Current scroll offset in logical points.
   */
  Point GetScrollOffset() const;

  /**
   * @brief Sets a callback invoked when the scroll offset changes.
   *
   * Passing std::nullopt (when no ScrollViewScrolledEvent listeners are
   * registered) detaches the native scroll observer for zero per-frame overhead.
   *
   * @param handler Callback receiving (offset_x, offset_y), or std::nullopt to clear.
   */
  void SetScrolledHandler(std::optional<std::function<void(double, double)>> handler);

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  struct ScrollState;
  std::unique_ptr<ScrollState> scroll_state_;
};

}  // namespace nativeapi
