// Single-threaded WASI backend: native desktop operations are unavailable.
#include "../../menu.h"

namespace nativeapi {

class MenuItem::Impl {
 public:
  Impl() {}
};

MenuItem::MenuItem(const std::string& label, MenuItemType type) : MenuItem(nullptr) {}

MenuItem::MenuItem(void* native_item) : pimpl_(std::make_unique<Impl>()) {}

MenuItem::~MenuItem() {
  ShutdownEmitter();
}

void* MenuItem::GetNativeObjectInternal() const {
  return nullptr;
}

MenuItemId MenuItem::GetId() const {
  return IdAllocator::kInvalidId;
}

MenuItemType MenuItem::GetType() const {
  return MenuItemType::Normal;
}

void MenuItem::SetLabel(const std::optional<std::string>& label) {}

std::optional<std::string> MenuItem::GetLabel() const {
  return std::nullopt;
}

void MenuItem::SetIcon(std::shared_ptr<Image> image) {}

std::shared_ptr<Image> MenuItem::GetIcon() const {
  return nullptr;
}

void MenuItem::SetTooltip(const std::optional<std::string>& tooltip) {}

std::optional<std::string> MenuItem::GetTooltip() const {
  return std::nullopt;
}

void MenuItem::SetAccelerator(const std::optional<KeyboardAccelerator>& accelerator) {}

KeyboardAccelerator MenuItem::GetAccelerator() const {
  return KeyboardAccelerator("");
}

bool MenuItem::SetRole(MenuItemRole role) { return role == MenuItemRole::None; }
MenuItemRole MenuItem::GetRole() const { return MenuItemRole::None; }

void MenuItem::SetEnabled(bool enabled) {}

bool MenuItem::IsEnabled() const {
  return false;
}

void MenuItem::SetState(MenuItemState state) {}

MenuItemState MenuItem::GetState() const {
  return MenuItemState::Unchecked;
}

void MenuItem::SetRadioGroup(int group_id) {}

int MenuItem::GetRadioGroup() const {
  return -1;
}

void MenuItem::SetSubmenu(std::shared_ptr<Menu> submenu) {}

std::shared_ptr<Menu> MenuItem::GetSubmenu() const {
  return nullptr;
}

class Menu::Impl {
 public:
  Impl() {}
};

Menu::Menu() : Menu(nullptr) {}
Menu::Menu(void* native_menu) : pimpl_(std::make_unique<Impl>()) {}
Menu::~Menu() {
  ShutdownEmitter();
}

void* Menu::GetNativeObjectInternal() const {
  return nullptr;
}

MenuId Menu::GetId() const {
  return IdAllocator::kInvalidId;
}

bool Menu::SetBackend(MenuBackend backend) {
  (void)backend;
  return false;
}

MenuBackend Menu::GetBackend() const {
  return MenuBackend::Native;
}

bool Menu::IsBackendSupported(MenuBackend backend) {
  (void)backend;
  return false;
}

void Menu::AddItem(std::shared_ptr<MenuItem> item) {}

void Menu::InsertItem(size_t index, std::shared_ptr<MenuItem> item) {}

bool Menu::RemoveItem(std::shared_ptr<MenuItem> item) {
  return false;
}

bool Menu::RemoveItemById(MenuItemId item_id) {
  return false;
}

bool Menu::RemoveItemAt(size_t index) {
  return false;
}

void Menu::Clear() {}

void Menu::AddSeparator() {}

void Menu::InsertSeparator(size_t index) {}

size_t Menu::GetItemCount() const {
  return 0;
}

std::shared_ptr<MenuItem> Menu::GetItemAt(size_t index) const {
  return nullptr;
}

std::shared_ptr<MenuItem> Menu::GetItemById(MenuItemId item_id) const {
  return nullptr;
}

std::vector<std::shared_ptr<MenuItem>> Menu::GetAllItems() const {
  return {};
}

bool Menu::Open(const PositioningStrategy& strategy, Placement placement) {
  return false;
}

bool Menu::Close() {
  return false;
}

}  // namespace nativeapi
