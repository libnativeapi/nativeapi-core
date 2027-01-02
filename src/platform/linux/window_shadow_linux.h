#pragma once

#include "gtk_compat_linux.h"
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../window_shadow_blur.h"

namespace nativeapi {
static void RefreshShadowInput(GtkWidget* widget);
static void ClearShadowInput(GtkWidget* widget);
}

namespace nativeapi::linux_shadow {
constexpr char kConfig[] = "NativeAPICustomShadow";
constexpr char kState[] = "NativeAPICoreShadow";
constexpr char kReservedGutterStyleClass[] = "nativeapi-shadow-reserved";
constexpr char kGutterStyleClass[] = "nativeapi-shadow-gutter";

inline int ReservedMargin() {
  WindowShadow maximum;
  maximum.SetBlurRadius(64);
  maximum.SetOffset({64, 64});
  return window_shadow::Margin(maximum);
}

#if NATIVEAPI_GTK4
struct State {
  int margin = 0;
  std::shared_ptr<WindowShadow> custom;
  bool enabled = true;
  bool translucent = true;
  bool fitted = false;
  bool gutter = false;
  bool gtk_gutter = true;
  int surface_width = 0;
  int surface_height = 0;
  bool decided = true;
  bool dirty = false;
  WindowShape polygon;
  GtkCssProvider* css_provider = nullptr;
  gulong realize_id = 0;
  ~State() {
    // Window finalization can release this data after GTK has destroyed the CSS node.
    // The style context owns its own provider reference, so only drop ours here.
    g_clear_object(&css_provider);
  }
};

inline State* Get(GtkWidget* widget) {
  return widget ? static_cast<State*>(g_object_get_data(G_OBJECT(widget), kState)) : nullptr;
}
inline int Gutter(GtkWidget*) { return 0; }
inline void NoteRequestedSize(GtkWidget* widget, int width, int height) {
  if (auto* state = Get(widget)) {
    state->surface_width = width;
    state->surface_height = height;
  }
}
inline void ApplyCss(GtkWidget* widget, State* state);
inline void OnWindowShadowRealized(GtkWidget* widget, gpointer data) {
  auto* state = static_cast<State*>(data);
  if (!state) {
    return;
  }
  if (state->realize_id != 0) {
    if (widget && GTK_IS_WIDGET(widget) &&
        g_signal_handler_is_connected(widget, state->realize_id)) {
      g_signal_handler_disconnect(widget, state->realize_id);
    }
    state->realize_id = 0;
  }
  ApplyCss(widget, state);
  if (widget && GTK_IS_WIDGET(widget)) {
    gtk_widget_queue_draw(widget);
  }
}
inline void ApplyCss(GtkWidget* widget, State* state) {
  if (!widget || !state) {
    return;
  }
  if (!state->css_provider) {
    state->css_provider = gtk_css_provider_new();
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    gtk_style_context_add_provider(gtk_widget_get_style_context(widget),
                                   GTK_STYLE_PROVIDER(state->css_provider),
                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    G_GNUC_END_IGNORE_DEPRECATIONS
  }
  bool needs_realize_refresh = false;
  std::string css;
  if (!state->enabled) {
    css =
        "window, window.csd { box-shadow: none; border-radius: 0; outline: none; }";
  } else if (state->custom) {
    const auto& s = *state->custom;
    const auto off = s.GetOffset();
    const int blur_px = static_cast<int>(s.GetBlurRadius());
    const auto c = linux_gtk::AdjustBlurredBoxShadowColor(
        widget, s.GetColor(), static_cast<double>(blur_px), &needs_realize_refresh);
    const double alpha = c.a / 255.0;
    gchar alpha_buf[G_ASCII_DTOSTR_BUF_SIZE];
    g_ascii_formatd(alpha_buf, sizeof(alpha_buf), "%.3f", alpha);
    css = "window { box-shadow: " + std::to_string(static_cast<int>(off.x)) + "px " +
          std::to_string(static_cast<int>(off.y)) + "px " +
          std::to_string(blur_px) + "px rgba(" + std::to_string(c.r) + "," +
          std::to_string(c.g) + "," + std::to_string(c.b) + "," + alpha_buf + "); }";
  } else {
    // Ensure custom-titlebar CSD windows always carry crisp GNOME/Adwaita-style
    // rounded corners, subtle 1px border separation on light backgrounds, and
    // soft drop shadow (flattening automatically when maximized/fullscreen/tiled).
    css =
        "window.csd:not(.maximized):not(.fullscreen):not(.tiled) {"
        "  border-radius: 12px;"
        "  box-shadow: 0 6px 24px rgba(0, 0, 0, 0.16), 0 0 0 1px rgba(0, 0, 0, 0.12);"
        "}"
        "window.csd:backdrop:not(.maximized):not(.fullscreen):not(.tiled) {"
        "  box-shadow: 0 3px 12px rgba(0, 0, 0, 0.10), 0 0 0 1px rgba(0, 0, 0, 0.09);"
        "}"
        "window.csd.maximized, window.csd.fullscreen, window.csd.tiled {"
        "  border-radius: 0;"
        "  box-shadow: none;"
        "}";
  }
  if (needs_realize_refresh) {
    if (state->realize_id == 0) {
      state->realize_id =
          g_signal_connect_after(widget, "realize", G_CALLBACK(OnWindowShadowRealized), state);
    }
  } else if (state->realize_id != 0) {
    if (g_signal_handler_is_connected(widget, state->realize_id)) {
      g_signal_handler_disconnect(widget, state->realize_id);
    }
    state->realize_id = 0;
  }
  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  gtk_css_provider_load_from_data(state->css_provider, css.c_str(), -1);
  G_GNUC_END_IGNORE_DEPRECATIONS
}
inline void Remove(GtkWidget* widget) {
  auto* state = Get(widget);
  if (!state) {
    return;
  }
  if (state->realize_id != 0) {
    if (g_signal_handler_is_connected(widget, state->realize_id)) {
      g_signal_handler_disconnect(widget, state->realize_id);
    }
    state->realize_id = 0;
  }
  ClearShadowInput(widget);
  if (state->css_provider) {
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    gtk_style_context_remove_provider(gtk_widget_get_style_context(widget),
                                      GTK_STYLE_PROVIDER(state->css_provider));
    G_GNUC_END_IGNORE_DEPRECATIONS
  }
  g_object_set_data(G_OBJECT(widget), kState, nullptr);
  gtk_widget_queue_draw(widget);
}
inline State* Ensure(GtkWidget* widget) {
  if (auto* state = Get(widget)) {
    return state;
  }
  if (!widget || !GTK_IS_WINDOW(widget)) {
    return nullptr;
  }
  auto* state = new State;
  if (auto* config = static_cast<WindowShadow*>(g_object_get_data(G_OBJECT(widget), kConfig))) {
    state->custom = std::make_shared<WindowShadow>(*config);
  }
  g_object_set_data_full(G_OBJECT(widget), kState, state,
                         [](gpointer p) { delete static_cast<State*>(p); });
  ApplyCss(widget, state);
  return state;
}
inline void Configure(GtkWidget* widget, std::shared_ptr<WindowShadow> custom) {
  auto* state = Ensure(widget);
  if (!state) {
    return;
  }
  state->custom = std::move(custom);
  ApplyCss(widget, state);
  gtk_widget_queue_draw(widget);
}
inline void SetPolygon(GtkWidget* widget, const std::shared_ptr<WindowShape>& polygon) {
  auto* state = Get(widget);
  if (!state) {
    return;
  }
  state->polygon.Clear();
  if (polygon) {
    for (size_t i = 0; i < polygon->GetPointCount(); ++i) {
      state->polygon.AddPoint(polygon->GetPointAt(i));
    }
  }
  gtk_widget_queue_draw(widget);
}
#else
// GTK rewrites a CSD window's shadow widths during every allocation. Keep its
// decoration margin as the only source of geometry rather than competing with
// that declaration from an allocation handler.
inline bool GtkOwnsGutter(GtkWidget* widget) {
  return gtk_style_context_has_class(gtk_widget_get_style_context(widget), "csd");
}

// States in which the window manager fits the whole surface to the space it gives the
// window - a tiling window manager's tiles, maximized, full screen. The gutter is then
// no shadow, only a band of empty window around the content, so it is taken away
// while the window is in one of them. GTK owns that transition for CSD windows.
// For the non-CSD fallback, Hyprland reports every toplevel as maximized and tiled, floating ones too,
// so that it draws no client-side shadow, and leaves the size to the client: nothing
// is painted in the gutter then, but the gutter stays, because GDK takes no resize
// while those states stand and taking the border away would hand the content the
// whole surface. Its declared window geometry excludes the gutter either way.
constexpr int kFittedStates =
    GDK_WINDOW_STATE_MAXIMIZED | GDK_WINDOW_STATE_FULLSCREEN | GDK_WINDOW_STATE_TILED |
    GDK_WINDOW_STATE_TOP_TILED | GDK_WINDOW_STATE_RIGHT_TILED |
    GDK_WINDOW_STATE_BOTTOM_TILED | GDK_WINDOW_STATE_LEFT_TILED;

struct State {
  GtkWidget* target = nullptr;
  GtkWidget* overlay = nullptr;
  guint original_border = 0;
  int margin = ReservedMargin();
  std::shared_ptr<WindowShadow> custom;
  bool enabled = true;
  // A realized host's visual cannot be replaced without destroying its native
  // surface (and e.g. Flutter's GL resources). RGB hosts retain the requested
  // policy, but cannot reserve or paint a translucent client shadow.
  bool translucent = false;
  // The window manager's states say fitted: nothing is painted in the gutter.
  bool fitted = false;
  // The surface carries the gutter, in the GTK decoration or the fallback border.
  bool gutter = false;
  bool gtk_gutter = false;
  // Only non-CSD windows need a direct GDK declaration. The cache belongs to the
  // native surface, which can be replaced while this GtkWidget survives.
  GdkWindow* declared_window = nullptr;
  int declared_left = -1, declared_right = -1, declared_top = -1, declared_bottom = -1;
  // The surface size last allocated or asked for, to tell a surface the window manager
  // sized for a fitted state from one its states merely relabelled.
  int surface_width = 0, surface_height = 0;
  // Whether to carry a gutter at all is decided once the compositor's states are
  // known (see Decide()); until then neither border nor size is touched.
  bool decided = false;
  gulong decide_on_map = 0;
  guint decide_timeout = 0;
  struct AsyncRenderBridge {
    struct PendingRequest {
      uint64_t generation = 0;
      int width = 0;
      int height = 0;
      int surface_w = 0;
      int surface_h = 0;
      WindowShape polygon;
      WindowShadow options;
    };

    std::mutex mutex;
    uint64_t generation = 0;
    bool alive = true;
    bool worker_running = false;
    bool has_pending = false;
    PendingRequest pending;
    GtkWidget* widget = nullptr;
    State* state = nullptr;
  };
  bool dirty = true;
  int width = 0, height = 0;
  int image_w = 0, image_h = 0;
  int pending_width = -1, pending_height = -1;
  WindowShape polygon;
  cairo_surface_t* image = nullptr;
  std::shared_ptr<AsyncRenderBridge> async_bridge = std::make_shared<AsyncRenderBridge>();
  ~State() {
    if (async_bridge) {
      std::lock_guard<std::mutex> lock(async_bridge->mutex);
      async_bridge->alive = false;
      async_bridge->has_pending = false;
      async_bridge->widget = nullptr;
      async_bridge->state = nullptr;
    }
    if (decide_timeout)
      g_source_remove(decide_timeout);
    if (image)
      cairo_surface_destroy(image);
  }
};

struct AsyncShadowResult {
  std::shared_ptr<State::AsyncRenderBridge> bridge;
  uint64_t generation = 0;
  int content_width = 0;
  int content_height = 0;
  int surface_w = 0;
  int surface_h = 0;
  std::vector<uint32_t> pixels;
};

inline void DestroyAsyncShadowResult(gpointer user_data) {
  delete static_cast<AsyncShadowResult*>(user_data);
}

inline gboolean ApplyAsyncShadowResult(gpointer user_data) {
  auto* res = static_cast<AsyncShadowResult*>(user_data);
  if (!res || !res->bridge) {
    return G_SOURCE_REMOVE;
  }
  GtkWidget* widget = nullptr;
  State* state = nullptr;
  {
    std::lock_guard<std::mutex> lock(res->bridge->mutex);
    if (!res->bridge->alive || res->generation != res->bridge->generation ||
        !res->bridge->state || !res->bridge->widget) {
      return G_SOURCE_REMOVE;
    }
    widget = res->bridge->widget;
    state = res->bridge->state;
  }
  if (!GTK_IS_WIDGET(widget) ||
      res->pixels.size() != static_cast<size_t>(res->surface_w) * res->surface_h) {
    return G_SOURCE_REMOVE;
  }
  cairo_surface_t* next =
      cairo_image_surface_create(CAIRO_FORMAT_ARGB32, res->surface_w, res->surface_h);
  if (!next || cairo_surface_status(next) != CAIRO_STATUS_SUCCESS) {
    if (next) cairo_surface_destroy(next);
    return G_SOURCE_REMOVE;
  }
  cairo_surface_flush(next);
  std::memcpy(cairo_image_surface_get_data(next), res->pixels.data(),
              res->pixels.size() * sizeof(uint32_t));
  cairo_surface_mark_dirty(next);
  if (state->image) {
    cairo_surface_destroy(state->image);
  }
  state->image = next;
  state->width = res->content_width;
  state->height = res->content_height;
  state->image_w = res->surface_w;
  state->image_h = res->surface_h;
  gtk_widget_queue_draw(widget);
  return G_SOURCE_REMOVE;
}

inline void ScheduleAsyncShadowRender(GtkWidget* widget,
                                      State* state,
                                      int width,
                                      int height,
                                      int w,
                                      int h,
                                      const WindowShadow& options) {
  if (!state || !state->async_bridge) {
    return;
  }
  WindowShape polygon_copy;
  for (size_t i = 0; i < state->polygon.GetPointCount(); ++i) {
    polygon_copy.AddPoint(state->polygon.GetPointAt(i));
  }
  state->dirty = false;
  state->pending_width = width;
  state->pending_height = height;

  bool spawn_worker = false;
  auto bridge = state->async_bridge;
  {
    std::lock_guard<std::mutex> lock(bridge->mutex);
    if (!bridge->alive) {
      return;
    }
    bridge->widget = widget;
    bridge->state = state;
    const uint64_t gen = ++bridge->generation;
    bridge->pending = State::AsyncRenderBridge::PendingRequest{
        gen, width, height, w, h, std::move(polygon_copy), options};
    bridge->has_pending = true;
    if (!bridge->worker_running) {
      bridge->worker_running = true;
      spawn_worker = true;
    }
  }
  if (!spawn_worker) {
    return;
  }
  std::thread([bridge = std::move(bridge)]() mutable {
    for (;;) {
      State::AsyncRenderBridge::PendingRequest req;
      {
        std::lock_guard<std::mutex> lock(bridge->mutex);
        if (!bridge->alive || !bridge->has_pending) {
          bridge->worker_running = false;
          return;
        }
        req = std::move(bridge->pending);
        bridge->has_pending = false;
      }
      auto pixels = window_shadow::Render(req.width, req.height, req.polygon, req.options);
      bool deliver = false;
      {
        std::lock_guard<std::mutex> lock(bridge->mutex);
        deliver = bridge->alive && req.generation == bridge->generation;
      }
      if (deliver) {
        auto* result = new AsyncShadowResult{
            bridge, req.generation, req.width, req.height, req.surface_w, req.surface_h,
            std::move(pixels)};
        g_idle_add_full(G_PRIORITY_HIGH_IDLE, ApplyAsyncShadowResult, result,
                        DestroyAsyncShadowResult);
      }
    }
  }).detach();
}
inline void Decide(GtkWidget* widget, State* state);
inline State* Get(GtkWidget* widget) {
  return widget ? static_cast<State*>(g_object_get_data(G_OBJECT(widget), kState)) : nullptr;
}
// Extra inset for GTK size/position requests. GTK already accounts for its CSD
// decoration margin; only the container border must be added by the caller.
inline int Gutter(GtkWidget* widget) {
  auto* state = Get(widget);
  if (!state)
    return 0;
  if (state->gtk_gutter)
    return static_cast<int>(state->original_border);
  return state->gutter ? state->margin : static_cast<int>(state->original_border);
}
// What the surface is about to be sized to (SetContentSize), so that a configure
// echoing it is not taken for the window manager's own size.
inline void NoteRequestedSize(GtkWidget* widget, int width, int height) {
  if (auto* state = Get(widget)) {
    state->surface_width = width;
    state->surface_height = height;
  }
}
inline bool SurfaceSizedByWindowManager(GtkWidget* widget, State* state) {
  int width = 0, height = 0;
  gtk_window_get_size(GTK_WINDOW(widget), &width, &height);
  return state->surface_width > 0 &&
         (width != state->surface_width || height != state->surface_height);
}
inline void SetGutter(GtkWidget* widget, State* state, bool gutter) {
  gutter = gutter && state->translucent;
  const bool gtk_gutter = GtkOwnsGutter(widget);
  if (state->gutter == gutter && state->gtk_gutter == gtk_gutter)
    return;
  state->gutter = gutter;
  state->gtk_gutter = gtk_gutter;
  auto* context = gtk_widget_get_style_context(widget);
  if (gtk_gutter && gutter)
    gtk_style_context_add_class(context, kReservedGutterStyleClass);
  else
    gtk_style_context_remove_class(context, kReservedGutterStyleClass);
  gtk_container_set_border_width(GTK_CONTAINER(widget),
                                 gutter && !gtk_gutter ? state->margin : state->original_border);
}
inline bool IsFitted(GtkWidget* widget) {
  auto* window = gtk_widget_get_window(widget);
  return window && (gdk_window_get_state(window) & kFittedStates);
}
inline void Path(cairo_t* cr, State* state, int width, int height) {
  if (!state->polygon.GetPointCount()) {
    cairo_rectangle(cr, 0, 0, width, height);
    return;
  }
  for (size_t i = 0; i < state->polygon.GetPointCount(); ++i) {
    auto point = state->polygon.GetPointAt(i);
    if (i)
      cairo_line_to(cr, point.x, point.y);
    else
      cairo_move_to(cr, point.x, point.y);
  }
  cairo_close_path(cr);
  cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
}
inline gboolean Paint(GtkWidget* widget, cairo_t* cr, gpointer data, bool inside) {
  auto* state = static_cast<State*>(data);
  if (!state->enabled || !state->translucent || state->fitted)
    return FALSE;
  GtkWidget* child = gtk_bin_get_child(GTK_BIN(widget));
  if (!child)
    return FALSE;
  int x = 0, y = 0;
  gtk_widget_translate_coordinates(child, widget, 0, 0, &x, &y);
  const int width = gtk_widget_get_allocated_width(child);
  const int height = gtk_widget_get_allocated_height(child);
  const auto options = state->custom ? *state->custom : WindowShadow{};
  const int kMargin = window_shadow::Margin(options);
  const int w = width + kMargin * 2, h = height + kMargin * 2;
  if (w <= 0 || h <= 0 || static_cast<int64_t>(w) * h > 16000000)
    return FALSE;
  if (!state->image) {
    // First paint: compute synchronously so initial window presentation has no
    // missing-shadow frame; subsequent resizes/dirty redraws offload off UI thread.
    state->dirty = false;
    state->width = width;
    state->height = height;
    state->pending_width = width;
    state->pending_height = height;
    state->image = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    if (!state->image || cairo_surface_status(state->image) != CAIRO_STATUS_SUCCESS) {
      if (state->image) {
        cairo_surface_destroy(state->image);
        state->image = nullptr;
      }
      state->dirty = true;
      return FALSE;
    }
    auto pixels = window_shadow::Render(width, height, state->polygon, options);
    if (pixels.size() != static_cast<size_t>(w) * h) {
      cairo_surface_destroy(state->image);
      state->image = nullptr;
      return FALSE;
    }
    cairo_surface_flush(state->image);
    std::memcpy(cairo_image_surface_get_data(state->image), pixels.data(),
                pixels.size() * sizeof(uint32_t));
    cairo_surface_mark_dirty(state->image);
    state->image_w = w;
    state->image_h = h;
  } else {
    const bool size_mismatch = (width != state->width || height != state->height);
    if (state->dirty || (size_mismatch && (width != state->pending_width ||
                                           height != state->pending_height))) {
      ScheduleAsyncShadowRender(widget, state, width, height, w, h, options);
    }
  }
  if (!state->image || state->image_w <= 0 || state->image_h <= 0) {
    return FALSE;
  }
  cairo_save(cr);
  // GTK invokes this after content painting. Only draw outside the content path,
  // so an opaque or translucent application never gets darkened by its shadow.
  if (!inside) cairo_translate(cr, x, y);
  cairo_new_path(cr);
  cairo_rectangle(cr, -kMargin, -kMargin, w, h);
  if (!inside && state->overlay)
    cairo_rectangle(cr, 0, 0, width, height);
  else
    Path(cr, state, width, height);
  cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
  cairo_clip(cr);
  if (state->image_w != w || state->image_h != h) {
    cairo_translate(cr, -kMargin, -kMargin);
    cairo_scale(cr, static_cast<double>(w) / static_cast<double>(state->image_w),
                static_cast<double>(h) / static_cast<double>(state->image_h));
    cairo_set_source_surface(cr, state->image, 0.0, 0.0);
  } else {
    cairo_set_source_surface(cr, state->image, -kMargin, -kMargin);
  }
  cairo_paint(cr);
  cairo_restore(cr);
  return FALSE;
}
inline gboolean Draw(GtkWidget* widget, cairo_t* cr, gpointer data) {
  return Paint(widget, cr, data, false);
}
inline gboolean DrawOverlay(GtkWidget*, cairo_t* cr, gpointer data) {
  auto* state = static_cast<State*>(data);
  return Paint(state->target, cr, data, true);
}
// The gutter is shadow, not window. Tell the window manager, so that it places,
// snaps and tiles the content rather than the whole surface (_GTK_FRAME_EXTENTS on
// X11, the xdg_surface window geometry on Wayland). GTK declares its own
// decoration's extents while allocating the window, so CSD windows reserve the
// gutter in that decoration instead. Only windows without CSD declare it here.
inline void DeclareExtents(GdkWindow* window, State* state, int x, int right, int y, int bottom) {
  if (x < 0 || y < 0 || right < 0 || bottom < 0)
    return;
  if (state->declared_window == window && state->declared_left == x &&
      state->declared_right == right && state->declared_top == y &&
      state->declared_bottom == bottom)
    return;
  state->declared_window = window;
  state->declared_left = x;
  state->declared_right = right;
  state->declared_top = y;
  state->declared_bottom = bottom;
  gdk_window_set_shadow_width(window, x, right, y, bottom);
#ifdef GDK_WINDOWING_WAYLAND
  if (GDK_IS_WAYLAND_WINDOW(window) && !(gdk_window_get_state(window) & kFittedStates)) {
    // GTK 3's Wayland backend computes its next-map content size while the
    // previous shadow margins are still installed. Refresh it with the final
    // margins, without changing the current surface size, so remapping does
    // not add the gutter a second time.
    // A resize while fitted instead overwrites GDK's saved restore dimensions.
    gdk_window_resize(window, gdk_window_get_width(window), gdk_window_get_height(window));
  }
#endif
}
inline void DeclareGutter(GtkWidget* widget) {
  auto* state = Get(widget);
  if (!state || GtkOwnsGutter(widget))
    return;
  auto* window = gtk_widget_get_window(widget);
  auto* child = gtk_bin_get_child(GTK_BIN(widget));
  int x = 0, y = 0;
  if (!window || !child || !gtk_widget_get_visible(child) ||
      !gtk_widget_translate_coordinates(child, widget, 0, 0, &x, &y))
    return;
  const int right = gtk_widget_get_allocated_width(widget) - x -
                    gtk_widget_get_allocated_width(child);
  const int bottom = gtk_widget_get_allocated_height(widget) - y -
                     gtk_widget_get_allocated_height(child);
  DeclareExtents(window, state, x, right, y, bottom);
}
inline void InvalidateDeclaration(GtkWidget*, gpointer data) {
  static_cast<State*>(data)->declared_window = nullptr;
}
inline void DeclarationPropertyChanged(GObject*, GParamSpec*, gpointer data) {
  static_cast<State*>(data)->declared_window = nullptr;
}
inline void Allocated(GtkWidget* widget, GtkAllocation*, gpointer data) {
  auto* state = static_cast<State*>(data);
  if (state->gtk_gutter != GtkOwnsGutter(widget))
    SetGutter(widget, state, state->gutter);
  gtk_window_get_size(GTK_WINDOW(widget), &state->surface_width, &state->surface_height);
  RefreshShadowInput(widget);
  DeclareGutter(widget);
}

// GtkWindow paints its background under the whole allocation, gutter included,
// which would hide the shadow behind an opaque band. A window that can be
// translucent gets this class, and one rule for the screen clears its background;
// the content paints its own.
inline bool CanBeTranslucent(GtkWidget* widget) {
  auto* screen = gtk_widget_get_screen(widget);
  auto* rgba = gdk_screen_get_rgba_visual(screen);
  auto* surface = gtk_widget_get_window(widget);
  // set_visual() on an already realized widget changes its preference, not the
  // existing surface. Check the actual backing so it cannot acquire an opaque
  // gutter even if a host changes that preference too late.
  auto* visual = surface ? gdk_window_get_visual(surface) : gtk_widget_get_visual(widget);
  return rgba && gdk_screen_is_composited(screen) && visual == rgba;
}
inline void InstallGutterStyle(GtkWidget* widget) {
  static bool installed = false;
  if (!installed) {
    installed = true;
    GtkCssProvider* provider = gtk_css_provider_new();
    // The reserved margin must change in one step. Adwaita transitions every
    // decoration property into and out of :backdrop; an animated margin resizes
    // the surface per frame, and a content size requested meanwhile on Wayland
    // is applied against a stale margin (it came out 40 px too large on Weston).
    const std::string css =
        "window.nativeapi-shadow-gutter,"
        "window.nativeapi-shadow-gutter:backdrop { background: none; }"
        "window.nativeapi-shadow-reserved.csd decoration,"
        "window.nativeapi-shadow-reserved.csd decoration:backdrop {"
        " box-shadow: none; border: none; padding: 0; transition: none; margin: " +
        std::to_string(ReservedMargin()) + "px; }";
    gtk_css_provider_load_from_data(provider, css.c_str(), -1, nullptr);
    // KDE's GTK modules install user-priority providers. The gutter is backing
    // for our shadow, so its transparency must survive theme overrides (#594).
    gtk_style_context_add_provider_for_screen(gtk_widget_get_screen(widget),
                                              GTK_STYLE_PROVIDER(provider),
                                              GTK_STYLE_PROVIDER_PRIORITY_USER + 1);
    g_object_unref(provider);
  }
}
inline void ClearGutterBackground(GtkWidget* widget) {
  gtk_style_context_add_class(gtk_widget_get_style_context(widget), kGutterStyleClass);
}
// Into a fitted state the window manager has already sized the surface, and changing
// the border only moves the content edge to the surface edge; out of one it restores
// the surface it had, gutter included, and the border moves the edge back in. A fitted
// state that came with no size of the window manager's (Hyprland, see kFittedStates)
// keeps the fallback border gutter: the surface is what the client asked for, and
// GDK would not shrink it now anyway. CSD follows GTK's own fitted geometry.
inline gboolean StateChanged(GtkWidget* widget, GdkEventWindowState* event, gpointer data) {
  auto* state = static_cast<State*>(data);
  if (!state->decided) {
    // The compositor's first configure brings the states: a fitted one, or none, in
    // which case the focus GDK assumed on show goes away. GDK's own show-time event
    // (WITHDRAWN cleared, FOCUSED set) is not an answer.
    const bool fitted_changed = (event->changed_mask & kFittedStates) != 0;
    const bool focus_withdrawn = (event->changed_mask & GDK_WINDOW_STATE_FOCUSED) &&
                                 !(event->new_window_state & GDK_WINDOW_STATE_FOCUSED);
    if (fitted_changed || focus_withdrawn)
      Decide(widget, state);
    return FALSE;
  }
  const bool fitted = (event->new_window_state & kFittedStates) != 0;
  if (fitted == state->fitted)
    return FALSE;
  state->fitted = fitted;
  SetGutter(widget, state,
            !fitted || (!state->gtk_gutter && !SurfaceSizedByWindowManager(widget, state)));
  gtk_widget_queue_draw(widget);
  return FALSE;
}
inline void Remove(GtkWidget* widget) {
  auto* state = Get(widget);
  if (!state)
    return;
  const auto border = state->original_border;
  auto* child = gtk_bin_get_child(GTK_BIN(widget));
  const int width = child ? gtk_widget_get_allocated_width(child) : 0;
  const int height = child ? gtk_widget_get_allocated_height(child) : 0;
  g_signal_handlers_disconnect_by_data(widget, state);
  ClearShadowInput(widget);
  gtk_style_context_remove_class(gtk_widget_get_style_context(widget), kGutterStyleClass);
  gtk_style_context_remove_class(gtk_widget_get_style_context(widget), kReservedGutterStyleClass);
  if (state->overlay && child == state->overlay) {
    auto* content = gtk_bin_get_child(GTK_BIN(state->overlay));
    g_object_ref(content);
    gtk_container_remove(GTK_CONTAINER(state->overlay), content);
    gtk_container_remove(GTK_CONTAINER(widget), state->overlay);
    state->overlay = nullptr;
    gtk_container_add(GTK_CONTAINER(widget), content);
    g_object_unref(content);
  }
  gtk_container_set_border_width(GTK_CONTAINER(widget), border);
  bool resize = width > 0 && height > 0;
#ifdef GDK_WINDOWING_WAYLAND
  // As in AddGutter: GDK keeps the window geometry when GTK drops its shadow
  // widths and shrinks the surface itself. A resize requested here is applied
  // first and then shrunk again by the old margin, so the window would lose the
  // whole gutter on every side.
  if (state->gtk_gutter && GDK_IS_WAYLAND_DISPLAY(gtk_widget_get_display(widget)))
    resize = false;
#endif
  if (resize)
    gtk_window_resize(GTK_WINDOW(widget), width + border * 2, height + border * 2);
  g_object_set_data(G_OBJECT(widget), kState, nullptr);
  gtk_widget_queue_draw(widget);
}
// Grows the surface by the margin on every side, around the content as it is, and
// moves it back so the content stays put. Only once the window manager's states are
// known: on a compositor that reports every window as tiled (see kFittedStates) GDK
// takes no resize afterwards, and a gutter added before would hand the content the
// whole surface for good.
inline void AddGutter(GtkWidget* widget, State* state) {
  if (!state->translucent)
    return;
  int width = 0, height = 0;
  int x = 0, y = 0;
  gtk_window_get_position(GTK_WINDOW(widget), &x, &y);
  gtk_window_get_size(GTK_WINDOW(widget), &width, &height);
  SetGutter(widget, state, true);
  if (state->gtk_gutter) {
    NoteRequestedSize(widget, width, height);
#ifdef GDK_WINDOWING_WAYLAND
    // Wayland grows the surface when GTK updates its shadow widths. An explicit
    // resize here expands it twice, leaving the content larger than requested.
    if (GDK_IS_WAYLAND_DISPLAY(gtk_widget_get_display(widget)))
      return;
#endif
    // X11 only declares the extents; GTK still needs the content-size request.
    gtk_window_resize(GTK_WINDOW(widget), width, height);
    return;
  }
  const int extra = state->margin - state->original_border;
  // Publish the new frame extents before requesting the enlarged surface.
  // Otherwise KWin first treats that resize as a larger client rectangle and
  // then grows it again when _GTK_FRAME_EXTENTS arrives from size-allocate.
  auto* surface = gtk_widget_get_window(widget);
  auto* child = gtk_bin_get_child(GTK_BIN(widget));
  int left = 0, top = 0;
  if (surface && child && gtk_widget_translate_coordinates(child, widget, 0, 0, &left, &top)) {
    const int right =
        gtk_widget_get_allocated_width(widget) - left - gtk_widget_get_allocated_width(child);
    const int bottom =
        gtk_widget_get_allocated_height(widget) - top - gtk_widget_get_allocated_height(child);
    DeclareExtents(surface, state, left + extra, right + extra, top + extra, bottom + extra);
  }
  NoteRequestedSize(widget, width + extra * 2, height + extra * 2);
  gtk_window_resize(GTK_WINDOW(widget), width + extra * 2, height + extra * 2);
  gtk_window_move(GTK_WINDOW(widget), x - extra, y - extra);
}
inline void Decide(GtkWidget* widget, State* state) {
  if (state->decided)
    return;
  state->decided = true;
  if (state->decide_on_map) {
    g_signal_handler_disconnect(widget, state->decide_on_map);
    state->decide_on_map = 0;
  }
  if (state->decide_timeout) {
    g_source_remove(state->decide_timeout);
    state->decide_timeout = 0;
  }
  state->fitted = IsFitted(widget);
  if (!state->fitted)
    AddGutter(widget, state);
  gtk_widget_queue_draw(widget);
}
inline gboolean DecideOnTimeout(gpointer data) {
  auto* state = static_cast<State*>(data);
  state->decide_timeout = 0;
  Decide(state->target, state);
  return G_SOURCE_REMOVE;
}
// A window that is on screen but reports no state (floating, unfocused) gets no
// configure of its own accord: decide for it after a moment.
constexpr guint kDecideTimeoutMs = 300;
inline void ArmDecideTimeout(State* state) {
  if (!state->decided && !state->decide_timeout)
    state->decide_timeout = g_timeout_add(kDecideTimeoutMs, DecideOnTimeout, state);
}
inline gboolean ArmDecideOnMap(GtkWidget*, GdkEvent*, gpointer data) {
  ArmDecideTimeout(static_cast<State*>(data));
  return FALSE;
}
// Decide now when the window already reports a fitted state; otherwise at the
// window-state event that brings the compositor's answer (StateChanged), or shortly
// after the window is mapped. Not at the first configure-event: GTK emits one for its
// own initial size before the compositor has answered. Not on any state event either:
// GDK marks a toplevel focused as it shows it, before the compositor has said so.
inline void DecideWhenKnown(GtkWidget* widget, State* state) {
  if (IsFitted(widget)) {
    Decide(widget, state);
    return;
  }
  if (gtk_widget_get_mapped(widget))
    ArmDecideTimeout(state);
  else
    state->decide_on_map = g_signal_connect(widget, "map-event", G_CALLBACK(ArmDecideOnMap), state);
}

inline State* Ensure(GtkWidget* widget) {
  if (auto* state = Get(widget))
    return state;
  if (!widget || !GTK_IS_WINDOW(widget))
    return nullptr;
  auto* state = new State;
  state->target = widget;
  state->translucent = CanBeTranslucent(widget);
  // Parent-window drawing is occluded by native GL child windows. A pass-through
  // GTK overlay paints the part of the core shadow inside the content rectangle;
  // the parent paints only the outer gutter, without double compositing.
  // That part exists only for a polygon shape, and moving the content into the
  // overlay unrealizes and realizes it again, which a realized host widget may
  // not survive: a Flutter FlView then never renders again - black on Hyprland,
  // and on GNOME its window is never shown at all. Such content stays where it
  // is; the parent then paints the whole shadow outside the content.
  auto* content = gtk_bin_get_child(GTK_BIN(widget));
  if (state->translucent && content && !gtk_widget_get_realized(content)) {
    g_object_ref(content);
    gtk_container_remove(GTK_CONTAINER(widget), content);
    state->overlay = gtk_overlay_new();
    gtk_container_add(GTK_CONTAINER(state->overlay), content);
    g_object_unref(content);
    auto* paint = gtk_drawing_area_new();
    gtk_widget_set_has_window(paint, FALSE);
    gtk_widget_set_hexpand(paint, TRUE);
    gtk_widget_set_vexpand(paint, TRUE);
    gtk_overlay_add_overlay(GTK_OVERLAY(state->overlay), paint);
    gtk_overlay_set_overlay_pass_through(GTK_OVERLAY(state->overlay), paint, TRUE);
    g_signal_connect(paint, "draw", G_CALLBACK(DrawOverlay), state);
    gtk_container_add(GTK_CONTAINER(widget), state->overlay);
    gtk_widget_show(paint);
    gtk_widget_show(state->overlay);
  }
  if (auto* config = static_cast<WindowShadow*>(g_object_get_data(G_OBJECT(widget), kConfig))) {
    state->custom = std::make_shared<WindowShadow>(*config);
  }
  state->original_border = gtk_container_get_border_width(GTK_CONTAINER(widget));
  state->gtk_gutter = GtkOwnsGutter(widget);
  state->fitted = IsFitted(widget);  // final once Decide() has run
  g_object_set_data_full(G_OBJECT(widget), kState, state,
                         [](gpointer p) { delete static_cast<State*>(p); });
  g_signal_connect_after(widget, "draw", G_CALLBACK(Draw), state);
  g_signal_connect_after(widget, "size-allocate", G_CALLBACK(Allocated), state);
  g_signal_connect(widget, "unrealize", G_CALLBACK(InvalidateDeclaration), state);
  g_signal_connect(widget, "map", G_CALLBACK(InvalidateDeclaration), state);
  g_signal_connect(widget, "style-updated", G_CALLBACK(InvalidateDeclaration), state);
  g_signal_connect(widget, "notify::decorated", G_CALLBACK(DeclarationPropertyChanged), state);
  g_signal_connect(widget, "notify::scale-factor", G_CALLBACK(DeclarationPropertyChanged), state);
  g_signal_connect(widget, "window-state-event", G_CALLBACK(StateChanged), state);
  InstallGutterStyle(widget);
  if (state->translucent)
    ClearGutterBackground(widget);
  // The gutter belongs to GTK, not the application's render tree. Keeping it
  // reserved while disabled avoids geometry changes when toggling the shadow.
  DecideWhenKnown(widget, state);
  return state;
}
inline void Configure(GtkWidget* widget, std::shared_ptr<WindowShadow> custom) {
  auto* state = Ensure(widget);
  if (!state) return;
  state->custom = std::move(custom);
  state->dirty = true;
  gtk_widget_queue_draw(widget);
}
inline void SetPolygon(GtkWidget* widget, const std::shared_ptr<WindowShape>& polygon) {
  auto* state = Get(widget);
  if (!state)
    return;
  state->polygon.Clear();
  if (polygon)
    for (size_t i = 0; i < polygon->GetPointCount(); ++i)
      state->polygon.AddPoint(polygon->GetPointAt(i));
  state->dirty = true;
  gtk_widget_queue_draw(widget);
}
#endif
}  // namespace nativeapi::linux_shadow
