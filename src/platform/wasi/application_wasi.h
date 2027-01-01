#pragma once

// Private, single-threaded application host bridge for WASI browser reactors.
// Plain WASI commands never link application_web_wasi.cpp and report Brightness::System.
#include <cstdint>
#include "../../application.h"

namespace nativeapi::wasi {

struct ApplicationHost {
  // Returns 0 = System/Unknown, 1 = Light, 2 = Dark.
  int32_t (*get_system_brightness)() = nullptr;
  void (*set_brightness_watching)(bool watching) = nullptr;
};

ApplicationHost& GetApplicationHost();
bool AttachApplicationHost(int32_t (*get_system_brightness)(),
                           void (*set_brightness_watching)(bool watching) = nullptr);
void DetachApplicationHost();
void NotifySystemBrightnessChanged(Brightness brightness);

}  // namespace nativeapi::wasi
