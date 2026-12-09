// VirtualList on Linux: GTK 4 GtkListView + GtkSignalListItemFactory + O(1) GListModel,
// with a GTK 3 GtkScrolledWindow + GtkFixed viewport fallback.

#include "../../virtual_list.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "view_internal_linux.h"

namespace nativeapi {

namespace {

#if NATIVEAPI_GTK4
// Minimal O(1)-memory GListModel representing `[0, n_items)` for GtkListView.
struct NativeApiVirtualModel {
  GObject parent_instance;
  guint n_items;
};

struct NativeApiVirtualModelClass {
  GObjectClass parent_class;
};

static GType NativeApiVirtualModelGetItemType(GListModel*) {
  return G_TYPE_OBJECT;
}

static guint NativeApiVirtualModelGetNItems(GListModel* model) {
  return reinterpret_cast<NativeApiVirtualModel*>(model)->n_items;
}

static gpointer NativeApiVirtualModelGetItem(GListModel* model, guint position) {
  auto* self = reinterpret_cast<NativeApiVirtualModel*>(model);
  if (position >= self->n_items) {
    return nullptr;
  }
  return g_object_new(G_TYPE_OBJECT, nullptr);
}

static void NativeApiVirtualModelListModelInit(GListModelInterface* iface) {
  iface->get_item_type = NativeApiVirtualModelGetItemType;
  iface->get_n_items = NativeApiVirtualModelGetNItems;
  iface->get_item = NativeApiVirtualModelGetItem;
}

G_DEFINE_TYPE_WITH_CODE(NativeApiVirtualModel,
                        nativeapi_virtual_model,
                        G_TYPE_OBJECT,
                        G_IMPLEMENT_INTERFACE(G_TYPE_LIST_MODEL,
                                              NativeApiVirtualModelListModelInit))

static void nativeapi_virtual_model_class_init(NativeApiVirtualModelClass*) {}
static void nativeapi_virtual_model_init(NativeApiVirtualModel* self) {
  self->n_items = 0;
}

NativeApiVirtualModel* NewVirtualModel() {
  return static_cast<NativeApiVirtualModel*>(
      g_object_new(nativeapi_virtual_model_get_type(), nullptr));
}

struct VirtualListLinuxHost {
  VirtualList* owner = nullptr;
  GtkWidget* scrolled = nullptr;
  GtkWidget* list_view = nullptr;
  NativeApiVirtualModel* model = nullptr;
  GtkNoSelection* selection = nullptr;
  GtkListItemFactory* factory = nullptr;
  std::unordered_map<int64_t, GtkWidget*> slot_boxes;
  int64_t (*setup_fn)(VirtualList*, GtkWidget*) = nullptr;
  void (*bind_fn)(VirtualList*, int64_t, int) = nullptr;
  void (*unbind_fn)(VirtualList*, int64_t) = nullptr;
  void (*teardown_fn)(VirtualList*, int64_t) = nullptr;
  gulong setup_id = 0;
  gulong bind_id = 0;
  gulong unbind_id = 0;
  gulong teardown_id = 0;
};

void OnFactorySetup(GtkSignalListItemFactory*, GtkListItem* item, gpointer user_data) {
  auto* host = static_cast<VirtualListLinuxHost*>(user_data);
  if (!host || !host->owner || !host->setup_fn) {
    return;
  }
  GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  const int64_t slot_id = host->setup_fn(host->owner, box);
  g_object_set_data(G_OBJECT(item), "nativeapi-slot-id",
                    GSIZE_TO_POINTER(static_cast<gsize>(slot_id)));
  gtk_list_item_set_child(item, box);
}

void OnFactoryBind(GtkSignalListItemFactory*, GtkListItem* item, gpointer user_data) {
  auto* host = static_cast<VirtualListLinuxHost*>(user_data);
  if (!host || !host->owner || !host->bind_fn) {
    return;
  }
  const int64_t slot_id = static_cast<int64_t>(
      GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(item), "nativeapi-slot-id")));
  const int pos = static_cast<int>(gtk_list_item_get_position(item));
  host->bind_fn(host->owner, slot_id, pos);
}

void OnFactoryUnbind(GtkSignalListItemFactory*, GtkListItem* item, gpointer user_data) {
  auto* host = static_cast<VirtualListLinuxHost*>(user_data);
  if (!host || !host->owner || !host->unbind_fn) {
    return;
  }
  const int64_t slot_id = static_cast<int64_t>(
      GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(item), "nativeapi-slot-id")));
  host->unbind_fn(host->owner, slot_id);
}

void OnFactoryTeardown(GtkSignalListItemFactory*, GtkListItem* item, gpointer user_data) {
  auto* host = static_cast<VirtualListLinuxHost*>(user_data);
  if (!host || !host->owner || !host->teardown_fn) {
    return;
  }
  const int64_t slot_id = static_cast<int64_t>(
      GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(item), "nativeapi-slot-id")));
  host->teardown_fn(host->owner, slot_id);
  gtk_list_item_set_child(item, nullptr);
}
#else
struct VirtualListLinuxHost {
  VirtualList* owner = nullptr;
  GtkWidget* scrolled = nullptr;
  GtkWidget* fixed = nullptr;
  GtkAdjustment* vadj = nullptr;
  GtkAdjustment* hadj = nullptr;
  gulong vadj_id = 0;
  gulong hadj_id = 0;
  gulong size_id = 0;
  void (*viewport_fn)(VirtualList*) = nullptr;
};

void OnGtk3ViewportChanged(gpointer, gpointer user_data) {
  auto* host = static_cast<VirtualListLinuxHost*>(user_data);
  if (host && host->owner && host->viewport_fn) {
    host->viewport_fn(host->owner);
  }
}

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
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_NEVER,
                                   GTK_POLICY_AUTOMATIC);
  }
  return ViewInternal::NativeControl{scrolled};
#else
  GtkWidget* scrolled = gtk_scrolled_window_new(nullptr, nullptr);
  if (scrolled) {
    g_object_ref_sink(scrolled);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_NEVER,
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

#if NATIVEAPI_GTK4
  host->model = NewVirtualModel();
  // Hold our own refs on model and factory because gtk_no_selection_new() and
  // gtk_list_view_new() take transfer-full ownership of their arguments.
  g_object_ref(host->model);
  host->selection = gtk_no_selection_new(G_LIST_MODEL(host->model));
  host->factory = gtk_signal_list_item_factory_new();
  g_object_ref(host->factory);
  host->setup_fn = [](VirtualList* self, GtkWidget* box) -> int64_t {
    const int64_t id = self->AllocateSlotId();
    SlotRecord rec;
    rec.slot_id = id;
    rec.extent = self->state_->estimated_extent;
    self->state_->slots.emplace(id, std::move(rec));
    auto* h = static_cast<VirtualListLinuxHost*>(self->state_->platform_data);
    if (h) {
      h->slot_boxes[id] = box;
    }
    return id;
  };
  host->bind_fn = [](VirtualList* self, int64_t slot_id, int row) {
    auto it = self->state_->slots.find(slot_id);
    if (it != self->state_->slots.end()) {
      it->second.active = true;
      it->second.row_index = row;
    }
    self->NotifyBindSlot(slot_id, row);
  };
  host->unbind_fn = [](VirtualList* self, int64_t slot_id) {
    auto it = self->state_->slots.find(slot_id);
    if (it != self->state_->slots.end()) {
      it->second.active = false;
      it->second.row_index = -1;
    }
    self->NotifyRecycleSlot(slot_id);
  };
  host->teardown_fn = [](VirtualList* self, int64_t slot_id) {
    auto* h = static_cast<VirtualListLinuxHost*>(self->state_->platform_data);
    if (h) {
      h->slot_boxes.erase(slot_id);
    }
    self->state_->slots.erase(slot_id);
    self->NotifyTeardownSlot(slot_id);
  };
  host->setup_id = g_signal_connect(host->factory, "setup", G_CALLBACK(OnFactorySetup), host);
  host->bind_id = g_signal_connect(host->factory, "bind", G_CALLBACK(OnFactoryBind), host);
  host->unbind_id = g_signal_connect(host->factory, "unbind", G_CALLBACK(OnFactoryUnbind), host);
  host->teardown_id =
      g_signal_connect(host->factory, "teardown", G_CALLBACK(OnFactoryTeardown), host);
  host->list_view = gtk_list_view_new(GTK_SELECTION_MODEL(host->selection), host->factory);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(host->scrolled), host->list_view);
#else
  host->fixed = gtk_fixed_new();
  gtk_container_add(GTK_CONTAINER(host->scrolled), host->fixed);
  gtk_widget_show(host->fixed);
  host->vadj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(host->scrolled));
  host->hadj = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(host->scrolled));
  host->viewport_fn = [](VirtualList* self) {
    if (!self || !self->state_) {
      return;
    }
    auto* h = static_cast<VirtualListLinuxHost*>(self->state_->platform_data);
    if (!h || !h->scrolled || !h->fixed) {
      return;
    }
    const int alloc_w = gtk_widget_get_allocated_width(h->scrolled);
    const int alloc_h = gtk_widget_get_allocated_height(h->scrolled);
    const double vp_main = self->state_->vertical ? alloc_h : alloc_w;
    const double vp_cross = self->state_->vertical ? alloc_w : alloc_h;
    GtkAdjustment* adj = self->state_->vertical ? h->vadj : h->hadj;
    const double offset = adj ? gtk_adjustment_get_value(adj) : 0.0;
    self->SyncViewportSlots(offset, vp_main, vp_cross);
  };
  if (host->vadj) {
    g_object_ref(host->vadj);
    host->vadj_id =
        g_signal_connect(host->vadj, "value-changed", G_CALLBACK(OnGtk3ViewportChanged), host);
  }
  if (host->hadj) {
    g_object_ref(host->hadj);
    host->hadj_id =
        g_signal_connect(host->hadj, "value-changed", G_CALLBACK(OnGtk3ViewportChanged), host);
  }
  host->size_id =
      g_signal_connect(host->scrolled, "size-allocate", G_CALLBACK(OnGtk3SizeAllocate), host);
#endif
}

void VirtualList::DetachNativeList() {
  auto* host = static_cast<VirtualListLinuxHost*>(state_ ? state_->platform_data : nullptr);
  if (host) {
    host->owner = nullptr;
#if NATIVEAPI_GTK4
    if (host->factory && G_IS_OBJECT(host->factory)) {
      DisconnectSignal(host->factory, host->setup_id);
      DisconnectSignal(host->factory, host->bind_id);
      DisconnectSignal(host->factory, host->unbind_id);
      DisconnectSignal(host->factory, host->teardown_id);
    }
    if (host->scrolled && GTK_IS_SCROLLED_WINDOW(host->scrolled)) {
      gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(host->scrolled), nullptr);
    }
    if (host->factory) {
      if (G_IS_OBJECT(host->factory)) {
        g_object_unref(host->factory);
      }
      host->factory = nullptr;
    }
    if (host->model) {
      if (G_IS_OBJECT(host->model)) {
        g_object_unref(host->model);
      }
      host->model = nullptr;
    }
    host->selection = nullptr;
    host->list_view = nullptr;
    host->scrolled = nullptr;
    host->slot_boxes.clear();
#else
    if (host->vadj) {
      if (G_IS_OBJECT(host->vadj)) {
        DisconnectSignal(host->vadj, host->vadj_id);
        g_object_unref(host->vadj);
      }
      host->vadj = nullptr;
    }
    if (host->hadj) {
      if (G_IS_OBJECT(host->hadj)) {
        DisconnectSignal(host->hadj, host->hadj_id);
        g_object_unref(host->hadj);
      }
      host->hadj = nullptr;
    }
    if (host->scrolled && GTK_IS_WIDGET(host->scrolled)) {
      DisconnectSignal(host->scrolled, host->size_id);
    }
    host->fixed = nullptr;
    host->scrolled = nullptr;
#endif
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
#if NATIVEAPI_GTK4
  if (host->scrolled && GTK_IS_SCROLLED_WINDOW(host->scrolled)) {
    gtk_scrolled_window_set_policy(
        GTK_SCROLLED_WINDOW(host->scrolled),
        state_->vertical ? GTK_POLICY_NEVER : GTK_POLICY_AUTOMATIC,
        state_->vertical ? GTK_POLICY_AUTOMATIC : GTK_POLICY_NEVER);
  }
  if (host->list_view && GTK_IS_ORIENTABLE(host->list_view)) {
    gtk_orientable_set_orientation(
        GTK_ORIENTABLE(host->list_view),
        state_->vertical ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL);
  }
  if (host->model && G_IS_LIST_MODEL(host->model)) {
    const guint old_n = host->model->n_items;
    const guint new_n = static_cast<guint>(state_->item_count);
    host->model->n_items = new_n;
    if (reload_all) {
      g_list_model_items_changed(G_LIST_MODEL(host->model), 0, old_n, new_n);
    } else if (old_n != new_n) {
      if (new_n > old_n) {
        g_list_model_items_changed(G_LIST_MODEL(host->model), old_n, 0, new_n - old_n);
      } else {
        g_list_model_items_changed(G_LIST_MODEL(host->model), new_n, old_n - new_n, 0);
      }
    }
  }
#else
  if (host->scrolled && GTK_IS_SCROLLED_WINDOW(host->scrolled)) {
    gtk_scrolled_window_set_policy(
        GTK_SCROLLED_WINDOW(host->scrolled),
        state_->vertical ? GTK_POLICY_NEVER : GTK_POLICY_AUTOMATIC,
        state_->vertical ? GTK_POLICY_AUTOMATIC : GTK_POLICY_NEVER);
  }
  if (host->fixed && GTK_IS_WIDGET(host->fixed) && host->scrolled &&
      GTK_IS_WIDGET(host->scrolled)) {
    const int total = static_cast<int>(std::ceil(TotalContentExtent()));
    const int alloc_w = gtk_widget_get_allocated_width(host->scrolled);
    const int alloc_h = gtk_widget_get_allocated_height(host->scrolled);
    if (state_->vertical) {
      gtk_widget_set_size_request(host->fixed, std::max(0, alloc_w), std::max(total, alloc_h));
    } else {
      gtk_widget_set_size_request(host->fixed, std::max(total, alloc_w), std::max(0, alloc_h));
    }
  }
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
#endif
}

void VirtualList::NativeAttachSlotView(int64_t slot_id,
                                       const std::shared_ptr<View>& content_view) {
  auto* host = static_cast<VirtualListLinuxHost*>(state_ ? state_->platform_data : nullptr);
  if (!host || !content_view) {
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
#if NATIVEAPI_GTK4
  auto it = host->slot_boxes.find(slot_id);
  if (it == host->slot_boxes.end() || !it->second || !GTK_IS_BOX(it->second)) {
    return;
  }
  GtkWidget* box = it->second;
  while (GtkWidget* existing = gtk_widget_get_first_child(box)) {
    gtk_box_remove(GTK_BOX(box), existing);
  }
  if (GtkWidget* old_parent = gtk_widget_get_parent(child)) {
    if (GTK_IS_BOX(old_parent)) {
      gtk_box_remove(GTK_BOX(old_parent), child);
    } else if (GTK_IS_FIXED(old_parent)) {
      gtk_fixed_remove(GTK_FIXED(old_parent), child);
    }
  }
  gtk_box_append(GTK_BOX(box), child);
#else
  (void)slot_id;
  if (host->fixed && GTK_IS_FIXED(host->fixed)) {
    if (GtkWidget* old_parent = gtk_widget_get_parent(child)) {
      if (GTK_IS_CONTAINER(old_parent)) {
        gtk_container_remove(GTK_CONTAINER(old_parent), child);
      }
    }
    gtk_fixed_put(GTK_FIXED(host->fixed), child, 0, 0);
  }
#endif
}

void VirtualList::NativeDetachSlotView(int64_t slot_id,
                                       const std::shared_ptr<View>& content_view) {
  auto* host = static_cast<VirtualListLinuxHost*>(state_ ? state_->platform_data : nullptr);
  if (!content_view) {
    return;
  }
  auto& child_impl = ViewInternal::Of(*content_view);
  if (!child_impl.platform || !child_impl.platform->widget ||
      !GTK_IS_WIDGET(child_impl.platform->widget)) {
    return;
  }
  GtkWidget* child = child_impl.platform->widget;
#if NATIVEAPI_GTK4
  if (host) {
    auto it = host->slot_boxes.find(slot_id);
    if (it != host->slot_boxes.end() && it->second && GTK_IS_BOX(it->second) &&
        gtk_widget_get_parent(child) == it->second) {
      gtk_box_remove(GTK_BOX(it->second), child);
    }
  }
#else
  (void)slot_id;
  if (host && host->fixed && GTK_IS_CONTAINER(host->fixed) &&
      gtk_widget_get_parent(child) == host->fixed) {
    gtk_container_remove(GTK_CONTAINER(host->fixed), child);
  }
#endif
}

void VirtualList::NativePositionSlotView(int64_t slot_id, Rectangle frame, bool visible) {
  auto* host = static_cast<VirtualListLinuxHost*>(state_ ? state_->platform_data : nullptr);
  if (!host) {
    return;
  }
#if NATIVEAPI_GTK4
  auto it = host->slot_boxes.find(slot_id);
  if (it != host->slot_boxes.end() && it->second && GTK_IS_WIDGET(it->second) && visible) {
    const int w = state_->vertical ? -1 : std::max(1, static_cast<int>(std::round(frame.width)));
    const int h = state_->vertical ? std::max(1, static_cast<int>(std::round(frame.height))) : -1;
    gtk_widget_set_size_request(it->second, w, h);
  }
#else
  auto it = state_->slots.find(slot_id);
  if (it == state_->slots.end() || !it->second.content_view || !host->fixed ||
      !GTK_IS_FIXED(host->fixed)) {
    return;
  }
  auto& child_impl = ViewInternal::Of(*it->second.content_view);
  if (!child_impl.platform || !child_impl.platform->widget ||
      !GTK_IS_WIDGET(child_impl.platform->widget)) {
    return;
  }
  GtkWidget* child = child_impl.platform->widget;
  gtk_widget_set_visible(child, visible ? TRUE : FALSE);
  if (visible && gtk_widget_get_parent(child) == host->fixed) {
    gtk_fixed_move(GTK_FIXED(host->fixed), child, static_cast<gint>(std::round(frame.x)),
                   static_cast<gint>(std::round(frame.y)));
    gtk_widget_set_size_request(child, std::max(0, static_cast<int>(std::round(frame.width))),
                                std::max(0, static_cast<int>(std::round(frame.height))));
  }
#endif
}

void VirtualList::NativeScrollToIndex(int index, double target_offset, bool animated) {
  (void)animated;
  auto* host = static_cast<VirtualListLinuxHost*>(state_ ? state_->platform_data : nullptr);
  if (!host) {
    return;
  }
#if NATIVEAPI_GTK4
#if GTK_CHECK_VERSION(4, 12, 0)
  if (host->list_view && GTK_IS_LIST_VIEW(host->list_view)) {
    gtk_list_view_scroll_to(GTK_LIST_VIEW(host->list_view), static_cast<guint>(index),
                            GTK_LIST_SCROLL_NONE, nullptr);
    return;
  }
#endif
  (void)index;
  if (host->scrolled && GTK_IS_SCROLLED_WINDOW(host->scrolled)) {
    GtkAdjustment* adj = state_->vertical
                             ? gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(host->scrolled))
                             : gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(host->scrolled));
    if (adj) {
      gtk_adjustment_set_value(adj, target_offset);
    }
  }
#else
  (void)index;
  GtkAdjustment* adj = state_->vertical ? host->vadj : host->hadj;
  if (adj) {
    gtk_adjustment_set_value(adj, target_offset);
  }
#endif
}

}  // namespace nativeapi
