// VirtualList on Linux: GtkScrolledWindow + GtkFixed viewport virtualization
// across both GTK 4 and GTK 3, backed by VirtualList::SyncViewportSlots.

#include "../../virtual_list.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "view_internal_linux.h"

namespace nativeapi {

namespace {

struct VirtualListLinuxHost {
  VirtualList* owner = nullptr;
  GtkWidget* scrolled = nullptr;
  GtkWidget* fixed = nullptr;
  GtkAdjustment* vadj = nullptr;
  GtkAdjustment* hadj = nullptr;
  gulong vadj_value_id = 0;
  gulong hadj_value_id = 0;
  gulong vadj_page_id = 0;
  gulong hadj_page_id = 0;
#if !NATIVEAPI_GTK4
  gulong size_id = 0;
#endif
  guint sync_source_id = 0;
  bool syncing = false;
  bool needs_resync = false;
  struct SlotLayoutCache {
    GtkWidget* child = nullptr;
    int x = 0;
    int y = 0;
    int w = -1;
    int h = -1;
    bool visible = false;
    bool has_visibility = false;
    bool has_geometry = false;
    bool child_placed_in_box = false;
  };
  std::unordered_map<int64_t, GtkWidget*> slot_containers;
  std::unordered_map<int64_t, SlotLayoutCache> slot_layout_cache;
  void (*viewport_fn)(VirtualList*) = nullptr;
  void (*scroll_notify_fn)(VirtualList*, double, double) = nullptr;
};

bool IsWidgetAllocated(GtkWidget* widget) {
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return false;
  }
#if NATIVEAPI_GTK4
  return gtk_widget_get_width(widget) > 0 || gtk_widget_get_height(widget) > 0;
#else
  GtkAllocation alloc{};
  gtk_widget_get_allocation(widget, &alloc);
  return !(alloc.x == -1 && alloc.y == -1 && alloc.width == 1 && alloc.height == 1) &&
         (alloc.width > 0 || alloc.height > 0);
#endif
}

void GetViewportDimensions(VirtualList* self, GtkWidget* scrolled, double* out_w, double* out_h) {
  *out_w = 0.0;
  *out_h = 0.0;
  if (!scrolled || !GTK_IS_WIDGET(scrolled)) {
    return;
  }
  if (IsWidgetAllocated(scrolled)) {
#if NATIVEAPI_GTK4
    *out_w = static_cast<double>(std::max(0, gtk_widget_get_width(scrolled)));
    *out_h = static_cast<double>(std::max(0, gtk_widget_get_height(scrolled)));
#else
    *out_w = static_cast<double>(std::max(0, gtk_widget_get_allocated_width(scrolled)));
    *out_h = static_cast<double>(std::max(0, gtk_widget_get_allocated_height(scrolled)));
#endif
    return;
  }
  if (self) {
    const Rectangle frame = self->GetFrame();
    if (frame.width > 0.0 || frame.height > 0.0) {
      *out_w = std::max(0.0, frame.width);
      *out_h = std::max(0.0, frame.height);
      return;
    }
  }
  int req_w = -1;
  int req_h = -1;
  gtk_widget_get_size_request(scrolled, &req_w, &req_h);
  *out_w = static_cast<double>(std::max(0, req_w));
  *out_h = static_cast<double>(std::max(0, req_h));
}

void SyncUnallocatedAdjustment(GtkWidget* scrolled,
                               GtkAdjustment* adj,
                               double content_extent,
                               double page_extent) {
  if (!adj || IsWidgetAllocated(scrolled)) {
    return;
  }
  const double page = std::max(0.0, page_extent);
  const double upper = std::max(std::max(0.0, content_extent), page);
  const double max_v = std::max(0.0, upper - page);
  const double value = std::clamp(gtk_adjustment_get_value(adj), 0.0, max_v);
  const double step_inc = 16.0;
  const double page_inc = std::max(16.0, page * 0.9);
  auto same = [](double a, double b) { return std::fabs(a - b) <= 1e-6; };
  if (same(gtk_adjustment_get_value(adj), value) &&
      same(gtk_adjustment_get_lower(adj), 0.0) &&
      same(gtk_adjustment_get_upper(adj), upper) &&
      same(gtk_adjustment_get_step_increment(adj), step_inc) &&
      same(gtk_adjustment_get_page_increment(adj), page_inc) &&
      same(gtk_adjustment_get_page_size(adj), page)) {
    return;
  }
  gtk_adjustment_configure(adj, value, 0.0, upper, step_inc, page_inc, page);
}

void SyncHostFixedSize(VirtualList* self,
                       VirtualListLinuxHost* host,
                       double vp_w,
                       double vp_h,
                       bool is_vertical,
                       double total) {
  if (!host || !host->fixed || !GTK_IS_WIDGET(host->fixed)) {
    return;
  }
  const int total_px = static_cast<int>(std::ceil(std::max(0.0, total)));
  const int w_px = static_cast<int>(std::ceil(std::max(0.0, vp_w)));
  const int h_px = static_cast<int>(std::ceil(std::max(0.0, vp_h)));
  const int target_w = is_vertical ? std::max(0, w_px) : std::max(total_px, w_px);
  const int target_h = is_vertical ? std::max(total_px, h_px) : std::max(0, h_px);
  int cur_w = -1;
  int cur_h = -1;
  gtk_widget_get_size_request(host->fixed, &cur_w, &cur_h);
  if (cur_w != target_w || cur_h != target_h) {
    gtk_widget_set_size_request(host->fixed, target_w, target_h);
  }
  (void)self;
  if (is_vertical) {
    SyncUnallocatedAdjustment(host->scrolled, host->vadj, total, vp_h);
    SyncUnallocatedAdjustment(host->scrolled, host->hadj, vp_w, vp_w);
  } else {
    SyncUnallocatedAdjustment(host->scrolled, host->hadj, total, vp_w);
    SyncUnallocatedAdjustment(host->scrolled, host->vadj, vp_h, vp_h);
  }
}

gboolean OnDeferredViewportSync(gpointer user_data) {
  auto* host = static_cast<VirtualListLinuxHost*>(user_data);
  if (!host) {
    return G_SOURCE_REMOVE;
  }
  host->sync_source_id = 0;
  if (host->owner && host->viewport_fn) {
    host->viewport_fn(host->owner);
  }
  return G_SOURCE_REMOVE;
}

void ScheduleViewportSync(VirtualListLinuxHost* host) {
  if (!host || !host->owner || !host->viewport_fn) {
    return;
  }
  if (host->sync_source_id != 0) {
    return;
  }
  host->sync_source_id =
      g_idle_add_full(G_PRIORITY_HIGH_IDLE, OnDeferredViewportSync, host, nullptr);
}

void OnViewportChanged(gpointer, gpointer user_data) {
  auto* host = static_cast<VirtualListLinuxHost*>(user_data);
  if (!host || !host->owner || !host->viewport_fn) {
    return;
  }
  if (host->scroll_notify_fn) {
    const double ox = host->hadj ? std::max(0.0, gtk_adjustment_get_value(host->hadj)) : 0.0;
    const double oy = host->vadj ? std::max(0.0, gtk_adjustment_get_value(host->vadj)) : 0.0;
    host->scroll_notify_fn(host->owner, ox, oy);
  }
#if NATIVEAPI_GTK4
  // GtkViewport::size_allocate may adjust scroll values synchronously during
  // allocation; defer slot creation/repositioning out of GTK 4's allocate pass.
  ScheduleViewportSync(host);
#else
  host->viewport_fn(host->owner);
#endif
}

void OnAdjustmentPageSizeChanged(GObject*, GParamSpec*, gpointer user_data) {
  auto* host = static_cast<VirtualListLinuxHost*>(user_data);
  if (!host || !host->owner || !host->viewport_fn) {
    return;
  }
#if NATIVEAPI_GTK4
  // notify::page-size fires synchronously inside GtkViewport::size_allocate.
  // Mutating child widgets or size requests mid-allocate corrupts GTK 4 layout.
  ScheduleViewportSync(host);
#else
  host->viewport_fn(host->owner);
#endif
}

#if !NATIVEAPI_GTK4
void OnGtk3SizeAllocate(GtkWidget*, GtkAllocation*, gpointer user_data) {
  auto* host = static_cast<VirtualListLinuxHost*>(user_data);
  if (host && host->owner && host->viewport_fn) {
    host->viewport_fn(host->owner);
  }
}
#endif

}  // namespace

View::NativeControl VirtualList::CreateNativeList() {
#if NATIVEAPI_GTK4
  GtkWidget* scrolled = gtk_scrolled_window_new();
  if (scrolled) {
    g_object_ref_sink(scrolled);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(scrolled), FALSE);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scrolled), FALSE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_EXTERNAL,
                                   GTK_POLICY_AUTOMATIC);
  }
  return ViewInternal::NativeControl{scrolled};
#else
  GtkWidget* scrolled = gtk_scrolled_window_new(nullptr, nullptr);
  if (scrolled) {
    g_object_ref_sink(scrolled);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(scrolled), FALSE);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scrolled), FALSE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_EXTERNAL,
                                   GTK_POLICY_AUTOMATIC);
    gtk_widget_show(scrolled);
  }
  return ViewInternal::NativeControl{scrolled};
#endif
}

void VirtualList::AttachNativeList() {
  auto& impl = ViewInternal::Of(*this);
  if (!impl.platform || !impl.platform->widget ||
      !GTK_IS_SCROLLED_WINDOW(impl.platform->widget)) {
    return;
  }
  auto* host = new VirtualListLinuxHost();
  host->owner = this;
  host->scrolled = impl.platform->widget;
  state_->platform_data = host;

  host->fixed = gtk_fixed_new();
#if NATIVEAPI_GTK4
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(host->scrolled), host->fixed);
#else
  gtk_container_add(GTK_CONTAINER(host->scrolled), host->fixed);
  gtk_widget_show(host->fixed);
#endif
  host->vadj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(host->scrolled));
  host->hadj = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(host->scrolled));
  host->scroll_notify_fn = [](VirtualList* self, double ox, double oy) {
    if (self) {
      self->NotifyScrolled(ox, oy);
    }
  };
  host->viewport_fn = [](VirtualList* self) {
    if (!self || !self->state_) {
      return;
    }
    auto* h = static_cast<VirtualListLinuxHost*>(self->state_->platform_data);
    if (!h || !h->scrolled || !h->fixed || !GTK_IS_WIDGET(h->scrolled) ||
        !GTK_IS_WIDGET(h->fixed)) {
      return;
    }
    if (h->syncing) {
      h->needs_resync = true;
      return;
    }
    h->syncing = true;
    do {
      h->needs_resync = false;
      double vp_w = 0.0;
      double vp_h = 0.0;
      GetViewportDimensions(self, h->scrolled, &vp_w, &vp_h);
      const double vp_main = self->state_->vertical ? vp_h : vp_w;
      const double vp_cross = self->state_->vertical ? vp_w : vp_h;
      GtkAdjustment* adj = self->state_->vertical ? h->vadj : h->hadj;
      const double offset = adj ? std::max(0.0, gtk_adjustment_get_value(adj)) : 0.0;
      self->SyncViewportSlots(offset, vp_main, vp_cross);
      SyncHostFixedSize(self, h, vp_w, vp_h, self->state_->vertical, self->TotalContentExtent());
    } while (h->needs_resync && h->owner != nullptr);
    h->syncing = false;
  };
  if (host->vadj) {
    g_object_ref(host->vadj);
    host->vadj_value_id =
        g_signal_connect(host->vadj, "value-changed", G_CALLBACK(OnViewportChanged), host);
    host->vadj_page_id = g_signal_connect(host->vadj, "notify::page-size",
                                          G_CALLBACK(OnAdjustmentPageSizeChanged), host);
  }
  if (host->hadj) {
    g_object_ref(host->hadj);
    host->hadj_value_id =
        g_signal_connect(host->hadj, "value-changed", G_CALLBACK(OnViewportChanged), host);
    host->hadj_page_id = g_signal_connect(host->hadj, "notify::page-size",
                                          G_CALLBACK(OnAdjustmentPageSizeChanged), host);
  }
#if !NATIVEAPI_GTK4
  host->size_id =
      g_signal_connect(host->scrolled, "size-allocate", G_CALLBACK(OnGtk3SizeAllocate), host);
#endif
}

void VirtualList::DetachNativeList() {
  auto* host = static_cast<VirtualListLinuxHost*>(state_ ? state_->platform_data : nullptr);
  if (host) {
    host->owner = nullptr;
    host->needs_resync = false;
    if (host->sync_source_id != 0) {
      g_source_remove(host->sync_source_id);
      host->sync_source_id = 0;
    }
    if (host->vadj) {
      if (G_IS_OBJECT(host->vadj)) {
        DisconnectSignal(host->vadj, host->vadj_value_id);
        DisconnectSignal(host->vadj, host->vadj_page_id);
        g_object_unref(host->vadj);
      }
      host->vadj = nullptr;
    }
    if (host->hadj) {
      if (G_IS_OBJECT(host->hadj)) {
        DisconnectSignal(host->hadj, host->hadj_value_id);
        DisconnectSignal(host->hadj, host->hadj_page_id);
        g_object_unref(host->hadj);
      }
      host->hadj = nullptr;
    }
#if NATIVEAPI_GTK4
    if (host->scrolled && GTK_IS_SCROLLED_WINDOW(host->scrolled)) {
      GtkWidget* child = gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(host->scrolled));
      if (child && GTK_IS_VIEWPORT(child) &&
          gtk_viewport_get_child(GTK_VIEWPORT(child)) == host->fixed) {
        gtk_viewport_set_child(GTK_VIEWPORT(child), nullptr);
      }
      gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(host->scrolled), nullptr);
    }
#else
    if (host->scrolled && GTK_IS_WIDGET(host->scrolled)) {
      DisconnectSignal(host->scrolled, host->size_id);
    }
#endif
    host->slot_containers.clear();
    host->slot_layout_cache.clear();
    host->fixed = nullptr;
    host->scrolled = nullptr;
    delete host;
  }
  if (state_) {
    state_->platform_data = nullptr;
  }
}

void VirtualList::RefreshNativeList(bool reload_all) {
  auto* host = static_cast<VirtualListLinuxHost*>(state_ ? state_->platform_data : nullptr);
  if (!host) {
    return;
  }
  if (host->scrolled && GTK_IS_SCROLLED_WINDOW(host->scrolled)) {
    gtk_scrolled_window_set_policy(
        GTK_SCROLLED_WINDOW(host->scrolled),
        state_->vertical ? GTK_POLICY_EXTERNAL : GTK_POLICY_AUTOMATIC,
        state_->vertical ? GTK_POLICY_AUTOMATIC : GTK_POLICY_EXTERNAL);
  }
  double vp_w = 0.0;
  double vp_h = 0.0;
  GetViewportDimensions(this, host->scrolled, &vp_w, &vp_h);
  SyncHostFixedSize(this, host, vp_w, vp_h, state_->vertical, TotalContentExtent());
  if (reload_all) {
    std::vector<int64_t> active_ids;
    for (const auto& [slot_id, rec] : state_->slots) {
      if (rec.active) {
        active_ids.push_back(slot_id);
      }
    }
    for (int64_t slot_id : active_ids) {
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
  }
  if (host->viewport_fn) {
    host->viewport_fn(this);
  }
}

void VirtualList::NativeAttachSlotView(int64_t slot_id,
                                       const std::shared_ptr<View>& content_view) {
  auto* host = static_cast<VirtualListLinuxHost*>(state_ ? state_->platform_data : nullptr);
  if (!host || !content_view || !host->fixed || !GTK_IS_FIXED(host->fixed)) {
    return;
  }
  auto& child_impl = ViewInternal::Of(*content_view);
  if (!child_impl.platform || !child_impl.platform->widget) {
    return;
  }
  GtkWidget* child = child_impl.platform->widget;
  if (!GTK_IS_WIDGET(child)) {
    return;
  }
  // Wrap each slot inside its own GtkFixed container so the outer host->fixed
  // owns the row's (x, y) position even if a later SetFrame({0, 0, w, h})
  // updates the row content view's local frame.
  GtkWidget* slot_box = nullptr;
  auto box_it = host->slot_containers.find(slot_id);
  if (box_it != host->slot_containers.end() && box_it->second && GTK_IS_FIXED(box_it->second)) {
    slot_box = box_it->second;
  } else {
    slot_box = gtk_fixed_new();
#if NATIVEAPI_GTK4
    gtk_widget_set_overflow(slot_box, GTK_OVERFLOW_HIDDEN);
#endif
    gtk_fixed_put(GTK_FIXED(host->fixed), slot_box, 0, 0);
#if !NATIVEAPI_GTK4
    gtk_widget_show(slot_box);
#endif
    host->slot_containers[slot_id] = slot_box;
  }
  if (GtkWidget* old_parent = gtk_widget_get_parent(child)) {
    if (old_parent == slot_box) {
      return;
    }
#if NATIVEAPI_GTK4
    if (GTK_IS_FIXED(old_parent)) {
      gtk_fixed_remove(GTK_FIXED(old_parent), child);
    } else if (GTK_IS_BOX(old_parent)) {
      gtk_box_remove(GTK_BOX(old_parent), child);
    } else {
      gtk_widget_unparent(child);
    }
#else
    if (GTK_IS_CONTAINER(old_parent)) {
      gtk_container_remove(GTK_CONTAINER(old_parent), child);
    }
#endif
  }
  gtk_fixed_put(GTK_FIXED(slot_box), child, 0, 0);
  host->slot_layout_cache.erase(slot_id);
}

void VirtualList::NativeDetachSlotView(int64_t slot_id,
                                       const std::shared_ptr<View>& content_view) {
  auto* host = static_cast<VirtualListLinuxHost*>(state_ ? state_->platform_data : nullptr);
  if (!host || !host->fixed || !GTK_IS_FIXED(host->fixed)) {
    return;
  }
  GtkWidget* slot_box = nullptr;
  auto box_it = host->slot_containers.find(slot_id);
  if (box_it != host->slot_containers.end()) {
    slot_box = box_it->second;
  }
  if (content_view) {
    auto& child_impl = ViewInternal::Of(*content_view);
    if (child_impl.platform && child_impl.platform->widget &&
        GTK_IS_WIDGET(child_impl.platform->widget)) {
      GtkWidget* child = child_impl.platform->widget;
      GtkWidget* parent = gtk_widget_get_parent(child);
      if (parent && (parent == slot_box || parent == host->fixed)) {
#if NATIVEAPI_GTK4
        if (GTK_IS_FIXED(parent)) {
          gtk_fixed_remove(GTK_FIXED(parent), child);
        }
#else
        if (GTK_IS_CONTAINER(parent)) {
          gtk_container_remove(GTK_CONTAINER(parent), child);
        }
#endif
      }
    }
  }
  host->slot_layout_cache.erase(slot_id);
  if (slot_box && GTK_IS_WIDGET(slot_box)) {
    if (gtk_widget_get_parent(slot_box) == host->fixed) {
#if NATIVEAPI_GTK4
      gtk_fixed_remove(GTK_FIXED(host->fixed), slot_box);
#else
      gtk_container_remove(GTK_CONTAINER(host->fixed), slot_box);
#endif
    }
    host->slot_containers.erase(slot_id);
  }
}

void VirtualList::NativePositionSlotView(int64_t slot_id, Rectangle frame, bool visible) {
  auto* host = static_cast<VirtualListLinuxHost*>(state_ ? state_->platform_data : nullptr);
  if (!host || !host->fixed || !GTK_IS_FIXED(host->fixed)) {
    return;
  }
  auto it = state_->slots.find(slot_id);
  if (it == state_->slots.end() || !it->second.content_view) {
    return;
  }
  auto& child_impl = ViewInternal::Of(*it->second.content_view);
  if (!child_impl.platform || !child_impl.platform->widget ||
      !GTK_IS_WIDGET(child_impl.platform->widget)) {
    return;
  }
  GtkWidget* child = child_impl.platform->widget;
  GtkWidget* slot_box = nullptr;
  auto box_it = host->slot_containers.find(slot_id);
  if (box_it != host->slot_containers.end() && box_it->second && GTK_IS_FIXED(box_it->second)) {
    slot_box = box_it->second;
  }
  GtkWidget* positioned = slot_box ? slot_box : child;
  auto& cache = host->slot_layout_cache[slot_id];
  const bool child_changed = cache.child != child;
  if (!cache.has_visibility || child_changed || cache.visible != visible) {
    gtk_widget_set_visible(positioned, visible ? TRUE : FALSE);
    gtk_widget_set_visible(child, visible ? TRUE : FALSE);
    cache.visible = visible;
    cache.has_visibility = true;
  }
  if (visible && gtk_widget_get_parent(positioned) == host->fixed) {
    const int x = static_cast<int>(std::round(frame.x));
    const int y = static_cast<int>(std::round(frame.y));
    const int w = std::max(0, static_cast<int>(std::round(frame.width)));
    const int h = std::max(0, static_cast<int>(std::round(frame.height)));
    if (!cache.has_geometry || cache.x != x || cache.y != y) {
      gtk_fixed_move(GTK_FIXED(host->fixed), positioned, static_cast<gint>(x),
                     static_cast<gint>(y));
    }
    if (!cache.has_geometry || cache.w != w || cache.h != h) {
      gtk_widget_set_size_request(positioned, w, h);
    }
    if (slot_box && gtk_widget_get_parent(child) == slot_box) {
      if (!cache.child_placed_in_box || child_changed) {
        gtk_fixed_move(GTK_FIXED(slot_box), child, 0, 0);
        cache.child_placed_in_box = true;
      }
      if (!cache.has_geometry || child_changed || cache.w != w || cache.h != h) {
        gtk_widget_set_size_request(child, w, h);
      }
    }
    cache.x = x;
    cache.y = y;
    cache.w = w;
    cache.h = h;
    cache.has_geometry = true;
  }
  cache.child = child;
}

void VirtualList::NativeScrollToIndex(int index, double target_offset, bool animated) {
  (void)index;
  (void)animated;
  auto* host = static_cast<VirtualListLinuxHost*>(state_ ? state_->platform_data : nullptr);
  if (!host) {
    return;
  }
  double vp_w = 0.0;
  double vp_h = 0.0;
  GetViewportDimensions(this, host->scrolled, &vp_w, &vp_h);
  const double total = TotalContentExtent();
  GtkAdjustment* adj = state_->vertical ? host->vadj : host->hadj;
  const double vp_main = state_->vertical ? vp_h : vp_w;
  if (adj) {
    SyncUnallocatedAdjustment(host->scrolled, adj, total, vp_main);
    const double lower = gtk_adjustment_get_lower(adj);
    const double upper = gtk_adjustment_get_upper(adj);
    const double page = gtk_adjustment_get_page_size(adj);
    const double max_v = std::max(lower, upper - page);
    gtk_adjustment_set_value(adj, std::clamp(target_offset, lower, max_v));
  }
  if (host->viewport_fn) {
    host->viewport_fn(this);
  }
}

Point VirtualList::NativeGetScrollOffset() const {
  auto* host = static_cast<VirtualListLinuxHost*>(state_ ? state_->platform_data : nullptr);
  if (host && (host->hadj || host->vadj)) {
    const double ox = host->hadj ? std::max(0.0, gtk_adjustment_get_value(host->hadj)) : 0.0;
    const double oy = host->vadj ? std::max(0.0, gtk_adjustment_get_value(host->vadj)) : 0.0;
    return Point{ox, oy};
  }
  return state_ ? state_->scroll_offset_point : Point{0.0, 0.0};
}

Rectangle VirtualList::NativeGetSlotFrame(int64_t slot_id) const {
  auto* host = static_cast<VirtualListLinuxHost*>(state_ ? state_->platform_data : nullptr);
  if (!host || !state_) {
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  }
  auto slot_it = state_->slots.find(slot_id);
  if (slot_it == state_->slots.end() || !slot_it->second.active || slot_it->second.row_index < 0) {
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  }
#if NATIVEAPI_GTK4
  auto box_it = host->slot_containers.find(slot_id);
  if (box_it != host->slot_containers.end() && box_it->second &&
      GTK_IS_WIDGET(box_it->second) && host->scrolled && GTK_IS_WIDGET(host->scrolled)) {
    graphene_rect_t bounds{};
    if (gtk_widget_compute_bounds(box_it->second, host->scrolled, &bounds) &&
        (bounds.size.width > 0.0f || bounds.size.height > 0.0f)) {
      return Rectangle{
          static_cast<double>(bounds.origin.x),
          static_cast<double>(bounds.origin.y),
          static_cast<double>(bounds.size.width),
          static_cast<double>(bounds.size.height),
      };
    }
  }
#endif
  const Point scroll = NativeGetScrollOffset();
  const double pos = OffsetForRow(slot_it->second.row_index);
  const double extent = ExtentForRow(slot_it->second.row_index);
  return state_->vertical
             ? Rectangle{-scroll.x, pos - scroll.y, state_->viewport_cross, extent}
             : Rectangle{pos - scroll.x, -scroll.y, extent, state_->viewport_cross};
}

}  // namespace nativeapi
