#pragma once

#include <windows.h>

namespace nativeapi::detail {

inline bool PostSystemFrameDrag(HWND hwnd, WPARAM hit_test, POINT cursor) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  // The caller is inside a mouse-down handler, which typically holds capture (Flutter's view
  // does); release it, or the system frame never gets the drag.
  ReleaseCapture();
  if (!IsWindow(hwnd)) {
    return false;
  }
  return PostMessageW(hwnd, WM_NCLBUTTONDOWN, hit_test,
                      MAKELPARAM(cursor.x, cursor.y)) != 0;
}

}  // namespace nativeapi::detail
