// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "font_manager_c.h"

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
#include "../font_manager.h"

void native_font_family_info_free(native_font_family_info_t* value) {
  if (!value) {
    return;
  }
  free_c_str(value->name);
  value->name = nullptr;
  free_c_str(value->display_name);
  value->display_name = nullptr;
}

bool native_font_manager_is_supported(void) {
  try {
    return nativeapi::FontManager::GetInstance().IsSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_font_manager_is_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_font_manager_is_supported: unexpected exception");
    return false;
  }
}

native_string_list_t native_font_manager_get_families(void) {
  try {
    return to_c_string_list(nativeapi::FontManager::GetInstance().GetFamilies());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_font_manager_get_families: unexpected exception: " << e.what());
    native_string_list_t empty = {};
    return empty;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_font_manager_get_families: unexpected exception");
    native_string_list_t empty = {};
    return empty;
  }
}

native_string_map_t native_font_manager_get_family_display_names(void) {
  try {
    return to_c_string_map(nativeapi::FontManager::GetInstance().GetFamilyDisplayNames());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_font_manager_get_family_display_names: unexpected exception: " << e.what());
    native_string_map_t empty = {};
    return empty;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_font_manager_get_family_display_names: unexpected exception");
    native_string_map_t empty = {};
    return empty;
  }
}

native_font_family_info_t native_font_manager_get_family_info(const char* family_name) {
  try {
    const auto cpp_result = nativeapi::FontManager::GetInstance().GetFamilyInfo(std::string(family_name ? family_name : ""));
    return to_c_font_family_info(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_font_manager_get_family_info: unexpected exception: " << e.what());
    native_font_family_info_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_font_manager_get_family_info: unexpected exception");
    native_font_family_info_t result = {};
    return result;
  }
}

bool native_font_manager_has_family(const char* family_name) {
  try {
    return nativeapi::FontManager::GetInstance().HasFamily(std::string(family_name ? family_name : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_font_manager_has_family: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_font_manager_has_family: unexpected exception");
    return false;
  }
}

bool native_font_manager_refresh(void) {
  try {
    return nativeapi::FontManager::GetInstance().Refresh();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_font_manager_refresh: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_font_manager_refresh: unexpected exception");
    return false;
  }
}

native_listener_id_t native_font_manager_add_listener(native_font_manager_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) {
    return 0;
  }
  try {
    return static_cast<native_listener_id_t>(nativeapi::FontManager::GetInstance().AddListener<nativeapi::FontManagerEvent>(
        [callback, holder](const nativeapi::FontManagerEvent& event) {
          if (holder->revoked()) return;
          native_font_manager_event_t c_event = {};
          struct EventGuard {
            native_font_manager_event_t* value;
            ~EventGuard() { free_c_font_manager_event(value); }
          } guard{&c_event};
          if (!to_c_font_manager_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

native_listener_id_t native_font_manager_add_listener_async(native_font_manager_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) return 0;
  try {
    auto registration = std::make_shared<nativeapi::capi::EventDeliveryRegistration>(holder);
    return static_cast<native_listener_id_t>(nativeapi::detail::EventListenerDispatch::AddListener<nativeapi::FontManagerEvent>(nativeapi::FontManager::GetInstance(),
        [callback, registration](const nativeapi::FontManagerEvent& event) {
          if (registration->context->holder->revoked()) return;
          std::shared_ptr<nativeapi::EventRequest> request;
          auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
          native_event_delivery_t delivery = 0;
          try {
            auto payload = std::shared_ptr<native_font_manager_event_t>(new native_font_manager_event_t{}, [](native_font_manager_event_t* value) { free_c_font_manager_event(value); delete value; });
            if (!to_c_font_manager_event(event, payload.get())) { if (request) request->Cancel(); return; }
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

bool native_font_manager_remove_listener(native_listener_id_t listener_id) {
  try {
    return nativeapi::FontManager::GetInstance().RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
}

bool to_c_font_manager_event(const nativeapi::FontManagerEvent& event, native_font_manager_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_font_manager_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::FontListChangedEvent*>(&event)) {
    out->type = NATIVE_FONT_MANAGER_EVENT_TYPE_FONT_LIST_CHANGED;
    out->data.font_list_changed.added_families = to_c_string_list(typed->GetAddedFamilies());
    out->data.font_list_changed.removed_families = to_c_string_list(typed->GetRemovedFamilies());
    return true;
  }
  return false;
}

void free_c_font_manager_event(native_font_manager_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_FONT_MANAGER_EVENT_TYPE_FONT_LIST_CHANGED) {
    native_string_list_free(&value->data.font_list_changed.added_families);
    native_string_list_free(&value->data.font_list_changed.removed_families);
  }
}

