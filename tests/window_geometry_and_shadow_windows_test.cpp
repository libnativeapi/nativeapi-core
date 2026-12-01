// Regression test for Windows window geometry setters in FullScreen / Maximized
// states and SetHasShadow(false) on system-decorated (TitleBarStyle::Normal)
// windows:
// 1. SetHasShadow(false) on TitleBarStyle::Normal must NOT disable DWM
//    non-client rendering (which degrades the window to a Windows 7 Aero Basic
//    frame), while still recording HasShadow() == false so switching to
//    TitleBarStyle::Hidden drops the frame and shadow as requested.
// 2. SetSize / SetContentSize / SetBounds / SetContentBounds / SetPosition
//    while FullScreen or Maximized must exit fullscreen and/or unmaximize
//    first so the window restores normal frame styles, DWM non-client borders,
//    and on-screen placement without requiring a manual drag to recover.
#include <windows.h>
#include <dwmapi.h>
#include <cmath>
#include <iostream>
#include "nativeapi.h"

#pragma comment(lib, "dwmapi.lib")

namespace {

int failures = 0;

void Check(bool ok, const char* label) {
  std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
  if (!ok)
    ++failures;
}

void Pump(int ms = 120) {
  const ULONGLONG deadline = GetTickCount64() + static_cast<ULONGLONG>(ms);
  MSG msg;
  do {
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    Sleep(10);
  } while (GetTickCount64() < deadline);
}

BOOL IsDwmNcEnabled(HWND hwnd) {
  BOOL enabled = FALSE;
  DwmGetWindowAttribute(hwnd, DWMWA_NCRENDERING_ENABLED, &enabled, sizeof(enabled));
  return enabled;
}

struct HostState {
  HWND child = nullptr;
};

LRESULT CALLBACK HostProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
  auto* state = reinterpret_cast<HostState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (message == WM_SIZE && state && state->child) {
    MoveWindow(state->child, 0, 0, LOWORD(lp), HIWORD(lp), TRUE);
    return 0;
  }
  return DefWindowProcW(hwnd, message, wp, lp);
}

HWND CreateHostWindow(HostState* state) {
  static bool registered = false;
  HINSTANCE instance = GetModuleHandleW(nullptr);
  if (!registered) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = HostProc;
    wc.hInstance = instance;
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = L"NativeApiGeometryAndShadowHostTest";
    RegisterClassExW(&wc);
    registered = true;
  }

  HWND hwnd = CreateWindowExW(
      0, L"NativeApiGeometryAndShadowHostTest", L"Geometry & Shadow Test",
      WS_OVERLAPPEDWINDOW, 180, 140, 820, 560, nullptr, nullptr, instance, nullptr);
  SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));

  RECT client = {};
  GetClientRect(hwnd, &client);
  state->child = CreateWindowExW(
      0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
      0, 0, client.right - client.left, client.bottom - client.top,
      hwnd, nullptr, instance, nullptr);
  return hwnd;
}

bool Near(double a, double b, double tol = 2.0) {
  return std::abs(a - b) <= tol;
}

}  // namespace

int main() {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  nativeapi::Application::GetInstance();

  HostState host = {};
  HWND hwnd = CreateHostWindow(&host);
  nativeapi::Window window(hwnd);

  int exited_fullscreen_events = 0;
  window.AddListener<nativeapi::WindowExitedFullScreenEvent>(
      [&](const nativeapi::WindowExitedFullScreenEvent&) { ++exited_fullscreen_events; });

  ShowWindow(hwnd, SW_SHOWNOACTIVATE);
  UpdateWindow(hwnd);
  Pump(120);

  BOOL composition_enabled = FALSE;
  DwmIsCompositionEnabled(&composition_enabled);

  // 1. SetHasShadow(false) on TitleBarStyle::Normal keeps DWM frame active.
  {
    RECT win_before = {}, client_before = {};
    GetWindowRect(hwnd, &win_before);
    GetClientRect(hwnd, &client_before);
    Check(window.GetTitleBarStyle() == nativeapi::TitleBarStyle::Normal,
          "window starts with TitleBarStyle::Normal");
    Check(window.HasShadow(), "window starts with HasShadow() == true");
    if (composition_enabled) {
      Check(IsDwmNcEnabled(hwnd) == TRUE, "DWM NC rendering starts enabled on Normal title bar");
    }

    window.SetHasShadow(false);
    Pump(80);
    RECT win_after = {}, client_after = {};
    GetWindowRect(hwnd, &win_after);
    GetClientRect(hwnd, &client_after);
    Check(!window.HasShadow(), "SetHasShadow(false) records disabled shadow policy");
    if (composition_enabled) {
      Check(IsDwmNcEnabled(hwnd) == TRUE,
            "SetHasShadow(false) on Normal title bar preserves DWM NC rendering (no Win7 frame)");
    }
    Check(EqualRect(&win_before, &win_after) && EqualRect(&client_before, &client_after),
          "SetHasShadow(false) on Normal title bar preserves outer and client geometry");

    // Switching to Hidden applies the recorded shadowless frameless policy.
    window.SetTitleBarStyle(nativeapi::TitleBarStyle::Hidden);
    Pump(80);
    RECT hidden_win = {}, hidden_client = {};
    GetWindowRect(hwnd, &hidden_win);
    GetClientRect(hwnd, &hidden_client);
    Check(!window.HasShadow(), "switching to Hidden preserves HasShadow() == false");
    Check(IsDwmNcEnabled(hwnd) == FALSE,
          "Hidden title bar with HasShadow() == false disables DWM NC frame");
    Check(hidden_client.right == (hidden_win.right - hidden_win.left) &&
              hidden_client.bottom == (hidden_win.bottom - hidden_win.top),
          "Hidden title bar with HasShadow() == false fills full window rect");

    // Switching back to Normal re-enables DWM NC rendering even while HasShadow() == false.
    window.SetTitleBarStyle(nativeapi::TitleBarStyle::Normal);
    Pump(80);
    if (composition_enabled) {
      Check(IsDwmNcEnabled(hwnd) == TRUE,
            "switching back to Normal re-enables DWM NC rendering");
    }
    window.SetHasShadow(true);
    Pump(60);
    Check(window.HasShadow(), "SetHasShadow(true) restores HasShadow() == true");
  }

  // 2. Resizing / moving while FullScreen (Normal & Hidden, plus Maximize -> FullScreen).
  for (auto style : {nativeapi::TitleBarStyle::Normal, nativeapi::TitleBarStyle::Hidden}) {
    window.SetTitleBarStyle(style);
    window.SetBounds({180, 140, 760, 520});
    Pump(100);

    exited_fullscreen_events = 0;
    window.SetFullScreen(true);
    Pump(150);
    Check(window.IsFullScreen(), "entered fullscreen before SetSize");

    window.SetSize({640, 480}, false);
    Pump(150);
    const LONG_PTR gwl_style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    RECT win_rect = {}, client_rect = {}, child_rect = {};
    GetWindowRect(hwnd, &win_rect);
    GetClientRect(hwnd, &client_rect);
    GetClientRect(host.child, &child_rect);
    const auto sz = window.GetSize();

    Check(!window.IsFullScreen() && !window.IsMaximized() && !IsZoomed(hwnd),
          "SetSize from fullscreen exits fullscreen and is not maximized");
    Check(exited_fullscreen_events == 1,
          "SetSize from fullscreen emits WindowExitedFullScreenEvent once");
    Check((gwl_style & (WS_CAPTION | WS_THICKFRAME)) == (WS_CAPTION | WS_THICKFRAME),
          "SetSize from fullscreen restores WS_CAPTION | WS_THICKFRAME");
    Check(Near(sz.width, 640) && Near(sz.height, 480),
          "SetSize from fullscreen applies requested outer size");
    Check(win_rect.left >= 100 && win_rect.top >= 80,
          "SetSize from fullscreen restores normal on-screen origin");
    Check(child_rect.right == client_rect.right && child_rect.bottom == client_rect.bottom,
          "SetSize from fullscreen syncs host child HWND size immediately");
    if (composition_enabled) {
      Check(IsDwmNcEnabled(hwnd) == TRUE,
            "SetSize from fullscreen restores DWM non-client rendering");
    }

    // Maximize -> FullScreen -> SetContentSize: must clear BOTH fullscreen and maximized!
    window.Maximize();
    Pump(100);
    Check(window.IsMaximized() && IsZoomed(hwnd), "maximized before entering fullscreen");
    window.SetFullScreen(true);
    Pump(150);
    Check(window.IsFullScreen(), "entered fullscreen from maximized");

    window.SetContentSize({600, 420});
    Pump(150);
    const auto csz = window.GetContentSize();
    GetWindowRect(hwnd, &win_rect);
    Check(!window.IsFullScreen() && !window.IsMaximized() && !IsZoomed(hwnd),
          "SetContentSize after Maximize->FullScreen clears both fullscreen and maximized");
    Check(Near(csz.width, 600) && Near(csz.height, 420),
          "SetContentSize after Maximize->FullScreen applies exact content size");
    Check(win_rect.left >= 100 && win_rect.top >= 80,
          "SetContentSize after Maximize->FullScreen restores on-screen origin (not -11,-11)");

    // FullScreen -> SetPosition
    window.SetFullScreen(true);
    Pump(120);
    window.SetPosition({210, 170});
    Pump(120);
    const auto pos = window.GetPosition();
    Check(!window.IsFullScreen() && !IsZoomed(hwnd) && Near(pos.x, 210) && Near(pos.y, 170),
          "SetPosition from fullscreen exits fullscreen and moves restored window");
  }

  // 3. Resizing while Maximized (Normal & Hidden) without FullScreen.
  for (auto style : {nativeapi::TitleBarStyle::Normal, nativeapi::TitleBarStyle::Hidden}) {
    window.SetTitleBarStyle(style);
    window.SetBounds({190, 150, 740, 500});
    Pump(80);
    window.Maximize();
    Pump(100);
    Check(window.IsMaximized() && IsZoomed(hwnd), "window maximized before SetSize");

    window.SetSize({620, 460}, false);
    Pump(100);
    RECT win_rect = {}, client_rect = {};
    GetWindowRect(hwnd, &win_rect);
    GetClientRect(hwnd, &client_rect);
    const auto sz = window.GetSize();
    Check(!window.IsMaximized() && !IsZoomed(hwnd),
          "SetSize from maximized clears WS_MAXIMIZE / IsZoomed");
    Check(win_rect.left >= 100 && win_rect.top >= 80,
          "SetSize from maximized restores normal origin instead of (-padded_border)");
    Check(Near(sz.width, 620) && Near(sz.height, 460),
          "SetSize from maximized applies requested size");
    Check(client_rect.right <= (win_rect.right - win_rect.left) &&
              client_rect.bottom <= (win_rect.bottom - win_rect.top),
          "SetSize from maximized keeps client area inside outer window bounds");
  }

  DestroyWindow(hwnd);
  Pump(40);

  // 4. Pre-show Maximize() + SetSize() keeps deferred startup maximize intact.
  {
    HostState unshown_host = {};
    HWND unshown = CreateHostWindow(&unshown_host);
    nativeapi::Window w(unshown);
    w.Maximize();
    w.SetSize({640, 480}, false);
    Check(!IsWindowVisible(unshown) && w.IsMaximized(),
          "SetSize before first show keeps hidden window and deferred startup maximize");
    DestroyWindow(unshown);
  }

  std::cout << (failures ? "FAILED" : "OK") << std::endl;
  return failures ? 1 : 0;
}
