#pragma once

#include "../../window.h"

namespace nativeapi::android {

// This header lets codegen associate the close backend with the window module.
void InvalidateWindowCloseState(WindowId id);

}  // namespace nativeapi::android
