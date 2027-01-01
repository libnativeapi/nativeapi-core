// The Windows screen coordinate space (src/platform/windows/screen_layout_windows.h),
// with monitor layouts that cannot be set up on a test machine.
#include "../src/platform/windows/screen_layout_windows.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace nativeapi;
using namespace nativeapi::screen_layout;

static int failures = 0;

static void Check(bool ok, const std::string& what) {
  if (!ok) {
    std::printf("FAIL %s\n", what.c_str());
    ++failures;
  }
}

static bool Near(double a, double b) {
  return std::fabs(a - b) < 1e-6;
}

static Monitor M(long left, long top, long width, long height, double scale, bool primary = false) {
  return {{left, top, left + width, top + height}, scale, primary, {0, 0, 0, 0}};
}

static std::vector<Monitor> Arranged(std::vector<Monitor> monitors) {
  Arrange(monitors);
  return monitors;
}

static void CheckLogical(const Monitor& m, double x, double y, double width, double height,
                         const std::string& name) {
  Check(Near(m.logical.x, x) && Near(m.logical.y, y) && Near(m.logical.width, width) &&
            Near(m.logical.height, height),
        name + ": logical " + std::to_string(m.logical.x) + "," + std::to_string(m.logical.y) +
            " " + std::to_string(m.logical.width) + "x" + std::to_string(m.logical.height));
}

// Every physical pixel sampled on every monitor survives the trip through
// logical space, and touching monitors neither overlap nor part.
static void CheckSpace(const std::vector<Monitor>& monitors, const std::string& name) {
  for (const auto& m : monitors) {
    for (long y = m.physical.top; y < m.physical.bottom; y += 97) {
      for (long x = m.physical.left; x < m.physical.right; x += 89) {
        const Point logical = PhysicalToLogical(monitors, x, y);
        long px = 0, py = 0;
        LogicalToPhysical(monitors, logical, &px, &py);
        if (px != x || py != y) {
          Check(false, name + ": round trip of " + std::to_string(x) + "," + std::to_string(y) +
                           " came back as " + std::to_string(px) + "," + std::to_string(py));
          return;
        }
      }
    }
  }
  for (size_t i = 0; i < monitors.size(); ++i) {
    for (size_t j = i + 1; j < monitors.size(); ++j) {
      const Rectangle& a = monitors[i].logical;
      const Rectangle& b = monitors[j].logical;
      const double overlap_x = std::fmin(a.x + a.width, b.x + b.width) - std::fmax(a.x, b.x);
      const double overlap_y = std::fmin(a.y + a.height, b.y + b.height) - std::fmax(a.y, b.y);
      Check(!(overlap_x > 1e-6 && overlap_y > 1e-6),
            name + ": monitors " + std::to_string(i) + " and " + std::to_string(j) + " overlap");
    }
  }
}

int main() {
  {
    auto m = Arranged({M(0, 0, 2560, 1440, 1.5, true)});
    CheckLogical(m[0], 0, 0, 2560 / 1.5, 960, "single");
    CheckSpace(m, "single");
  }
  {
    // One factor everywhere: the physical space divided by it, as before.
    auto m = Arranged({M(0, 0, 2560, 1440, 1.5, true), M(2560, -300, 2560, 1440, 1.5)});
    CheckLogical(m[1], 2560 / 1.5, -200, 2560 / 1.5, 960, "same factor");
    CheckSpace(m, "same factor");
  }
  {
    // 150 % primary, 100 % on its right: no gap between them.
    auto m = Arranged({M(0, 0, 2560, 1440, 1.5, true), M(2560, 0, 1920, 1080, 1.0)});
    CheckLogical(m[1], 2560 / 1.5, 0, 1920, 1080, "150 % | 100 %");
    const Point p = PhysicalToLogical(m, 2600, 100);
    Check(Near(p.x, 2560 / 1.5 + 40) && Near(p.y, 100), "150 % | 100 %: point on the right monitor");
    CheckSpace(m, "150 % | 100 %");
  }
  {
    // 150 % primary, 200 % on its right. Dividing by each monitor's own factor
    // put the second one at 960, over the first (0 to 1280).
    auto m = Arranged({M(0, 0, 1920, 1080, 1.5, true), M(1920, 0, 3840, 2160, 2.0)});
    CheckLogical(m[1], 1280, 0, 1920, 1080, "150 % | 200 %");
    CheckSpace(m, "150 % | 200 %");
  }
  {
    auto m = Arranged({M(0, 0, 2560, 1440, 1.5, true), M(-1920, 200, 1920, 1080, 1.0)});
    CheckLogical(m[1], -1920, 200 / 1.5, 1920, 1080, "left, lower");
    CheckSpace(m, "left, lower");
  }
  {
    auto m = Arranged({M(0, 0, 2560, 1440, 1.5, true), M(500, 1440, 1920, 1080, 1.0)});
    CheckLogical(m[1], 500 / 1.5, 960, 1920, 1080, "below, shifted");
    CheckSpace(m, "below, shifted");
  }
  {
    auto m = Arranged({M(0, 0, 1920, 1080, 1.25, true), M(0, -2160, 3840, 2160, 2.0)});
    CheckLogical(m[1], 0, -1080, 1920, 1080, "above");
    CheckSpace(m, "above");
  }
  {
    // A chain: the third monitor is placed against the second.
    auto m = Arranged({M(1920, 0, 3840, 2160, 2.0), M(0, 0, 1920, 1080, 1.0, true),
                       M(5760, 0, 1920, 1080, 1.0)});
    CheckLogical(m[1], 0, 0, 1920, 1080, "chain: primary");
    CheckLogical(m[0], 1920, 0, 1920, 1080, "chain: middle");
    CheckLogical(m[2], 3840, 0, 1920, 1080, "chain: last");
    CheckSpace(m, "chain");
  }
  {
    // Touching none: its physical origin over its own factor.
    auto m = Arranged({M(0, 0, 1920, 1080, 1.0, true), M(4000, 0, 2560, 1440, 2.0)});
    CheckLogical(m[1], 2000, 0, 1280, 720, "apart");
    CheckSpace(m, "apart");
  }
  {
    // Points on no monitor go through the nearest one.
    auto m = Arranged({M(0, 0, 2560, 1440, 1.5, true), M(2560, 0, 1920, 1080, 1.0)});
    const Point below_right = PhysicalToLogical(m, 3000, 1300);
    Check(Near(below_right.x, 2560 / 1.5 + 440) && Near(below_right.y, 1300),
          "off screen: nearest monitor");
    long x = 0, y = 0;
    LogicalToPhysical(m, {-100, -50}, &x, &y);
    Check(x == -150 && y == -75, "off screen: primary's factor to its top left");
  }
  {
    // Windows fractional DPI trio: 125% | 150% | 175% side-by-side.
    auto m = Arranged({M(0, 0, 1920, 1080, 1.25, true), M(1920, 0, 2560, 1440, 1.5),
                       M(4480, 0, 3840, 2160, 1.75)});
    CheckLogical(m[0], 0, 0, 1920 / 1.25, 1080 / 1.25, "125% | 150% | 175%: 125%");
    CheckLogical(m[1], 1920 / 1.25, 0, 2560 / 1.5, 1440 / 1.5, "125% | 150% | 175%: 150%");
    CheckLogical(m[2], 1920 / 1.25 + 2560 / 1.5, 0, 3840 / 1.75, 2160 / 1.75,
                 "125% | 150% | 175%: 175%");
    CheckSpace(m, "125% | 150% | 175%");
  }
  {
    // Negative half-pixel consistency across zero on a 100% primary with a 200% left monitor.
    auto m = Arranged({M(0, 0, 1920, 1080, 1.0, true), M(-3840, 0, 3840, 2160, 2.0)});
    CheckLogical(m[1], -1920, 0, 1920, 1080, "200% left | 100% primary");
    CheckSpace(m, "200% left | 100% primary");
    long x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    LogicalToPhysical(m, {-0.5, -0.5}, &x0, &y0);
    LogicalToPhysical(m, {0.5, 0.5}, &x1, &y1);
    // Consistent half-up rounding on the 200% monitor (-0.5 -> -1px) and 100% primary (+0.5 -> +1px),
    // and translating by +1px on the 100% primary never jumps 2px across zero.
    long zn_x = 0, zn_y = 0, zp_x = 0, zp_y = 0;
    ToPhysical(m[0], {-0.5, -0.5}, &zn_x, &zn_y);
    ToPhysical(m[0], {0.5, 0.5}, &zp_x, &zp_y);
    Check(zn_x == 0 && zn_y == 0 && zp_x == 1 && zp_y == 1,
          "consistent half-up rounding across zero (no 2-pixel jump)");
    Check(x0 == -1 && y0 == -1 && x1 == 1 && y1 == 1, "cross-zero multi-monitor half-pixel");
  }
  std::printf("%s\n", failures ? "FAILED" : "OK");
  return failures ? 1 : 0;
}
