#include "../../window_drag_session.h"

#include "gtk_x11_compat_linux.h"

namespace nativeapi {

class WindowDragSession::Impl {
 public:
  // The X server reports the primary button as released for a moment after a press
  // that also moves the keyboard focus — 10 to 20 ms on GNOME 46 through Xwayland,
  // measured 2026-09-18. A session started by such a press (a tear-off recognized from
  // a focus change) would end on its first tick, so a released button is only believed
  // once the button has been seen down, or once that moment has passed.
  static constexpr gint64 kButtonSettleUs = 60 * 1000;

  guint timer_source_id_ = 0;
  gint64 ticking_since_us_ = 0;
  bool seen_button_down_ = false;

  static gboolean OnTimer(gpointer user_data) {
    static_cast<WindowDragSession*>(user_data)->HandleTick();
    return G_SOURCE_CONTINUE;
  }
};

bool WindowDragSession::IsRecommendedForCapturedGesture() {
  return false;
}

WindowDragSession::WindowDragSession() : pimpl_(std::make_unique<Impl>()) {}

WindowDragSession::~WindowDragSession() {
  active_ = false;
  StopTicking();
}

void WindowDragSession::StartTicking() {
  if (pimpl_->timer_source_id_ != 0) {
    return;
  }
  pimpl_->ticking_since_us_ = g_get_monotonic_time();
  pimpl_->seen_button_down_ = false;
  pimpl_->timer_source_id_ = g_timeout_add(8, &Impl::OnTimer, this);
}

void WindowDragSession::StopTicking() {
  if (pimpl_->timer_source_id_ == 0) {
    return;
  }
  // Safe from inside OnTimer: the source is destroyed once the callback returns.
  g_source_remove(pimpl_->timer_source_id_);
  pimpl_->timer_source_id_ = 0;
  pimpl_->ticking_since_us_ = 0;
}

bool WindowDragSession::QueryPointer(Point& position, bool& primary_button_down) const {
  GdkDisplay* display = gdk_display_get_default();
  if (!display) {
    return false;
  }
#ifdef GDK_WINDOWING_WAYLAND
  // A Wayland client is not told where the pointer is, whether a button is held
  // outside its own surfaces, or where its windows are — and it cannot move them.
  // Nothing here can be made to work, so the session refuses to start rather than
  // following a cursor that always reads (0, 0). An app that needs this on a Wayland
  // session runs under Xwayland (GDK_BACKEND=x11).
  if (GDK_IS_WAYLAND_DISPLAY(display)) {
    return false;
  }
#endif
#if NATIVEAPI_GTK4
  bool button_down = false;
#ifdef GDK_WINDOWING_X11
  if (!GDK_IS_X11_DISPLAY(display)) {
    return false;
  }
  ::Display* xdisplay = gdk_x11_display_get_xdisplay(display);
  if (!xdisplay) {
    return false;
  }
  ::Window root = DefaultRootWindow(xdisplay);
  ::Window root_ret = 0;
  ::Window child_ret = 0;
  int root_x = 0;
  int root_y = 0;
  int win_x = 0;
  int win_y = 0;
  unsigned int mask = 0;
  if (!XQueryPointer(xdisplay, root, &root_ret, &child_ret, &root_x, &root_y, &win_x, &win_y,
                     &mask)) {
    return false;
  }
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
      if (lx >= geom.x && lx < geom.x + geom.width && ly >= geom.y && ly < geom.y + geom.height) {
        scale = eff_s;
        g_object_unref(monitor);
        break;
      }
      g_object_unref(monitor);
    }
  }
  position = {static_cast<double>(root_x) / scale, static_cast<double>(root_y) / scale};
  button_down = (mask & Button1Mask) != 0;
#else
  return false;
#endif
#else
  GdkSeat* seat = gdk_display_get_default_seat(display);
  GdkDevice* pointer = seat ? gdk_seat_get_pointer(seat) : nullptr;
  GdkWindow* root = gdk_get_default_root_window();
  if (!pointer || !root) {
    return false;
  }

  // Relative to the root window this is the global position and button state on X11.
  gint x = 0;
  gint y = 0;
  GdkModifierType mask = static_cast<GdkModifierType>(0);
  gdk_window_get_device_position(root, pointer, &x, &y, &mask);
  position = {static_cast<double>(x), static_cast<double>(y)};

  bool button_down = (mask & GDK_BUTTON1_MASK) != 0;
#endif
  if (button_down) {
    pimpl_->seen_button_down_ = true;
  } else if (!pimpl_->seen_button_down_ && pimpl_->ticking_since_us_ != 0 &&
             g_get_monotonic_time() - pimpl_->ticking_since_us_ < Impl::kButtonSettleUs) {
    button_down = true;  // too early to believe it, see kButtonSettleUs
  }
  primary_button_down = button_down;
  return true;
}

void WindowDragSession::MoveWindow(Window& window, Point cursor_position) const {
  const gint x = static_cast<gint>(cursor_position.x - anchor_.x);
  const gint y = static_cast<gint>(cursor_position.y - anchor_.y);
#if NATIVEAPI_GTK4
  window.SetPosition({static_cast<double>(x), static_cast<double>(y)});
#else
  GtkWidget* widget = static_cast<GtkWidget*>(window.GetNativeObject());
  if (widget && GTK_IS_WINDOW(widget)) {
    // gtk_window_move() positions the frame, including decorations, which is
    // what the anchor is relative to.
    gtk_window_move(GTK_WINDOW(widget), x, y);
    return;
  }
  window.SetPosition({static_cast<double>(x), static_cast<double>(y)});
#endif
}

}  // namespace nativeapi
