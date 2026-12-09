// ScrollView on Linux (GTK 4 / GTK 3 GtkScrolledWindow + GtkFixed content canvas).

#include "../../scroll_view.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include "view_internal_linux.h"

namespace nativeapi {

namespace {

constexpr const char* kScrollHookKey = "NativeAPIGtkScrollHook";

ViewInternal::NativeControl Adopt(GtkWidget* widget) {
  if (!widget) {
    return ViewInternal::NativeControl{nullptr};
  }
  g_object_ref_sink(widget);
#if !NATIVEAPI_GTK4
  gtk_widget_show(widget);
#endif
  return ViewInternal::NativeControl{widget};
}

struct GtkScrollHook {
  GtkScrolledWindow* sw = nullptr;
  GtkAdjustment* hadj = nullptr;
  GtkAdjustment* vadj = nullptr;
  gulong h_id = 0;
  gulong v_id = 0;
  std::function<void(double, double)> callback;
};

void OnAdjustmentValueChanged(GtkAdjustment*, gpointer data) {
  auto* hook = static_cast<GtkScrollHook*>(data);
  if (!hook || !hook->callback || !hook->sw) {
    return;
  }
  const double x = hook->hadj ? std::max(0.0, gtk_adjustment_get_value(hook->hadj)) : 0.0;
  const double y = hook->vadj ? std::max(0.0, gtk_adjustment_get_value(hook->vadj)) : 0.0;
  auto cb = hook->callback;
  cb(x, y);
}

void DestroyGtkScrollHook(gpointer data) {
  auto* hook = static_cast<GtkScrollHook*>(data);
  if (!hook) {
    return;
  }
  if (hook->hadj) {
    if (G_IS_OBJECT(hook->hadj)) {
      if (hook->h_id != 0 && g_signal_handler_is_connected(hook->hadj, hook->h_id)) {
        g_signal_handler_disconnect(hook->hadj, hook->h_id);
      }
      g_object_unref(hook->hadj);
    }
    hook->hadj = nullptr;
    hook->h_id = 0;
  }
  if (hook->vadj) {
    if (G_IS_OBJECT(hook->vadj)) {
      if (hook->v_id != 0 && g_signal_handler_is_connected(hook->vadj, hook->v_id)) {
        g_signal_handler_disconnect(hook->vadj, hook->v_id);
      }
      g_object_unref(hook->vadj);
    }
    hook->vadj = nullptr;
    hook->v_id = 0;
  }
  hook->sw = nullptr;
  delete hook;
}

bool IsScrolledWindowAllocated(GtkWidget* sw) {
#if NATIVEAPI_GTK4
  return sw && (gtk_widget_get_width(sw) > 0 || gtk_widget_get_height(sw) > 0);
#else
  if (!sw) {
    return false;
  }
  GtkAllocation alloc{};
  gtk_widget_get_allocation(sw, &alloc);
  return !(alloc.x == -1 && alloc.y == -1 && alloc.width == 1 && alloc.height == 1) &&
         (alloc.width > 0 || alloc.height > 0);
#endif
}

GtkWidget* GetScrollContentWidget(GtkWidget* sw) {
  if (!sw || !GTK_IS_SCROLLED_WINDOW(sw)) {
    return nullptr;
  }
#if NATIVEAPI_GTK4
  GtkWidget* child = gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(sw));
  if (child && GTK_IS_VIEWPORT(child)) {
    return gtk_viewport_get_child(GTK_VIEWPORT(child));
  }
  return child;
#else
  GtkWidget* child = gtk_bin_get_child(GTK_BIN(sw));
  if (child && GTK_IS_VIEWPORT(child)) {
    return gtk_bin_get_child(GTK_BIN(child));
  }
  return child;
#endif
}

// Before GTK runs a layout pass, GtkScrolledWindow adjustments start at
// upper=0 / page_size=0, which would clamp programmatic offsets to 0.
// Seed adjustment bounds from the requested frame and content size until GTK
// allocates real geometry.
void SyncUnallocatedAdjustments(ViewInternal::Impl& scroll_impl,
                                GtkWidget* sw,
                                double content_w,
                                double content_h) {
  if (!sw || !GTK_IS_SCROLLED_WINDOW(sw) || IsScrolledWindowAllocated(sw)) {
    return;
  }
  const Rectangle viewport = scroll_impl.has_frame ? scroll_impl.frame : scroll_impl.GetNativeFrame();
  const double vp_w = std::max(0.0, viewport.width);
  const double vp_h = std::max(0.0, viewport.height);
  auto sync_one = [](GtkAdjustment* adj, double content_extent, double page_extent) {
    if (!adj) {
      return;
    }
    const double upper = std::max(content_extent, page_extent);
    const double max_v = std::max(0.0, upper - page_extent);
    const double value = std::clamp(gtk_adjustment_get_value(adj), 0.0, max_v);
    gtk_adjustment_configure(adj, value, 0.0, upper, 16.0, std::max(16.0, page_extent * 0.9),
                             page_extent);
  };
  sync_one(gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(sw)),
           std::max(0.0, content_w), vp_w);
  sync_one(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(sw)),
           std::max(0.0, content_h), vp_h);
}

}  // namespace

namespace detail {

ViewInternal::NativeControl CreateNativeScrollView() {
#if NATIVEAPI_GTK4
  GtkWidget* sw = gtk_scrolled_window_new();
#else
  GtkWidget* sw = gtk_scrolled_window_new(nullptr, nullptr);
#endif
  if (sw) {
    // Hard invariant: never expand parent containers along either axis.
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(sw), FALSE);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(sw), FALSE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_EXTERNAL,
                                   GTK_POLICY_AUTOMATIC);
  }
  return Adopt(sw);
}

void AttachNativeScrollContent(ViewInternal::Impl& scroll_impl, ViewInternal::Impl& content_impl) {
  GtkWidget* sw = scroll_impl.platform ? scroll_impl.platform->widget : nullptr;
  GtkWidget* content = content_impl.platform ? content_impl.platform->widget : nullptr;
  if (!sw || !GTK_IS_SCROLLED_WINDOW(sw) || !content || !GTK_IS_WIDGET(content)) {
    return;
  }
#if NATIVEAPI_GTK4
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sw), content);
#else
  gtk_container_add(GTK_CONTAINER(sw), content);
  gtk_widget_show(content);
#endif
}

void DetachNativeScrollContent(ViewInternal::Impl& scroll_impl, ViewInternal::Impl& content_impl) {
  GtkWidget* sw = scroll_impl.platform ? scroll_impl.platform->widget : nullptr;
  GtkWidget* content = content_impl.platform ? content_impl.platform->widget : nullptr;
  if (!sw || !GTK_IS_SCROLLED_WINDOW(sw) || !content || !GTK_IS_WIDGET(content)) {
    return;
  }
#if NATIVEAPI_GTK4
  GtkWidget* child = gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(sw));
  if (child == content) {
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sw), nullptr);
  } else if (child && GTK_IS_VIEWPORT(child) &&
             gtk_viewport_get_child(GTK_VIEWPORT(child)) == content) {
    gtk_viewport_set_child(GTK_VIEWPORT(child), nullptr);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sw), nullptr);
  }
#else
  GtkWidget* parent = gtk_widget_get_parent(content);
  if (parent && GTK_IS_CONTAINER(parent)) {
    gtk_container_remove(GTK_CONTAINER(parent), content);
  }
#endif
}

void ApplyNativeScrollContentSize(ViewInternal::Impl& scroll_impl,
                                  ViewInternal::Impl& content_impl,
                                  Size size) {
  content_impl.frame = Rectangle{0.0, 0.0, size.width, size.height};
  content_impl.has_frame = true;
  GtkWidget* content = content_impl.platform ? content_impl.platform->widget : nullptr;
  if (content && GTK_IS_WIDGET(content)) {
    const int w = std::max(0, static_cast<int>(std::lround(size.width)));
    const int h = std::max(0, static_cast<int>(std::lround(size.height)));
    gtk_widget_set_size_request(content, w, h);
  }
  GtkWidget* sw = scroll_impl.platform ? scroll_impl.platform->widget : nullptr;
  SyncUnallocatedAdjustments(scroll_impl, sw, size.width, size.height);
}

void ApplyNativeScrollPolicy(ViewInternal::Impl& scroll_impl,
                             bool horizontal,
                             bool vertical,
                             bool show_indicators) {
  GtkWidget* sw = scroll_impl.platform ? scroll_impl.platform->widget : nullptr;
  if (!sw || !GTK_IS_SCROLLED_WINDOW(sw)) {
    return;
  }
  // Disabled axes use GTK_POLICY_EXTERNAL (never GTK_POLICY_NEVER) so GTK
  // never propagates the content canvas natural size to the parent container.
  const GtkPolicyType h_policy =
      (horizontal && show_indicators) ? GTK_POLICY_AUTOMATIC : GTK_POLICY_EXTERNAL;
  const GtkPolicyType v_policy =
      (vertical && show_indicators) ? GTK_POLICY_AUTOMATIC : GTK_POLICY_EXTERNAL;
  gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(sw), FALSE);
  gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(sw), FALSE);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), h_policy, v_policy);
}

void ApplyNativeScrollOffset(ViewInternal::Impl& scroll_impl, Point offset, bool /*animated*/) {
  GtkWidget* sw = scroll_impl.platform ? scroll_impl.platform->widget : nullptr;
  if (!sw || !GTK_IS_SCROLLED_WINDOW(sw)) {
    return;
  }
  if (!IsScrolledWindowAllocated(sw)) {
    int cw = 0;
    int ch = 0;
    if (GtkWidget* content = GetScrollContentWidget(sw); content && GTK_IS_WIDGET(content)) {
      gtk_widget_get_size_request(content, &cw, &ch);
    }
    SyncUnallocatedAdjustments(scroll_impl, sw, std::max(0, cw), std::max(0, ch));
  }
  auto apply_adj = [](GtkAdjustment* adj, double value) {
    if (!adj) {
      return;
    }
    const double lower = gtk_adjustment_get_lower(adj);
    const double upper = gtk_adjustment_get_upper(adj);
    const double page = gtk_adjustment_get_page_size(adj);
    const double max_v = std::max(lower, upper - page);
    gtk_adjustment_set_value(adj, std::clamp(value, lower, max_v));
  };
  apply_adj(gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(sw)), offset.x);
  apply_adj(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(sw)), offset.y);
}

Point ReadNativeScrollOffset(const ViewInternal::Impl& scroll_impl, Point fallback) {
  GtkWidget* sw = scroll_impl.platform ? scroll_impl.platform->widget : nullptr;
  if (!sw || !GTK_IS_SCROLLED_WINDOW(sw)) {
    return fallback;
  }
  GtkAdjustment* hadj = gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(sw));
  GtkAdjustment* vadj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(sw));
  return Point{hadj ? std::max(0.0, gtk_adjustment_get_value(hadj)) : fallback.x,
               vadj ? std::max(0.0, gtk_adjustment_get_value(vadj)) : fallback.y};
}

void HookNativeScrollView(ViewInternal::Impl& scroll_impl,
                          std::function<void(double, double)> on_scroll) {
  GtkWidget* sw = scroll_impl.platform ? scroll_impl.platform->widget : nullptr;
  if (!sw || !GTK_IS_SCROLLED_WINDOW(sw)) {
    return;
  }
  g_object_set_data(G_OBJECT(sw), kScrollHookKey, nullptr);
  if (!on_scroll) {
    return;
  }
  auto* hook = new GtkScrollHook();
  hook->sw = GTK_SCROLLED_WINDOW(sw);
  hook->hadj = gtk_scrolled_window_get_hadjustment(hook->sw);
  hook->vadj = gtk_scrolled_window_get_vadjustment(hook->sw);
  hook->callback = std::move(on_scroll);
  if (hook->hadj) {
    g_object_ref(hook->hadj);
    hook->h_id =
        g_signal_connect(hook->hadj, "value-changed", G_CALLBACK(OnAdjustmentValueChanged), hook);
  }
  if (hook->vadj) {
    g_object_ref(hook->vadj);
    hook->v_id =
        g_signal_connect(hook->vadj, "value-changed", G_CALLBACK(OnAdjustmentValueChanged), hook);
  }
  g_object_set_data_full(G_OBJECT(sw), kScrollHookKey, hook, DestroyGtkScrollHook);
}

}  // namespace detail
}  // namespace nativeapi
