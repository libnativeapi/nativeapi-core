// clang-format off
#include <windows.h>
// clang-format on

#include "../../system_typography_impl.h"
#include "string_utils_windows.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

namespace nativeapi {

namespace {

double QuerySystemDisplayScale() {
  HMODULE user32 = GetModuleHandleW(L"user32.dll");
  if (user32) {
    using GetDpiForSystemFn = UINT(WINAPI*)();
    auto fn = reinterpret_cast<GetDpiForSystemFn>(GetProcAddress(user32, "GetDpiForSystem"));
    if (fn) {
      const UINT dpi = fn();
      if (dpi > 0) {
        return static_cast<double>(dpi) / 96.0;
      }
    }
  }
  HDC hdc = GetDC(nullptr);
  if (hdc) {
    const int dpi = GetDeviceCaps(hdc, LOGPIXELSY);
    ReleaseDC(nullptr, hdc);
    if (dpi > 0) {
      return static_cast<double>(dpi) / 96.0;
    }
  }
  return 1.0;
}

double QueryWindowsTextScaleFactor() {
  DWORD value = 100;
  DWORD size = sizeof(value);
  if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Accessibility", L"TextScaleFactor",
                   RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS &&
      value >= 50 && value <= 400) {
    return static_cast<double>(value) / 100.0;
  }
  return 1.0;
}

ControlSizingMetrics MakeScaledTier(ControlSize tier,
                                    bool is_native,
                                    double base_font,
                                    double base_height,
                                    double font_ratio,
                                    double height_ratio) {
  ControlSizingMetrics m{};
  m.control_size = tier;
  m.is_native_tier = is_native;
  m.font_size = std::round(base_font * font_ratio * 2.0) / 2.0;
  m.standard_height = std::round(base_height * height_ratio);
  m.min_height = (std::max)(16.0, std::round(m.standard_height * 0.85));
  return m;
}

constexpr wchar_t kTypographyWindowClass[] = L"NativeApiSystemTypographyMonitor";

}  // namespace

struct SystemTypography::Impl::Platform {
  std::atomic<bool> running{false};
  std::thread monitor_thread;
  std::atomic<HWND> hwnd{nullptr};

  static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == WM_NCCREATE) {
      auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
      return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    if (msg == WM_SETTINGCHANGE || msg == WM_DPICHANGED || msg == WM_DISPLAYCHANGE) {
      auto* impl = reinterpret_cast<SystemTypography::Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
      if (impl) {
        impl->NotifyPlatformChanged();
      }
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
  }

  void Start(SystemTypography::Impl* impl) {
    if (running.exchange(true)) {
      return;
    }
    monitor_thread = std::thread([this, impl]() {
      WNDCLASSEXW wc{};
      wc.cbSize = sizeof(wc);
      wc.lpfnWndProc = WndProc;
      wc.hInstance = GetModuleHandleW(nullptr);
      wc.lpszClassName = kTypographyWindowClass;
      RegisterClassExW(&wc);

      HWND w = CreateWindowExW(0, kTypographyWindowClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
                               nullptr, wc.hInstance, impl);
      hwnd.store(w, std::memory_order_release);
      if (!w) {
        running.store(false);
        return;
      }

      MSG msg{};
      while (running.load(std::memory_order_acquire) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
      if (IsWindow(w)) {
        DestroyWindow(w);
      }
      hwnd.store(nullptr, std::memory_order_release);
    });
  }

  void Stop() {
    if (!running.exchange(false)) {
      return;
    }
    HWND w = hwnd.load(std::memory_order_acquire);
    if (w && IsWindow(w)) {
      PostMessageW(w, WM_QUIT, 0, 0);
    }
    if (monitor_thread.joinable()) {
      monitor_thread.join();
    }
  }

  ~Platform() { Stop(); }
};

SystemTypography::Impl::Impl(SystemTypography* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

SystemTypography::Impl::~Impl() {
  StopNativeListening();
}

bool SystemTypography::Impl::IsNativeSupported() {
  return true;
}

bool SystemTypography::Impl::QueryNativeTypography(NativeTypographyData& out_data) {
  const double display_scale = QuerySystemDisplayScale();
  const double text_scale = QueryWindowsTextScaleFactor();

  NONCLIENTMETRICSW ncm{};
  ncm.cbSize = sizeof(NONCLIENTMETRICSW);
  const bool got_ncm =
      SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(NONCLIENTMETRICSW), &ncm, 0) != FALSE;

  std::string family = "Segoe UI";
  double base_dips = 14.0;
  int weight = 400;
  bool italic = false;

  if (got_ncm) {
    if (ncm.lfMessageFont.lfFaceName[0] != L'\0') {
      const std::string parsed = WStringToString(ncm.lfMessageFont.lfFaceName);
      if (!parsed.empty()) {
        family = parsed;
      }
    }
    if (ncm.lfMessageFont.lfHeight != 0) {
      const double dips = std::abs(static_cast<double>(ncm.lfMessageFont.lfHeight)) / display_scale;
      if (dips > 0.0) {
        base_dips = dips;
      }
    }
    if (ncm.lfMessageFont.lfWeight > 0) {
      weight = (std::clamp)(static_cast<int>(ncm.lfMessageFont.lfWeight), 100, 900);
    }
    italic = ncm.lfMessageFont.lfItalic != 0;
  }

  const double effective_body_size = std::round(base_dips * text_scale * 2.0) / 2.0;

  out_data.snapshot.valid = true;
  out_data.snapshot.body_font = SystemFontInfo{family, effective_body_size, weight, italic};
  out_data.snapshot.label_font =
      SystemFontInfo{family, (std::max)(10.0, effective_body_size - 2.0), weight, italic};
  out_data.snapshot.monospace_font = SystemFontInfo{"Consolas", effective_body_size, 400, false};
  out_data.snapshot.text_scale_factor = text_scale;
  out_data.snapshot.display_scale_factor = display_scale;

  const double regular_height = (std::max)(32.0, std::round(effective_body_size * 2.28));
  out_data.control_sizing[ControlSizeToIndex(ControlSize::Regular)] =
      MakeScaledTier(ControlSize::Regular, true, effective_body_size, regular_height, 1.0, 1.0);
  out_data.control_sizing[ControlSizeToIndex(ControlSize::Mini)] =
      MakeScaledTier(ControlSize::Mini, false, effective_body_size, regular_height, 0.78, 0.68);
  out_data.control_sizing[ControlSizeToIndex(ControlSize::Small)] =
      MakeScaledTier(ControlSize::Small, false, effective_body_size, regular_height, 0.88, 0.82);
  out_data.control_sizing[ControlSizeToIndex(ControlSize::Large)] =
      MakeScaledTier(ControlSize::Large, false, effective_body_size, regular_height, 1.15, 1.2);
  out_data.control_sizing[ControlSizeToIndex(ControlSize::ExtraLarge)] =
      MakeScaledTier(ControlSize::ExtraLarge, false, effective_body_size, regular_height, 1.3, 1.4);

  out_data.supported_control_sizes = {ControlSize::Regular};
  return true;
}

void SystemTypography::Impl::StartNativeListening() {
  if (platform) {
    platform->Start(this);
  }
}

void SystemTypography::Impl::StopNativeListening() {
  if (platform) {
    platform->Stop();
  }
}

}  // namespace nativeapi
