#include "virtual_list.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

#include "view_impl.h"

namespace nativeapi {

namespace {

constexpr double kDefaultEstimatedExtent = 44.0;
constexpr int kOverscanRows = 2;

struct SyncGuardState {
  bool syncing = false;
  bool needs_resync = false;
  double scroll_offset = 0.0;
  double viewport_main = 0.0;
  double viewport_cross = 0.0;
};

std::unordered_map<const VirtualList*, SyncGuardState>& ActiveSyncGuards() {
  thread_local std::unordered_map<const VirtualList*, SyncGuardState> guards;
  return guards;
}

double SanitizeNonNegative(double value, double fallback = 0.0) {
  if (!std::isfinite(value) || value < 0.0) {
    return fallback;
  }
  return value;
}

}  // namespace

VirtualList::VirtualList() : View(CreateNativeList()), state_(std::make_unique<State>()) {
  AttachNativeList();
}

VirtualList::~VirtualList() {
  TeardownAllSlots();
  DetachNativeList();
}

void VirtualList::SetItemCount(int count) {
  const int clamped = std::max(0, count);
  if (state_->item_count == clamped) {
    return;
  }
  state_->item_count = clamped;
  for (auto it = state_->measured_extents.begin(); it != state_->measured_extents.end();) {
    if (it->first >= clamped) {
      it = state_->measured_extents.erase(it);
    } else {
      ++it;
    }
  }
  RefreshNativeList(/*reload_all=*/false);
}

int VirtualList::GetItemCount() const {
  return state_->item_count;
}

void VirtualList::SetVertical(bool is_vertical) {
  if (state_->vertical == is_vertical) {
    return;
  }
  state_->vertical = is_vertical;
  RefreshNativeList(/*reload_all=*/true);
}

bool VirtualList::IsVertical() const {
  return state_->vertical;
}

void VirtualList::SetSpacing(double spacing) {
  const double safe = SanitizeNonNegative(spacing, 0.0);
  if (state_->spacing == safe) {
    return;
  }
  state_->spacing = safe;
  RefreshNativeList(/*reload_all=*/false);
}

double VirtualList::GetSpacing() const {
  return state_->spacing;
}

void VirtualList::SetEstimatedItemExtent(double extent) {
  const double safe =
      (std::isfinite(extent) && extent > 0.0) ? extent : kDefaultEstimatedExtent;
  if (state_->estimated_extent == safe) {
    return;
  }
  state_->estimated_extent = safe;
  RefreshNativeList(/*reload_all=*/false);
}

double VirtualList::GetEstimatedItemExtent() const {
  return state_->estimated_extent;
}

void VirtualList::SetSlotContentView(int64_t slot_id, std::shared_ptr<View> content_view) {
  auto it = state_->slots.find(slot_id);
  if (it == state_->slots.end()) {
    SlotRecord record;
    record.slot_id = slot_id;
    record.extent = state_->estimated_extent;
    auto [inserted, _] = state_->slots.emplace(slot_id, std::move(record));
    it = inserted;
  }
  if (it->second.content_view == content_view) {
    if (it->second.content_view && it->second.active && it->second.row_index >= 0) {
      const double offset = OffsetForRow(it->second.row_index);
      const double extent = ExtentForRow(it->second.row_index);
      const Rectangle rect =
          state_->vertical
              ? Rectangle{0.0, offset, state_->viewport_cross, extent}
              : Rectangle{offset, 0.0, extent, state_->viewport_cross};
      NativePositionSlotView(slot_id, rect, true);
    }
    return;
  }
  if (it->second.content_view) {
    NativeDetachSlotView(slot_id, it->second.content_view);
  }
  it->second.content_view = std::move(content_view);
  if (it->second.content_view) {
    NativeAttachSlotView(slot_id, it->second.content_view);
    if (it->second.active && it->second.row_index >= 0) {
      const double offset = OffsetForRow(it->second.row_index);
      const double extent = ExtentForRow(it->second.row_index);
      const Rectangle rect =
          state_->vertical
              ? Rectangle{0.0, offset, state_->viewport_cross, extent}
              : Rectangle{offset, 0.0, extent, state_->viewport_cross};
      NativePositionSlotView(slot_id, rect, true);
    }
  }
}

void VirtualList::SetSlotExtent(int64_t slot_id, double extent) {
  if (!std::isfinite(extent) || extent <= 0.0) {
    return;
  }
  auto it = state_->slots.find(slot_id);
  if (it == state_->slots.end()) {
    return;
  }
  it->second.extent = extent;
  if (it->second.row_index >= 0 && it->second.row_index < state_->item_count) {
    const auto prev = state_->measured_extents.find(it->second.row_index);
    if (prev != state_->measured_extents.end() && std::fabs(prev->second - extent) <= 1e-4) {
      if (it->second.active) {
        const double offset = OffsetForRow(it->second.row_index);
        const Rectangle rect =
            state_->vertical
                ? Rectangle{0.0, offset, state_->viewport_cross, extent}
                : Rectangle{offset, 0.0, extent, state_->viewport_cross};
        NativePositionSlotView(slot_id, rect, true);
      }
      return;
    }
    state_->measured_extents[it->second.row_index] = extent;
    auto& guards = ActiveSyncGuards();
    auto guard_it = guards.find(this);
    if (guard_it != guards.end() && guard_it->second.syncing) {
      guard_it->second.needs_resync = true;
      return;
    }
    RefreshNativeList(/*reload_all=*/false);
  }
}

Rectangle VirtualList::GetSlotFrame(int64_t slot_id) const {
  return NativeGetSlotFrame(slot_id);
}

Point VirtualList::GetScrollOffset() const {
  return NativeGetScrollOffset();
}

void VirtualList::ScrollToIndex(int index, bool animated) {
  if (state_->item_count <= 0) {
    return;
  }
  const int clamped = std::clamp(index, 0, state_->item_count - 1);
  const double target_offset = OffsetForRow(clamped);
  NativeScrollToIndex(clamped, target_offset, animated);
}

void VirtualList::ReloadData() {
  state_->measured_extents.clear();
  RefreshNativeList(/*reload_all=*/true);
}

void VirtualList::SetBindSlotHandler(std::optional<std::function<void(int64_t, int)>> handler) {
  state_->bind_handler = std::move(handler);
}

void VirtualList::SetRecycleSlotHandler(std::optional<std::function<void(int64_t)>> handler) {
  state_->recycle_handler = std::move(handler);
}

void VirtualList::SetTeardownSlotHandler(std::optional<std::function<void(int64_t)>> handler) {
  state_->teardown_handler = std::move(handler);
}

void VirtualList::SetScrolledHandler(std::optional<std::function<void(double, double)>> handler) {
  state_->scrolled_handler = std::move(handler);
}

double VirtualList::ExtentForRow(int row_index) const {
  auto it = state_->measured_extents.find(row_index);
  if (it != state_->measured_extents.end() && it->second > 0.0) {
    return it->second;
  }
  return state_->estimated_extent;
}

double VirtualList::OffsetForRow(int row_index) const {
  if (row_index <= 0) {
    return 0.0;
  }
  const int clamped = std::min(row_index, state_->item_count);
  double offset = static_cast<double>(clamped) * (state_->estimated_extent + state_->spacing);
  for (const auto& [idx, measured] : state_->measured_extents) {
    if (idx < clamped) {
      offset += (measured - state_->estimated_extent);
    }
  }
  return std::max(0.0, offset);
}

double VirtualList::TotalContentExtent() const {
  if (state_->item_count <= 0) {
    return 0.0;
  }
  double total = static_cast<double>(state_->item_count) * state_->estimated_extent +
                 static_cast<double>(state_->item_count - 1) * state_->spacing;
  for (const auto& [idx, measured] : state_->measured_extents) {
    if (idx >= 0 && idx < state_->item_count) {
      total += (measured - state_->estimated_extent);
    }
  }
  return std::max(0.0, total);
}

int64_t VirtualList::AllocateSlotId() {
  return state_->next_slot_id++;
}

void VirtualList::NotifyBindSlot(int64_t slot_id, int row_index) {
  auto& impl = ViewInternal::Of(*this);
  impl.Emit(VirtualListBindSlotEvent(GetId(), slot_id, row_index));
  if (state_->bind_handler && *state_->bind_handler) {
    auto cb = *state_->bind_handler;
    cb(slot_id, row_index);
  }
}

void VirtualList::NotifyRecycleSlot(int64_t slot_id) {
  auto& impl = ViewInternal::Of(*this);
  impl.Emit(VirtualListRecycleSlotEvent(GetId(), slot_id));
  if (state_->recycle_handler && *state_->recycle_handler) {
    auto cb = *state_->recycle_handler;
    cb(slot_id);
  }
}

void VirtualList::NotifyTeardownSlot(int64_t slot_id) {
  auto& impl = ViewInternal::Of(*this);
  impl.Emit(VirtualListTeardownSlotEvent(GetId(), slot_id));
  if (state_->teardown_handler && *state_->teardown_handler) {
    auto cb = *state_->teardown_handler;
    cb(slot_id);
  }
}

void VirtualList::NotifyScrolled(double offset_x, double offset_y) {
  if (!state_) {
    return;
  }
  const double x = SanitizeNonNegative(offset_x, 0.0);
  const double y = SanitizeNonNegative(offset_y, 0.0);
  state_->scroll_offset_point = Point{x, y};
  state_->scroll_offset = state_->vertical ? y : x;
  if (state_->has_notified_scroll &&
      std::fabs(state_->last_notified_scroll_offset.x - x) <= 1e-4 &&
      std::fabs(state_->last_notified_scroll_offset.y - y) <= 1e-4) {
    return;
  }
  state_->has_notified_scroll = true;
  state_->last_notified_scroll_offset = Point{x, y};
  auto& impl = ViewInternal::Of(*this);
  impl.Emit(VirtualListScrolledEvent(GetId(), x, y));
  if (state_->scrolled_handler && *state_->scrolled_handler) {
    auto cb = *state_->scrolled_handler;
    cb(x, y);
  }
}

void VirtualList::SyncViewportSlots(double scroll_offset,
                                    double viewport_main,
                                    double viewport_cross) {
  auto& guards = ActiveSyncGuards();
  auto& guard = guards[this];
  guard.scroll_offset = scroll_offset;
  guard.viewport_main = viewport_main;
  guard.viewport_cross = viewport_cross;
  if (guard.syncing) {
    guard.needs_resync = true;
    return;
  }
  guard.syncing = true;
  struct SyncGuardReset {
    const VirtualList* owner;
    ~SyncGuardReset() { ActiveSyncGuards().erase(owner); }
  } reset_guard{this};

  for (int pass = 0; pass < 8; ++pass) {
    auto& active_guard = ActiveSyncGuards()[this];
    active_guard.needs_resync = false;
    state_->scroll_offset = std::max(0.0, SanitizeNonNegative(active_guard.scroll_offset, 0.0));
    state_->scroll_offset_point =
        state_->vertical ? Point{0.0, state_->scroll_offset} : Point{state_->scroll_offset, 0.0};
    NotifyScrolled(state_->scroll_offset_point.x, state_->scroll_offset_point.y);
    state_->viewport_main = std::max(0.0, SanitizeNonNegative(active_guard.viewport_main, 0.0));
    state_->viewport_cross = std::max(0.0, SanitizeNonNegative(active_guard.viewport_cross, 0.0));

    const int count = state_->item_count;
    if (count <= 0 || state_->viewport_main <= 0.0) {
      std::vector<int64_t> to_recycle;
      for (auto& [slot_id, record] : state_->slots) {
        if (record.active) {
          to_recycle.push_back(slot_id);
        }
      }
      for (int64_t slot_id : to_recycle) {
        auto it = state_->slots.find(slot_id);
        if (it == state_->slots.end()) {
          continue;
        }
        it->second.active = false;
        it->second.row_index = -1;
        NativePositionSlotView(slot_id, Rectangle{0.0, 0.0, 0.0, 0.0}, false);
        NotifyRecycleSlot(slot_id);
        state_->free_slots.push_back(slot_id);
      }
      return;
    }

    // Binary search for the first row whose bottom/right edge >= scroll_offset.
    int lo = 0;
    int hi = count - 1;
    while (lo < hi) {
      const int mid = lo + (hi - lo) / 2;
      if (OffsetForRow(mid) + ExtentForRow(mid) < state_->scroll_offset) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }
    const int first = std::max(0, lo - kOverscanRows);
    const double view_end = state_->scroll_offset + state_->viewport_main;
    int last = first;
    double cursor = OffsetForRow(first);
    while (last + 1 < count && cursor < view_end) {
      cursor += ExtentForRow(last) + state_->spacing;
      ++last;
    }
    last = std::min(count - 1, last + kOverscanRows);

    // 1. Recycle slots outside `[first, last]`.
    std::vector<int64_t> to_recycle;
    std::unordered_map<int, int64_t> bound_rows;
    for (const auto& [slot_id, record] : state_->slots) {
      if (!record.active) {
        continue;
      }
      if (record.row_index < first || record.row_index > last) {
        to_recycle.push_back(slot_id);
      } else {
        bound_rows[record.row_index] = slot_id;
      }
    }
    for (int64_t slot_id : to_recycle) {
      auto it = state_->slots.find(slot_id);
      if (it == state_->slots.end()) {
        continue;
      }
      it->second.active = false;
      it->second.row_index = -1;
      NativePositionSlotView(slot_id, Rectangle{0.0, 0.0, 0.0, 0.0}, false);
      NotifyRecycleSlot(slot_id);
      state_->free_slots.push_back(slot_id);
    }

    // 2. Bind any newly visible rows in `[first, last]` using recycled slots first.
    for (int row = first; row <= last; ++row) {
      if (bound_rows.find(row) != bound_rows.end()) {
        continue;
      }
      int64_t slot_id = 0;
      if (!state_->free_slots.empty()) {
        slot_id = state_->free_slots.back();
        state_->free_slots.pop_back();
      } else {
        slot_id = AllocateSlotId();
        SlotRecord record;
        record.slot_id = slot_id;
        record.extent = ExtentForRow(row);
        state_->slots.emplace(slot_id, std::move(record));
      }
      auto it = state_->slots.find(slot_id);
      if (it == state_->slots.end()) {
        continue;
      }
      it->second.active = true;
      it->second.row_index = row;
      it->second.extent = ExtentForRow(row);
      bound_rows[row] = slot_id;
      NotifyBindSlot(slot_id, row);
    }

    // 3. Position every active slot in `[first, last]`.
    double pos = OffsetForRow(first);
    for (int row = first; row <= last; ++row) {
      const double extent = ExtentForRow(row);
      auto row_it = bound_rows.find(row);
      if (row_it != bound_rows.end()) {
        const Rectangle rect =
            state_->vertical
                ? Rectangle{0.0, pos, state_->viewport_cross, extent}
                : Rectangle{pos, 0.0, extent, state_->viewport_cross};
        NativePositionSlotView(row_it->second, rect, true);
      }
      pos += extent + state_->spacing;
    }

    // 4. Trim excess pooled slots to keep memory strictly O(viewport).
    const size_t max_pool = static_cast<size_t>(std::max(8, (last - first + 1) + 4));
    while (state_->free_slots.size() > max_pool) {
      const int64_t victim = state_->free_slots.back();
      state_->free_slots.pop_back();
      auto it = state_->slots.find(victim);
      if (it != state_->slots.end()) {
        if (it->second.content_view) {
          NativeDetachSlotView(victim, it->second.content_view);
        }
        state_->slots.erase(it);
        NotifyTeardownSlot(victim);
      }
    }

    if (!ActiveSyncGuards()[this].needs_resync) {
      break;
    }
  }
}

void VirtualList::TeardownAllSlots() {
  std::vector<int64_t> all_ids;
  all_ids.reserve(state_->slots.size());
  for (const auto& [slot_id, _] : state_->slots) {
    all_ids.push_back(slot_id);
  }
  state_->free_slots.clear();
  for (int64_t slot_id : all_ids) {
    auto it = state_->slots.find(slot_id);
    if (it == state_->slots.end()) {
      continue;
    }
    auto content = std::move(it->second.content_view);
    state_->slots.erase(it);
    if (content) {
      NativeDetachSlotView(slot_id, content);
    }
    NotifyTeardownSlot(slot_id);
  }
}

}  // namespace nativeapi
