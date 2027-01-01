#include "../src/application.h"
#include "../src/window.h"

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#if GTK_MAJOR_VERSION >= 4 && defined(GDK_WINDOWING_X11)
#include <gdk/x11/gdkx.h>
#endif
#endif

#include <cmath>
#include <iostream>
#include <memory>

using nativeapi::Application;
using nativeapi::EdgeInsets;
using nativeapi::Point;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::WindowDismissRequestedEvent;

namespace {

bool ApproxEqual(double actual, double expected, double tolerance = 1.0) {
  return std::isfinite(actual) && std::fabs(actual - expected) <= tolerance;
}

}  // namespace

int main(int argc, char** argv) {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  WindowDismissRequestedEvent dismiss_ev(17);
  check(dismiss_ev.GetWindowId() == 17 &&
            dismiss_ev.GetTypeName() == "WindowDismissRequestedEvent",
        "WindowDismissRequestedEvent payload");

#if defined(__linux__) && !defined(__ANDROID__)
  if (!GtkTestInit(&argc, &argv)) {
    return failures == 0 ? 77 : 1;
  }
#else
  (void)argc;
  (void)argv;
#endif

  Application::GetInstance();

  auto window = std::make_shared<nativeapi::Window>();
  window->SetContentSize(Size{480.0, 360.0});
  window->SetPosition(Point{120.0, 140.0});

  const Point origin_client{0.0, 0.0};
  const Point probe_client{123.5, 87.25};
  const Point origin_screen = window->ClientToScreen(origin_client);
  const Point probe_screen = window->ClientToScreen(probe_client);
  const Point origin_roundtrip = window->ScreenToClient(origin_screen);
  const Point probe_roundtrip = window->ScreenToClient(probe_screen);

  check(ApproxEqual(origin_roundtrip.x, origin_client.x, 1.0) &&
            ApproxEqual(origin_roundtrip.y, origin_client.y, 1.0),
        "Window ClientToScreen/ScreenToClient round-trip at origin");
  check(ApproxEqual(probe_roundtrip.x, probe_client.x, 1.0) &&
            ApproxEqual(probe_roundtrip.y, probe_client.y, 1.0),
        "Window ClientToScreen/ScreenToClient round-trip at interior point");
  check(ApproxEqual(probe_screen.x - origin_screen.x, probe_client.x, 1.0) &&
            ApproxEqual(probe_screen.y - origin_screen.y, probe_client.y, 1.0),
        "Window ClientToScreen preserves top-left logical delta");

  const EdgeInsets insets = window->GetFrameInsets();
  check(std::isfinite(insets.top) && insets.top >= 0.0 && std::isfinite(insets.right) &&
            insets.right >= 0.0 && std::isfinite(insets.bottom) && insets.bottom >= 0.0 &&
            std::isfinite(insets.left) && insets.left >= 0.0,
        "Window GetFrameInsets returns finite non-negative insets");

  const double scale = window->GetScaleFactor();
  check(std::isfinite(scale) && scale > 0.0,
        "Window GetScaleFactor returns finite positive scale");

  const Point neg_client{-12.5, -7.5};
  const Point neg_screen = window->ClientToScreen(neg_client);
  const Point neg_roundtrip = window->ScreenToClient(neg_screen);
  check(ApproxEqual(neg_roundtrip.x, neg_client.x, 1.0) &&
            ApproxEqual(neg_roundtrip.y, neg_client.y, 1.0),
        "Window ClientToScreen/ScreenToClient round-trip at negative half-pixel point");

  const Rectangle rect_cases[] = {
      {0.0, 0.0, 120.5, 45.25},
      {123.5, 87.25, 210.75, 64.5},
      {-12.5, -7.5, 33.25, 18.75},
  };
  for (const Rectangle& client_rect : rect_cases) {
    const Point expected_screen_origin = window->ClientToScreen(Point{client_rect.x, client_rect.y});
    const Rectangle screen_rect = window->ClientRectToScreen(client_rect);
    check(screen_rect.x == expected_screen_origin.x &&
              screen_rect.y == expected_screen_origin.y &&
              screen_rect.width == client_rect.width &&
              screen_rect.height == client_rect.height,
          "Window ClientRectToScreen matches ClientToScreen origin and preserves size exactly");

    const Point expected_client_origin = window->ScreenToClient(Point{screen_rect.x, screen_rect.y});
    const Rectangle roundtrip_rect = window->ScreenRectToClient(screen_rect);
    check(roundtrip_rect.x == expected_client_origin.x &&
              roundtrip_rect.y == expected_client_origin.y &&
              roundtrip_rect.width == client_rect.width &&
              roundtrip_rect.height == client_rect.height,
          "Window ScreenRectToClient matches ScreenToClient origin and preserves size exactly");
    check(ApproxEqual(roundtrip_rect.x, client_rect.x, 1.0) &&
              ApproxEqual(roundtrip_rect.y, client_rect.y, 1.0),
          "Window ClientRectToScreen/ScreenRectToClient round-trip origin");
  }

  check(!window->IsLightDismiss(), "Window light-dismiss default false");
#if defined(__linux__) && !defined(__ANDROID__) && GTK_MAJOR_VERSION >= 4 && defined(GDK_WINDOWING_X11)
  // In a non-composited X11 session a custom title bar gives GTK a solid
  // resize border. Round trips alone cannot detect an omitted border.
  if (GDK_IS_X11_DISPLAY(gdk_display_get_default())) {
    window->SetTitleBarColors({255, 255, 255, 255}, {0, 0, 0, 255});
    (void)window->GetContentView();
    window->Show();
    GtkWidget* widget = GTK_WIDGET(window->GetNativeObject());
    GtkWidget* child = gtk_window_get_child(GTK_WINDOW(widget));
    for (int i = 0; i < 100 && child && gtk_widget_get_width(child) <= 0; ++i) {
      GtkTestPump();
      g_usleep(5000);
    }
    GtkTestPump();
    GdkSurface* surface = gtk_native_get_surface(GTK_NATIVE(widget));
    check(surface && child && gtk_widget_get_width(child) > 0, "GTK window mapped with content");
    if (surface && child && gtk_widget_has_css_class(widget, "solid-csd")) {
      const auto frame = window->GetFrameInsets();
      const auto client = window->GetContentSize();
      const auto outer = window->GetSize();
      const auto position = window->GetPosition();
      const auto screen = window->ClientToScreen(origin_client);
      double dx = 0, dy = 0;
      graphene_point_t origin{}, point{};
      gtk_native_get_surface_transform(GTK_NATIVE(widget), &dx, &dy);
      check(gtk_widget_compute_point(child, widget, &origin, &point) &&
                ApproxEqual(screen.x - position.x, dx + point.x) &&
                ApproxEqual(screen.y - position.y, dy + point.y),
            "X11 client origin includes the GTK surface transform");
      check(ApproxEqual(frame.left + client.width + frame.right, gdk_surface_get_width(surface)) &&
                ApproxEqual(frame.top + client.height + frame.bottom, gdk_surface_get_height(surface)),
            "X11 content and frame insets span the surface");
      check(ApproxEqual(outer.width, gdk_surface_get_width(surface)) &&
                ApproxEqual(outer.height, gdk_surface_get_height(surface)),
            "X11 solid resize border is part of the outer size");
    }
  }
#endif
  const bool set_ok = window->SetLightDismiss(true);
  check(set_ok && window->IsLightDismiss(), "Window SetLightDismiss(true)");
  const bool clear_ok = window->SetLightDismiss(false);
  check(clear_ok && !window->IsLightDismiss(), "Window SetLightDismiss(false)");

  window->Close();
  check(window->GetScaleFactor() == 1.0, "Closed window GetScaleFactor returns 1.0");
  {
    const Rectangle closed_rect{12.5, -4.25, 88.75, 42.5};
    const Point closed_screen_pt = window->ClientToScreen(Point{closed_rect.x, closed_rect.y});
    const Rectangle closed_screen_rect = window->ClientRectToScreen(closed_rect);
    check(closed_screen_rect.x == closed_screen_pt.x &&
              closed_screen_rect.y == closed_screen_pt.y &&
              closed_screen_rect.width == closed_rect.width &&
              closed_screen_rect.height == closed_rect.height,
          "Closed window ClientRectToScreen matches ClientToScreen and preserves size");

    const Point closed_client_pt = window->ScreenToClient(Point{closed_rect.x, closed_rect.y});
    const Rectangle closed_client_rect = window->ScreenRectToClient(closed_rect);
    check(closed_client_rect.x == closed_client_pt.x &&
              closed_client_rect.y == closed_client_pt.y &&
              closed_client_rect.width == closed_rect.width &&
              closed_client_rect.height == closed_rect.height,
          "Closed window ScreenRectToClient matches ScreenToClient and preserves size");
  }

  if (failures == 0) {
    std::cout << "window_geometry_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
