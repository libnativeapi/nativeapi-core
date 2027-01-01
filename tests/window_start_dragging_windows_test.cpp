// Focused Windows regression for system frame drag handoff (#247).
#include "../src/platform/windows/window_frame_drag_windows.h"

#include <windows.h>

#include <iostream>

namespace {
int failures = 0;

void Check(bool ok, const char* label) {
  std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
  failures += !ok;
}
}  // namespace

int main() {
  HINSTANCE instance = GetModuleHandleW(nullptr);
  HWND parent = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 120, 80,
                                nullptr, nullptr, instance, nullptr);
  HWND child = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 0, 0, 60, 40,
                               parent, nullptr, instance, nullptr);
  Check(parent != nullptr && IsWindow(parent) && !IsWindowVisible(parent),
        "hidden parent STATIC HWND created");
  Check(child != nullptr && IsWindow(child) && !IsWindowVisible(child),
        "hidden child STATIC HWND created");

  if (parent && child) {
    SetCapture(child);
    Check(GetCapture() == child, "child holds mouse capture before drag");

    const POINT cursor = {-120, -45};
    Check(nativeapi::detail::PostSystemFrameDrag(parent, HTCAPTION, cursor),
          "PostSystemFrameDrag succeeds for valid HWND");
    Check(GetCapture() == nullptr, "PostSystemFrameDrag releases child capture");

    MSG msg = {};
    const BOOL got_msg =
        PeekMessageW(&msg, parent, WM_NCLBUTTONDOWN, WM_NCLBUTTONDOWN, PM_REMOVE);
    Check(got_msg != 0, "WM_NCLBUTTONDOWN queued on parent HWND");
    Check(msg.hwnd == parent && msg.message == WM_NCLBUTTONDOWN &&
              msg.wParam == HTCAPTION,
          "queued message targets parent with HTCAPTION");
    Check(static_cast<short>(LOWORD(msg.lParam)) == cursor.x &&
              static_cast<short>(HIWORD(msg.lParam)) == cursor.y,
          "queued message preserves negative screen coordinates");
    Check(!PeekMessageW(&msg, parent, WM_NCLBUTTONDOWN, WM_NCLBUTTONDOWN, PM_REMOVE),
          "no duplicate WM_NCLBUTTONDOWN queued");
  }

  if (child) DestroyWindow(child);
  if (parent) DestroyWindow(parent);

  Check(!nativeapi::detail::PostSystemFrameDrag(parent, HTCAPTION, POINT{10, 20}),
        "PostSystemFrameDrag rejects destroyed HWND");
  Check(!nativeapi::detail::PostSystemFrameDrag(nullptr, HTCAPTION, POINT{10, 20}),
        "PostSystemFrameDrag rejects null HWND");

  std::cout << (failures ? "FAILED" : "ALL PASS") << std::endl;
  return failures ? 1 : 0;
}
