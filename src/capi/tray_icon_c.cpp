// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "tray_icon_c.h"

#include <cstdio>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "string_utils_c.h"
#include "user_data.h"
#include "../foundation/log.h"
#include "event_delivery.h"
#include "../foundation/handle_table.h"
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
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::TrayIcon>());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_create: unexpected exception");
    return 0;
  }
}

native_tray_icon_t native_tray_icon_create_with_identifier(const char* identifier) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::TrayIcon>(std::string(identifier ? identifier : "")));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_create_with_identifier: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_create_with_identifier: unexpected exception");
    return 0;
  }
}

native_tray_icon_t native_tray_icon_create_with_tray(void* tray) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::TrayIcon>(tray));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_create_with_tray: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_create_with_tray: unexpected exception");
    return 0;
  }
}

native_tray_icon_id_t native_tray_icon_get_id(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return 0;
  }
  try {
    return self->GetId();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_id: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_id: unexpected exception");
    return 0;
  }
}

char* native_tray_icon_get_identifier(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetIdentifier());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_identifier: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_identifier: unexpected exception");
    return nullptr;
  }
}

void native_tray_icon_set_icon(native_tray_icon_t tray_icon, native_image_t image) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return;
  }
  try {
    auto image_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(image);
    self->SetIcon(image_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_icon: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_icon: unexpected exception");
    return;
  }
}

native_image_t native_tray_icon_get_icon(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetIcon());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_icon: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_icon: unexpected exception");
    return 0;
  }
}

void native_tray_icon_set_icon_template(native_tray_icon_t tray_icon, bool is_icon_template) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return;
  }
  try {
    self->SetIconTemplate(is_icon_template);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_icon_template: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_icon_template: unexpected exception");
    return;
  }
}

bool native_tray_icon_is_icon_template(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return false;
  }
  try {
    return self->IsIconTemplate();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_is_icon_template: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_is_icon_template: unexpected exception");
    return false;
  }
}

void native_tray_icon_set_icon_size(native_tray_icon_t tray_icon, native_size_t size) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return;
  }
  try {
    nativeapi::Size size_cpp = {};
    if (!try_to_cpp_size(size, size_cpp)) {
        return;
    }
    self->SetIconSize(size_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_icon_size: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_icon_size: unexpected exception");
    return;
  }
}

native_size_t native_tray_icon_get_icon_size(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    native_size_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetIconSize();
    return to_c_size(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_icon_size: unexpected exception: " << e.what());
    native_size_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_icon_size: unexpected exception");
    native_size_t result = {};
    return result;
  }
}

void native_tray_icon_set_icon_position(native_tray_icon_t tray_icon, native_tray_icon_position_t position) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return;
  }
  try {
    self->SetIconPosition(to_cpp_tray_icon_position(position));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_icon_position: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_icon_position: unexpected exception");
    return;
  }
}

native_tray_icon_position_t native_tray_icon_get_icon_position(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return (native_tray_icon_position_t)NATIVE_TRAY_ICON_POSITION_LEFT;
  }
  try {
    return to_c_tray_icon_position(self->GetIconPosition());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_icon_position: unexpected exception: " << e.what());
    return (native_tray_icon_position_t)NATIVE_TRAY_ICON_POSITION_LEFT;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_icon_position: unexpected exception");
    return (native_tray_icon_position_t)NATIVE_TRAY_ICON_POSITION_LEFT;
  }
}

void native_tray_icon_set_title(native_tray_icon_t tray_icon, const char* title) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return;
  }
  try {
    std::optional<std::string> title_cpp;
    if (title) {
      title_cpp = std::string(title);
    }
    self->SetTitle(title_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_title: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_title: unexpected exception");
    return;
  }
}

char* native_tray_icon_get_title(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return nullptr;
  }
  try {
    const auto cpp_result = self->GetTitle();
    return cpp_result ? (cpp_result->empty() ? new char[1]{0} : to_c_str(*cpp_result)) : nullptr;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_title: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_title: unexpected exception");
    return nullptr;
  }
}

void native_tray_icon_set_tooltip(native_tray_icon_t tray_icon, const char* tooltip) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return;
  }
  try {
    std::optional<std::string> tooltip_cpp;
    if (tooltip) {
      tooltip_cpp = std::string(tooltip);
    }
    self->SetTooltip(tooltip_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_tooltip: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_tooltip: unexpected exception");
    return;
  }
}

char* native_tray_icon_get_tooltip(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return nullptr;
  }
  try {
    const auto cpp_result = self->GetTooltip();
    return cpp_result ? (cpp_result->empty() ? new char[1]{0} : to_c_str(*cpp_result)) : nullptr;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_tooltip: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_tooltip: unexpected exception");
    return nullptr;
  }
}

void native_tray_icon_set_content_view(native_tray_icon_t tray_icon, native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return;
  }
  try {
    auto view_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
    self->SetContentView(view_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_content_view: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_content_view: unexpected exception");
    return;
  }
}

native_view_t native_tray_icon_get_content_view(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetContentView());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_content_view: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_content_view: unexpected exception");
    return 0;
  }
}

void native_tray_icon_set_context_menu(native_tray_icon_t tray_icon, native_menu_t menu) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return;
  }
  try {
    auto menu_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Menu>(menu);
    self->SetContextMenu(menu_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_context_menu: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_context_menu: unexpected exception");
    return;
  }
}

native_menu_t native_tray_icon_get_context_menu(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetContextMenu());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_context_menu: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_context_menu: unexpected exception");
    return 0;
  }
}

void native_tray_icon_set_context_menu_trigger(native_tray_icon_t tray_icon, native_context_menu_trigger_t trigger) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return;
  }
  try {
    self->SetContextMenuTrigger(to_cpp_context_menu_trigger(trigger));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_context_menu_trigger: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_context_menu_trigger: unexpected exception");
    return;
  }
}

native_context_menu_trigger_t native_tray_icon_get_context_menu_trigger(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return (native_context_menu_trigger_t)NATIVE_CONTEXT_MENU_TRIGGER_NONE;
  }
  try {
    return to_c_context_menu_trigger(self->GetContextMenuTrigger());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_context_menu_trigger: unexpected exception: " << e.what());
    return (native_context_menu_trigger_t)NATIVE_CONTEXT_MENU_TRIGGER_NONE;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_context_menu_trigger: unexpected exception");
    return (native_context_menu_trigger_t)NATIVE_CONTEXT_MENU_TRIGGER_NONE;
  }
}

native_rectangle_t native_tray_icon_get_bounds(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    native_rectangle_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetBounds();
    return to_c_rectangle(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_bounds: unexpected exception: " << e.what());
    native_rectangle_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_get_bounds: unexpected exception");
    native_rectangle_t result = {};
    return result;
  }
}

bool native_tray_icon_set_visible(native_tray_icon_t tray_icon, bool visible) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return false;
  }
  try {
    return self->SetVisible(visible);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_visible: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_set_visible: unexpected exception");
    return false;
  }
}

bool native_tray_icon_is_visible(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return false;
  }
  try {
    return self->IsVisible();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_is_visible: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_is_visible: unexpected exception");
    return false;
  }
}

bool native_tray_icon_open_context_menu(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return false;
  }
  try {
    return self->OpenContextMenu();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_open_context_menu: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_open_context_menu: unexpected exception");
    return false;
  }
}

bool native_tray_icon_close_context_menu(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return false;
  }
  try {
    return self->CloseContextMenu();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_close_context_menu: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_tray_icon_close_context_menu: unexpected exception");
    return false;
  }
}

void* native_tray_icon_get_native_object(native_tray_icon_t tray_icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return nullptr;
  }
  return self->GetNativeObject();
}

void native_tray_icon_free(native_tray_icon_t tray_icon) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(tray_icon);
}

void native_tray_icon_list_free(native_tray_icon_list_t* list) {
  if (!list || !list->tray_icons) {
    return;
  }
  for (long i = 0; i < list->count; ++i) {
    nativeapi::HandleTable::GetInstance().Release(list->tray_icons[i]);
  }
  delete[] list->tray_icons;
  list->tray_icons = nullptr;
  list->count = 0;
}

void native_tray_icon_list_release(native_tray_icon_list_t* list) {
  if (!list) {
    return;
  }
  delete[] list->tray_icons;
  list->tray_icons = nullptr;
  list->count = 0;
}

native_listener_id_t native_tray_icon_add_listener(native_tray_icon_t tray_icon, native_tray_icon_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) {
    return 0;
  }
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return 0;
  }
  try {
    return static_cast<native_listener_id_t>(self->AddListener<nativeapi::TrayIconEvent>(
        [callback, holder](const nativeapi::TrayIconEvent& event) {
          if (holder->revoked()) return;
          native_tray_icon_event_t c_event = {};
          struct EventGuard {
            native_tray_icon_event_t* value;
            ~EventGuard() { free_c_tray_icon_event(value); }
          } guard{&c_event};
          if (!to_c_tray_icon_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

native_listener_id_t native_tray_icon_add_listener_async(native_tray_icon_t tray_icon, native_tray_icon_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) return 0;
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return 0;
  }
  try {
    auto registration = std::make_shared<nativeapi::capi::EventDeliveryRegistration>(holder);
    return static_cast<native_listener_id_t>(nativeapi::detail::EventListenerDispatch::AddListener<nativeapi::TrayIconEvent>(*self,
        [callback, registration](const nativeapi::TrayIconEvent& event) {
          if (registration->context->holder->revoked()) return;
          std::shared_ptr<nativeapi::EventRequest> request;
          auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
          native_event_delivery_t delivery = 0;
          try {
            auto payload = std::shared_ptr<native_tray_icon_event_t>(new native_tray_icon_event_t{}, [](native_tray_icon_event_t* value) { free_c_tray_icon_event(value); delete value; });
            if (!to_c_tray_icon_event(event, payload.get())) { if (request) request->Cancel(); return; }
            auto* event_pointer = payload.get();
            auto lease = std::make_shared<nativeapi::capi::EventDelivery>(registration->context, std::move(payload), std::move(vote));
            delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
            callback(event_pointer, delivery, registration->context->holder->get());
          } catch (...) {
            if (request) request->Cancel();
            if (delivery) native_event_delivery_complete(delivery, false);
          }
        }, registration->context->active));
  } catch (...) {
    return 0;
  }
}

bool native_tray_icon_remove_listener(native_tray_icon_t tray_icon, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TrayIcon>(tray_icon);
  if (!self) {
    return false;
  }
  try {
    return self->RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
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

