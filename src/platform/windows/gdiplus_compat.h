#pragma once

// GdiplusTypes.h uses unqualified min/max even when the consumer defines
// NOMINMAX. Keep Windows declarations first and preserve the caller's macros.
// clang-format off
#include <windows.h>
#pragma push_macro("min")
#pragma push_macro("max")
#undef min
#undef max
#include <algorithm>
using std::max;
using std::min;
#include <gdiplus.h>
#pragma pop_macro("max")
#pragma pop_macro("min")
// clang-format on
