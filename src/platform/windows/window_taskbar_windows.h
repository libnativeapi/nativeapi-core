#pragma once

#include <windows.h>

#include <string>

namespace nativeapi::detail {

// Shared per-HWND taskbar helpers used by Application::SetProgressBar() and
// Application::SetBadgeLabel() so Application-level and WindowTaskbar-level
// calls coordinate on the same HWND state and survive Explorer restarts.
bool ApplyApplicationProgressToWindow(HWND hwnd, double progress);
bool ApplyApplicationOverlayIconToWindow(HWND hwnd, HICON owned_icon,
                                         const std::wstring& description);

}  // namespace nativeapi::detail
