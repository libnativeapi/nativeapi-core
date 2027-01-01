#include "dpi_utils_windows.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "../../pixel_rounding.h"
#include "screen_layout_windows.h"

namespace nativeapi {

// Internal: per-monitor DPI via Shcore when available
double GetScaleFactorForMonitor(HMONITOR hmonitor) {
  if (!hmonitor)
    return 1.0;
  typedef HRESULT(WINAPI * GetDpiForMonitorFunc)(HMONITOR, int, UINT*, UINT*);
  static const GetDpiForMonitorFunc pGetDpiForMonitor = []() -> GetDpiForMonitorFunc {
    HMODULE hShcore = LoadLibraryW(L"Shcore.dll");
    return hShcore ? reinterpret_cast<GetDpiForMonitorFunc>(
                         GetProcAddress(hShcore, "GetDpiForMonitor"))
                   : nullptr;
  }();
  if (pGetDpiForMonitor) {
    UINT dpiX = 96, dpiY = 96;
    if (SUCCEEDED(pGetDpiForMonitor(hmonitor, 0 /* MDT_EFFECTIVE_DPI */, &dpiX, &dpiY))) {
      return static_cast<double>(dpiX) / 96.0;
    }
  }
  return 1.0;
}

double GetScaleFactorForWindow(HWND hwnd) {
  if (hwnd) {
    // Prefer GetDpiForWindow if available
    typedef UINT(WINAPI * GetDpiForWindowFunc)(HWND);
    static const GetDpiForWindowFunc pGetDpiForWindow = []() -> GetDpiForWindowFunc {
      HMODULE hUser32 = LoadLibraryW(L"user32.dll");
      return hUser32 ? reinterpret_cast<GetDpiForWindowFunc>(
                           GetProcAddress(hUser32, "GetDpiForWindow"))
                     : nullptr;
    }();
    if (pGetDpiForWindow) {
      UINT dpi = pGetDpiForWindow(hwnd);
      if (dpi > 0) {
        return static_cast<double>(dpi) / 96.0;
      }
    }

    // Fallback: per-monitor DPI
    HMONITOR hmonitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    double monitor_scale = GetScaleFactorForMonitor(hmonitor);
    if (monitor_scale > 0.0)
      return monitor_scale;
  }

  // Fallback: system DPI
  HDC hdc = GetDC(nullptr);
  if (hdc) {
    int dpiX = GetDeviceCaps(hdc, LOGPIXELSX);
    ReleaseDC(nullptr, hdc);
    if (dpiX > 0) {
      return static_cast<double>(dpiX) / 96.0;
    }
  }
  return 1.0;
}

namespace {

struct LaidOutMonitor {
  HMONITOR handle;
  RECT work;
};

struct CachedScreenLayout {
  std::vector<screen_layout::Monitor> monitors;
  std::vector<LaidOutMonitor> handles;
};

std::mutex g_layout_mutex;
std::shared_ptr<const CachedScreenLayout> g_cached_layout;
ULONGLONG g_cached_layout_tick = 0;
uint64_t g_cached_layout_epoch = 0;
std::atomic<uint64_t> g_layout_epoch{1};
constexpr ULONGLONG kLayoutCacheTtlMs = 250;

// Returns a cached snapshot of the multi-monitor layout, refreshed on explicit
// invalidation (WM_DISPLAYCHANGE / WM_DPICHANGED) or after a short TTL so
// high-frequency drag/hit-test loops do not call EnumDisplayMonitors() per point.
std::shared_ptr<const CachedScreenLayout> CurrentLayout() {
  const uint64_t epoch = g_layout_epoch.load(std::memory_order_acquire);
  const ULONGLONG now = GetTickCount64();
  {
    std::lock_guard<std::mutex> lock(g_layout_mutex);
    if (g_cached_layout && g_cached_layout_epoch == epoch &&
        (now - g_cached_layout_tick) < kLayoutCacheTtlMs) {
      return g_cached_layout;
    }
  }

  auto fresh = std::make_shared<CachedScreenLayout>();
  EnumDisplayMonitors(
      nullptr, nullptr,
      [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
        auto* c = reinterpret_cast<CachedScreenLayout*>(data);
        MONITORINFO info = {sizeof(info)};
        if (!GetMonitorInfoW(monitor, &info))
          return TRUE;
        const RECT& r = info.rcMonitor;
        c->monitors.push_back({{r.left, r.top, r.right, r.bottom},
                               GetScaleFactorForMonitor(monitor),
                               (info.dwFlags & MONITORINFOF_PRIMARY) != 0,
                               {0, 0, 0, 0}});
        c->handles.push_back({monitor, info.rcWork});
        return TRUE;
      },
      reinterpret_cast<LPARAM>(fresh.get()));
  screen_layout::Arrange(fresh->monitors);

  {
    std::lock_guard<std::mutex> lock(g_layout_mutex);
    if (g_layout_epoch.load(std::memory_order_acquire) == epoch) {
      g_cached_layout = fresh;
      g_cached_layout_tick = now;
      g_cached_layout_epoch = epoch;
    }
  }
  return fresh;
}

double SafeScale(double scale) {
  return pixel_rounding::SafeScaleFactor(scale);
}

}  // namespace

void InvalidateScreenLayoutCache() {
  g_layout_epoch.fetch_add(1, std::memory_order_release);
}

Point PhysicalToLogicalPoint(POINT point) {
  const auto layout = CurrentLayout();
  return screen_layout::PhysicalToLogical(layout->monitors, point.x, point.y);
}

POINT LogicalToPhysicalPoint(Point point) {
  const auto layout = CurrentLayout();
  long x = 0, y = 0;
  screen_layout::LogicalToPhysical(layout->monitors, point, &x, &y);
  return {x, y};
}

Rectangle PhysicalToLogicalRect(const RECT& rect, double scale) {
  const Point origin = PhysicalToLogicalPoint({rect.left, rect.top});
  scale = SafeScale(scale);
  return {origin.x, origin.y, (rect.right - rect.left) / scale, (rect.bottom - rect.top) / scale};
}

RECT LogicalToPhysicalRect(Rectangle bounds) {
  const auto layout = CurrentLayout();
  long ox = 0, oy = 0;
  screen_layout::LogicalToPhysical(layout->monitors, {bounds.x, bounds.y}, &ox, &oy);
  const POINT origin{ox, oy};
  const screen_layout::Monitor* origin_monitor =
      screen_layout::MonitorAtLogical(layout->monitors, {bounds.x, bounds.y});

  auto sized = [&](double scale, const screen_layout::Monitor* mon) {
    scale = SafeScale(scale);
    if (mon && bounds.width >= 0.0 && bounds.height >= 0.0) {
      long rx = ox, by = oy;
      screen_layout::ToPhysical(*mon, {bounds.x + bounds.width, bounds.y + bounds.height}, &rx,
                                &by);
      if (rx < ox) rx = ox;
      if (by < oy) by = oy;
      return RECT{ox, oy, rx, by};
    }
    const long w = pixel_rounding::SnapSizeToPixels(bounds.width, scale);
    const long h = pixel_rounding::SnapSizeToPixels(bounds.height, scale);
    return RECT{ox, oy, ox + w, oy + h};
  };

  const double at_origin =
      GetScaleFactorForMonitor(MonitorFromPoint(origin, MONITOR_DEFAULTTONEAREST));
  RECT rect = sized(at_origin, origin_monitor);
  const double landing = GetScaleFactorForMonitor(MonitorFromRect(&rect, MONITOR_DEFAULTTONEAREST));
  return landing == at_origin ? rect : sized(landing, nullptr);
}

bool GetMonitorLogicalRects(HMONITOR monitor, Rectangle* bounds, Rectangle* work_area) {
  const auto layout = CurrentLayout();
  for (size_t i = 0; i < layout->monitors.size(); ++i) {
    if (layout->handles[i].handle != monitor)
      continue;
    const auto& m = layout->monitors[i];
    if (bounds)
      *bounds = m.logical;
    if (work_area) {
      const RECT& w = layout->handles[i].work;
      const double s = SafeScale(m.scale);
      *work_area = {m.logical.x + (w.left - m.physical.left) / s,
                    m.logical.y + (w.top - m.physical.top) / s, (w.right - w.left) / s,
                    (w.bottom - w.top) / s};
    }
    return true;
  }
  return false;
}

}  // namespace nativeapi
