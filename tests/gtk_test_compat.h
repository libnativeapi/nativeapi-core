#pragma once

#include <gtk/gtk.h>

inline bool GtkTestInit(int* argc = nullptr, char*** argv = nullptr) {
#if GTK_MAJOR_VERSION >= 4
  (void)argc;
  (void)argv;
  return gtk_init_check() != FALSE;
#else
  return gtk_init_check(argc, argv) != FALSE;
#endif
}

inline void GtkTestPump() {
#if GTK_MAJOR_VERSION >= 4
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

inline void GtkTestDestroyWindow(GtkWidget* widget) {
  if (!widget) return;
#if GTK_MAJOR_VERSION >= 4
  gtk_window_destroy(GTK_WINDOW(widget));
#else
  gtk_widget_destroy(widget);
#endif
}
