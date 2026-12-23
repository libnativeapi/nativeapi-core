// Shared unsupported-platform Menu & MenuItem stub implementation.
#include "../../../menu.h"

namespace nativeapi {

#ifndef NATIVEAPI_MENU_CUSTOM_ITEM
class MenuItem::Impl {
 public:
  Impl() {}
};

MenuItem::MenuItem(const std::string&, MenuItemType) : MenuItem(nullptr) {}
MenuItem::MenuItem(void*) : pimpl_(std::make_unique<Impl>()) {}
MenuItem::~MenuItem() { ShutdownEmitter(); }

void* MenuItem::GetNativeObjectInternal() const { return nullptr; }
MenuItemId MenuItem::GetId() const { return IdAllocator::kInvalidId; }
MenuItemType MenuItem::GetType() const { return MenuItemType::Normal; }
void MenuItem::SetLabel(const std::optional<std::string>&) {}
std::optional<std::string> MenuItem::GetLabel() const { return std::nullopt; }
void MenuItem::SetIcon(std::shared_ptr<Image>) {}
std::shared_ptr<Image> MenuItem::GetIcon() const { return nullptr; }
void MenuItem::SetTooltip(const std::optional<std::string>&) {}
std::optional<std::string> MenuItem::GetTooltip() const { return std::nullopt; }
void MenuItem::SetAccelerator(const std::optional<KeyboardAccelerator>&) {}
KeyboardAccelerator MenuItem::GetAccelerator() const { return KeyboardAccelerator(""); }
bool MenuItem::SetRole(MenuItemRole role) { return role == MenuItemRole::None; }
MenuItemRole MenuItem::GetRole() const { return MenuItemRole::None; }
void MenuItem::SetEnabled(bool) {}
bool MenuItem::IsEnabled() const {
#if defined(__wasi__)
  return false;
#else
  return true;
#endif
}
void MenuItem::SetState(MenuItemState) {}
MenuItemState MenuItem::GetState() const { return MenuItemState::Unchecked; }
void MenuItem::SetRadioGroup(int) {}
int MenuItem::GetRadioGroup() const { return -1; }
void MenuItem::SetSubmenu(std::shared_ptr<Menu>) {}
std::shared_ptr<Menu> MenuItem::GetSubmenu() const { return nullptr; }
#endif

class Menu::Impl {
 public:
  Impl() {}
};

Menu::Menu() : Menu(nullptr) {}
Menu::Menu(void*) : pimpl_(std::make_unique<Impl>()) {}
Menu::~Menu() { ShutdownEmitter(); }

void* Menu::GetNativeObjectInternal() const { return nullptr; }
MenuId Menu::GetId() const { return IdAllocator::kInvalidId; }
#if defined(__wasi__)
bool Menu::SetBackend(MenuBackend) { return false; }
MenuBackend Menu::GetBackend() const { return MenuBackend::Native; }
bool Menu::IsBackendSupported(MenuBackend) { return false; }
#endif
void Menu::AddItem(std::shared_ptr<MenuItem>) {}
void Menu::InsertItem(size_t, std::shared_ptr<MenuItem>) {}
bool Menu::RemoveItem(std::shared_ptr<MenuItem>) { return false; }
bool Menu::RemoveItemById(MenuItemId) { return false; }
bool Menu::RemoveItemAt(size_t) { return false; }
void Menu::Clear() {}
void Menu::AddSeparator() {}
void Menu::InsertSeparator(size_t) {}
size_t Menu::GetItemCount() const { return 0; }
std::shared_ptr<MenuItem> Menu::GetItemAt(size_t) const { return nullptr; }
std::shared_ptr<MenuItem> Menu::GetItemById(MenuItemId) const { return nullptr; }
std::vector<std::shared_ptr<MenuItem>> Menu::GetAllItems() const { return {}; }
bool Menu::Open(const PositioningStrategy&, Placement) { return false; }
bool Menu::Close() { return false; }

}  // namespace nativeapi
