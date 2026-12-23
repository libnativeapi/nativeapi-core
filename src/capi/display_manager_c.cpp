// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "display_manager_c.h"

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
#include "../display.h"
#include "display_c.h"
#include "../display_manager.h"

native_display_list_t native_display_manager_get_all(void) {
  try {
    const auto items = nativeapi::DisplayManager::GetInstance().GetAll();
    native_display_list_t list = {};
    if (items.empty()) {
      return list;
    }
    list.displays = new (std::nothrow) native_display_t[items.size()]();
    if (!list.displays) {
      return list;
    }
    size_t inserted = 0;
    try {
      for (size_t i = 0; i < items.size(); ++i) {
        list.displays[i] = nativeapi::HandleTable::GetInstance().Insert(items[i]);
        ++inserted;
      }
    } catch (...) {
      for (size_t i = 0; i < inserted; ++i) {
        nativeapi::HandleTable::GetInstance().Release(list.displays[i]);
      }
      delete[] list.displays;
      list.displays = nullptr;
      list.count = 0;
      throw;
    }
    list.count = static_cast<long>(items.size());
    return list;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_manager_get_all: unexpected exception: " << e.what());
    native_display_list_t empty = {};
    return empty;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_manager_get_all: unexpected exception");
    native_display_list_t empty = {};
    return empty;
  }
}

native_display_t native_display_manager_get_primary(void) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(nativeapi::DisplayManager::GetInstance().GetPrimary());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_manager_get_primary: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_manager_get_primary: unexpected exception");
    return 0;
  }
}

native_point_t native_display_manager_get_cursor_position(void) {
  try {
    const auto cpp_result = nativeapi::DisplayManager::GetInstance().GetCursorPosition();
    return to_c_point(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_manager_get_cursor_position: unexpected exception: " << e.what());
    native_point_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_manager_get_cursor_position: unexpected exception");
    native_point_t result = {};
    return result;
  }
}

native_listener_id_t native_display_manager_add_listener(native_display_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) {
    return 0;
  }
  try {
    return static_cast<native_listener_id_t>(nativeapi::DisplayManager::GetInstance().AddListener<nativeapi::DisplayEvent>(
        [callback, holder](const nativeapi::DisplayEvent& event) {
          if (holder->revoked()) return;
          native_display_event_t c_event = {};
          struct EventGuard {
            native_display_event_t* value;
            ~EventGuard() { free_c_display_event(value); }
          } guard{&c_event};
          if (!to_c_display_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

native_listener_id_t native_display_manager_add_listener_async(native_display_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) return 0;
  try {
    auto registration = std::make_shared<nativeapi::capi::EventDeliveryRegistration>(holder);
    return static_cast<native_listener_id_t>(nativeapi::detail::EventListenerDispatch::AddListener<nativeapi::DisplayEvent>(nativeapi::DisplayManager::GetInstance(),
        [callback, registration](const nativeapi::DisplayEvent& event) {
          if (registration->context->holder->revoked()) return;
          std::shared_ptr<nativeapi::EventRequest> request;
          auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
          native_event_delivery_t delivery = 0;
          try {
            auto payload = std::shared_ptr<native_display_event_t>(new native_display_event_t{}, [](native_display_event_t* value) { free_c_display_event(value); delete value; });
            if (!to_c_display_event(event, payload.get())) { if (request) request->Cancel(); return; }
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

bool native_display_manager_remove_listener(native_listener_id_t listener_id) {
  try {
    return nativeapi::DisplayManager::GetInstance().RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
}

