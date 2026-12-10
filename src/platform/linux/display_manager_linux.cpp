#include <string>
#include <vector>

#include "../../display_manager.h"
#include "gtk_x11_compat_linux.h"
#include "../../foundation/log.h"

namespace nativeapi {

DisplayManager::DisplayManager() {
#if NATIVEAPI_GTK4
  linux_gtk::InitCheck();
#else
  gtk_init(nullptr, nullptr);
#endif
  // Prime the instance cache so the first change notification diffs against
  // the displays present at startup.
  GetAll();
  // TODO: Connect to GdkDisplay's "monitor-added" / "monitor-removed" signals
  // and call HandleDisplaysChanged() from the handlers.
}

DisplayManager::~DisplayManager() {
  // Destructor implementation
}

bool DisplayManager::EnumerateNativeDisplays(std::vector<NativeDisplayInfo>& natives) {
  natives.clear();
  GdkDisplay* display = gdk_display_get_default();
  if (!display) {
    NATIVEAPI_LOG_WARN("DisplayManager", "gdk_display_get_default returned null");
    return false;
  }

#if NATIVEAPI_GTK4
  GListModel* monitors = gdk_display_get_monitors(display);
  if (!monitors) {
    return false;
  }
  const guint monitor_count = g_list_model_get_n_items(monitors);
  for (guint i = 0; i < monitor_count; ++i) {
    GdkMonitor* monitor = GDK_MONITOR(g_list_model_get_item(monitors, i));
    if (!monitor) {
      continue;
    }
    // GListModel holds its own reference while the monitor stays connected.
    // Drop the extra ref returned by g_list_model_get_item().
    natives.push_back(
        {std::to_string(reinterpret_cast<uintptr_t>(monitor)), monitor, i == 0});
    g_object_unref(monitor);
  }
  return true;
#else
  GdkMonitor* primary = GDK_IS_DISPLAY(display) ? gdk_display_get_primary_monitor(display) : nullptr;
  int monitor_count = GDK_IS_DISPLAY(display) ? gdk_display_get_n_monitors(display) : 0;
  for (int i = 0; i < monitor_count; ++i) {
    GdkMonitor* monitor = gdk_display_get_monitor(display, i);
    if (!monitor || !GDK_IS_MONITOR(monitor)) {
      continue;
    }
    // A GdkMonitor object is stable for as long as the monitor stays
    // connected, so its address serves as the identity key.
    bool is_primary = (primary != nullptr) ? (monitor == primary) : (i == 0);
    natives.push_back(
        {std::to_string(reinterpret_cast<uintptr_t>(monitor)), monitor, is_primary});
  }
  return true;
#endif
}

Point DisplayManager::GetCursorPosition() {
  GdkDisplay* display = gdk_display_get_default();
  if (!display) {
    return {0.0, 0.0};
  }
#if NATIVEAPI_GTK4
#ifdef GDK_WINDOWING_X11
  if (GDK_IS_X11_DISPLAY(display)) {
    ::Display* xdisplay = gdk_x11_display_get_xdisplay(display);
    if (xdisplay) {
      ::Window root = DefaultRootWindow(xdisplay);
      ::Window root_ret = 0;
      ::Window child_ret = 0;
      int root_x = 0;
      int root_y = 0;
      int win_x = 0;
      int win_y = 0;
      unsigned int mask = 0;
      if (XQueryPointer(xdisplay, root, &root_ret, &child_ret, &root_x, &root_y, &win_x, &win_y,
                        &mask)) {
        int scale = 1;
        if (GListModel* monitors = gdk_display_get_monitors(display)) {
          const guint count = g_list_model_get_n_items(monitors);
          for (guint i = 0; i < count; ++i) {
            GdkMonitor* monitor = GDK_MONITOR(g_list_model_get_item(monitors, i));
            if (!monitor) {
              continue;
            }
            GdkRectangle geom{};
            gdk_monitor_get_geometry(monitor, &geom);
            const int s = gdk_monitor_get_scale_factor(monitor);
            const int eff_s = s > 0 ? s : 1;
            const int lx = root_x / eff_s;
            const int ly = root_y / eff_s;
            if (lx >= geom.x && lx < geom.x + geom.width && ly >= geom.y &&
                ly < geom.y + geom.height) {
              scale = eff_s;
              g_object_unref(monitor);
              break;
            }
            g_object_unref(monitor);
          }
        }
        return {static_cast<double>(root_x) / scale, static_cast<double>(root_y) / scale};
      }
    }
  }
#endif
  return {0.0, 0.0};
#else
  GdkSeat* seat = gdk_display_get_default_seat(display);
  GdkDevice* pointer = seat ? gdk_seat_get_pointer(seat) : nullptr;
  if (!pointer) {
    return {0.0, 0.0};
  }

  int x, y;
  gdk_device_get_position(pointer, NULL, &x, &y);

  Point point;
  point.x = x;
  point.y = y;
  return point;
#endif
}

void DisplayManager::StartEventListening() {}
void DisplayManager::StopEventListening() {}

}  // namespace nativeapi
