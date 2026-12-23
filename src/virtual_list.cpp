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

void VirtualList::ExtentFenwick::Clear() {
  bit.clear();
  total_sum = 0.0;
  total_count = 0;
}

void VirtualList::ExtentFenwick::EnsureCapacity(int row_index) {
  if (row_index < 0) {
    return;
  }
  const size_t needed = static_cast<size_t>(row_index) + 1;
  const size_t old_cap = bit.empty() ? 0 : (bit.size() - 1);
  if (needed <= old_cap) {
    return;
  }
  size_t new_cap = old_cap == 0 ? 16 : old_cap;
  while (new_cap < needed) {
    new_cap <<= 1;
  }
  const Node prev_total = old_cap > 0 ? bit[old_cap] : Node{};
  bit.resize(new_cap + 1);
  if (old_cap > 0) {
    for (size_t p = old_cap << 1; p <= new_cap; p <<= 1) {
      bit[p] = prev_total;
    }
  }
}

void VirtualList::ExtentFenwick::Add(int row_index, double delta_sum, int32_t delta_count) {
  if (row_index < 0) {
    return;
  }
  EnsureCapacity(row_index);
  total_sum += delta_sum;
  total_count += delta_count;
  const size_t cap = bit.size() - 1;
  for (size_t idx = static_cast<size_t>(row_index) + 1; idx <= cap; idx += idx & (~idx + 1)) {
    bit[idx].sum += delta_sum;
    bit[idx].count += delta_count;
  }
}

VirtualList::ExtentFenwick::Node VirtualList::ExtentFenwick::Prefix(int count_rows) const {
  if (count_rows <= 0 || bit.empty()) {
    return {};
  }
  size_t idx = std::min(static_cast<size_t>(count_rows), bit.size() - 1);
  Node result{};
  for (; idx > 0; idx -= idx & (~idx + 1)) {
    result.sum += bit[idx].sum;
    result.count += bit[idx].count;
  }
  return result;
}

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
  if (clamped == 0) {
    state_->measured_extents.clear();
    state_->extent_tree.Clear();
  } else {
    for (auto it = state_->measured_extents.begin(); it != state_->measured_extents.end();) {
      if (it->first >= clamped) {
        state_->extent_tree.Add(it->first, -it->second, -1);
        it = state_->measured_extents.erase(it);
      } else {
        ++it;
      }
    }
    if (state_->measured_extents.empty()) {
      state_->extent_tree.Clear();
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
    const int row_index = it->second.row_index;
    const auto prev = state_->measured_extents.find(row_index);
    if (prev != state_->measured_extents.end() && std::fabs(prev->second - extent) <= 1e-4) {
      if (it->second.active) {
        const double offset = OffsetForRow(row_index);
        const Rectangle rect =
            state_->vertical
                ? Rectangle{0.0, offset, state_->viewport_cross, extent}
                : Rectangle{offset, 0.0, extent, state_->viewport_cross};
        NativePositionSlotView(slot_id, rect, true);
      }
      return;
    }
    if (prev != state_->measured_extents.end()) {
      const double delta = extent - prev->second;
      prev->second = extent;
      state_->extent_tree.Add(row_index, delta, 0);
    } else {
      state_->measured_extents.emplace(row_index, extent);
      state_->extent_tree.Add(row_index, extent, 1);
    }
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
  state_->extent_tree.Clear();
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
  const auto prefix = state_->extent_tree.Prefix(clamped);
  const double offset = static_cast<double>(clamped) * (state_->estimated_extent + state_->spacing) +
                        prefix.sum - static_cast<double>(prefix.count) * state_->estimated_extent;
  return std::max(0.0, offset);
}

double VirtualList::TotalContentExtent() const {
  if (state_->item_count <= 0) {
    return 0.0;
  }
  const double total =
      static_cast<double>(state_->item_count) * state_->estimated_extent +
      static_cast<double>(state_->item_count - 1) * state_->spacing +
      state_->extent_tree.total_sum -
      static_cast<double>(state_->extent_tree.total_count) * state_->estimated_extent;
  return std::max(0.0, total);
}

int VirtualList::FindFirstVisibleRow(double scroll_offset) const {
  const int count = state_->item_count;
  if (count <= 1 || scroll_offset <= 0.0) {
    return 0;
  }
  const double est = state_->estimated_extent;
  const double spacing = state_->spacing;
  const double stride = est + spacing;
  const int cap = state_->extent_tree.Capacity();

  // Fast path when no rows have been measured yet or scroll lies past the measured region.
  const double measured_prefix_with_spacing =
      static_cast<double>(cap) * stride + state_->extent_tree.total_sum -
      static_cast<double>(state_->extent_tree.total_count) * est;
  if (cap == 0 || (cap < count && (measured_prefix_with_spacing - spacing) < scroll_offset)) {
    const double tail_start = cap == 0 ? 0.0 : measured_prefix_with_spacing;
    const double rem = std::max(0.0, scroll_offset - tail_start);
    const int extra = stride > 0.0 ? static_cast<int>(std::floor(rem / stride)) : 0;
    int lo = std::clamp(cap + extra, cap, count - 1);
    while (lo > cap && (OffsetForRow(lo - 1) + ExtentForRow(lo - 1)) >= scroll_offset) {
      --lo;
    }
    while (lo + 1 < count && (OffsetForRow(lo) + ExtentForRow(lo)) < scroll_offset) {
      ++lo;
    }
    return lo;
  }

  // O(log N) binary lifting over the Fenwick tree to find the largest prefix p in [0, limit - 1]
  // whose last row (p - 1) ends strictly before scroll_offset.
  const int limit = std::min(cap, count);
  int p = 0;
  double cur_sum = 0.0;
  int32_t cur_count = 0;
  for (int step = cap; step > 0; step >>= 1) {
    const int next_p = p + step;
    if (next_p >= limit) {
      continue;
    }
    const auto& node = state_->extent_tree.bit[static_cast<size_t>(next_p)];
    const double cand_sum = cur_sum + node.sum;
    const int32_t cand_count = cur_count + node.count;
    const double cand_end = static_cast<double>(next_p) * stride + cand_sum -
                            static_cast<double>(cand_count) * est - spacing;
    if (cand_end < scroll_offset) {
      p = next_p;
      cur_sum = cand_sum;
      cur_count = cand_count;
    }
  }
  return p;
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

    // O(log N) lookup for the first row whose bottom/right edge >= scroll_offset.
    const int lo = FindFirstVisibleRow(state_->scroll_offset);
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
