// Regression test for Windows MenuItem::SetIcon before/after Menu::AddItem and
// Menu::InsertItem, clearing an icon with nullptr, submenu parent items, and
// re-attaching a removed item to another menu.
#include <windows.h>

#include <cstdlib>
#include <iostream>
#include <memory>

#include "nativeapi.h"

using namespace nativeapi;

namespace {

void Require(bool ok, const char* what) {
  std::cout << (ok ? "PASS " : "FAIL ") << what << std::endl;
  if (!ok) std::exit(1);
}

MENUITEMINFOW QueryItemByPos(HMENU hmenu, UINT pos) {
  MENUITEMINFOW mii = {};
  mii.cbSize = sizeof(MENUITEMINFOW);
  mii.fMask = MIIM_ID | MIIM_BITMAP | MIIM_SUBMENU;
  Require(GetMenuItemInfoW(hmenu, pos, TRUE, &mii) != FALSE, "GetMenuItemInfoW by position");
  return mii;
}

}  // namespace

int main() {
  auto image = Image::FromBase64(
      "iVBORw0KGgoAAAANSUhEUgAAAAMAAAABCAYAAAAb4BS0AAAAE0lEQVR4nGO4I2fzn0tEroEBCAAbBgLyKTwmhAAAAABJRU5ErkJggg==");
  Require(image != nullptr, "load PNG fixture");

  auto menu = std::make_shared<Menu>();
  HMENU hmenu = static_cast<HMENU>(menu->GetNativeObject());
  Require(hmenu != nullptr, "create native HMENU");

  // 1. SetIcon BEFORE AddItem.
  auto before_add = std::make_shared<MenuItem>("Before Add");
  before_add->SetIcon(image);
  menu->AddItem(before_add);
  auto info0 = QueryItemByPos(hmenu, 0);
  Require(info0.wID == static_cast<UINT>(before_add->GetId()), "before_add ID matches");
  Require(info0.hbmpItem != nullptr, "SetIcon before AddItem sets hbmpItem");

  // 2. SetIcon BEFORE InsertItem at index 0.
  auto before_insert = std::make_shared<MenuItem>("Before Insert");
  before_insert->SetIcon(image);
  menu->InsertItem(0, before_insert);
  auto info_ins = QueryItemByPos(hmenu, 0);
  Require(info_ins.wID == static_cast<UINT>(before_insert->GetId()), "before_insert ID matches");
  Require(info_ins.hbmpItem != nullptr, "SetIcon before InsertItem sets hbmpItem");

  // 3. SetIcon AFTER AddItem, then clear with SetIcon(nullptr).
  auto after_add = std::make_shared<MenuItem>("After Add");
  menu->AddItem(after_add);
  auto info_after_initial = QueryItemByPos(hmenu, 2);
  Require(info_after_initial.hbmpItem == nullptr, "item without icon has null hbmpItem");
  after_add->SetIcon(image);
  auto info_after_set = QueryItemByPos(hmenu, 2);
  Require(info_after_set.hbmpItem != nullptr, "SetIcon after AddItem sets hbmpItem");
  after_add->SetIcon(nullptr);
  auto info_after_clear = QueryItemByPos(hmenu, 2);
  Require(info_after_clear.hbmpItem == nullptr, "SetIcon(nullptr) clears hbmpItem");

  // 4. Submenu parent item with SetIcon before AddItem and updated after AddItem.
  auto sub = std::make_shared<Menu>();
  sub->AddItem(std::make_shared<MenuItem>("Child"));
  auto sub_item = std::make_shared<MenuItem>("Submenu", MenuItemType::Submenu);
  sub_item->SetSubmenu(sub);
  sub_item->SetIcon(image);
  menu->AddItem(sub_item);
  auto info_sub = QueryItemByPos(hmenu, 3);
  Require(info_sub.hSubMenu == static_cast<HMENU>(sub->GetNativeObject()),
          "submenu handle preserved");
  Require(info_sub.wID == static_cast<UINT>(sub_item->GetId()), "submenu item ID preserved");
  Require(info_sub.hbmpItem != nullptr, "SetIcon before AddItem on submenu item sets hbmpItem");
  sub_item->SetIcon(nullptr);
  Require(QueryItemByPos(hmenu, 3).hbmpItem == nullptr,
          "SetIcon(nullptr) on submenu item clears hbmpItem");
  sub_item->SetIcon(image);
  Require(QueryItemByPos(hmenu, 3).hbmpItem != nullptr,
          "SetIcon after AddItem on submenu item sets hbmpItem");

  // 5. Removing an item and re-adding it to a new menu re-applies its icon.
  Require(menu->RemoveItem(before_add), "RemoveItem succeeds");
  auto menu2 = std::make_shared<Menu>();
  HMENU hmenu2 = static_cast<HMENU>(menu2->GetNativeObject());
  menu2->AddItem(before_add);
  Require(QueryItemByPos(hmenu2, 0).hbmpItem != nullptr,
          "re-adding item to another menu applies its icon");

  return 0;
}
