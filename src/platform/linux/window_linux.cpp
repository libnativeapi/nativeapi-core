#include <iostream>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>
#include <mutex>
#include <unordered_map>
#include "../../foundation/id_allocator.h"
#include "../../foundation/keyboard.h"
#include "../../foundation/log.h"
#include "../../window.h"
#include "../../window_close_dispatch.h"
#include "../../window_shape.h"
#include "../../window_manager.h"
#include "../../window_registry.h"
#include "../../window_property_dispatch.h"

// Import GTK headers
#include <dlfcn.h>
#include <functional>
#include "gtk_x11_compat_linux.h"
#if !NATIVEAPI_GTK4
#include <gdk/gdkkeysyms.h>
#endif

// Native shadow rendering is independent of Flutter and other content renderers.
#include "window_shadow_linux.h"

namespace nativeapi {

// Key to store/retrieve WindowId on GObjects
static const char* kWindowIdKey = "NativeAPIWindowId";

#if NATIVEAPI_GTK4

static void RefreshShadowInput(GtkWidget*) {}
static void ClearShadowInput(GtkWidget*) {}

namespace {

#ifdef GDK_WINDOWING_X11
void SendNetWmState(GdkSurface* surface, bool add, const char* atom_name) {
  if (!surface || !GDK_IS_X11_SURFACE(surface)) {
    return;
  }
  GdkDisplay* display = gdk_surface_get_display(surface);
  if (!display || !GDK_IS_X11_DISPLAY(display)) {
    return;
  }
  ::Display* xdisplay = gdk_x11_display_get_xdisplay(display);
  ::Window xid = gdk_x11_surface_get_xid(surface);
  if (!xdisplay || !xid) {
    return;
  }
  Atom wm_state = XInternAtom(xdisplay, "_NET_WM_STATE", False);
  Atom prop = XInternAtom(xdisplay, atom_name, False);
  XEvent xev{};
  xev.xclient.type = ClientMessage;
  xev.xclient.window = xid;
  xev.xclient.message_type = wm_state;
  xev.xclient.format = 32;
  xev.xclient.data.l[0] = add ? 1 : 0;  // _NET_WM_STATE_ADD / _NET_WM_STATE_REMOVE
  xev.xclient.data.l[1] = static_cast<long>(prop);
  xev.xclient.data.l[2] = 0;
  xev.xclient.data.l[3] = 1;  // normal application
  XSendEvent(xdisplay, DefaultRootWindow(xdisplay), False,
             SubstructureRedirectMask | SubstructureNotifyMask, &xev);
  XFlush(xdisplay);
}

bool HasX11NetWmState(GdkSurface* surface, const char* atom_name) {
  if (!surface || !GDK_IS_X11_SURFACE(surface)) {
    return false;
  }
  GdkDisplay* display = gdk_surface_get_display(surface);
  if (!display || !GDK_IS_X11_DISPLAY(display)) {
    return false;
  }
  ::Display* xdisplay = gdk_x11_display_get_xdisplay(display);
  ::Window xid = gdk_x11_surface_get_xid(surface);
  if (!xdisplay || !xid) {
    return false;
  }
  Atom wm_state = XInternAtom(xdisplay, "_NET_WM_STATE", False);
  Atom target = XInternAtom(xdisplay, atom_name, False);
  Atom actual_type = 0;
  int actual_format = 0;
  unsigned long nitems = 0;
  unsigned long bytes_after = 0;
  unsigned char* data = nullptr;
  bool found = false;
  if (XGetWindowProperty(xdisplay, xid, wm_state, 0, 64, False, XA_ATOM, &actual_type,
                         &actual_format, &nitems, &bytes_after, &data) == Success &&
      data) {
    auto* atoms = reinterpret_cast<Atom*>(data);
    for (unsigned long i = 0; i < nitems; ++i) {
      if (atoms[i] == target) {
        found = true;
        break;
      }
    }
    XFree(data);
  }
  return found;
}

void ApplyX11SizeHints(GtkWidget* widget, Size max_size, double aspect_ratio) {
  if (!widget || !gtk_widget_get_realized(widget)) {
    return;
  }
  GdkSurface* surface = gtk_native_get_surface(GTK_NATIVE(widget));
  if (!surface || !GDK_IS_X11_SURFACE(surface)) {
    return;
  }
  GdkDisplay* display = gdk_surface_get_display(surface);
  ::Display* xdisplay = gdk_x11_display_get_xdisplay(display);
  ::Window xid = gdk_x11_surface_get_xid(surface);
  if (!xdisplay || !xid) {
    return;
  }
  XSizeHints* hints = XAllocSizeHints();
  if (!hints) {
    return;
  }
  long supplied = 0;
  XGetWMNormalHints(xdisplay, xid, hints, &supplied);
  const int scale = std::max(1, gtk_widget_get_scale_factor(widget));
  if (max_size.width > 0 && max_size.height > 0) {
    hints->flags |= PMaxSize;
    hints->max_width = static_cast<int>(std::lround(max_size.width * scale));
    hints->max_height = static_cast<int>(std::lround(max_size.height * scale));
  } else {
    hints->flags &= ~PMaxSize;
  }
  if (aspect_ratio > 0.0) {
    hints->flags |= PAspect;
    hints->min_aspect.x = static_cast<int>(std::lround(aspect_ratio * 10000.0));
    hints->min_aspect.y = 10000;
    hints->max_aspect.x = hints->min_aspect.x;
    hints->max_aspect.y = 10000;
  } else {
    hints->flags &= ~PAspect;
  }
  XSetWMNormalHints(xdisplay, xid, hints);
  XFree(hints);
  XFlush(xdisplay);
}

bool GetX11NetFrameExtents(GdkSurface* surface, GtkWidget* widget, EdgeInsets* out) {
  if (!surface || !GDK_IS_X11_SURFACE(surface) || !widget || !out) {
    return false;
  }
  GdkDisplay* display = gdk_surface_get_display(surface);
  if (!display || !GDK_IS_X11_DISPLAY(display)) {
    return false;
  }
  ::Display* xdisplay = gdk_x11_display_get_xdisplay(display);
  ::Window xid = gdk_x11_surface_get_xid(surface);
  if (!xdisplay || !xid) {
    return false;
  }
  Atom extents_atom = XInternAtom(xdisplay, "_NET_FRAME_EXTENTS", False);
  Atom actual_type = 0;
  int actual_format = 0;
  unsigned long nitems = 0;
  unsigned long bytes_after = 0;
  unsigned char* data = nullptr;
  bool ok = false;
  if (XGetWindowProperty(xdisplay, xid, extents_atom, 0, 4, False, XA_CARDINAL, &actual_type,
                         &actual_format, &nitems, &bytes_after, &data) == Success &&
      data) {
    if (actual_type == XA_CARDINAL && actual_format == 32 && nitems >= 4) {
      const auto* values = reinterpret_cast<const unsigned long*>(data);
      const double scale = static_cast<double>(std::max(1, gtk_widget_get_scale_factor(widget)));
      out->left = static_cast<double>(values[0]) / scale;
      out->right = static_cast<double>(values[1]) / scale;
      out->top = static_cast<double>(values[2]) / scale;
      out->bottom = static_cast<double>(values[3]) / scale;
      ok = true;
    }
    XFree(data);
  }
  return ok;
}
#endif

// A non-composited X11 window draws its resize border inside the requested
// surface. GTK reports the widget's allocation *inside* that border. Do not
// count the transparent shadow around composited windows as part of the frame.
GdkSurface* GetGtk4SolidFrame(GtkWidget* widget) {
#ifdef GDK_WINDOWING_X11
  if (widget && gtk_widget_get_mapped(widget) && gtk_widget_has_css_class(widget, "solid-csd")) {
    auto* surface = gtk_native_get_surface(GTK_NATIVE(widget));
    if (surface && GDK_IS_X11_SURFACE(surface)) return surface;
  }
#endif
  return nullptr;
}

EdgeInsets GetGtk4ClientInsets(GtkWidget* widget) {
  if (!widget || !GTK_IS_WINDOW(widget) || gtk_widget_in_destruction(widget)) {
    return {0.0, 0.0, 0.0, 0.0};
  }
  const int win_w = gtk_widget_get_width(widget);
  const int win_h = gtk_widget_get_height(widget);
  GtkWidget* child = gtk_window_get_child(GTK_WINDOW(widget));
  if (child && gtk_widget_get_mapped(child) && win_w > 0 && win_h > 0) {
    auto insets = [&](double x, double y, double width, double height) -> EdgeInsets {
      double outer_w = win_w, outer_h = win_h;
      if (auto* surface = GetGtk4SolidFrame(widget)) {
        double dx = 0, dy = 0;
        gtk_native_get_surface_transform(GTK_NATIVE(widget), &dx, &dy);
        x += dx;
        y += dy;
        outer_w = gdk_surface_get_width(surface);
        outer_h = gdk_surface_get_height(surface);
      }
      return {std::max(0.0, y), std::max(0.0, outer_w - x - width),
              std::max(0.0, outer_h - y - height), std::max(0.0, x)};
    };
#if GTK_CHECK_VERSION(4, 12, 0)
    graphene_rect_t bounds{};
    if (gtk_widget_compute_bounds(child, widget, &bounds)) {
      return insets(bounds.origin.x, bounds.origin.y, bounds.size.width, bounds.size.height);
    }
#else
    double cx = 0.0;
    double cy = 0.0;
    if (gtk_widget_translate_coordinates(child, widget, 0.0, 0.0, &cx, &cy)) {
      return insets(cx, cy, gtk_widget_get_width(child), gtk_widget_get_height(child));
    }
#endif
  }
  GtkWidget* titlebar = gtk_window_get_titlebar(GTK_WINDOW(widget));
  if (titlebar && gtk_widget_get_visible(titlebar)) {
    const int titlebar_h = gtk_widget_get_height(titlebar);
    if (titlebar_h > 0) {
      return {static_cast<double>(titlebar_h), 0.0, 0.0, 0.0};
    }
  }
  return {0.0, 0.0, 0.0, 0.0};
}

cairo_region_t* BuildPolygonRegion(const std::shared_ptr<WindowShape>& shape) {
  if (!shape || shape->GetPointCount() < 3) {
    return nullptr;
  }
  double min_x = shape->GetPointAt(0).x;
  double max_x = min_x;
  double min_y = shape->GetPointAt(0).y;
  double max_y = min_y;
  for (size_t i = 1; i < shape->GetPointCount(); ++i) {
    auto pt = shape->GetPointAt(i);
    min_x = std::min(min_x, pt.x);
    max_x = std::max(max_x, pt.x);
    min_y = std::min(min_y, pt.y);
    max_y = std::max(max_y, pt.y);
  }
  cairo_rectangle_int_t rect{
      static_cast<int>(std::floor(min_x)),
      static_cast<int>(std::floor(min_y)),
      std::max(1, static_cast<int>(std::ceil(max_x - min_x))),
      std::max(1, static_cast<int>(std::ceil(max_y - min_y))),
  };
  return cairo_region_create_rectangle(&rect);
}

std::string FormatCssRgba(const Color& color) {
  gchar alpha_buf[G_ASCII_DTOSTR_BUF_SIZE];
  g_ascii_formatd(alpha_buf, sizeof(alpha_buf), "%.4f", color.a / 255.0);
  return "rgba(" + std::to_string(color.r) + ", " + std::to_string(color.g) + ", " +
         std::to_string(color.b) + ", " + alpha_buf + ")";
}

constexpr const char* kGtk4LightDismissKey = "NativeAPIGtk4LightDismiss";

std::vector<GtkWidget*>& ActiveGtk4LightDismissWindows() {
  static auto* windows = new std::vector<GtkWidget*>();
  return *windows;
}

bool IsGtk4TransientDescendant(GtkWindow* ancestor, GtkWindow* candidate) {
  if (!ancestor || !candidate) {
    return false;
  }
  GtkWindow* current = candidate;
  for (int depth = 0; current && depth < 64; ++depth) {
    if (current == ancestor) {
      return true;
    }
    GtkWindow* parent = gtk_window_get_transient_for(current);
    if (parent == current) {
      break;
    }
    current = parent;
  }
  return false;
}

bool HasVisibleGtk4LightDismissChild(GtkWidget* ancestor) {
  if (!ancestor || !GTK_IS_WINDOW(ancestor)) {
    return false;
  }
  for (GtkWidget* other : ActiveGtk4LightDismissWindows()) {
    if (other && other != ancestor && GTK_IS_WINDOW(other) &&
        !gtk_widget_in_destruction(other) && gtk_widget_get_visible(other) &&
        IsGtk4TransientDescendant(GTK_WINDOW(ancestor), GTK_WINDOW(other))) {
      return true;
    }
  }
  return false;
}

void EmitGtk4LightDismiss(GtkWidget* widget) {
  if (!widget || !GTK_IS_WINDOW(widget) || gtk_widget_in_destruction(widget) ||
      !gtk_widget_get_visible(widget)) {
    return;
  }
  gpointer data = g_object_get_data(G_OBJECT(widget), kWindowIdKey);
  if (!data) {
    return;
  }
  const WindowId id = static_cast<WindowId>(reinterpret_cast<uintptr_t>(data));
  if (id == IdAllocator::kInvalidId) {
    return;
  }
  detail::EmitObservedWindowEvent(WindowDismissRequestedEvent(id));
}

struct Gtk4LightDismissState {
  GtkWidget* widget = nullptr;
  bool enabled = false;
  GtkEventController* key_controller = nullptr;
  gulong active_handler_id = 0;
  gulong destroy_handler_id = 0;
  GtkWidget* watched_parent = nullptr;
  GtkGesture* parent_click_gesture = nullptr;

  void DetachParentMonitor() {
    if (watched_parent) {
      if (parent_click_gesture && !gtk_widget_in_destruction(watched_parent)) {
        gtk_widget_remove_controller(watched_parent, GTK_EVENT_CONTROLLER(parent_click_gesture));
      }
      parent_click_gesture = nullptr;
      g_object_remove_weak_pointer(G_OBJECT(watched_parent),
                                   reinterpret_cast<gpointer*>(&watched_parent));
      watched_parent = nullptr;
    } else {
      parent_click_gesture = nullptr;
    }
  }

  void DetachAll(bool widget_alive = true) {
    DetachParentMonitor();
    auto& active = ActiveGtk4LightDismissWindows();
    active.erase(std::remove(active.begin(), active.end(), widget), active.end());
    if (widget_alive && widget && GTK_IS_WIDGET(widget)) {
      if (key_controller) {
        gtk_widget_remove_controller(widget, key_controller);
      }
      if (active_handler_id && g_signal_handler_is_connected(widget, active_handler_id)) {
        g_signal_handler_disconnect(widget, active_handler_id);
      }
      if (destroy_handler_id && g_signal_handler_is_connected(widget, destroy_handler_id)) {
        g_signal_handler_disconnect(widget, destroy_handler_id);
      }
    }
    key_controller = nullptr;
    active_handler_id = 0;
    destroy_handler_id = 0;
  }

  static void OnDestroy(GtkWidget*, gpointer data) {
    auto* self = static_cast<Gtk4LightDismissState*>(data);
    if (!self) {
      return;
    }
    self->enabled = false;
    self->DetachAll(true);
    self->widget = nullptr;
  }

  static gboolean OnKeyPressed(GtkEventControllerKey*, guint keyval, guint, GdkModifierType,
                               gpointer data) {
    auto* self = static_cast<Gtk4LightDismissState*>(data);
    if (!self || !self->enabled || !self->widget || keyval != GDK_KEY_Escape) {
      return FALSE;
    }
    if (gtk_widget_get_visible(self->widget) && !HasVisibleGtk4LightDismissChild(self->widget)) {
      EmitGtk4LightDismiss(self->widget);
    }
    return FALSE;
  }

  static void OnIsActiveChanged(GtkWidget* widget, GParamSpec*, gpointer data) {
    auto* self = static_cast<Gtk4LightDismissState*>(data);
    if (!self || !self->enabled || !widget || !GTK_IS_WINDOW(widget) ||
        gtk_widget_in_destruction(widget) || !gtk_widget_get_visible(widget)) {
      return;
    }
    if (gtk_window_is_active(GTK_WINDOW(widget))) {
      return;
    }
    GListModel* toplevels = gtk_window_get_toplevels();
    if (toplevels) {
      const guint n = g_list_model_get_n_items(toplevels);
      for (guint i = 0; i < n; ++i) {
        gpointer item = g_list_model_get_item(toplevels, i);
        if (item) {
          const bool is_active_descendant =
              GTK_IS_WINDOW(item) && gtk_window_is_active(GTK_WINDOW(item)) &&
              IsGtk4TransientDescendant(GTK_WINDOW(widget), GTK_WINDOW(item));
          g_object_unref(item);
          if (is_active_descendant) {
            return;
          }
        }
      }
    }
    EmitGtk4LightDismiss(widget);
  }

  static void OnParentPressed(GtkGestureClick*, gint, gdouble, gdouble, gpointer data) {
    auto* self = static_cast<Gtk4LightDismissState*>(data);
    if (!self || !self->enabled || !self->widget || !gtk_widget_get_visible(self->widget)) {
      return;
    }
    EmitGtk4LightDismiss(self->widget);
  }

  void RefreshParentMonitor() {
    DetachParentMonitor();
    if (!enabled || !widget || !GTK_IS_WINDOW(widget) || gtk_widget_in_destruction(widget)) {
      return;
    }
    GtkWindow* parent = gtk_window_get_transient_for(GTK_WINDOW(widget));
    if (!parent || !GTK_IS_WIDGET(parent) || gtk_widget_in_destruction(GTK_WIDGET(parent))) {
      return;
    }
    watched_parent = GTK_WIDGET(parent);
    g_object_add_weak_pointer(G_OBJECT(watched_parent),
                              reinterpret_cast<gpointer*>(&watched_parent));
    parent_click_gesture = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(parent_click_gesture), 0);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(parent_click_gesture),
                                               GTK_PHASE_CAPTURE);
    g_signal_connect(parent_click_gesture, "pressed", G_CALLBACK(OnParentPressed), this);
    gtk_widget_add_controller(watched_parent, GTK_EVENT_CONTROLLER(parent_click_gesture));
  }
};

void DestroyGtk4LightDismissState(gpointer data) {
  auto* state = static_cast<Gtk4LightDismissState*>(data);
  if (!state) {
    return;
  }
  state->enabled = false;
  state->DetachAll(false);
  delete state;
}

void RefreshGtk4LightDismissParent(GtkWidget* widget) {
  if (!widget || !GTK_IS_WINDOW(widget)) {
    return;
  }
  auto* state = static_cast<Gtk4LightDismissState*>(
      g_object_get_data(G_OBJECT(widget), kGtk4LightDismissKey));
  if (state && state->enabled) {
    state->RefreshParentMonitor();
  }
}

constexpr const char* kPendingAppAttachKey = "NativeAPIPendingAppAttach";
constexpr const char* kPendingAppAttachConnectedKey = "NativeAPIPendingAppAttachConnected";

void OnApplicationStartupAttachPendingWindows(GApplication* app, gpointer) {
  if (!app || !GTK_IS_APPLICATION(app) || !g_application_get_is_registered(app) ||
      g_application_get_is_remote(app)) {
    return;
  }
  GtkApplication* gtk_app = GTK_APPLICATION(app);
  const bool has_menubar = gtk_application_get_menubar(gtk_app) != nullptr;
  GListModel* toplevels = gtk_window_get_toplevels();
  if (!toplevels) {
    return;
  }
  std::vector<GtkWidget*> pending;
  const guint n = g_list_model_get_n_items(toplevels);
  for (guint i = 0; i < n; ++i) {
    gpointer item = g_list_model_get_item(toplevels, i);
    if (!item) {
      continue;
    }
    if (GTK_IS_WINDOW(item) && !gtk_widget_in_destruction(GTK_WIDGET(item)) &&
        g_object_get_data(G_OBJECT(item), kPendingAppAttachKey) == app &&
        gtk_window_get_application(GTK_WINDOW(item)) == nullptr) {
      pending.push_back(GTK_WIDGET(item));
    } else {
      g_object_unref(item);
    }
  }
  for (GtkWidget* win : pending) {
    g_object_set_data(G_OBJECT(win), kPendingAppAttachKey, nullptr);
    if (GTK_IS_WINDOW(win) && !gtk_widget_in_destruction(win) &&
        gtk_window_get_application(GTK_WINDOW(win)) == nullptr) {
      gtk_application_add_window(gtk_app, GTK_WINDOW(win));
      if (has_menubar && GTK_IS_APPLICATION_WINDOW(win)) {
        gtk_application_window_set_show_menubar(GTK_APPLICATION_WINDOW(win), TRUE);
      }
    }
    g_object_unref(win);
  }
}

void RegisterPendingAppWindow(GApplication* app, GtkWidget* widget) {
  if (!app || !GTK_IS_APPLICATION(app) || !widget || !GTK_IS_WINDOW(widget)) {
    return;
  }
  g_object_set_data(G_OBJECT(widget), kPendingAppAttachKey, app);
  if (!g_object_get_data(G_OBJECT(app), kPendingAppAttachConnectedKey)) {
    g_object_set_data(G_OBJECT(app), kPendingAppAttachConnectedKey, GINT_TO_POINTER(1));
    g_signal_connect_after(app, "startup", G_CALLBACK(OnApplicationStartupAttachPendingWindows),
                           nullptr);
  }
}

constexpr const char* kGtk4WaylandPopoverKey = "NativeAPIGtk4WaylandPopover";
constexpr const char* kGtk4PopoverContentFixedKey = "NativeAPIGtk4PopoverContentFixed";
constexpr const char* kGtk4RawPopoverCssKey = "NativeAPIGtk4RawPopoverCss";
constexpr const char* kGtk4PendingPositionKey = "NativeAPIGtk4PendingPosition";

Point GetGtk4StoredPosition(GtkWidget* widget) {
  if (!widget || !GTK_IS_WINDOW(widget)) {
    return {0.0, 0.0};
  }
  if (auto* pt = static_cast<Point*>(g_object_get_data(G_OBJECT(widget), kGtk4PendingPositionKey))) {
    return *pt;
  }
  return {0.0, 0.0};
}

void SetGtk4StoredPosition(GtkWidget* widget, Point pt) {
  if (!widget || !GTK_IS_WINDOW(widget)) {
    return;
  }
  auto* copy = new Point(pt);
  g_object_set_data_full(G_OBJECT(widget), kGtk4PendingPositionKey, copy,
                         [](gpointer p) { delete static_cast<Point*>(p); });
}

void EnsureGtk4RawPopoverCss(GdkDisplay* display) {
  if (!display || !GDK_IS_DISPLAY(display)) {
    return;
  }
  if (g_object_get_data(G_OBJECT(display), kGtk4RawPopoverCssKey)) {
    return;
  }
  GtkCssProvider* provider = gtk_css_provider_new();
  gtk_css_provider_load_from_string(
      provider,
      "popover.nativeapi-raw-popover,\n"
      "popover.nativeapi-raw-popover > contents,\n"
      "popover.nativeapi-raw-popover > arrow {\n"
      "  background: transparent;\n"
      "  background-color: transparent;\n"
      "  background-image: none;\n"
      "  border: none;\n"
      "  box-shadow: none;\n"
      "  padding: 0;\n"
      "  margin: 0;\n"
      "  min-width: 0;\n"
      "  min-height: 0;\n"
      "  outline: none;\n"
      "}\n");
  gtk_style_context_add_provider_for_display(display, GTK_STYLE_PROVIDER(provider),
                                             GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 10);
  g_object_set_data_full(G_OBJECT(display), kGtk4RawPopoverCssKey, provider, g_object_unref);
}

struct Gtk4WaylandPopoverState {
  GtkWidget* window = nullptr;
  GtkWidget* popover = nullptr;
  GtkWidget* parent_anchor = nullptr;
  gulong owner_destroy_handler_id = 0;
  gulong map_handler_id = 0;
  gulong closed_handler_id = 0;
  bool ignore_mouse_events = false;
  bool light_dismiss = false;
  bool programmatic_close = false;
  Point screen_pos{0.0, 0.0};
  int width = 1;
  int height = 1;

  explicit Gtk4WaylandPopoverState(GtkWidget* owner) : window(owner) {
    if (window) {
      g_object_add_weak_pointer(G_OBJECT(window), reinterpret_cast<gpointer*>(&window));
      owner_destroy_handler_id =
          g_signal_connect(window, "destroy", G_CALLBACK(OnOwnerDestroy), this);
    }
  }

  ~Gtk4WaylandPopoverState() {
    Dismiss(/*restore_child_to_window=*/false);
    if (window) {
      if (owner_destroy_handler_id &&
          g_signal_handler_is_connected(window, owner_destroy_handler_id)) {
        g_signal_handler_disconnect(window, owner_destroy_handler_id);
      }
      owner_destroy_handler_id = 0;
      g_object_remove_weak_pointer(G_OBJECT(window), reinterpret_cast<gpointer*>(&window));
      window = nullptr;
    }
  }

  void ApplyInputRegion() {
    if (!popover || !gtk_widget_get_realized(popover)) {
      return;
    }
    GdkSurface* surface = gtk_native_get_surface(GTK_NATIVE(popover));
    if (!surface) {
      return;
    }
    if (ignore_mouse_events) {
      cairo_region_t* empty = cairo_region_create();
      gdk_surface_set_input_region(surface, empty);
      cairo_region_destroy(empty);
    } else {
      gdk_surface_set_input_region(surface, nullptr);
    }
  }

  void UpdateGeometry(GtkWindow* parent_window) {
    if (!popover || !parent_window || !GTK_IS_WINDOW(parent_window)) {
      return;
    }
    const int w = std::max(1, width);
    const int h = std::max(1, height);
    if (GtkWidget* child = gtk_popover_get_child(GTK_POPOVER(popover))) {
      gtk_widget_set_size_request(child, w, h);
    }
    gtk_widget_set_size_request(popover, w, h);
    const Point parent_origin = GetGtk4StoredPosition(GTK_WIDGET(parent_window));
    const EdgeInsets csd = GetGtk4ClientInsets(GTK_WIDGET(parent_window));
    const int rel_x = static_cast<int>(std::lround(screen_pos.x - parent_origin.x - csd.left));
    const int rel_y = static_cast<int>(std::lround(screen_pos.y - parent_origin.y - csd.top));
    // Anchor at (0, 0, 1, 1) inside the parent's content box and place via
    // set_offset so negative coordinates (overflowing left/top of the parent
    // window) are forwarded verbatim to Wayland xdg_positioner without GTK 4
    // clamping pointing_to to the parent widget's bounds.
    GdkRectangle anchor_rect = {0, 0, 1, 1};
    gtk_popover_set_pointing_to(GTK_POPOVER(popover), &anchor_rect);
    gtk_popover_set_offset(GTK_POPOVER(popover), rel_x, rel_y - 1);
  }

  bool Present(GtkWindow* owner_window,
               GtkWindow* parent_window,
               bool allow_focus,
               bool ignore_mouse,
               bool autohide,
               Point pos,
               int w,
               int h) {
    if (!owner_window || !parent_window || !GTK_IS_WINDOW(parent_window)) {
      return false;
    }
    GtkWidget* anchor = gtk_window_get_child(parent_window);
    if (!anchor) {
      return false;
    }
    EnsureGtk4RawPopoverCss(gtk_widget_get_display(GTK_WIDGET(parent_window)));
    screen_pos = pos;
    width = std::max(1, w);
    height = std::max(1, h);
    ignore_mouse_events = ignore_mouse;
    light_dismiss = autohide;

    if (!popover) {
      popover = gtk_popover_new();
      g_object_add_weak_pointer(G_OBJECT(popover), reinterpret_cast<gpointer*>(&popover));
      gtk_widget_add_css_class(popover, "nativeapi-raw-popover");
      gtk_popover_set_has_arrow(GTK_POPOVER(popover), FALSE);
      gtk_popover_set_position(GTK_POPOVER(popover), GTK_POS_BOTTOM);
      gtk_widget_set_halign(popover, GTK_ALIGN_START);
      gtk_popover_set_cascade_popdown(GTK_POPOVER(popover), FALSE);
      map_handler_id = g_signal_connect(popover, "map", G_CALLBACK(OnMap), this);
      closed_handler_id = g_signal_connect(popover, "closed", G_CALLBACK(OnClosed), this);
    }
    gtk_popover_set_autohide(GTK_POPOVER(popover), light_dismiss ? TRUE : FALSE);
    gtk_widget_set_can_focus(popover, allow_focus ? TRUE : FALSE);
    gtk_widget_set_can_target(popover, ignore_mouse_events ? FALSE : TRUE);

    if (gtk_popover_get_child(GTK_POPOVER(popover)) == nullptr) {
      if (GtkWidget* child = gtk_window_get_child(owner_window)) {
        GtkWidget* fixed = GTK_IS_FIXED(child)
                               ? child
                               : static_cast<GtkWidget*>(
                                     g_object_get_data(G_OBJECT(child), "nativeapi-content-fixed"));
        if (fixed && GTK_IS_FIXED(fixed)) {
          g_object_set_data(G_OBJECT(owner_window), kGtk4PopoverContentFixedKey, fixed);
        }
        g_object_ref(child);
        gtk_window_set_child(owner_window, nullptr);
        gtk_popover_set_child(GTK_POPOVER(popover), child);
        g_object_unref(child);
      }
    }

    if (parent_anchor != anchor) {
      if (parent_anchor) {
        g_object_remove_weak_pointer(G_OBJECT(parent_anchor),
                                     reinterpret_cast<gpointer*>(&parent_anchor));
        parent_anchor = nullptr;
      }
      if (gtk_widget_get_parent(popover)) {
        gtk_widget_unparent(popover);
      }
      parent_anchor = anchor;
      g_object_add_weak_pointer(G_OBJECT(parent_anchor),
                                reinterpret_cast<gpointer*>(&parent_anchor));
      gtk_widget_set_parent(popover, anchor);
    }

    UpdateGeometry(parent_window);
    if (!gtk_widget_get_visible(popover)) {
      gtk_popover_popup(GTK_POPOVER(popover));
    } else {
      gtk_popover_present(GTK_POPOVER(popover));
    }
    ApplyInputRegion();
    return true;
  }

  void Dismiss(bool restore_child_to_window) {
    programmatic_close = true;
    if (popover) {
      if (map_handler_id && g_signal_handler_is_connected(popover, map_handler_id)) {
        g_signal_handler_disconnect(popover, map_handler_id);
      }
      map_handler_id = 0;
      if (closed_handler_id && g_signal_handler_is_connected(popover, closed_handler_id)) {
        g_signal_handler_disconnect(popover, closed_handler_id);
      }
      closed_handler_id = 0;

      if (gtk_widget_get_visible(popover)) {
        gtk_popover_popdown(GTK_POPOVER(popover));
      }
      if (restore_child_to_window && window && GTK_IS_WINDOW(window) &&
          !gtk_widget_in_destruction(window)) {
        if (GtkWidget* child = gtk_popover_get_child(GTK_POPOVER(popover))) {
          g_object_ref(child);
          gtk_popover_set_child(GTK_POPOVER(popover), nullptr);
          gtk_window_set_child(GTK_WINDOW(window), child);
          g_object_unref(child);
        }
        g_object_set_data(G_OBJECT(window), kGtk4PopoverContentFixedKey, nullptr);
      } else {
        gtk_popover_set_child(GTK_POPOVER(popover), nullptr);
        if (window && GTK_IS_WINDOW(window) && !gtk_widget_in_destruction(window)) {
          g_object_set_data(G_OBJECT(window), kGtk4PopoverContentFixedKey, nullptr);
        }
      }
      GtkWidget* to_unparent = popover;
      g_object_remove_weak_pointer(G_OBJECT(popover), reinterpret_cast<gpointer*>(&popover));
      popover = nullptr;
      if (gtk_widget_get_parent(to_unparent)) {
        gtk_widget_unparent(to_unparent);
      }
    }
    if (parent_anchor) {
      g_object_remove_weak_pointer(G_OBJECT(parent_anchor),
                                   reinterpret_cast<gpointer*>(&parent_anchor));
      parent_anchor = nullptr;
    }
    programmatic_close = false;
  }

  static void OnOwnerDestroy(GtkWidget*, gpointer data) {
    if (auto* self = static_cast<Gtk4WaylandPopoverState*>(data)) {
      self->Dismiss(/*restore_child_to_window=*/false);
    }
  }

  static void OnMap(GtkWidget*, gpointer data) {
    if (auto* self = static_cast<Gtk4WaylandPopoverState*>(data)) {
      self->ApplyInputRegion();
    }
  }

  static void OnClosed(GtkPopover*, gpointer data) {
    auto* self = static_cast<Gtk4WaylandPopoverState*>(data);
    if (!self || self->programmatic_close || !self->light_dismiss || !self->window ||
        gtk_widget_in_destruction(self->window)) {
      return;
    }
    gpointer id_data = g_object_get_data(G_OBJECT(self->window), kWindowIdKey);
    if (!id_data) {
      return;
    }
    const WindowId id = static_cast<WindowId>(reinterpret_cast<uintptr_t>(id_data));
    if (id != IdAllocator::kInvalidId) {
      detail::EmitObservedWindowEvent(WindowDismissRequestedEvent(id));
    }
  }
};

void DestroyGtk4WaylandPopoverState(gpointer data) {
  delete static_cast<Gtk4WaylandPopoverState*>(data);
}

Gtk4WaylandPopoverState* GetGtk4WaylandPopoverState(GtkWidget* widget) {
  if (!widget || !GTK_IS_WINDOW(widget)) {
    return nullptr;
  }
  return static_cast<Gtk4WaylandPopoverState*>(
      g_object_get_data(G_OBJECT(widget), kGtk4WaylandPopoverKey));
}

}  // namespace

class Window::Impl {
 public:
  explicit Impl(GtkWidget* widget, WindowId window_id) : widget_(widget), id_(window_id) {
    if (widget_) {
      g_object_add_weak_pointer(G_OBJECT(widget_), reinterpret_cast<gpointer*>(&widget_));
      map_handler_id_ = g_signal_connect(widget_, "map", G_CALLBACK(OnMap), this);
      if (window_id != IdAllocator::kInvalidId) {
        window_css_class_ = "nativeapi-win-" + std::to_string(window_id);
        gtk_widget_add_css_class(widget_, window_css_class_.c_str());
      }
    }
  }

  ~Impl() {
    StopModifierMonitoring();
    for (auto& entry : saved_focus_) {
      if (entry.second && *entry.second) {
        g_object_remove_weak_pointer(G_OBJECT(*entry.second),
                                     reinterpret_cast<gpointer*>(entry.second.get()));
      }
    }
    saved_focus_.clear();
    RemoveDisplayProvider(bg_css_provider_, bg_css_display_);
    RemoveDisplayProvider(titlebar_css_provider_, titlebar_css_display_);
    if (widget_) {
      if (map_handler_id_ && g_signal_handler_is_connected(widget_, map_handler_id_)) {
        g_signal_handler_disconnect(widget_, map_handler_id_);
      }
      g_object_remove_weak_pointer(G_OBJECT(widget_), reinterpret_cast<gpointer*>(&widget_));
    }
  }

  void StopModifierMonitoring() {
    if (modifier_keyboard_) {
      if (modifier_state_handler_id_ &&
          g_signal_handler_is_connected(modifier_keyboard_, modifier_state_handler_id_)) {
        g_signal_handler_disconnect(modifier_keyboard_, modifier_state_handler_id_);
      }
      if (caps_lock_handler_id_ &&
          g_signal_handler_is_connected(modifier_keyboard_, caps_lock_handler_id_)) {
        g_signal_handler_disconnect(modifier_keyboard_, caps_lock_handler_id_);
      }
      g_object_remove_weak_pointer(G_OBJECT(modifier_keyboard_),
                                   reinterpret_cast<gpointer*>(&modifier_keyboard_));
      modifier_keyboard_ = nullptr;
    }
    modifier_state_handler_id_ = 0;
    caps_lock_handler_id_ = 0;
    if (widget_ && modifier_active_handler_id_ &&
        g_signal_handler_is_connected(widget_, modifier_active_handler_id_)) {
      g_signal_handler_disconnect(widget_, modifier_active_handler_id_);
    }
    modifier_active_handler_id_ = 0;
    modifier_owner_ = nullptr;
    has_observed_modifiers_ = false;
  }

  GdkDevice* modifier_keyboard_ = nullptr;
  gulong modifier_state_handler_id_ = 0;
  gulong caps_lock_handler_id_ = 0;
  gulong modifier_active_handler_id_ = 0;
  Window* modifier_owner_ = nullptr;
  uint32_t last_observed_modifiers_ = 0;
  bool has_observed_modifiers_ = false;
  std::unordered_map<WindowFocusId, std::unique_ptr<GtkWidget*>> saved_focus_;
  WindowFocusId next_focus_id_ = 1;

  void RemoveDisplayProvider(GtkCssProvider*& provider, GdkDisplay*& display) {
    if (provider) {
      if (display && GDK_IS_DISPLAY(display)) {
        gtk_style_context_remove_provider_for_display(display, GTK_STYLE_PROVIDER(provider));
      }
      g_object_unref(provider);
      provider = nullptr;
    }
    if (display) {
      g_object_remove_weak_pointer(G_OBJECT(display), reinterpret_cast<gpointer*>(&display));
      display = nullptr;
    }
  }

  bool EnsureDisplayProvider(GtkCssProvider*& provider, GdkDisplay*& display, guint priority) {
    if (!widget_ || !GTK_IS_WIDGET(widget_)) {
      return false;
    }
    if (provider) {
      return true;
    }
    GdkDisplay* widget_display = gtk_widget_get_display(widget_);
    if (!widget_display) {
      widget_display = gdk_display_get_default();
    }
    if (!widget_display) {
      return false;
    }
    provider = gtk_css_provider_new();
    display = widget_display;
    g_object_add_weak_pointer(G_OBJECT(display), reinterpret_cast<gpointer*>(&display));
    gtk_style_context_add_provider_for_display(display, GTK_STYLE_PROVIDER(provider), priority);
    return true;
  }

  void SyncHeaderBar() {
    if (!widget_ || !GTK_IS_WINDOW(widget_)) {
      return;
    }
    GtkWindow* win = GTK_WINDOW(widget_);
    const bool undecorated = gtk_window_get_decorated(win) == FALSE;
    if (undecorated) {
      if (gtk_window_get_titlebar(win) != nullptr) {
        gtk_window_set_titlebar(win, nullptr);
      }
      return;
    }
    if (title_bar_style_ == TitleBarStyle::Hidden) {
      // Keep GTK 4 CSD decorations enabled (rounded corners, native drop shadow,
      // 1px border, and interactive resize edges on Wayland) while hiding the
      // titlebar band itself by installing an invisible empty titlebar widget.
      GtkWidget* existing = gtk_window_get_titlebar(win);
      if (!existing || !g_object_get_data(G_OBJECT(existing), "NativeAPIHiddenTitleBar")) {
        GtkWidget* empty = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_set_visible(empty, FALSE);
        g_object_set_data(G_OBJECT(empty), "NativeAPIHiddenTitleBar", GINT_TO_POINTER(1));
        gtk_window_set_titlebar(win, empty);
      }
      return;
    }

    GtkWidget* titlebar = gtk_window_get_titlebar(win);
    if (titlebar && g_object_get_data(G_OBJECT(titlebar), "NativeAPIHiddenTitleBar")) {
      gtk_window_set_titlebar(win, nullptr);
      titlebar = nullptr;
    }
    if (!titlebar && (linux_gtk::HasLibadwaita() || has_titlebar_colors_)) {
      titlebar = gtk_header_bar_new();
      gtk_window_set_titlebar(win, titlebar);
    }
    if (titlebar && GTK_IS_HEADER_BAR(titlebar)) {
      gtk_header_bar_set_show_title_buttons(GTK_HEADER_BAR(titlebar),
                                            control_buttons_visible_ ? TRUE : FALSE);
    }
  }

  GdkSurface* Surface() const {
    if (!widget_ || !gtk_widget_get_realized(widget_)) {
      return nullptr;
    }
    return gtk_native_get_surface(GTK_NATIVE(widget_));
  }

  void ApplyPendingOnMap() {
    GdkSurface* surface = Surface();
    if (!surface) {
      return;
    }
#ifdef GDK_WINDOWING_X11
    if (has_pending_position_ && GDK_IS_X11_SURFACE(surface)) {
      GdkDisplay* display = gdk_surface_get_display(surface);
      ::Display* xdisplay = gdk_x11_display_get_xdisplay(display);
      ::Window xid = gdk_x11_surface_get_xid(surface);
      const int scale = std::max(1, gtk_widget_get_scale_factor(widget_));
      if (xdisplay && xid) {
        XMoveWindow(xdisplay, xid, static_cast<int>(std::lround(pending_position_.x * scale)),
                    static_cast<int>(std::lround(pending_position_.y * scale)));
        XFlush(xdisplay);
      }
      has_pending_position_ = false;
    }
    if (always_on_top_) SendNetWmState(surface, true, "_NET_WM_STATE_ABOVE");
    if (always_on_bottom_) SendNetWmState(surface, true, "_NET_WM_STATE_BELOW");
    if (visible_on_all_workspaces_) SendNetWmState(surface, true, "_NET_WM_STATE_STICKY");
    if (!visible_in_taskbar_) SendNetWmState(surface, true, "_NET_WM_STATE_SKIP_TASKBAR");
    if (max_size_.width > 0 || aspect_ratio_ > 0.0) {
      ApplyX11SizeHints(widget_, max_size_, aspect_ratio_);
    }
#endif
    ApplyFocusPolicy();
    ApplyInputRegion();
  }

  void ApplyFocusPolicy() {
    if (!widget_ || !GTK_IS_WIDGET(widget_)) {
      return;
    }
    const bool allow_focus = !non_activating_ && focusable_;
    gtk_widget_set_can_focus(widget_, allow_focus ? TRUE : FALSE);
#ifdef GDK_WINDOWING_X11
    GdkSurface* surface = Surface();
    if (surface && GDK_IS_X11_SURFACE(surface)) {
      GdkDisplay* display = gdk_surface_get_display(surface);
      ::Display* xdisplay = gdk_x11_display_get_xdisplay(display);
      ::Window xid = gdk_x11_surface_get_xid(surface);
      if (xdisplay && xid) {
        XWMHints* hints = XGetWMHints(xdisplay, xid);
        if (!hints) {
          hints = XAllocWMHints();
        }
        if (hints) {
          hints->flags |= InputHint;
          hints->input = allow_focus ? True : False;
          XSetWMHints(xdisplay, xid, hints);
          XFree(hints);
        }
        if (!allow_focus) {
          Atom user_time = XInternAtom(xdisplay, "_NET_WM_USER_TIME", False);
          unsigned long zero = 0;
          XChangeProperty(xdisplay, xid, user_time, XA_CARDINAL, 32, PropModeReplace,
                          reinterpret_cast<const unsigned char*>(&zero), 1);
        }
        XFlush(xdisplay);
      }
    }
#endif
  }

  void ApplyInputRegion() {
    GdkSurface* surface = Surface();
    if (!surface) {
      return;
    }
    if (ignore_mouse_events_) {
      cairo_region_t* empty = cairo_region_create();
      gdk_surface_set_input_region(surface, empty);
      cairo_region_destroy(empty);
    } else if (input_shape_) {
      if (cairo_region_t* region = BuildPolygonRegion(input_shape_)) {
        gdk_surface_set_input_region(surface, region);
        cairo_region_destroy(region);
      }
    } else {
      gdk_surface_set_input_region(surface, nullptr);
    }
  }

  static void OnOwnerDestroy(GtkWidget*, gpointer data) {
    if (auto* self = static_cast<Gtk4WaylandPopoverState*>(data)) {
      self->Dismiss(/*restore_child_to_window=*/false);
    }
  }

  static void OnMap(GtkWidget*, gpointer data) {
    static_cast<Impl*>(data)->ApplyPendingOnMap();
  }

  GtkWidget* widget_ = nullptr;
  WindowId id_ = IdAllocator::kInvalidId;
  gulong map_handler_id_ = 0;
  std::string window_css_class_;
  GtkCssProvider* bg_css_provider_ = nullptr;
  GdkDisplay* bg_css_display_ = nullptr;
  GtkCssProvider* titlebar_css_provider_ = nullptr;
  GdkDisplay* titlebar_css_display_ = nullptr;
  bool has_titlebar_colors_ = false;

  Size min_size_{0, 0};
  Size max_size_{0, 0};
  double aspect_ratio_ = 0.0;
  bool ShouldUseWaylandPopover() const {
    if (!widget_ || !GTK_IS_WINDOW(widget_) || !non_activating_) {
      return false;
    }
    if (gtk_window_get_decorated(GTK_WINDOW(widget_)) != FALSE) {
      return false;
    }
    GtkWindow* parent = gtk_window_get_transient_for(GTK_WINDOW(widget_));
    if (!parent || !GTK_IS_WINDOW(parent) || !gtk_widget_get_visible(GTK_WIDGET(parent)) ||
        gtk_window_get_child(parent) == nullptr) {
      return false;
    }
#ifdef GDK_WINDOWING_WAYLAND
    GdkDisplay* display = gtk_widget_get_display(GTK_WIDGET(parent));
    return display && GDK_IS_WAYLAND_DISPLAY(display);
#else
    return false;
#endif
  }

  bool PresentAsWaylandPopover() {
    if (!ShouldUseWaylandPopover()) {
      return false;
    }
    GtkWindow* owner_window = GTK_WINDOW(widget_);
    GtkWindow* parent_window = gtk_window_get_transient_for(owner_window);
    auto* state = GetGtk4WaylandPopoverState(widget_);
    if (!state) {
      state = new Gtk4WaylandPopoverState(widget_);
      g_object_set_data_full(G_OBJECT(widget_), kGtk4WaylandPopoverKey, state,
                             DestroyGtk4WaylandPopoverState);
    }
    const auto* ld = static_cast<Gtk4LightDismissState*>(
        g_object_get_data(G_OBJECT(widget_), kGtk4LightDismissKey));
    const bool light_dismiss = ld && ld->enabled;
    int w = requested_width_;
    int h = requested_height_;
    if (w <= 0 || h <= 0) {
      gtk_window_get_default_size(owner_window, &w, &h);
    }
    return state->Present(owner_window, parent_window, /*allow_focus=*/!non_activating_ && focusable_,
                          ignore_mouse_events_, light_dismiss, pending_position_,
                          std::max(1, w), std::max(1, h));
  }

  void SyncWaylandPopoverGeometry() {
    auto* state = GetGtk4WaylandPopoverState(widget_);
    if (!state || !state->popover) {
      return;
    }
    GtkWindow* parent_window = gtk_window_get_transient_for(GTK_WINDOW(widget_));
    state->screen_pos = pending_position_;
    if (requested_width_ > 0) state->width = requested_width_;
    if (requested_height_ > 0) state->height = requested_height_;
    state->UpdateGeometry(parent_window);
    if (gtk_widget_get_visible(state->popover)) {
      gtk_popover_present(GTK_POPOVER(state->popover));
    }
  }

  Point pending_position_{0, 0};
  bool has_pending_position_ = false;
  int requested_width_ = 0;
  int requested_height_ = 0;

  bool movable_ = true;
  bool minimizable_ = true;
  bool maximizable_ = true;
  bool full_screenable_ = true;
  bool control_buttons_visible_ = true;
  bool always_on_top_ = false;
  bool always_on_bottom_ = false;
  bool non_activating_ = false;
  bool focusable_ = true;
  bool visible_on_all_workspaces_ = false;
  bool visible_in_taskbar_ = true;
  bool ignore_mouse_events_ = false;
  bool forward_mouse_events_ = false;
  bool has_shadow_ = true;
  bool keyboard_grabbed_ = false;
  TitleBarStyle title_bar_style_ = TitleBarStyle::Normal;
  Color background_color_{0, 0, 0, 0};
  std::shared_ptr<WindowShape> shape_;
  std::shared_ptr<WindowShape> input_shape_;
};

constexpr const char* kGtk4LastInputKey = "NativeAPIGtk4LastInput";

struct Gtk4LastInputState {
  GdkDevice* device = nullptr;
  int button = 1;
  double surface_x = 0.0;
  double surface_y = 0.0;
  guint32 timestamp = GDK_CURRENT_TIME;

  ~Gtk4LastInputState() { SetDevice(nullptr); }

  void SetDevice(GdkDevice* next) {
    if (device == next) return;
    if (device) {
      g_object_remove_weak_pointer(G_OBJECT(device), reinterpret_cast<gpointer*>(&device));
    }
    device = next;
    if (device) {
      g_object_add_weak_pointer(G_OBJECT(device), reinterpret_cast<gpointer*>(&device));
    }
  }

  static void OnPressed(GtkGestureClick* gesture, gint, gdouble x, gdouble y, gpointer data) {
    auto* self = static_cast<Gtk4LastInputState*>(data);
    if (!self) return;
    GdkEvent* event = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(gesture));
    GdkDevice* dev = gtk_gesture_get_device(GTK_GESTURE(gesture));
    if (!dev && event) {
      dev = gdk_event_get_device(event);
    }
    self->SetDevice(dev);
    self->button = static_cast<int>(gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture)));
    self->timestamp =
        event ? gdk_event_get_time(event)
              : gtk_event_controller_get_current_event_time(GTK_EVENT_CONTROLLER(gesture));
    double sx = x;
    double sy = y;
    if (!event || !gdk_event_get_position(event, &sx, &sy)) {
      GtkWidget* widget = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
      GtkNative* native = widget ? gtk_widget_get_native(widget) : nullptr;
      double nx = 0.0;
      double ny = 0.0;
      if (native) {
        gtk_native_get_surface_transform(native, &nx, &ny);
      }
      sx = x + nx;
      sy = y + ny;
    }
    self->surface_x = sx;
    self->surface_y = sy;
  }
};

static void DestroyGtk4LastInputState(gpointer data) {
  delete static_cast<Gtk4LastInputState*>(data);
}

static bool ResolveGtk4DragInput(GtkWidget* widget,
                                 GdkSurface* surface,
                                 GdkDevice** out_device,
                                 int* out_button,
                                 double* out_x,
                                 double* out_y,
                                 guint32* out_timestamp) {
  auto* state = widget ? static_cast<Gtk4LastInputState*>(
                             g_object_get_data(G_OBJECT(widget), kGtk4LastInputKey))
                       : nullptr;
  if (state && state->device) {
    *out_device = state->device;
    *out_button = state->button;
    *out_x = state->surface_x;
    *out_y = state->surface_y;
    *out_timestamp = state->timestamp;
    if (gdk_device_get_source(state->device) != GDK_SOURCE_TOUCHSCREEN) {
      double px = 0.0;
      double py = 0.0;
      if (gdk_surface_get_device_position(surface, state->device, &px, &py, nullptr)) {
        *out_x = px;
        *out_y = py;
      }
    }
    return true;
  }

  GdkDisplay* display = gdk_surface_get_display(surface);
  GdkSeat* seat = display ? gdk_display_get_default_seat(display) : nullptr;
  GdkDevice* dev = seat ? gdk_seat_get_pointer(seat) : nullptr;
  if (!dev && seat) {
    GList* touches = gdk_seat_get_devices(seat, GDK_SEAT_CAPABILITY_TOUCH);
    if (touches) {
      dev = GDK_DEVICE(touches->data);
      g_list_free(touches);
    }
  }
  if (!dev) return false;
  double x = 0.0;
  double y = 0.0;
  gdk_surface_get_device_position(surface, dev, &x, &y, nullptr);
  *out_device = dev;
  *out_button = 1;
  *out_x = x;
  *out_y = y;
  *out_timestamp = GDK_CURRENT_TIME;
  return true;
}

static void RefreshGtk4Properties(GtkWidget* widget, GParamSpec*, gpointer) {
  if (!widget || !GTK_IS_WINDOW(widget) || gtk_widget_in_destruction(widget)) {
    return;
  }
  Window wrapper(static_cast<void*>(widget));
  detail::WindowPropertyDispatch::Refresh(wrapper);
  detail::WindowPropertyDispatch::RefreshOcclusion(wrapper);
}

static void ObserveGtk4WindowProperties(GtkWidget* widget) {
  static const char* kObservedKey = "NativeAPIGtk4PropertiesObserved";
  if (!widget || !GTK_IS_WINDOW(widget) || g_object_get_data(G_OBJECT(widget), kObservedKey)) {
    return;
  }
  g_object_set_data(G_OBJECT(widget), kObservedKey, GINT_TO_POINTER(1));
  for (const char* prop : {"notify::title", "notify::resizable", "notify::decorated",
                           "notify::deletable", "notify::visible", "notify::maximized",
                           "notify::fullscreened", "notify::transient-for", "notify::opacity"}) {
    g_signal_connect(widget, prop, G_CALLBACK(RefreshGtk4Properties), nullptr);
  }
  auto* input_state = new Gtk4LastInputState();
  g_object_set_data_full(G_OBJECT(widget), kGtk4LastInputKey, input_state,
                         DestroyGtk4LastInputState);
  GtkGesture* press_tracker = gtk_gesture_click_new();
  gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(press_tracker), 0);
  gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(press_tracker),
                                             GTK_PHASE_CAPTURE);
  g_signal_connect(press_tracker, "pressed", G_CALLBACK(Gtk4LastInputState::OnPressed),
                   input_state);
  gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(press_tracker));
}

static void AttachGtk4RegistryCleanup(GtkWidget* widget, WindowId id) {
  static const char* kRegistryCleanupKey = "NativeAPIRegistryCleanup";
  if (!widget || id == IdAllocator::kInvalidId ||
      g_object_get_data(G_OBJECT(widget), kRegistryCleanupKey)) {
    return;
  }
  g_object_set_data(G_OBJECT(widget), kRegistryCleanupKey, GINT_TO_POINTER(1));
  g_signal_connect(widget, "destroy",
                   G_CALLBACK(+[](GtkWidget*, gpointer data) {
                     const WindowId window_id =
                         static_cast<WindowId>(reinterpret_cast<uintptr_t>(data));
                     if (window_id != IdAllocator::kInvalidId) {
                       WindowRegistry::GetInstance().Remove(window_id);
                     }
                   }),
                   reinterpret_cast<gpointer>(static_cast<uintptr_t>(id)));
}

Window::Window() : Window(nullptr) {}

Window::Window(void* native_window) {
  if (!gdk_display_get_default()) {
    linux_gtk::InitCheck();
  }
  if (gdk_display_get_default()) {
    linux_gtk::TryInitLibadwaita();
  }
  GtkWidget* widget = nullptr;
  bool created_new_window = false;
  if (native_window && GTK_IS_WINDOW(native_window)) {
    widget = GTK_WIDGET(native_window);
  } else if (gdk_display_get_default()) {
    GApplication* def_app = g_application_get_default();
    if (def_app && GTK_IS_APPLICATION(def_app)) {
      if (g_application_get_is_registered(def_app) && !g_application_get_is_remote(def_app)) {
        widget = gtk_application_window_new(GTK_APPLICATION(def_app));
        if (widget && gtk_application_get_menubar(GTK_APPLICATION(def_app)) != nullptr) {
          gtk_application_window_set_show_menubar(GTK_APPLICATION_WINDOW(widget), TRUE);
        }
      } else if (!g_application_get_is_registered(def_app)) {
        // GTK 4 rejects gtk_application_window_new() before GApplication::startup
        // has been emitted. Create an unattached GtkApplicationWindow now and
        // attach it on startup so callers can still configure the GApplication
        // before Run() and retain menubar support.
        widget = GTK_WIDGET(g_object_new(GTK_TYPE_APPLICATION_WINDOW, nullptr));
        if (widget) {
          RegisterPendingAppWindow(def_app, widget);
        }
      } else {
        widget = gtk_window_new();
      }
    } else {
      widget = gtk_window_new();
    }
    if (widget) {
      created_new_window = true;
      gtk_window_set_default_size(GTK_WINDOW(widget), 800, 600);
    } else {
      NATIVEAPI_LOG_ERROR("Window", "Failed to create GTK window");
    }
  } else if (!native_window) {
    NATIVEAPI_LOG_ERROR("Window", "No display available for window creation");
  }

  WindowId allocated_id = IdAllocator::kInvalidId;
  if (widget) {
    gpointer existing_id = g_object_get_data(G_OBJECT(widget), kWindowIdKey);
    if (!existing_id) {
      WindowId id = IdAllocator::Allocate<Window>();
      if (id != IdAllocator::kInvalidId) {
        g_object_set_data(G_OBJECT(widget), kWindowIdKey,
                          reinterpret_cast<gpointer>(static_cast<uintptr_t>(id)));
      }
      allocated_id = id;
    } else {
      allocated_id = static_cast<WindowId>(reinterpret_cast<uintptr_t>(existing_id));
    }
  }

  pimpl_ = std::make_unique<Impl>(widget, allocated_id);
  AttachGtk4RegistryCleanup(widget, allocated_id);
  if (created_new_window) {
    pimpl_->SyncHeaderBar();
  }
  ObserveGtk4WindowProperties(widget);
  detail::WindowPropertyDispatch::Refresh(*this);
  detail::WindowPropertyDispatch::RefreshOcclusion(*this);
}

Window::~Window() { ShutdownEmitter(); }

WindowNumber Window::GetNativeNumber() const { return 0; }

WindowId Window::GetId() const {
  if (pimpl_->id_ != IdAllocator::kInvalidId) {
    return pimpl_->id_;
  }
  if (pimpl_->widget_) {
    gpointer data = g_object_get_data(G_OBJECT(pimpl_->widget_), kWindowIdKey);
    if (data) {
      return static_cast<WindowId>(reinterpret_cast<uintptr_t>(data));
    }
  }
  return IdAllocator::kInvalidId;
}

void Window::Focus() {
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    gtk_window_present(GTK_WINDOW(pimpl_->widget_));
  }
}

void Window::Blur() {
  // GTK 4 / Wayland does not provide a direct window blur operation.
}

bool Window::IsFocused() const {
  return pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_) &&
         gtk_window_is_active(GTK_WINDOW(pimpl_->widget_)) != FALSE;
}

static uint32_t ReadGtk4Modifiers(GtkWidget* widget) {
  GdkDisplay* display = widget ? gtk_widget_get_display(widget) : gdk_display_get_default();
  if (!display) {
    return 0;
  }
  GdkSeat* seat = gdk_display_get_default_seat(display);
  GdkDevice* keyboard = seat ? gdk_seat_get_keyboard(seat) : nullptr;
  if (!keyboard) {
    return 0;
  }
  const GdkModifierType state = gdk_device_get_modifier_state(keyboard);
  uint32_t mods = 0;
  if (state & GDK_SHIFT_MASK) mods |= static_cast<uint32_t>(ModifierKey::Shift);
  if (state & GDK_CONTROL_MASK) mods |= static_cast<uint32_t>(ModifierKey::Ctrl);
  if (state & GDK_ALT_MASK) mods |= static_cast<uint32_t>(ModifierKey::Alt);
  if (state & (GDK_SUPER_MASK | GDK_META_MASK)) mods |= static_cast<uint32_t>(ModifierKey::Meta);
  if ((state & GDK_LOCK_MASK) || gdk_device_get_caps_lock_state(keyboard)) {
    mods |= static_cast<uint32_t>(ModifierKey::CapsLock);
  }
  if (gdk_device_get_num_lock_state(keyboard)) {
    mods |= static_cast<uint32_t>(ModifierKey::NumLock);
  }
  if (gdk_device_get_scroll_lock_state(keyboard)) {
    mods |= static_cast<uint32_t>(ModifierKey::ScrollLock);
  }
  return mods;
}

uint32_t Window::GetCurrentModifiers() const {
  return ReadGtk4Modifiers(pimpl_->widget_);
}

bool Window::IsCapsLockOn() const {
  return (ReadGtk4Modifiers(pimpl_->widget_) & static_cast<uint32_t>(ModifierKey::CapsLock)) != 0;
}

void Window::StartModifierObservation() {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) || pimpl_->modifier_owner_) {
    return;
  }
  GdkDisplay* display = gtk_widget_get_display(pimpl_->widget_);
  if (!display) {
    display = gdk_display_get_default();
  }
  GdkSeat* seat = display ? gdk_display_get_default_seat(display) : nullptr;
  GdkDevice* keyboard = seat ? gdk_seat_get_keyboard(seat) : nullptr;
  pimpl_->modifier_owner_ = this;
  pimpl_->last_observed_modifiers_ = ReadGtk4Modifiers(pimpl_->widget_);
  pimpl_->has_observed_modifiers_ = true;

  auto on_change = +[](GObject*, GParamSpec*, gpointer data) {
    auto* impl = static_cast<Window::Impl*>(data);
    if (!impl || !impl->modifier_owner_ || !impl->widget_) {
      return;
    }
    const uint32_t mods = ReadGtk4Modifiers(impl->widget_);
    if (!impl->has_observed_modifiers_ || mods != impl->last_observed_modifiers_) {
      impl->last_observed_modifiers_ = mods;
      impl->has_observed_modifiers_ = true;
      impl->modifier_owner_->Emit(
          WindowModifiersChangedEvent(impl->modifier_owner_->GetId(), mods));
    }
  };

  if (keyboard) {
    pimpl_->modifier_keyboard_ = keyboard;
    g_object_add_weak_pointer(G_OBJECT(keyboard),
                              reinterpret_cast<gpointer*>(&pimpl_->modifier_keyboard_));
    pimpl_->modifier_state_handler_id_ =
        g_signal_connect(keyboard, "notify::modifier-state", G_CALLBACK(on_change), pimpl_.get());
    pimpl_->caps_lock_handler_id_ =
        g_signal_connect(keyboard, "notify::caps-lock-state", G_CALLBACK(on_change), pimpl_.get());
  }
  pimpl_->modifier_active_handler_id_ =
      g_signal_connect(pimpl_->widget_, "notify::is-active", G_CALLBACK(on_change), pimpl_.get());
}

void Window::StopModifierObservation() {
  if (pimpl_) {
    pimpl_->StopModifierMonitoring();
  }
}

WindowFocusId Window::SaveFocus() {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) {
    return IdAllocator::kInvalidId;
  }
  GtkWidget* focused = gtk_window_get_focus(GTK_WINDOW(pimpl_->widget_));
  if (!focused || focused == pimpl_->widget_) {
    return IdAllocator::kInvalidId;
  }
  WindowFocusId focus_id = pimpl_->next_focus_id_++;
  if (focus_id == IdAllocator::kInvalidId) {
    focus_id = pimpl_->next_focus_id_++;
  }
  auto slot = std::make_unique<GtkWidget*>(focused);
  g_object_add_weak_pointer(G_OBJECT(focused), reinterpret_cast<gpointer*>(slot.get()));
  pimpl_->saved_focus_[focus_id] = std::move(slot);
  return focus_id;
}

void Window::ClearFocus() {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) {
    return;
  }
  gtk_window_set_focus(GTK_WINDOW(pimpl_->widget_), nullptr);
}

bool Window::RestoreFocus(WindowFocusId focus_id) {
  auto it = pimpl_->saved_focus_.find(focus_id);
  if (it == pimpl_->saved_focus_.end()) {
    return false;
  }
  auto slot = std::move(it->second);
  pimpl_->saved_focus_.erase(it);
  GtkWidget* target = slot ? *slot : nullptr;
  if (target) {
    g_object_remove_weak_pointer(G_OBJECT(target), reinterpret_cast<gpointer*>(slot.get()));
  }
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) || !target || !GTK_IS_WIDGET(target)) {
    return false;
  }
  if (GTK_WIDGET(gtk_widget_get_root(target)) != pimpl_->widget_ ||
      !gtk_widget_is_visible(target) || !gtk_widget_is_sensitive(target) ||
      !gtk_widget_get_can_focus(target)) {
    return false;
  }
  gtk_window_set_focus(GTK_WINDOW(pimpl_->widget_), target);
  return gtk_window_get_focus(GTK_WINDOW(pimpl_->widget_)) == target;
}

bool Window::DiscardSavedFocus(WindowFocusId focus_id) {
  auto it = pimpl_->saved_focus_.find(focus_id);
  if (it == pimpl_->saved_focus_.end()) {
    return false;
  }
  if (it->second && *it->second) {
    g_object_remove_weak_pointer(G_OBJECT(*it->second),
                                 reinterpret_cast<gpointer*>(it->second.get()));
  }
  pimpl_->saved_focus_.erase(it);
  return true;
}

bool Window::IsTextComposing() const {
  return false;
}

void Window::Show() {
  if (!pimpl_->widget_) return;
  if (pimpl_->PresentAsWaylandPopover()) {
    return;
  }
  if (pimpl_->non_activating_ || !pimpl_->focusable_) {
    gtk_widget_set_visible(pimpl_->widget_, TRUE);
  } else {
    gtk_window_present(GTK_WINDOW(pimpl_->widget_));
  }
}

void Window::ShowInactive() {
  if (!pimpl_->widget_) return;
  if (pimpl_->PresentAsWaylandPopover()) {
    return;
  }
  gtk_widget_set_visible(pimpl_->widget_, TRUE);
  gtk_widget_queue_resize(pimpl_->widget_);
  gtk_widget_queue_draw(pimpl_->widget_);
}

void Window::Hide() {
  if (!pimpl_->widget_) return;
  if (auto* state = GetGtk4WaylandPopoverState(pimpl_->widget_); state && state->popover) {
    state->Dismiss(/*restore_child_to_window=*/true);
    return;
  }
  gtk_widget_set_visible(pimpl_->widget_, FALSE);
}

bool Window::IsVisible() const {
  if (!pimpl_->widget_) return false;
  if (auto* state = GetGtk4WaylandPopoverState(pimpl_->widget_); state && state->popover) {
    return gtk_widget_get_visible(state->popover) != FALSE;
  }
  return gtk_widget_get_visible(pimpl_->widget_) != FALSE;
}

WindowOcclusionState Window::GetOcclusionState() const {
  if (!IsVisible() || IsMinimized()) {
    return WindowOcclusionState::Occluded;
  }
  return WindowOcclusionState::Visible;
}

bool Window::IsOcclusionStateSupported() { return false; }

void Window::Maximize() {
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_) && pimpl_->maximizable_) {
    gtk_window_maximize(GTK_WINDOW(pimpl_->widget_));
  }
}

void Window::Unmaximize() {
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    gtk_window_unmaximize(GTK_WINDOW(pimpl_->widget_));
  }
}

bool Window::IsMaximized() const {
  return pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_) &&
         gtk_window_is_maximized(GTK_WINDOW(pimpl_->widget_)) != FALSE;
}

void Window::Minimize() {
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_) && pimpl_->minimizable_) {
    gtk_window_minimize(GTK_WINDOW(pimpl_->widget_));
  }
}

void Window::Restore() {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) return;
  if (IsFullScreen()) {
    gtk_window_unfullscreen(GTK_WINDOW(pimpl_->widget_));
  }
  if (IsMaximized()) {
    gtk_window_unmaximize(GTK_WINDOW(pimpl_->widget_));
  }
  gtk_window_present(GTK_WINDOW(pimpl_->widget_));
}

bool Window::IsMinimized() const {
  GdkSurface* surface = pimpl_->Surface();
  if (!surface || !GDK_IS_TOPLEVEL(surface)) {
    return false;
  }
  return (gdk_toplevel_get_state(GDK_TOPLEVEL(surface)) & GDK_TOPLEVEL_STATE_MINIMIZED) != 0;
}

void Window::SetFullScreen(bool is_full_screen) {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) return;
  if (is_full_screen) {
    if (pimpl_->full_screenable_) {
      gtk_window_fullscreen(GTK_WINDOW(pimpl_->widget_));
    }
  } else {
    gtk_window_unfullscreen(GTK_WINDOW(pimpl_->widget_));
  }
}

bool Window::IsFullScreen() const {
  return pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_) &&
         gtk_window_is_fullscreen(GTK_WINDOW(pimpl_->widget_)) != FALSE;
}

void Window::SetBounds(Rectangle bounds) {
  SetPosition({bounds.x, bounds.y});
  SetSize({bounds.width, bounds.height}, false);
}

Rectangle Window::GetBounds() const {
  Point pos = GetPosition();
  Size size = GetSize();
  return {pos.x, pos.y, size.width, size.height};
}

void Window::SetSize(Size size, bool /*animate*/) {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) return;
  const int w = std::max(1, static_cast<int>(std::lround(size.width)));
  const int h = std::max(1, static_cast<int>(std::lround(size.height)));
  pimpl_->requested_width_ = w;
  pimpl_->requested_height_ = h;
  linux_shadow::NoteRequestedSize(pimpl_->widget_, w, h);
  gtk_window_set_default_size(GTK_WINDOW(pimpl_->widget_), w, h);
  pimpl_->SyncWaylandPopoverGeometry();
}

Size Window::GetSize() const {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) {
    return {0, 0};
  }
  if (auto* surface = GetGtk4SolidFrame(pimpl_->widget_)) {
    return {static_cast<double>(gdk_surface_get_width(surface)),
            static_cast<double>(gdk_surface_get_height(surface))};
  }
  int w = gtk_widget_get_width(pimpl_->widget_);
  int h = gtk_widget_get_height(pimpl_->widget_);
  if (w <= 0 || h <= 0) {
    gtk_window_get_default_size(GTK_WINDOW(pimpl_->widget_), &w, &h);
  }
  return {static_cast<double>(std::max(0, w)), static_cast<double>(std::max(0, h))};
}

void Window::SetContentSize(Size size) { SetSize(size, false); }

Size Window::GetContentSize() const {
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    if (GtkWidget* child = gtk_window_get_child(GTK_WINDOW(pimpl_->widget_))) {
      const int w = gtk_widget_get_width(child);
      const int h = gtk_widget_get_height(child);
      if (w > 0 && h > 0) {
        return {static_cast<double>(w), static_cast<double>(h)};
      }
    }
  }
  return GetSize();
}

void Window::SetContentBounds(Rectangle bounds) { SetBounds(bounds); }

Rectangle Window::GetContentBounds() const { return GetBounds(); }

Point Window::ClientToScreen(Point client_point) const {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) ||
      gtk_widget_in_destruction(pimpl_->widget_)) {
    return {0.0, 0.0};
  }
  const Point origin = GetPosition();
  const EdgeInsets csd = GetGtk4ClientInsets(pimpl_->widget_);
  return {origin.x + csd.left + client_point.x, origin.y + csd.top + client_point.y};
}

Point Window::ScreenToClient(Point screen_point) const {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) ||
      gtk_widget_in_destruction(pimpl_->widget_)) {
    return {0.0, 0.0};
  }
  const Point origin = GetPosition();
  const EdgeInsets csd = GetGtk4ClientInsets(pimpl_->widget_);
  return {screen_point.x - origin.x - csd.left, screen_point.y - origin.y - csd.top};
}

EdgeInsets Window::GetFrameInsets() const {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) ||
      gtk_widget_in_destruction(pimpl_->widget_)) {
    return {0.0, 0.0, 0.0, 0.0};
  }
  EdgeInsets insets = GetGtk4ClientInsets(pimpl_->widget_);
  if (insets.top == 0.0 && insets.right == 0.0 && insets.bottom == 0.0 && insets.left == 0.0 &&
      gtk_window_get_decorated(GTK_WINDOW(pimpl_->widget_))) {
#ifdef GDK_WINDOWING_X11
    if (GdkSurface* surface = pimpl_->Surface(); surface && GDK_IS_X11_SURFACE(surface)) {
      GetX11NetFrameExtents(surface, pimpl_->widget_, &insets);
    }
#endif
  }
  return insets;
}

void Window::SetMinimumSize(Size size) {
  pimpl_->min_size_ = size;
  if (pimpl_->widget_) {
    const int w = size.width > 0 ? static_cast<int>(std::lround(size.width)) : -1;
    const int h = size.height > 0 ? static_cast<int>(std::lround(size.height)) : -1;
    gtk_widget_set_size_request(pimpl_->widget_, w, h);
  }
}

Size Window::GetMinimumSize() const { return pimpl_->min_size_; }

void Window::SetMaximumSize(Size size) {
  pimpl_->max_size_ = size;
#ifdef GDK_WINDOWING_X11
  ApplyX11SizeHints(pimpl_->widget_, pimpl_->max_size_, pimpl_->aspect_ratio_);
#endif
}

Size Window::GetMaximumSize() const { return pimpl_->max_size_; }

void Window::SetAspectRatio(double aspect_ratio) {
  pimpl_->aspect_ratio_ = aspect_ratio > 0.0 ? aspect_ratio : 0.0;
#ifdef GDK_WINDOWING_X11
  ApplyX11SizeHints(pimpl_->widget_, pimpl_->max_size_, pimpl_->aspect_ratio_);
#endif
}

double Window::GetAspectRatio() const { return pimpl_->aspect_ratio_; }

void Window::SetResizable(bool is_resizable) {
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    gtk_window_set_resizable(GTK_WINDOW(pimpl_->widget_), is_resizable ? TRUE : FALSE);
  }
}

bool Window::IsResizable() const {
  return pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_) &&
         gtk_window_get_resizable(GTK_WINDOW(pimpl_->widget_)) != FALSE;
}

void Window::SetMovable(bool is_movable) { pimpl_->movable_ = is_movable; }
bool Window::IsMovable() const { return pimpl_->movable_; }

void Window::SetMinimizable(bool is_minimizable) {
  pimpl_->minimizable_ = is_minimizable;
  if (pimpl_->widget_) {
    g_object_set_data(G_OBJECT(pimpl_->widget_), "NativeAPIGtk4Minimizable",
                      GINT_TO_POINTER(is_minimizable ? 1 : 2));
  }
  detail::WindowPropertyDispatch::Refresh(*this);
}
bool Window::IsMinimizable() const {
  if (pimpl_->widget_) {
    int v = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(pimpl_->widget_), "NativeAPIGtk4Minimizable"));
    if (v != 0) return v == 1;
  }
  return pimpl_->minimizable_;
}

void Window::SetMaximizable(bool is_maximizable) {
  pimpl_->maximizable_ = is_maximizable;
  if (pimpl_->widget_) {
    g_object_set_data(G_OBJECT(pimpl_->widget_), "NativeAPIGtk4Maximizable",
                      GINT_TO_POINTER(is_maximizable ? 1 : 2));
  }
  detail::WindowPropertyDispatch::Refresh(*this);
}
bool Window::IsMaximizable() const {
  if (pimpl_->widget_) {
    int v = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(pimpl_->widget_), "NativeAPIGtk4Maximizable"));
    if (v != 0) return v == 1;
  }
  return pimpl_->maximizable_;
}

void Window::SetFullScreenable(bool is_full_screenable) {
  pimpl_->full_screenable_ = is_full_screenable;
}
bool Window::IsFullScreenable() const { return pimpl_->full_screenable_; }

void Window::SetClosable(bool is_closable) {
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    gtk_window_set_deletable(GTK_WINDOW(pimpl_->widget_), is_closable ? TRUE : FALSE);
  }
}

bool Window::IsClosable() const {
  return pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_) &&
         gtk_window_get_deletable(GTK_WINDOW(pimpl_->widget_)) != FALSE;
}

void Window::SetWindowControlButtonsVisible(bool is_visible) {
  pimpl_->control_buttons_visible_ = is_visible;
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    GtkWidget* titlebar = gtk_window_get_titlebar(GTK_WINDOW(pimpl_->widget_));
    if (titlebar && GTK_IS_HEADER_BAR(titlebar)) {
      gtk_header_bar_set_show_title_buttons(GTK_HEADER_BAR(titlebar), is_visible ? TRUE : FALSE);
    }
  }
}

bool Window::IsWindowControlButtonsVisible() const { return pimpl_->control_buttons_visible_; }

void Window::SetAlwaysOnTop(bool is_always_on_top) {
  pimpl_->always_on_top_ = is_always_on_top;
  if (is_always_on_top) {
    pimpl_->always_on_bottom_ = false;
  }
  if (pimpl_->widget_) {
    g_object_set_data(G_OBJECT(pimpl_->widget_), "NativeAPIGtk4AlwaysOnTop",
                      GINT_TO_POINTER(is_always_on_top ? 1 : 2));
    if (is_always_on_top) {
      g_object_set_data(G_OBJECT(pimpl_->widget_), "NativeAPIGtk4AlwaysOnBottom",
                        GINT_TO_POINTER(2));
    }
  }
#ifdef GDK_WINDOWING_X11
  if (GdkSurface* surface = pimpl_->Surface()) {
    SendNetWmState(surface, is_always_on_top, "_NET_WM_STATE_ABOVE");
    if (is_always_on_top) {
      SendNetWmState(surface, false, "_NET_WM_STATE_BELOW");
    }
  }
#endif
  detail::WindowPropertyDispatch::Refresh(*this);
}

bool Window::IsAlwaysOnTop() const {
#ifdef GDK_WINDOWING_X11
  if (GdkSurface* surface = pimpl_->Surface(); surface && GDK_IS_X11_SURFACE(surface)) {
    return HasX11NetWmState(surface, "_NET_WM_STATE_ABOVE");
  }
#endif
  if (pimpl_->widget_) {
    int v = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(pimpl_->widget_), "NativeAPIGtk4AlwaysOnTop"));
    if (v != 0) return v == 1;
  }
  return pimpl_->always_on_top_;
}

bool Window::SetLevel(WindowLevel level) {
  if (!pimpl_->widget_) return false;
  SetAlwaysOnTop(level != WindowLevel::Normal);
  g_object_set_data(G_OBJECT(pimpl_->widget_), "NativeAPIGtk4WindowLevel",
                    GINT_TO_POINTER(static_cast<int>(level)));
  return true;
}

WindowLevel Window::GetLevel() const {
  if (!pimpl_->widget_ || !IsAlwaysOnTop()) return WindowLevel::Normal;
  int stored = GPOINTER_TO_INT(
      g_object_get_data(G_OBJECT(pimpl_->widget_), "NativeAPIGtk4WindowLevel"));
  auto level = static_cast<WindowLevel>(stored);
  return level == WindowLevel::Normal ? WindowLevel::Floating : level;
}

void Window::SetAlwaysOnBottom(bool is_always_on_bottom) {
  pimpl_->always_on_bottom_ = is_always_on_bottom;
  if (is_always_on_bottom) {
    pimpl_->always_on_top_ = false;
  }
  if (pimpl_->widget_) {
    g_object_set_data(G_OBJECT(pimpl_->widget_), "NativeAPIGtk4AlwaysOnBottom",
                      GINT_TO_POINTER(is_always_on_bottom ? 1 : 2));
    if (is_always_on_bottom) {
      g_object_set_data(G_OBJECT(pimpl_->widget_), "NativeAPIGtk4AlwaysOnTop",
                        GINT_TO_POINTER(2));
    }
  }
#ifdef GDK_WINDOWING_X11
  if (GdkSurface* surface = pimpl_->Surface()) {
    SendNetWmState(surface, is_always_on_bottom, "_NET_WM_STATE_BELOW");
    if (is_always_on_bottom) {
      SendNetWmState(surface, false, "_NET_WM_STATE_ABOVE");
    }
  }
#endif
  detail::WindowPropertyDispatch::Refresh(*this);
}

bool Window::IsAlwaysOnBottom() const {
#ifdef GDK_WINDOWING_X11
  if (GdkSurface* surface = pimpl_->Surface(); surface && GDK_IS_X11_SURFACE(surface)) {
    return HasX11NetWmState(surface, "_NET_WM_STATE_BELOW");
  }
#endif
  if (pimpl_->widget_) {
    int v = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(pimpl_->widget_), "NativeAPIGtk4AlwaysOnBottom"));
    if (v != 0) return v == 1;
  }
  return pimpl_->always_on_bottom_;
}

bool Window::SetParentWindow(std::shared_ptr<Window> parent) {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) {
    return false;
  }
  if (!parent) {
    gtk_window_set_transient_for(GTK_WINDOW(pimpl_->widget_), nullptr);
    RefreshGtk4LightDismissParent(pimpl_->widget_);
    return true;
  }
  GtkWidget* parent_widget = static_cast<GtkWidget*>(parent->GetNativeObject());
  if (!parent_widget || !GTK_IS_WINDOW(parent_widget) ||
      IsGtk4TransientDescendant(GTK_WINDOW(pimpl_->widget_), GTK_WINDOW(parent_widget))) {
    return false;
  }
  gtk_window_set_transient_for(GTK_WINDOW(pimpl_->widget_), GTK_WINDOW(parent_widget));
  RefreshGtk4LightDismissParent(pimpl_->widget_);
  return true;
}

std::shared_ptr<Window> Window::GetParentWindow() const {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) {
    return nullptr;
  }
  GtkWindow* parent = gtk_window_get_transient_for(GTK_WINDOW(pimpl_->widget_));
  if (!parent) {
    return nullptr;
  }
  gpointer data = g_object_get_data(G_OBJECT(parent), kWindowIdKey);
  if (data) {
    WindowId id = static_cast<WindowId>(reinterpret_cast<uintptr_t>(data));
    if (auto found = WindowManager::GetInstance().Get(id)) {
      return found;
    }
  }
  return std::make_shared<Window>(static_cast<void*>(parent));
}

void Window::SetNonActivating(bool is_non_activating) {
  pimpl_->non_activating_ = is_non_activating;
  pimpl_->ApplyFocusPolicy();
}
bool Window::IsNonActivating() const { return pimpl_->non_activating_; }

bool Window::SetLightDismiss(bool is_light_dismiss) {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) ||
      gtk_widget_in_destruction(pimpl_->widget_)) {
    return false;
  }
  auto* state = static_cast<Gtk4LightDismissState*>(
      g_object_get_data(G_OBJECT(pimpl_->widget_), kGtk4LightDismissKey));
  if (!is_light_dismiss) {
    if (state) {
      state->enabled = false;
      state->DetachAll();
    }
    return true;
  }
  if (!state) {
    state = new Gtk4LightDismissState();
    state->widget = pimpl_->widget_;
    g_object_set_data_full(G_OBJECT(pimpl_->widget_), kGtk4LightDismissKey, state,
                           DestroyGtk4LightDismissState);
  }
  if (!state->enabled) {
    state->enabled = true;
    auto& active = ActiveGtk4LightDismissWindows();
    if (std::find(active.begin(), active.end(), pimpl_->widget_) == active.end()) {
      active.push_back(pimpl_->widget_);
    }
    state->key_controller = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(state->key_controller, GTK_PHASE_CAPTURE);
    g_signal_connect(state->key_controller, "key-pressed",
                     G_CALLBACK(Gtk4LightDismissState::OnKeyPressed), state);
    gtk_widget_add_controller(pimpl_->widget_, state->key_controller);
    state->active_handler_id = g_signal_connect(
        pimpl_->widget_, "notify::is-active",
        G_CALLBACK(Gtk4LightDismissState::OnIsActiveChanged), state);
    state->destroy_handler_id = g_signal_connect(
        pimpl_->widget_, "destroy", G_CALLBACK(Gtk4LightDismissState::OnDestroy), state);
    state->RefreshParentMonitor();
  }
  return true;
}

bool Window::IsLightDismiss() const {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) ||
      gtk_widget_in_destruction(pimpl_->widget_)) {
    return false;
  }
  const auto* state = static_cast<Gtk4LightDismissState*>(
      g_object_get_data(G_OBJECT(pimpl_->widget_), kGtk4LightDismissKey));
  return state && state->enabled;
}

void Window::SetPosition(Point point) {
  pimpl_->pending_position_ = point;
  pimpl_->has_pending_position_ = true;
  SetGtk4StoredPosition(pimpl_->widget_, point);
  pimpl_->SyncWaylandPopoverGeometry();
#ifdef GDK_WINDOWING_X11
  if (GdkSurface* surface = pimpl_->Surface(); surface && GDK_IS_X11_SURFACE(surface)) {
    GdkDisplay* display = gdk_surface_get_display(surface);
    ::Display* xdisplay = gdk_x11_display_get_xdisplay(display);
    ::Window xid = gdk_x11_surface_get_xid(surface);
    const int scale = std::max(1, gtk_widget_get_scale_factor(pimpl_->widget_));
    if (xdisplay && xid) {
      XMoveWindow(xdisplay, xid, static_cast<int>(std::lround(point.x * scale)),
                  static_cast<int>(std::lround(point.y * scale)));
      XFlush(xdisplay);
      pimpl_->has_pending_position_ = false;
    }
  }
#endif
}

Point Window::GetPosition() const {
#ifdef GDK_WINDOWING_X11
  if (GdkSurface* surface = pimpl_->Surface(); surface && GDK_IS_X11_SURFACE(surface)) {
    GdkDisplay* display = gdk_surface_get_display(surface);
    ::Display* xdisplay = gdk_x11_display_get_xdisplay(display);
    ::Window xid = gdk_x11_surface_get_xid(surface);
    if (xdisplay && xid) {
      int rx = 0;
      int ry = 0;
      ::Window child = 0;
      if (XTranslateCoordinates(xdisplay, xid, DefaultRootWindow(xdisplay), 0, 0, &rx, &ry,
                                &child)) {
        const int scale = std::max(1, gtk_widget_get_scale_factor(pimpl_->widget_));
        return {static_cast<double>(rx) / scale, static_cast<double>(ry) / scale};
      }
    }
  }
#endif
  return pimpl_->has_pending_position_ ? pimpl_->pending_position_
                                       : GetGtk4StoredPosition(pimpl_->widget_);
}

void Window::Center() {
  GdkDisplay* display = gdk_display_get_default();
  if (!display) return;
  GListModel* monitors = gdk_display_get_monitors(display);
  if (!monitors || g_list_model_get_n_items(monitors) == 0) return;
  GdkMonitor* monitor = GDK_MONITOR(g_list_model_get_item(monitors, 0));
  if (!monitor) return;
  GdkRectangle geom{};
  gdk_monitor_get_geometry(monitor, &geom);
  g_object_unref(monitor);
  Size sz = GetSize();
  SetPosition({geom.x + (geom.width - sz.width) / 2.0, geom.y + (geom.height - sz.height) / 2.0});
}

void Window::SetTitle(std::string title) {
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    gtk_window_set_title(GTK_WINDOW(pimpl_->widget_), title.c_str());
  }
}

std::string Window::GetTitle() const {
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    const char* title = gtk_window_get_title(GTK_WINDOW(pimpl_->widget_));
    return title ? title : "";
  }
  return "";
}

bool Window::SetTitleBarColors(const Color& background, const Color& foreground) {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) ||
      gtk_widget_in_destruction(pimpl_->widget_)) {
    return false;
  }
  pimpl_->has_titlebar_colors_ = true;
  pimpl_->SyncHeaderBar();
  if (!pimpl_->EnsureDisplayProvider(pimpl_->titlebar_css_provider_, pimpl_->titlebar_css_display_,
                                     GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1)) {
    return false;
  }
  const std::string selector =
      pimpl_->window_css_class_.empty() ? "window" : ("window." + pimpl_->window_css_class_);
  const std::string bg = FormatCssRgba(background);
  const std::string fg = FormatCssRgba(foreground);
  // An explicit solid title bar must not cast the theme's transient shadow
  // over the content. GTK can otherwise drop it on the first resize. Scope
  // this to the per-window provider removed by ResetTitleBarColors().
  const std::string css =
      selector + " headerbar, " + selector + " headerbar.titlebar { background-color: " + bg +
      "; background-image: none; box-shadow: none; color: " + fg + "; } " + selector +
      " headerbar .title, " +
      selector + " headerbar label, " + selector + " headerbar windowcontrols button { color: " +
      fg + "; }";
  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  gtk_css_provider_load_from_data(pimpl_->titlebar_css_provider_, css.c_str(), -1);
  G_GNUC_END_IGNORE_DEPRECATIONS
  return true;
}

bool Window::ResetTitleBarColors() {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) ||
      gtk_widget_in_destruction(pimpl_->widget_)) {
    return false;
  }
  pimpl_->has_titlebar_colors_ = false;
  pimpl_->RemoveDisplayProvider(pimpl_->titlebar_css_provider_, pimpl_->titlebar_css_display_);
  return true;
}

bool Window::SetFrameless(bool is_frameless) {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) {
    return false;
  }
  pimpl_->title_bar_style_ = is_frameless ? TitleBarStyle::Hidden : TitleBarStyle::Normal;
  g_object_set_data(G_OBJECT(pimpl_->widget_), "NativeAPIGtk4TitleBarStyle",
                    GINT_TO_POINTER(static_cast<int>(pimpl_->title_bar_style_) + 1));
  gtk_window_set_decorated(GTK_WINDOW(pimpl_->widget_), is_frameless ? FALSE : TRUE);
  pimpl_->SyncHeaderBar();
  detail::WindowPropertyDispatch::Refresh(*this);
  return true;
}

bool Window::IsFrameless() const {
  return pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_) &&
         gtk_window_get_decorated(GTK_WINDOW(pimpl_->widget_)) == FALSE;
}

void Window::SetTitleBarStyle(TitleBarStyle style) {
  pimpl_->title_bar_style_ = style;
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) return;
  g_object_set_data(G_OBJECT(pimpl_->widget_), "NativeAPIGtk4TitleBarStyle",
                    GINT_TO_POINTER(static_cast<int>(style) + 1));
  // Keep GTK 4 CSD decorations active for TitleBarStyle::Hidden so Wayland
  // windows retain native rounded corners, drop shadow, 1px hairline border,
  // and edge resize handles; SyncHeaderBar hides only the titlebar itself.
  gtk_window_set_decorated(GTK_WINDOW(pimpl_->widget_), TRUE);
  pimpl_->SyncHeaderBar();
  if (auto* state = linux_shadow::Ensure(pimpl_->widget_)) {
    state->enabled = pimpl_->has_shadow_;
    linux_shadow::ApplyCss(pimpl_->widget_, state);
  }
  detail::WindowPropertyDispatch::Refresh(*this);
}

TitleBarStyle Window::GetTitleBarStyle() const {
  if (pimpl_->widget_) {
    int v = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(pimpl_->widget_), "NativeAPIGtk4TitleBarStyle"));
    if (v != 0) return static_cast<TitleBarStyle>(v - 1);
  }
  return pimpl_->title_bar_style_;
}

bool Window::SetContentUnderTitleBar(bool) { return false; }
bool Window::IsContentUnderTitleBar() const { return false; }
bool Window::SetContentProtection(bool) { return false; }
bool Window::IsContentProtected() const { return false; }
bool Window::IsContentProtectionSupported() { return false; }
bool Window::SetCornerPreference(WindowCornerPreference) { return false; }
WindowCornerPreference Window::GetCornerPreference() const {
  return WindowCornerPreference::Default;
}
bool Window::IsCornerPreferenceSupported() { return false; }
bool Window::IsContentUnderTitleBarSupported() { return false; }

void Window::SetHasShadow(bool has_shadow) {
  pimpl_->has_shadow_ = has_shadow;
  if (!pimpl_->widget_) return;
  auto* state = linux_shadow::Ensure(pimpl_->widget_);
  if (state) {
    state->enabled = has_shadow;
    linux_shadow::ApplyCss(pimpl_->widget_, state);
  }
}

bool Window::SetCustomShadow(std::shared_ptr<WindowShadow> shadow) {
  if (!pimpl_->widget_) return false;
  if (shadow) {
    linux_shadow::Configure(pimpl_->widget_, shadow);
  } else if (auto* state = linux_shadow::Get(pimpl_->widget_)) {
    state->custom.reset();
    linux_shadow::ApplyCss(pimpl_->widget_, state);
  }
  return true;
}

std::shared_ptr<WindowShadow> Window::GetCustomShadow() const {
  auto* state = linux_shadow::Get(pimpl_->widget_);
  return state ? state->custom : nullptr;
}

bool Window::HasShadow() const { return pimpl_->has_shadow_; }

void Window::SetOpacity(float opacity) {
  if (pimpl_->widget_) {
    gtk_widget_set_opacity(pimpl_->widget_, std::clamp(static_cast<double>(opacity), 0.0, 1.0));
  }
}

float Window::GetOpacity() const {
  return pimpl_->widget_ ? static_cast<float>(gtk_widget_get_opacity(pimpl_->widget_)) : 1.0f;
}

bool Window::SetVisualEffect(VisualEffect effect) { return effect == VisualEffect::None; }
VisualEffect Window::GetVisualEffect() const { return VisualEffect::None; }
bool Window::IsVisualEffectSupported(VisualEffect effect) { return effect == VisualEffect::None; }

bool Window::SetBrightness(Brightness brightness) {
  if (!pimpl_ || !pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) {
    return false;
  }
  g_object_set_data(G_OBJECT(pimpl_->widget_), "nativeapi-brightness",
                    GINT_TO_POINTER(static_cast<int>(brightness)));
  gtk_widget_remove_css_class(pimpl_->widget_, "nativeapi-brightness-light");
  gtk_widget_remove_css_class(pimpl_->widget_, "nativeapi-brightness-dark");
  if (brightness == Brightness::Light) {
    gtk_widget_add_css_class(pimpl_->widget_, "nativeapi-brightness-light");
  } else if (brightness == Brightness::Dark) {
    gtk_widget_add_css_class(pimpl_->widget_, "nativeapi-brightness-dark");
  }
  return true;
}

Brightness Window::GetBrightness() const {
  if (!pimpl_ || !pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) {
    return Brightness::System;
  }
  int stored = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(pimpl_->widget_), "nativeapi-brightness"));
  if (stored == static_cast<int>(Brightness::Light)) {
    return Brightness::Light;
  }
  if (stored == static_cast<int>(Brightness::Dark)) {
    return Brightness::Dark;
  }
  return Brightness::System;
}

bool Window::IsBrightnessSupported() {
  return true;
}

bool Window::IsStatusBarWindow() const {
  return false;
}

void Window::SetBackgroundColor(const Color& color) {
  pimpl_->background_color_ = color;
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) return;
  if (!pimpl_->EnsureDisplayProvider(pimpl_->bg_css_provider_, pimpl_->bg_css_display_,
                                     GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1)) {
    return;
  }
  const std::string selector =
      pimpl_->window_css_class_.empty() ? "window" : ("window." + pimpl_->window_css_class_);
  const std::string rgba = FormatCssRgba(color);
  const std::string css = selector + ", " + selector + ".background { background-color: " + rgba +
                          "; background-image: none; }";
  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  gtk_css_provider_load_from_data(pimpl_->bg_css_provider_, css.c_str(), -1);
  G_GNUC_END_IGNORE_DEPRECATIONS
}

Color Window::GetBackgroundColor() const { return pimpl_->background_color_; }

void Window::SetVisibleOnAllWorkspaces(bool is_visible_on_all_workspaces) {
  pimpl_->visible_on_all_workspaces_ = is_visible_on_all_workspaces;
#ifdef GDK_WINDOWING_X11
  if (GdkSurface* surface = pimpl_->Surface()) {
    SendNetWmState(surface, is_visible_on_all_workspaces, "_NET_WM_STATE_STICKY");
  }
#endif
}

bool Window::IsVisibleOnAllWorkspaces() const {
#ifdef GDK_WINDOWING_X11
  if (GdkSurface* surface = pimpl_->Surface(); surface && GDK_IS_X11_SURFACE(surface)) {
    return HasX11NetWmState(surface, "_NET_WM_STATE_STICKY");
  }
#endif
  return pimpl_->visible_on_all_workspaces_;
}

void Window::SetVisibleInTaskbar(bool is_visible_in_taskbar) {
  pimpl_->visible_in_taskbar_ = is_visible_in_taskbar;
#ifdef GDK_WINDOWING_X11
  if (GdkSurface* surface = pimpl_->Surface()) {
    SendNetWmState(surface, !is_visible_in_taskbar, "_NET_WM_STATE_SKIP_TASKBAR");
  }
#endif
}

bool Window::IsVisibleInTaskbar() const {
#ifdef GDK_WINDOWING_X11
  if (GdkSurface* surface = pimpl_->Surface(); surface && GDK_IS_X11_SURFACE(surface)) {
    return !HasX11NetWmState(surface, "_NET_WM_STATE_SKIP_TASKBAR");
  }
#endif
  return pimpl_->visible_in_taskbar_;
}

bool Window::SetIgnoreMouseEvents(bool is_ignore_mouse_events, bool forward) {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) ||
      gtk_widget_in_destruction(pimpl_->widget_)) {
    return false;
  }
  if (is_ignore_mouse_events && forward) {
    return false;
  }
  pimpl_->ignore_mouse_events_ = is_ignore_mouse_events;
  pimpl_->forward_mouse_events_ = false;
  pimpl_->ApplyInputRegion();
  if (auto* state = GetGtk4WaylandPopoverState(pimpl_->widget_); state && state->popover) {
    state->ignore_mouse_events = is_ignore_mouse_events;
    gtk_widget_set_can_target(state->popover, is_ignore_mouse_events ? FALSE : TRUE);
    state->ApplyInputRegion();
  }
  return true;
}

bool Window::IsIgnoreMouseEvents() const {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) ||
      gtk_widget_in_destruction(pimpl_->widget_)) {
    return false;
  }
  return pimpl_->ignore_mouse_events_;
}
bool Window::IsMouseMoveForwardingEnabled() const { return pimpl_->forward_mouse_events_; }
bool Window::IsMouseMoveForwardingSupported() { return false; }

void Window::SetFocusable(bool is_focusable) {
  pimpl_->focusable_ = is_focusable;
  pimpl_->ApplyFocusPolicy();
}
bool Window::IsFocusable() const { return pimpl_->focusable_; }

bool Window::ShowSystemMenu(Point position) {
  GdkSurface* surface = pimpl_->Surface();
  if (!surface || !GDK_IS_TOPLEVEL(surface)) {
    return false;
  }
#ifdef GDK_WINDOWING_X11
  if (GDK_IS_X11_SURFACE(surface)) {
    GdkDisplay* display = gdk_surface_get_display(surface);
    ::Display* xdisplay = gdk_x11_display_get_xdisplay(display);
    ::Window xid = gdk_x11_surface_get_xid(surface);
    if (xdisplay && xid) {
      Atom atom = XInternAtom(xdisplay, "_GTK_SHOW_WINDOW_MENU", False);
      const int scale = std::max(1, gtk_widget_get_scale_factor(pimpl_->widget_));
      Point origin = GetPosition();
      XEvent xev{};
      xev.xclient.type = ClientMessage;
      xev.xclient.window = xid;
      xev.xclient.message_type = atom;
      xev.xclient.format = 32;
      xev.xclient.data.l[0] = 0;
      xev.xclient.data.l[1] = static_cast<long>(std::lround((origin.x + position.x) * scale));
      xev.xclient.data.l[2] = static_cast<long>(std::lround((origin.y + position.y) * scale));
      XSendEvent(xdisplay, DefaultRootWindow(xdisplay), False,
                 SubstructureRedirectMask | SubstructureNotifyMask, &xev);
      XFlush(xdisplay);
      return true;
    }
  }
#endif
  return false;
}

bool Window::IsSystemMenuSupported() {
  return linux_gtk::IsX11Display(gdk_display_get_default());
}

bool Window::SetMaximizeButtonBounds(Rectangle) { return false; }
Rectangle Window::GetMaximizeButtonBounds() const { return {0, 0, 0, 0}; }
bool Window::IsMaximizeButtonBoundsSupported() { return false; }

bool Window::PerformTitleBarDoubleClick() {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) || !pimpl_->maximizable_) {
    return false;
  }
  if (IsMaximized()) {
    Unmaximize();
  } else {
    Maximize();
  }
  return true;
}

void Window::StartDragging() {
  GdkSurface* surface = pimpl_->Surface();
  if (!surface || !GDK_IS_TOPLEVEL(surface) || !pimpl_->movable_) return;
  GdkDevice* device = nullptr;
  int button = 1;
  double x = 0.0;
  double y = 0.0;
  guint32 timestamp = GDK_CURRENT_TIME;
  if (!ResolveGtk4DragInput(pimpl_->widget_, surface, &device, &button, &x, &y, &timestamp)) {
    return;
  }
  gdk_toplevel_begin_move(GDK_TOPLEVEL(surface), device, button, x, y, timestamp);
}

void Window::StartResizing(ResizeEdge edge) {
  GdkSurface* surface = pimpl_->Surface();
  if (!surface || !GDK_IS_TOPLEVEL(surface) || !IsResizable()) return;
  GdkDevice* device = nullptr;
  int button = 1;
  double x = 0.0;
  double y = 0.0;
  guint32 timestamp = GDK_CURRENT_TIME;
  if (!ResolveGtk4DragInput(pimpl_->widget_, surface, &device, &button, &x, &y, &timestamp)) {
    return;
  }
  GdkSurfaceEdge gdk_edge = GDK_SURFACE_EDGE_SOUTH_EAST;
  switch (edge) {
    case ResizeEdge::Top: gdk_edge = GDK_SURFACE_EDGE_NORTH; break;
    case ResizeEdge::Bottom: gdk_edge = GDK_SURFACE_EDGE_SOUTH; break;
    case ResizeEdge::Left: gdk_edge = GDK_SURFACE_EDGE_WEST; break;
    case ResizeEdge::Right: gdk_edge = GDK_SURFACE_EDGE_EAST; break;
    case ResizeEdge::TopLeft: gdk_edge = GDK_SURFACE_EDGE_NORTH_WEST; break;
    case ResizeEdge::TopRight: gdk_edge = GDK_SURFACE_EDGE_NORTH_EAST; break;
    case ResizeEdge::BottomLeft: gdk_edge = GDK_SURFACE_EDGE_SOUTH_WEST; break;
    case ResizeEdge::BottomRight: gdk_edge = GDK_SURFACE_EDGE_SOUTH_EAST; break;
  }
  gdk_toplevel_begin_resize(GDK_TOPLEVEL(surface), gdk_edge, device, button, x, y, timestamp);
}

void* Window::GetNativeObjectInternal() const { return pimpl_->widget_; }

bool Window::IsShapeSupported() { return false; }

bool Window::SetShape(std::shared_ptr<WindowShape> shape) {
  pimpl_->shape_ = std::move(shape);
  if (pimpl_->widget_) {
    linux_shadow::SetPolygon(pimpl_->widget_, pimpl_->shape_);
  }
  return false;
}

bool Window::IsInputShapeSupported() { return true; }

bool Window::SetInputShape(std::shared_ptr<WindowShape> shape) {
  pimpl_->input_shape_ = std::move(shape);
  pimpl_->ApplyInputRegion();
  return true;
}

bool Window::IsInputShaped() const { return pimpl_->input_shape_ != nullptr; }
bool Window::IsShaped() const { return pimpl_->shape_ != nullptr; }

bool Window::SetMaximizedVertically(bool) { return false; }
bool Window::IsMaximizedVertically() const { return false; }
bool Window::IsVerticalMaximizeSupported() { return false; }
bool Window::Dock(WindowDockSide, double) { return false; }
bool Window::Undock() { return false; }
WindowDockSide Window::GetDockSide() const { return WindowDockSide::None; }
bool Window::IsDockingSupported() { return false; }
bool Window::AnimateBounds(Rectangle) { return false; }
bool Window::IsBoundsAnimationSupported() { return false; }
bool Window::SetVisibleOnFullScreen(bool) { return false; }
bool Window::IsVisibleOnFullScreen() const { return false; }
bool Window::IsVisibleOnFullScreenSupported() { return false; }

bool Window::IsKeyboardGrabSupported() {
  return linux_gtk::IsX11Display(gdk_display_get_default());
}

bool Window::GrabKeyboard() {
#ifdef GDK_WINDOWING_X11
  GdkSurface* surface = pimpl_->Surface();
  if (!surface || !GDK_IS_X11_SURFACE(surface)) return false;
  GdkDisplay* display = gdk_surface_get_display(surface);
  ::Display* xdisplay = gdk_x11_display_get_xdisplay(display);
  ::Window xid = gdk_x11_surface_get_xid(surface);
  if (!xdisplay || !xid) return false;
  const int res = XGrabKeyboard(xdisplay, xid, False, GrabModeAsync, GrabModeAsync, CurrentTime);
  XFlush(xdisplay);
  pimpl_->keyboard_grabbed_ = (res == GrabSuccess);
  return pimpl_->keyboard_grabbed_;
#else
  return false;
#endif
}

bool Window::UngrabKeyboard() {
#ifdef GDK_WINDOWING_X11
  GdkSurface* surface = pimpl_->Surface();
  if (!surface || !GDK_IS_X11_SURFACE(surface)) return false;
  GdkDisplay* display = gdk_surface_get_display(surface);
  ::Display* xdisplay = gdk_x11_display_get_xdisplay(display);
  if (!xdisplay) return false;
  XUngrabKeyboard(xdisplay, CurrentTime);
  XFlush(xdisplay);
  pimpl_->keyboard_grabbed_ = false;
  return true;
#else
  return false;
#endif
}

bool Window::IsKeyboardGrabbed() const { return pimpl_->keyboard_grabbed_; }

#else

static const char* kInputShapeKey = "NativeAPIInputShape";
static const char* kMouseInputPolicyKey = "NativeAPIMouseInputPolicy";
struct MouseInputPolicy {
  bool ignored = false;
  bool forward = false;
  bool shadow_rectangle = false;
  guint source = 0;
  GtkWidget* widget = nullptr;  // The owner, or nullptr for a bare GdkWindow.
  GdkWindow* surface = nullptr;
  GdkWindow* target = nullptr;  // Retained while tracking; may be destroyed by the host.
  double last_x = 0, last_y = 0;
  cairo_region_t* region = nullptr;
  ~MouseInputPolicy() {
    if (source) g_source_remove(source);
    if (target) g_object_unref(target);
    if (region) cairo_region_destroy(region);
  }
  void StopForwarding() {
    if (source) g_source_remove(source);
    source = 0;
    forward = false;
    if (target) g_object_unref(target);
    target = nullptr;
  }
};

static MouseInputPolicy* GetMouseInputPolicy(GtkWidget* widget, GdkWindow* surface,
                                            bool create) {
  GObject* object = widget ? G_OBJECT(widget) : surface ? G_OBJECT(surface) : nullptr;
  if (!object) return nullptr;
  auto* policy = static_cast<MouseInputPolicy*>(
      g_object_get_data(object, kMouseInputPolicyKey));
  if (!policy && create) {
    policy = new MouseInputPolicy;
    policy->widget = widget;
    policy->surface = surface;
    g_object_set_data_full(object, kMouseInputPolicyKey, policy,
                          +[](gpointer data) { delete static_cast<MouseInputPolicy*>(data); });
    if (widget) {
      g_signal_connect(widget, "destroy", G_CALLBACK(+[](GtkWidget*, gpointer data) {
        static_cast<MouseInputPolicy*>(data)->StopForwarding();
      }), policy);
    }
  }
  return policy;
}

// The grab is owned by the native surface, independently of Window wrappers.
// A weak reference prevents a destroyed surface from keeping a stale owner.
struct KeyboardGrab {
  GWeakRef owner;
  KeyboardGrab() { g_weak_ref_init(&owner, nullptr); }
  ~KeyboardGrab() { g_weak_ref_clear(&owner); }
};
static KeyboardGrab* KeyboardGrabFor(GdkSeat* seat, bool create) {
  if (!seat) return nullptr;
  static const char* key = "NativeAPIKeyboardGrab";
  auto* grab = static_cast<KeyboardGrab*>(g_object_get_data(G_OBJECT(seat), key));
  if (!grab && create) {
    grab = new KeyboardGrab;
    g_object_set_data_full(G_OBJECT(seat), key, grab,
                          +[](gpointer data) { delete static_cast<KeyboardGrab*>(data); });
  }
  return grab;
}

static bool HoldsKeyboardGrab(GdkSeat* seat, GdkWindow* surface) {
  auto* grab = KeyboardGrabFor(seat, false);
  if (!grab || !surface || gdk_window_is_destroyed(surface)) return false;
  auto* owner = static_cast<GdkWindow*>(g_weak_ref_get(&grab->owner));
  auto* keyboard = gdk_seat_get_keyboard(seat);
  const bool held = owner == surface && gdk_window_is_viewable(surface) && keyboard &&
      gdk_display_device_is_grabbed(gdk_seat_get_display(seat), keyboard);
  if (owner) g_object_unref(owner);
  return held;
}

static void ForgetKeyboardGrab(GdkSeat* seat, GdkWindow* surface) {
  auto* grab = KeyboardGrabFor(seat, false);
  if (!grab) return;
  auto* owner = static_cast<GdkWindow*>(g_weak_ref_get(&grab->owner));
  if (owner == surface) g_weak_ref_set(&grab->owner, nullptr);
  if (owner) g_object_unref(owner);
}

static void ObserveKeyboardGrab(GtkWidget* widget, GdkSeat* seat) {
  if (!widget || g_object_get_data(G_OBJECT(widget), "NativeAPIKeyboardGrabObserved")) return;
  g_object_set_data(G_OBJECT(widget), "NativeAPIKeyboardGrabObserved", GINT_TO_POINTER(1));
  g_signal_connect_object(widget, "unmap", G_CALLBACK(+[](GtkWidget* target, GdkSeat* seat) {
    ForgetKeyboardGrab(seat, gtk_widget_get_window(target));
  }), seat, static_cast<GConnectFlags>(0));
  g_signal_connect_object(widget, "grab-broken-event",
      G_CALLBACK(+[](GtkWidget* target, GdkEventGrabBroken* event, GdkSeat* seat) -> gboolean {
        if (event->keyboard && !event->implicit &&
            event->grab_window != gtk_widget_get_window(target))
          ForgetKeyboardGrab(seat, gtk_widget_get_window(target));
        return FALSE;
      }), seat, static_cast<GConnectFlags>(0));
}

// Follow native content surfaces without consulting the pointer's actual hit
// target: the empty input region deliberately makes that target another app.
static GdkWindow* MouseContentAt(GdkWindow* window, double* x, double* y) {
  GList* children = gdk_window_get_children(window);
  GdkWindow* result = window;
  for (GList* item = children; item; item = item->next) {
    auto* child = GDK_WINDOW(item->data);
    gint left = 0, top = 0;
    gdk_window_get_position(child, &left, &top);
    if (!gdk_window_is_visible(child) || gdk_window_get_pass_through(child) || *x < left || *y < top ||
        *x >= left + gdk_window_get_width(child) || *y >= top + gdk_window_get_height(child))
      continue;
    *x -= left; *y -= top;
    result = MouseContentAt(child, x, y);
    break;
  }
  g_list_free(children);
  return result;
}

static void QueueForwardedMovement(GdkWindow* target, GdkDevice* pointer, GdkEventType type,
                                   double x, double y, double root_x, double root_y,
                                   GdkModifierType state) {
  if (!target || gdk_window_is_destroyed(target)) return;
  auto* event = gdk_event_new(type);
  const guint32 time = static_cast<guint32>(g_get_monotonic_time() / 1000);
  if (type == GDK_MOTION_NOTIFY) {
    event->motion.window = GDK_WINDOW(g_object_ref(target));
    event->motion.send_event = TRUE;
    event->motion.time = time;
    event->motion.x = x; event->motion.y = y;
    event->motion.x_root = root_x; event->motion.y_root = root_y;
    event->motion.state = state;
  } else {
    event->crossing.window = GDK_WINDOW(g_object_ref(target));
    event->crossing.send_event = TRUE;
    event->crossing.time = time;
    event->crossing.x = x; event->crossing.y = y;
    event->crossing.x_root = root_x; event->crossing.y_root = root_y;
    event->crossing.mode = GDK_CROSSING_NORMAL;
    event->crossing.detail = GDK_NOTIFY_NONLINEAR;
    event->crossing.state = state;
  }
  gdk_event_set_device(event, pointer);
  gdk_event_set_source_device(event, pointer);
  gdk_event_put(event);
  // put_event() does not run GDK's native motion-compression path, which normally
  // requests this flush. Without it the last movement waits for another event,
  // so an overlay cannot restore input when the pointer stops over a button.
  if (type == GDK_MOTION_NOTIFY) {
    auto* clock = gdk_window_get_frame_clock(target);
    if (clock) gdk_frame_clock_request_phase(clock, GDK_FRAME_CLOCK_PHASE_FLUSH_EVENTS);
  }
  gdk_event_free(event);
}

static gboolean ForwardMouseMovement(gpointer data) {
  auto* policy = static_cast<MouseInputPolicy*>(data);
  auto* surface = policy->widget ? gtk_widget_get_window(policy->widget) : policy->surface;
  if (!surface || gdk_window_is_destroyed(surface)) {
    policy->source = 0;
    policy->forward = false;
    if (policy->target) g_object_unref(policy->target);
    policy->target = nullptr;
    return G_SOURCE_REMOVE;
  }
  auto* seat = gdk_display_get_default_seat(gdk_window_get_display(surface));
  auto* pointer = seat ? gdk_seat_get_pointer(seat) : nullptr;
  if (!pointer) return G_SOURCE_CONTINUE;
  gint root_x = 0, root_y = 0, origin_x = 0, origin_y = 0;
  gdk_device_get_position(pointer, nullptr, &root_x, &root_y);
  gdk_window_get_origin(surface, &origin_x, &origin_y);
  double x = root_x - origin_x, y = root_y - origin_y;
  GdkModifierType state = static_cast<GdkModifierType>(0);
  gdk_window_get_device_position(surface, pointer, nullptr, nullptr, &state);
  // Hover forwarding never creates a button/drag sequence in the content.
  state = static_cast<GdkModifierType>(state & (GDK_SHIFT_MASK | GDK_CONTROL_MASK | GDK_MOD1_MASK |
                                               GDK_SUPER_MASK | GDK_META_MASK));
  GdkWindow* target = nullptr;
  if (gdk_window_is_viewable(surface) && x >= 0 && y >= 0 &&
      x < gdk_window_get_width(surface) && y < gdk_window_get_height(surface))
    target = MouseContentAt(surface, &x, &y);
  if (target != policy->target) {
    QueueForwardedMovement(policy->target, pointer, GDK_LEAVE_NOTIFY,
                           policy->last_x, policy->last_y, root_x, root_y, state);
    if (policy->target) g_object_unref(policy->target);
    policy->target = target ? GDK_WINDOW(g_object_ref(target)) : nullptr;
    QueueForwardedMovement(target, pointer, GDK_ENTER_NOTIFY, x, y, root_x, root_y, state);
    if (target) QueueForwardedMovement(target, pointer, GDK_MOTION_NOTIFY, x, y, root_x, root_y, state);
  } else if (target && (x != policy->last_x || y != policy->last_y)) {
    QueueForwardedMovement(target, pointer, GDK_MOTION_NOTIFY, x, y, root_x, root_y, state);
  }
  policy->last_x = x; policy->last_y = y;
  return G_SOURCE_CONTINUE;
}

static void ApplyMouseInputPolicy(GtkWidget* widget, GdkWindow* surface,
                                 const MouseInputPolicy& policy) {
  auto* empty = policy.ignored ? cairo_region_create() : nullptr;
  auto* region = policy.ignored ? empty : policy.region;
  // GTK retains the override across allocation, unmap/remap and surface replacement.
  if (widget) gtk_widget_input_shape_combine_region(widget, region);
  else gdk_window_input_shape_combine_region(surface, region, 0, 0);
  if (empty) cairo_region_destroy(empty);
}

static void ClearShadowInput(GtkWidget* widget) {
  auto* surface = gtk_widget_get_window(widget);
  auto* policy = GetMouseInputPolicy(widget, surface, false);
  // Ownership survives surface recreation; explicit input/visual shapes stay intact.
  if (!policy || !policy->shadow_rectangle) return;
  cairo_region_destroy(policy->region);
  policy->region = nullptr;
  policy->shadow_rectangle = false;
  ApplyMouseInputPolicy(widget, surface, *policy);
}
static const char* kTitleBarStyleKey = "NativeAPITitleBarStyle";
static const char* kFocusableKey = "NativeAPIFocusable";
static const char* kNonActivatingKey = "NativeAPINonActivating";

static GObject* FocusPolicyObject(GtkWidget* widget, GdkWindow* surface) {
  return widget ? G_OBJECT(widget) : surface ? G_OBJECT(surface) : nullptr;
}

static bool AcceptsFocus(GtkWidget* widget, GdkWindow* surface) {
  if (widget && GTK_IS_WINDOW(widget))
    return gtk_window_get_accept_focus(GTK_WINDOW(widget));
  return surface && gdk_window_get_accept_focus(surface);
}

// Focus hints govern the next activation; changing them does not necessarily
// revoke a focus already held. On X11 release only this surface's keyboard focus.
static void ReleaseKeyboardFocus(GdkWindow* surface) {
#ifdef GDK_WINDOWING_X11
  if (!surface || !GDK_IS_X11_WINDOW(surface)) return;
  auto* display = GDK_WINDOW_XDISPLAY(surface);
  auto* gdk_display = gdk_window_get_display(surface);
  const ::Window own = GDK_WINDOW_XID(surface);
  ::Window focused = 0;
  int revert = 0;
  XGetInputFocus(display, &focused, &revert);
  gdk_x11_display_error_trap_push(gdk_display);
  // Hosts can focus a child native surface, so walk up to our toplevel.
  for (int depth = 0; focused > 1 && depth < 64; ++depth) {
    if (focused == own) {
      XSetInputFocus(display, 0 /* None */, RevertToPointerRoot, CurrentTime);
      XFlush(display);
      break;
    }
    ::Window root = 0, parent = 0;
    ::Window* children = nullptr;
    unsigned int count = 0;
    const auto found = XQueryTree(display, focused, &root, &parent, &children, &count);
    if (children) XFree(children);
    if (!found || parent == focused) break;
    focused = parent;
  }
  gdk_x11_display_error_trap_pop_ignored(gdk_display);
#endif
}

static void ApplyFocusPolicy(GtkWidget* widget, GdkWindow* surface) {
  auto* object = FocusPolicyObject(widget, surface);
  if (!object) return;
  const bool focusable = GPOINTER_TO_INT(g_object_get_data(object, kFocusableKey)) != 2 &&
                         !g_object_get_data(object, kNonActivatingKey);
  if (widget && GTK_IS_WINDOW(widget)) {
    gtk_window_set_accept_focus(GTK_WINDOW(widget), focusable);
    gtk_window_set_focus_on_map(GTK_WINDOW(widget), focusable);
  } else if (surface) {
    gdk_window_set_accept_focus(surface, focusable);
    gdk_window_set_focus_on_map(surface, focusable);
  }
  if (!focusable) ReleaseKeyboardFocus(surface);
}

// The window manager draws a title bar and border around the client area, and the
// public geometry is the frame (window.h): positions are the frame's top-left corner
// in root coordinates and sizes include the decorations. GDK measures both, but only
// the GtkWindow API positions a toplevel: gdk_window_move() bypasses GTK's own
// bookkeeping, so the position is lost when the window is mapped and the window
// manager places the window wherever it likes instead.
struct Decorations {
  gint left = 0;
  gint top = 0;
  gint right = 0;
  gint bottom = 0;
};

// Where the frame and the content of a toplevel are, in root coordinates.
struct Layout {
  GdkRectangle frame = {};    // what the user sees as the window: title bar and content
  GdkRectangle content = {};  // the client area the application draws into
  Point content_origin_in_surface = {};  // independent of global Wayland coordinates
};

// A window the window manager decorates is simple: its GdkWindow is the content and
// gdk_window_get_frame_extents() is the frame. A window with client-side decorations is
// not — a header bar set as the titlebar (Flutter's runner does that on GNOME), and
// every GTK toplevel on Wayland. Its GdkWindow also holds the title bar and an
// invisible margin for the shadow, the window manager adds nothing, and both GDK
// answers describe that whole surface: 52 x 99 more than the content on GNOME 46.
// GTK's own window API already speaks in content sizes and shadowless positions
// (gtk_window_resize, gtk_window_move); this makes the measured side agree with it,
// from where GTK allocated the window's child and its title bar.
static GtkWidget* FindHeaderBar(GtkWidget* widget);

static Layout GetLayout(GtkWidget* widget, GdkWindow* gdk_window) {
  Layout layout;
  // An unmapped window has no frame yet, and GDK answers with an estimate that is not
  // one: taking it for decorations would misplace everything measured against it.
  if (!gdk_window || !gdk_window_is_viewable(gdk_window)) {
    return layout;
  }
  gint origin_x = 0;
  gint origin_y = 0;
  gdk_window_get_origin(gdk_window, &origin_x, &origin_y);
  layout.content = {origin_x, origin_y, gdk_window_get_width(gdk_window),
                    gdk_window_get_height(gdk_window)};
  gdk_window_get_frame_extents(gdk_window, &layout.frame);

  if (!widget || !GTK_IS_WINDOW(widget)) {
    return layout;
  }
  GtkWidget* child = gtk_bin_get_child(GTK_BIN(widget));
  GtkAllocation child_allocation = {};
  gint child_x = 0;
  gint child_y = 0;
  if (!child) {
    // A window nobody put content into - one this library created - has no child to
    // measure. GTK's own idea of the window's size leaves client-side decorations out,
    // which tells the content's size; where it sits inside the surface is not public,
    // so the shadow is taken to be as wide above as below.
    gint width = 0;
    gint height = 0;
    gtk_window_get_size(GTK_WINDOW(widget), &width, &height);
    if (width <= 1 || height <= 1 ||
        (width >= layout.content.width && height >= layout.content.height)) {
      return layout;
    }
    gint title_height = 0;
    GtkWidget* header_bar = FindHeaderBar(widget);
    if (header_bar && gtk_widget_get_mapped(header_bar)) {
      title_height = gtk_widget_get_allocated_height(header_bar);
    }
    const gint side = (layout.content.width - width) / 2;
    const gint shadow_top = (layout.content.height - height - title_height) / 2;
    if (side < 0 || shadow_top < 0) {
      return layout;
    }
    layout.frame = {origin_x + side, origin_y + shadow_top, width, height + title_height};
    layout.content = {origin_x + side, origin_y + shadow_top + title_height, width, height};
    layout.content_origin_in_surface = {static_cast<double>(side),
                                        static_cast<double>(shadow_top + title_height)};
#ifdef GDK_WINDOWING_WAYLAND
    if (GDK_IS_WAYLAND_DISPLAY(gdk_window_get_display(gdk_window))) {
      layout.content.x -= layout.frame.x;
      layout.content.y -= layout.frame.y;
      layout.frame.x = 0;
      layout.frame.y = 0;
    }
#endif
    return layout;
  }
  if (!gtk_widget_get_mapped(child) ||
      !gtk_widget_translate_coordinates(child, widget, 0, 0, &child_x, &child_y)) {
    return layout;
  }
  gtk_widget_get_allocation(child, &child_allocation);
  const bool client_side = child_x > 0 || child_y > 0 ||
                           child_allocation.width < layout.content.width ||
                           child_allocation.height < layout.content.height;
  if (!client_side || child_allocation.width <= 1 || child_allocation.height <= 1) {
    return layout;
  }

  layout.content = {origin_x + child_x, origin_y + child_y, child_allocation.width,
                    child_allocation.height};
  layout.content_origin_in_surface = {static_cast<double>(child_x), static_cast<double>(child_y)};
  // The frame is the content plus the title bar above it; the shadow is not part of it.
  gint frame_top = child_y;
  GtkWidget* titlebar = gtk_window_get_titlebar(GTK_WINDOW(widget));
  gint titlebar_x = 0;
  gint titlebar_y = 0;
  if (titlebar && gtk_widget_get_mapped(titlebar) &&
      gtk_widget_translate_coordinates(titlebar, widget, 0, 0, &titlebar_x, &titlebar_y) &&
      titlebar_y < frame_top) {
    frame_top = titlebar_y;
  }
  layout.frame = {origin_x + child_x, origin_y + frame_top, child_allocation.width,
                  child_allocation.height + (child_y - frame_top)};
#ifdef GDK_WINDOWING_WAYLAND
  // A Wayland client is not told where it is: its "origin" is the corner of its own
  // surface, shadow included. Report the frame at 0,0 as before, not at the shadow's
  // width — a position that looks real and is not.
  if (GDK_IS_WAYLAND_DISPLAY(gdk_window_get_display(gdk_window))) {
    layout.content.x -= layout.frame.x;
    layout.content.y -= layout.frame.y;
    layout.frame.x = 0;
    layout.frame.y = 0;
  }
#endif
  return layout;
}

// Zero until the window is mapped, and whatever is known on Wayland, where a client
// is not told where it is but still knows its own title bar.
static Decorations GetDecorations(GtkWidget* widget, GdkWindow* gdk_window) {
  const Layout layout = GetLayout(widget, gdk_window);
  Decorations decorations;
  decorations.left = layout.content.x - layout.frame.x;
  decorations.top = layout.content.y - layout.frame.y;
  decorations.right = layout.frame.width - layout.content.width - decorations.left;
  decorations.bottom = layout.frame.height - layout.content.height - decorations.top;
  // Before the window is mapped the answers do not agree yet; nothing is known about
  // the decorations then, rather than a negative thickness.
  if (decorations.left < 0 || decorations.top < 0 || decorations.right < 0 ||
      decorations.bottom < 0) {
    return Decorations{};
  }
  return decorations;
}

// Helper function to find header bar in widget hierarchy
static GtkWidget* FindHeaderBar(GtkWidget* widget) {
  if (!widget)
    return nullptr;

  // Check if this widget is a header bar
  if (GTK_IS_HEADER_BAR(widget))
    return widget;

  // If it's a container, search children. gtk_container_forall(), not
  // gtk_container_get_children(): the title bar GTK gives a window with client-side
  // decorations - every toplevel on Wayland, Flutter's windows among them - is an
  // internal child, which the latter leaves out.
  if (GTK_IS_CONTAINER(widget)) {
    GList* children = nullptr;
    gtk_container_forall(
        GTK_CONTAINER(widget),
        [](GtkWidget* child, gpointer data) {
          GList** list = static_cast<GList**>(data);
          *list = g_list_append(*list, child);
        },
        &children);
    for (GList* l = children; l != nullptr; l = l->next) {
      GtkWidget* child = GTK_WIDGET(l->data);
      GtkWidget* result = FindHeaderBar(child);
      if (result) {
        g_list_free(children);
        return result;
      }
    }
    g_list_free(children);
  }

  return nullptr;
}

// The toplevel's own title bar, excluding header bars in application content.
static GtkWidget* WindowHeaderBar(GtkWidget* widget) {
  if (!widget || !GTK_IS_WINDOW(widget)) return nullptr;
  struct Search { GtkWidget* content; GtkWidget* header = nullptr; }
      search{gtk_bin_get_child(GTK_BIN(widget))};
  gtk_container_forall(GTK_CONTAINER(widget), +[](GtkWidget* child, gpointer data) {
    auto* search = static_cast<Search*>(data);
    if (child != search->content && !search->header) search->header = FindHeaderBar(child);
  }, &search);
  return search.header;
}

// Requested WM capabilities belong to the native window, not a temporary wrapper.
// X11 WMs may ignore the Motif hints; Wayland has no equivalent capabilities mask.
static const char* kWindowControlsKey = "NativeAPIWindowControls";
static const char* kHeaderLayoutKey = "NativeAPIWindowControlsLayout";
struct WindowControls {
  bool movable = true;
  bool minimizable = true;
  bool maximizable = true;
  bool closable = true;  // Used only for a bare GdkWindow.
  bool buttons_visible = true;
  bool buttons_visibility_set = false;
  bool fullscreen_pending = false;
  bool requested_fullscreen = false;
  bool minimize_on_map = false;
  bool restore_after_fullscreen = false;
  guint fullscreen_restore_cleanup = 0;
  gint fullscreen_restore_width = 0;
  gint fullscreen_restore_height = 0;
  bool decorations_saved = false;
  GdkWMDecoration decorations = GDK_DECOR_ALL;
  bool pending_maximize = false;
  bool pending_minimize = false;
};
struct HeaderLayout {
  explicit HeaderLayout(const gchar* value) : original(g_strdup(value)) {}
  ~HeaderLayout() { g_free(original); }
  gchar* original;
};

static void ClearFullscreenRestore(WindowControls& controls) {
  const guint cleanup = controls.fullscreen_restore_cleanup;
  controls.fullscreen_restore_cleanup = 0;
  controls.restore_after_fullscreen = false;
  controls.fullscreen_restore_width = controls.fullscreen_restore_height = 0;
  if (cleanup) g_source_remove(cleanup);
}

// GDK Wayland cannot preserve a pre-map fullscreen restore size before its
// xdg_toplevel exists. Submit after GTK's native map, before the first buffer.
static void ApplyPendingFullscreen(GtkWidget* widget, WindowControls& controls) {
  if (!controls.fullscreen_pending || !widget || !GTK_IS_WINDOW(widget)) return;
  controls.fullscreen_pending = false;
  if (controls.requested_fullscreen) {
    gtk_window_fullscreen(GTK_WINDOW(widget));
  } else {
    gtk_window_unfullscreen(GTK_WINDOW(widget));
  }
}

static void ApplyWindowControls(GtkWidget* widget,
                                GdkWindow* surface,
                                const WindowControls& controls) {
  const bool gtk_window = widget && GTK_IS_WINDOW(widget);
  if (gtk_window)
    surface = gtk_widget_get_window(widget);
  const auto state = surface ? gdk_window_get_state(surface) : static_cast<GdkWindowState>(0);
  const bool closable =
      gtk_window ? gtk_window_get_deletable(GTK_WINDOW(widget)) : controls.closable;
  int functions = 0;
  if (!gtk_window || gtk_window_get_resizable(GTK_WINDOW(widget)))
    functions |= GDK_FUNC_RESIZE;
  if (controls.movable)
    functions |= GDK_FUNC_MOVE;
  if (controls.minimizable || controls.pending_minimize || (state & GDK_WINDOW_STATE_ICONIFIED))
    functions |= GDK_FUNC_MINIMIZE;
  if (controls.maximizable || controls.pending_maximize || (state & GDK_WINDOW_STATE_MAXIMIZED))
    functions |= GDK_FUNC_MAXIMIZE;
  if (closable)
    functions |= GDK_FUNC_CLOSE;
  if (surface)
    gdk_window_set_functions(surface, static_cast<GdkWMFunction>(functions));

  // GTK uses decoration-layout for both explicit and automatically created CSD
  // header bars. Filter the original layout, retaining button order and sides.
  GtkWidget* header = WindowHeaderBar(widget);
  if (controls.buttons_visibility_set && header)
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(header), controls.buttons_visible);
#ifdef GDK_WINDOWING_X11
  if (!header && surface && GDK_IS_X11_WINDOW(surface) && controls.buttons_visibility_set) {
    const auto stored = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(surface), kTitleBarStyleKey));
    if (stored != static_cast<int>(TitleBarStyle::Hidden) + 1) {
      const int all = GDK_DECOR_BORDER | GDK_DECOR_RESIZEH | GDK_DECOR_TITLE |
                      GDK_DECOR_MENU | GDK_DECOR_MINIMIZE | GDK_DECOR_MAXIMIZE;
      const int original = static_cast<int>(controls.decorations);
      const int explicit_mask = original & GDK_DECOR_ALL ? all & ~(original & ~GDK_DECOR_ALL)
                                                         : original;
      const auto decorations = controls.buttons_visible ? controls.decorations :
          static_cast<GdkWMDecoration>(explicit_mask &
              ~(GDK_DECOR_MENU | GDK_DECOR_MINIMIZE | GDK_DECOR_MAXIMIZE));
      gdk_window_set_decorations(surface, decorations);
    }
  }
#endif
  if (!header)
    return;
  auto* original =
      static_cast<HeaderLayout*>(g_object_get_data(G_OBJECT(header), kHeaderLayoutKey));
  if (!original && controls.minimizable && controls.maximizable)
    return;
  if (!original) {
    original = new HeaderLayout(gtk_header_bar_get_decoration_layout(GTK_HEADER_BAR(header)));
    g_object_set_data_full(
        G_OBJECT(header), kHeaderLayoutKey, original,
        +[](gpointer data) { delete static_cast<HeaderLayout*>(data); });
  }
  gchar* settings_layout = nullptr;
  const gchar* layout = original->original;
  const bool filtered = !controls.minimizable || !controls.maximizable;
  if (filtered && !layout) {
    g_object_get(gtk_widget_get_settings(widget), "gtk-decoration-layout", &settings_layout,
                 nullptr);
    layout = settings_layout;
  }
  std::string result;
  if (filtered && layout) {
    gchar** sides = g_strsplit(layout, ":", 2);
    for (int side = 0; sides[side]; ++side) {
      if (side)
        result += ':';
      gchar** buttons = g_strsplit(sides[side], ",", -1);
      bool first = true;
      for (int i = 0; buttons[i]; ++i) {
        if ((!controls.minimizable && g_str_equal(buttons[i], "minimize")) ||
            (!controls.maximizable && g_str_equal(buttons[i], "maximize")))
          continue;
        if (!first)
          result += ',';
        result += buttons[i];
        first = false;
      }
      g_strfreev(buttons);
    }
    g_strfreev(sides);
  }
  const gchar* desired = filtered ? result.c_str() : original->original;
  if (g_strcmp0(gtk_header_bar_get_decoration_layout(GTK_HEADER_BAR(header)), desired) != 0) {
    gtk_header_bar_set_decoration_layout(GTK_HEADER_BAR(header), desired);
  }
  g_free(settings_layout);
}

static WindowControls* GetWindowControls(GtkWidget* widget, GdkWindow* surface, bool create) {
  GObject* object = widget ? G_OBJECT(widget) : surface ? G_OBJECT(surface) : nullptr;
  if (!object)
    return nullptr;
  auto* controls = static_cast<WindowControls*>(g_object_get_data(object, kWindowControlsKey));
  if (!controls && create) {
    controls = new WindowControls;
    g_object_set_data_full(
        object, kWindowControlsKey, controls,
        +[](gpointer data) { delete static_cast<WindowControls*>(data); });
    if (widget && GTK_IS_WINDOW(widget)) {
      auto update = +[](GtkWidget* widget, gpointer) {
        auto* state =
            static_cast<WindowControls*>(g_object_get_data(G_OBJECT(widget), kWindowControlsKey));
        ApplyPendingFullscreen(widget, *state);
        ApplyWindowControls(widget, gtk_widget_get_window(widget), *state);
        if (state->minimize_on_map) {
          state->minimize_on_map = false;
          Window window(widget);
          window.Minimize();
        }
      };
      g_signal_connect_after(widget, "map", G_CALLBACK(update), nullptr);
      g_signal_connect_after(widget, "size-allocate",
                             G_CALLBACK(+[](GtkWidget* widget, GtkAllocation*, gpointer) {
                               auto* state = static_cast<WindowControls*>(
                                   g_object_get_data(G_OBJECT(widget), kWindowControlsKey));
                               ApplyWindowControls(widget, gtk_widget_get_window(widget), *state);
                             }),
                             nullptr);
      g_signal_connect_after(
          widget, "window-state-event",
          G_CALLBACK(+[](GtkWidget* widget, GdkEventWindowState* event, gpointer) -> gboolean {
            auto* state = static_cast<WindowControls*>(
                g_object_get_data(G_OBJECT(widget), kWindowControlsKey));
            if (event->new_window_state & GDK_WINDOW_STATE_MAXIMIZED)
              state->pending_maximize = false;
            if (event->new_window_state & GDK_WINDOW_STATE_ICONIFIED)
              state->pending_minimize = false;
            if (!(event->new_window_state & GDK_WINDOW_STATE_FULLSCREEN)) {
              if (state->restore_after_fullscreen && state->fullscreen_restore_width > 0) {
                // Mutter may follow its fullscreen exit with an inferred
                // maximize. Complete the original normal-state restoration.
                if (event->new_window_state & GDK_WINDOW_STATE_MAXIMIZED)
                  gtk_window_unmaximize(GTK_WINDOW(widget));
                gdk_window_resize(gtk_widget_get_window(widget), state->fullscreen_restore_width,
                                  state->fullscreen_restore_height);
                gtk_window_resize(GTK_WINDOW(widget), state->fullscreen_restore_width,
                                  state->fullscreen_restore_height);
                if ((event->changed_mask & GDK_WINDOW_STATE_MAXIMIZED) &&
                    !(event->new_window_state & GDK_WINDOW_STATE_MAXIMIZED))
                  ClearFullscreenRestore(*state);
              } else if (event->changed_mask & GDK_WINDOW_STATE_FULLSCREEN) {
                ClearFullscreenRestore(*state);
              }
            }
            ApplyWindowControls(widget, gtk_widget_get_window(widget), *state);
            return FALSE;
          }),
          nullptr);
      // set_deletable() rewrites the entire GDK functions mask, so reapply the
      // combined state after GTK changes either native property.
      auto notify = +[](GObject* object, GParamSpec*, gpointer) {
        auto* widget = GTK_WIDGET(object);
        auto* state = static_cast<WindowControls*>(g_object_get_data(object, kWindowControlsKey));
        ApplyWindowControls(widget, gtk_widget_get_window(widget), *state);
      };
      g_signal_connect_after(widget, "notify::deletable", G_CALLBACK(notify), nullptr);
      g_signal_connect_after(widget, "notify::resizable", G_CALLBACK(notify), nullptr);
    }
  }
  return controls;
}

// Bound a corrective initial-fullscreen restore to this transition. New native
// API geometry/maximize/fullscreen requests cancel it, and the source owns only
// its GtkWindow so temporary Window wrappers cannot strand a callback.
static void ExpireFullscreenRestore(GtkWidget* widget, WindowControls& controls) {
  if (controls.fullscreen_restore_cleanup) g_source_remove(controls.fullscreen_restore_cleanup);
  controls.fullscreen_restore_cleanup = g_timeout_add_full(
      G_PRIORITY_DEFAULT, 1500,
      +[](gpointer data) -> gboolean {
        auto* widget = GTK_WIDGET(data);
        auto* state = GetWindowControls(widget, gtk_widget_get_window(widget), false);
        if (state) {
          state->fullscreen_restore_cleanup = 0;
          ClearFullscreenRestore(*state);
        }
        return G_SOURCE_REMOVE;
      },
      g_object_ref(widget), g_object_unref);
}

// Mutter also checks Motif functions for application requests. Permit an
// explicit request until its state arrives; keep that function while in the
// requested state so the WM does not undo it. Restoration reapplies the policy.
static void AllowProgrammaticWindowControl(GtkWidget* widget, GdkWindow* surface, bool maximize) {
  auto* controls = GetWindowControls(widget, surface, false);
  if (!controls || (maximize ? controls->maximizable : controls->minimizable))
    return;
  if (maximize)
    controls->pending_maximize = true;
  else
    controls->pending_minimize = true;
  ApplyWindowControls(widget, surface, *controls);
  // A compositor may reject the request. Do not leave a pending permission
  // enabled indefinitely in that case. The source holds only the native object.
  GObject* object = widget ? G_OBJECT(widget) : G_OBJECT(surface);
  g_timeout_add_full(
      G_PRIORITY_DEFAULT, 1000,
      +[](gpointer data) -> gboolean {
        auto* object = G_OBJECT(data);
        auto* controls =
            static_cast<WindowControls*>(g_object_get_data(object, kWindowControlsKey));
        controls->pending_maximize = controls->pending_minimize = false;
        auto* widget = GTK_IS_WIDGET(object) ? GTK_WIDGET(object) : nullptr;
        auto* surface = widget ? gtk_widget_get_window(widget) : GDK_WINDOW(object);
        if (surface && !gdk_window_is_destroyed(surface))
          ApplyWindowControls(widget, surface, *controls);
        return G_SOURCE_REMOVE;
      },
      g_object_ref(object), g_object_unref);
}

// Let GtkWindow derive its minimum from the child requisition, adding the
// current CSD extents itself. A surface minimum containing yesterday's shadow
// margin can constrain a maximize configure and overwrite GDK's restore size.
// Keep this request on the native window, so temporary wrappers do not clear it.
struct MinimumSizeRequest {
  GtkWidget* child = nullptr;
  int original_width = -1, original_height = -1;
  int applied_width = -1, applied_height = -1;

  void Reset() {
    if (!child) return;
    int width, height;
    gtk_widget_get_size_request(child, &width, &height);
    gtk_widget_set_size_request(child,
        width == applied_width ? original_width : width,
        height == applied_height ? original_height : height);
    g_object_remove_weak_pointer(G_OBJECT(child), reinterpret_cast<gpointer*>(&child));
    child = nullptr;
  }
  ~MinimumSizeRequest() { Reset(); }

  void Apply(GtkWidget* target, int width, int height) {
    if (child != target) {
      Reset();
      child = target;
      g_object_add_weak_pointer(G_OBJECT(child), reinterpret_cast<gpointer*>(&child));
      gtk_widget_get_size_request(child, &original_width, &original_height);
      applied_width = original_width;
      applied_height = original_height;
    }
    int current_width, current_height;
    gtk_widget_get_size_request(child, &current_width, &current_height);
    // Preserve size requests installed by the host after ours as well.
    if (current_width != applied_width) original_width = current_width;
    if (current_height != applied_height) original_height = current_height;
    applied_width = std::max(original_width, width);
    applied_height = std::max(original_height, height);
    if (current_width != applied_width || current_height != applied_height)
      gtk_widget_set_size_request(child, applied_width, applied_height);
  }
};
constexpr char kMinimumSizeRequest[] = "NativeAPIMinimumSizeRequest";

// Private implementation class
class Window::Impl {
 public:
  Impl(GtkWidget* widget, GdkWindow* gdk_window, WindowId id = IdAllocator::kInvalidId)
      : widget_(widget),
        gdk_window_(gdk_window),
        id_(id),
        title_bar_style_(TitleBarStyle::Normal),
        background_color_(Color::White) {
    if (widget_)
      g_object_add_weak_pointer(G_OBJECT(widget_), reinterpret_cast<gpointer*>(&widget_));
    if (gdk_window_)
      g_object_add_weak_pointer(G_OBJECT(gdk_window_), reinterpret_cast<gpointer*>(&gdk_window_));
  }

  ~Impl() {
    StopModifierMonitoring();
    for (auto& entry : saved_focus_) {
      if (entry.second && *entry.second) {
        g_object_remove_weak_pointer(G_OBJECT(*entry.second),
                                     reinterpret_cast<gpointer*>(entry.second.get()));
      }
    }
    saved_focus_.clear();
    if (hints_refresh_source_) {
      g_source_remove(hints_refresh_source_);
    }
    if (hints_widget_) {
      g_signal_handlers_disconnect_by_data(hints_widget_, this);
      g_object_remove_weak_pointer(G_OBJECT(hints_widget_),
                                   reinterpret_cast<gpointer*>(&hints_widget_));
    }
    if (gdk_window_)
      g_object_remove_weak_pointer(G_OBJECT(gdk_window_), reinterpret_cast<gpointer*>(&gdk_window_));
    if (widget_)
      g_object_remove_weak_pointer(G_OBJECT(widget_), reinterpret_cast<gpointer*>(&widget_));
  }

  void StopModifierMonitoring() {
    if (modifier_keymap_) {
      if (keymap_handler_id_ &&
          g_signal_handler_is_connected(modifier_keymap_, keymap_handler_id_)) {
        g_signal_handler_disconnect(modifier_keymap_, keymap_handler_id_);
      }
      g_object_remove_weak_pointer(G_OBJECT(modifier_keymap_),
                                   reinterpret_cast<gpointer*>(&modifier_keymap_));
      modifier_keymap_ = nullptr;
    }
    keymap_handler_id_ = 0;
    if (widget_ && modifier_active_handler_id_ &&
        g_signal_handler_is_connected(widget_, modifier_active_handler_id_)) {
      g_signal_handler_disconnect(widget_, modifier_active_handler_id_);
    }
    modifier_active_handler_id_ = 0;
    modifier_owner_ = nullptr;
    has_observed_modifiers_ = false;
  }

  GdkKeymap* modifier_keymap_ = nullptr;
  gulong keymap_handler_id_ = 0;
  gulong modifier_active_handler_id_ = 0;
  Window* modifier_owner_ = nullptr;
  uint32_t last_observed_modifiers_ = 0;
  bool has_observed_modifiers_ = false;
  std::unordered_map<WindowFocusId, std::unique_ptr<GtkWidget*>> saved_focus_;
  WindowFocusId next_focus_id_ = 1;

  void ApplyGeometryHints() {
    if (widget_ && GTK_IS_WINDOW(widget_) && !hints_widget_) {
      hints_widget_ = widget_;
      g_object_add_weak_pointer(G_OBJECT(hints_widget_),
                                reinterpret_cast<gpointer*>(&hints_widget_));
      // Decorations are not measurable until mapping. Recompute after allocations
      // too, since maximizing/restoring or changing the title bar changes them.
      g_signal_connect_after(hints_widget_, "map", G_CALLBACK(+[](GtkWidget*, gpointer data) {
                               static_cast<Impl*>(data)->ScheduleGeometryHints();
                             }),
                             this);
      g_signal_connect_after(hints_widget_, "size-allocate",
                             G_CALLBACK(+[](GtkWidget*, GtkAllocation*, gpointer data) {
                               static_cast<Impl*>(data)->ScheduleGeometryHints();
                             }),
                             this);
    }

    GdkGeometry geometry = {};
    int flags = 0;
    auto dimension = [](double value, int offset) {
      return static_cast<gint>(std::clamp(value + offset, 1.0, static_cast<double>(G_MAXINT)));
    };
    minimum_via_child_ = UpdateMinimumSizeRequest();
    if (!minimum_via_child_ && (minimum_size_.width > 0 || minimum_size_.height > 0)) {
      geometry.min_width =
          minimum_size_.width > 0 ? dimension(minimum_size_.width, hint_width_offset_) : 0;
      geometry.min_height =
          minimum_size_.height > 0 ? dimension(minimum_size_.height, hint_height_offset_) : 0;
      flags |= GDK_HINT_MIN_SIZE;
    }
    if (maximum_size_.width > 0 || maximum_size_.height > 0) {
      geometry.max_width =
          maximum_size_.width > 0 ? dimension(maximum_size_.width, hint_width_offset_) : G_MAXINT;
      geometry.max_height = maximum_size_.height > 0
                                ? dimension(maximum_size_.height, hint_height_offset_)
                                : G_MAXINT;
      flags |= GDK_HINT_MAX_SIZE;
    }
    if (aspect_ratio_ > 0) {
      geometry.min_aspect = geometry.max_aspect =
          surface_aspect_ratio_ > 0 ? surface_aspect_ratio_ : aspect_ratio_;
      flags |= GDK_HINT_ASPECT;
    }
    // GTK keeps these hints across allocations; setting only GDK hints on a
    // GtkWindow would let GTK overwrite them on its next resize.
    if (hints_widget_) {
      gtk_window_set_geometry_hints(GTK_WINDOW(hints_widget_), nullptr, &geometry,
                                    static_cast<GdkWindowHints>(flags));
    } else if (gdk_window_) {
      gdk_window_set_geometry_hints(gdk_window_, &geometry, static_cast<GdkWindowHints>(flags));
    }
  }

  bool UpdateMinimumSizeRequest() {
    if (!widget_ || !GTK_IS_WINDOW(widget_)) return false;
    auto* request = static_cast<MinimumSizeRequest*>(
        g_object_get_data(G_OBJECT(widget_), kMinimumSizeRequest));
    auto* child = gtk_bin_get_child(GTK_BIN(widget_));
    if (!child || (minimum_size_.width <= 0 && minimum_size_.height <= 0)) {
      if (request) g_object_set_data(G_OBJECT(widget_), kMinimumSizeRequest, nullptr);
      return false;
    }
    if (!request) {
      request = new MinimumSizeRequest;
      g_object_set_data_full(G_OBJECT(widget_), kMinimumSizeRequest, request,
                            +[](gpointer data) { delete static_cast<MinimumSizeRequest*>(data); });
    }
    const Layout layout = GetLayout(widget_, gdk_window_);
    const auto content_minimum = [](double value, int decorations) {
      return value > 0 ? static_cast<int>(std::clamp(value - decorations, 1.0,
                                                    static_cast<double>(G_MAXINT))) : -1;
    };
    request->Apply(child,
        content_minimum(minimum_size_.width, layout.frame.width - layout.content.width),
        content_minimum(minimum_size_.height, layout.frame.height - layout.content.height));
    return true;
  }

  void ScheduleGeometryHints() {
    if (hints_refresh_source_) {
      return;
    }
    // GTK finishes its resize bookkeeping after size-allocate. Updating hints
    // inside that signal can lose the queued resize, and native frame extents
    // can still describe the previous allocation. Wait until GTK has settled.
    hints_refresh_source_ = g_idle_add(
        +[](gpointer data) -> gboolean {
          auto* self = static_cast<Impl*>(data);
          self->hints_refresh_source_ = 0;
          if (self->hints_widget_ && gtk_widget_get_realized(self->hints_widget_)) {
            self->gdk_window_ = gtk_widget_get_window(self->hints_widget_);
            self->RefreshGeometryHints();
          }
          return G_SOURCE_REMOVE;
        },
        this);
  }

  void RefreshGeometryHints() {
    if (!gdk_window_ || !gdk_window_is_viewable(gdk_window_)) {
      return;
    }
    const Layout layout = GetLayout(widget_, gdk_window_);
    // Hints describe the GDK surface, whereas the API describes the visible
    // frame: add CSD shadows, or subtract server-side decorations. The CSD
    // title bar already belongs to both the surface and the public frame.
    const int surface_width = gdk_window_get_width(gdk_window_);
    const int surface_height = gdk_window_get_height(gdk_window_);
    const int width = surface_width - layout.frame.width;
    const int height = surface_height - layout.frame.height;
    // The API ratio is the content's, but GTK (client-side, on Wayland) and the
    // X11 window manager apply GDK_HINT_ASPECT to the whole surface. With
    // client-side decorations that includes the header bar and the shadow: a
    // fixed extra size no constant surface ratio can describe. Use the surface
    // ratio that gives the content the requested ratio at its current height,
    // and follow every allocation, so a resize converges on the content ratio.
    double surface_aspect_ratio = 0.0;
    if (aspect_ratio_ > 0 && layout.content.height > 0) {
      const double content_height = layout.content.height;
      surface_aspect_ratio =
          (aspect_ratio_ * content_height + (surface_width - layout.content.width)) /
          (content_height + (surface_height - layout.content.height));
    }
    const bool minimum_via_child = UpdateMinimumSizeRequest();
    if (minimum_via_child != minimum_via_child_ ||
        width != hint_width_offset_ || height != hint_height_offset_ ||
        std::abs(surface_aspect_ratio - surface_aspect_ratio_) > 1e-4) {
      hint_width_offset_ = width;
      hint_height_offset_ = height;
      surface_aspect_ratio_ = surface_aspect_ratio;
      ApplyGeometryHints();
    }
  }

  guint hints_refresh_source_ = 0;
  GtkWidget* hints_widget_ = nullptr;  // Weak; wrapped widgets may die before us.
  Size minimum_size_ = {0, 0};
  bool minimum_via_child_ = false;
  Size maximum_size_ = {-1, -1};
  int hint_width_offset_ = 0;
  int hint_height_offset_ = 0;
  double surface_aspect_ratio_ = 0.0;  // GDK_HINT_ASPECT; 0 until measured.
  GtkWidget* widget_;
  GdkWindow* gdk_window_;
  WindowId id_ = IdAllocator::kInvalidId;
  TitleBarStyle title_bar_style_;
  Color background_color_;
  double aspect_ratio_ = 0.0;
  // What SetContentSize() asked for while the window was not mapped yet. GDK only
  // learns the new size when the window manager confirms it, which is after anything
  // the caller does next — centring the window, say.
  Size requested_content_size_ = {0, 0};
};

#ifdef GDK_WINDOWING_X11
// Whether the window manager lists |state| (an atom name such as
// "_NET_WM_STATE_ABOVE") in the window's _NET_WM_STATE. GDK does not track the
// above/below states it requests, so its window state never shows them.
static bool HasX11WindowState(GdkWindow* surface, const char* state) {
  auto* display = gdk_window_get_display(surface);
  auto* xdisplay = GDK_DISPLAY_XDISPLAY(display);
  const Atom wanted = gdk_x11_get_xatom_by_name_for_display(display, state);
  Atom type = 0;
  int format = 0;
  unsigned long count = 0, remaining = 0;
  unsigned char* data = nullptr;
  bool found = false;
  gdk_x11_display_error_trap_push(display);
  if (XGetWindowProperty(xdisplay, GDK_WINDOW_XID(surface),
                         gdk_x11_get_xatom_by_name_for_display(display, "_NET_WM_STATE"), 0, 64,
                         False, XA_ATOM, &type, &format, &count, &remaining, &data) == Success &&
      data && type == XA_ATOM && format == 32) {
    const auto* atoms = reinterpret_cast<Atom*>(data);
    for (unsigned long i = 0; i < count && !found; ++i) found = atoms[i] == wanted;
  }
  if (data) XFree(data);
  gdk_x11_display_error_trap_pop_ignored(display);
  return found;
}
#endif

// Reports direct changes to the properties WindowPropertyChangedEvent covers:
// the GtkWindow's title, resizable and deletable properties, and the window
// manager's above/below state. The handlers sit on the widget itself, so GTK
// disconnects them when it is destroyed.
static const char* kPropertyObserverKey = "NativeAPIPropertyObserver";

static void RefreshPropertiesOf(GtkWidget* widget) {
  if (!widget || gtk_widget_in_destruction(widget)) return;
  Window window(widget);
  detail::WindowPropertyDispatch::Refresh(window);
}

static void RefreshOcclusionOf(GtkWidget* widget) {
  if (!widget || gtk_widget_in_destruction(widget)) return;
  Window window(widget);
  detail::WindowPropertyDispatch::RefreshOcclusion(window);
}

static bool ObserveWindowProperties(GtkWidget* widget) {
  if (!widget || !GTK_IS_WINDOW(widget) || g_object_get_data(G_OBJECT(widget), kPropertyObserverKey))
    return false;
  g_object_set_data(G_OBJECT(widget), kPropertyObserverKey, GINT_TO_POINTER(1));
  auto on_notify = +[](GObject* object, GParamSpec*, gpointer) {
    RefreshPropertiesOf(GTK_WIDGET(object));
  };
  for (const char* signal : {"notify::title", "notify::resizable", "notify::deletable"})
    g_signal_connect(widget, signal, G_CALLBACK(on_notify), nullptr);
  g_signal_connect(widget, "window-state-event",
                         G_CALLBACK(+[](GtkWidget* self, GdkEventWindowState* event, gpointer) {
                           if (event->changed_mask & (GDK_WINDOW_STATE_ABOVE | GDK_WINDOW_STATE_BELOW |
                                                      GDK_WINDOW_STATE_FULLSCREEN))
                             RefreshPropertiesOf(self);
                           if (event->changed_mask &
                               (GDK_WINDOW_STATE_ICONIFIED | GDK_WINDOW_STATE_WITHDRAWN))
                             RefreshOcclusionOf(self);
                           return FALSE;
                         }),
                         nullptr);
#ifdef GDK_WINDOWING_X11
  // The above/below states only show in _NET_WM_STATE (see HasX11WindowState).
  if (auto* surface = gtk_widget_get_window(widget); surface && GDK_IS_X11_WINDOW(surface)) {
    gdk_window_add_filter(
        surface,
        +[](GdkXEvent* native, GdkEvent*, gpointer data) -> GdkFilterReturn {
          auto* event = static_cast<XEvent*>(native);
          auto* self = static_cast<GtkWidget*>(data);
          if (event->type == PropertyNotify &&
              event->xproperty.atom == gdk_x11_get_xatom_by_name_for_display(
                                           gtk_widget_get_display(self), "_NET_WM_STATE"))
            RefreshPropertiesOf(self);
          return GDK_FILTER_CONTINUE;
        },
        widget);
  }
#endif
  // Occlusion: shown and hidden (minimizing is the window-state-event above).
  auto on_mapping = +[](GtkWidget* self, gpointer) { RefreshOcclusionOf(self); };
  g_signal_connect_after(widget, "map", G_CALLBACK(on_mapping), nullptr);
  g_signal_connect_after(widget, "unmap", G_CALLBACK(on_mapping), nullptr);
  return true;
}

static void AttachGtk3RegistryCleanup(GtkWidget* widget, GdkWindow* gdk_window, WindowId id) {
  static const char* kRegistryCleanupKey = "NativeAPIRegistryCleanup";
  if (id == IdAllocator::kInvalidId) {
    return;
  }
  if (widget && GTK_IS_WIDGET(widget)) {
    if (!g_object_get_data(G_OBJECT(widget), kRegistryCleanupKey)) {
      g_object_set_data(G_OBJECT(widget), kRegistryCleanupKey, GINT_TO_POINTER(1));
      g_signal_connect(widget, "destroy",
                       G_CALLBACK(+[](GtkWidget*, gpointer data) {
                         const WindowId window_id =
                             static_cast<WindowId>(reinterpret_cast<uintptr_t>(data));
                         if (window_id != IdAllocator::kInvalidId) {
                           WindowRegistry::GetInstance().Remove(window_id);
                         }
                       }),
                       reinterpret_cast<gpointer>(static_cast<uintptr_t>(id)));
    }
  } else if (gdk_window) {
    if (!g_object_get_data(G_OBJECT(gdk_window), kRegistryCleanupKey)) {
      g_object_set_data(G_OBJECT(gdk_window), kRegistryCleanupKey, GINT_TO_POINTER(1));
      g_object_weak_ref(
          G_OBJECT(gdk_window),
          +[](gpointer data, GObject*) {
            const WindowId window_id =
                static_cast<WindowId>(reinterpret_cast<uintptr_t>(data));
            if (window_id != IdAllocator::kInvalidId) {
              WindowRegistry::GetInstance().Remove(window_id);
            }
          },
          reinterpret_cast<gpointer>(static_cast<uintptr_t>(id)));
    }
  }
}

Window::Window() {
  // Check if GTK is available
  GdkDisplay* display = gdk_display_get_default();
  if (!display) {
    NATIVEAPI_LOG_ERROR("Window", "No display available for window creation");
    pimpl_ = std::make_unique<Impl>(nullptr, nullptr);
    return;
  }

  // Create a new GTK toplevel window
  GtkWidget* widget = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  if (!widget) {
    NATIVEAPI_LOG_ERROR("Window", "Failed to create GTK window");
    pimpl_ = std::make_unique<Impl>(nullptr, nullptr);
    return;
  }

  // Realize to ensure GdkWindow exists
  if (!gtk_widget_get_realized(widget)) {
    gtk_widget_realize(widget);
  }

  // Obtain GdkWindow
  GdkWindow* gdk_window = gtk_widget_get_window(widget);
  if (!gdk_window) {
    NATIVEAPI_LOG_ERROR("Window", "Failed to get GdkWindow from GTK widget");
    gtk_widget_destroy(widget);
    pimpl_ = std::make_unique<Impl>(nullptr, nullptr);
    return;
  }

  // Allocate and attach a stable WindowId to the native objects
  WindowId id = IdAllocator::Allocate<Window>();
  if (id != IdAllocator::kInvalidId) {
    g_object_set_data(G_OBJECT(widget), kWindowIdKey,
                      reinterpret_cast<gpointer>(static_cast<uintptr_t>(id)));
    g_object_set_data(G_OBJECT(gdk_window), kWindowIdKey,
                      reinterpret_cast<gpointer>(static_cast<uintptr_t>(id)));
  }

  // Only create the instance, don't show the window
  pimpl_ = std::make_unique<Impl>(widget, gdk_window, id);
  AttachGtk3RegistryCleanup(widget, gdk_window, id);
  if (ObserveWindowProperties(widget)) {
    // The values later changes are compared with.
    detail::WindowPropertyDispatch::Refresh(*this);
    detail::WindowPropertyDispatch::RefreshOcclusion(*this);
  }
}

Window::Window(void* native_window) {
  // Wrap existing GdkWindow or GtkWidget
  GtkWidget* widget = nullptr;
  GdkWindow* gdk_window = nullptr;

  // Heuristic: if this looks like a GtkWidget*, use it; otherwise treat as GdkWindow*
  // In our codebase, native Linux window handles should be GtkWidget* (GtkWindow)
  if (native_window && GTK_IS_WIDGET(native_window)) {
    widget = static_cast<GtkWidget*>(native_window);
    if (!gtk_widget_get_realized(widget)) {
      gtk_widget_realize(widget);
    }
    gdk_window = gtk_widget_get_window(widget);
  } else if (native_window && GDK_IS_WINDOW(native_window)) {
    // A GdkWindow*: recover the GtkWidget that owns it, so GetNativeObject()
    // reports the same GtkWindow* whichever handle the wrapper was built from.
    gdk_window = static_cast<GdkWindow*>(native_window);
    gpointer user_data = nullptr;
    gdk_window_get_user_data(gdk_window, &user_data);
    if (user_data && GTK_IS_WIDGET(user_data)) {
      widget = static_cast<GtkWidget*>(user_data);
    }
  }

  // Like the other platforms, a wrapped window gets an ID on first sight, stored
  // on both native objects so every later wrapper and WindowManager agree on it.
  // The widget's ID wins: it is the identity GetNativeObject() reports, and the
  // close gate and the per-window events check it there. WindowManager, which
  // sees windows through their GdkWindow, may have stored one on that alone.
  gpointer existing_id = nullptr;
  if (widget) {
    existing_id = g_object_get_data(G_OBJECT(widget), kWindowIdKey);
  }
  if (!existing_id && gdk_window) {
    existing_id = g_object_get_data(G_OBJECT(gdk_window), kWindowIdKey);
  }
  WindowId allocated_id = IdAllocator::kInvalidId;
  if (existing_id) {
    allocated_id = static_cast<WindowId>(reinterpret_cast<uintptr_t>(existing_id));
    if (gdk_window) {
      g_object_set_data(G_OBJECT(gdk_window), kWindowIdKey, existing_id);
    }
    if (widget) {
      g_object_set_data(G_OBJECT(widget), kWindowIdKey, existing_id);
    }
  } else if (gdk_window || widget) {
    WindowId id = IdAllocator::Allocate<Window>();
    allocated_id = id;
    if (id != IdAllocator::kInvalidId) {
      gpointer data = reinterpret_cast<gpointer>(static_cast<uintptr_t>(id));
      if (gdk_window) {
        g_object_set_data(G_OBJECT(gdk_window), kWindowIdKey, data);
      }
      if (widget) {
        g_object_set_data(G_OBJECT(widget), kWindowIdKey, data);
      }
    }
  }

  pimpl_ = std::make_unique<Impl>(widget, gdk_window, allocated_id);
  AttachGtk3RegistryCleanup(widget, gdk_window, allocated_id);
  if (ObserveWindowProperties(widget)) {
    // The values later changes are compared with.
    detail::WindowPropertyDispatch::Refresh(*this);
    detail::WindowPropertyDispatch::RefreshOcclusion(*this);
  }
}

Window::~Window() {
  ShutdownEmitter();
}

WindowNumber Window::GetNativeNumber() const {
  return 0;
}

WindowId Window::GetId() const {
  if (pimpl_->id_ != IdAllocator::kInvalidId) {
    return pimpl_->id_;
  }
  // Prefer reading ID stored on the native objects
  if (pimpl_->gdk_window_) {
    gpointer data = g_object_get_data(G_OBJECT(pimpl_->gdk_window_), kWindowIdKey);
    if (data) {
      return static_cast<WindowId>(reinterpret_cast<uintptr_t>(data));
    }
  }
  if (pimpl_->widget_) {
    gpointer data = g_object_get_data(G_OBJECT(pimpl_->widget_), kWindowIdKey);
    if (data) {
      return static_cast<WindowId>(reinterpret_cast<uintptr_t>(data));
    }
  }
  return IdAllocator::kInvalidId;
}

static void PresentWindow(GtkWidget* widget);

// Where Blur() hands the keyboard back to: another toplevel of this process
// (weakly held, so a destroyed one is not found again) or, on X11, the window
// another client had active. Focus() and Show() record it on the GtkWindow so
// every wrapper of that window shares it.
static const char* kBlurReturnKey = "NativeAPIBlurReturn";
struct BlurReturnTarget {
  GWeakRef own;
  unsigned long xid = 0;
};

static void FreeBlurReturnTarget(gpointer data) {
  auto* target = static_cast<BlurReturnTarget*>(data);
  g_weak_ref_clear(&target->own);
  delete target;
}

#ifdef GDK_WINDOWING_X11
static unsigned long ActiveX11Window(GdkDisplay* display) {
  auto* xdisplay = GDK_DISPLAY_XDISPLAY(display);
  Atom type = 0;
  int format = 0;
  unsigned long count = 0, remaining = 0;
  unsigned char* data = nullptr;
  unsigned long active = 0;
  gdk_x11_display_error_trap_push(display);
  if (XGetWindowProperty(xdisplay, gdk_x11_get_default_root_xwindow(),
                         gdk_x11_get_xatom_by_name_for_display(display, "_NET_ACTIVE_WINDOW"), 0, 1,
                         False, XA_WINDOW, &type, &format, &count, &remaining, &data) == Success &&
      data && type == XA_WINDOW && format == 32 && count == 1) {
    active = *reinterpret_cast<unsigned long*>(data);
  }
  if (data) XFree(data);
  gdk_x11_display_error_trap_pop_ignored(display);
  return active;
}
#endif

static void RememberBlurReturnTarget(GtkWidget* widget) {
  if (!widget || !GTK_IS_WINDOW(widget)) return;
  // Already focused (a repeated Focus()/Show()): keep the earlier target.
  if (gtk_window_is_active(GTK_WINDOW(widget))) return;
  auto* target = new BlurReturnTarget();
  g_weak_ref_init(&target->own, nullptr);
  bool found = false;
  GList* toplevels = gtk_window_list_toplevels();
  for (GList* item = toplevels; item && !found; item = item->next) {
    if (item->data != widget && gtk_window_is_active(GTK_WINDOW(item->data))) {
      g_weak_ref_set(&target->own, item->data);
      found = true;
    }
  }
  g_list_free(toplevels);
#ifdef GDK_WINDOWING_X11
  auto* display = gtk_widget_get_display(widget);
  if (!found && GDK_IS_X11_DISPLAY(display)) {
    auto* surface = gtk_widget_get_window(widget);
    const unsigned long active = ActiveX11Window(display);
    if (active && (!surface || active != GDK_WINDOW_XID(surface))) {
      target->xid = active;
      found = true;
    }
  }
#endif
  if (!found) {
    FreeBlurReturnTarget(target);
    target = nullptr;  // An unknown previous focus makes an older target stale.
  }
  g_object_set_data_full(G_OBJECT(widget), kBlurReturnKey, target,
                         target ? FreeBlurReturnTarget : nullptr);
}

#ifdef GDK_WINDOWING_X11
// Asks the window manager to activate |xid| as a pager (source 2) would, which
// focus stealing prevention lets through.
static bool ActivateX11Window(GdkWindow* surface, unsigned long xid) {
  auto* display = gdk_window_get_display(surface);
  auto* xdisplay = GDK_DISPLAY_XDISPLAY(display);
  XWindowAttributes attributes;
  gdk_x11_display_error_trap_push(display);
  const bool viewable = XGetWindowAttributes(xdisplay, xid, &attributes) &&
                        attributes.map_state == IsViewable;
  if (viewable) {
    XEvent event = {};
    event.xclient.type = ClientMessage;
    event.xclient.window = xid;
    event.xclient.message_type =
        gdk_x11_get_xatom_by_name_for_display(display, "_NET_ACTIVE_WINDOW");
    event.xclient.format = 32;
    event.xclient.data.l[0] = 2;  // Source indication: pager.
    event.xclient.data.l[1] = gdk_x11_get_server_time(surface);
    event.xclient.data.l[2] = GDK_WINDOW_XID(surface);
    XSendEvent(xdisplay, gdk_x11_get_default_root_xwindow(), False,
               SubstructureRedirectMask | SubstructureNotifyMask, &event);
    XFlush(xdisplay);
  }
  return gdk_x11_display_error_trap_pop(display) == 0 && viewable;
}

// The next window down the window manager's stacking order that a user could
// switch to: viewable, not |own|, and not a dock, desktop or other helper.
static unsigned long NextX11StackingWindow(GdkDisplay* display, unsigned long own) {
  auto* xdisplay = GDK_DISPLAY_XDISPLAY(display);
  const Atom normal = gdk_x11_get_xatom_by_name_for_display(display, "_NET_WM_WINDOW_TYPE_NORMAL");
  const Atom dialog = gdk_x11_get_xatom_by_name_for_display(display, "_NET_WM_WINDOW_TYPE_DIALOG");
  Atom type = 0;
  int format = 0;
  unsigned long count = 0, remaining = 0;
  unsigned char* data = nullptr;
  unsigned long next = 0;
  gdk_x11_display_error_trap_push(display);
  if (XGetWindowProperty(xdisplay, gdk_x11_get_default_root_xwindow(),
                         gdk_x11_get_xatom_by_name_for_display(display, "_NET_CLIENT_LIST_STACKING"),
                         0, 4096, False, XA_WINDOW, &type, &format, &count, &remaining,
                         &data) == Success &&
      data && type == XA_WINDOW && format == 32) {
    const auto* windows = reinterpret_cast<unsigned long*>(data);
    for (unsigned long i = count; i-- > 0 && !next;) {  // Bottom to top: walk down.
      const unsigned long candidate = windows[i];
      XWindowAttributes attributes;
      if (candidate == own || !XGetWindowAttributes(xdisplay, candidate, &attributes) ||
          attributes.map_state != IsViewable)
        continue;
      Atom kind = normal;  // EWMH: a window without a type is a normal one.
      Atom kind_type = 0;
      int kind_format = 0;
      unsigned long kind_count = 0, kind_remaining = 0;
      unsigned char* kind_data = nullptr;
      if (XGetWindowProperty(xdisplay, candidate,
                             gdk_x11_get_xatom_by_name_for_display(display, "_NET_WM_WINDOW_TYPE"),
                             0, 1, False, XA_ATOM, &kind_type, &kind_format, &kind_count,
                             &kind_remaining, &kind_data) == Success &&
          kind_data && kind_count == 1)
        kind = *reinterpret_cast<Atom*>(kind_data);
      if (kind_data) XFree(kind_data);
      if (kind == normal || kind == dialog) next = candidate;
    }
  }
  if (data) XFree(data);
  gdk_x11_display_error_trap_pop_ignored(display);
  return next;
}
#endif

// Gives the keyboard back to the recorded target. Wayland has no way to
// activate another client's surface, so there only an own window qualifies.
static bool ReturnFocusToTarget(GtkWidget* widget) {
  auto* target = static_cast<BlurReturnTarget*>(
      g_object_steal_data(G_OBJECT(widget), kBlurReturnKey));
  if (!target) return false;
  std::unique_ptr<BlurReturnTarget, void (*)(gpointer)> owned(target, FreeBlurReturnTarget);
  if (auto* own = static_cast<GtkWidget*>(g_weak_ref_get(&target->own))) {
    const bool usable = own != widget && gtk_widget_get_visible(own) &&
                        gtk_widget_get_window(own) &&
                        !(gdk_window_get_state(gtk_widget_get_window(own)) & GDK_WINDOW_STATE_ICONIFIED);
    if (usable) PresentWindow(own);
    g_object_unref(own);
    if (usable) return true;
  }
#ifdef GDK_WINDOWING_X11
  auto* surface = gtk_widget_get_window(widget);
  if (target->xid && surface && GDK_IS_X11_WINDOW(surface))
    return ActivateX11Window(surface, target->xid);
#endif
  return false;
}

void Window::Focus() {
  if (!IsFocusable()) return;
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    RememberBlurReturnTarget(pimpl_->widget_);
    PresentWindow(pimpl_->widget_);
  } else if (pimpl_->gdk_window_) {
    gdk_window_focus(pimpl_->gdk_window_, GDK_CURRENT_TIME);
  }
}

void Window::Blur() {
  // Blurring a window without the keyboard focus must not move focus at all.
  if (!IsFocused()) return;
  if (pimpl_->widget_ && ReturnFocusToTarget(pimpl_->widget_)) return;
#ifdef GDK_WINDOWING_X11
  if (pimpl_->gdk_window_ && GDK_IS_X11_WINDOW(pimpl_->gdk_window_)) {
    // No usable target: the window below, as the window manager would pick
    // when this one closed. With none, drop the keyboard focus in place.
    auto* surface = pimpl_->gdk_window_;
    const unsigned long next =
        NextX11StackingWindow(gdk_window_get_display(surface), GDK_WINDOW_XID(surface));
    if (!next || !ActivateX11Window(surface, next)) ReleaseKeyboardFocus(surface);
    return;
  }
#endif
  if (pimpl_->gdk_window_) {
    gdk_window_lower(pimpl_->gdk_window_);
  }
}

bool Window::IsFocused() const {
  // Asking the seat's keyboard for the window at its position is not an option: that
  // call is about pointer position and GDK rejects keyboard devices outright, so it
  // only logs an assertion failure and never finds a window. The toplevel's own
  // state works on both X11 and Wayland.
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    return gtk_window_is_active(GTK_WINDOW(pimpl_->widget_));
  }
  if (!pimpl_->gdk_window_)
    return false;
  return gdk_window_get_state(pimpl_->gdk_window_) & GDK_WINDOW_STATE_FOCUSED;
}

static uint32_t FromGtk3ModifierMask(guint state, GdkKeymap* keymap) {
  uint32_t mods = 0;
  if (state & GDK_SHIFT_MASK) mods |= static_cast<uint32_t>(ModifierKey::Shift);
  if (state & GDK_CONTROL_MASK) mods |= static_cast<uint32_t>(ModifierKey::Ctrl);
  if (state & GDK_MOD1_MASK) mods |= static_cast<uint32_t>(ModifierKey::Alt);
  if (state & (GDK_SUPER_MASK | GDK_META_MASK)) mods |= static_cast<uint32_t>(ModifierKey::Meta);
  if ((state & GDK_LOCK_MASK) || (keymap && gdk_keymap_get_caps_lock_state(keymap))) {
    mods |= static_cast<uint32_t>(ModifierKey::CapsLock);
  }
  if (keymap && gdk_keymap_get_num_lock_state(keymap)) {
    mods |= static_cast<uint32_t>(ModifierKey::NumLock);
  }
  if (keymap && gdk_keymap_get_scroll_lock_state(keymap)) {
    mods |= static_cast<uint32_t>(ModifierKey::ScrollLock);
  }
  return mods;
}

static uint32_t ReadGtk3Modifiers(GtkWidget* widget, bool prefer_current_event) {
  GdkDisplay* display = widget ? gtk_widget_get_display(widget) : gdk_display_get_default();
  GdkKeymap* keymap = display ? gdk_keymap_get_for_display(display) : nullptr;
  GdkModifierType event_state = static_cast<GdkModifierType>(0);
  if (prefer_current_event && gtk_get_current_event_state(&event_state)) {
    return FromGtk3ModifierMask(static_cast<guint>(event_state), keymap);
  }
  const guint state = keymap ? gdk_keymap_get_modifier_state(keymap) : 0;
  return FromGtk3ModifierMask(state, keymap);
}

uint32_t Window::GetCurrentModifiers() const {
  return ReadGtk3Modifiers(pimpl_->widget_, true);
}

bool Window::IsCapsLockOn() const {
  GdkDisplay* display =
      pimpl_->widget_ ? gtk_widget_get_display(pimpl_->widget_) : gdk_display_get_default();
  GdkKeymap* keymap = display ? gdk_keymap_get_for_display(display) : nullptr;
  return keymap && gdk_keymap_get_caps_lock_state(keymap) != FALSE;
}

void Window::StartModifierObservation() {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) || pimpl_->modifier_owner_) {
    return;
  }
  GdkDisplay* display = gtk_widget_get_display(pimpl_->widget_);
  if (!display) {
    display = gdk_display_get_default();
  }
  GdkKeymap* keymap = display ? gdk_keymap_get_for_display(display) : nullptr;
  pimpl_->modifier_owner_ = this;
  pimpl_->last_observed_modifiers_ = ReadGtk3Modifiers(pimpl_->widget_, false);
  pimpl_->has_observed_modifiers_ = true;

  if (keymap) {
    pimpl_->modifier_keymap_ = keymap;
    g_object_add_weak_pointer(G_OBJECT(keymap),
                              reinterpret_cast<gpointer*>(&pimpl_->modifier_keymap_));
    pimpl_->keymap_handler_id_ = g_signal_connect(
        keymap, "state-changed",
        G_CALLBACK(+[](GdkKeymap*, gpointer data) {
          auto* impl = static_cast<Window::Impl*>(data);
          if (!impl || !impl->modifier_owner_ || !impl->widget_) {
            return;
          }
          const uint32_t mods = ReadGtk3Modifiers(impl->widget_, false);
          if (!impl->has_observed_modifiers_ || mods != impl->last_observed_modifiers_) {
            impl->last_observed_modifiers_ = mods;
            impl->has_observed_modifiers_ = true;
            impl->modifier_owner_->Emit(
                WindowModifiersChangedEvent(impl->modifier_owner_->GetId(), mods));
          }
        }),
        pimpl_.get());
  }
  pimpl_->modifier_active_handler_id_ = g_signal_connect(
      pimpl_->widget_, "notify::is-active",
      G_CALLBACK(+[](GObject*, GParamSpec*, gpointer data) {
        auto* impl = static_cast<Window::Impl*>(data);
        if (!impl || !impl->modifier_owner_ || !impl->widget_) {
          return;
        }
        const uint32_t mods = ReadGtk3Modifiers(impl->widget_, false);
        if (!impl->has_observed_modifiers_ || mods != impl->last_observed_modifiers_) {
          impl->last_observed_modifiers_ = mods;
          impl->has_observed_modifiers_ = true;
          impl->modifier_owner_->Emit(
              WindowModifiersChangedEvent(impl->modifier_owner_->GetId(), mods));
        }
      }),
      pimpl_.get());
}

void Window::StopModifierObservation() {
  if (pimpl_) {
    pimpl_->StopModifierMonitoring();
  }
}

WindowFocusId Window::SaveFocus() {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) {
    return IdAllocator::kInvalidId;
  }
  GtkWidget* focused = gtk_window_get_focus(GTK_WINDOW(pimpl_->widget_));
  if (!focused || focused == pimpl_->widget_) {
    return IdAllocator::kInvalidId;
  }
  WindowFocusId focus_id = pimpl_->next_focus_id_++;
  if (focus_id == IdAllocator::kInvalidId) {
    focus_id = pimpl_->next_focus_id_++;
  }
  auto slot = std::make_unique<GtkWidget*>(focused);
  g_object_add_weak_pointer(G_OBJECT(focused), reinterpret_cast<gpointer*>(slot.get()));
  pimpl_->saved_focus_[focus_id] = std::move(slot);
  return focus_id;
}

void Window::ClearFocus() {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) {
    return;
  }
  gtk_window_set_focus(GTK_WINDOW(pimpl_->widget_), nullptr);
}

bool Window::RestoreFocus(WindowFocusId focus_id) {
  auto it = pimpl_->saved_focus_.find(focus_id);
  if (it == pimpl_->saved_focus_.end()) {
    return false;
  }
  auto slot = std::move(it->second);
  pimpl_->saved_focus_.erase(it);
  GtkWidget* target = slot ? *slot : nullptr;
  if (target) {
    g_object_remove_weak_pointer(G_OBJECT(target), reinterpret_cast<gpointer*>(slot.get()));
  }
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) || !target || !GTK_IS_WIDGET(target)) {
    return false;
  }
  if (gtk_widget_get_toplevel(target) != pimpl_->widget_ ||
      !gtk_widget_is_visible(target) || !gtk_widget_is_sensitive(target) ||
      !gtk_widget_get_can_focus(target)) {
    return false;
  }
  gtk_window_set_focus(GTK_WINDOW(pimpl_->widget_), target);
  return gtk_window_get_focus(GTK_WINDOW(pimpl_->widget_)) == target;
}

bool Window::DiscardSavedFocus(WindowFocusId focus_id) {
  auto it = pimpl_->saved_focus_.find(focus_id);
  if (it == pimpl_->saved_focus_.end()) {
    return false;
  }
  if (it->second && *it->second) {
    g_object_remove_weak_pointer(G_OBJECT(*it->second),
                                 reinterpret_cast<gpointer*>(it->second.get()));
  }
  pimpl_->saved_focus_.erase(it);
  return true;
}

bool Window::IsTextComposing() const {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) {
    return false;
  }
  GtkWidget* focus = gtk_window_get_focus(GTK_WINDOW(pimpl_->widget_));
  if (focus && GTK_IS_ENTRY(focus) && gtk_entry_get_visibility(GTK_ENTRY(focus))) {
    PangoLayout* layout = gtk_entry_get_layout(GTK_ENTRY(focus));
    if (layout) {
      const char* layout_text = pango_layout_get_text(layout);
      const char* entry_text = gtk_entry_get_text(GTK_ENTRY(focus));
      if (layout_text && entry_text) {
        return std::strlen(layout_text) != std::strlen(entry_text);
      }
    }
  }
  return false;
}

// Present through GTK so both its iconify-on-map bookkeeping and the WM's
// activation request agree. A bare GDK deiconify is ignored by Mutter.
static void PresentWindow(GtkWidget* widget) {
  auto* window = GTK_WINDOW(widget);
  gtk_window_deiconify(window);
  guint32 timestamp = gtk_get_current_event_time();
#ifdef GDK_WINDOWING_X11
  auto* surface = gtk_widget_get_window(widget);
  if (timestamp == GDK_CURRENT_TIME && surface && GDK_IS_X11_WINDOW(surface)) {
    // Calls from timers/FFI have no input event. Obtain X server time instead
    // of reusing GTK's possibly stale last-user-interaction timestamp.
    timestamp = gdk_x11_get_server_time(surface);
  }
#endif
  // Wayland activation uses the compositor's input serial/token via GDK;
  // an X timestamp (or a locally fabricated clock value) is not applicable.
  gtk_window_present_with_time(window, timestamp);
}

void Window::Show() {
  if (auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, false))
    controls->minimize_on_map = false;
  if (!IsFocusable()) {
    if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_))
      gtk_window_deiconify(GTK_WINDOW(pimpl_->widget_));
    ShowInactive();
  } else if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    RememberBlurReturnTarget(pimpl_->widget_);
    PresentWindow(pimpl_->widget_);
  } else if (pimpl_->widget_) {
    gtk_widget_show(pimpl_->widget_);
  } else if (pimpl_->gdk_window_) {
    gdk_window_show(pimpl_->gdk_window_);
  }
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    if (GdkWindow* gdk_win = gtk_widget_get_window(pimpl_->widget_)) {
      pimpl_->gdk_window_ = gdk_win;
    }
    if (IsFrameless()) {
      GtkWidget* explicit_title_bar = gtk_window_get_titlebar(GTK_WINDOW(pimpl_->widget_));
      if (!explicit_title_bar || !linux_shadow::GtkOwnsGutter(pimpl_->widget_))
        gtk_window_set_decorated(GTK_WINDOW(pimpl_->widget_), FALSE);
      SetHasShadow(HasShadow());
    }
  }
}

void Window::ShowInactive() {
  if (pimpl_->widget_) {
    gtk_widget_show(pimpl_->widget_);
    if (GTK_IS_WINDOW(pimpl_->widget_)) {
      if (GdkWindow* gdk_win = gtk_widget_get_window(pimpl_->widget_)) {
        pimpl_->gdk_window_ = gdk_win;
      }
      if (IsFrameless()) {
        GtkWidget* explicit_title_bar = gtk_window_get_titlebar(GTK_WINDOW(pimpl_->widget_));
        if (!explicit_title_bar || !linux_shadow::GtkOwnsGutter(pimpl_->widget_))
          gtk_window_set_decorated(GTK_WINDOW(pimpl_->widget_), FALSE);
        SetHasShadow(HasShadow());
      }
    }
  } else if (pimpl_->gdk_window_) {
    gdk_window_show_unraised(pimpl_->gdk_window_);
  }
}

void Window::Hide() {
  if (pimpl_->widget_) {
    gtk_widget_hide(pimpl_->widget_);
  } else if (pimpl_->gdk_window_) {
    gdk_window_hide(pimpl_->gdk_window_);
  }
}

bool Window::IsVisible() const {
  if (pimpl_->widget_) {
    return gtk_widget_get_visible(pimpl_->widget_);
  }
  if (pimpl_->gdk_window_) {
    return gdk_window_is_visible(pimpl_->gdk_window_);
  }
  return false;
}

// Whether other windows cover a shown window is not known: X11's
// VisibilityNotify is meaningless under the compositing managers every
// desktop runs (GDK reports one even on Xvfb with Openbox), and Wayland tells
// clients nothing about it.
WindowOcclusionState Window::GetOcclusionState() const {
  GtkWidget* widget = pimpl_->widget_;
  GdkWindow* surface = pimpl_->gdk_window_;
  if (!widget && !surface) return WindowOcclusionState::Unknown;
  if (!IsVisible() || (widget && !gtk_widget_get_mapped(widget)) ||
      (surface && (gdk_window_get_state(surface) &
                   (GDK_WINDOW_STATE_ICONIFIED | GDK_WINDOW_STATE_WITHDRAWN))))
    return WindowOcclusionState::Occluded;
  return WindowOcclusionState::Unknown;
}

bool Window::IsOcclusionStateSupported() {
  return true;
}

void Window::Maximize() {
  if (auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, false))
    ClearFullscreenRestore(*controls);
  if (pimpl_->gdk_window_) {
    AllowProgrammaticWindowControl(pimpl_->widget_, pimpl_->gdk_window_, true);
    // GTK owns the requested pre-map state of a GtkWindow. Calling GDK
    // directly makes the first map overwrite a maximize requested by a host
    // such as Flutter before its first native frame is presented.
    if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_))
      gtk_window_maximize(GTK_WINDOW(pimpl_->widget_));
    else
      gdk_window_maximize(pimpl_->gdk_window_);
  }
}

void Window::Unmaximize() {
  if (pimpl_->gdk_window_) {
    if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_))
      gtk_window_unmaximize(GTK_WINDOW(pimpl_->widget_));
    else
      gdk_window_unmaximize(pimpl_->gdk_window_);
  }
}

bool Window::IsMaximized() const {
  if (!pimpl_->gdk_window_)
    return false;
  GdkWindowState state = gdk_window_get_state(pimpl_->gdk_window_);
  return state & GDK_WINDOW_STATE_MAXIMIZED;
}

void Window::Minimize() {
  if (pimpl_->gdk_window_) {
    AllowProgrammaticWindowControl(pimpl_->widget_, pimpl_->gdk_window_, false);
    if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
#ifdef GDK_WINDOWING_WAYLAND
      // GTK applies iconify_initially before creating the xdg_toplevel, where
      // GDK Wayland silently drops it. Repeat once after that native map.
      if (!gtk_widget_get_mapped(pimpl_->widget_) && GDK_IS_WAYLAND_WINDOW(pimpl_->gdk_window_))
        GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, true)->minimize_on_map = true;
#endif
      gtk_window_iconify(GTK_WINDOW(pimpl_->widget_));
    } else {
      gdk_window_iconify(pimpl_->gdk_window_);
    }
  }
}

void Window::Restore() {
  if (auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, false))
    controls->minimize_on_map = false;
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    if (IsFocusable())
      PresentWindow(pimpl_->widget_);
    else {
      gtk_window_deiconify(GTK_WINDOW(pimpl_->widget_));
      ShowInactive();
    }
  } else if (pimpl_->gdk_window_) {
    gdk_window_deiconify(pimpl_->gdk_window_);
    if (IsFocusable()) gdk_window_focus(pimpl_->gdk_window_, GDK_CURRENT_TIME);
  }
}

bool Window::IsMinimized() const {
  if (!pimpl_->gdk_window_)
    return false;
  GdkWindowState state = gdk_window_get_state(pimpl_->gdk_window_);
  return state & GDK_WINDOW_STATE_ICONIFIED;
}

void Window::SetFullScreen(bool is_full_screen) {
  if (!pimpl_->gdk_window_)
    return;
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    if (is_full_screen) {
      if (auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, false))
        ClearFullscreenRestore(*controls);
    }
#ifdef GDK_WINDOWING_WAYLAND
    if (!gtk_widget_get_mapped(pimpl_->widget_) && GDK_IS_WAYLAND_WINDOW(pimpl_->gdk_window_)) {
      auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, true);
      controls->fullscreen_pending = true;
      controls->requested_fullscreen = is_full_screen;
      if (is_full_screen && !(gdk_window_get_state(pimpl_->gdk_window_) & GDK_WINDOW_STATE_MAXIMIZED))
        gtk_window_get_size(GTK_WINDOW(pimpl_->widget_), &controls->fullscreen_restore_width,
                            &controls->fullscreen_restore_height);
      else
        controls->fullscreen_restore_width = controls->fullscreen_restore_height = 0;
      gtk_widget_queue_resize(pimpl_->widget_);
      return;
    }
#endif
    if (is_full_screen) {
      gtk_window_fullscreen(GTK_WINDOW(pimpl_->widget_));
    } else {
      auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, false);
      if (controls && controls->fullscreen_restore_width > 0 && IsFullScreen()) {
        controls->restore_after_fullscreen = true;
        // Initial Wayland configures can replace GDK's saved normal size with
        // the monitor size. Seed the pre-map request before leaving fullscreen.
        gtk_window_resize(GTK_WINDOW(pimpl_->widget_), controls->fullscreen_restore_width,
                          controls->fullscreen_restore_height);
        gdk_window_resize(pimpl_->gdk_window_, controls->fullscreen_restore_width,
                          controls->fullscreen_restore_height);
      }
      if (controls && !IsFullScreen() && !controls->restore_after_fullscreen) {
        controls->fullscreen_restore_width = controls->fullscreen_restore_height = 0;
        controls->restore_after_fullscreen = false;
      }
      gtk_window_unfullscreen(GTK_WINDOW(pimpl_->widget_));
      // Mutter can infer a maximized restore state from the first fullscreen
      // buffer. Explicitly retain the normal state captured before initial map.
      if (controls && controls->restore_after_fullscreen) {
        ExpireFullscreenRestore(pimpl_->widget_, *controls);
        gtk_window_unmaximize(GTK_WINDOW(pimpl_->widget_));
      }
    }
  } else {
    if (is_full_screen) gdk_window_fullscreen(pimpl_->gdk_window_);
    else gdk_window_unfullscreen(pimpl_->gdk_window_);
  }
}

bool Window::IsFullScreen() const {
  if (!pimpl_->gdk_window_)
    return false;
  GdkWindowState state = gdk_window_get_state(pimpl_->gdk_window_);
  return state & GDK_WINDOW_STATE_FULLSCREEN;
}

void Window::SetBounds(Rectangle bounds) {
  const Decorations decorations = GetDecorations(pimpl_->widget_, pimpl_->gdk_window_);
  SetContentBounds({bounds.x + decorations.left, bounds.y + decorations.top,
                    bounds.width - decorations.left - decorations.right,
                    bounds.height - decorations.top - decorations.bottom});
}

Rectangle Window::GetBounds() const {
  const Point position = GetPosition();
  const Size size = GetSize();
  return {position.x, position.y, size.width, size.height};
}

void Window::SetSize(Size size, bool animate) {
  const Decorations decorations = GetDecorations(pimpl_->widget_, pimpl_->gdk_window_);
  SetContentSize({size.width - decorations.left - decorations.right,
                  size.height - decorations.top - decorations.bottom});
}

Size Window::GetSize() const {
  const Decorations decorations = GetDecorations(pimpl_->widget_, pimpl_->gdk_window_);
  const Size content = GetContentSize();
  return {content.width + decorations.left + decorations.right,
          content.height + decorations.top + decorations.bottom};
}

void Window::SetContentSize(Size size) {
  if (auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, false);
      controls && controls->restore_after_fullscreen)
    ClearFullscreenRestore(*controls);
  if (pimpl_->widget_ && !gtk_widget_get_mapped(pimpl_->widget_)) {
    pimpl_->requested_content_size_ = size;
    if (auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, false);
        controls && controls->fullscreen_pending && controls->requested_fullscreen &&
        controls->fullscreen_restore_width > 0) {
      controls->fullscreen_restore_width = static_cast<gint>(size.width);
      controls->fullscreen_restore_height = static_cast<gint>(size.height);
    }
  }
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    size.width += linux_shadow::Gutter(pimpl_->widget_) * 2;
    size.height += linux_shadow::Gutter(pimpl_->widget_) * 2;
    linux_shadow::NoteRequestedSize(pimpl_->widget_, (gint)size.width, (gint)size.height);
    GtkWindow* gtk_window = GTK_WINDOW(pimpl_->widget_);
    if (!gtk_window_get_resizable(gtk_window)) {
      // GTK derives a non-resizable window's fixed geometry from its default
      // size. Updating only the resize request cannot shrink that geometry.
      gtk_window_set_default_size(gtk_window, (gint)size.width, (gint)size.height);
    }
    if (!gtk_widget_get_mapped(pimpl_->widget_)) {
      // Windows are realized as soon as they are created, and GTK then maps them at
      // whatever size the GdkWindow already has: a resize requested in between is
      // forgotten. Set all three, so the size holds whenever it is asked for.
      gtk_window_set_default_size(gtk_window, (gint)size.width, (gint)size.height);
      if (pimpl_->gdk_window_) {
        gdk_window_resize(pimpl_->gdk_window_, (gint)size.width, (gint)size.height);
      }
    }
    gtk_window_resize(gtk_window, (gint)size.width, (gint)size.height);
  } else if (pimpl_->gdk_window_) {
    gdk_window_resize(pimpl_->gdk_window_, (gint)size.width, (gint)size.height);
  }
}

Size Window::GetContentSize() const {
  if (pimpl_->widget_ && !gtk_widget_get_mapped(pimpl_->widget_) &&
      pimpl_->requested_content_size_.width > 0) {
    return pimpl_->requested_content_size_;
  }
  if (!pimpl_->gdk_window_) {
    return {0, 0};
  }
  if (!gdk_window_is_viewable(pimpl_->gdk_window_)) {
    return {static_cast<double>(gdk_window_get_width(pimpl_->gdk_window_)),
            static_cast<double>(gdk_window_get_height(pimpl_->gdk_window_))};
  }
  // Not the GdkWindow's size: with client-side decorations that includes the title bar
  // and the shadow, and would not be what SetContentSize() was given.
  const Layout layout = GetLayout(pimpl_->widget_, pimpl_->gdk_window_);
  return {static_cast<double>(layout.content.width),
          static_cast<double>(layout.content.height)};
}

void Window::SetContentBounds(Rectangle bounds) {
  const Decorations decorations = GetDecorations(pimpl_->widget_, pimpl_->gdk_window_);
  // gtk_window_move() takes the frame's corner, so the content lands where asked.
  SetPosition({bounds.x - decorations.left, bounds.y - decorations.top});
  SetContentSize({bounds.width, bounds.height});
}

Rectangle Window::GetContentBounds() const {
  if (!pimpl_->gdk_window_) {
    return {0, 0, 0, 0};
  }
  if (!gdk_window_is_viewable(pimpl_->gdk_window_)) {
    gint origin_x = 0;
    gint origin_y = 0;
    gdk_window_get_origin(pimpl_->gdk_window_, &origin_x, &origin_y);
    const Size size = GetContentSize();
    return {static_cast<double>(origin_x), static_cast<double>(origin_y), size.width,
            size.height};
  }
  const Layout layout = GetLayout(pimpl_->widget_, pimpl_->gdk_window_);
  return {static_cast<double>(layout.content.x), static_cast<double>(layout.content.y),
          static_cast<double>(layout.content.width),
          static_cast<double>(layout.content.height)};
}

Point Window::ClientToScreen(Point client_point) const {
  if (!pimpl_->gdk_window_ || gdk_window_is_destroyed(pimpl_->gdk_window_)) {
    return {0.0, 0.0};
  }
  const Rectangle content = GetContentBounds();
  return {content.x + client_point.x, content.y + client_point.y};
}

Point Window::ScreenToClient(Point screen_point) const {
  if (!pimpl_->gdk_window_ || gdk_window_is_destroyed(pimpl_->gdk_window_)) {
    return {0.0, 0.0};
  }
  const Rectangle content = GetContentBounds();
  return {screen_point.x - content.x, screen_point.y - content.y};
}

EdgeInsets Window::GetFrameInsets() const {
  if (!pimpl_->gdk_window_ || gdk_window_is_destroyed(pimpl_->gdk_window_)) {
    return {0.0, 0.0, 0.0, 0.0};
  }
  const Decorations decorations = GetDecorations(pimpl_->widget_, pimpl_->gdk_window_);
  return {static_cast<double>(decorations.top), static_cast<double>(decorations.right),
          static_cast<double>(decorations.bottom), static_cast<double>(decorations.left)};
}

void Window::SetMinimumSize(Size size) {
  pimpl_->minimum_size_ = size;
  pimpl_->RefreshGeometryHints();
  pimpl_->ApplyGeometryHints();
}

Size Window::GetMinimumSize() const {
  return pimpl_->minimum_size_;
}

void Window::SetMaximumSize(Size size) {
  pimpl_->maximum_size_ = size;
  pimpl_->RefreshGeometryHints();
  pimpl_->ApplyGeometryHints();
}

void Window::SetAspectRatio(double aspect_ratio) {
  pimpl_->aspect_ratio_ = aspect_ratio > 0.0 ? aspect_ratio : 0.0;
  pimpl_->surface_aspect_ratio_ = 0.0;  // Derived from the old ratio; re-measure.
  pimpl_->RefreshGeometryHints();
  pimpl_->ApplyGeometryHints();
}

double Window::GetAspectRatio() const {
  return pimpl_->aspect_ratio_;
}

Size Window::GetMaximumSize() const {
  return pimpl_->maximum_size_;
}

void Window::SetResizable(bool is_resizable) {
  detail::WindowPropertyScope property_scope(*this);
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    auto* window = GTK_WINDOW(pimpl_->widget_);
    if (!is_resizable && gtk_window_get_resizable(window)) {
      // Preserve the current size rather than reverting to an old default when
      // GTK computes the fixed-size hints. Use GTK's content coordinates so CSD
      // title bars and shadows are accounted for exactly once.
      gint width = 0;
      gint height = 0;
      gtk_window_get_size(window, &width, &height);
      gtk_window_set_default_size(window, width, height);
    }
    gtk_window_set_resizable(window, is_resizable);
  }
}

bool Window::IsResizable() const {
  return pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)
             ? gtk_window_get_resizable(GTK_WINDOW(pimpl_->widget_))
             : true;
}

void Window::SetMovable(bool is_movable) {
  detail::WindowPropertyScope property_scope(*this);
  auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, true);
  if (controls) {
    controls->movable = is_movable;
    ApplyWindowControls(pimpl_->widget_, pimpl_->gdk_window_, *controls);
  }
}

bool Window::IsMovable() const {
  const auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, false);
  return controls ? controls->movable : true;
}

void Window::SetMinimizable(bool is_minimizable) {
  detail::WindowPropertyScope property_scope(*this);
  auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, true);
  if (controls) {
    controls->minimizable = is_minimizable;
    ApplyWindowControls(pimpl_->widget_, pimpl_->gdk_window_, *controls);
  }
}

bool Window::IsMinimizable() const {
  const auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, false);
  return controls ? controls->minimizable : true;
}

void Window::SetMaximizable(bool is_maximizable) {
  detail::WindowPropertyScope property_scope(*this);
  auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, true);
  if (controls) {
    controls->maximizable = is_maximizable;
    ApplyWindowControls(pimpl_->widget_, pimpl_->gdk_window_, *controls);
  }
}

bool Window::IsMaximizable() const {
  const auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, false);
  return controls ? controls->maximizable : true;
}

void Window::SetFullScreenable(bool is_full_screenable) {
  detail::WindowPropertyScope property_scope(*this);
  // Provide stub implementation
}

bool Window::IsFullScreenable() const {
  return true;  // Default assumption
}

void Window::SetClosable(bool is_closable) {
  detail::WindowPropertyScope property_scope(*this);
  auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, true);
  if (controls) {
    controls->closable = is_closable;
    if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
      gtk_window_set_deletable(GTK_WINDOW(pimpl_->widget_), is_closable);
    }
    ApplyWindowControls(pimpl_->widget_, pimpl_->gdk_window_, *controls);
  }
}

bool Window::IsClosable() const {
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    return gtk_window_get_deletable(GTK_WINDOW(pimpl_->widget_));
  }
  const auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, false);
  return controls ? controls->closable : true;
}

void Window::SetWindowControlButtonsVisible(bool is_visible) {
  detail::WindowPropertyScope property_scope(*this);
  auto* surface = pimpl_->widget_ ? gtk_widget_get_window(pimpl_->widget_) : pimpl_->gdk_window_;
  auto* controls = GetWindowControls(pimpl_->widget_, surface, true);
  if (!controls) return;
  if (!controls->decorations_saved && surface) {
    if (!gdk_window_get_decorations(surface, &controls->decorations))
      controls->decorations = GDK_DECOR_ALL;
    controls->decorations_saved = true;
  }
  controls->buttons_visible = is_visible;
  controls->buttons_visibility_set = true;
  ApplyWindowControls(pimpl_->widget_, surface, *controls);
}

bool Window::IsWindowControlButtonsVisible() const {
  auto* surface = pimpl_->widget_ ? gtk_widget_get_window(pimpl_->widget_) : pimpl_->gdk_window_;
  if (!surface || gdk_window_is_destroyed(surface) ||
      GetTitleBarStyle() == TitleBarStyle::Hidden ||
      (gdk_window_get_state(surface) & GDK_WINDOW_STATE_FULLSCREEN)) return false;
  if (auto* header = WindowHeaderBar(pimpl_->widget_))
    return gtk_widget_get_visible(header) &&
           gtk_header_bar_get_show_close_button(GTK_HEADER_BAR(header));
  const auto* controls = GetWindowControls(pimpl_->widget_, surface, false);
  return !controls || controls->buttons_visible;
}

void Window::SetAlwaysOnTop(bool is_always_on_top) {
  detail::WindowPropertyScope property_scope(*this);
  if (pimpl_->gdk_window_) {
    gdk_window_set_keep_above(pimpl_->gdk_window_, is_always_on_top);
  }
}

bool Window::IsAlwaysOnTop() const {
  if (!pimpl_->gdk_window_)
    return false;
#ifdef GDK_WINDOWING_X11
  if (GDK_IS_X11_WINDOW(pimpl_->gdk_window_))
    return HasX11WindowState(pimpl_->gdk_window_, "_NET_WM_STATE_ABOVE");
#endif
  GdkWindowState state = gdk_window_get_state(pimpl_->gdk_window_);
  return state & GDK_WINDOW_STATE_ABOVE;
}

bool Window::SetLevel(WindowLevel level) {
  if (!pimpl_->gdk_window_) return false;
  SetAlwaysOnTop(level != WindowLevel::Normal);
  g_object_set_data(G_OBJECT(pimpl_->gdk_window_), "NativeAPIWindowLevel",
                    GINT_TO_POINTER(static_cast<int>(level)));
  return true;
}

WindowLevel Window::GetLevel() const {
  if (!pimpl_->gdk_window_ || !IsAlwaysOnTop()) return WindowLevel::Normal;
  int stored = GPOINTER_TO_INT(
      g_object_get_data(G_OBJECT(pimpl_->gdk_window_), "NativeAPIWindowLevel"));
  auto level = static_cast<WindowLevel>(stored);
  return level == WindowLevel::Normal ? WindowLevel::Floating : level;
}

void Window::SetAlwaysOnBottom(bool is_always_on_bottom) {
  detail::WindowPropertyScope property_scope(*this);
  // GDK clears _NET_WM_STATE_ABOVE when setting BELOW and vice versa, so the two
  // settings are naturally exclusive here.
  if (pimpl_->gdk_window_) {
    gdk_window_set_keep_below(pimpl_->gdk_window_, is_always_on_bottom);
  }
}

bool Window::IsAlwaysOnBottom() const {
  if (!pimpl_->gdk_window_)
    return false;
#ifdef GDK_WINDOWING_X11
  if (GDK_IS_X11_WINDOW(pimpl_->gdk_window_))
    return HasX11WindowState(pimpl_->gdk_window_, "_NET_WM_STATE_BELOW");
#endif
  GdkWindowState state = gdk_window_get_state(pimpl_->gdk_window_);
  return state & GDK_WINDOW_STATE_BELOW;
}

// GDK tells a Wayland compositor about the parent when the child is mapped or the
// relationship changes - and only if the parent has a surface by then. A child that
// is mapped before its parent (an embedding framework decides the order) would stay
// without one for good, so the relationship is announced again once the parent is up.
static gboolean OnParentMappedAnnounceChild(GtkWidget* parent, GdkEvent* event, gpointer data) {
  (void)event;
  GtkWidget* child = GTK_WIDGET(data);
  if (GTK_IS_WINDOW(child) && gtk_window_get_transient_for(GTK_WINDOW(child)) == GTK_WINDOW(parent)) {
    gtk_window_set_transient_for(GTK_WINDOW(child), nullptr);
    gtk_window_set_transient_for(GTK_WINDOW(child), GTK_WINDOW(parent));
  }
  g_signal_handlers_disconnect_matched(parent, static_cast<GSignalMatchType>(
                                                   G_SIGNAL_MATCH_FUNC | G_SIGNAL_MATCH_DATA),
                                       0, 0, nullptr,
                                       reinterpret_cast<gpointer>(OnParentMappedAnnounceChild),
                                       child);
  return FALSE;
}

bool Window::SetParentWindow(std::shared_ptr<Window> parent) {
  GtkWidget* widget = static_cast<GtkWidget*>(GetNativeObject());
  if (!widget || !GTK_IS_WINDOW(widget)) {
    return false;
  }
  GtkWindow* parent_window = nullptr;
  if (parent) {
    GtkWidget* parent_widget = static_cast<GtkWidget*>(parent->GetNativeObject());
    if (!parent_widget || !GTK_IS_WINDOW(parent_widget)) {
      return false;
    }
    parent_window = GTK_WINDOW(parent_widget);
    // Neither itself nor one of its own descendants
    for (GtkWindow* ancestor = parent_window; ancestor;
         ancestor = gtk_window_get_transient_for(ancestor)) {
      if (ancestor == GTK_WINDOW(widget)) {
        return false;
      }
    }
  }
  gtk_window_set_transient_for(GTK_WINDOW(widget), parent_window);
  if (parent_window && !gtk_widget_get_mapped(GTK_WIDGET(parent_window))) {
    // Disconnected with the child, should that go away first
    g_signal_connect_object(parent_window, "map-event",
                            G_CALLBACK(OnParentMappedAnnounceChild), widget, G_CONNECT_AFTER);
  }
  if (auto* state = g_object_get_data(G_OBJECT(widget), "NativeAPIGtk3LightDismiss")) {
    // Refresh parent button-press monitoring when the transient parent changes.
    using RefreshFn = void (*)(gpointer);
    if (auto refresh = reinterpret_cast<RefreshFn>(
            g_object_get_data(G_OBJECT(widget), "NativeAPIGtk3LightDismissRefresh"))) {
      refresh(state);
    }
  }
  return true;
}

std::shared_ptr<Window> Window::GetParentWindow() const {
  GtkWidget* widget = static_cast<GtkWidget*>(GetNativeObject());
  if (!widget || !GTK_IS_WINDOW(widget)) {
    return nullptr;
  }
  GtkWindow* parent_window = gtk_window_get_transient_for(GTK_WINDOW(widget));
  if (!parent_window) {
    return nullptr;
  }
  // The wrapper takes the ID the native window already carries, which is how
  // the registered Window for it, if there is one, is found.
  auto wrapper = std::make_shared<Window>(static_cast<void*>(parent_window));
  auto registered = WindowManager::GetInstance().Get(wrapper->GetId());
  return registered ? registered : wrapper;
}

void Window::SetNonActivating(bool is_non_activating) {
  auto* object = FocusPolicyObject(pimpl_->widget_, pimpl_->gdk_window_);
  if (!object) return;
  // Remember the independently requested focusability before suppressing it.
  if (!g_object_get_data(object, kFocusableKey))
    g_object_set_data(object, kFocusableKey,
                     GINT_TO_POINTER(AcceptsFocus(pimpl_->widget_, pimpl_->gdk_window_) ? 1 : 2));
  g_object_set_data(object, kNonActivatingKey, GINT_TO_POINTER(is_non_activating));
  ApplyFocusPolicy(pimpl_->widget_, pimpl_->gdk_window_);
}

bool Window::IsNonActivating() const {
  auto* object = FocusPolicyObject(pimpl_->widget_, pimpl_->gdk_window_);
  return object && g_object_get_data(object, kNonActivatingKey);
}

namespace {

constexpr const char* kGtk3LightDismissKey = "NativeAPIGtk3LightDismiss";
constexpr const char* kGtk3LightDismissRefreshKey = "NativeAPIGtk3LightDismissRefresh";

std::vector<GtkWidget*>& ActiveGtk3LightDismissWindows() {
  static auto* windows = new std::vector<GtkWidget*>();
  return *windows;
}

bool IsGtk3TransientDescendant(GtkWindow* ancestor, GtkWindow* candidate) {
  if (!ancestor || !candidate) {
    return false;
  }
  GtkWindow* current = candidate;
  for (int depth = 0; current && depth < 64; ++depth) {
    if (current == ancestor) {
      return true;
    }
    GtkWindow* parent = gtk_window_get_transient_for(current);
    if (parent == current) {
      break;
    }
    current = parent;
  }
  return false;
}

bool HasVisibleGtk3LightDismissChild(GtkWidget* ancestor) {
  if (!ancestor || !GTK_IS_WINDOW(ancestor)) {
    return false;
  }
  for (GtkWidget* other : ActiveGtk3LightDismissWindows()) {
    if (other && other != ancestor && GTK_IS_WINDOW(other) && gtk_widget_get_visible(other) &&
        IsGtk3TransientDescendant(GTK_WINDOW(ancestor), GTK_WINDOW(other))) {
      return true;
    }
  }
  return false;
}

void EmitGtk3LightDismiss(GtkWidget* widget) {
  if (!widget || !GTK_IS_WINDOW(widget) || !gtk_widget_get_visible(widget)) {
    return;
  }
  gpointer data = g_object_get_data(G_OBJECT(widget), kWindowIdKey);
  if (!data) {
    return;
  }
  const WindowId id = static_cast<WindowId>(reinterpret_cast<uintptr_t>(data));
  if (id == IdAllocator::kInvalidId) {
    return;
  }
  detail::EmitObservedWindowEvent(WindowDismissRequestedEvent(id));
}

struct Gtk3LightDismissState {
  GtkWidget* widget = nullptr;
  bool enabled = false;
  gulong key_handler_id = 0;
  gulong active_handler_id = 0;
  gulong destroy_handler_id = 0;
  GtkWidget* watched_parent = nullptr;
  gulong parent_button_handler_id = 0;

  void DetachParentMonitor() {
    if (watched_parent) {
      if (parent_button_handler_id &&
          g_signal_handler_is_connected(watched_parent, parent_button_handler_id)) {
        g_signal_handler_disconnect(watched_parent, parent_button_handler_id);
      }
      g_object_remove_weak_pointer(G_OBJECT(watched_parent),
                                   reinterpret_cast<gpointer*>(&watched_parent));
      watched_parent = nullptr;
    }
    parent_button_handler_id = 0;
  }

  void DetachAll(bool widget_alive = true) {
    DetachParentMonitor();
    auto& active = ActiveGtk3LightDismissWindows();
    active.erase(std::remove(active.begin(), active.end(), widget), active.end());
    if (widget_alive && widget && GTK_IS_WIDGET(widget)) {
      if (key_handler_id && g_signal_handler_is_connected(widget, key_handler_id)) {
        g_signal_handler_disconnect(widget, key_handler_id);
      }
      if (active_handler_id && g_signal_handler_is_connected(widget, active_handler_id)) {
        g_signal_handler_disconnect(widget, active_handler_id);
      }
      if (destroy_handler_id && g_signal_handler_is_connected(widget, destroy_handler_id)) {
        g_signal_handler_disconnect(widget, destroy_handler_id);
      }
    }
    key_handler_id = 0;
    active_handler_id = 0;
    destroy_handler_id = 0;
  }

  static void OnDestroy(GtkWidget*, gpointer data) {
    auto* self = static_cast<Gtk3LightDismissState*>(data);
    if (!self) {
      return;
    }
    self->enabled = false;
    self->DetachAll(true);
    self->widget = nullptr;
  }

  static gboolean OnKeyPress(GtkWidget* widget, GdkEventKey* event, gpointer data) {
    auto* self = static_cast<Gtk3LightDismissState*>(data);
    if (!self || !self->enabled || !event || event->keyval != GDK_KEY_Escape) {
      return FALSE;
    }
    if (gtk_widget_get_visible(widget) && !HasVisibleGtk3LightDismissChild(widget)) {
      EmitGtk3LightDismiss(widget);
    }
    return FALSE;
  }

  static void OnIsActiveChanged(GtkWidget* widget, GParamSpec*, gpointer data) {
    auto* self = static_cast<Gtk3LightDismissState*>(data);
    if (!self || !self->enabled || !widget || !GTK_IS_WINDOW(widget) ||
        !gtk_widget_get_visible(widget)) {
      return;
    }
    if (gtk_window_is_active(GTK_WINDOW(widget))) {
      return;
    }
    GList* toplevels = gtk_window_list_toplevels();
    bool active_descendant = false;
    for (GList* item = toplevels; item; item = item->next) {
      if (GTK_IS_WINDOW(item->data) && gtk_window_is_active(GTK_WINDOW(item->data)) &&
          IsGtk3TransientDescendant(GTK_WINDOW(widget), GTK_WINDOW(item->data))) {
        active_descendant = true;
        break;
      }
    }
    g_list_free(toplevels);
    if (!active_descendant) {
      EmitGtk3LightDismiss(widget);
    }
  }

  static gboolean OnParentButtonPress(GtkWidget*, GdkEventButton*, gpointer data) {
    auto* self = static_cast<Gtk3LightDismissState*>(data);
    if (!self || !self->enabled || !self->widget || !gtk_widget_get_visible(self->widget)) {
      return FALSE;
    }
    EmitGtk3LightDismiss(self->widget);
    return FALSE;
  }

  void RefreshParentMonitor() {
    DetachParentMonitor();
    if (!enabled || !widget || !GTK_IS_WINDOW(widget)) {
      return;
    }
    GtkWindow* parent = gtk_window_get_transient_for(GTK_WINDOW(widget));
    if (!parent || !GTK_IS_WIDGET(parent)) {
      return;
    }
    watched_parent = GTK_WIDGET(parent);
    g_object_add_weak_pointer(G_OBJECT(watched_parent),
                              reinterpret_cast<gpointer*>(&watched_parent));
    gtk_widget_add_events(watched_parent, GDK_BUTTON_PRESS_MASK);
    parent_button_handler_id = g_signal_connect(watched_parent, "button-press-event",
                                                G_CALLBACK(OnParentButtonPress), this);
  }
};

void RefreshGtk3LightDismissState(gpointer data) {
  auto* state = static_cast<Gtk3LightDismissState*>(data);
  if (state && state->enabled) {
    state->RefreshParentMonitor();
  }
}

void DestroyGtk3LightDismissState(gpointer data) {
  auto* state = static_cast<Gtk3LightDismissState*>(data);
  if (!state) {
    return;
  }
  state->enabled = false;
  state->DetachAll(false);
  delete state;
}

}  // namespace

bool Window::SetLightDismiss(bool is_light_dismiss) {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) ||
      (pimpl_->gdk_window_ && gdk_window_is_destroyed(pimpl_->gdk_window_))) {
    return false;
  }
  auto* state = static_cast<Gtk3LightDismissState*>(
      g_object_get_data(G_OBJECT(pimpl_->widget_), kGtk3LightDismissKey));
  if (!is_light_dismiss) {
    if (state) {
      state->enabled = false;
      state->DetachAll();
    }
    return true;
  }
  if (!state) {
    state = new Gtk3LightDismissState();
    state->widget = pimpl_->widget_;
    g_object_set_data(G_OBJECT(pimpl_->widget_), kGtk3LightDismissRefreshKey,
                      reinterpret_cast<gpointer>(&RefreshGtk3LightDismissState));
    g_object_set_data_full(G_OBJECT(pimpl_->widget_), kGtk3LightDismissKey, state,
                           DestroyGtk3LightDismissState);
  }
  if (!state->enabled) {
    state->enabled = true;
    auto& active = ActiveGtk3LightDismissWindows();
    if (std::find(active.begin(), active.end(), pimpl_->widget_) == active.end()) {
      active.push_back(pimpl_->widget_);
    }
    gtk_widget_add_events(pimpl_->widget_, GDK_KEY_PRESS_MASK);
    state->key_handler_id = g_signal_connect(
        pimpl_->widget_, "key-press-event", G_CALLBACK(Gtk3LightDismissState::OnKeyPress), state);
    state->active_handler_id = g_signal_connect(
        pimpl_->widget_, "notify::is-active",
        G_CALLBACK(Gtk3LightDismissState::OnIsActiveChanged), state);
    state->destroy_handler_id = g_signal_connect(
        pimpl_->widget_, "destroy", G_CALLBACK(Gtk3LightDismissState::OnDestroy), state);
    state->RefreshParentMonitor();
  }
  return true;
}

bool Window::IsLightDismiss() const {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_) ||
      (pimpl_->gdk_window_ && gdk_window_is_destroyed(pimpl_->gdk_window_))) {
    return false;
  }
  const auto* state = static_cast<Gtk3LightDismissState*>(
      g_object_get_data(G_OBJECT(pimpl_->widget_), kGtk3LightDismissKey));
  return state && state->enabled;
}

void Window::SetPosition(Point point) {
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    // gtk_window_move() positions the frame, and remembers the position for a window
    // that is not mapped yet — which gdk_window_move() does not.
    const int margin = linux_shadow::Gutter(pimpl_->widget_);
    gtk_window_move(GTK_WINDOW(pimpl_->widget_), (gint)point.x - margin, (gint)point.y - margin);
  } else if (pimpl_->gdk_window_) {
    gdk_window_move(pimpl_->gdk_window_, (gint)point.x, (gint)point.y);
  }
}

Point Window::GetPosition() const {
  if (!pimpl_->gdk_window_) {
    return {0, 0};
  }
  if (!gdk_window_is_viewable(pimpl_->gdk_window_)) {
    GdkRectangle frame = {};
    gdk_window_get_frame_extents(pimpl_->gdk_window_, &frame);
    return {static_cast<double>(frame.x), static_cast<double>(frame.y)};
  }
  const Layout layout = GetLayout(pimpl_->widget_, pimpl_->gdk_window_);
  return {static_cast<double>(layout.frame.x), static_cast<double>(layout.frame.y)};
}

void Window::Center() {
  if (!pimpl_->gdk_window_)
    return;

  // The size to centre, decorations included: they are part of the window.
  const Size size = GetSize();
  const gint window_width = (gint)size.width;
  const gint window_height = (gint)size.height;

  // Get the screen size
  GdkDisplay* display = gdk_window_get_display(pimpl_->gdk_window_);
  GdkMonitor* monitor = (display && GDK_IS_DISPLAY(display))
                            ? gdk_display_get_primary_monitor(display)
                            : nullptr;
  if (!monitor && display && GDK_IS_DISPLAY(display) && gdk_display_get_n_monitors(display) > 0) {
    // Fallback to first monitor if no primary monitor is found (e.g. Wayland).
    monitor = gdk_display_get_monitor(display, 0);
  }

  if (monitor && GDK_IS_MONITOR(monitor)) {
    GdkRectangle geometry;
    gdk_monitor_get_geometry(monitor, &geometry);

    // Calculate center position
    gint center_x = geometry.x + (geometry.width - window_width) / 2;
    gint center_y = geometry.y + (geometry.height - window_height) / 2;

    // Move the window to center
    SetPosition({static_cast<double>(center_x), static_cast<double>(center_y)});
  }
}

void Window::SetTitle(std::string title) {
  detail::WindowPropertyScope property_scope(*this);
  auto apply_window_title = [&](GtkWindow* gtk_window) {
    gtk_window_set_title(gtk_window, title.c_str());
    // Flutter's Linux runner installs a GtkHeaderBar with its own title set via
    // gtk_header_bar_set_title(); updating both and queueing a resize keeps the
    // header bar in sync and avoids ellipsizing a longer pre-show title (#370).
    if (GtkWidget* titlebar = gtk_window_get_titlebar(gtk_window);
        titlebar && GTK_IS_HEADER_BAR(titlebar)) {
      gtk_header_bar_set_title(GTK_HEADER_BAR(titlebar), title.c_str());
      gtk_widget_queue_resize(titlebar);
    }
  };
  // Prefer setting title via GtkWindow if available
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    apply_window_title(GTK_WINDOW(pimpl_->widget_));
    return;
  }

  // If only GdkWindow is available, try to get associated GtkWindow
  if (pimpl_->gdk_window_) {
    gpointer user_data = nullptr;
    gdk_window_get_user_data(pimpl_->gdk_window_, &user_data);
    if (user_data && GTK_IS_WINDOW(user_data)) {
      apply_window_title(GTK_WINDOW(user_data));
      return;
    }

    // Fallback: set title via GDK for toplevel windows
    gdk_window_set_title(pimpl_->gdk_window_, title.c_str());
  }
}

std::string Window::GetTitle() const {
  // Prefer reading title via GtkWindow if available
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    const gchar* t = gtk_window_get_title(GTK_WINDOW(pimpl_->widget_));
    return t ? std::string(t) : std::string();
  }

  // If only GdkWindow is available, try to get associated GtkWindow
  if (pimpl_->gdk_window_) {
    gpointer user_data = nullptr;
    gdk_window_get_user_data(pimpl_->gdk_window_, &user_data);
    if (user_data && GTK_IS_WINDOW(user_data)) {
      const gchar* t = gtk_window_get_title(GTK_WINDOW(user_data));
      return t ? std::string(t) : std::string();
    }
  }

  // No reliable way to get title directly from GdkWindow
  return std::string();
}

static const char* kFramelessKey = "NativeAPIFrameless";

bool Window::SetFrameless(bool is_frameless) {
  auto* widget = pimpl_->widget_;
  if (!widget || !GTK_IS_WINDOW(widget) || gtk_widget_in_destruction(widget)) return false;
  if (GdkWindow* gdk_win = gtk_widget_get_window(widget)) {
    if (gdk_window_is_destroyed(gdk_win)) return false;
  }
  if (is_frameless == IsFrameless()) return true;
  detail::WindowPropertyScope property_scope(*this);
  SetTitleBarStyle(is_frameless ? TitleBarStyle::Hidden : TitleBarStyle::Normal);
  if (is_frameless) {
    g_object_set_data(G_OBJECT(widget), kFramelessKey, GINT_TO_POINTER(1));
    // Keep GTK's decoration geometry active only when an explicit custom CSD
    // header bar was hidden; otherwise disable decorations so GTK's internal
    // Wayland CSD titlebar does not stay visible.
    GtkWidget* explicit_title_bar = gtk_window_get_titlebar(GTK_WINDOW(widget));
    if (!explicit_title_bar || !linux_shadow::GtkOwnsGutter(widget))
      gtk_window_set_decorated(GTK_WINDOW(widget), FALSE);
    SetHasShadow(HasShadow());
  }
  return true;
}

bool Window::IsFrameless() const {
  auto* object = pimpl_->widget_ ? G_OBJECT(pimpl_->widget_) :
                 (pimpl_->gdk_window_ ? G_OBJECT(pimpl_->gdk_window_) : nullptr);
  return object && g_object_get_data(object, kFramelessKey);
}

void Window::SetTitleBarStyle(TitleBarStyle style) {
  detail::WindowPropertyScope property_scope(*this);
  if (pimpl_->widget_) g_object_set_data(G_OBJECT(pimpl_->widget_), kFramelessKey, nullptr);
  auto* controls = GetWindowControls(pimpl_->widget_, pimpl_->gdk_window_, true);
  if (controls && !controls->decorations_saved && pimpl_->gdk_window_) {
    if (!gdk_window_get_decorations(pimpl_->gdk_window_, &controls->decorations))
      controls->decorations = GDK_DECOR_ALL;
    controls->decorations_saved = true;
  }
  const bool has_shadow = HasShadow();
  pimpl_->title_bar_style_ = style;
  // Wrapping a Flutter controller creates a new Window each time. Keep the
  // title-bar policy on the native object so later wrappers can apply shapes.
  GObject* object = pimpl_->gdk_window_ ? G_OBJECT(pimpl_->gdk_window_)
                                     : (pimpl_->widget_ ? G_OBJECT(pimpl_->widget_) : nullptr);
  if (object) {
    g_object_set_data(object, kTitleBarStyleKey,
                      GINT_TO_POINTER(static_cast<int>(style) + 1));
  }

  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_))
    return;

  GtkWindow* gtk_window = GTK_WINDOW(pimpl_->widget_);
  bool show_decorations = (style == TitleBarStyle::Normal);
  if (show_decorations) linux_shadow::Remove(pimpl_->widget_);

  // A custom title bar can contain more than its header bar. Toggle the whole
  // widget while preserving its children's visibility; GTK's internal header
  // is not returned by gtk_window_get_titlebar() and is controlled via
  // gtk_window_set_decorated().
  GtkWidget* title_bar = gtk_window_get_titlebar(gtk_window);
  if (title_bar) {
    gtk_widget_set_visible(title_bar, show_decorations);
  } else {
    // If no explicit custom title bar is installed, toggle window decorations.
    gtk_window_set_decorated(gtk_window, show_decorations);
  }

  // Restore decorations when returning to Normal mode.
  if (show_decorations) {
    gtk_window_set_decorated(gtk_window, TRUE);
  }
  SetWindowControlButtonsVisible(show_decorations);
  SetHasShadow(has_shadow);
}

TitleBarStyle Window::GetTitleBarStyle() const {
  GObject* object = pimpl_->gdk_window_ ? G_OBJECT(pimpl_->gdk_window_)
                                     : (pimpl_->widget_ ? G_OBJECT(pimpl_->widget_) : nullptr);
  if (object) {
    gpointer stored = g_object_get_data(object, kTitleBarStyleKey);
    if (stored) return static_cast<TitleBarStyle>(GPOINTER_TO_INT(stored) - 1);
  }
  return pimpl_->title_bar_style_;
}

// A GTK header bar is a sibling above the content, not an overlay over it; taking it into
// the content area would mean rebuilding a widget tree the toolkit owns.
bool Window::SetContentUnderTitleBar(bool is_content_under_title_bar) {
  return false;
}

bool Window::IsContentUnderTitleBar() const {
  return false;
}

bool Window::SetContentProtection(bool /*is_content_protected*/) {
  return false;
}

bool Window::IsContentProtected() const {
  return false;
}

bool Window::IsContentProtectionSupported() {
  return false;
}

bool Window::SetCornerPreference(WindowCornerPreference /*preference*/) {
  return false;
}

WindowCornerPreference Window::GetCornerPreference() const {
  return WindowCornerPreference::Default;
}

bool Window::IsCornerPreferenceSupported() {
  return false;
}

bool Window::IsContentUnderTitleBarSupported() {
  return false;
}

// The shadow of a window with client-side decorations - every toplevel on Wayland, and
// windows with a header bar on X11 - is drawn by GTK itself, from the CSS of the window's
// "decoration" node. That node cannot be styled through the window's own style context,
// so the window gets a style class, and one rule for the whole screen takes the shadow
// (and the hairline border that is part of it) away from windows carrying it. The state
// lives on the widget, so every wrapper of the window agrees. A window the window
// manager decorates has no such node: its shadow is not the application's to remove.
static const char* kNoShadowStyleClass = "nativeapi-no-shadow";
static const char* kPendingNoShadowKey = "nativeapi-pending-no-shadow";

static void EnsureNoShadowRule(GtkWidget* widget) {
  static bool installed = false;
  if (installed) {
    return;
  }
  installed = true;
  GtkCssProvider* provider = gtk_css_provider_new();
  // The margin too: the theme's decoration node reserves one for its shadow (10 px in
  // Adwaita), GTK counts it as shadow width, and drops it the moment the compositor
  // reports the window tiled or maximized - on Hyprland that is every window, right
  // after it maps, so a popup would lay itself out twice on every show.
  gtk_css_provider_load_from_data(provider,
                                  "window.nativeapi-no-shadow decoration,"
                                  "window.nativeapi-no-shadow decoration:backdrop {"
                                  "  box-shadow: none; border: none; margin: 0; }",
                                  -1, nullptr);
  gtk_style_context_add_provider_for_screen(gtk_widget_get_screen(widget),
                                            GTK_STYLE_PROVIDER(provider),
                                            GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_unref(provider);
}

// Only ever on a mapped window. The shadow is also a margin of the surface, and GTK
// does not survive that margin changing between realizing a window and mapping it: it
// asks for a size with the new margin and allocates with the old one, which leaves the
// content too small for good. On a mapped window the change is taken in - the content
// size is asked for again, so that it is the surface that shrinks or grows.
// GTK marks the windows it decorates itself with the "csd" style class.
static bool DrawsOwnShadow(GtkWidget* widget) {
  return gtk_style_context_has_class(gtk_widget_get_style_context(widget), "csd");
}

static void ApplyShadowClass(GtkWidget* widget, bool has_shadow) {
  GtkStyleContext* context = gtk_widget_get_style_context(widget);
  if (!has_shadow && !DrawsOwnShadow(widget)) {
    return;  // the window manager's shadow: HasShadow() goes on saying true
  }
  if (has_shadow == !gtk_style_context_has_class(context, kNoShadowStyleClass)) {
    return;
  }
  if (has_shadow) {
    gtk_style_context_remove_class(context, kNoShadowStyleClass);
  } else {
    EnsureNoShadowRule(widget);
    gtk_style_context_add_class(context, kNoShadowStyleClass);
  }
}

// What SetHasShadow() asked for while the window was not mapped: 1 for no shadow, 2 for
// a shadow. Also covers a window that is hidden at the moment, which is in the same
// state as one that was never shown.
static gboolean OnMappedApplyShadow(GtkWidget* widget, GdkEvent* event, gpointer data) {
  (void)event;
  (void)data;
  const gint pending = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(widget), kPendingNoShadowKey));
  g_object_set_data(G_OBJECT(widget), kPendingNoShadowKey, nullptr);
  if (pending != 0) {
    ApplyShadowClass(widget, pending == 2);
  }
  g_signal_handlers_disconnect_matched(widget, G_SIGNAL_MATCH_FUNC, 0, 0, nullptr,
                                       reinterpret_cast<gpointer>(OnMappedApplyShadow), nullptr);
  return FALSE;
}

void Window::SetHasShadow(bool has_shadow) {
  GtkWidget* widget = pimpl_->widget_;
  if (!widget || !GTK_IS_WINDOW(widget)) {
    return;
  }
  GObject* object = G_OBJECT(widget);
  if (GetTitleBarStyle() == TitleBarStyle::Hidden) {
    auto* shadow = linux_shadow::Ensure(widget);
    shadow->enabled = has_shadow;
    RefreshShadowInput(widget);
    // Like the system-shadow path below, do not change CSD extents between
    // realize and map. GTK otherwise allocates content with stale extents.
    if (gtk_widget_get_mapped(widget)) {
      ApplyShadowClass(widget, false);
    } else {
      if (!g_object_get_data(object, kPendingNoShadowKey)) {
        g_signal_connect(widget, "map-event", G_CALLBACK(OnMappedApplyShadow), nullptr);
      }
      g_object_set_data(object, kPendingNoShadowKey, GINT_TO_POINTER(1));
    }
    gtk_widget_queue_draw(widget);
    return;
  }
  if (gtk_widget_get_mapped(widget)) {
    g_object_set_data(object, kPendingNoShadowKey, nullptr);
    ApplyShadowClass(widget, has_shadow);
    return;
  }
  if (!has_shadow && gtk_widget_get_realized(widget) && !DrawsOwnShadow(widget)) {
    return;  // see ApplyShadowClass()
  }
  if (!g_object_get_data(object, kPendingNoShadowKey)) {
    g_signal_connect(widget, "map-event", G_CALLBACK(OnMappedApplyShadow), nullptr);
  }
  g_object_set_data(object, kPendingNoShadowKey, GINT_TO_POINTER(has_shadow ? 2 : 1));
}

bool Window::SetCustomShadow(std::shared_ptr<WindowShadow> shadow) {
  auto* widget = pimpl_->widget_;
  if (!widget || !GTK_IS_WINDOW(widget) ||
      (shadow && GetTitleBarStyle() != TitleBarStyle::Hidden)) return false;
  const bool enabled = HasShadow();
  g_object_set_data_full(G_OBJECT(widget), linux_shadow::kConfig,
                        shadow ? new WindowShadow(*shadow) : nullptr,
                        [](gpointer p) { delete static_cast<WindowShadow*>(p); });
  if (GetTitleBarStyle() == TitleBarStyle::Hidden)
    linux_shadow::Configure(widget, shadow ? std::make_shared<WindowShadow>(*shadow) : nullptr);
  SetHasShadow(enabled);
  return true;
}
std::shared_ptr<WindowShadow> Window::GetCustomShadow() const {
  const auto* options = pimpl_->widget_ ? static_cast<WindowShadow*>(
      g_object_get_data(G_OBJECT(pimpl_->widget_), linux_shadow::kConfig)) : nullptr;
  return options ? std::make_shared<WindowShadow>(*options) : nullptr;
}

bool Window::HasShadow() const {
  GtkWidget* widget = pimpl_->widget_;
  if (auto* shadow = linux_shadow::Get(widget)) return shadow->enabled;
  if (!widget || !GTK_IS_WINDOW(widget)) {
    return true;
  }
  const gint pending = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(widget), kPendingNoShadowKey));
  if (pending != 0) {
    return pending == 2;
  }
  return !gtk_style_context_has_class(gtk_widget_get_style_context(widget), kNoShadowStyleClass);
}

void Window::SetOpacity(float opacity) {
  if (pimpl_->gdk_window_) {
    gdk_window_set_opacity(pimpl_->gdk_window_, opacity);
  }
}

float Window::GetOpacity() const {
  // GDK doesn't provide a direct way to get opacity
  return 1.0f;  // Default assumption
}

// Blur behind a window is the compositor's to offer on Linux, and there is no common way
// to ask for it: KWin has a protocol of its own, Mutter has nothing.
bool Window::SetVisualEffect(VisualEffect effect) {
  return effect == VisualEffect::None;
}

VisualEffect Window::GetVisualEffect() const {
  return VisualEffect::None;
}

bool Window::IsVisualEffectSupported(VisualEffect effect) {
  return effect == VisualEffect::None;
}

bool Window::SetBrightness(Brightness brightness) {
  if (!pimpl_ || !pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) {
    return false;
  }
  g_object_set_data(G_OBJECT(pimpl_->widget_), "nativeapi-brightness",
                    GINT_TO_POINTER(static_cast<int>(brightness)));
  GtkStyleContext* ctx = gtk_widget_get_style_context(pimpl_->widget_);
  if (ctx) {
    gtk_style_context_remove_class(ctx, "nativeapi-brightness-light");
    gtk_style_context_remove_class(ctx, "nativeapi-brightness-dark");
    if (brightness == Brightness::Light) {
      gtk_style_context_add_class(ctx, "nativeapi-brightness-light");
    } else if (brightness == Brightness::Dark) {
      gtk_style_context_add_class(ctx, "nativeapi-brightness-dark");
    }
  }
  return true;
}

Brightness Window::GetBrightness() const {
  if (!pimpl_ || !pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_)) {
    return Brightness::System;
  }
  int stored = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(pimpl_->widget_), "nativeapi-brightness"));
  if (stored == static_cast<int>(Brightness::Light)) {
    return Brightness::Light;
  }
  if (stored == static_cast<int>(Brightness::Dark)) {
    return Brightness::Dark;
  }
  return Brightness::System;
}

bool Window::IsBrightnessSupported() {
  return true;
}

bool Window::IsStatusBarWindow() const {
  return false;
}

static const char* kBackgroundCssProviderKey = "NativeAPIBackgroundCssProvider";

void Window::SetBackgroundColor(const Color& color) {
  if (!pimpl_->widget_)
    return;

  // Store the color
  pimpl_->background_color_ = color;

  // Request an RGBA visual before realization when a translucent background is
  // asked for, so GTK/compositors can blend alpha instead of painting black.
  if (color.a < 255 && !gtk_widget_get_realized(pimpl_->widget_)) {
    if (GdkScreen* screen = gtk_widget_get_screen(pimpl_->widget_)) {
      if (GdkVisual* visual = gdk_screen_get_rgba_visual(screen);
          visual && gdk_screen_is_composited(screen)) {
        gtk_widget_set_visual(pimpl_->widget_, visual);
      }
    }
    gtk_widget_set_app_paintable(pimpl_->widget_, TRUE);
  }

  // Format alpha with g_ascii_formatd so non-C locales (comma decimal separator)
  // never produce invalid CSS.
  char alpha_buf[G_ASCII_DTOSTR_BUF_SIZE];
  g_ascii_formatd(alpha_buf, sizeof(alpha_buf), "%.4f", color.a / 255.0);
  gchar* css = g_strdup_printf(
      "window { background-color: rgba(%d, %d, %d, %s); }",
      color.r, color.g, color.b, alpha_buf);

  GtkStyleContext* context = gtk_widget_get_style_context(pimpl_->widget_);
  if (auto* previous = static_cast<GtkStyleProvider*>(
          g_object_get_data(G_OBJECT(pimpl_->widget_), kBackgroundCssProviderKey))) {
    gtk_style_context_remove_provider(context, previous);
  }

  GtkCssProvider* provider = gtk_css_provider_new();
  gtk_css_provider_load_from_data(provider, css, -1, nullptr);
  g_free(css);

  gtk_style_context_add_provider(context,
                                 GTK_STYLE_PROVIDER(provider),
                                 GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  g_object_set_data_full(G_OBJECT(pimpl_->widget_), kBackgroundCssProviderKey, provider,
                         g_object_unref);

  // The content may paint a backing of its own over the window's background. A Flutter
  // view does - opaque black - and has a setter for it, which is looked up at run time:
  // core does not link against Flutter.
  using SetViewBackgroundFn = void (*)(gpointer view, const GdkRGBA* color);
  static const auto set_view_background =
      reinterpret_cast<SetViewBackgroundFn>(dlsym(RTLD_DEFAULT, "fl_view_set_background_color"));
  if (set_view_background) {
    const GdkRGBA rgba = {color.r / 255.0, color.g / 255.0, color.b / 255.0, color.a / 255.0};
    std::function<void(GtkWidget*)> visit = [&](GtkWidget* widget) {
      if (g_strcmp0(G_OBJECT_TYPE_NAME(widget), "FlView") == 0) {
        set_view_background(widget, &rgba);
        return;
      }
      if (GTK_IS_CONTAINER(widget)) {
        GList* children = gtk_container_get_children(GTK_CONTAINER(widget));
        for (GList* l = children; l != nullptr; l = l->next) {
          visit(GTK_WIDGET(l->data));
        }
        g_list_free(children);
      }
    };
    visit(pimpl_->widget_);
  }
  gtk_widget_queue_draw(pimpl_->widget_);
}

Color Window::GetBackgroundColor() const {
  if (!pimpl_->widget_)
    return Color::White;
  
  // Return the stored background color
  // Since we set it via CSS, we track it ourselves to avoid using deprecated APIs
  return pimpl_->background_color_;
}

void Window::SetVisibleOnAllWorkspaces(bool is_visible_on_all_workspaces) {
  if (pimpl_->gdk_window_) {
    gdk_window_stick(pimpl_->gdk_window_);
  }
}

bool Window::IsVisibleOnAllWorkspaces() const {
  if (!pimpl_->gdk_window_)
    return false;
  GdkWindowState state = gdk_window_get_state(pimpl_->gdk_window_);
  return state & GDK_WINDOW_STATE_STICKY;
}

void Window::SetVisibleInTaskbar(bool is_visible_in_taskbar) {
  if (pimpl_->widget_ && GTK_IS_WINDOW(pimpl_->widget_)) {
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(pimpl_->widget_), !is_visible_in_taskbar);
  }
}

bool Window::IsVisibleInTaskbar() const {
  if (!pimpl_->widget_ || !GTK_IS_WINDOW(pimpl_->widget_))
    return true;
  return !gtk_window_get_skip_taskbar_hint(GTK_WINDOW(pimpl_->widget_));
}

bool Window::SetIgnoreMouseEvents(bool is_ignore_mouse_events, bool forward) {
  auto* surface = pimpl_->widget_ ? gtk_widget_get_window(pimpl_->widget_) : pimpl_->gdk_window_;
  if (!surface || gdk_window_is_destroyed(surface) ||
      !gdk_display_supports_input_shapes(gdk_window_get_display(surface)) ||
      (is_ignore_mouse_events && forward && !IsMouseMoveForwardingSupported())) return false;
  auto* policy = GetMouseInputPolicy(pimpl_->widget_, surface, true);
  if (is_ignore_mouse_events && forward && !policy->source) {
    policy->source = g_timeout_add(16, ForwardMouseMovement, policy);
    if (!policy->source) return false;
  } else if ((!is_ignore_mouse_events || !forward) && policy->source) {
    policy->StopForwarding();
  }
  policy->ignored = is_ignore_mouse_events;
  policy->forward = is_ignore_mouse_events && forward;
  ApplyMouseInputPolicy(pimpl_->widget_, surface, *policy);
  return true;
}

bool Window::IsIgnoreMouseEvents() const {
  auto* surface = pimpl_->widget_ ? gtk_widget_get_window(pimpl_->widget_) : pimpl_->gdk_window_;
  if (!surface || gdk_window_is_destroyed(surface)) return false;
  const auto* policy = GetMouseInputPolicy(pimpl_->widget_, surface, false);
  return policy && policy->ignored;
}

bool Window::IsMouseMoveForwardingEnabled() const {
  auto* surface = pimpl_->widget_ ? gtk_widget_get_window(pimpl_->widget_) : pimpl_->gdk_window_;
  if (!surface || gdk_window_is_destroyed(surface)) return false;
  const auto* policy = GetMouseInputPolicy(pimpl_->widget_, surface, false);
  return policy && policy->ignored && policy->forward;
}

bool Window::IsMouseMoveForwardingSupported() {
#ifdef GDK_WINDOWING_X11
  auto* display = gdk_display_get_default();
  return display && GDK_IS_X11_DISPLAY(display) && gdk_display_supports_input_shapes(display);
#else
  return false;
#endif
}

void Window::SetFocusable(bool is_focusable) {
  auto* object = FocusPolicyObject(pimpl_->widget_, pimpl_->gdk_window_);
  if (!object) return;
  g_object_set_data(object, kFocusableKey, GINT_TO_POINTER(is_focusable ? 1 : 2));
  ApplyFocusPolicy(pimpl_->widget_, pimpl_->gdk_window_);
}

bool Window::IsFocusable() const {
  return AcceptsFocus(pimpl_->widget_, pimpl_->gdk_window_);
}

bool Window::ShowSystemMenu(Point position) {
  // GTK can replace its surface when decorations are installed. Read the live
  // widget's surface instead of keeping a menu request on the previous one.
  GdkWindow* surface = pimpl_->widget_ ? gtk_widget_get_window(pimpl_->widget_) : pimpl_->gdk_window_;
  if (!surface || gdk_window_is_destroyed(surface) || !gdk_window_is_viewable(surface) ||
      gdk_window_get_window_type(surface) != GDK_WINDOW_TOPLEVEL ||
      !std::isfinite(position.x) || !std::isfinite(position.y) || !IsSystemMenuSupported()) return false;
  GdkDisplay* display = gdk_window_get_display(surface);
  GdkSeat* seat = gdk_display_get_default_seat(display);
  GdkDevice* pointer = seat ? gdk_seat_get_pointer(seat) : nullptr;
  if (!pointer) return false;
#ifdef GDK_WINDOWING_WAYLAND
  if (GDK_IS_WAYLAND_DISPLAY(display)) {
    GdkModifierType state = static_cast<GdkModifierType>(0);
    gdk_window_get_device_position(surface, pointer, nullptr, nullptr, &state);
    GdkWindow* under_pointer = gdk_device_get_window_at_position(pointer, nullptr, nullptr);
    if (!under_pointer || gdk_window_get_effective_toplevel(under_pointer) != surface ||
        !(state & (GDK_BUTTON1_MASK | GDK_BUTTON2_MASK | GDK_BUTTON3_MASK))) return false;
  }
#endif
  const Layout layout = GetLayout(pimpl_->widget_, surface);
  const double x = position.x + layout.content_origin_in_surface.x;
  const double y = position.y + layout.content_origin_in_surface.y;
  gint origin_x = 0, origin_y = 0;
  gdk_window_get_origin(surface, &origin_x, &origin_y);
  const int scale = gdk_window_get_scale_factor(surface);
  if (std::abs((x + origin_x) * scale) > G_MAXINT ||
      std::abs((y + origin_y) * scale) > G_MAXINT) return false;
  GdkEvent* event = gdk_event_new(GDK_BUTTON_PRESS);
  event->button.window = GDK_WINDOW(g_object_ref(surface));
  event->button.time = gtk_get_current_event_time();
  event->button.button = GDK_BUTTON_SECONDARY;
  event->button.x = x;
  event->button.y = y;
  event->button.x_root = x + origin_x;
  event->button.y_root = y + origin_y;
  gdk_event_set_device(event, pointer);
  gdk_event_set_source_device(event, pointer);
  const bool accepted = gdk_window_show_window_menu(surface, event);
  gdk_event_free(event);
  return accepted;
}

bool Window::IsSystemMenuSupported() {
  GdkDisplay* display = gdk_display_get_default();
  if (!display) return false;
#ifdef GDK_WINDOWING_X11
  if (GDK_IS_X11_DISPLAY(display)) {
    return gdk_x11_screen_supports_net_wm_hint(gdk_display_get_default_screen(display),
                                              gdk_atom_intern_static_string("_GTK_SHOW_WINDOW_MENU"));
  }
#endif
#ifdef GDK_WINDOWING_WAYLAND
  if (GDK_IS_WAYLAND_DISPLAY(display)) return true;
#endif
  return false;
}

bool Window::SetMaximizeButtonBounds(Rectangle) {
  return false;
}

Rectangle Window::GetMaximizeButtonBounds() const {
  return {0, 0, 0, 0};
}

bool Window::IsMaximizeButtonBoundsSupported() {
  return false;
}

bool Window::PerformTitleBarDoubleClick() {
  GdkWindow* window = pimpl_->gdk_window_;
  if (!window || gdk_window_is_destroyed(window) || IsFullScreen() || IsMinimized() ||
      !IsMaximizable()) return false;
  if (IsMaximized()) Unmaximize();
  else Maximize();
  return true;
}

void Window::StartDragging() {
  if (!pimpl_->gdk_window_) {
    return;
  }

  GdkDisplay* display = gdk_window_get_display(pimpl_->gdk_window_);
  GdkSeat* seat = display ? gdk_display_get_default_seat(display) : nullptr;
  GdkDevice* pointer = seat ? gdk_seat_get_pointer(seat) : nullptr;
  if (!pointer) {
    return;
  }

  gint root_x = 0, root_y = 0;
  gdk_device_get_position(pointer, nullptr, &root_x, &root_y);
  // The window manager moves the window from here on, so this works on Wayland too,
  // where the position above is meaningless and ignored — what matters is the
  // timestamp of the mouse-down we are called from, which is what the compositor
  // matches against the press it delivered.
  gdk_window_begin_move_drag_for_device(pimpl_->gdk_window_, pointer, GDK_BUTTON_PRIMARY,
                                        root_x, root_y, gtk_get_current_event_time());
}

void Window::StartResizing(ResizeEdge edge) {
  if (!pimpl_->gdk_window_) {
    return;
  }

  GdkWindowEdge gdk_edge;
  switch (edge) {
    case ResizeEdge::Top:
      gdk_edge = GDK_WINDOW_EDGE_NORTH;
      break;
    case ResizeEdge::Left:
      gdk_edge = GDK_WINDOW_EDGE_WEST;
      break;
    case ResizeEdge::Right:
      gdk_edge = GDK_WINDOW_EDGE_EAST;
      break;
    case ResizeEdge::Bottom:
      gdk_edge = GDK_WINDOW_EDGE_SOUTH;
      break;
    case ResizeEdge::TopLeft:
      gdk_edge = GDK_WINDOW_EDGE_NORTH_WEST;
      break;
    case ResizeEdge::TopRight:
      gdk_edge = GDK_WINDOW_EDGE_NORTH_EAST;
      break;
    case ResizeEdge::BottomLeft:
      gdk_edge = GDK_WINDOW_EDGE_SOUTH_WEST;
      break;
    case ResizeEdge::BottomRight:
    default:
      gdk_edge = GDK_WINDOW_EDGE_SOUTH_EAST;
      break;
  }

  GdkDisplay* display = gdk_window_get_display(pimpl_->gdk_window_);
  GdkSeat* seat = display ? gdk_display_get_default_seat(display) : nullptr;
  GdkDevice* pointer = seat ? gdk_seat_get_pointer(seat) : nullptr;
  if (!pointer) {
    return;
  }

  gint root_x = 0, root_y = 0;
  gdk_device_get_position(pointer, nullptr, &root_x, &root_y);
  // gtk_get_current_event_time() yields the timestamp of the mouse-down we are
  // called from, which window managers require to accept the drag request.
  gdk_window_begin_resize_drag_for_device(pimpl_->gdk_window_, gdk_edge, pointer,
                                          GDK_BUTTON_PRIMARY, root_x, root_y,
                                          gtk_get_current_event_time());
}

void* Window::GetNativeObjectInternal() const {
  // Return the GtkWidget* (GtkWindow) as the native handle on Linux
  return pimpl_ ? static_cast<void*>(pimpl_->widget_ ? pimpl_->widget_ : nullptr) : nullptr;
}

bool Window::IsShapeSupported() {
  GdkDisplay* display = gdk_display_get_default();
  return display && gdk_display_supports_shapes(display) &&
         gdk_display_supports_input_shapes(display);
}

// Both visible and input polygons use the same pixel-centre, even-odd rasterization.
static cairo_region_t* RasterizeShape(GtkWidget* widget, GdkWindow* window,
                                      const WindowShape& polygon) {
  const WindowShape* shape = &polygon;
  // Rasterize at pixel centres using the even-odd rule. GDK region coordinates
  // are logical pixels, including on HiDPI displays. Bound work by the surface.
  cairo_region_t* region = cairo_region_create();
  // size-allocate runs before GDK finishes resizing the native surface. The
  // child's offset already includes the new shadow gutter, so clipping against
  // the previous GdkWindow size truncates the right/bottom content (#595).
  const bool gtk_toplevel = widget && GTK_IS_WINDOW(widget);
  const int width = gtk_toplevel ? gtk_widget_get_allocated_width(widget)
                                : gdk_window_get_width(window);
  const int height = gtk_toplevel ? gtk_widget_get_allocated_height(widget)
                                 : gdk_window_get_height(window);
  gint origin_x = 0, origin_y = 0;
  gdk_window_get_origin(window, &origin_x, &origin_y);
  const auto layout = GetLayout(widget, window);
  int offset_x = layout.content.width > 0 ? layout.content.x - origin_x : 0;
  int offset_y = layout.content.height > 0 ? layout.content.y - origin_y : 0;
  // GetLayout deliberately normalizes Wayland frame coordinates to zero, hiding
  // the CSD shadow margin. Input regions instead need surface-local coordinates.
  if (widget && GTK_IS_WINDOW(widget)) {
    GtkWidget* child = gtk_bin_get_child(GTK_BIN(widget));
    if (child && gtk_widget_get_mapped(child)) {
      gtk_widget_translate_coordinates(child, widget, 0, 0, &offset_x, &offset_y);
    }
#ifdef GDK_WINDOWING_WAYLAND
    else if (GDK_IS_WAYLAND_DISPLAY(gdk_window_get_display(window))) {
      gint content_width = 0, content_height = 0;
      gtk_window_get_size(GTK_WINDOW(widget), &content_width, &content_height);
      offset_x = std::max(0, (width - content_width) / 2);
      offset_y = std::max(0, (height - content_height) / 2);
    }
#endif
  }
  std::vector<double> crossings;
  for (int y = 0; y < height; ++y) {
    crossings.clear();
    const double scan = y + 0.5 - offset_y;
    for (size_t i = 0, j = shape->GetPointCount() - 1; i < shape->GetPointCount(); j = i++) {
      const auto a = shape->GetPointAt(j), b = shape->GetPointAt(i);
      if ((a.y > scan) != (b.y > scan)) {
        crossings.push_back(offset_x + a.x + (scan - a.y) * (b.x - a.x) / (b.y - a.y));
      }
    }
    std::sort(crossings.begin(), crossings.end());
    for (size_t i = 0; i + 1 < crossings.size(); i += 2) {
      const int left = std::max(0, static_cast<int>(std::ceil(crossings[i] - 0.5)));
      const int right = std::min(width, static_cast<int>(std::ceil(crossings[i + 1] - 0.5)));
      if (right > left) {
        cairo_rectangle_int_t rect = {left, y, right - left, 1};
        cairo_region_union_rectangle(region, &rect);
      }
    }
  }
  return region;
}

static void ApplyInputRegion(GtkWidget* widget, GdkWindow* window, cairo_region_t* region,
                             bool shadow_rectangle = false) {
  // GTK intersects its CSD input region with the explicit widget region. Register
  // ours with GTK as well as GDK so a later allocation cannot overwrite it.
  auto* policy = GetMouseInputPolicy(widget, window, true);
  if (policy->region) cairo_region_destroy(policy->region);
  policy->region = region ? cairo_region_copy(region) : nullptr;
  policy->shadow_rectangle = shadow_rectangle;
  ApplyMouseInputPolicy(widget, window, *policy);
  g_object_set_data(G_OBJECT(window), kInputShapeKey, region ? GINT_TO_POINTER(1) : nullptr);
  gdk_window_invalidate_rect(window, nullptr, TRUE);
}

static void RefreshShadowInput(GtkWidget* widget) {
  auto* shadow = linux_shadow::Get(widget);
  auto* window = gtk_widget_get_window(widget);
  auto* child = gtk_bin_get_child(GTK_BIN(widget));
  if (!shadow || !window || !child || !gtk_widget_get_mapped(child)) return;
  const bool explicit_polygon = shadow->polygon.GetPointCount() > 0;
  WindowShape rectangle;
  const int width = gtk_widget_get_allocated_width(child);
  const int height = gtk_widget_get_allocated_height(child);
  if (!explicit_polygon) {
    rectangle.AddPoint({0, 0}); rectangle.AddPoint({double(width), 0});
    rectangle.AddPoint({double(width), double(height)}); rectangle.AddPoint({0, double(height)});
  }
  auto* region = RasterizeShape(widget, window, explicit_polygon ? shadow->polygon : rectangle);
  ApplyInputRegion(widget, window, region, !explicit_polygon);
  cairo_region_destroy(region);
  g_object_set_data(G_OBJECT(window), kInputShapeKey, explicit_polygon ? GINT_TO_POINTER(1) : nullptr);
}

bool Window::SetShape(std::shared_ptr<WindowShape> shape) {
  GdkWindow* window = pimpl_->gdk_window_;
  if (!window || gdk_window_is_destroyed(window) || !IsShapeSupported()) return false;
  if (!shape) {
    gdk_window_shape_combine_region(window, nullptr, 0, 0);
    ApplyInputRegion(pimpl_->widget_, window, nullptr);
    gdk_window_invalidate_rect(window, nullptr, TRUE);
    return true;
  }
  if (shape->GetPointCount() < 3 || GetTitleBarStyle() != TitleBarStyle::Hidden) return false;
  cairo_region_t* region = RasterizeShape(pimpl_->widget_, window, *shape);
  const bool ok = cairo_region_status(region) == CAIRO_STATUS_SUCCESS;
  if (ok) {
    gdk_window_shape_combine_region(window, region, 0, 0);
    ApplyInputRegion(pimpl_->widget_, window, region);
    // GDK submits the bounding shape during its next paint update. Shrinking
    // a region exposes no new pixels, so it may otherwise schedule no paint
    // and leave the X server using the previous visual contour.
    gdk_window_invalidate_rect(window, nullptr, TRUE);
  }
  cairo_region_destroy(region);
  return ok;
}

bool Window::IsInputShapeSupported() {
  GdkDisplay* display = gdk_display_get_default();
  return display && gdk_display_supports_input_shapes(display);
}

bool Window::SetInputShape(std::shared_ptr<WindowShape> shape) {
  GdkWindow* window = pimpl_->gdk_window_;
  if (!window || gdk_window_is_destroyed(window) || !IsInputShapeSupported()) return false;
  if (!shape) {
    linux_shadow::SetPolygon(pimpl_->widget_, nullptr);
    if (linux_shadow::Get(pimpl_->widget_)) RefreshShadowInput(pimpl_->widget_);
    else ApplyInputRegion(pimpl_->widget_, window, nullptr);
    return true;
  }
  if (shape->GetPointCount() < 3 || GetTitleBarStyle() != TitleBarStyle::Hidden) return false;
  cairo_region_t* region = RasterizeShape(pimpl_->widget_, window, *shape);
  const bool ok = cairo_region_status(region) == CAIRO_STATUS_SUCCESS;
  if (ok) {
    ApplyInputRegion(pimpl_->widget_, window, region);
    linux_shadow::SetPolygon(pimpl_->widget_, shape);
  }
  cairo_region_destroy(region);
  return ok;
}

bool Window::IsInputShaped() const {
  return pimpl_->gdk_window_ && !gdk_window_is_destroyed(pimpl_->gdk_window_) &&
         g_object_get_data(G_OBJECT(pimpl_->gdk_window_), kInputShapeKey) != nullptr;
}

bool Window::IsShaped() const {
  return pimpl_->gdk_window_ && !gdk_window_is_destroyed(pimpl_->gdk_window_) &&
         gdk_window_is_shaped(pimpl_->gdk_window_);
}


// Optional desktop window capabilities.
bool Window::SetMaximizedVertically(bool) { return false; }
bool Window::IsMaximizedVertically() const { return false; }
bool Window::IsVerticalMaximizeSupported() { return false; }
bool Window::Dock(WindowDockSide, double) { return false; }
bool Window::Undock() { return false; }
WindowDockSide Window::GetDockSide() const { return WindowDockSide::None; }
bool Window::IsDockingSupported() { return false; }
bool Window::AnimateBounds(Rectangle) { return false; }
bool Window::IsBoundsAnimationSupported() { return false; }
bool Window::SetVisibleOnFullScreen(bool) { return false; }
bool Window::IsVisibleOnFullScreen() const { return false; }
bool Window::IsVisibleOnFullScreenSupported() { return false; }

bool Window::IsKeyboardGrabSupported() {
#ifdef GDK_WINDOWING_X11
  auto* display = gdk_display_get_default();
  return display && GDK_IS_X11_DISPLAY(display);
#else
  return false;
#endif
}

bool Window::GrabKeyboard() {
  auto* surface = pimpl_->gdk_window_;
  if (!IsKeyboardGrabSupported() || !surface || gdk_window_is_destroyed(surface) ||
      !gdk_window_is_viewable(surface)) return false;
  auto* seat = gdk_display_get_default_seat(gdk_window_get_display(surface));
  auto* keyboard = seat ? gdk_seat_get_keyboard(seat) : nullptr;
  if (!keyboard) return false;
  if (HoldsKeyboardGrab(seat, surface)) return true;
  // GDK's device_is_grabbed can retain a released grab until its queued
  // events are processed. Inspect our recorded owner instead, so an immediate
  // ungrab/regrab works without nesting GTK's event loop. The X server rejects
  // grabs held by another client; do not replace another nativeapi window's.
  if (auto* grab = KeyboardGrabFor(seat, false)) {
    auto* owner = static_cast<GdkWindow*>(g_weak_ref_get(&grab->owner));
    const bool occupied = owner && owner != surface && HoldsKeyboardGrab(seat, owner);
    if (owner) g_object_unref(owner);
    if (occupied) return false;
  }
  if (gdk_seat_grab(seat, surface, GDK_SEAT_CAPABILITY_KEYBOARD, FALSE,
                    nullptr, nullptr, nullptr, nullptr) != GDK_GRAB_SUCCESS) return false;
  g_weak_ref_set(&KeyboardGrabFor(seat, true)->owner, G_OBJECT(surface));
  ObserveKeyboardGrab(pimpl_->widget_, seat);
  return true;
}

bool Window::UngrabKeyboard() {
  auto* surface = pimpl_->gdk_window_;
  if (!IsKeyboardGrabSupported() || !surface || gdk_window_is_destroyed(surface)) return false;
  auto* seat = gdk_display_get_default_seat(gdk_window_get_display(surface));
  if (!seat) return false;
  if (HoldsKeyboardGrab(seat, surface)) {
    gdk_seat_ungrab(seat);
    // GDK's grab bookkeeping follows X11 request serials. Complete the
    // release before an immediate GrabKeyboard() checks for another owner.
    gdk_display_sync(gdk_seat_get_display(seat));
    g_weak_ref_set(&KeyboardGrabFor(seat, false)->owner, nullptr);
  }
  return true;
}

bool Window::IsKeyboardGrabbed() const {
  auto* surface = pimpl_->gdk_window_;
  if (!IsKeyboardGrabSupported() || !surface || gdk_window_is_destroyed(surface)) return false;
  return HoldsKeyboardGrab(
      gdk_display_get_default_seat(gdk_window_get_display(surface)), surface);
}

bool Window::SetTitleBarColors(const Color&, const Color&) { return false; }
bool Window::ResetTitleBarColors() { return false; }

#endif

}  // namespace nativeapi
