#pragma once

#include <windows.h>

#include <cwchar>

#include "../../foundation/id_allocator.h"

namespace nativeapi::detail {

// HWND property storing the stable nativeapi WindowId assigned to a window.
constexpr wchar_t kWindowIdProperty[] = L"NativeAPIWindowId";

// HWND property marking internal nativeapi helper/host windows (message-only
// hosts, watcher windows, transient popup menu hosts, fallback dialog owners,
// shadow layers) so WindowManager never treats them as application windows.
constexpr wchar_t kInternalWindowProperty[] = L"NativeAPIInternalWindow";

inline void MarkInternalWindow(HWND hwnd) {
  if (hwnd) {
    SetPropW(hwnd, kInternalWindowProperty, reinterpret_cast<HANDLE>(1));
  }
}

// Returns true when `hwnd` is a message-only window (parented to HWND_MESSAGE)
// rather than a top-level desktop window.
inline bool IsMessageOnlyWindow(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  HWND parent = GetAncestor(hwnd, GA_PARENT);
  if (!parent) {
    return false;
  }
  HWND desktop = GetDesktopWindow();
  if (parent == desktop) {
    return false;
  }
  // On a thread attached to another desktop, `parent` may be that desktop's
  // root ("#32769") rather than the caller's GetDesktopWindow().
  wchar_t parent_class[32] = {};
  if (GetClassNameW(parent, parent_class, 32) > 0 &&
      std::wcscmp(parent_class, L"#32769") == 0) {
    return false;
  }
  return true;
}

// Returns true for known internal nativeapi helper classes and OS/runtime
// background helper windows (GDI+, IME, OLE, DWM, popup menus, tooltips) that
// are never user-facing application windows.
inline bool IsHelperWindowClass(HWND hwnd) {
  wchar_t class_name[64] = {};
  if (GetClassNameW(hwnd, class_name, 64) <= 0) {
    return false;
  }
  return std::wcscmp(class_name, L"NativeApiHostWindow") == 0 ||
         std::wcscmp(class_name, L"NativeAPITaskbarRestartWatcher") == 0 ||
         std::wcscmp(class_name, L"NativeApiApplicationThemeWindow") == 0 ||
         std::wcscmp(class_name, L"NativeApiFontManagerMonitor") == 0 ||
         std::wcscmp(class_name, L"NativeAPIShapeShadowWindow") == 0 ||
         std::wcscmp(class_name, L"NativeApiUiThreadQueue") == 0 ||
         std::wcscmp(class_name, L"GDI+ Hook Window Class") == 0 ||
         std::wcscmp(class_name, L"IME") == 0 ||
         std::wcscmp(class_name, L"MSCTFIME UI") == 0 ||
         std::wcscmp(class_name, L"CicMarshalWndClass") == 0 ||
         std::wcscmp(class_name, L"OleMainThreadWndClass") == 0 ||
         std::wcscmp(class_name, L"MediaContextNotificationWindow") == 0 ||
         std::wcscmp(class_name, L"DummyDWMListenerWindow") == 0 ||
         std::wcscmp(class_name, L"#32768") == 0 ||
         std::wcscmp(class_name, L"tooltips_class32") == 0;
}

// Returns true when `hwnd` is invalid, a child window, a message-only window,
// explicitly marked internal by nativeapi, or a known internal/OS helper class.
inline bool IsInternalOrHelperWindow(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd) || GetAncestor(hwnd, GA_ROOT) != hwnd) {
    return true;
  }
  if (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CHILD) {
    return true;
  }
  if (IsMessageOnlyWindow(hwnd)) {
    return true;
  }
  if (GetPropW(hwnd, kInternalWindowProperty) != nullptr) {
    return true;
  }
  return IsHelperWindowClass(hwnd);
}

// Atomically reads the existing WindowId attached to `hwnd` or allocates and
// attaches a fresh one under a process-wide mutex so concurrent callers never
// allocate duplicate IDs for the same HWND. Defined in window_windows.cpp.
IdAllocator::IdType GetOrAssignWindowId(HWND hwnd, bool* newly_assigned = nullptr);

}  // namespace nativeapi::detail
