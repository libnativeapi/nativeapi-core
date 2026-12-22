// Regression test for libnativeapi/nativeapi#93:
// 1. Frameless window drop shadow must update during live resize without
//    relying on WM_TIMER (which is starved during Win32's modal resize loop).
// 2. WM_NCACTIVATE on a frameless window must return TRUE without letting
//    DefWindowProc paint a classic Windows caption or border over the client.
#include <windows.h>

#include <chrono>
#include <cstdlib>
#include <iostream>

#include "nativeapi.h"

using namespace nativeapi;

namespace {

HBRUSH g_green_brush = nullptr;

LRESULT CALLBACK TestWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_ERASEBKGND) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    FillRect(reinterpret_cast<HDC>(wp), &rc, g_green_brush);
    return 1;
  }
  if (msg == WM_PAINT) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    FillRect(dc, &rc, g_green_brush);
    EndPaint(hwnd, &ps);
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

void Require(bool ok, const char* what) {
  std::cout << (ok ? "PASS " : "FAIL ") << what << std::endl;
  if (!ok) std::exit(1);
}

// Pumps ONLY WM_APP..WM_APP+10 posted messages (explicitly starving WM_TIMER)
// to simulate Win32's modal resize loop.
void PumpOnlyAppMessagesFor(int ms) {
  auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  MSG msg{};
  while (std::chrono::steady_clock::now() < end) {
    while (PeekMessageW(&msg, nullptr, WM_APP, WM_APP + 10, PM_REMOVE)) {
      DispatchMessageW(&msg);
    }
    Sleep(5);
  }
}

void PumpAll() {
  MSG msg{};
  while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
}

}  // namespace

int main() {
  g_green_brush = CreateSolidBrush(RGB(0, 200, 0));

  WNDCLASSW cls{};
  cls.lpfnWndProc = TestWndProc;
  cls.hInstance = GetModuleHandleW(nullptr);
  cls.lpszClassName = L"NativeAPI issue93 FramelessTest";
  RegisterClassW(&cls);

  HWND hwnd = CreateWindowExW(0, cls.lpszClassName, L"Frameless Test", WS_OVERLAPPEDWINDOW, 120,
                              120, 420, 300, nullptr, nullptr, cls.hInstance, nullptr);
  Require(hwnd != nullptr, "created test host window");

  Window window(hwnd);
  Require(window.SetFrameless(true), "SetFrameless(true) succeeded");
  ShowWindow(hwnd, SW_SHOWNOACTIVATE);
  UpdateWindow(hwnd);
  PumpAll();

  HWND shadow_layer = FindWindowW(L"NativeAPIShapeShadowWindow", nullptr);
  Require(shadow_layer != nullptr, "frameless window created NativeAPIShapeShadowWindow");

  // Wait for initial shadow publish using ONLY posted WM_APP messages (no WM_TIMER).
  RECT shadow_before{};
  for (int i = 0; i < 40; ++i) {
    PumpOnlyAppMessagesFor(25);
    GetWindowRect(shadow_layer, &shadow_before);
    if ((shadow_before.right - shadow_before.left) > 420 &&
        (shadow_before.bottom - shadow_before.top) > 300) {
      break;
    }
  }
  const int initial_shadow_w = shadow_before.right - shadow_before.left;
  const int initial_shadow_h = shadow_before.bottom - shadow_before.top;
  Require(initial_shadow_w > 420 && initial_shadow_h > 300,
          "initial shadow published via posted WM_APP message without WM_TIMER");

  // 1. Resize window and verify shadow resizes WITHOUT pumping WM_TIMER.
  constexpr int kDeltaW = 180;
  constexpr int kDeltaH = 120;
  SetWindowPos(hwnd, nullptr, 0, 0, 420 + kDeltaW, 300 + kDeltaH,
               SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  RECT shadow_after{};
  for (int i = 0; i < 60; ++i) {
    PumpOnlyAppMessagesFor(25);
    GetWindowRect(shadow_layer, &shadow_after);
    if ((shadow_after.right - shadow_after.left) == initial_shadow_w + kDeltaW &&
        (shadow_after.bottom - shadow_after.top) == initial_shadow_h + kDeltaH) {
      break;
    }
  }
  Require((shadow_after.right - shadow_after.left) == initial_shadow_w + kDeltaW &&
              (shadow_after.bottom - shadow_after.top) == initial_shadow_h + kDeltaH,
          "shadow layer resizes promptly during resize without WM_TIMER");

  // 2. WM_NCACTIVATE on frameless window returns TRUE and paints no classic caption/border.
  PumpAll();
  InvalidateRect(hwnd, nullptr, TRUE);
  UpdateWindow(hwnd);
  Require(SendMessageW(hwnd, WM_NCACTIVATE, TRUE, 0) == TRUE,
          "WM_NCACTIVATE(TRUE) returns TRUE");
  Require(SendMessageW(hwnd, WM_NCACTIVATE, FALSE, 0) == TRUE,
          "WM_NCACTIVATE(FALSE) returns TRUE");
  Require(SendMessageW(hwnd, WM_NCACTIVATE, TRUE, 0) == TRUE,
          "WM_NCACTIVATE(TRUE) second activation returns TRUE");

  RECT wr{};
  GetWindowRect(hwnd, &wr);
  const int w = wr.right - wr.left;
  const int h = wr.bottom - wr.top;
  HDC wdc = GetWindowDC(hwnd);
  HDC mem = CreateCompatibleDC(wdc);
  HBITMAP bmp = CreateCompatibleBitmap(wdc, w, h);
  HGDIOBJ old = SelectObject(mem, bmp);
  PrintWindow(hwnd, mem, 2);
  const COLORREF top_px = GetPixel(mem, w / 2, 4);
  const COLORREF left_px = GetPixel(mem, 2, h / 2);
  const COLORREF right_px = GetPixel(mem, w - 3, h / 2);
  SelectObject(mem, old);
  DeleteObject(bmp);
  DeleteDC(mem);
  ReleaseDC(hwnd, wdc);
  Require(top_px == RGB(0, 200, 0) && left_px == RGB(0, 200, 0) && right_px == RGB(0, 200, 0),
          "WM_NCACTIVATE never paints classic caption or border over frameless client");

  DestroyWindow(hwnd);
  DeleteObject(g_green_brush);
  return 0;
}
