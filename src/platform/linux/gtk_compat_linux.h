#pragma once

#include <gtk/gtk.h>

#if defined(NATIVEAPI_LINUX_GTK4) && defined(NATIVEAPI_LINUX_GTK3)
#error "NATIVEAPI_LINUX_GTK4 and NATIVEAPI_LINUX_GTK3 cannot both be defined"
#endif

#if defined(NATIVEAPI_LINUX_GTK4) && (GTK_MAJOR_VERSION != 4)
#error "NATIVEAPI_LINUX_GTK4 is defined, but GTK headers are not GTK 4"
#endif

#if defined(NATIVEAPI_LINUX_GTK3) && (GTK_MAJOR_VERSION != 3)
#error "NATIVEAPI_LINUX_GTK3 is defined, but GTK headers are not GTK 3"
#endif

#if GTK_MAJOR_VERSION >= 4
#define NATIVEAPI_GTK4 1
#else
#define NATIVEAPI_GTK4 0
#endif

#if NATIVEAPI_GTK4
#include <dlfcn.h>
#include <memory>
#include <string>
#include <vector>
#ifdef GDK_WINDOWING_WAYLAND
#include <gdk/wayland/gdkwayland.h>
#endif
#else
#ifdef GDK_WINDOWING_WAYLAND
#include <gdk/gdkwayland.h>
#endif
#endif

namespace nativeapi {
class Menu;
}

namespace nativeapi::linux_gtk {

#if NATIVEAPI_GTK4
struct LibadwaitaRuntime {
  using AdwInitFn = void (*)(void);
  using AdwStyleManagerGetDefaultFn = void* (*)(void);
  using AdwStyleManagerSetColorSchemeFn = void (*)(void*, int);

  bool probed = false;
  bool available = false;
  AdwStyleManagerGetDefaultFn get_default = nullptr;
  AdwStyleManagerSetColorSchemeFn set_color_scheme = nullptr;
};

inline LibadwaitaRuntime& GetLibadwaitaRuntime() {
  static LibadwaitaRuntime runtime;
  return runtime;
}

inline bool TryInitLibadwaita() {
  LibadwaitaRuntime& rt = GetLibadwaitaRuntime();
  if (rt.available) {
    return true;
  }
  if (rt.probed || !gdk_display_get_default()) {
    return false;
  }
  rt.probed = true;
  void* handle = dlopen("libadwaita-1.so.0", RTLD_LAZY | RTLD_GLOBAL);
  if (!handle) {
    return false;
  }
  auto init_fn = reinterpret_cast<LibadwaitaRuntime::AdwInitFn>(dlsym(handle, "adw_init"));
  if (!init_fn) {
    return false;
  }
  init_fn();
  rt.get_default = reinterpret_cast<LibadwaitaRuntime::AdwStyleManagerGetDefaultFn>(
      dlsym(handle, "adw_style_manager_get_default"));
  rt.set_color_scheme = reinterpret_cast<LibadwaitaRuntime::AdwStyleManagerSetColorSchemeFn>(
      dlsym(handle, "adw_style_manager_set_color_scheme"));
  rt.available = true;
  return true;
}

inline bool HasLibadwaita() {
  return GetLibadwaitaRuntime().available;
}

inline bool SetLibadwaitaColorScheme(int adw_scheme) {
  LibadwaitaRuntime& rt = GetLibadwaitaRuntime();
  if (!rt.available || !rt.get_default || !rt.set_color_scheme) {
    return false;
  }
  if (void* manager = rt.get_default()) {
    rt.set_color_scheme(manager, adw_scheme);
    return true;
  }
  return false;
}

bool BindMenuBarToApplication(GtkApplication* gtk_app,
                              const std::shared_ptr<nativeapi::Menu>& menu,
                              std::vector<std::string>& registered_actions);
void UnbindMenuBarFromApplication(GtkApplication* gtk_app,
                                  std::vector<std::string>& registered_actions);
#endif

inline bool InitCheck() {
#if NATIVEAPI_GTK4
  return gtk_init_check() != FALSE;
#else
  return gtk_init_check(nullptr, nullptr) != FALSE;
#endif
}

inline void PumpMainContext() {
#if NATIVEAPI_GTK4
  GMainContext* ctx = g_main_context_default();
  while (g_main_context_pending(ctx)) {
    g_main_context_iteration(ctx, FALSE);
  }
#else
  while (gtk_events_pending()) {
    gtk_main_iteration();
  }
#endif
}

inline bool IsX11Display(GdkDisplay* display) {
  if (!display) {
    return false;
  }
  const GType x11_type = g_type_from_name("GdkX11Display");
  return x11_type != 0 && G_TYPE_CHECK_INSTANCE_TYPE(display, x11_type);
}

inline bool IsWaylandDisplay(GdkDisplay* display) {
  if (!display) {
    return false;
  }
#ifdef GDK_WINDOWING_WAYLAND
  return GDK_IS_WAYLAND_DISPLAY(display) != FALSE;
#else
  return false;
#endif
}

}  // namespace nativeapi::linux_gtk
