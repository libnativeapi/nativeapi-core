#include "../../accessibility_manager.h"

#include <cstdlib>
#include <cstring>
#include <iostream>

// Import GTK headers for accessibility support
#include <glib.h>
#include "gtk_compat_linux.h"

namespace nativeapi {

namespace {

#if NATIVEAPI_GTK4
using GtkAccessibleAnnounceFn = void (*)(GtkAccessible*, const char*, int);

GtkAccessibleAnnounceFn ResolveGtkAccessibleAnnounce() {
  static GtkAccessibleAnnounceFn fn = reinterpret_cast<GtkAccessibleAnnounceFn>(
      dlsym(RTLD_DEFAULT, "gtk_accessible_announce"));
  return fn;
}

GtkWindow* FindAnnouncementWindow() {
  GListModel* toplevels = gtk_window_get_toplevels();
  if (!toplevels) {
    return nullptr;
  }
  GtkWindow* fallback = nullptr;
  const guint count = g_list_model_get_n_items(toplevels);
  for (guint i = 0; i < count; ++i) {
    GObject* item = static_cast<GObject*>(g_list_model_get_item(toplevels, i));
    if (!item) {
      continue;
    }
    if (GTK_IS_WINDOW(item)) {
      GtkWindow* win = GTK_WINDOW(item);
      if (gtk_window_is_active(win)) {
        g_object_unref(item);
        return win;
      }
      if (!fallback) {
        fallback = win;
      }
    }
    g_object_unref(item);
  }
  return fallback;
}
#else
GtkWindow* FindAnnouncementWindow() {
  GList* toplevels = gtk_window_list_toplevels();
  GtkWindow* active = nullptr;
  GtkWindow* fallback = nullptr;
  for (GList* it = toplevels; it != nullptr; it = it->next) {
    if (!GTK_IS_WINDOW(it->data)) {
      continue;
    }
    GtkWindow* win = GTK_WINDOW(it->data);
    if (gtk_window_is_active(win)) {
      active = win;
      break;
    }
    if (!fallback) {
      fallback = win;
    }
  }
  g_list_free(toplevels);
  return active ? active : fallback;
}
#endif

}  // namespace

void AccessibilityManager::Enable() {
  // On Linux, accessibility is primarily handled by AT-SPI (Assistive
  // Technology Service Provider Interface) Applications typically don't need to
  // explicitly "enable" accessibility - it's handled by the system However, we
  // can ensure GTK accessibility features are available

  // Initialize GTK if not already initialized (for accessibility bridge)
  if (!gdk_display_get_default()) {
    // Try to initialize GTK silently if not already done
    linux_gtk::InitCheck();
  }

  // The accessibility bridge in GTK is automatically enabled when accessibility
  // is needed No explicit action needed - this is a no-op on Linux as
  // accessibility is system-managed
}

bool AccessibilityManager::IsEnabled() {
  // Check if accessibility features are enabled on the Linux system

  // Method 1: Check if AT-SPI accessibility bus is running
  // This is the most reliable way to detect if accessibility is active
  const char* at_spi_bus = g_getenv("AT_SPI_BUS");
  if (at_spi_bus && strlen(at_spi_bus) > 0) {
    return true;
  }

  // Method 2: Check for common accessibility environment variables
  const char* accessibility_enabled = g_getenv("GNOME_ACCESSIBILITY");
  if (accessibility_enabled && g_ascii_strcasecmp(accessibility_enabled, "1") == 0) {
    return true;
  }

  // Method 3: Check if screen reader (Orca) is running
  // This is a fallback method for older systems
  if (system("pgrep -x orca > /dev/null 2>&1") == 0) {
    return true;
  }

  // Method 4: Check GTK accessibility settings if available
  // Some desktop environments set this when accessibility is enabled
  const char* gtk_modules = g_getenv("GTK_MODULES");
  if (gtk_modules && strstr(gtk_modules, "gail") != nullptr) {
    return true;
  }

  // If none of the above methods detect accessibility, assume it's disabled
  return false;
}

bool AccessibilityManager::IsAnnouncementSupported() {
#if NATIVEAPI_GTK4
  return ResolveGtkAccessibleAnnounce() != nullptr;
#else
  return g_signal_lookup("notification", ATK_TYPE_OBJECT) != 0;
#endif
}

bool AccessibilityManager::Announce(const std::string& message,
                                    AccessibilityAnnouncementPriority priority) {
  if (message.empty()) {
    return false;
  }
  if (!gdk_display_get_default() && !linux_gtk::InitCheck()) {
    return false;
  }

#if NATIVEAPI_GTK4
  GtkAccessibleAnnounceFn announce_fn = ResolveGtkAccessibleAnnounce();
  if (!announce_fn) {
    return false;
  }
  GtkWindow* target = FindAnnouncementWindow();
  if (!target) {
    return false;
  }
  // GTK_ACCESSIBLE_ANNOUNCEMENT_PRIORITY_MEDIUM = 1, HIGH = 2.
  const int gtk_priority =
      priority == AccessibilityAnnouncementPriority::High ? 2 : 1;
  announce_fn(GTK_ACCESSIBLE(target), message.c_str(), gtk_priority);
  return true;
#else
  GtkWindow* target = FindAnnouncementWindow();
  if (!target) {
    return false;
  }
  AtkObject* accessible = gtk_widget_get_accessible(GTK_WIDGET(target));
  if (!accessible) {
    return false;
  }
  const guint signal_id = g_signal_lookup("notification", G_OBJECT_TYPE(accessible));
  if (signal_id == 0) {
    return false;
  }
  // ATK_LIVE_POLITE = 1, ATK_LIVE_ASSERTIVE = 2.
  const gint atk_politeness =
      priority == AccessibilityAnnouncementPriority::High ? 2 : 1;
  g_signal_emit(accessible, signal_id, 0, message.c_str(), atk_politeness);
  return true;
#endif
}

}  // namespace nativeapi