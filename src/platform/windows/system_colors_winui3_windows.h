#pragma once

#include <windows.h>

#include "../../system_colors.h"

namespace nativeapi {

// Pure C++ seam for the WinUI 3 system colors backend. Compiled only when
// NATIVEAPI_ENABLE_WINUI3 is defined; no WinRT types appear in this header.
bool IsWinUI3SystemColorsSupported();
bool IsWinUI3WindowForSystemColors(HWND hwnd);
bool QueryWinUI3SystemColorsSnapshot(HWND hwnd,
                                     WindowId window_id,
                                     Brightness effective_brightness,
                                     bool high_contrast,
                                     bool window_active,
                                     SystemColorsSnapshot& out_snapshot);

}  // namespace nativeapi
