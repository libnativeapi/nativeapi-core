#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#include "../../window_close_dispatch.h"
#include "../../window_manager.h"
#include "../../window_registry.h"

namespace nativeapi {

std::shared_ptr<Window> WindowManager::GetCurrent() {
  for (const auto& window : WindowRegistry::GetInstance().GetAll()) {
    if (window->IsFocused())
      return window;
  }
  return nullptr;
}

#include "../shared/stubs/window_manager_noop.inl"

}  // namespace nativeapi
