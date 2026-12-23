#include "../../application.h"
#include "../../window_manager.h"
#include "window_wasi.h"

namespace nativeapi {

std::shared_ptr<Window> Application::GetPrimaryWindow() const {
  return WindowManager::GetInstance().Get(wasi::Host().primary);
}

void Application::SetPrimaryWindow(std::shared_ptr<Window> window) {
  if (!window || window->GetId())
    wasi::Host().primary = window ? window->GetId() : 0;
}

#define NATIVEAPI_APPLICATION_CUSTOM_PRIMARY_WINDOW
#include "../shared/stubs/application_noop.inl"

}  // namespace nativeapi
