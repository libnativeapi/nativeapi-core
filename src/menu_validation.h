#pragma once

#include "menu.h"

namespace nativeapi::detail {

// Iterate a snapshot so a listener can change the menu during validation.
inline void ValidateMenuItems(Menu& menu) {
  for (const auto& item : menu.GetAllItems()) {
    if (item && item->GetType() != MenuItemType::Separator) {
      const MenuItemId item_id = item->GetId();
      menu.Emit(MenuItemValidatingEvent(item_id));
      item->Emit(MenuItemValidatingEvent(item_id));
    }
  }
}

}  // namespace nativeapi::detail
