// Regression test for libnativeapi/nativeapi#60:
// Entering and exiting fullscreen on Windows with TitleBarStyle::Hidden must:
// 1. Deliver WM_SIZE with the final post-frame-change client rect so child
//    surfaces (e.g. Flutter's FLUTTERVIEW) resize immediately without waiting
//    for focus change.
// 2. Never paint a classic Aero Basic / Win7 title bar strip over the top of
//    ClientRect during WM_NCPAINT (wParam == 1) while dwm.exe asynchronously
//    re-attaches non-client rendering after leaving fullscreen.
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <iostream>
#include "nativeapi.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "dwmapi.lib")

namespace {
constexpr COLORREF kClientGreen = RGB(0, 200, 0);
int failures = 0;
HWND g_child = nullptr;
HBRUSH g_green_brush = nullptr;
int g_size_count = 0;
int g_last_size_w = 0;
int g_last_size_h = 0;
int g_flutter_view_size_count = 0;
int g_flutter_view_last_w = 0;
int g_flutter_view_last_h = 0;
bool g_watching_top_band = false;
bool g_top_band_polluted = false;

void Check(bool ok, const char* label) {
  std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
  failures += !ok;
}

// Outer subclass installed above WindowLifetimeProc so we sample the top client
// band immediately after WindowLifetimeProc finishes handling each WM_NCPAINT.
LRESULT CALLBACK OuterWatchProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id,
                                DWORD_PTR) {
  if (message == WM_NCDESTROY) {
    RemoveWindowSubclass(hwnd, OuterWatchProc, id);
    return DefSubclassProc(hwnd, message, wp, lp);
  }
  const LRESULT r = DefSubclassProc(hwnd, message, wp, lp);
  if (message == WM_NCPAINT && g_watching_top_band) {
    HDC wdc = GetWindowDC(hwnd);
    if (wdc) {
      const COLORREF pixel = GetPixel(wdc, 40, 15);
      ReleaseDC(hwnd, wdc);
      if (pixel != CLR_INVALID && pixel != kClientGreen)
        g_top_band_polluted = true;
    }
  }
  return r;
}

LRESULT CALLBACK FlutterViewProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
  if (message == WM_SIZE) {
    ++g_flutter_view_size_count;
    g_flutter_view_last_w = LOWORD(lp);
    g_flutter_view_last_h = HIWORD(lp);
    return 0;
  }
  return DefWindowProcW(hwnd, message, wp, lp);
}

LRESULT CALLBACK HostProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
  if (message == WM_ERASEBKGND) {
    RECT rc = {};
    GetClientRect(hwnd, &rc);
    FillRect(reinterpret_cast<HDC>(wp), &rc, g_green_brush);
    return 1;
  }
  if (message == WM_PAINT) {
    PAINTSTRUCT ps = {};
    HDC hdc = BeginPaint(hwnd, &ps);
    FillRect(hdc, &ps.rcPaint, g_green_brush);
    EndPaint(hwnd, &ps);
    return 0;
  }
  if (message == WM_SIZE) {
    ++g_size_count;
    g_last_size_w = LOWORD(lp);
    g_last_size_h = HIWORD(lp);
    RECT rect = {};
    if (g_child && GetClientRect(hwnd, &rect)) {
      MoveWindow(g_child, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
                 TRUE);
    }
    return 0;
  }
  return DefWindowProcW(hwnd, message, wp, lp);
}

void Pump() {
  MSG msg;
  while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
}

bool ChildMatchesClient(HWND parent, HWND child) {
  RECT pc = {}, cc = {};
  if (!GetClientRect(parent, &pc) || !GetClientRect(child, &cc))
    return false;
  return (pc.right - pc.left) == (cc.right - cc.left) &&
         (pc.bottom - pc.top) == (cc.bottom - cc.top);
}

bool HiddenTitleBarTopAligned(HWND hwnd) {
  RECT wr = {};
  POINT origin = {0, 0};
  if (!GetWindowRect(hwnd, &wr) || !ClientToScreen(hwnd, &origin))
    return false;
  return origin.y == wr.top;
}
}  // namespace

int main() {
  g_green_brush = CreateSolidBrush(kClientGreen);
  WNDCLASSW cls = {};
  cls.lpfnWndProc = HostProc;
  cls.hInstance = GetModuleHandleW(nullptr);
  cls.lpszClassName = L"NativeAPIFullScreenHiddenTitleBarTest";
  RegisterClassW(&cls);

  HWND hwnd = CreateWindowW(cls.lpszClassName, L"Fullscreen Test", WS_OVERLAPPEDWINDOW, 100, 100,
                            800, 600, nullptr, nullptr, cls.hInstance, nullptr);
  Check(hwnd != nullptr, "created top-level host window");
  if (!hwnd)
    return 1;

  // Keep the child below y=30 so the parent's top caption band (40, 15) is
  // directly inspectable for classic WM_NCPAINT overdraw.
  g_child = CreateWindowW(L"STATIC", L"", WS_CHILD, 0, 0, 100, 100, hwnd, nullptr, cls.hInstance,
                          nullptr);
  Check(g_child != nullptr, "created child surface window");

  ShowWindow(hwnd, SW_SHOWNOACTIVATE);
  Pump();
  Sleep(50);
  Pump();

  nativeapi::Window window(hwnd);
  window.SetTitleBarStyle(nativeapi::TitleBarStyle::Hidden);
  SetWindowSubclass(hwnd, OuterWatchProc, 1, 0);
  Pump();
  Sleep(50);
  Pump();

  RECT initial_client = {};
  GetClientRect(hwnd, &initial_client);
  const int initial_w = initial_client.right - initial_client.left;
  const int initial_h = initial_client.bottom - initial_client.top;
  Check(HiddenTitleBarTopAligned(hwnd), "hidden title bar aligns client top with window top");

  MONITORINFO monitor = {sizeof(monitor)};
  GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
  const int mon_w = monitor.rcMonitor.right - monitor.rcMonitor.left;
  const int mon_h = monitor.rcMonitor.bottom - monitor.rcMonitor.top;

  // 1. Normal -> FullScreen -> Normal (watching top band for classic caption overdraw)
  const int before_enter_sizes = g_size_count;
  window.SetFullScreen(true);
  Pump();
  Sleep(80);
  Pump();
  RECT fs_client = {};
  GetClientRect(hwnd, &fs_client);
  Check(window.IsFullScreen(), "entered fullscreen from normal");
  Check(g_size_count > before_enter_sizes && g_last_size_w == mon_w && g_last_size_h == mon_h,
        "enter fullscreen delivers WM_SIZE matching monitor client size");
  Check(ChildMatchesClient(hwnd, g_child) && (fs_client.right - fs_client.left) == mon_w &&
            (fs_client.bottom - fs_client.top) == mon_h,
        "child surface resizes to fullscreen client area");

  g_watching_top_band = true;
  g_top_band_polluted = false;
  const int before_exit_sizes = g_size_count;
  window.SetFullScreen(false);
  Pump();
  Sleep(150);
  Pump();
  g_watching_top_band = false;

  RECT restored_client = {};
  GetClientRect(hwnd, &restored_client);
  Check(!window.IsFullScreen(), "exited fullscreen to normal");
  Check(g_size_count > before_exit_sizes && g_last_size_w == initial_w &&
            g_last_size_h == initial_h,
        "exit fullscreen delivers WM_SIZE matching restored client size");
  Check(ChildMatchesClient(hwnd, g_child) &&
            (restored_client.right - restored_client.left) == initial_w &&
            (restored_client.bottom - restored_client.top) == initial_h,
        "child surface shrinks back to restored client area without overflowing");
  Check(HiddenTitleBarTopAligned(hwnd),
        "hidden title bar remains top-aligned after exiting fullscreen");
  Check(!g_top_band_polluted,
        "WM_NCPAINT never paints classic title bar over top client band during fullscreen exit");
  {
    BOOL dwm_nc = FALSE;
    DwmGetWindowAttribute(hwnd, DWMWA_NCRENDERING_ENABLED, &dwm_nc, sizeof(dwm_nc));
    RECT rgn_box = {}, wr = {};
    GetWindowRect(hwnd, &wr);
    const int w = wr.right - wr.left;
    const int h = wr.bottom - wr.top;
    HDC wdc = GetWindowDC(hwnd);
    HDC mem = CreateCompatibleDC(wdc);
    HBITMAP bmp = CreateCompatibleBitmap(wdc, w, h);
    HGDIOBJ old = SelectObject(mem, bmp);
    PrintWindow(hwnd, mem, 2);
    const COLORREF pw_left = GetPixel(mem, 2, h / 2);
    const COLORREF pw_right = GetPixel(mem, w - 3, h / 2);
    const COLORREF pw_bottom = GetPixel(mem, w / 2, h - 3);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(hwnd, wdc);
    Check(dwm_nc != FALSE && GetWindowRgnBox(hwnd, &rgn_box) == ERROR && pw_left == 0 &&
              pw_right == 0 && pw_bottom == 0,
          "left, right, and bottom DWM resize borders stay transparent without classic frame");
  }

  // 2. Classic UxTheme caption-painting messages must be suppressed for hidden title bar.
  constexpr UINT kNcUahDrawCaption = 0x00AE;
  constexpr UINT kNcUahDrawFrame = 0x00AF;
  Check(SendMessageW(hwnd, kNcUahDrawCaption, 0, 0) == 0 &&
            SendMessageW(hwnd, kNcUahDrawFrame, 0, 0) == 0,
        "hidden title bar suppresses WM_NCUAHDRAWCAPTION and WM_NCUAHDRAWFRAME");

  // 3. Maximized -> FullScreen -> Maximized
  ShowWindow(hwnd, SW_SHOWMAXIMIZED);
  Pump();
  RECT max_client = {};
  GetClientRect(hwnd, &max_client);
  const int max_w = max_client.right - max_client.left;
  const int max_h = max_client.bottom - max_client.top;

  window.SetFullScreen(true);
  Pump();
  Check(window.IsFullScreen() && ChildMatchesClient(hwnd, g_child) && g_last_size_w == mon_w &&
            g_last_size_h == mon_h,
        "maximized -> fullscreen resizes child surface to full monitor");

  window.SetFullScreen(false);
  Pump();
  RECT post_max_client = {};
  GetClientRect(hwnd, &post_max_client);
  Check(!window.IsFullScreen() && IsZoomed(hwnd), "exited fullscreen back to maximized");
  Check(ChildMatchesClient(hwnd, g_child) &&
            (post_max_client.right - post_max_client.left) == max_w &&
            (post_max_client.bottom - post_max_client.top) == max_h,
        "maximized -> fullscreen -> maximized restores child surface to work area");

  // 4. Regression for libnativeapi/nativeapi#79: when hosting a FLUTTERVIEW child,
  //    SetFullScreen must update IsFullScreen() immediately and defer the Win32
  //    transition to the next message-loop turn so Flutter's merged UI/platform
  //    thread never re-enters SchedulerBinding.handleDrawFrame() synchronously.
  ShowWindow(hwnd, SW_RESTORE);
  Pump();
  WNDCLASSW fv_cls = {};
  fv_cls.lpfnWndProc = FlutterViewProc;
  fv_cls.hInstance = cls.hInstance;
  fv_cls.lpszClassName = L"FLUTTERVIEW";
  RegisterClassW(&fv_cls);
  HWND flutter_view = CreateWindowW(L"FLUTTERVIEW", L"", WS_CHILD, 0, 0, 100, 100, hwnd, nullptr,
                                    cls.hInstance, nullptr);
  Check(flutter_view != nullptr, "created FLUTTERVIEW child window");

  g_flutter_view_size_count = 0;
  window.SetFullScreen(true);
  const bool fs_immediate_enter = window.IsFullScreen();
  const int fv_count_after_sync_enter = g_flutter_view_size_count;
  Pump();
  const int fv_count_after_deferred_enter = g_flutter_view_size_count;
  Check(fs_immediate_enter && fv_count_after_sync_enter == 0 &&
            fv_count_after_deferred_enter > 0 &&
            g_flutter_view_last_w == mon_w && g_flutter_view_last_h == mon_h &&
            ChildMatchesClient(hwnd, flutter_view),
        "enter fullscreen defers FLUTTERVIEW resize to next message-loop turn");

  window.SetFullScreen(false);
  const bool fs_immediate_exit = window.IsFullScreen();
  const int fv_count_after_sync_exit = g_flutter_view_size_count;
  Pump();
  const int fv_count_after_deferred_exit = g_flutter_view_size_count;
  Check(!fs_immediate_exit && fv_count_after_sync_exit == fv_count_after_deferred_enter &&
            fv_count_after_deferred_exit > fv_count_after_sync_exit &&
            g_flutter_view_last_w == initial_w && g_flutter_view_last_h == initial_h &&
            ChildMatchesClient(hwnd, flutter_view),
        "exit fullscreen defers FLUTTERVIEW resize to next message-loop turn");

  DestroyWindow(flutter_view);
  DestroyWindow(hwnd);
  DeleteObject(g_green_brush);
  return failures ? 1 : 0;
}
