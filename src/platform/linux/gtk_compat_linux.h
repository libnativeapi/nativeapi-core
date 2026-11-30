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
#ifdef GDK_WINDOWING_WAYLAND
#include <gdk/wayland/gdkwayland.h>
#endif
#else
#ifdef GDK_WINDOWING_WAYLAND
#include <gdk/gdkwayland.h>
#endif
#endif

namespace nativeapi::linux_gtk {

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
