// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "tray_icon_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../image.h"
#include "image_c.h"
#include "../view.h"
#include "view_c.h"
#include "../menu.h"
#include "menu_c.h"
#include "../tray_icon.h"

native_tray_icon_t native_tray_icon_create(void) {
  return nativeapi::capi::Call<native_tray_icon_t>("native_tray_icon_create", 0, [&]() -> native_tray_icon_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::TrayIcon>()); });
}

native_tray_icon_t native_tray_icon_create_with_identifier(const char* identifier) {
  return nativeapi::capi::Call<native_tray_icon_t>("native_tray_icon_create_with_identifier", 0, [&]() -> native_tray_icon_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::TrayIcon>(std::string(identifier ? identifier : ""))); });
}

native_tray_icon_t native_tray_icon_create_with_tray(void* tray) {
  return nativeapi::capi::Call<native_tray_icon_t>("native_tray_icon_create_with_tray", 0, [&]() -> native_tray_icon_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::TrayIcon>(tray)); });
}

native_tray_icon_id_t native_tray_icon_get_id(native_tray_icon_t tray_icon) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, native_tray_icon_id_t>(tray_icon, "native_tray_icon_get_id", 0, [&](const auto& self) -> native_tray_icon_id_t { return self->GetId(); });
}

char* native_tray_icon_get_identifier(native_tray_icon_t tray_icon) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, char*>(tray_icon, "native_tray_icon_get_identifier", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetIdentifier()); });
}

void native_tray_icon_set_icon(native_tray_icon_t tray_icon, native_image_t image) {
  nativeapi::capi::WithHandleVoid<nativeapi::TrayIcon>(tray_icon, "native_tray_icon_set_icon", [&](const auto& self) {
    auto image_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(image);
    self->SetIcon(image_cpp);
  });
}

native_image_t native_tray_icon_get_icon(native_tray_icon_t tray_icon) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, native_image_t>(tray_icon, "native_tray_icon_get_icon", 0, [&](const auto& self) -> native_image_t { return nativeapi::capi::Insert(self->GetIcon()); });
}

void native_tray_icon_set_icon_template(native_tray_icon_t tray_icon, bool is_icon_template) {
  nativeapi::capi::WithHandleVoid<nativeapi::TrayIcon>(tray_icon, "native_tray_icon_set_icon_template", [&](const auto& self) { self->SetIconTemplate(is_icon_template); });
}

bool native_tray_icon_is_icon_template(native_tray_icon_t tray_icon) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, bool>(tray_icon, "native_tray_icon_is_icon_template", false, [&](const auto& self) -> bool { return self->IsIconTemplate(); });
}

void native_tray_icon_set_icon_size(native_tray_icon_t tray_icon, native_size_t size) {
  nativeapi::capi::WithHandleVoid<nativeapi::TrayIcon>(tray_icon, "native_tray_icon_set_icon_size", [&](const auto& self) {
    nativeapi::Size size_cpp = {};
    if (!try_to_cpp_size(size, size_cpp)) {
        return;
    }
    self->SetIconSize(size_cpp);
  });
}

native_size_t native_tray_icon_get_icon_size(native_tray_icon_t tray_icon) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, native_size_t>(tray_icon, "native_tray_icon_get_icon_size", native_size_t{}, [&](const auto& self) -> native_size_t { return to_c_size(self->GetIconSize()); });
}

void native_tray_icon_set_icon_position(native_tray_icon_t tray_icon, native_tray_icon_position_t position) {
  nativeapi::capi::WithHandleVoid<nativeapi::TrayIcon>(tray_icon, "native_tray_icon_set_icon_position", [&](const auto& self) { self->SetIconPosition(to_cpp_tray_icon_position(position)); });
}

native_tray_icon_position_t native_tray_icon_get_icon_position(native_tray_icon_t tray_icon) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, native_tray_icon_position_t>(tray_icon, "native_tray_icon_get_icon_position", static_cast<native_tray_icon_position_t>(NATIVE_TRAY_ICON_POSITION_LEFT), [&](const auto& self) -> native_tray_icon_position_t { return to_c_tray_icon_position(self->GetIconPosition()); });
}

void native_tray_icon_set_title(native_tray_icon_t tray_icon, const char* title) {
  nativeapi::capi::WithHandleVoid<nativeapi::TrayIcon>(tray_icon, "native_tray_icon_set_title", [&](const auto& self) {
    std::optional<std::string> title_cpp;
    if (title) {
      title_cpp = std::string(title);
    }
    self->SetTitle(title_cpp);
  });
}

char* native_tray_icon_get_title(native_tray_icon_t tray_icon) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, char*>(tray_icon, "native_tray_icon_get_title", nullptr, [&](const auto& self) -> char* { return nativeapi::capi::OptionalToCStr(self->GetTitle()); });
}

void native_tray_icon_set_tooltip(native_tray_icon_t tray_icon, const char* tooltip) {
  nativeapi::capi::WithHandleVoid<nativeapi::TrayIcon>(tray_icon, "native_tray_icon_set_tooltip", [&](const auto& self) {
    std::optional<std::string> tooltip_cpp;
    if (tooltip) {
      tooltip_cpp = std::string(tooltip);
    }
    self->SetTooltip(tooltip_cpp);
  });
}

char* native_tray_icon_get_tooltip(native_tray_icon_t tray_icon) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, char*>(tray_icon, "native_tray_icon_get_tooltip", nullptr, [&](const auto& self) -> char* { return nativeapi::capi::OptionalToCStr(self->GetTooltip()); });
}

void native_tray_icon_set_content_view(native_tray_icon_t tray_icon, native_view_t view) {
  nativeapi::capi::WithHandleVoid<nativeapi::TrayIcon>(tray_icon, "native_tray_icon_set_content_view", [&](const auto& self) {
    auto view_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
    self->SetContentView(view_cpp);
  });
}

native_view_t native_tray_icon_get_content_view(native_tray_icon_t tray_icon) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, native_view_t>(tray_icon, "native_tray_icon_get_content_view", 0, [&](const auto& self) -> native_view_t { return nativeapi::capi::Insert(self->GetContentView()); });
}

void native_tray_icon_set_context_menu(native_tray_icon_t tray_icon, native_menu_t menu) {
  nativeapi::capi::WithHandleVoid<nativeapi::TrayIcon>(tray_icon, "native_tray_icon_set_context_menu", [&](const auto& self) {
    auto menu_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Menu>(menu);
    self->SetContextMenu(menu_cpp);
  });
}

native_menu_t native_tray_icon_get_context_menu(native_tray_icon_t tray_icon) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, native_menu_t>(tray_icon, "native_tray_icon_get_context_menu", 0, [&](const auto& self) -> native_menu_t { return nativeapi::capi::Insert(self->GetContextMenu()); });
}

void native_tray_icon_set_context_menu_trigger(native_tray_icon_t tray_icon, native_context_menu_trigger_t trigger) {
  nativeapi::capi::WithHandleVoid<nativeapi::TrayIcon>(tray_icon, "native_tray_icon_set_context_menu_trigger", [&](const auto& self) { self->SetContextMenuTrigger(to_cpp_context_menu_trigger(trigger)); });
}

native_context_menu_trigger_t native_tray_icon_get_context_menu_trigger(native_tray_icon_t tray_icon) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, native_context_menu_trigger_t>(tray_icon, "native_tray_icon_get_context_menu_trigger", static_cast<native_context_menu_trigger_t>(NATIVE_CONTEXT_MENU_TRIGGER_NONE), [&](const auto& self) -> native_context_menu_trigger_t { return to_c_context_menu_trigger(self->GetContextMenuTrigger()); });
}

void native_tray_icon_configure_platform_defaults(native_tray_icon_t tray_icon) {
  nativeapi::capi::WithHandleVoid<nativeapi::TrayIcon>(tray_icon, "native_tray_icon_configure_platform_defaults", [&](const auto& self) { self->ConfigurePlatformDefaults(); });
}

native_rectangle_t native_tray_icon_get_bounds(native_tray_icon_t tray_icon) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, native_rectangle_t>(tray_icon, "native_tray_icon_get_bounds", native_rectangle_t{}, [&](const auto& self) -> native_rectangle_t { return to_c_rectangle(self->GetBounds()); });
}

bool native_tray_icon_set_visible(native_tray_icon_t tray_icon, bool visible) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, bool>(tray_icon, "native_tray_icon_set_visible", false, [&](const auto& self) -> bool { return self->SetVisible(visible); });
}

bool native_tray_icon_is_visible(native_tray_icon_t tray_icon) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, bool>(tray_icon, "native_tray_icon_is_visible", false, [&](const auto& self) -> bool { return self->IsVisible(); });
}

bool native_tray_icon_open_context_menu(native_tray_icon_t tray_icon) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, bool>(tray_icon, "native_tray_icon_open_context_menu", false, [&](const auto& self) -> bool { return self->OpenContextMenu(); });
}

bool native_tray_icon_close_context_menu(native_tray_icon_t tray_icon) {
  return nativeapi::capi::WithHandle<nativeapi::TrayIcon, bool>(tray_icon, "native_tray_icon_close_context_menu", false, [&](const auto& self) -> bool { return self->CloseContextMenu(); });
}

void* native_tray_icon_get_native_object(native_tray_icon_t tray_icon) { return nativeapi::capi::GetNativeObject<nativeapi::TrayIcon>(tray_icon); }
void native_tray_icon_free(native_tray_icon_t tray_icon) { nativeapi::capi::Release(tray_icon); }
void native_tray_icon_list_free(native_tray_icon_list_t* list) { nativeapi::capi::FreeHandleList<native_tray_icon_list_t, native_tray_icon_t, &native_tray_icon_list_t::tray_icons>(list); }
void native_tray_icon_list_release(native_tray_icon_list_t* list) { nativeapi::capi::ReleaseHandleList<native_tray_icon_list_t, native_tray_icon_t, &native_tray_icon_list_t::tray_icons>(list); }

native_listener_id_t native_tray_icon_add_listener(native_tray_icon_t tray_icon, native_tray_icon_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::TrayIconEvent, native_tray_icon_event_t, to_c_tray_icon_event, free_c_tray_icon_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_tray_icon_add_listener_async(native_tray_icon_t tray_icon, native_tray_icon_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::TrayIconEvent, native_tray_icon_event_t, to_c_tray_icon_event, free_c_tray_icon_event>(*self, callback, std::move(holder), [](const nativeapi::TrayIconEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_tray_icon_remove_listener(native_tray_icon_t tray_icon, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool to_c_tray_icon_event(const nativeapi::TrayIconEvent& event, native_tray_icon_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_tray_icon_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::TrayIconClickedEvent*>(&event)) {
    out->type = NATIVE_TRAY_ICON_EVENT_TYPE_CLICKED;
    out->data.clicked.tray_icon_id = typed->GetTrayIconId();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::TrayIconRightClickedEvent*>(&event)) {
    out->type = NATIVE_TRAY_ICON_EVENT_TYPE_RIGHT_CLICKED;
    out->data.right_clicked.tray_icon_id = typed->GetTrayIconId();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::TrayIconDoubleClickedEvent*>(&event)) {
    out->type = NATIVE_TRAY_ICON_EVENT_TYPE_DOUBLE_CLICKED;
    out->data.double_clicked.tray_icon_id = typed->GetTrayIconId();
    return true;
  }
  return false;
}

void free_c_tray_icon_event(native_tray_icon_event_t* value) {
  if (!value) {
    return;
  }
}

