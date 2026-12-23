// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "menu_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/keyboard.h"
#include "keyboard_c.h"
#include "../placement.h"
#include "placement_c.h"
#include "../image.h"
#include "image_c.h"
#include "../positioning_strategy.h"
#include "positioning_strategy_c.h"
#include "../menu.h"

native_menu_item_t native_menu_item_create_with_label_and_type(const char* label, native_menu_item_type_t type) {
  return nativeapi::capi::Call<native_menu_item_t>("native_menu_item_create_with_label_and_type", 0, [&]() -> native_menu_item_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::MenuItem>(std::string(label ? label : ""), to_cpp_menu_item_type(type))); });
}

native_menu_item_t native_menu_item_create_with_native_item(void* native_item) {
  return nativeapi::capi::Call<native_menu_item_t>("native_menu_item_create_with_native_item", 0, [&]() -> native_menu_item_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::MenuItem>(native_item)); });
}

native_menu_item_id_t native_menu_item_get_id(native_menu_item_t menu_item) {
  return nativeapi::capi::WithHandle<nativeapi::MenuItem, native_menu_item_id_t>(menu_item, "native_menu_item_get_id", 0, [&](const auto& self) -> native_menu_item_id_t { return self->GetId(); });
}

native_menu_item_type_t native_menu_item_get_type(native_menu_item_t menu_item) {
  return nativeapi::capi::WithHandle<nativeapi::MenuItem, native_menu_item_type_t>(menu_item, "native_menu_item_get_type", static_cast<native_menu_item_type_t>(NATIVE_MENU_ITEM_TYPE_NORMAL), [&](const auto& self) -> native_menu_item_type_t { return to_c_menu_item_type(self->GetType()); });
}

void native_menu_item_set_label(native_menu_item_t menu_item, const char* label) {
  nativeapi::capi::WithHandleVoid<nativeapi::MenuItem>(menu_item, "native_menu_item_set_label", [&](const auto& self) {
    std::optional<std::string> label_cpp;
    if (label) {
      label_cpp = std::string(label);
    }
    self->SetLabel(label_cpp);
  });
}

char* native_menu_item_get_label(native_menu_item_t menu_item) {
  return nativeapi::capi::WithHandle<nativeapi::MenuItem, char*>(menu_item, "native_menu_item_get_label", nullptr, [&](const auto& self) -> char* { return nativeapi::capi::OptionalToCStr(self->GetLabel()); });
}

void native_menu_item_set_icon(native_menu_item_t menu_item, native_image_t image) {
  nativeapi::capi::WithHandleVoid<nativeapi::MenuItem>(menu_item, "native_menu_item_set_icon", [&](const auto& self) {
    auto image_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(image);
    self->SetIcon(image_cpp);
  });
}

native_image_t native_menu_item_get_icon(native_menu_item_t menu_item) {
  return nativeapi::capi::WithHandle<nativeapi::MenuItem, native_image_t>(menu_item, "native_menu_item_get_icon", 0, [&](const auto& self) -> native_image_t { return nativeapi::capi::Insert(self->GetIcon()); });
}

void native_menu_item_set_tooltip(native_menu_item_t menu_item, const char* tooltip) {
  nativeapi::capi::WithHandleVoid<nativeapi::MenuItem>(menu_item, "native_menu_item_set_tooltip", [&](const auto& self) {
    std::optional<std::string> tooltip_cpp;
    if (tooltip) {
      tooltip_cpp = std::string(tooltip);
    }
    self->SetTooltip(tooltip_cpp);
  });
}

char* native_menu_item_get_tooltip(native_menu_item_t menu_item) {
  return nativeapi::capi::WithHandle<nativeapi::MenuItem, char*>(menu_item, "native_menu_item_get_tooltip", nullptr, [&](const auto& self) -> char* { return nativeapi::capi::OptionalToCStr(self->GetTooltip()); });
}

void native_menu_item_set_accelerator(native_menu_item_t menu_item, const native_keyboard_accelerator_t* accelerator) {
  nativeapi::capi::WithHandleVoid<nativeapi::MenuItem>(menu_item, "native_menu_item_set_accelerator", [&](const auto& self) {
    std::optional<nativeapi::KeyboardAccelerator> accelerator_cpp;
    if (accelerator) {
      nativeapi::KeyboardAccelerator accelerator_value = {};
      if (!try_to_cpp_keyboard_accelerator(*accelerator, accelerator_value)) {
          return;
      }
      accelerator_cpp = std::move(accelerator_value);
    }
    self->SetAccelerator(accelerator_cpp);
  });
}

native_keyboard_accelerator_t native_menu_item_get_accelerator(native_menu_item_t menu_item) {
  return nativeapi::capi::WithHandle<nativeapi::MenuItem, native_keyboard_accelerator_t>(menu_item, "native_menu_item_get_accelerator", native_keyboard_accelerator_t{}, [&](const auto& self) -> native_keyboard_accelerator_t { return to_c_keyboard_accelerator(self->GetAccelerator()); });
}

void native_menu_item_set_enabled(native_menu_item_t menu_item, bool enabled) {
  nativeapi::capi::WithHandleVoid<nativeapi::MenuItem>(menu_item, "native_menu_item_set_enabled", [&](const auto& self) { self->SetEnabled(enabled); });
}

bool native_menu_item_is_enabled(native_menu_item_t menu_item) {
  return nativeapi::capi::WithHandle<nativeapi::MenuItem, bool>(menu_item, "native_menu_item_is_enabled", false, [&](const auto& self) -> bool { return self->IsEnabled(); });
}

bool native_menu_item_set_role(native_menu_item_t menu_item, native_menu_item_role_t role) {
  return nativeapi::capi::WithHandle<nativeapi::MenuItem, bool>(menu_item, "native_menu_item_set_role", false, [&](const auto& self) -> bool { return self->SetRole(to_cpp_menu_item_role(role)); });
}

native_menu_item_role_t native_menu_item_get_role(native_menu_item_t menu_item) {
  return nativeapi::capi::WithHandle<nativeapi::MenuItem, native_menu_item_role_t>(menu_item, "native_menu_item_get_role", static_cast<native_menu_item_role_t>(NATIVE_MENU_ITEM_ROLE_NONE), [&](const auto& self) -> native_menu_item_role_t { return to_c_menu_item_role(self->GetRole()); });
}

void native_menu_item_set_state(native_menu_item_t menu_item, native_menu_item_state_t state) {
  nativeapi::capi::WithHandleVoid<nativeapi::MenuItem>(menu_item, "native_menu_item_set_state", [&](const auto& self) { self->SetState(to_cpp_menu_item_state(state)); });
}

native_menu_item_state_t native_menu_item_get_state(native_menu_item_t menu_item) {
  return nativeapi::capi::WithHandle<nativeapi::MenuItem, native_menu_item_state_t>(menu_item, "native_menu_item_get_state", static_cast<native_menu_item_state_t>(NATIVE_MENU_ITEM_STATE_UNCHECKED), [&](const auto& self) -> native_menu_item_state_t { return to_c_menu_item_state(self->GetState()); });
}

void native_menu_item_set_radio_group(native_menu_item_t menu_item, int group_id) {
  nativeapi::capi::WithHandleVoid<nativeapi::MenuItem>(menu_item, "native_menu_item_set_radio_group", [&](const auto& self) { self->SetRadioGroup(group_id); });
}

int native_menu_item_get_radio_group(native_menu_item_t menu_item) {
  return nativeapi::capi::WithHandle<nativeapi::MenuItem, int>(menu_item, "native_menu_item_get_radio_group", 0, [&](const auto& self) -> int { return self->GetRadioGroup(); });
}

void native_menu_item_set_submenu(native_menu_item_t menu_item, native_menu_t submenu) {
  nativeapi::capi::WithHandleVoid<nativeapi::MenuItem>(menu_item, "native_menu_item_set_submenu", [&](const auto& self) {
    auto submenu_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Menu>(submenu);
    self->SetSubmenu(submenu_cpp);
  });
}

native_menu_t native_menu_item_get_submenu(native_menu_item_t menu_item) {
  return nativeapi::capi::WithHandle<nativeapi::MenuItem, native_menu_t>(menu_item, "native_menu_item_get_submenu", 0, [&](const auto& self) -> native_menu_t { return nativeapi::capi::Insert(self->GetSubmenu()); });
}

void* native_menu_item_get_native_object(native_menu_item_t menu_item) { return nativeapi::capi::GetNativeObject<nativeapi::MenuItem>(menu_item); }
void native_menu_item_free(native_menu_item_t menu_item) { nativeapi::capi::Release(menu_item); }
void native_menu_item_list_free(native_menu_item_list_t* list) { nativeapi::capi::FreeHandleList<native_menu_item_list_t, native_menu_item_t, &native_menu_item_list_t::menu_items>(list); }
void native_menu_item_list_release(native_menu_item_list_t* list) { nativeapi::capi::ReleaseHandleList<native_menu_item_list_t, native_menu_item_t, &native_menu_item_list_t::menu_items>(list); }

native_listener_id_t native_menu_item_add_listener(native_menu_item_t menu_item, native_menu_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::MenuItem>(menu_item);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::MenuEvent, native_menu_event_t, to_c_menu_event, free_c_menu_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_menu_item_add_listener_async(native_menu_item_t menu_item, native_menu_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::MenuItem>(menu_item);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::MenuEvent, native_menu_event_t, to_c_menu_event, free_c_menu_event>(*self, callback, std::move(holder), [](const nativeapi::MenuEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_menu_item_remove_listener(native_menu_item_t menu_item, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::MenuItem>(menu_item);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

native_menu_t native_menu_create(void) {
  return nativeapi::capi::Call<native_menu_t>("native_menu_create", 0, [&]() -> native_menu_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::Menu>()); });
}

native_menu_t native_menu_create_with_native_menu(void* native_menu) {
  return nativeapi::capi::Call<native_menu_t>("native_menu_create_with_native_menu", 0, [&]() -> native_menu_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::Menu>(native_menu)); });
}

native_menu_id_t native_menu_get_id(native_menu_t menu) {
  return nativeapi::capi::WithHandle<nativeapi::Menu, native_menu_id_t>(menu, "native_menu_get_id", 0, [&](const auto& self) -> native_menu_id_t { return self->GetId(); });
}

bool native_menu_set_backend(native_menu_t menu, native_menu_backend_t backend) {
  return nativeapi::capi::WithHandle<nativeapi::Menu, bool>(menu, "native_menu_set_backend", false, [&](const auto& self) -> bool { return self->SetBackend(to_cpp_menu_backend(backend)); });
}

native_menu_backend_t native_menu_get_backend(native_menu_t menu) {
  return nativeapi::capi::WithHandle<nativeapi::Menu, native_menu_backend_t>(menu, "native_menu_get_backend", static_cast<native_menu_backend_t>(NATIVE_MENU_BACKEND_NATIVE), [&](const auto& self) -> native_menu_backend_t { return to_c_menu_backend(self->GetBackend()); });
}

bool native_menu_is_backend_supported(native_menu_backend_t backend) {
  return nativeapi::capi::Call<bool>("native_menu_is_backend_supported", false, [&]() -> bool { return nativeapi::Menu::IsBackendSupported(to_cpp_menu_backend(backend)); });
}

void native_menu_add_item(native_menu_t menu, native_menu_item_t item) {
  nativeapi::capi::WithHandleVoid<nativeapi::Menu>(menu, "native_menu_add_item", [&](const auto& self) {
    auto item_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::MenuItem>(item);
    self->AddItem(item_cpp);
  });
}

void native_menu_insert_item(native_menu_t menu, unsigned long index, native_menu_item_t item) {
  nativeapi::capi::WithHandleVoid<nativeapi::Menu>(menu, "native_menu_insert_item", [&](const auto& self) {
    auto item_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::MenuItem>(item);
    self->InsertItem(index, item_cpp);
  });
}

bool native_menu_remove_item(native_menu_t menu, native_menu_item_t item) {
  return nativeapi::capi::WithHandle<nativeapi::Menu, bool>(menu, "native_menu_remove_item", false, [&](const auto& self) -> bool {
    auto item_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::MenuItem>(item);
    return self->RemoveItem(item_cpp);
  });
}

bool native_menu_remove_item_by_id(native_menu_t menu, native_menu_item_id_t item_id) {
  return nativeapi::capi::WithHandle<nativeapi::Menu, bool>(menu, "native_menu_remove_item_by_id", false, [&](const auto& self) -> bool { return self->RemoveItemById(item_id); });
}

bool native_menu_remove_item_at(native_menu_t menu, unsigned long index) {
  return nativeapi::capi::WithHandle<nativeapi::Menu, bool>(menu, "native_menu_remove_item_at", false, [&](const auto& self) -> bool { return self->RemoveItemAt(index); });
}

void native_menu_clear(native_menu_t menu) {
  nativeapi::capi::WithHandleVoid<nativeapi::Menu>(menu, "native_menu_clear", [&](const auto& self) { self->Clear(); });
}

void native_menu_add_separator(native_menu_t menu) {
  nativeapi::capi::WithHandleVoid<nativeapi::Menu>(menu, "native_menu_add_separator", [&](const auto& self) { self->AddSeparator(); });
}

void native_menu_insert_separator(native_menu_t menu, unsigned long index) {
  nativeapi::capi::WithHandleVoid<nativeapi::Menu>(menu, "native_menu_insert_separator", [&](const auto& self) { self->InsertSeparator(index); });
}

unsigned long native_menu_get_item_count(native_menu_t menu) {
  return nativeapi::capi::WithHandle<nativeapi::Menu, unsigned long>(menu, "native_menu_get_item_count", 0, [&](const auto& self) -> unsigned long { return self->GetItemCount(); });
}

native_menu_item_t native_menu_get_item_at(native_menu_t menu, unsigned long index) {
  return nativeapi::capi::WithHandle<nativeapi::Menu, native_menu_item_t>(menu, "native_menu_get_item_at", 0, [&](const auto& self) -> native_menu_item_t { return nativeapi::capi::Insert(self->GetItemAt(index)); });
}

native_menu_item_t native_menu_get_item_by_id(native_menu_t menu, native_menu_item_id_t item_id) {
  return nativeapi::capi::WithHandle<nativeapi::Menu, native_menu_item_t>(menu, "native_menu_get_item_by_id", 0, [&](const auto& self) -> native_menu_item_t { return nativeapi::capi::Insert(self->GetItemById(item_id)); });
}

native_menu_item_list_t native_menu_get_all_items(native_menu_t menu) {
  return nativeapi::capi::WithHandle<nativeapi::Menu, native_menu_item_list_t>(menu, "native_menu_get_all_items", native_menu_item_list_t{}, [&](const auto& self) -> native_menu_item_list_t { return nativeapi::capi::MakeSharedHandleList<native_menu_item_list_t, native_menu_item_t, &native_menu_item_list_t::menu_items>(self->GetAllItems()); });
}

bool native_menu_open(native_menu_t menu, native_positioning_strategy_t strategy, native_placement_t placement) {
  return nativeapi::capi::WithHandle<nativeapi::Menu, bool>(menu, "native_menu_open", false, [&](const auto& self) -> bool {
    auto strategy_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::PositioningStrategy>(strategy);
    if (!strategy_cpp) {
      return false;
    }
    return self->Open(*strategy_cpp, to_cpp_placement(placement));
  });
}

bool native_menu_close(native_menu_t menu) {
  return nativeapi::capi::WithHandle<nativeapi::Menu, bool>(menu, "native_menu_close", false, [&](const auto& self) -> bool { return self->Close(); });
}

void* native_menu_get_native_object(native_menu_t menu) { return nativeapi::capi::GetNativeObject<nativeapi::Menu>(menu); }
void native_menu_free(native_menu_t menu) { nativeapi::capi::Release(menu); }

native_listener_id_t native_menu_add_listener(native_menu_t menu, native_menu_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Menu>(menu);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::MenuEvent, native_menu_event_t, to_c_menu_event, free_c_menu_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_menu_add_listener_async(native_menu_t menu, native_menu_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Menu>(menu);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::MenuEvent, native_menu_event_t, to_c_menu_event, free_c_menu_event>(*self, callback, std::move(holder), [](const nativeapi::MenuEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_menu_remove_listener(native_menu_t menu, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Menu>(menu);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool to_c_menu_event(const nativeapi::MenuEvent& event, native_menu_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_menu_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::MenuOpenedEvent*>(&event)) {
    out->type = NATIVE_MENU_EVENT_TYPE_OPENED;
    out->data.opened.menu_id = typed->GetMenuId();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::MenuClosedEvent*>(&event)) {
    out->type = NATIVE_MENU_EVENT_TYPE_CLOSED;
    out->data.closed.menu_id = typed->GetMenuId();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::MenuItemClickedEvent*>(&event)) {
    out->type = NATIVE_MENU_EVENT_TYPE_ITEM_CLICKED;
    out->data.item_clicked.item_id = typed->GetItemId();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::MenuItemSubmenuOpenedEvent*>(&event)) {
    out->type = NATIVE_MENU_EVENT_TYPE_ITEM_SUBMENU_OPENED;
    out->data.item_submenu_opened.item_id = typed->GetItemId();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::MenuItemSubmenuClosedEvent*>(&event)) {
    out->type = NATIVE_MENU_EVENT_TYPE_ITEM_SUBMENU_CLOSED;
    out->data.item_submenu_closed.item_id = typed->GetItemId();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::MenuItemValidatingEvent*>(&event)) {
    out->type = NATIVE_MENU_EVENT_TYPE_ITEM_VALIDATING;
    out->data.item_validating.item_id = typed->GetItemId();
    return true;
  }
  return false;
}

void free_c_menu_event(native_menu_event_t* value) {
  if (!value) {
    return;
  }
}

