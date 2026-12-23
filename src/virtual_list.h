#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "view.h"

namespace nativeapi {

/**
 * @brief Event emitted when a VirtualList requests binding a row to a slot.
 *
 * Listeners should populate or update the content view for `GetSlotId()` to
 * display `GetRowIndex()`, and attach it via `VirtualList::SetSlotContentView()`
 * if not yet attached.
 */
class VirtualListBindSlotEvent : public ViewEvent {
 public:
  VirtualListBindSlotEvent(ViewId view_id, int64_t slot_id, int row_index)
      : ViewEvent(view_id), slot_id_(slot_id), row_index_(row_index) {}

  /** Unique identifier of the recycled or newly created slot. */
  int64_t GetSlotId() const { return slot_id_; }

  /** Zero-based item index to bind into the slot. */
  int GetRowIndex() const { return row_index_; }

  std::string GetTypeName() const override { return "VirtualListBindSlotEvent"; }

 private:
  int64_t slot_id_;
  int row_index_;
};

/**
 * @brief Event emitted when a VirtualList detaches a slot from its current row
 *        and returns it to the reuse pool.
 */
class VirtualListRecycleSlotEvent : public ViewEvent {
 public:
  VirtualListRecycleSlotEvent(ViewId view_id, int64_t slot_id)
      : ViewEvent(view_id), slot_id_(slot_id) {}

  /** Unique identifier of the slot being recycled. */
  int64_t GetSlotId() const { return slot_id_; }

  std::string GetTypeName() const override { return "VirtualListRecycleSlotEvent"; }

 private:
  int64_t slot_id_;
};

/**
 * @brief Event emitted when a VirtualList permanently destroys a slot.
 */
class VirtualListTeardownSlotEvent : public ViewEvent {
 public:
  VirtualListTeardownSlotEvent(ViewId view_id, int64_t slot_id)
      : ViewEvent(view_id), slot_id_(slot_id) {}

  /** Unique identifier of the slot being torn down. */
  int64_t GetSlotId() const { return slot_id_; }

  std::string GetTypeName() const override { return "VirtualListTeardownSlotEvent"; }

 private:
  int64_t slot_id_;
};

/**
 * @brief Event emitted when a VirtualList's scroll offset changes.
 */
class VirtualListScrolledEvent : public ViewEvent {
 public:
  VirtualListScrolledEvent(ViewId view_id, double offset_x, double offset_y)
      : ViewEvent(view_id), offset_x_(offset_x), offset_y_(offset_y) {}

  /** @brief Gets the horizontal scroll offset in logical points. */
  double GetOffsetX() const { return offset_x_; }

  /** @brief Gets the vertical scroll offset in logical points. */
  double GetOffsetY() const { return offset_y_; }

  std::string GetTypeName() const override { return "VirtualListScrolledEvent"; }

 private:
  double offset_x_;
  double offset_y_;
};

/**
 * @brief A pull-based, viewport-virtualized scrolling list subclassing View.
 *
 * VirtualList maintains only `O(viewport)` live slots regardless of total item
 * count. As the viewport scrolls or resizes, it recycles off-screen slots and
 * notifies the host to bind visible row indices through both C++ `ViewEvent`
 * subclasses (`VirtualListBindSlotEvent`, `VirtualListRecycleSlotEvent`,
 * `VirtualListTeardownSlotEvent`) and cross-language handler callbacks
 * (`SetBindSlotHandler`, `SetRecycleSlotHandler`, `SetTeardownSlotHandler`).
 *
 * Every method must be called on the main thread.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - `NSScrollView` viewport manager with recycled slot subviews.
 * - Windows: ✅ Fully supported - Win32 scrollable viewport (and WinUI 3 `ItemsRepeater` when `NATIVEAPI_ENABLE_WINUI3` is enabled).
 * - Linux: ✅ Fully supported - GTK 4 `GtkListView` with `GtkSignalListItemFactory` (GTK 3 scrollable viewport fallback).
 * - Android: ❌ Not applicable - State is recorded; no native virtualized container is created.
 * - iOS: ❌ Not applicable - State is recorded; no native virtualized container is created.
 * - OpenHarmony: ⚠️ Recorded state on an ArkUI container node; native slot recycling is not wired.
 */
class VirtualList : public View {
 public:
  /**
   * @brief Creates a vertical VirtualList with zero items.
   */
  VirtualList();

  /**
   * @brief Destroys the VirtualList and tears down all active and pooled slots.
   */
  ~VirtualList() override;

  VirtualList(const VirtualList&) = delete;
  VirtualList& operator=(const VirtualList&) = delete;
  VirtualList(VirtualList&&) = delete;
  VirtualList& operator=(VirtualList&&) = delete;

  /**
   * @brief Sets the total number of items in the list.
   *
   * Negative counts are clamped to 0.
   *
   * @param count Total logical item count.
   */
  void SetItemCount(int count);

  /**
   * @brief Returns the total number of items in the list.
   *
   * @return Total logical item count (`>= 0`).
   */
  int GetItemCount() const;

  /**
   * @brief Sets the scroll orientation of the list.
   *
   * @param is_vertical True for vertical scrolling (top-to-bottom), false for horizontal.
   */
  void SetVertical(bool is_vertical);

  /**
   * @brief Checks whether the list scrolls vertically.
   *
   * @return True when vertical, false when horizontal.
   */
  bool IsVertical() const;

  /**
   * @brief Sets the spacing between adjacent items in logical points.
   *
   * Negative values are clamped to 0.
   *
   * @param spacing Inter-item spacing in logical points.
   */
  void SetSpacing(double spacing);

  /**
   * @brief Returns the spacing between adjacent items in logical points.
   *
   * @return Inter-item spacing in logical points (`>= 0`).
   */
  double GetSpacing() const;

  /**
   * @brief Sets the estimated main-axis extent for unmeasured items.
   *
   * Non-positive values fall back to a safe positive default (44.0 logical points).
   *
   * @param extent Estimated item height (vertical) or width (horizontal) in logical points.
   */
  void SetEstimatedItemExtent(double extent);

  /**
   * @brief Returns the estimated main-axis extent for unmeasured items.
   *
   * @return Estimated item extent in logical points (`> 0`).
   */
  double GetEstimatedItemExtent() const;

  /**
   * @brief Attaches or replaces the View hosted inside `slot_id`.
   *
   * Passing `nullptr` detaches any existing content view from the slot.
   *
   * @param slot_id Identifier of a live slot previously provided by a bind notification.
   * @param content_view View to display inside the slot, or `nullptr` to detach.
   */
  void SetSlotContentView(int64_t slot_id, std::shared_ptr<View> content_view);

  /**
   * @brief Updates the measured main-axis extent of the item bound to `slot_id`.
   *
   * Non-positive values are ignored.
   *
   * @param slot_id Identifier of the slot whose extent was measured.
   * @param extent Measured item height (vertical) or width (horizontal) in logical points.
   */
  void SetSlotExtent(int64_t slot_id, double extent);

  /**
   * @brief Returns the current visual frame of an active slot relative to the
   *        VirtualList viewport's top-left corner in logical points.
   *
   * The returned origin already accounts for the list's current scroll offset.
   * Returns an empty zero rectangle (`{0, 0, 0, 0}`) when `slot_id` is not
   * currently active or has not been laid out yet.
   *
   * @param slot_id Identifier of an active bound slot.
   * @return Viewport-relative frame in logical points, or `{0, 0, 0, 0}` if unavailable.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Derived from live AppKit scroll offset and row layout.
   * - Windows: ✅ Fully supported - Live WinUI 3 visual transform relative to ScrollViewer (or Win32 viewport frame).
   * - Linux: ✅ Fully supported - Live GTK 4 widget bounds relative to GtkScrolledWindow (or GTK 3 adjustment-relative frame).
   * - Android: ❌ Not applicable - Always returns `{0, 0, 0, 0}`.
   * - iOS: ❌ Not applicable - Always returns `{0, 0, 0, 0}`.
   * - OpenHarmony: ❌ Not applicable - Always returns `{0, 0, 0, 0}`.
   */
  Rectangle GetSlotFrame(int64_t slot_id) const;

  /**
   * @brief Gets the current scroll offset from the content top-left in logical points.
   *
   * @return Current scroll offset (`x >= 0`, `y >= 0`) in logical points.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Live `NSScrollView` document visible rect origin.
   * - Windows: ✅ Fully supported - Live WinUI 3 `ScrollViewer` offset (or Win32 scroll offset).
   * - Linux: ✅ Fully supported - Live GTK `GtkScrolledWindow` adjustment values.
   * - Android: ❌ Not applicable - Returns `{0, 0}`.
   * - iOS: ❌ Not applicable - Returns `{0, 0}`.
   * - OpenHarmony: ❌ Not applicable - Returns `{0, 0}`.
   */
  Point GetScrollOffset() const;

  /**
   * @brief Scrolls the viewport so that the item at `index` is brought into view.
   *
   * Out-of-range indices are clamped to `[0, GetItemCount() - 1]`.
   *
   * @param index Zero-based item index to scroll to.
   * @param animated True to animate the scroll transition where supported.
   */
  void ScrollToIndex(int index, bool animated = false);

  /**
   * @brief Forces all visible slots to rebind against current data and refreshes layout.
   */
  void ReloadData();

  /**
   * @brief Sets or clears the handler invoked when a slot is bound to a row index.
   *
   * @param handler Callback receiving `(slot_id, row_index)`, or `std::nullopt` to clear.
   */
  void SetBindSlotHandler(std::optional<std::function<void(int64_t, int)>> handler);

  /**
   * @brief Sets or clears the handler invoked when a slot is recycled off-screen.
   *
   * @param handler Callback receiving `(slot_id)`, or `std::nullopt` to clear.
   */
  void SetRecycleSlotHandler(std::optional<std::function<void(int64_t)>> handler);

  /**
   * @brief Sets or clears the handler invoked when a slot is permanently torn down.
   *
   * @param handler Callback receiving `(slot_id)`, or `std::nullopt` to clear.
   */
  void SetTeardownSlotHandler(std::optional<std::function<void(int64_t)>> handler);

  /**
   * @brief Sets or clears the handler invoked when the list's scroll offset changes.
   *
   * @param handler Callback receiving `(offset_x, offset_y)` in logical points,
   *                or `std::nullopt` to clear.
   *
   * @see GetScrollOffset() for platform availability.
   */
  void SetScrolledHandler(std::optional<std::function<void(double, double)>> handler);

 private:
  struct SlotRecord {
    int64_t slot_id = 0;
    int row_index = -1;
    double extent = 0.0;
    std::shared_ptr<View> content_view;
    bool active = false;
  };

  struct ExtentFenwick {
    struct Node {
      double sum = 0.0;
      int32_t count = 0;
    };

    std::vector<Node> bit;  // 1-indexed; bit.size() == 0 or (power_of_two + 1)
    double total_sum = 0.0;
    int32_t total_count = 0;

    void Clear();
    void EnsureCapacity(int row_index);
    void Add(int row_index, double delta_sum, int32_t delta_count);
    Node Prefix(int count_rows) const;
    int Capacity() const { return bit.empty() ? 0 : static_cast<int>(bit.size() - 1); }
  };

  struct State {
    int item_count = 0;
    bool vertical = true;
    double spacing = 0.0;
    double estimated_extent = 44.0;
    double scroll_offset = 0.0;
    Point scroll_offset_point{0.0, 0.0};
    Point last_notified_scroll_offset{0.0, 0.0};
    bool has_notified_scroll = false;
    double viewport_main = 0.0;
    double viewport_cross = 0.0;

    int64_t next_slot_id = 1;
    std::unordered_map<int, double> measured_extents;
    ExtentFenwick extent_tree;
    std::unordered_map<int64_t, SlotRecord> slots;
    std::vector<int64_t> free_slots;

    std::optional<std::function<void(int64_t, int)>> bind_handler;
    std::optional<std::function<void(int64_t)>> recycle_handler;
    std::optional<std::function<void(int64_t)>> teardown_handler;
    std::optional<std::function<void(double, double)>> scrolled_handler;

    void* platform_data = nullptr;
  };

  double ExtentForRow(int row_index) const;
  double OffsetForRow(int row_index) const;
  double TotalContentExtent() const;
  int FindFirstVisibleRow(double scroll_offset) const;
  int64_t AllocateSlotId();

  void NotifyBindSlot(int64_t slot_id, int row_index);
  void NotifyRecycleSlot(int64_t slot_id);
  void NotifyTeardownSlot(int64_t slot_id);
  void NotifyScrolled(double offset_x, double offset_y);

  /// Updates the active viewport window `[first, last]` + overscan, recycling
  /// off-screen slots, binding newly visible rows, and positioning slot views.
  void SyncViewportSlots(double scroll_offset, double viewport_main, double viewport_cross);
  void TeardownAllSlots();

  static View::NativeControl CreateNativeList();
  void AttachNativeList();
  void DetachNativeList();
  void RefreshNativeList(bool reload_all);
  void NativeAttachSlotView(int64_t slot_id, const std::shared_ptr<View>& content_view);
  void NativeDetachSlotView(int64_t slot_id, const std::shared_ptr<View>& content_view);
  void NativePositionSlotView(int64_t slot_id, Rectangle frame, bool visible);
  void NativeScrollToIndex(int index, double target_offset, bool animated);
  Point NativeGetScrollOffset() const;
  Rectangle NativeGetSlotFrame(int64_t slot_id) const;

  std::unique_ptr<State> state_;
};

}  // namespace nativeapi
