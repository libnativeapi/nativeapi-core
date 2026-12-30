#include "../../window_close_dispatch.h"
#include <fcntl.h>
#include <unistd.h>
#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../window.h"
#include "../../window_manager.h"
#include "../../window_registry.h"

// Import GTK headers
#include "gtk_compat_linux.h"

namespace nativeapi {

// Key to store/retrieve WindowId on GObjects (must match window_linux.cpp)
static const char* kWindowIdKey = "NativeAPIWindowId";

#if NATIVEAPI_GTK4
using WindowHandle = GtkWindow*;
#else
using WindowHandle = GdkWindow*;
#endif

static std::unordered_map<WindowHandle, WindowId> g_window_id_map;
static std::mutex g_map_mutex;

static bool g_swizzle_installed = false;
static gulong g_show_hook_id = 0;
static gulong g_hide_hook_id = 0;

using WindowSignalFn = void (*)(void* impl, WindowId id, const char* event_type);
static WindowSignalFn g_window_signal_fn = nullptr;
static void* g_window_signal_context = nullptr;

using WindowFocusChangedFn = void (*)(void* impl, WindowId id, bool focused);
static WindowFocusChangedFn g_focus_changed_fn = nullptr;
static void* g_focus_changed_context = nullptr;

static void OnWindowIdMapObjectDestroyed(gpointer, GObject* where_the_object_was) {
  auto* handle = reinterpret_cast<WindowHandle>(where_the_object_was);
  std::lock_guard<std::mutex> lock(g_map_mutex);
  g_window_id_map.erase(handle);
}

static void TrackWindowIdMapEntry(WindowHandle handle, WindowId id) {
  static const char* kMapWeakRefKey = "NativeAPIMapWeakRef";
  {
    std::lock_guard<std::mutex> lock(g_map_mutex);
    g_window_id_map[handle] = id;
  }
  if (!g_object_get_data(G_OBJECT(handle), kMapWeakRefKey)) {
    g_object_set_data(G_OBJECT(handle), kMapWeakRefKey, GINT_TO_POINTER(1));
    g_object_weak_ref(G_OBJECT(handle), OnWindowIdMapObjectDestroyed, nullptr);
  }
}

static WindowHandle FindWindowHandleById(WindowId id) {
  std::lock_guard<std::mutex> lock(g_map_mutex);
  for (const auto& pair : g_window_id_map) {
    if (pair.second == id) {
      return pair.first;
    }
  }
  return nullptr;
}

static WindowHandle NativeHandleForWindow(GtkWindow* win) {
#if NATIVEAPI_GTK4
  return win;
#else
  return win ? gtk_widget_get_window(GTK_WIDGET(win)) : nullptr;
#endif
}

template <typename Fn>
static void ForEachToplevel(Fn&& fn) {
#if NATIVEAPI_GTK4
  GListModel* toplevels = gtk_window_get_toplevels();
  if (!toplevels) {
    return;
  }
  const guint n = g_list_model_get_n_items(toplevels);
  for (guint i = 0; i < n; ++i) {
    GtkWindow* win = GTK_WINDOW(g_list_model_get_item(toplevels, i));
    if (!win) {
      continue;
    }
    const bool keep_going = fn(win);
    g_object_unref(win);
    if (!keep_going) {
      break;
    }
  }
#else
  GList* toplevels = gtk_window_list_toplevels();
  for (GList* l = toplevels; l != nullptr; l = l->next) {
    if (!fn(GTK_WINDOW(l->data))) {
      break;
    }
  }
  g_list_free(toplevels);
#endif
}

static WindowId GetOrCreateWindowId(WindowHandle handle) {
#if NATIVEAPI_GTK4
  if (!handle || !GTK_IS_WINDOW(handle)) {
    return IdAllocator::kInvalidId;
  }
  gpointer data = g_object_get_data(G_OBJECT(handle), kWindowIdKey);
  if (data) {
    WindowId id = static_cast<WindowId>(reinterpret_cast<uintptr_t>(data));
    TrackWindowIdMapEntry(handle, id);
    return id;
  }
#else
  if (!handle) {
    return IdAllocator::kInvalidId;
  }
  // The owning widget's ID first (see Window(void*)), then the GdkWindow's; an ID
  // found or allocated here goes on both, or a Window wrapper made later would
  // not match the widget its close gate and events are keyed on.
  gpointer owner = nullptr;
  gdk_window_get_user_data(handle, &owner);
  GObject* widget = owner && GTK_IS_WIDGET(owner) ? G_OBJECT(owner) : nullptr;
  gpointer data = widget ? g_object_get_data(widget, kWindowIdKey) : nullptr;
  if (!data) {
    data = g_object_get_data(G_OBJECT(handle), kWindowIdKey);
  }
  if (data) {
    g_object_set_data(G_OBJECT(handle), kWindowIdKey, data);
    if (widget) {
      g_object_set_data(widget, kWindowIdKey, data);
    }
    WindowId id = static_cast<WindowId>(reinterpret_cast<uintptr_t>(data));
    TrackWindowIdMapEntry(handle, id);
    return id;
  }
#endif
  {
    std::lock_guard<std::mutex> lock(g_map_mutex);
    auto it = g_window_id_map.find(handle);
    if (it != g_window_id_map.end()) {
      return it->second;
    }
  }
  WindowId new_id = IdAllocator::Allocate<Window>();
  if (new_id != IdAllocator::kInvalidId) {
    gpointer boxed = reinterpret_cast<gpointer>(static_cast<uintptr_t>(new_id));
    g_object_set_data(G_OBJECT(handle), kWindowIdKey, boxed);
#if !NATIVEAPI_GTK4
    if (widget) {
      g_object_set_data(widget, kWindowIdKey, boxed);
    }
#endif
    TrackWindowIdMapEntry(handle, new_id);
  }
  return new_id;
}

static WindowId WindowIdFromWidget(GtkWidget* widget) {
  if (!widget || !GTK_IS_WINDOW(widget)) {
    return IdAllocator::kInvalidId;
  }
  WindowHandle handle = NativeHandleForWindow(GTK_WINDOW(widget));
  return handle ? GetOrCreateWindowId(handle) : IdAllocator::kInvalidId;
}

static gboolean on_show_emission_hook(GSignalInvocationHint*,
                                      guint,
                                      const GValue* param_values,
                                      gpointer) {
  WindowId id = WindowIdFromWidget(GTK_WIDGET(g_value_get_object(&param_values[0])));
  if (id != IdAllocator::kInvalidId) {
    WindowManager::GetInstance().HandleWillShow(id);
  }
  return TRUE;
}

static gboolean on_hide_emission_hook(GSignalInvocationHint*,
                                      guint,
                                      const GValue* param_values,
                                      gpointer) {
  WindowId id = WindowIdFromWidget(GTK_WIDGET(g_value_get_object(&param_values[0])));
  if (id != IdAllocator::kInvalidId) {
    WindowManager::GetInstance().HandleWillHide(id);
  }
  return TRUE;
}

static void InstallGlobalSwizzling() {
  if (g_swizzle_installed) {
    return;
  }
  guint show_id = g_signal_lookup("show", GTK_TYPE_WIDGET);
  guint hide_id = g_signal_lookup("hide", GTK_TYPE_WIDGET);
  if (show_id && !g_show_hook_id) {
    g_show_hook_id = g_signal_add_emission_hook(show_id, 0, on_show_emission_hook, nullptr, nullptr);
  }
  if (hide_id && !g_hide_hook_id) {
    g_hide_hook_id = g_signal_add_emission_hook(hide_id, 0, on_hide_emission_hook, nullptr, nullptr);
  }
  g_swizzle_installed = true;
}

#if NATIVEAPI_GTK4

struct TrackedWindow {
  WindowId id = IdAllocator::kInvalidId;
  bool active = false;
  bool maximized = false;
  bool fullscreened = false;
  bool minimized = false;
  bool shown = false;
  int width = 0;
  int height = 0;
  double scale = 1.0;
  guint resize_idle_id = 0;
  GdkSurface* surface = nullptr;
  std::vector<gulong> window_handlers;
  std::vector<gulong> surface_handlers;
};

static double EffectiveGtk4Scale(GtkWidget* widget) {
  if (!widget || !GTK_IS_WIDGET(widget)) return 1.0;
#if GTK_CHECK_VERSION(4, 12, 0)
  if (GTK_IS_NATIVE(widget)) {
    if (GdkSurface* surface = gtk_native_get_surface(GTK_NATIVE(widget))) {
      const double fractional = gdk_surface_get_scale(surface);
      if (std::isfinite(fractional) && fractional > 0.0) {
        return fractional;
      }
    }
  }
#endif
  const int integer_scale = gtk_widget_get_scale_factor(widget);
  return integer_scale > 0 ? static_cast<double>(integer_scale) : 1.0;
}

static std::map<GtkWindow*, TrackedWindow> g_tracked_windows;
static gulong g_toplevels_changed_id = 0;

static void OnTrackedWindowDestroyed(gpointer, GObject* where_the_object_was) {
  auto* win = reinterpret_cast<GtkWindow*>(where_the_object_was);
  WindowId closed_id = IdAllocator::kInvalidId;
  bool was_shown = false;
  auto it = g_tracked_windows.find(win);
  if (it != g_tracked_windows.end()) {
    if (it->second.resize_idle_id) {
      g_source_remove(it->second.resize_idle_id);
      it->second.resize_idle_id = 0;
    }
    closed_id = it->second.id;
    was_shown = it->second.shown;
    g_tracked_windows.erase(it);
  }
  {
    std::lock_guard<std::mutex> lock(g_map_mutex);
    g_window_id_map.erase(win);
  }
  if (closed_id != IdAllocator::kInvalidId) {
    WindowRegistry::GetInstance().Remove(closed_id);
  }
  if (was_shown && closed_id != IdAllocator::kInvalidId && g_window_signal_fn &&
      g_window_signal_context) {
    g_window_signal_fn(g_window_signal_context, closed_id, "closed");
  }
}

static void OnGtk4WindowActiveChanged(GtkWindow* win, GParamSpec*, gpointer) {
  auto it = g_tracked_windows.find(win);
  if (it == g_tracked_windows.end()) return;
  const bool active = gtk_window_is_active(win) != FALSE;
  if (active == it->second.active) return;
  it->second.active = active;
  if (g_focus_changed_fn && g_focus_changed_context) {
    g_focus_changed_fn(g_focus_changed_context, it->second.id, active);
  }
}

static void OnGtk4WindowMaximizedChanged(GtkWindow* win, GParamSpec*, gpointer) {
  auto it = g_tracked_windows.find(win);
  if (it == g_tracked_windows.end()) return;
  const bool maximized = gtk_window_is_maximized(win) != FALSE;
  if (maximized == it->second.maximized) return;
  it->second.maximized = maximized;
  if (g_window_signal_fn && g_window_signal_context) {
    g_window_signal_fn(g_window_signal_context, it->second.id, maximized ? "maximized" : "restored");
  }
}

static void OnGtk4WindowFullscreenedChanged(GtkWindow* win, GParamSpec*, gpointer) {
  auto it = g_tracked_windows.find(win);
  if (it == g_tracked_windows.end()) return;
  const bool fs = gtk_window_is_fullscreen(win) != FALSE;
  if (fs == it->second.fullscreened) return;
  it->second.fullscreened = fs;
  if (g_window_signal_fn && g_window_signal_context) {
    g_window_signal_fn(g_window_signal_context, it->second.id,
                       fs ? "entered_full_screen" : "exited_full_screen");
  }
}

static void EmitGtk4WindowScaleIfChanged(GtkWindow* win) {
  auto it = g_tracked_windows.find(win);
  if (it == g_tracked_windows.end()) return;
  const double scale = EffectiveGtk4Scale(GTK_WIDGET(win));
  if (std::fabs(scale - it->second.scale) <= 1e-4) return;
  it->second.scale = scale;
  if (g_window_signal_fn && g_window_signal_context) {
    g_window_signal_fn(g_window_signal_context, it->second.id, "scale_factor_changed");
  }
}

static void OnGtk4WindowScaleChanged(GtkWidget* widget, GParamSpec*, gpointer) {
  EmitGtk4WindowScaleIfChanged(GTK_WINDOW(widget));
}

#if GTK_CHECK_VERSION(4, 12, 0)
static void OnGtk4SurfaceScaleChanged(GdkSurface*, GParamSpec*, gpointer data) {
  EmitGtk4WindowScaleIfChanged(static_cast<GtkWindow*>(data));
}
#endif

static void OnGtk4SurfaceStateChanged(GdkToplevel* toplevel, GParamSpec*, gpointer data) {
  auto* win = static_cast<GtkWindow*>(data);
  auto it = g_tracked_windows.find(win);
  if (it == g_tracked_windows.end()) return;
  const GdkToplevelState state = gdk_toplevel_get_state(toplevel);
  const bool minimized = (state & GDK_TOPLEVEL_STATE_MINIMIZED) != 0;
  if (minimized == it->second.minimized) return;
  it->second.minimized = minimized;
  if (g_window_signal_fn && g_window_signal_context) {
    g_window_signal_fn(g_window_signal_context, it->second.id, minimized ? "minimized" : "restored");
  }
}

static void GetGtk4WindowSize(GtkWindow* win, int& w, int& h) {
  w = gtk_widget_get_width(GTK_WIDGET(win));
  h = gtk_widget_get_height(GTK_WIDGET(win));
  if (w <= 0 || h <= 0) {
    gtk_window_get_default_size(win, &w, &h);
  }
}

static void EmitGtk4WindowResizedIfChanged(GtkWindow* win) {
  auto it = g_tracked_windows.find(win);
  if (it == g_tracked_windows.end()) return;
  int w = 0;
  int h = 0;
  GetGtk4WindowSize(win, w, h);
  if (w <= 0 || h <= 0 || (w == it->second.width && h == it->second.height)) return;
  it->second.width = w;
  it->second.height = h;
  if (g_window_signal_fn && g_window_signal_context) {
    g_window_signal_fn(g_window_signal_context, it->second.id, "resized");
  }
}

static gboolean OnGtk4WindowResizeIdle(gpointer data) {
  auto* win = static_cast<GtkWindow*>(data);
  auto it = g_tracked_windows.find(win);
  if (it == g_tracked_windows.end()) return G_SOURCE_REMOVE;
  it->second.resize_idle_id = 0;
  EmitGtk4WindowResizedIfChanged(win);
  return G_SOURCE_REMOVE;
}

static void ScheduleGtk4WindowResizeCheck(GtkWindow* win) {
  EmitGtk4WindowResizedIfChanged(win);
  auto it = g_tracked_windows.find(win);
  if (it == g_tracked_windows.end()) return;
  if (it->second.resize_idle_id == 0) {
    // GdkSurface notify::width/height fires before GTK 4 runs size_allocate,
    // so check again once layout has updated gtk_widget_get_width/height.
    it->second.resize_idle_id =
        g_idle_add_full(G_PRIORITY_HIGH_IDLE, OnGtk4WindowResizeIdle, win, nullptr);
  }
}

static void OnGtk4WindowSizeChanged(GtkWindow* win, GParamSpec*, gpointer) {
  ScheduleGtk4WindowResizeCheck(win);
}

static void OnGtk4SurfaceSizeChanged(GdkSurface*, GParamSpec*, gpointer data) {
  ScheduleGtk4WindowResizeCheck(static_cast<GtkWindow*>(data));
}

static void AttachSurfaceHandlers(GtkWindow* win, TrackedWindow& info) {
  GdkSurface* surface = gtk_native_get_surface(GTK_NATIVE(win));
  if (!surface || surface == info.surface) return;
  info.surface = surface;
  if (GDK_IS_TOPLEVEL(surface)) {
    info.minimized =
        (gdk_toplevel_get_state(GDK_TOPLEVEL(surface)) & GDK_TOPLEVEL_STATE_MINIMIZED) != 0;
    info.surface_handlers.push_back(
        g_signal_connect(surface, "notify::state", G_CALLBACK(OnGtk4SurfaceStateChanged), win));
  }
  info.surface_handlers.push_back(
      g_signal_connect(surface, "notify::width", G_CALLBACK(OnGtk4SurfaceSizeChanged), win));
  info.surface_handlers.push_back(
      g_signal_connect(surface, "notify::height", G_CALLBACK(OnGtk4SurfaceSizeChanged), win));
#if GTK_CHECK_VERSION(4, 12, 0)
  info.surface_handlers.push_back(
      g_signal_connect(surface, "notify::scale", G_CALLBACK(OnGtk4SurfaceScaleChanged), win));
#endif
}

static void OnGtk4WindowMap(GtkWidget* widget, gpointer) {
  auto* win = GTK_WINDOW(widget);
  auto it = g_tracked_windows.find(win);
  if (it == g_tracked_windows.end()) return;
  AttachSurfaceHandlers(win, it->second);
  ScheduleGtk4WindowResizeCheck(win);
  if (!it->second.shown) {
    it->second.shown = true;
    if (g_window_signal_fn && g_window_signal_context) {
      g_window_signal_fn(g_window_signal_context, it->second.id, "created");
    }
  }
}

static void TrackGtk4Window(GtkWindow* win, bool seed_existing) {
  if (!win || !GTK_IS_WINDOW(win) || g_tracked_windows.count(win)) {
    return;
  }
  TrackedWindow info;
  info.id = GetOrCreateWindowId(win);
  info.active = gtk_window_is_active(win) != FALSE;
  info.maximized = gtk_window_is_maximized(win) != FALSE;
  info.fullscreened = gtk_window_is_fullscreen(win) != FALSE;
  info.scale = EffectiveGtk4Scale(GTK_WIDGET(win));
  GetGtk4WindowSize(win, info.width, info.height);
  info.shown = seed_existing && gtk_widget_get_mapped(GTK_WIDGET(win)) != FALSE;
  info.window_handlers.push_back(
      g_signal_connect(win, "notify::is-active", G_CALLBACK(OnGtk4WindowActiveChanged), nullptr));
  info.window_handlers.push_back(
      g_signal_connect(win, "notify::maximized", G_CALLBACK(OnGtk4WindowMaximizedChanged), nullptr));
  info.window_handlers.push_back(g_signal_connect(
      win, "notify::fullscreened", G_CALLBACK(OnGtk4WindowFullscreenedChanged), nullptr));
  info.window_handlers.push_back(
      g_signal_connect(win, "notify::scale-factor", G_CALLBACK(OnGtk4WindowScaleChanged), nullptr));
  info.window_handlers.push_back(
      g_signal_connect(win, "notify::default-width", G_CALLBACK(OnGtk4WindowSizeChanged), nullptr));
  info.window_handlers.push_back(g_signal_connect(
      win, "notify::default-height", G_CALLBACK(OnGtk4WindowSizeChanged), nullptr));
  info.window_handlers.push_back(
      g_signal_connect(win, "map", G_CALLBACK(OnGtk4WindowMap), nullptr));
  if (gtk_widget_get_realized(GTK_WIDGET(win))) {
    AttachSurfaceHandlers(win, info);
  }
  g_tracked_windows.emplace(win, std::move(info));
  g_object_weak_ref(G_OBJECT(win), OnTrackedWindowDestroyed, nullptr);
}

static void OnToplevelsChanged(GListModel* model,
                               guint position,
                               guint /*removed*/,
                               guint added,
                               gpointer) {
  for (guint i = 0; i < added; ++i) {
    GtkWindow* win = GTK_WINDOW(g_list_model_get_item(model, position + i));
    if (win) {
      TrackGtk4Window(win, false);
      g_object_unref(win);
    }
  }
}

#else

static const char* kObservedIconifiedKey = "NativeAPIObservedIconified";

static std::set<GtkWidget*> g_hooked_widgets;
static std::mutex g_hook_mutex;

static gulong g_focus_in_hook_id = 0;
static gulong g_focus_out_hook_id = 0;
static gulong g_window_state_hook_id = 0;
static gulong g_configure_hook_id = 0;
static gulong g_map_hook_id = 0;

static std::map<GtkWidget*, GdkRectangle> g_window_geometry;
static std::map<GtkWidget*, int> g_window_scale_factors;
static std::map<GtkWidget*, WindowId> g_shown_windows;

static gboolean HandleFocusEmission(const GValue* param_values, bool focused) {
  GtkWidget* widget = GTK_WIDGET(g_value_get_object(&param_values[0]));
  if (!widget || !GTK_IS_WINDOW(widget) || !gtk_widget_is_toplevel(widget)) {
    return TRUE;
  }
  GdkWindow* gdk_window = gtk_widget_get_window(widget);
  if (!gdk_window || !g_focus_changed_fn || !g_focus_changed_context) {
    return TRUE;
  }
  WindowId id = GetOrCreateWindowId(gdk_window);
  if (id != IdAllocator::kInvalidId) {
    g_focus_changed_fn(g_focus_changed_context, id, focused);
  }
  return TRUE;
}

static gboolean on_focus_in_emission_hook(GSignalInvocationHint*,
                                          guint,
                                          const GValue* param_values,
                                          gpointer) {
  return HandleFocusEmission(param_values, true);
}

static gboolean on_focus_out_emission_hook(GSignalInvocationHint*,
                                           guint,
                                           const GValue* param_values,
                                           gpointer) {
  return HandleFocusEmission(param_values, false);
}

static void InstallFocusHooks() {
  guint focus_in_id = g_signal_lookup("focus-in-event", GTK_TYPE_WIDGET);
  guint focus_out_id = g_signal_lookup("focus-out-event", GTK_TYPE_WIDGET);
  if (focus_in_id != 0 && g_focus_in_hook_id == 0) {
    g_focus_in_hook_id =
        g_signal_add_emission_hook(focus_in_id, 0, on_focus_in_emission_hook, nullptr, nullptr);
  }
  if (focus_out_id != 0 && g_focus_out_hook_id == 0) {
    g_focus_out_hook_id =
        g_signal_add_emission_hook(focus_out_id, 0, on_focus_out_emission_hook, nullptr, nullptr);
  }
}

static void RemoveFocusHooks() {
  guint focus_in_id = g_signal_lookup("focus-in-event", GTK_TYPE_WIDGET);
  guint focus_out_id = g_signal_lookup("focus-out-event", GTK_TYPE_WIDGET);
  if (g_focus_in_hook_id != 0 && focus_in_id != 0) {
    g_signal_remove_emission_hook(focus_in_id, g_focus_in_hook_id);
  }
  if (g_focus_out_hook_id != 0 && focus_out_id != 0) {
    g_signal_remove_emission_hook(focus_out_id, g_focus_out_hook_id);
  }
  g_focus_in_hook_id = 0;
  g_focus_out_hook_id = 0;
}

static gboolean OnGtkMapEvent(GtkWidget* widget, GdkEvent*, gpointer) {
  WindowId id = WindowIdFromWidget(widget);
  if (id != IdAllocator::kInvalidId) {
    WindowManager::GetInstance().HandleWillShow(id);
  }
  return FALSE;
}

static gboolean OnGtkUnmapEvent(GtkWidget* widget, GdkEvent*, gpointer) {
  WindowId id = WindowIdFromWidget(widget);
  if (id != IdAllocator::kInvalidId) {
    WindowManager::GetInstance().HandleWillHide(id);
  }
  return FALSE;
}

static void OnHookedWidgetDestroyed(gpointer, GObject* object) {
  std::lock_guard<std::mutex> lock(g_hook_mutex);
  g_hooked_widgets.erase(reinterpret_cast<GtkWidget*>(object));
}

static void InstallShowHideHooks(GtkWidget* widget) {
  if (!widget || !GTK_IS_WINDOW(widget)) {
    return;
  }
  std::lock_guard<std::mutex> lock(g_hook_mutex);
  if (g_hooked_widgets.count(widget)) {
    return;
  }
  g_signal_connect(G_OBJECT(widget), "map-event", G_CALLBACK(OnGtkMapEvent), nullptr);
  g_signal_connect(G_OBJECT(widget), "unmap-event", G_CALLBACK(OnGtkUnmapEvent), nullptr);
  g_hooked_widgets.insert(widget);
  g_object_weak_ref(G_OBJECT(widget), OnHookedWidgetDestroyed, nullptr);
}

static void OnToplevelScaleFactorChanged(GtkWidget* widget, GParamSpec*, gpointer) {
  if (!widget || !GTK_IS_WINDOW(widget) || !gtk_widget_is_toplevel(widget) ||
      gtk_window_get_window_type(GTK_WINDOW(widget)) != GTK_WINDOW_TOPLEVEL) {
    return;
  }
  GdkWindow* gdk_window = gtk_widget_get_window(widget);
  if (!gdk_window || !g_window_signal_fn || !g_window_signal_context) {
    return;
  }
  const int scale = gtk_widget_get_scale_factor(widget);
  auto it = g_window_scale_factors.find(widget);
  if (it != g_window_scale_factors.end() && it->second == scale) {
    return;
  }
  g_window_scale_factors[widget] = scale;
  const WindowId id = GetOrCreateWindowId(gdk_window);
  if (id != IdAllocator::kInvalidId) {
    g_window_signal_fn(g_window_signal_context, id, "scale_factor_changed");
  }
}

static void OnScaleTrackedWidgetDestroyed(gpointer, GObject* where_the_object_was) {
  g_window_scale_factors.erase(reinterpret_cast<GtkWidget*>(where_the_object_was));
}

static void TrackToplevelScaleFactor(GtkWidget* widget) {
  if (!widget || g_window_scale_factors.count(widget)) {
    return;
  }
  g_window_scale_factors[widget] = gtk_widget_get_scale_factor(widget);
  g_signal_connect(G_OBJECT(widget), "notify::scale-factor",
                   G_CALLBACK(OnToplevelScaleFactorChanged), nullptr);
  g_object_weak_ref(G_OBJECT(widget), OnScaleTrackedWidgetDestroyed, nullptr);
}

static void OnTrackedWidgetDestroyed(gpointer, GObject* where_the_object_was) {
  g_window_geometry.erase(reinterpret_cast<GtkWidget*>(where_the_object_was));
}

static WindowId ToplevelIdFromEmission(const GValue* param_values, GtkWidget** widget_out) {
  GtkWidget* widget = GTK_WIDGET(g_value_get_object(&param_values[0]));
  if (!widget || !GTK_IS_WINDOW(widget) || !gtk_widget_is_toplevel(widget) ||
      gtk_window_get_window_type(GTK_WINDOW(widget)) != GTK_WINDOW_TOPLEVEL) {
    return IdAllocator::kInvalidId;
  }
  GdkWindow* gdk_window = gtk_widget_get_window(widget);
  if (!gdk_window || !g_window_signal_fn || !g_window_signal_context) {
    return IdAllocator::kInvalidId;
  }
  *widget_out = widget;
  return GetOrCreateWindowId(gdk_window);
}

static gboolean on_window_state_emission_hook(GSignalInvocationHint*,
                                              guint n_param_values,
                                              const GValue* param_values,
                                              gpointer) {
  if (n_param_values < 2) return TRUE;
  GtkWidget* widget = nullptr;
  WindowId id = ToplevelIdFromEmission(param_values, &widget);
  GdkEvent* event = static_cast<GdkEvent*>(g_value_get_boxed(&param_values[1]));
  if (id == IdAllocator::kInvalidId || !event || event->type != GDK_WINDOW_STATE) {
    return TRUE;
  }

  const GdkWindowState changed = event->window_state.changed_mask;
  const GdkWindowState state = event->window_state.new_window_state;
  if (changed & GDK_WINDOW_STATE_ICONIFIED) {
    if (!g_object_get_data(G_OBJECT(widget), "NativeAPIIconifyReconcile")) {
      const guint source = g_idle_add_full(
          G_PRIORITY_DEFAULT_IDLE,
          +[](gpointer data) -> gboolean {
            auto* w = GTK_WIDGET(data);
            g_object_set_data(G_OBJECT(w), "NativeAPIIconifyReconcile", nullptr);
            auto* surface = gtk_widget_get_window(w);
            if (!surface || !g_window_signal_fn || !g_window_signal_context) {
              return G_SOURCE_REMOVE;
            }
            const auto st = gdk_window_get_state(surface);
            if (st & GDK_WINDOW_STATE_WITHDRAWN) {
              return G_SOURCE_REMOVE;
            }
            const bool previous =
                GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), kObservedIconifiedKey)) == 2;
            const bool minimized = (st & GDK_WINDOW_STATE_ICONIFIED) != 0;
            g_object_set_data(G_OBJECT(w), kObservedIconifiedKey,
                              GINT_TO_POINTER(minimized ? 2 : 1));
            if (previous != minimized) {
              g_window_signal_fn(g_window_signal_context, GetOrCreateWindowId(surface),
                                 minimized ? "minimized" : "restored");
            }
            return G_SOURCE_REMOVE;
          },
          g_object_ref(widget), g_object_unref);
      g_object_set_data(G_OBJECT(widget), "NativeAPIIconifyReconcile", GUINT_TO_POINTER(source));
    }
  }
  if (changed & GDK_WINDOW_STATE_MAXIMIZED) {
    g_window_signal_fn(g_window_signal_context, id,
                       (state & GDK_WINDOW_STATE_MAXIMIZED) ? "maximized" : "restored");
  }
  if (changed & GDK_WINDOW_STATE_FULLSCREEN) {
    g_window_signal_fn(g_window_signal_context, id,
                       (state & GDK_WINDOW_STATE_FULLSCREEN) ? "entered_full_screen"
                                                             : "exited_full_screen");
  }
  return TRUE;
}

static gboolean on_configure_emission_hook(GSignalInvocationHint*,
                                           guint n_param_values,
                                           const GValue* param_values,
                                           gpointer) {
  if (n_param_values < 2) return TRUE;
  GtkWidget* widget = nullptr;
  WindowId id = ToplevelIdFromEmission(param_values, &widget);
  GdkEvent* event = static_cast<GdkEvent*>(g_value_get_boxed(&param_values[1]));
  if (id == IdAllocator::kInvalidId || !event || event->type != GDK_CONFIGURE) {
    return TRUE;
  }

  const GdkRectangle current = {event->configure.x, event->configure.y, event->configure.width,
                                event->configure.height};
  auto it = g_window_geometry.find(widget);
  if (it == g_window_geometry.end()) {
    g_window_geometry[widget] = current;
    TrackToplevelScaleFactor(widget);
    g_object_weak_ref(G_OBJECT(widget), OnTrackedWidgetDestroyed, nullptr);
    return TRUE;
  }

  const GdkRectangle previous = it->second;
  it->second = current;
  if (current.x != previous.x || current.y != previous.y) {
    g_window_signal_fn(g_window_signal_context, id, "moved");
  }
  if (current.width != previous.width || current.height != previous.height) {
    g_window_signal_fn(g_window_signal_context, id, "resized");
  }
  return TRUE;
}

static void OnShownWidgetDestroyed(gpointer, GObject* where_the_object_was) {
  auto it = g_shown_windows.find(reinterpret_cast<GtkWidget*>(where_the_object_was));
  if (it == g_shown_windows.end()) {
    return;
  }
  const WindowId id = it->second;
  g_shown_windows.erase(it);
  if (id != IdAllocator::kInvalidId) {
    WindowRegistry::GetInstance().Remove(id);
  }
  if (g_window_signal_fn && g_window_signal_context) {
    g_window_signal_fn(g_window_signal_context, id, "closed");
  }
}

static gboolean on_map_emission_hook(GSignalInvocationHint*,
                                     guint n_param_values,
                                     const GValue* param_values,
                                     gpointer) {
  if (n_param_values < 1) return TRUE;
  GtkWidget* widget = nullptr;
  WindowId id = ToplevelIdFromEmission(param_values, &widget);
  if (id == IdAllocator::kInvalidId || g_shown_windows.count(widget)) {
    return TRUE;
  }
  g_shown_windows[widget] = id;
  if (!g_window_geometry.count(widget)) {
    TrackToplevelScaleFactor(widget);
  }
  g_object_weak_ref(G_OBJECT(widget), OnShownWidgetDestroyed, nullptr);
  g_window_signal_fn(g_window_signal_context, id, "created");
  return TRUE;
}

static void InstallWindowSignalHooks() {
  guint map_id = g_signal_lookup("map-event", GTK_TYPE_WIDGET);
  guint state_id = g_signal_lookup("window-state-event", GTK_TYPE_WIDGET);
  guint configure_id = g_signal_lookup("configure-event", GTK_TYPE_WIDGET);
  if (map_id && !g_map_hook_id) {
    g_map_hook_id = g_signal_add_emission_hook(map_id, 0, on_map_emission_hook, nullptr, nullptr);
  }
  if (state_id && !g_window_state_hook_id) {
    g_window_state_hook_id =
        g_signal_add_emission_hook(state_id, 0, on_window_state_emission_hook, nullptr, nullptr);
  }
  if (configure_id && !g_configure_hook_id) {
    g_configure_hook_id =
        g_signal_add_emission_hook(configure_id, 0, on_configure_emission_hook, nullptr, nullptr);
  }
}

static void RemoveWindowSignalHooks() {
  guint map_id = g_signal_lookup("map-event", GTK_TYPE_WIDGET);
  guint state_id = g_signal_lookup("window-state-event", GTK_TYPE_WIDGET);
  guint configure_id = g_signal_lookup("configure-event", GTK_TYPE_WIDGET);
  if (g_map_hook_id && map_id) g_signal_remove_emission_hook(map_id, g_map_hook_id);
  if (g_window_state_hook_id && state_id)
    g_signal_remove_emission_hook(state_id, g_window_state_hook_id);
  if (g_configure_hook_id && configure_id)
    g_signal_remove_emission_hook(configure_id, g_configure_hook_id);
  g_map_hook_id = 0;
  g_window_state_hook_id = 0;
  g_configure_hook_id = 0;
}

static bool GdkWindowContainsPoint(GdkWindow* gdk_window, gint x, gint y) {
  GdkRectangle frame;
  gdk_window_get_frame_extents(gdk_window, &frame);
  return x >= frame.x && y >= frame.y && x < frame.x + frame.width && y < frame.y + frame.height;
}

static bool GdkWindowIsShown(GdkWindow* gdk_window) {
  GdkWindowState state = gdk_window_get_state(gdk_window);
  return (state & (GDK_WINDOW_STATE_WITHDRAWN | GDK_WINDOW_STATE_ICONIFIED)) == 0;
}

static GtkWindow* OwningGtkWindow(GdkWindow* gdk_window) {
  gpointer user_data = nullptr;
  gdk_window_get_user_data(gdk_window, &user_data);
  return user_data && GTK_IS_WINDOW(user_data) ? GTK_WINDOW(user_data) : nullptr;
}

#endif

static void RemoveShowHideHooks() {
  const guint show_id = g_signal_lookup("show", GTK_TYPE_WIDGET);
  const guint hide_id = g_signal_lookup("hide", GTK_TYPE_WIDGET);
  if (g_show_hook_id && show_id) g_signal_remove_emission_hook(show_id, g_show_hook_id);
  if (g_hide_hook_id && hide_id) g_signal_remove_emission_hook(hide_id, g_hide_hook_id);
  g_show_hook_id = 0;
  g_hide_hook_id = 0;
  g_swizzle_installed = false;

#if !NATIVEAPI_GTK4
  std::lock_guard<std::mutex> lock(g_hook_mutex);
  for (auto* widget : g_hooked_widgets) {
    g_signal_handlers_disconnect_by_func(G_OBJECT(widget),
                                         reinterpret_cast<gpointer>(OnGtkMapEvent), nullptr);
    g_signal_handlers_disconnect_by_func(G_OBJECT(widget),
                                         reinterpret_cast<gpointer>(OnGtkUnmapEvent), nullptr);
    g_object_weak_unref(G_OBJECT(widget), OnHookedWidgetDestroyed, nullptr);
  }
  g_hooked_widgets.clear();
#endif
}

class WindowManager::Impl {
 public:
  explicit Impl(WindowManager* manager) : manager_(manager) {}
  ~Impl() = default;

  void StartEventListening() {
    InstallGlobalSwizzling();
    g_focus_changed_context = this;
    g_focus_changed_fn = [](void* impl, WindowId id, bool focused) {
      static_cast<Impl*>(impl)->OnWindowFocusChanged(id, focused);
    };
    g_window_signal_context = this;
    g_window_signal_fn = [](void* impl, WindowId id, const char* event_type) {
      static_cast<Impl*>(impl)->OnWindowSignal(id, event_type);
    };

#if NATIVEAPI_GTK4
    if (gdk_display_get_default()) {
      GListModel* toplevels = gtk_window_get_toplevels();
      if (toplevels && !g_toplevels_changed_id) {
        g_toplevels_changed_id =
            g_signal_connect(toplevels, "items-changed", G_CALLBACK(OnToplevelsChanged), nullptr);
      }
      ForEachToplevel([](GtkWindow* win) {
        TrackGtk4Window(win, true);
        return true;
      });
    }
#else
    InstallFocusHooks();
    InstallWindowSignalHooks();
    if (gdk_display_get_default()) {
      ForEachToplevel([](GtkWindow* gtk_window) {
        GtkWidget* widget = GTK_WIDGET(gtk_window);
        InstallShowHideHooks(widget);
        if (auto* surface = gtk_widget_get_window(widget)) {
          const bool minimized = (gdk_window_get_state(surface) & GDK_WINDOW_STATE_ICONIFIED) != 0;
          g_object_set_data(G_OBJECT(gtk_window), kObservedIconifiedKey,
                            GINT_TO_POINTER(minimized ? 2 : 1));
        }
        SeedWindowGeometry(widget);
        SeedShownWindow(widget);
        return true;
      });
    }
#endif
  }

  void StopEventListening() {
    if (!will_show_hook_ && !will_hide_hook_) {
      RemoveShowHideHooks();
    }
#if NATIVEAPI_GTK4
    if (g_toplevels_changed_id) {
      if (GListModel* toplevels = gtk_window_get_toplevels()) {
        g_signal_handler_disconnect(toplevels, g_toplevels_changed_id);
      }
      g_toplevels_changed_id = 0;
    }
#else
    RemoveFocusHooks();
    RemoveWindowSignalHooks();
#endif
    g_focus_changed_fn = nullptr;
    g_focus_changed_context = nullptr;
    g_window_signal_fn = nullptr;
    g_window_signal_context = nullptr;

#if NATIVEAPI_GTK4
    for (auto& entry : g_tracked_windows) {
      if (entry.second.resize_idle_id) {
        g_source_remove(entry.second.resize_idle_id);
        entry.second.resize_idle_id = 0;
      }
      GtkWindow* win = entry.first;
      if (G_IS_OBJECT(win)) {
        for (gulong h : entry.second.window_handlers) {
          if (g_signal_handler_is_connected(win, h)) g_signal_handler_disconnect(win, h);
        }
        g_object_weak_unref(G_OBJECT(win), OnTrackedWindowDestroyed, nullptr);
      }
      if (entry.second.surface && G_IS_OBJECT(entry.second.surface)) {
        for (gulong h : entry.second.surface_handlers) {
          if (g_signal_handler_is_connected(entry.second.surface, h)) {
            g_signal_handler_disconnect(entry.second.surface, h);
          }
        }
      }
    }
    g_tracked_windows.clear();
#else
    for (const auto& entry : g_window_scale_factors) {
      g_signal_handlers_disconnect_by_func(
          G_OBJECT(entry.first), reinterpret_cast<gpointer>(OnToplevelScaleFactorChanged), nullptr);
      g_object_weak_unref(G_OBJECT(entry.first), OnScaleTrackedWidgetDestroyed, nullptr);
    }
    g_window_scale_factors.clear();
    for (const auto& entry : g_window_geometry) {
      g_object_weak_unref(G_OBJECT(entry.first), OnTrackedWidgetDestroyed, nullptr);
    }
    g_window_geometry.clear();
    for (const auto& entry : g_shown_windows) {
      g_object_weak_unref(G_OBJECT(entry.first), OnShownWidgetDestroyed, nullptr);
    }
    g_shown_windows.clear();
#endif
  }

  void OnWindowSignal(WindowId window_id, const std::string& event_type) {
    if (event_type == "created") {
      manager_->DispatchWindowEvent(WindowCreatedEvent(window_id));
    } else if (event_type == "closed") {
      manager_->DispatchWindowEvent(WindowClosedEvent(window_id));
    } else if (event_type == "minimized") {
      manager_->DispatchWindowEvent(WindowMinimizedEvent(window_id));
    } else if (event_type == "maximized") {
      manager_->DispatchWindowEvent(WindowMaximizedEvent(window_id));
    } else if (event_type == "restored") {
      manager_->DispatchWindowEvent(WindowRestoredEvent(window_id));
    } else if (event_type == "entered_full_screen") {
      manager_->DispatchWindowEvent(WindowEnteredFullScreenEvent(window_id));
    } else if (event_type == "exited_full_screen") {
      manager_->DispatchWindowEvent(WindowExitedFullScreenEvent(window_id));
    } else if (event_type == "moved" || event_type == "resized") {
      auto window = manager_->Get(window_id);
      if (!window) {
        return;
      }
      if (event_type == "moved") {
        manager_->DispatchWindowEvent(WindowMovedEvent(window_id, window->GetPosition()));
      } else {
        manager_->DispatchWindowEvent(WindowResizedEvent(window_id, window->GetSize()));
      }
    } else if (event_type == "scale_factor_changed") {
      WindowHandle handle = FindWindowHandleById(window_id);
#if NATIVEAPI_GTK4
      const double scale = handle ? EffectiveGtk4Scale(GTK_WIDGET(handle)) : 1.0;
#else
      const int raw_scale = handle ? gdk_window_get_scale_factor(handle) : 1;
      const double scale = raw_scale > 0 ? static_cast<double>(raw_scale) : 1.0;
#endif
      manager_->DispatchWindowEvent(WindowScaleFactorChangedEvent(window_id, scale));
    }
  }

  void OnWindowFocusChanged(WindowId window_id, bool focused) {
    if (focused) {
      manager_->DispatchWindowEvent(WindowFocusedEvent(window_id));
    } else {
      manager_->DispatchWindowEvent(WindowBlurredEvent(window_id));
    }
  }

 private:
#if !NATIVEAPI_GTK4
  static void SeedWindowGeometry(GtkWidget* widget) {
    GdkWindow* gdk_window = gtk_widget_get_window(widget);
    if (!gdk_window || gtk_window_get_window_type(GTK_WINDOW(widget)) != GTK_WINDOW_TOPLEVEL ||
        g_window_geometry.count(widget)) {
      return;
    }
    GdkRectangle geometry = {0, 0, 0, 0};
    gdk_window_get_position(gdk_window, &geometry.x, &geometry.y);
    geometry.width = gdk_window_get_width(gdk_window);
    geometry.height = gdk_window_get_height(gdk_window);
    g_window_geometry[widget] = geometry;
    TrackToplevelScaleFactor(widget);
    g_object_weak_ref(G_OBJECT(widget), OnTrackedWidgetDestroyed, nullptr);
  }

  static void SeedShownWindow(GtkWidget* widget) {
    GdkWindow* gdk_window = gtk_widget_get_window(widget);
    if (!gdk_window || gtk_window_get_window_type(GTK_WINDOW(widget)) != GTK_WINDOW_TOPLEVEL ||
        !gtk_widget_get_mapped(widget) || g_shown_windows.count(widget)) {
      return;
    }
    WindowId id = GetOrCreateWindowId(gdk_window);
    if (id == IdAllocator::kInvalidId) {
      return;
    }
    g_shown_windows[widget] = id;
    g_object_weak_ref(G_OBJECT(widget), OnShownWidgetDestroyed, nullptr);
  }
#endif

  WindowManager* manager_;
  std::shared_ptr<WindowManager::WindowWillShowHook> will_show_hook_;
  std::shared_ptr<WindowManager::WindowWillHideHook> will_hide_hook_;
  friend class WindowManager;
};

WindowManager::WindowManager() : pimpl_(std::make_unique<Impl>(this)) {
  if (!gdk_display_get_default()) {
    fflush(stderr);
    int saved_stderr = dup(STDERR_FILENO);
    int devnull = open("/dev/null", O_WRONLY | O_CLOEXEC);
    if (devnull != -1) {
      dup2(devnull, STDERR_FILENO);
      close(devnull);
    }
    linux_gtk::InitCheck();
    fflush(stderr);
    if (saved_stderr != -1) {
      dup2(saved_stderr, STDERR_FILENO);
      close(saved_stderr);
    }
  }
}

WindowManager::~WindowManager() {
  ShutdownEmitter();
  StopEventListening();
  RemoveShowHideHooks();
}

std::shared_ptr<Window> WindowManager::Get(WindowId id) {
  if (auto cached = WindowRegistry::GetInstance().Get(id)) {
    return cached;
  }
  if (!gdk_display_get_default()) {
    return nullptr;
  }
  std::shared_ptr<Window> result;
  ForEachToplevel([&](GtkWindow* win) {
    WindowHandle handle = NativeHandleForWindow(win);
    if (handle && GetOrCreateWindowId(handle) == id) {
      result = std::make_shared<Window>(static_cast<void*>(handle));
      WindowRegistry::GetInstance().Add(id, result);
      return false;
    }
    return true;
  });
  return result;
}

std::vector<std::shared_ptr<Window>> WindowManager::GetAll() {
  if (!gdk_display_get_default()) {
    return {};
  }
  ForEachToplevel([](GtkWindow* win) {
    WindowHandle handle = NativeHandleForWindow(win);
    if (handle) {
      WindowId window_id = GetOrCreateWindowId(handle);
      if (!WindowRegistry::GetInstance().Get(window_id)) {
        auto window = std::make_shared<Window>(static_cast<void*>(handle));
        WindowRegistry::GetInstance().Add(window_id, window);
      }
    }
    return true;
  });
  return WindowRegistry::GetInstance().GetAll();
}

std::shared_ptr<Window> WindowManager::GetWindowAtPoint(Point point, WindowId excluded_window_id) {
#if NATIVEAPI_GTK4
  if (!gdk_display_get_default()) {
    return nullptr;
  }
  GtkWindow* excluded =
      excluded_window_id != 0 ? FindWindowHandleById(excluded_window_id) : nullptr;
  GtkWindow* found = nullptr;
  ForEachToplevel([&](GtkWindow* win) {
    if (win != excluded && gtk_widget_get_visible(GTK_WIDGET(win))) {
      if (auto wrapped = Get(GetOrCreateWindowId(win))) {
        Rectangle bounds = wrapped->GetBounds();
        if (point.x >= bounds.x && point.y >= bounds.y && point.x < bounds.x + bounds.width &&
            point.y < bounds.y + bounds.height) {
          if (!found || gtk_window_is_active(win)) {
            found = win;
          }
        }
      }
    }
    return true;
  });
  return found ? Get(GetOrCreateWindowId(found)) : nullptr;
#else
  GdkScreen* screen = gdk_screen_get_default();
  if (!screen) {
    return nullptr;
  }
  GdkWindow* excluded = nullptr;
  if (excluded_window_id != 0) {
    if (auto window = Get(excluded_window_id)) {
      auto* widget = static_cast<GtkWidget*>(window->GetNativeObject());
      excluded = widget ? gtk_widget_get_window(widget) : nullptr;
    }
  }
  const gint x = static_cast<gint>(point.x);
  const gint y = static_cast<gint>(point.y);
  GdkWindow* found = nullptr;
  if (GList* stack = gdk_screen_get_window_stack(screen)) {
    for (GList* l = g_list_last(stack); l != nullptr; l = l->prev) {
      GdkWindow* candidate = GDK_WINDOW(l->data);
      if (candidate == excluded || !GdkWindowIsShown(candidate) ||
          !GdkWindowContainsPoint(candidate, x, y)) {
        continue;
      }
      found = OwningGtkWindow(candidate) ? candidate : nullptr;
      break;
    }
    g_list_free_full(stack, g_object_unref);
  } else {
    ForEachToplevel([&](GtkWindow* gtk_window) {
      GdkWindow* candidate = gtk_widget_get_window(GTK_WIDGET(gtk_window));
      if (!candidate || candidate == excluded ||
          gtk_window_get_window_type(gtk_window) != GTK_WINDOW_TOPLEVEL ||
          !gtk_widget_get_visible(GTK_WIDGET(gtk_window)) || !GdkWindowIsShown(candidate) ||
          !GdkWindowContainsPoint(candidate, x, y)) {
        return true;
      }
      if (!found || gtk_window_is_active(gtk_window)) {
        found = candidate;
      }
      return true;
    });
  }
  if (!found) {
    return nullptr;
  }
  WindowId window_id = GetOrCreateWindowId(found);
  return window_id == IdAllocator::kInvalidId ? nullptr : Get(window_id);
#endif
}

std::shared_ptr<Window> WindowManager::GetCurrent() {
  if (!gdk_display_get_default()) {
    return nullptr;
  }
  WindowHandle active_handle = nullptr;
  WindowHandle first_visible = nullptr;
  WindowHandle first_hidden = nullptr;
  ForEachToplevel([&](GtkWindow* win) {
    WindowHandle handle = NativeHandleForWindow(win);
    if (!handle) {
      return true;
    }
    if (!gtk_widget_get_visible(GTK_WIDGET(win))) {
#if !NATIVEAPI_GTK4
      if (!first_hidden && gtk_window_get_window_type(win) == GTK_WINDOW_TOPLEVEL) {
        first_hidden = handle;
      }
#else
      if (!first_hidden) {
        first_hidden = handle;
      }
#endif
      return true;
    }
    if (gtk_window_is_active(win)) {
      active_handle = handle;
      return false;
    }
    if (!first_visible) {
      first_visible = handle;
    }
    return true;
  });
  WindowHandle chosen = active_handle ? active_handle : (first_visible ? first_visible : first_hidden);
  return chosen ? Get(GetOrCreateWindowId(chosen)) : nullptr;
}

std::shared_ptr<Window> WindowManager::GetFocused() const {
  if (!gdk_display_get_default()) {
    return nullptr;
  }
  WindowHandle active_handle = nullptr;
  ForEachToplevel([&](GtkWindow* win) {
    WindowHandle handle = NativeHandleForWindow(win);
    if (!handle || !gtk_widget_get_visible(GTK_WIDGET(win))) {
      return true;
    }
    if (gtk_window_is_active(win)) {
      active_handle = handle;
      return false;
    }
    return true;
  });
  if (!active_handle) {
    return nullptr;
  }
  WindowId id = GetOrCreateWindowId(active_handle);
  if (id == IdAllocator::kInvalidId) {
    return nullptr;
  }
  if (auto cached = WindowRegistry::GetInstance().Get(id)) {
    return cached;
  }
  auto window = std::make_shared<Window>(static_cast<void*>(active_handle));
  WindowRegistry::GetInstance().Add(id, window);
  return window;
}

std::shared_ptr<Window> WindowManager::GetKeyWindow() const {
  return nullptr;
}

std::shared_ptr<Window> WindowManager::GetMainWindow() const {
  return nullptr;
}

void WindowManager::SetWillShowHook(std::optional<WindowWillShowHook> hook) {
  pimpl_->will_show_hook_ =
      hook && *hook ? std::make_shared<WindowWillShowHook>(std::move(*hook)) : nullptr;
  if (pimpl_->will_show_hook_) {
    InstallGlobalSwizzling();
  }
}

void WindowManager::SetWillHideHook(std::optional<WindowWillHideHook> hook) {
  pimpl_->will_hide_hook_ =
      hook && *hook ? std::make_shared<WindowWillHideHook>(std::move(*hook)) : nullptr;
  if (pimpl_->will_hide_hook_) {
    InstallGlobalSwizzling();
  }
}

bool WindowManager::HasWillShowHook() const { return pimpl_->will_show_hook_ != nullptr; }
bool WindowManager::HasWillHideHook() const { return pimpl_->will_hide_hook_ != nullptr; }

void WindowManager::HandleWillShow(WindowId id) {
  auto hook = pimpl_->will_show_hook_;
  if (hook) (*hook)(id);
}

void WindowManager::HandleWillHide(WindowId id) {
  auto hook = pimpl_->will_hide_hook_;
  if (hook) (*hook)(id);
}

bool WindowManager::CallOriginalShow(WindowId id) {
  WindowHandle handle = FindWindowHandleById(id);
  if (!handle) {
    return false;
  }
#if NATIVEAPI_GTK4
  gtk_widget_set_visible(GTK_WIDGET(handle), TRUE);
#else
  gdk_window_show(handle);
#endif
  return true;
}

bool WindowManager::CallOriginalHide(WindowId id) {
  WindowHandle handle = FindWindowHandleById(id);
  if (!handle) {
    return false;
  }
#if NATIVEAPI_GTK4
  gtk_widget_set_visible(GTK_WIDGET(handle), FALSE);
#else
  gdk_window_hide(handle);
#endif
  return true;
}

void WindowManager::StartEventListening() { pimpl_->StartEventListening(); }
void WindowManager::StopEventListening() { pimpl_->StopEventListening(); }

void WindowManager::DispatchWindowEvent(const WindowEvent& event) {
  detail::EmitObservedWindowEvent(event);
  Emit(event);
}

}  // namespace nativeapi
