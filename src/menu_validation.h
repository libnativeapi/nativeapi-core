#pragma once

#include "menu.h"

namespace nativeapi::detail {

// Iterate a snapshot so a listener can change the menu during validation.
inline void ValidateMenuItems(const Menu& menu) {
  for (const auto& item : menu.GetAllItems()) {
    if (item && item->GetType() != MenuItemType::Separator)
      item->Emit(MenuItemValidatingEvent(item->GetId()));
  }
}

}  // namespace nativeapi::detail
