#include "../../window.h"
#include "../../window_close_dispatch.h"
#include "../../window_manager.h"
#include "../../window_registry.h"

namespace nativeapi {

std::shared_ptr<Window> WindowManager::GetCurrent() {
  auto all = WindowRegistry::GetInstance().GetAll();
  return all.empty() ? nullptr : all.front();
}

#include "../shared/stubs/window_manager_noop.inl"

}  // namespace nativeapi
