// Regression test for libnativeapi/nativeapi#217:
// A standard Win32/Flutter window with TitleBarStyle::Hidden and a translucent
// background (e.g. WindowOptions(titleBarStyle: TitleBarStyle.hidden,
// backgroundColor: Colors.transparent)) must keep the Windows 11 DWM border on
// all edges and rounded corners rather than forcing DWMWA_BORDER_COLOR to
// DWMWA_COLOR_NONE (0xFFFFFFFE). Only frameless / non-compositor windows (and
// transparent WS_EX_NOREDIRECTIONBITMAP WinUI 3 popups) should suppress the
// DWM border.

#include <windows.h>
#include <dwmapi.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../src/window.h"

#pragma comment(lib, "dwmapi.lib")

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) {
    ++g_failures;
  }
}

void PumpFor(DWORD ms) {
  const ULONGLONG end = GetTickCount64() + ms;
  MSG msg = {};
  while (true) {
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    if (GetTickCount64() >= end) {
      break;
    }
    Sleep(5);
  }
}

HWND g_child = nullptr;
HBRUSH g_interior_brush = nullptr;

LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_SIZE && g_child) {
    RECT cr = {};
    GetClientRect(hwnd, &cr);
    MoveWindow(g_child, 0, 0, cr.right - cr.left, cr.bottom - cr.top, TRUE);
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

void FillOpaqueDark(HDC hdc, const RECT& r) {
  const int w = r.right - r.left;
  const int h = r.bottom - r.top;
  if (w <= 0 || h <= 0) return;
  BITMAPINFO bi = {};
  bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
  bi.bmiHeader.biWidth = 1;
  bi.bmiHeader.biHeight = -1;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  // BGRA = (20, 20, 28, 255) -> opaque RGB(28, 20, 20)
  const uint32_t pixel = 0xFF1C1414u;
  StretchDIBits(hdc, r.left, r.top, w, h, 0, 0, 1, 1, &pixel, &bi, DIB_RGB_COLORS, SRCCOPY);
}

LRESULT CALLBACK ChildProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_ERASEBKGND) {
    RECT cr = {};
    GetClientRect(hwnd, &cr);
    FillOpaqueDark(reinterpret_cast<HDC>(wp), cr);
    return 1;
  }
  if (msg == WM_PAINT) {
    PAINTSTRUCT ps = {};
    HDC hdc = BeginPaint(hwnd, &ps);
    FillOpaqueDark(hdc, ps.rcPaint);
    EndPaint(hwnd, &ps);
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

struct BorderSample {
  bool capture_valid = false;
  int top_hits = 0;
  int right_hits = 0;
  int bottom_hits = 0;
  int bl_corner_hits = 0;
  int br_corner_hits = 0;
};

int ColorDist(int r1, int g1, int b1, int r2, int g2, int b2) {
  return std::abs(r1 - r2) + std::abs(g1 - g2) + std::abs(b1 - b2);
}

// A visible Windows 11 DWM border over dark backdrop (10,14,20) and dark
// interior (28,20,20) is noticeably brighter than both (e.g. default gray ring
// ~(52,54,58) or accent color), never black/shadow pixels.
bool IsBorderPixel(uint8_t r, uint8_t g, uint8_t b) {
  const int max_ch = (std::max)((std::max)(static_cast<int>(r), static_cast<int>(g)),
                                static_cast<int>(b));
  const int dist_bg = ColorDist(r, g, b, 10, 14, 20);
  const int dist_in = ColorDist(r, g, b, 28, 20, 20);
  return max_ch >= 42 && dist_bg >= 30 && dist_in >= 30;
}

BorderSample SampleBorder(HWND hwnd) {
  BorderSample out;
  RECT ext = {};
  if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &ext, sizeof(ext)))) {
    return out;
  }
  const int w = ext.right - ext.left;
  const int h = ext.bottom - ext.top;
  if (w < 60 || h < 60) {
    return out;
  }
  const int pad = 4;
  const int cap_w = w + pad * 2;
  const int cap_h = h + pad * 2;

  HDC sdc = GetDC(nullptr);
  if (!sdc) return out;
  HDC mdc = CreateCompatibleDC(sdc);
  BITMAPINFO bi = {};
  bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
  bi.bmiHeader.biWidth = cap_w;
  bi.bmiHeader.biHeight = -cap_h;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!bmp || !bits) {
    if (bmp) DeleteObject(bmp);
    DeleteDC(mdc);
    ReleaseDC(nullptr, sdc);
    return out;
  }
  HGDIOBJ old = SelectObject(mdc, bmp);
  BitBlt(mdc, 0, 0, cap_w, cap_h, sdc, ext.left - pad, ext.top - pad, SRCCOPY);
  std::vector<uint8_t> px(static_cast<size_t>(cap_w * cap_h * 4));
  std::memcpy(px.data(), bits, px.size());
  SelectObject(mdc, old);
  DeleteObject(bmp);
  DeleteDC(mdc);
  ReleaseDC(nullptr, sdc);

  auto at = [&](int x, int y, uint8_t& r, uint8_t& g, uint8_t& b) {
    const uint8_t* p = &px[static_cast<size_t>((y * cap_w + x) * 4)];
    r = p[2];
    g = p[1];
    b = p[0];
  };

  // Verify the capture actually sees our dark backdrop outside the window
  // (non-interactive Session 0 captures all zeros).
  uint8_t br = 0, bgc = 0, bb = 0;
  at(0, 0, br, bgc, bb);
  if (ColorDist(br, bgc, bb, 10, 14, 20) > 15) {
    return out;
  }
  out.capture_valid = true;

  for (int x = 24; x < w - 24; ++x) {
    for (int y = pad - 1; y <= pad + 3; ++y) {
      uint8_t r, g, b;
      at(pad + x, y, r, g, b);
      if (IsBorderPixel(r, g, b)) {
        ++out.top_hits;
        break;
      }
    }
  }
  for (int y = 24; y < h - 24; ++y) {
    for (int x = pad + w - 4; x <= pad + w + 1; ++x) {
      uint8_t r, g, b;
      at(x, pad + y, r, g, b);
      if (IsBorderPixel(r, g, b)) {
        ++out.right_hits;
        break;
      }
    }
  }
  for (int x = 24; x < w - 24; ++x) {
    for (int y = pad + h - 4; y <= pad + h + 1; ++y) {
      uint8_t r, g, b;
      at(pad + x, y, r, g, b);
      if (IsBorderPixel(r, g, b)) {
        ++out.bottom_hits;
        break;
      }
    }
  }
  for (int d = 0; d < 12; ++d) {
    uint8_t r, g, b;
    at(pad + w - 1 - d, pad + h - 1 - d, r, g, b);
    if (IsBorderPixel(r, g, b)) ++out.br_corner_hits;
    at(pad + d, pad + h - 1 - d, r, g, b);
    if (IsBorderPixel(r, g, b)) ++out.bl_corner_hits;
  }
  return out;
}

DWORD WindowsBuildNumber() {
  using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
  HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
  auto fn = ntdll ? reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"))
                  : nullptr;
  RTL_OSVERSIONINFOW info = {};
  info.dwOSVersionInfoSize = sizeof(info);
  if (!fn || fn(&info) != 0) return 0;
  return info.dwBuildNumber;
}

}  // namespace

int main() {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

  if (WindowsBuildNumber() < 22000) {
    std::printf("SKIP Windows 11 DWM border test requires build >= 22000\n");
    return 77;
  }

  HINSTANCE hinst = GetModuleHandleW(nullptr);
  g_interior_brush = CreateSolidBrush(RGB(28, 20, 20));
  HBRUSH bg_brush = CreateSolidBrush(RGB(10, 14, 20));

  WNDCLASSW bg_wc = {};
  bg_wc.lpfnWndProc = DefWindowProcW;
  bg_wc.hInstance = hinst;
  bg_wc.hbrBackground = bg_brush;
  bg_wc.lpszClassName = L"NativeApiBorderTestBg";
  RegisterClassW(&bg_wc);

  WNDCLASSW host_wc = {};
  host_wc.lpfnWndProc = HostProc;
  host_wc.hInstance = hinst;
  host_wc.hbrBackground = g_interior_brush;
  host_wc.lpszClassName = L"NativeApiBorderTestHost";
  RegisterClassW(&host_wc);

  WNDCLASSW child_wc = {};
  child_wc.lpfnWndProc = ChildProc;
  child_wc.hInstance = hinst;
  child_wc.hbrBackground = g_interior_brush;
  child_wc.lpszClassName = L"NativeApiBorderTestChild";
  RegisterClassW(&child_wc);

  HWND bg = CreateWindowExW(WS_EX_TOPMOST, bg_wc.lpszClassName, L"", WS_POPUP | WS_VISIBLE,
                            80, 80, 520, 380, nullptr, nullptr, hinst, nullptr);
  HWND hwnd = CreateWindowExW(WS_EX_TOPMOST, host_wc.lpszClassName, L"Border Test",
                              WS_OVERLAPPEDWINDOW, 140, 120, 360, 240, nullptr, nullptr, hinst,
                              nullptr);
  Check(hwnd != nullptr, "created test window");
  if (!hwnd) return 1;

  RECT cr = {};
  GetClientRect(hwnd, &cr);
  g_child = CreateWindowExW(0, child_wc.lpszClassName, L"", WS_CHILD | WS_VISIBLE, 0, 0,
                            cr.right - cr.left, cr.bottom - cr.top, hwnd, nullptr, hinst, nullptr);

  nativeapi::Window window(hwnd);
  window.SetTitleBarStyle(nativeapi::TitleBarStyle::Hidden);
  window.SetBackgroundColor(nativeapi::Color::FromRGBA(0, 0, 0, 0));
  ShowWindow(hwnd, SW_SHOW);
  SetForegroundWindow(hwnd);
  PumpFor(300);

  const BorderSample translucent = SampleBorder(hwnd);
  if (!translucent.capture_valid) {
    std::printf("SKIP interactive desktop capture unavailable (non-interactive session)\n");
    DestroyWindow(hwnd);
    DestroyWindow(bg);
    return 77;
  }

  std::printf("translucent: top=%d right=%d bottom=%d bl=%d br=%d\n",
              translucent.top_hits, translucent.right_hits, translucent.bottom_hits,
              translucent.bl_corner_hits, translucent.br_corner_hits);
  Check(translucent.top_hits > 100,
        "hidden titlebar + transparent background keeps top DWM border");
  Check(translucent.right_hits > 80 && translucent.bottom_hits > 100,
        "hidden titlebar + transparent background keeps side and bottom DWM borders");
  Check(translucent.bl_corner_hits > 0 && translucent.br_corner_hits > 0,
        "hidden titlebar + transparent background keeps bottom-left and bottom-right corner borders");

  window.SetBackgroundColor(nativeapi::Color::FromRGBA(28, 20, 20, 255));
  PumpFor(250);
  const BorderSample opaque = SampleBorder(hwnd);
  std::printf("opaque:      top=%d right=%d bottom=%d bl=%d br=%d\n",
              opaque.top_hits, opaque.right_hits, opaque.bottom_hits,
              opaque.bl_corner_hits, opaque.br_corner_hits);
  Check(opaque.top_hits > 100 && opaque.bl_corner_hits > 0 && opaque.br_corner_hits > 0,
        "switching transparent -> opaque keeps top and corner DWM borders");

  window.SetFrameless(true);
  PumpFor(250);
  const BorderSample frameless = SampleBorder(hwnd);
  std::printf("frameless:   top=%d right=%d bottom=%d bl=%d br=%d\n",
              frameless.top_hits, frameless.right_hits, frameless.bottom_hits,
              frameless.bl_corner_hits, frameless.br_corner_hits);
  Check(frameless.top_hits == 0, "explicit frameless window suppresses DWM border");

  DestroyWindow(hwnd);
  DestroyWindow(bg);
  DeleteObject(g_interior_brush);
  DeleteObject(bg_brush);
  return g_failures == 0 ? 0 : 1;
}
