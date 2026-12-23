#include "../../window_close_dispatch.h"
#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>

#include "../../window.h"
#include "../../window_manager.h"
#include "../../window_registry.h"

// Import GTK headers
#include "gtk_compat_linux.h"

namespace nativeapi {

// Key to store/retrieve WindowId on GObjects (must match window_linux.cpp)
static const char* kWindowIdKey = "NativeAPIWindowId";

#if NATIVEAPI_GTK4

static std::unordered_map<GtkWindow*, WindowId> g_window_id_map;
static std::mutex g_map_mutex;

static void OnWindowIdMapObjectDestroyed(gpointer, GObject* where_the_object_was) {
  auto* win = reinterpret_cast<GtkWindow*>(where_the_object_was);
  std::lock_guard<std::mutex> lock(g_map_mutex);
  g_window_id_map.erase(win);
}

static void TrackWindowIdMapEntry(GtkWindow* gtk_window, WindowId id) {
  static const char* kMapWeakRefKey = "NativeAPIMapWeakRef";
  {
    std::lock_guard<std::mutex> lock(g_map_mutex);
    g_window_id_map[gtk_window] = id;
  }
  if (!g_object_get_data(G_OBJECT(gtk_window), kMapWeakRefKey)) {
    g_object_set_data(G_OBJECT(gtk_window), kMapWeakRefKey, GINT_TO_POINTER(1));
    g_object_weak_ref(G_OBJECT(gtk_window), OnWindowIdMapObjectDestroyed, nullptr);
  }
}

static WindowId GetOrCreateWindowId(GtkWindow* gtk_window) {
  if (!gtk_window || !GTK_IS_WINDOW(gtk_window)) {
    return IdAllocator::kInvalidId;
  }
  gpointer data = g_object_get_data(G_OBJECT(gtk_window), kWindowIdKey);
  if (data) {
    WindowId id = static_cast<WindowId>(reinterpret_cast<uintptr_t>(data));
    TrackWindowIdMapEntry(gtk_window, id);
    return id;
  }
  {
    std::lock_guard<std::mutex> lock(g_map_mutex);
    auto it = g_window_id_map.find(gtk_window);
    if (it != g_window_id_map.end()) {
      return it->second;
    }
  }
  WindowId new_id = IdAllocator::Allocate<Window>();
  if (new_id != IdAllocator::kInvalidId) {
    g_object_set_data(G_OBJECT(gtk_window), kWindowIdKey,
                      reinterpret_cast<gpointer>(static_cast<uintptr_t>(new_id)));
    TrackWindowIdMapEntry(gtk_window, new_id);
  }
  return new_id;
}

static GtkWindow* FindGtkWindowById(WindowId id) {
  std::lock_guard<std::mutex> lock(g_map_mutex);
  for (const auto& pair : g_window_id_map) {
    if (pair.second == id) {
      return pair.first;
    }
  }
  return nullptr;
}

struct TrackedWindow {
  WindowId id = IdAllocator::kInvalidId;
  bool active = false;
  bool maximized = false;
  bool fullscreened = false;
  bool minimized = false;
  bool shown = false;
  int width = 0;
  int height = 0;
  int scale = 1;
  guint resize_idle_id = 0;
  GdkSurface* surface = nullptr;
  std::vector<gulong> window_handlers;
  std::vector<gulong> surface_handlers;
};

static std::map<GtkWindow*, TrackedWindow> g_tracked_windows;
static gulong g_show_hook_id = 0;
static gulong g_hide_hook_id = 0;
static gulong g_toplevels_changed_id = 0;
static bool g_swizzle_installed = false;

using WindowSignalFn = void (*)(void* impl, WindowId id, const char* event_type);
static WindowSignalFn g_window_signal_fn = nullptr;
static void* g_window_signal_context = nullptr;

using WindowFocusChangedFn = void (*)(void* impl, WindowId id, bool focused);
static WindowFocusChangedFn g_focus_changed_fn = nullptr;
static void* g_focus_changed_context = nullptr;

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

static void OnGtk4WindowScaleChanged(GtkWidget* widget, GParamSpec*, gpointer) {
  auto* win = GTK_WINDOW(widget);
  auto it = g_tracked_windows.find(win);
  if (it == g_tracked_windows.end()) return;
  const int scale = gtk_widget_get_scale_factor(widget);
  if (scale == it->second.scale) return;
  it->second.scale = scale;
  if (g_window_signal_fn && g_window_signal_context) {
    g_window_signal_fn(g_window_signal_context, it->second.id, "scale_factor_changed");
  }
}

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
    info.minimized = (gdk_toplevel_get_state(GDK_TOPLEVEL(surface)) & GDK_TOPLEVEL_STATE_MINIMIZED) != 0;
    info.surface_handlers.push_back(
        g_signal_connect(surface, "notify::state", G_CALLBACK(OnGtk4SurfaceStateChanged), win));
  }
  info.surface_handlers.push_back(
      g_signal_connect(surface, "notify::width", G_CALLBACK(OnGtk4SurfaceSizeChanged), win));
  info.surface_handlers.push_back(
      g_signal_connect(surface, "notify::height", G_CALLBACK(OnGtk4SurfaceSizeChanged), win));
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
  info.scale = gtk_widget_get_scale_factor(GTK_WIDGET(win));
  GetGtk4WindowSize(win, info.width, info.height);
  info.shown = seed_existing && gtk_widget_get_mapped(GTK_WIDGET(win)) != FALSE;
  info.window_handlers.push_back(
      g_signal_connect(win, "notify::is-active", G_CALLBACK(OnGtk4WindowActiveChanged), nullptr));
  info.window_handlers.push_back(
      g_signal_connect(win, "notify::maximized", G_CALLBACK(OnGtk4WindowMaximizedChanged), nullptr));
  info.window_handlers.push_back(
      g_signal_connect(win, "notify::fullscreened", G_CALLBACK(OnGtk4WindowFullscreenedChanged), nullptr));
  info.window_handlers.push_back(
      g_signal_connect(win, "notify::scale-factor", G_CALLBACK(OnGtk4WindowScaleChanged), nullptr));
  info.window_handlers.push_back(
      g_signal_connect(win, "notify::default-width", G_CALLBACK(OnGtk4WindowSizeChanged), nullptr));
  info.window_handlers.push_back(
      g_signal_connect(win, "notify::default-height", G_CALLBACK(OnGtk4WindowSizeChanged), nullptr));
  info.window_handlers.push_back(
      g_signal_connect(win, "map", G_CALLBACK(OnGtk4WindowMap), nullptr));
  if (gtk_widget_get_realized(GTK_WIDGET(win))) {
    AttachSurfaceHandlers(win, info);
  }
  g_tracked_windows.emplace(win, std::move(info));
  g_object_weak_ref(G_OBJECT(win), OnTrackedWindowDestroyed, nullptr);
}

static void OnToplevelsChanged(GListModel* model, guint position, guint /*removed*/, guint added,
                               gpointer) {
  for (guint i = 0; i < added; ++i) {
    GtkWindow* win = GTK_WINDOW(g_list_model_get_item(model, position + i));
    if (win) {
      TrackGtk4Window(win, false);
      g_object_unref(win);
    }
  }
}

static gboolean on_show_emission_hook(GSignalInvocationHint*, guint, const GValue* param_values,
                                      gpointer) {
  GtkWidget* widget = GTK_WIDGET(g_value_get_object(&param_values[0]));
  if (widget && GTK_IS_WINDOW(widget)) {
    WindowId id = GetOrCreateWindowId(GTK_WINDOW(widget));
    if (id != IdAllocator::kInvalidId) {
      WindowManager::GetInstance().HandleWillShow(id);
    }
  }
  return TRUE;
}

static gboolean on_hide_emission_hook(GSignalInvocationHint*, guint, const GValue* param_values,
                                      gpointer) {
  GtkWidget* widget = GTK_WIDGET(g_value_get_object(&param_values[0]));
  if (widget && GTK_IS_WINDOW(widget)) {
    WindowId id = GetOrCreateWindowId(GTK_WINDOW(widget));
    if (id != IdAllocator::kInvalidId) {
      WindowManager::GetInstance().HandleWillHide(id);
    }
  }
  return TRUE;
}

static void InstallGlobalSwizzling() {
  if (g_swizzle_installed) return;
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

static void RemoveShowHideHooks() {
  guint show_id = g_signal_lookup("show", GTK_TYPE_WIDGET);
  guint hide_id = g_signal_lookup("hide", GTK_TYPE_WIDGET);
  if (g_show_hook_id && show_id) g_signal_remove_emission_hook(show_id, g_show_hook_id);
  if (g_hide_hook_id && hide_id) g_signal_remove_emission_hook(hide_id, g_hide_hook_id);
  g_show_hook_id = 0;
  g_hide_hook_id = 0;
  g_swizzle_installed = false;
}

class WindowManager::Impl {
 public:
  Impl(WindowManager* manager) : manager_(manager) {}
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

    if (gdk_display_get_default()) {
      GListModel* toplevels = gtk_window_get_toplevels();
      if (toplevels) {
        if (!g_toplevels_changed_id) {
          g_toplevels_changed_id =
              g_signal_connect(toplevels, "items-changed", G_CALLBACK(OnToplevelsChanged), nullptr);
        }
        const guint n = g_list_model_get_n_items(toplevels);
        for (guint i = 0; i < n; ++i) {
          GtkWindow* win = GTK_WINDOW(g_list_model_get_item(toplevels, i));
          if (win) {
            TrackGtk4Window(win, true);
            g_object_unref(win);
          }
        }
      }
    }
  }

  void StopEventListening() {
    if (!will_show_hook_ && !will_hide_hook_) {
      RemoveShowHideHooks();
    }
    if (g_toplevels_changed_id) {
      if (GListModel* toplevels = gtk_window_get_toplevels()) {
        g_signal_handler_disconnect(toplevels, g_toplevels_changed_id);
      }
      g_toplevels_changed_id = 0;
    }
    g_focus_changed_fn = nullptr;
    g_focus_changed_context = nullptr;
    g_window_signal_fn = nullptr;
    g_window_signal_context = nullptr;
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
  }

  void OnWindowSignal(WindowId window_id, const std::string& event_type) {
    if (event_type == "created") {
      WindowCreatedEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else if (event_type == "closed") {
      WindowClosedEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else if (event_type == "minimized") {
      WindowMinimizedEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else if (event_type == "maximized") {
      WindowMaximizedEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else if (event_type == "restored") {
      WindowRestoredEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else if (event_type == "entered_full_screen") {
      WindowEnteredFullScreenEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else if (event_type == "exited_full_screen") {
      WindowExitedFullScreenEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else if (event_type == "moved" || event_type == "resized") {
      auto window = manager_->Get(window_id);
      if (!window) return;
      if (event_type == "moved") {
        WindowMovedEvent event(window_id, window->GetPosition());
        manager_->DispatchWindowEvent(event);
      } else {
        WindowResizedEvent event(window_id, window->GetSize());
        manager_->DispatchWindowEvent(event);
      }
    } else if (event_type == "scale_factor_changed") {
      GtkWindow* win = FindGtkWindowById(window_id);
      const int raw_scale = win ? gtk_widget_get_scale_factor(GTK_WIDGET(win)) : 1;
      WindowScaleFactorChangedEvent event(window_id,
                                          raw_scale > 0 ? static_cast<double>(raw_scale) : 1.0);
      manager_->DispatchWindowEvent(event);
    }
  }

  void OnWindowFocusChanged(WindowId window_id, bool focused) {
    if (focused) {
      WindowFocusedEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else {
      WindowBlurredEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    }
  }

 private:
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
  auto cached = WindowRegistry::GetInstance().Get(id);
  if (cached) {
    return cached;
  }
  if (!gdk_display_get_default()) {
    return nullptr;
  }
  GListModel* toplevels = gtk_window_get_toplevels();
  if (!toplevels) {
    return nullptr;
  }
  const guint n = g_list_model_get_n_items(toplevels);
  for (guint i = 0; i < n; ++i) {
    GtkWindow* win = GTK_WINDOW(g_list_model_get_item(toplevels, i));
    if (!win) continue;
    if (GetOrCreateWindowId(win) == id) {
      auto window = std::make_shared<Window>(static_cast<void*>(win));
      WindowRegistry::GetInstance().Add(id, window);
      g_object_unref(win);
      return window;
    }
    g_object_unref(win);
  }
  return nullptr;
}

std::vector<std::shared_ptr<Window>> WindowManager::GetAll() {
  if (!gdk_display_get_default()) {
    return {};
  }
  GListModel* toplevels = gtk_window_get_toplevels();
  if (toplevels) {
    const guint n = g_list_model_get_n_items(toplevels);
    for (guint i = 0; i < n; ++i) {
      GtkWindow* win = GTK_WINDOW(g_list_model_get_item(toplevels, i));
      if (!win) continue;
      WindowId window_id = GetOrCreateWindowId(win);
      if (!WindowRegistry::GetInstance().Get(window_id)) {
        auto window = std::make_shared<Window>(static_cast<void*>(win));
        WindowRegistry::GetInstance().Add(window_id, window);
      }
      g_object_unref(win);
    }
  }
  return WindowRegistry::GetInstance().GetAll();
}

std::shared_ptr<Window> WindowManager::GetWindowAtPoint(Point point, WindowId excluded_window_id) {
  if (!gdk_display_get_default()) {
    return nullptr;
  }
  GtkWindow* excluded = excluded_window_id != 0 ? FindGtkWindowById(excluded_window_id) : nullptr;
  GListModel* toplevels = gtk_window_get_toplevels();
  if (!toplevels) {
    return nullptr;
  }
  GtkWindow* found = nullptr;
  const guint n = g_list_model_get_n_items(toplevels);
  for (guint i = 0; i < n; ++i) {
    GtkWindow* win = GTK_WINDOW(g_list_model_get_item(toplevels, i));
    if (!win) continue;
    if (win != excluded && gtk_widget_get_visible(GTK_WIDGET(win))) {
      auto wrapped = Get(GetOrCreateWindowId(win));
      if (wrapped) {
        Rectangle bounds = wrapped->GetBounds();
        if (point.x >= bounds.x && point.y >= bounds.y && point.x < bounds.x + bounds.width &&
            point.y < bounds.y + bounds.height) {
          if (!found || gtk_window_is_active(win)) {
            found = win;
          }
        }
      }
    }
    g_object_unref(win);
  }
  return found ? Get(GetOrCreateWindowId(found)) : nullptr;
}

std::shared_ptr<Window> WindowManager::GetCurrent() {
  if (!gdk_display_get_default()) {
    return nullptr;
  }
  GListModel* toplevels = gtk_window_get_toplevels();
  if (!toplevels) {
    return nullptr;
  }
  GtkWindow* first_visible = nullptr;
  GtkWindow* first_hidden = nullptr;
  const guint n = g_list_model_get_n_items(toplevels);
  for (guint i = 0; i < n; ++i) {
    GtkWindow* win = GTK_WINDOW(g_list_model_get_item(toplevels, i));
    if (!win) continue;
    if (!gtk_widget_get_visible(GTK_WIDGET(win))) {
      if (!first_hidden) first_hidden = win;
      g_object_unref(win);
      continue;
    }
    if (gtk_window_is_active(win)) {
      WindowId id = GetOrCreateWindowId(win);
      g_object_unref(win);
      return Get(id);
    }
    if (!first_visible) first_visible = win;
    g_object_unref(win);
  }
  GtkWindow* fallback = first_visible ? first_visible : first_hidden;
  return fallback ? Get(GetOrCreateWindowId(fallback)) : nullptr;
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
  GtkWindow* win = FindGtkWindowById(id);
  if (!win) return false;
  gtk_widget_set_visible(GTK_WIDGET(win), TRUE);
  return true;
}

bool WindowManager::CallOriginalHide(WindowId id) {
  GtkWindow* win = FindGtkWindowById(id);
  if (!win) return false;
  gtk_widget_set_visible(GTK_WIDGET(win), FALSE);
  return true;
}

void WindowManager::StartEventListening() { pimpl_->StartEventListening(); }
void WindowManager::StopEventListening() { pimpl_->StopEventListening(); }

void WindowManager::DispatchWindowEvent(const WindowEvent& event) {
  detail::EmitObservedWindowEvent(event);
  Emit(event);
}

#else

static const char* kObservedIconifiedKey = "NativeAPIObservedIconified";

// Shared static variables for window ID mapping
static std::unordered_map<GdkWindow*, WindowId> g_window_id_map;
static std::mutex g_map_mutex;

// Track widgets that have been hooked to avoid duplicate connections
static std::set<GtkWidget*> g_hooked_widgets;
static std::mutex g_hook_mutex;

// Flag to indicate if global swizzling has been installed
static bool g_swizzle_installed = false;

// Emission hook ids, so every global hook can be removed again
static gulong g_show_hook_id = 0;
static gulong g_hide_hook_id = 0;
static gulong g_focus_in_hook_id = 0;
static gulong g_focus_out_hook_id = 0;

// The emission hooks are free functions and cannot name the private
// WindowManager::Impl, so they dispatch through this trampoline, installed by
// Impl::StartEventListening().
using WindowFocusChangedFn = void (*)(void* impl, WindowId id, bool focused);
static WindowFocusChangedFn g_focus_changed_fn = nullptr;
static void* g_focus_changed_context = nullptr;

static void OnGdkWindowIdMapDestroyed(gpointer, GObject* where_the_object_was) {
  auto* gdk_window = reinterpret_cast<GdkWindow*>(where_the_object_was);
  std::lock_guard<std::mutex> lock(g_map_mutex);
  g_window_id_map.erase(gdk_window);
}

static void TrackGdkWindowIdMapEntry(GdkWindow* gdk_window, WindowId id) {
  static const char* kMapWeakRefKey = "NativeAPIMapWeakRef";
  {
    std::lock_guard<std::mutex> lock(g_map_mutex);
    g_window_id_map[gdk_window] = id;
  }
  if (!g_object_get_data(G_OBJECT(gdk_window), kMapWeakRefKey)) {
    g_object_set_data(G_OBJECT(gdk_window), kMapWeakRefKey, GINT_TO_POINTER(1));
    g_object_weak_ref(G_OBJECT(gdk_window), OnGdkWindowIdMapDestroyed, nullptr);
  }
}

// Helper function to manage mapping between GdkWindow pointers and WindowIds
static WindowId GetOrCreateWindowId(GdkWindow* gdk_window) {
  if (!gdk_window) {
    return IdAllocator::kInvalidId;
  }

  // The owning widget's ID first (see Window(void*)), then the GdkWindow's; an ID
  // found or allocated here goes on both, or a Window wrapper made later would
  // not match the widget its close gate and events are keyed on.
  gpointer owner = nullptr;
  gdk_window_get_user_data(gdk_window, &owner);
  GObject* widget = owner && GTK_IS_WIDGET(owner) ? G_OBJECT(owner) : nullptr;
  gpointer data = widget ? g_object_get_data(widget, kWindowIdKey) : nullptr;
  if (!data) data = g_object_get_data(G_OBJECT(gdk_window), kWindowIdKey);
  if (data) {
    g_object_set_data(G_OBJECT(gdk_window), kWindowIdKey, data);
    if (widget) g_object_set_data(widget, kWindowIdKey, data);
    WindowId id = static_cast<WindowId>(reinterpret_cast<uintptr_t>(data));
    // Cache it in the map for faster lookup next time
    TrackGdkWindowIdMapEntry(gdk_window, id);
    return id;
  }

  // Fallback to cached map
  {
    std::lock_guard<std::mutex> lock(g_map_mutex);
    auto it = g_window_id_map.find(gdk_window);
    if (it != g_window_id_map.end()) {
      return it->second;
    }
  }

  // Allocate new ID and attach to the GObject for consistency
  WindowId new_id = IdAllocator::Allocate<Window>();
  if (new_id != IdAllocator::kInvalidId) {
    g_object_set_data(G_OBJECT(gdk_window), kWindowIdKey,
                      reinterpret_cast<gpointer>(static_cast<uintptr_t>(new_id)));
    if (widget)
      g_object_set_data(widget, kWindowIdKey,
                        reinterpret_cast<gpointer>(static_cast<uintptr_t>(new_id)));
    TrackGdkWindowIdMapEntry(gdk_window, new_id);
  }
  return new_id;
}

// Helper function to find GdkWindow by WindowId
static GdkWindow* FindGdkWindowById(WindowId id) {
  std::lock_guard<std::mutex> lock(g_map_mutex);
  for (const auto& pair : g_window_id_map) {
    if (pair.second == id) {
      return pair.first;
    }
  }
  return nullptr;
}

// Forward declarations for swizzling functions
static void InstallShowHideHooks(GtkWidget* widget);
static void InstallGlobalSwizzling();

// GDK delivers focus-in/focus-out to the toplevel GdkWindow, so a GtkWindow
// receives these signals exactly when the window manager gives or takes
// keyboard focus. GTK also emits them for child widgets when the focus moves
// inside a window, hence the toplevel filter.
static gboolean HandleFocusEmission(const GValue* param_values, bool focused) {
  GtkWidget* widget = GTK_WIDGET(g_value_get_object(&param_values[0]));
  if (!widget || !GTK_IS_WINDOW(widget) || !gtk_widget_is_toplevel(widget)) {
    return TRUE;  // Continue emission
  }

  GdkWindow* gdk_window = gtk_widget_get_window(widget);
  if (!gdk_window || !g_focus_changed_fn || !g_focus_changed_context) {
    return TRUE;
  }

  WindowId id = GetOrCreateWindowId(gdk_window);
  if (id != IdAllocator::kInvalidId) {
    g_focus_changed_fn(g_focus_changed_context, id, focused);
  }
  return TRUE;  // Continue emission
}

static gboolean on_focus_in_emission_hook(GSignalInvocationHint* ihint,
                                          guint n_param_values,
                                          const GValue* param_values,
                                          gpointer data) {
  (void)ihint;
  (void)n_param_values;
  (void)data;
  return HandleFocusEmission(param_values, true);
}

static gboolean on_focus_out_emission_hook(GSignalInvocationHint* ihint,
                                           guint n_param_values,
                                           const GValue* param_values,
                                           gpointer data) {
  (void)ihint;
  (void)n_param_values;
  (void)data;
  return HandleFocusEmission(param_values, false);
}

static void InstallFocusHooks() {
  guint focus_in_signal_id = g_signal_lookup("focus-in-event", GTK_TYPE_WIDGET);
  guint focus_out_signal_id = g_signal_lookup("focus-out-event", GTK_TYPE_WIDGET);

  if (focus_in_signal_id != 0 && g_focus_in_hook_id == 0) {
    g_focus_in_hook_id = g_signal_add_emission_hook(focus_in_signal_id, 0,
                                                    on_focus_in_emission_hook, nullptr, nullptr);
  }
  if (focus_out_signal_id != 0 && g_focus_out_hook_id == 0) {
    g_focus_out_hook_id = g_signal_add_emission_hook(focus_out_signal_id, 0,
                                                     on_focus_out_emission_hook, nullptr, nullptr);
  }
}

static void RemoveFocusHooks() {
  guint focus_in_signal_id = g_signal_lookup("focus-in-event", GTK_TYPE_WIDGET);
  guint focus_out_signal_id = g_signal_lookup("focus-out-event", GTK_TYPE_WIDGET);

  if (g_focus_in_hook_id != 0 && focus_in_signal_id != 0) {
    g_signal_remove_emission_hook(focus_in_signal_id, g_focus_in_hook_id);
  }
  if (g_focus_out_hook_id != 0 && focus_out_signal_id != 0) {
    g_signal_remove_emission_hook(focus_out_signal_id, g_focus_out_hook_id);
  }
  g_focus_in_hook_id = 0;
  g_focus_out_hook_id = 0;
}

// Signal emission hook for show signal
static gboolean on_show_emission_hook(GSignalInvocationHint* ihint,
                                      guint n_param_values,
                                      const GValue* param_values,
                                      gpointer data) {
  (void)ihint;
  (void)n_param_values;
  (void)data;

  GtkWidget* widget = GTK_WIDGET(g_value_get_object(&param_values[0]));
  if (widget && GTK_IS_WINDOW(widget)) {
    GdkWindow* gdk_window = gtk_widget_get_window(widget);
    if (gdk_window) {
      WindowId id = GetOrCreateWindowId(gdk_window);
      WindowManager::GetInstance().HandleWillShow(id);
    }
  }

  return TRUE;  // Continue emission
}

// Signal emission hook for hide signal
static gboolean on_hide_emission_hook(GSignalInvocationHint* ihint,
                                      guint n_param_values,
                                      const GValue* param_values,
                                      gpointer data) {
  (void)ihint;
  (void)n_param_values;
  (void)data;

  GtkWidget* widget = GTK_WIDGET(g_value_get_object(&param_values[0]));
  if (widget && GTK_IS_WINDOW(widget)) {
    GdkWindow* gdk_window = gtk_widget_get_window(widget);
    if (gdk_window) {
      WindowId id = GetOrCreateWindowId(gdk_window);
      WindowManager::GetInstance().HandleWillHide(id);
    }
  }

  return TRUE;  // Continue emission
}

// GTK signal callbacks to invoke hooks (used as fallback)
static gboolean OnGtkMapEvent(GtkWidget* widget, GdkEvent* event, gpointer user_data) {
  (void)event;
  (void)user_data;

  if (GTK_IS_WINDOW(widget)) {
    auto& manager = WindowManager::GetInstance();
    GdkWindow* gdk_window = gtk_widget_get_window(widget);
    if (gdk_window) {
      WindowId id = GetOrCreateWindowId(gdk_window);
      manager.HandleWillShow(id);
    }
  }
  // Return FALSE to propagate event further
  return FALSE;
}

static gboolean OnGtkUnmapEvent(GtkWidget* widget, GdkEvent* event, gpointer user_data) {
  (void)event;
  (void)user_data;

  if (GTK_IS_WINDOW(widget)) {
    auto& manager = WindowManager::GetInstance();
    GdkWindow* gdk_window = gtk_widget_get_window(widget);
    if (gdk_window) {
      WindowId id = GetOrCreateWindowId(gdk_window);
      manager.HandleWillHide(id);
    }
  }
  // Return FALSE to propagate event further
  return FALSE;
}

// Remove dead widgets immediately: GTK may reuse their addresses for a new window.
static void OnHookedWidgetDestroyed(gpointer, GObject* object) {
  std::lock_guard<std::mutex> lock(g_hook_mutex);
  g_hooked_widgets.erase(reinterpret_cast<GtkWidget*>(object));
}

// Install hooks for a specific widget
static void InstallShowHideHooks(GtkWidget* widget) {
  if (!widget || !GTK_IS_WINDOW(widget)) {
    return;
  }

  std::lock_guard<std::mutex> lock(g_hook_mutex);

  // Check if already hooked
  if (g_hooked_widgets.find(widget) != g_hooked_widgets.end()) {
    return;
  }

  // Connect map/unmap events as fallback
  g_signal_connect(G_OBJECT(widget), "map-event", G_CALLBACK(OnGtkMapEvent), nullptr);
  g_signal_connect(G_OBJECT(widget), "unmap-event", G_CALLBACK(OnGtkUnmapEvent), nullptr);

  g_hooked_widgets.insert(widget);
  g_object_weak_ref(G_OBJECT(widget), OnHookedWidgetDestroyed, nullptr);
}

// Install global swizzling using signal emission hooks
static void InstallGlobalSwizzling() {
  if (g_swizzle_installed) {
    return;
  }

  // Get the show and hide signal IDs for GtkWidget
  guint show_signal_id = g_signal_lookup("show", GTK_TYPE_WIDGET);
  guint hide_signal_id = g_signal_lookup("hide", GTK_TYPE_WIDGET);

  if (show_signal_id != 0) {
    // Add emission hook for show signal
    g_show_hook_id =
        g_signal_add_emission_hook(show_signal_id, 0, on_show_emission_hook, nullptr, nullptr);
  }

  if (hide_signal_id != 0) {
    // Add emission hook for hide signal
    g_hide_hook_id =
        g_signal_add_emission_hook(hide_signal_id, 0, on_hide_emission_hook, nullptr, nullptr);
  }

  g_swizzle_installed = true;
}

static void RemoveShowHideHooks() {
  const guint show_signal_id = g_signal_lookup("show", GTK_TYPE_WIDGET);
  const guint hide_signal_id = g_signal_lookup("hide", GTK_TYPE_WIDGET);
  if (g_show_hook_id && show_signal_id)
    g_signal_remove_emission_hook(show_signal_id, g_show_hook_id);
  if (g_hide_hook_id && hide_signal_id)
    g_signal_remove_emission_hook(hide_signal_id, g_hide_hook_id);
  g_show_hook_id = 0;
  g_hide_hook_id = 0;
  g_swizzle_installed = false;

  std::lock_guard<std::mutex> lock(g_hook_mutex);
  for (auto* widget : g_hooked_widgets) {
    g_signal_handlers_disconnect_by_func(G_OBJECT(widget),
                                         reinterpret_cast<gpointer>(OnGtkMapEvent), nullptr);
    g_signal_handlers_disconnect_by_func(G_OBJECT(widget),
                                         reinterpret_cast<gpointer>(OnGtkUnmapEvent), nullptr);
    g_object_weak_unref(G_OBJECT(widget), OnHookedWidgetDestroyed, nullptr);
  }
  g_hooked_widgets.clear();
}

// Show-state and geometry tracking for WindowMinimizedEvent, WindowMaximizedEvent,
// WindowRestoredEvent, the full-screen pair, WindowMovedEvent and WindowResizedEvent. The windows are
// usually created by someone else (Flutter's runner, the host application), so
// the two toplevel signals are watched with emission hooks, like the focus pair.
static gulong g_window_state_hook_id = 0;
static gulong g_configure_hook_id = 0;
static gulong g_map_hook_id = 0;

using WindowSignalFn = void (*)(void* impl, WindowId id, const char* event_type);
static WindowSignalFn g_window_signal_fn = nullptr;
static void* g_window_signal_context = nullptr;

// Last content rectangle seen per toplevel. configure-event reports moves and
// resizes alike (and repeats itself), so this tells the two apart.
static std::map<GtkWidget*, GdkRectangle> g_window_geometry;
static std::map<GtkWidget*, int> g_window_scale_factors;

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

static void OnToplevelScaleFactorChanged(GtkWidget* widget, GParamSpec*, gpointer);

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

static void OnTrackedWidgetDestroyed(gpointer data, GObject* where_the_object_was) {
  (void)data;
  g_window_geometry.erase(reinterpret_cast<GtkWidget*>(where_the_object_was));
}

// Returns the id of the toplevel a window signal was emitted for, or kInvalidId
// for anything that is not a realized toplevel GtkWindow.
static WindowId ToplevelIdFromEmission(const GValue* param_values, GtkWidget** widget_out) {
  GtkWidget* widget = GTK_WIDGET(g_value_get_object(&param_values[0]));
  if (!widget || !GTK_IS_WINDOW(widget) || !gtk_widget_is_toplevel(widget) ||
      gtk_window_get_window_type(GTK_WINDOW(widget)) != GTK_WINDOW_TOPLEVEL) {
    return IdAllocator::kInvalidId;  // menus and tooltips are GTK_WINDOW_POPUP
  }
  GdkWindow* gdk_window = gtk_widget_get_window(widget);
  if (!gdk_window || !g_window_signal_fn || !g_window_signal_context) {
    return IdAllocator::kInvalidId;
  }
  *widget_out = widget;
  return GetOrCreateWindowId(gdk_window);
}

static gboolean on_window_state_emission_hook(GSignalInvocationHint* ihint,
                                              guint n_param_values,
                                              const GValue* param_values,
                                              gpointer data) {
  (void)ihint;
  (void)data;
  if (n_param_values < 2) {
    return TRUE;
  }
  GtkWidget* widget = nullptr;
  WindowId id = ToplevelIdFromEmission(param_values, &widget);
  GdkEvent* event = static_cast<GdkEvent*>(g_value_get_boxed(&param_values[1]));
  if (id == IdAllocator::kInvalidId || !event || event->type != GDK_WINDOW_STATE) {
    return TRUE;
  }

  const GdkWindowState changed = event->window_state.changed_mask;
  const GdkWindowState state = event->window_state.new_window_state;
  if (changed & GDK_WINDOW_STATE_ICONIFIED) {
    // GTK can queue a local deiconify followed by stale WM state during a
    // hide/show cycle. Reconcile after queued events rather than publishing
    // these intermediate states as a fake restore/minimize pair.
    if (!g_object_get_data(G_OBJECT(widget), "NativeAPIIconifyReconcile")) {
      const guint source = g_idle_add_full(
          G_PRIORITY_DEFAULT_IDLE,
          +[](gpointer data) -> gboolean {
            auto* widget = GTK_WIDGET(data);
            g_object_set_data(G_OBJECT(widget), "NativeAPIIconifyReconcile", nullptr);
            auto* surface = gtk_widget_get_window(widget);
            if (!surface || !g_window_signal_fn || !g_window_signal_context)
              return G_SOURCE_REMOVE;
            const auto state = gdk_window_get_state(surface);
            if (state & GDK_WINDOW_STATE_WITHDRAWN)
              return G_SOURCE_REMOVE;
            const bool previous =
                GPOINTER_TO_INT(g_object_get_data(G_OBJECT(widget), kObservedIconifiedKey)) == 2;
            const bool minimized = (state & GDK_WINDOW_STATE_ICONIFIED) != 0;
            g_object_set_data(G_OBJECT(widget), kObservedIconifiedKey,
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
  // Minimizing a maximized window keeps the maximized bit, so it only changes
  // when the user really maximizes or unmaximizes.
  if (changed & GDK_WINDOW_STATE_MAXIMIZED) {
    g_window_signal_fn(g_window_signal_context, id,
                       (state & GDK_WINDOW_STATE_MAXIMIZED) ? "maximized" : "restored");
  }
  if (changed & GDK_WINDOW_STATE_FULLSCREEN) {
    g_window_signal_fn(g_window_signal_context, id,
                       (state & GDK_WINDOW_STATE_FULLSCREEN) ? "entered_full_screen"
                                                             : "exited_full_screen");
  }
  return TRUE;  // Continue emission
}

static gboolean on_configure_emission_hook(GSignalInvocationHint* ihint,
                                           guint n_param_values,
                                           const GValue* param_values,
                                           gpointer data) {
  (void)ihint;
  (void)data;
  if (n_param_values < 2) {
    return TRUE;
  }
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
    // First sight: nothing to compare with yet
    g_window_geometry[widget] = current;
    TrackToplevelScaleFactor(widget);
    g_object_weak_ref(G_OBJECT(widget), OnTrackedWidgetDestroyed, nullptr);
    return TRUE;
  }

  const GdkRectangle previous = it->second;
  it->second = current;
  // Wayland never tells a client where its window is: x and y stay 0 there and
  // no WindowMovedEvent is ever emitted.
  if (current.x != previous.x || current.y != previous.y) {
    g_window_signal_fn(g_window_signal_context, id, "moved");
  }
  if (current.width != previous.width || current.height != previous.height) {
    g_window_signal_fn(g_window_signal_context, id, "resized");
  }
  return TRUE;  // Continue emission
}

// Toplevels seen on screen, which is what WindowCreatedEvent and
// WindowClosedEvent are about. The ID is kept because the GdkWindow it hangs on
// is gone by the time the widget is disposed of.
static std::map<GtkWidget*, WindowId> g_shown_windows;

static void OnShownWidgetDestroyed(gpointer data, GObject* where_the_object_was) {
  (void)data;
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

// map-event rather than "show": the toplevel is realized by then, so it has the
// GdkWindow its ID hangs on.
static gboolean on_map_emission_hook(GSignalInvocationHint* ihint,
                                     guint n_param_values,
                                     const GValue* param_values,
                                     gpointer data) {
  (void)ihint;
  (void)data;
  if (n_param_values < 1) {
    return TRUE;
  }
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
  return TRUE;  // Continue emission
}

static void InstallWindowSignalHooks() {
  guint map_signal_id = g_signal_lookup("map-event", GTK_TYPE_WIDGET);
  if (map_signal_id != 0 && g_map_hook_id == 0) {
    g_map_hook_id =
        g_signal_add_emission_hook(map_signal_id, 0, on_map_emission_hook, nullptr, nullptr);
  }

  guint window_state_signal_id = g_signal_lookup("window-state-event", GTK_TYPE_WIDGET);
  guint configure_signal_id = g_signal_lookup("configure-event", GTK_TYPE_WIDGET);

  if (window_state_signal_id != 0 && g_window_state_hook_id == 0) {
    g_window_state_hook_id = g_signal_add_emission_hook(
        window_state_signal_id, 0, on_window_state_emission_hook, nullptr, nullptr);
  }
  if (configure_signal_id != 0 && g_configure_hook_id == 0) {
    g_configure_hook_id = g_signal_add_emission_hook(configure_signal_id, 0,
                                                     on_configure_emission_hook, nullptr, nullptr);
  }
}

static void RemoveWindowSignalHooks() {
  guint map_signal_id = g_signal_lookup("map-event", GTK_TYPE_WIDGET);
  if (g_map_hook_id != 0 && map_signal_id != 0) {
    g_signal_remove_emission_hook(map_signal_id, g_map_hook_id);
  }
  g_map_hook_id = 0;

  guint window_state_signal_id = g_signal_lookup("window-state-event", GTK_TYPE_WIDGET);
  guint configure_signal_id = g_signal_lookup("configure-event", GTK_TYPE_WIDGET);

  if (g_window_state_hook_id != 0 && window_state_signal_id != 0) {
    g_signal_remove_emission_hook(window_state_signal_id, g_window_state_hook_id);
  }
  if (g_configure_hook_id != 0 && configure_signal_id != 0) {
    g_signal_remove_emission_hook(configure_signal_id, g_configure_hook_id);
  }
  g_window_state_hook_id = 0;
  g_configure_hook_id = 0;
}

// Private implementation for Linux
class WindowManager::Impl {
 public:
  Impl(WindowManager* manager) : manager_(manager) {}
  ~Impl() {}

  void StartEventListening() {
    // Install global swizzling for show/hide interception
    InstallGlobalSwizzling();

    // Install the toplevel focus hooks that drive focused/blurred events
    g_focus_changed_context = this;
    g_focus_changed_fn = [](void* impl, WindowId id, bool focused) {
      static_cast<Impl*>(impl)->OnWindowFocusChanged(id, focused);
    };
    InstallFocusHooks();

    // ... and the state/geometry hooks behind the other five window events
    g_window_signal_context = this;
    g_window_signal_fn = [](void* impl, WindowId id, const char* event_type) {
      static_cast<Impl*>(impl)->OnWindowSignal(id, event_type);
    };
    InstallWindowSignalHooks();

    // Monitor all existing windows
    GdkDisplay* display = gdk_display_get_default();
    if (display) {
      GList* toplevels = gtk_window_list_toplevels();
      for (GList* l = toplevels; l != nullptr; l = l->next) {
        GtkWindow* gtk_window = GTK_WINDOW(l->data);
        InstallShowHideHooks(GTK_WIDGET(gtk_window));
        if (auto* surface = gtk_widget_get_window(GTK_WIDGET(gtk_window))) {
          const bool minimized = gdk_window_get_state(surface) & GDK_WINDOW_STATE_ICONIFIED;
          g_object_set_data(G_OBJECT(gtk_window), kObservedIconifiedKey,
                           GINT_TO_POINTER(minimized ? 2 : 1));
        }
        SeedWindowGeometry(GTK_WIDGET(gtk_window));
        SeedShownWindow(GTK_WIDGET(gtk_window));
      }
      g_list_free(toplevels);
    }
  }

  void StopEventListening() {
    // Pre-show/hide hooks are independent of event listeners.
    if (!will_show_hook_ && !will_hide_hook_)
      RemoveShowHideHooks();
    RemoveFocusHooks();
    g_focus_changed_fn = nullptr;
    g_focus_changed_context = nullptr;

    RemoveWindowSignalHooks();
    g_window_signal_fn = nullptr;
    g_window_signal_context = nullptr;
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
  }

  // Windows that exist already have a geometry to compare the first
  // configure-event with; in the units that event uses.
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

  // Windows already on screen were not created under our eyes: they emit no
  // WindowCreatedEvent, only the WindowClosedEvent.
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

  void OnWindowSignal(WindowId window_id, const std::string& event_type) {
    if (event_type == "created") {
      WindowCreatedEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else if (event_type == "closed") {
      WindowClosedEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else if (event_type == "minimized") {
      WindowMinimizedEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else if (event_type == "maximized") {
      WindowMaximizedEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else if (event_type == "restored") {
      WindowRestoredEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else if (event_type == "entered_full_screen") {
      WindowEnteredFullScreenEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else if (event_type == "exited_full_screen") {
      WindowExitedFullScreenEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else if (event_type == "moved" || event_type == "resized") {
      // Report what the getters return (the frame, decorations included), not
      // the content rectangle configure-event talks about.
      auto window = manager_->Get(window_id);
      if (!window) {
        return;
      }
      if (event_type == "moved") {
        WindowMovedEvent event(window_id, window->GetPosition());
        manager_->DispatchWindowEvent(event);
      } else {
        WindowResizedEvent event(window_id, window->GetSize());
        manager_->DispatchWindowEvent(event);
      }
    } else if (event_type == "scale_factor_changed") {
      GdkWindow* gdk_window = FindGdkWindowById(window_id);
      const int raw_scale = gdk_window ? gdk_window_get_scale_factor(gdk_window) : 1;
      WindowScaleFactorChangedEvent event(window_id, raw_scale > 0 ? static_cast<double>(raw_scale) : 1.0);
      manager_->DispatchWindowEvent(event);
    }
  }

  void OnWindowFocusChanged(WindowId window_id, bool focused) {
    if (focused) {
      WindowFocusedEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    } else {
      WindowBlurredEvent event(window_id);
      manager_->DispatchWindowEvent(event);
    }
  }

 private:
  WindowManager* manager_;
  // Optional pre-show/hide hooks
  // Held by shared_ptr so HandleWillShow/Hide can keep a hook alive while it
  // replaces or clears itself, without copying it.
  std::shared_ptr<WindowManager::WindowWillShowHook> will_show_hook_;
  std::shared_ptr<WindowManager::WindowWillHideHook> will_hide_hook_;

  friend class WindowManager;
};

WindowManager::WindowManager() : pimpl_(std::make_unique<Impl>(this)) {
  // Try to initialize GTK if not already initialized
  // In headless environments, this may fail, which is acceptable
  if (!gdk_display_get_default()) {
    // Temporarily redirect stderr to suppress GTK warnings in headless
    // environments. This swaps the file descriptor rather than reopening the
    // stderr stream: freopen() would leave the caller without a usable stderr
    // whenever the process has no controlling terminal to restore from.
    fflush(stderr);
    int saved_stderr = dup(STDERR_FILENO);
    int devnull = open("/dev/null", O_WRONLY | O_CLOEXEC);
    if (devnull != -1) {
      dup2(devnull, STDERR_FILENO);
      close(devnull);
    }

    gtk_init_check(nullptr, nullptr);

    // Restore stderr
    fflush(stderr);
    if (saved_stderr != -1) {
      dup2(saved_stderr, STDERR_FILENO);
      close(saved_stderr);
    }

    // gtk_init_check returns FALSE if initialization failed (e.g., no display)
    // This is acceptable for headless environments
  }
}

WindowManager::~WindowManager() {
  ShutdownEmitter();
  StopEventListening();
  RemoveShowHideHooks();
}

std::shared_ptr<Window> WindowManager::Get(WindowId id) {
  auto cached = WindowRegistry::GetInstance().Get(id);
  if (cached) {
    return cached;
  }

  // Try to find the window by ID in the current display
  GdkDisplay* display = gdk_display_get_default();
  if (!display) {
    return nullptr;
  }

  // Get all toplevel windows
  GList* toplevels = gtk_window_list_toplevels();
  for (GList* l = toplevels; l != nullptr; l = l->next) {
    GtkWindow* gtk_window = GTK_WINDOW(l->data);
    GdkWindow* gdk_window = gtk_widget_get_window(GTK_WIDGET(gtk_window));

    if (gdk_window && GetOrCreateWindowId(gdk_window) == id) {
      auto window = std::make_shared<Window>((void*)gdk_window);
      WindowRegistry::GetInstance().Add(id, window);
      g_list_free(toplevels);
      return window;
    }
  }
  g_list_free(toplevels);
  return nullptr;
}

std::vector<std::shared_ptr<Window>> WindowManager::GetAll() {
  std::vector<std::shared_ptr<Window>> windows;

  GdkDisplay* display = gdk_display_get_default();
  if (!display) {
    return windows;
  }

  // Get all toplevel windows
  GList* toplevels = gtk_window_list_toplevels();
  for (GList* l = toplevels; l != nullptr; l = l->next) {
    GtkWindow* gtk_window = GTK_WINDOW(l->data);
    GdkWindow* gdk_window = gtk_widget_get_window(GTK_WIDGET(gtk_window));

    if (gdk_window) {
      WindowId window_id = GetOrCreateWindowId(gdk_window);
      if (!WindowRegistry::GetInstance().Get(window_id)) {
        auto window = std::make_shared<Window>((void*)gdk_window);
        WindowRegistry::GetInstance().Add(window_id, window);
      }
    }
  }
  g_list_free(toplevels);

  // Return all cached windows
  return WindowRegistry::GetInstance().GetAll();
}

namespace {

bool GdkWindowContainsPoint(GdkWindow* gdk_window, gint x, gint y) {
  GdkRectangle frame;
  gdk_window_get_frame_extents(gdk_window, &frame);
  return x >= frame.x && y >= frame.y && x < frame.x + frame.width && y < frame.y + frame.height;
}

bool GdkWindowIsShown(GdkWindow* gdk_window) {
  GdkWindowState state = gdk_window_get_state(gdk_window);
  return (state & (GDK_WINDOW_STATE_WITHDRAWN | GDK_WINDOW_STATE_ICONIFIED)) == 0;
}

// The GtkWindow that owns a toplevel GdkWindow, or nullptr for another
// application's window (foreign GdkWindows carry no user data).
GtkWindow* OwningGtkWindow(GdkWindow* gdk_window) {
  gpointer user_data = nullptr;
  gdk_window_get_user_data(gdk_window, &user_data);
  return user_data && GTK_IS_WINDOW(user_data) ? GTK_WINDOW(user_data) : nullptr;
}

}  // namespace

std::shared_ptr<Window> WindowManager::GetWindowAtPoint(Point point, WindowId excluded_window_id) {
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

  // X11 publishes the stacking order of every application's windows,
  // bottom-most first.
  GList* stack = gdk_screen_get_window_stack(screen);
  if (stack) {
    for (GList* l = g_list_last(stack); l != nullptr; l = l->prev) {
      GdkWindow* candidate = GDK_WINDOW(l->data);
      if (candidate == excluded || !GdkWindowIsShown(candidate) ||
          !GdkWindowContainsPoint(candidate, x, y)) {
        continue;
      }
      // Only this application's windows are returned; anything else covers
      // the point.
      found = OwningGtkWindow(candidate) ? candidate : nullptr;
      break;
    }
    g_list_free_full(stack, g_object_unref);
  } else {
    // Wayland: no global stacking order. Prefer the focused window, then
    // whichever toplevel comes first.
    GList* toplevels = gtk_window_list_toplevels();
    for (GList* l = toplevels; l != nullptr; l = l->next) {
      GtkWindow* gtk_window = GTK_WINDOW(l->data);
      GdkWindow* candidate = gtk_widget_get_window(GTK_WIDGET(gtk_window));
      if (!candidate || candidate == excluded ||
          gtk_window_get_window_type(gtk_window) != GTK_WINDOW_TOPLEVEL ||
          !gtk_widget_get_visible(GTK_WIDGET(gtk_window)) || !GdkWindowIsShown(candidate) ||
          !GdkWindowContainsPoint(candidate, x, y)) {
        continue;
      }
      if (!found || gtk_window_is_active(gtk_window)) {
        found = candidate;
      }
    }
    g_list_free(toplevels);
  }

  if (!found) {
    return nullptr;
  }
  WindowId window_id = GetOrCreateWindowId(found);
  if (window_id == IdAllocator::kInvalidId) {
    return nullptr;
  }
  return Get(window_id);
}

std::shared_ptr<Window> WindowManager::GetCurrent() {
  GdkDisplay* display = gdk_display_get_default();
  if (!display) {
    return nullptr;
  }

  // The focused window, falling back to the first visible one. Asking the seat's
  // keyboard for the window at its position is not an option: that call is about
  // pointer position and GDK rejects keyboard devices outright, so on every
  // backend it only logs an assertion failure.
  //
  // A window that is realized but not shown yet still counts, after the visible
  // ones: a Flutter runner shows its window on the first frame, which is after the
  // Dart code that asks for the current window in order to set it up has run.
  GdkWindow* first_visible = nullptr;
  GdkWindow* first_hidden = nullptr;
  GList* toplevels = gtk_window_list_toplevels();
  for (GList* l = toplevels; l != nullptr; l = l->next) {
    GtkWindow* gtk_window = GTK_WINDOW(l->data);
    GdkWindow* gdk_window = gtk_widget_get_window(GTK_WIDGET(gtk_window));
    if (!gdk_window) {
      continue;
    }
    if (!gtk_widget_get_visible(GTK_WIDGET(gtk_window))) {
      // Popups (menus, tooltips) are toplevels to GTK too, and are hidden most of
      // the time.
      if (!first_hidden && gtk_window_get_window_type(gtk_window) == GTK_WINDOW_TOPLEVEL) {
        first_hidden = gdk_window;
      }
      continue;
    }
    if (gtk_window_is_active(gtk_window)) {
      WindowId window_id = GetOrCreateWindowId(gdk_window);
      g_list_free(toplevels);
      return Get(window_id);
    }
    if (!first_visible) {
      first_visible = gdk_window;
    }
  }
  g_list_free(toplevels);

  GdkWindow* fallback = first_visible ? first_visible : first_hidden;
  if (fallback) {
    return Get(GetOrCreateWindowId(fallback));
  }

  return nullptr;
}

void WindowManager::SetWillShowHook(std::optional<WindowWillShowHook> hook) {
  pimpl_->will_show_hook_ =
      hook && *hook ? std::make_shared<WindowWillShowHook>(std::move(*hook)) : nullptr;
  if (pimpl_->will_show_hook_) {
    // Ensure global swizzling is installed when hook is set
    InstallGlobalSwizzling();
  }
}

void WindowManager::SetWillHideHook(std::optional<WindowWillHideHook> hook) {
  pimpl_->will_hide_hook_ =
      hook && *hook ? std::make_shared<WindowWillHideHook>(std::move(*hook)) : nullptr;
  if (pimpl_->will_hide_hook_) {
    // Ensure global swizzling is installed when hook is set
    InstallGlobalSwizzling();
  }
}

bool WindowManager::HasWillShowHook() const {
  return pimpl_->will_show_hook_ != nullptr;
}

bool WindowManager::HasWillHideHook() const {
  return pimpl_->will_hide_hook_ != nullptr;
}

void WindowManager::HandleWillShow(WindowId id) {
  // The hook may replace or clear itself. Keep this invocation alive.
  auto hook = pimpl_->will_show_hook_;
  if (hook) {
    (*hook)(id);
  }
}

void WindowManager::HandleWillHide(WindowId id) {
  // The hook may replace or clear itself. Keep this invocation alive.
  auto hook = pimpl_->will_hide_hook_;
  if (hook) {
    (*hook)(id);
  }
}

bool WindowManager::CallOriginalShow(WindowId id) {
  GdkWindow* gdk_window = FindGdkWindowById(id);
  if (!gdk_window) {
    return false;
  }

  // Call the original GDK show function directly
  gdk_window_show(gdk_window);
  return true;
}

bool WindowManager::CallOriginalHide(WindowId id) {
  GdkWindow* gdk_window = FindGdkWindowById(id);
  if (!gdk_window) {
    return false;
  }

  // Call the original GDK hide function directly
  gdk_window_hide(gdk_window);
  return true;
}

void WindowManager::StartEventListening() {
  pimpl_->StartEventListening();
}

void WindowManager::StopEventListening() {
  pimpl_->StopEventListening();
}

void WindowManager::DispatchWindowEvent(const WindowEvent& event) {
  detail::EmitObservedWindowEvent(event);
  Emit(event);
}

#endif

}  // namespace nativeapi
