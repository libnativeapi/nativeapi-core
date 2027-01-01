#include <cmath>
#include <cstdio>

#include "../src/capi/window_c.h"
#include "../src/platform/linux/workarea_utils_linux.h"
#include "../src/window.h"

using namespace nativeapi;
using namespace nativeapi::linux_workarea;

#define CHECK(cond)                                            \
  do {                                                         \
    if (!(cond)) {                                             \
      fprintf(stderr, "Failure at %d: %s\n", __LINE__, #cond); \
      return 1;                                                \
    }                                                          \
  } while (0)

static bool Approx(double a, double b) {
  return std::fabs(a - b) < 1e-6;
}

int main() {
  // 1. Wayland / fallback (no _NET_WORKAREA, no struts): returns full monitor geometry.
  {
    const Rectangle mon{0, 0, 1920, 1080};
    const Rectangle wa = ComputeMonitorWorkArea(mon, {1920, 1080}, std::nullopt, {});
    CHECK(Approx(wa.x, 0) && Approx(wa.y, 0) && Approx(wa.width, 1920) && Approx(wa.height, 1080));
  }

  // 2. Single monitor with GNOME Shell top bar via _NET_WORKAREA (32px top bar).
  {
    const Rectangle mon{0, 0, 1920, 1080};
    const Rectangle net_wa{0, 32, 1920, 1048};
    const Rectangle wa = ComputeMonitorWorkArea(mon, {1920, 1080}, net_wa, {});
    CHECK(Approx(wa.x, 0) && Approx(wa.y, 32) && Approx(wa.width, 1920) && Approx(wa.height, 1048));
  }

  // 3. Dual monitor: left monitor has a 32px top bar + 48px left dock; right monitor has a 40px
  // bottom panel only. Partial struts apply strictly to the monitor their span overlaps.
  {
    const Size screen{3840, 1080};
    const Rectangle left_mon{0, 0, 1920, 1080};
    const Rectangle right_mon{1920, 0, 1920, 1080};

    StrutPartial top_bar{};
    top_bar.top = 32;
    top_bar.top_start_x = 0;
    top_bar.top_end_x = 1919;

    StrutPartial left_dock{};
    left_dock.left = 48;
    left_dock.left_start_y = 32;
    left_dock.left_end_y = 1079;

    StrutPartial right_bottom{};
    right_bottom.bottom = 40;
    right_bottom.bottom_start_x = 1920;
    right_bottom.bottom_end_x = 3839;

    const std::vector<StrutPartial> struts{top_bar, left_dock, right_bottom};

    const Rectangle left_wa = ComputeMonitorWorkArea(left_mon, screen, std::nullopt, struts);
    CHECK(Approx(left_wa.x, 48) && Approx(left_wa.y, 32) && Approx(left_wa.width, 1872) &&
          Approx(left_wa.height, 1048));

    const Rectangle right_wa = ComputeMonitorWorkArea(right_mon, screen, std::nullopt, struts);
    CHECK(Approx(right_wa.x, 1920) && Approx(right_wa.y, 0) && Approx(right_wa.width, 1920) &&
          Approx(right_wa.height, 1040));
  }

  // 4. Non-overlapping _NET_WORKAREA (e.g. broken WM reporting primary only) must not zero out
  // a secondary monitor's work area.
  {
    const Rectangle right_mon{1920, 0, 1920, 1080};
    const Rectangle primary_only_wa{0, 32, 1920, 1048};
    const Rectangle wa = ComputeMonitorWorkArea(right_mon, {3840, 1080}, primary_only_wa, {});
    CHECK(Approx(wa.x, 1920) && Approx(wa.y, 0) && Approx(wa.width, 1920) &&
          Approx(wa.height, 1080));
  }

  // 5. Window::IsPositioningSupported() matches C ABI on every platform.
  CHECK(Window::IsPositioningSupported() == native_window_is_positioning_supported());
#if defined(__APPLE__) && !defined(TARGET_OS_IPHONE)
  CHECK(Window::IsPositioningSupported());
#elif defined(_WIN32)
  CHECK(Window::IsPositioningSupported());
#elif defined(__wasi__)
  CHECK(!Window::IsPositioningSupported());
#endif

  return 0;
}
