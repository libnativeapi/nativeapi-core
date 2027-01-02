#pragma once

#include "gtk_compat_linux.h"

namespace nativeapi::linux_gtk {

#if NATIVEAPI_GTK4
// GTK 4 removed gtk_window_set_default_icon. Keep the texture with its display
// so it survives the caller's Image and can be applied to future surfaces.
inline constexpr char kApplicationIcon[] = "nativeapi-application-icon";

inline void ApplyApplicationIcon(GdkSurface* surface, bool reset = false) {
  if (!surface || !GDK_IS_TOPLEVEL(surface)) return;
  auto* display = gdk_surface_get_display(surface);
  auto* icon = g_object_get_data(G_OBJECT(display), kApplicationIcon);
  if (!icon && !reset) return;
  GList icons{icon, nullptr, nullptr};
  gdk_toplevel_set_icon_list(GDK_TOPLEVEL(surface), icon ? &icons : nullptr);
}
#endif

inline bool SetApplicationIcon(GdkPixbuf* pixbuf) {
#if NATIVEAPI_GTK4
  auto* display = gdk_display_get_default();
  if (!display) return false;
  auto* texture = pixbuf ? gdk_texture_new_for_pixbuf(pixbuf) : nullptr;
  if (pixbuf && !texture) return false;
  g_object_set_data_full(G_OBJECT(display), kApplicationIcon, texture, g_object_unref);
  auto* windows = gtk_window_get_toplevels();
  for (guint i = 0; i < g_list_model_get_n_items(windows); ++i) {
    auto* window = GTK_WINDOW(g_list_model_get_item(windows, i));
    if (gtk_widget_get_realized(GTK_WIDGET(window))) {
      ApplyApplicationIcon(gtk_native_get_surface(GTK_NATIVE(window)), !pixbuf);
    }
    g_object_unref(window);
  }
#else
  gtk_window_set_default_icon(pixbuf);
#endif
  return true;
}

}  // namespace nativeapi::linux_gtk
