#include "../src/application.h"
#include "../src/window.h"

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#endif

#include <cmath>
#include <iostream>
#include <memory>

using nativeapi::Application;
using nativeapi::EdgeInsets;
using nativeapi::Point;
using nativeapi::Size;
using nativeapi::Window;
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

  auto window = std::make_shared<Window>();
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

  check(!window->IsLightDismiss(), "Window light-dismiss default false");
  const bool set_ok = window->SetLightDismiss(true);
  check(set_ok && window->IsLightDismiss(), "Window SetLightDismiss(true)");
  const bool clear_ok = window->SetLightDismiss(false);
  check(clear_ok && !window->IsLightDismiss(), "Window SetLightDismiss(false)");

  window->Close();

  if (failures == 0) {
    std::cout << "window_geometry_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
