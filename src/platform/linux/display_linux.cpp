#include "../../display.h"

#include <algorithm>
#include <optional>
#include <vector>

#include "workarea_utils_linux.h"
#include "gtk_x11_compat_linux.h"

namespace nativeapi {

// Private implementation class
class Display::Impl {
 public:
  Impl() = default;
  Impl(GdkMonitor* monitor) { SetMonitor(monitor); }

  ~Impl() {
    if (gdk_monitor_) {
      g_object_remove_weak_pointer(G_OBJECT(gdk_monitor_), (gpointer*)&gdk_monitor_);
    }
  }

  // A GdkMonitor is owned by its GdkDisplay, which drops and recreates monitors
  // on hotplug and whenever the compositor turns the outputs off and on again.
  // Let GDK clear the pointer so the getters below report defaults instead of
  // reading freed memory.
  void SetMonitor(GdkMonitor* monitor) {
    if (!monitor || !GDK_IS_MONITOR(monitor)) {
      return;
    }
    gdk_monitor_ = monitor;
    g_object_add_weak_pointer(G_OBJECT(gdk_monitor_), (gpointer*)&gdk_monitor_);
  }

  const DisplayId id_ = IdAllocator::Allocate<Display>();
  GdkMonitor* gdk_monitor_ = nullptr;
};

Display::Display(void* display) : pimpl_(std::make_unique<Impl>()) {
  pimpl_->SetMonitor((GdkMonitor*)display);
}

Display::~Display() = default;

void* Display::GetNativeObjectInternal() const {
  return pimpl_->gdk_monitor_;
}

// Getters - directly read from GdkMonitor
DisplayId Display::GetId() const {
  return pimpl_->id_;
}

std::string Display::GetName() const {
  if (!pimpl_->gdk_monitor_)
    return "";
  const char* model = gdk_monitor_get_model(pimpl_->gdk_monitor_);
  return model ? model : "Unknown";
}

Point Display::GetPosition() const {
  if (!pimpl_->gdk_monitor_)
    return {0.0, 0.0};
  GdkRectangle geometry;
  gdk_monitor_get_geometry(pimpl_->gdk_monitor_, &geometry);
  return {static_cast<double>(geometry.x), static_cast<double>(geometry.y)};
}

Size Display::GetSize() const {
  if (!pimpl_->gdk_monitor_)
    return {0.0, 0.0};
  GdkRectangle geometry;
  gdk_monitor_get_geometry(pimpl_->gdk_monitor_, &geometry);
  return {static_cast<double>(geometry.width), static_cast<double>(geometry.height)};
}

Rectangle Display::GetWorkArea() const {
  if (!pimpl_->gdk_monitor_ || !GDK_IS_MONITOR(pimpl_->gdk_monitor_))
    return {0.0, 0.0, 0.0, 0.0};
  GdkRectangle workarea{};
#if NATIVEAPI_GTK4
  // GTK 4 removed gdk_monitor_get_workarea(). Start with monitor geometry as the
  // safe Wayland/fallback baseline, and refine via EWMH _NET_WORKAREA + panel
  // struts on X11/XWayland.
  gdk_monitor_get_geometry(pimpl_->gdk_monitor_, &workarea);
  const Rectangle monitor_geom{static_cast<double>(workarea.x), static_cast<double>(workarea.y),
                               static_cast<double>(workarea.width),
                               static_cast<double>(workarea.height)};
#ifdef GDK_WINDOWING_X11
  GdkDisplay* gdk_display = gdk_monitor_get_display(pimpl_->gdk_monitor_);
  if (gdk_display && GDK_IS_X11_DISPLAY(gdk_display)) {
    ::Display* xdisplay = gdk_x11_display_get_xdisplay(gdk_display);
    if (xdisplay) {
      const double scale = std::max(1.0, GetScaleFactor());
      const int screen_num = DefaultScreen(xdisplay);
      const ::Window root = RootWindow(xdisplay, screen_num);
      const Size screen_size{static_cast<double>(DisplayWidth(xdisplay, screen_num)) / scale,
                             static_cast<double>(DisplayHeight(xdisplay, screen_num)) / scale};

      auto read_cardinals = [&](::Window win, Atom atom, long max_len,
                                std::vector<unsigned long>& out) -> bool {
        if (atom == 0) {
          return false;
        }
        Atom actual_type = 0;
        int actual_format = 0;
        unsigned long nitems = 0;
        unsigned long bytes_after = 0;
        unsigned char* prop = nullptr;
        gdk_x11_display_error_trap_push(gdk_display);
        const int status = XGetWindowProperty(xdisplay, win, atom, 0, max_len, False, XA_CARDINAL,
                                              &actual_type, &actual_format, &nitems, &bytes_after,
                                              &prop);
        const int err = gdk_x11_display_error_trap_pop(gdk_display);
        if (err != 0 || status != Success || !prop || actual_format != 32 || nitems == 0) {
          if (prop) XFree(prop);
          return false;
        }
        const auto* values = reinterpret_cast<const unsigned long*>(prop);
        out.assign(values, values + nitems);
        XFree(prop);
        return true;
      };

      // 1. Query _NET_WORKAREA for _NET_CURRENT_DESKTOP (if advertised by WM).
      std::optional<Rectangle> net_workarea;
      unsigned long current_desktop = 0;
      std::vector<unsigned long> desktop_vals;
      Atom current_desktop_atom = XInternAtom(xdisplay, "_NET_CURRENT_DESKTOP", True);
      if (read_cardinals(root, current_desktop_atom, 1, desktop_vals) && !desktop_vals.empty()) {
        current_desktop = desktop_vals[0];
      }
      Atom workarea_atom = XInternAtom(xdisplay, "_NET_WORKAREA", True);
      std::vector<unsigned long> wa_vals;
      if (read_cardinals(root, workarea_atom, 1024, wa_vals) && wa_vals.size() >= 4) {
        const size_t base = static_cast<size_t>(current_desktop) * 4;
        const size_t offset = (base + 4 <= wa_vals.size()) ? base : 0;
        const double wx = static_cast<double>(wa_vals[offset + 0]) / scale;
        const double wy = static_cast<double>(wa_vals[offset + 1]) / scale;
        const double ww = static_cast<double>(wa_vals[offset + 2]) / scale;
        const double wh = static_cast<double>(wa_vals[offset + 3]) / scale;
        if (ww > 0.0 && wh > 0.0) {
          net_workarea = Rectangle{wx, wy, ww, wh};
        }
      }

      // 2. Query _NET_WM_STRUT_PARTIAL / _NET_WM_STRUT across _NET_CLIENT_LIST
      // for per-monitor panel/dock accuracy on multi-monitor X11 setups.
      std::vector<linux_workarea::StrutPartial> struts;
      Atom client_list_atom = XInternAtom(xdisplay, "_NET_CLIENT_LIST", True);
      Atom strut_partial_atom = XInternAtom(xdisplay, "_NET_WM_STRUT_PARTIAL", True);
      Atom strut_atom = XInternAtom(xdisplay, "_NET_WM_STRUT", True);
      if (client_list_atom != 0 && (strut_partial_atom != 0 || strut_atom != 0)) {
        Atom actual_type = 0;
        int actual_format = 0;
        unsigned long nclients = 0;
        unsigned long bytes_after = 0;
        unsigned char* prop = nullptr;
        gdk_x11_display_error_trap_push(gdk_display);
        const int status =
            XGetWindowProperty(xdisplay, root, client_list_atom, 0, 4096, False, XA_WINDOW,
                               &actual_type, &actual_format, &nclients, &bytes_after, &prop);
        const int err = gdk_x11_display_error_trap_pop(gdk_display);
        if (err == 0 && status == Success && prop && actual_format == 32 && nclients > 0) {
          const auto* clients = reinterpret_cast<const ::Window*>(prop);
          std::vector<unsigned long> svals;
          for (unsigned long i = 0; i < nclients; ++i) {
            svals.clear();
            if (read_cardinals(clients[i], strut_partial_atom, 12, svals) && svals.size() >= 12) {
              linux_workarea::StrutPartial sp;
              sp.left = static_cast<double>(svals[0]) / scale;
              sp.right = static_cast<double>(svals[1]) / scale;
              sp.top = static_cast<double>(svals[2]) / scale;
              sp.bottom = static_cast<double>(svals[3]) / scale;
              sp.left_start_y = static_cast<double>(svals[4]) / scale;
              sp.left_end_y = static_cast<double>(svals[5]) / scale;
              sp.right_start_y = static_cast<double>(svals[6]) / scale;
              sp.right_end_y = static_cast<double>(svals[7]) / scale;
              sp.top_start_x = static_cast<double>(svals[8]) / scale;
              sp.top_end_x = static_cast<double>(svals[9]) / scale;
              sp.bottom_start_x = static_cast<double>(svals[10]) / scale;
              sp.bottom_end_x = static_cast<double>(svals[11]) / scale;
              struts.push_back(sp);
            } else if (read_cardinals(clients[i], strut_atom, 4, svals) && svals.size() >= 4) {
              linux_workarea::StrutPartial sp;
              sp.left = static_cast<double>(svals[0]) / scale;
              sp.right = static_cast<double>(svals[1]) / scale;
              sp.top = static_cast<double>(svals[2]) / scale;
              sp.bottom = static_cast<double>(svals[3]) / scale;
              sp.left_start_y = 0.0;
              sp.left_end_y = screen_size.height;
              sp.right_start_y = 0.0;
              sp.right_end_y = screen_size.height;
              sp.top_start_x = 0.0;
              sp.top_end_x = screen_size.width;
              sp.bottom_start_x = 0.0;
              sp.bottom_end_x = screen_size.width;
              struts.push_back(sp);
            }
          }
        }
        if (prop) XFree(prop);
      }

      return linux_workarea::ComputeMonitorWorkArea(monitor_geom, screen_size, net_workarea,
                                                    struts);
    }
  }
#endif
  return monitor_geom;
#else
  gdk_monitor_get_workarea(pimpl_->gdk_monitor_, &workarea);
  return {static_cast<double>(workarea.x), static_cast<double>(workarea.y),
          static_cast<double>(workarea.width), static_cast<double>(workarea.height)};
#endif
}

double Display::GetScaleFactor() const {
  if (!pimpl_->gdk_monitor_ || !GDK_IS_MONITOR(pimpl_->gdk_monitor_))
    return 1.0;
#if NATIVEAPI_GTK4 && GTK_CHECK_VERSION(4, 14, 0)
  const double scale = gdk_monitor_get_scale(pimpl_->gdk_monitor_);
  if (scale > 0.0)
    return scale;
#endif
  const int integer_scale = gdk_monitor_get_scale_factor(pimpl_->gdk_monitor_);
  return integer_scale > 0 ? static_cast<double>(integer_scale) : 1.0;
}

bool Display::IsPrimary() const {
  if (!pimpl_->gdk_monitor_ || !GDK_IS_MONITOR(pimpl_->gdk_monitor_))
    return false;
  GdkDisplay* display = gdk_monitor_get_display(pimpl_->gdk_monitor_);
  if (!display || !GDK_IS_DISPLAY(display))
    return false;
#if NATIVEAPI_GTK4
  GListModel* monitors = gdk_display_get_monitors(display);
  if (!monitors || g_list_model_get_n_items(monitors) == 0)
    return false;
  GdkMonitor* first = GDK_MONITOR(g_list_model_get_item(monitors, 0));
  const bool primary = (first == pimpl_->gdk_monitor_);
  if (first)
    g_object_unref(first);
  return primary;
#else
  GdkMonitor* primary = gdk_display_get_primary_monitor(display);
  if (!primary && gdk_display_get_n_monitors(display) > 0) {
    // Wayland has no notion of a primary monitor; match the first-monitor
    // convention DisplayManager::EnumerateNativeDisplays() uses.
    primary = gdk_display_get_monitor(display, 0);
  }
  return primary != nullptr && primary == pimpl_->gdk_monitor_;
#endif
}

DisplayOrientation Display::GetOrientation() const {
  if (!pimpl_->gdk_monitor_)
    return DisplayOrientation::kPortrait;
  GdkRectangle geometry;
  gdk_monitor_get_geometry(pimpl_->gdk_monitor_, &geometry);
  return (geometry.width > geometry.height) ? DisplayOrientation::kLandscape
                                            : DisplayOrientation::kPortrait;
}

int Display::GetRefreshRate() const {
  if (!pimpl_->gdk_monitor_)
    return 60;
  int refresh_rate = gdk_monitor_get_refresh_rate(pimpl_->gdk_monitor_);
  return refresh_rate > 0 ? refresh_rate / 1000 : 60;  // Convert from millihertz to hertz
}

int Display::GetBitDepth() const {
  return 32;  // Default for modern displays
}

}  // namespace nativeapi