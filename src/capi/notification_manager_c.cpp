// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "notification_manager_c.h"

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
#include "../notification_manager.h"

bool native_notification_manager_is_supported(void) {
  try {
    return nativeapi::NotificationManager::GetInstance().IsSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_is_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_is_supported: unexpected exception");
    return false;
  }
}

bool native_notification_manager_initialize(void) {
  try {
    return nativeapi::NotificationManager::GetInstance().Initialize();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_initialize: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_initialize: unexpected exception");
    return false;
  }
}

bool native_notification_manager_initialize_for_app(const char* app_name, native_notification_shortcut_policy_t shortcut_policy) {
  try {
    return nativeapi::NotificationManager::GetInstance().InitializeForApp(std::string(app_name ? app_name : ""), to_cpp_notification_shortcut_policy(shortcut_policy));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_initialize_for_app: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_initialize_for_app: unexpected exception");
    return false;
  }
}

void native_notification_manager_shutdown(void) {
  try {
    nativeapi::NotificationManager::GetInstance().Shutdown();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_shutdown: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_shutdown: unexpected exception");
    return;
  }
}

bool native_notification_manager_show(const char* title, const char* message, const char* tag, const char* button_label) {
  try {
    return nativeapi::NotificationManager::GetInstance().Show(std::string(title ? title : ""), std::string(message ? message : ""), std::string(tag ? tag : ""), std::string(button_label ? button_label : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_show: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_show: unexpected exception");
    return false;
  }
}

bool native_notification_manager_show_local(const char* tag, const char* title, const char* subtitle, const char* message, bool is_silent, native_string_list_t actions) {
  try {
    std::vector<std::string> actions_cpp;
    for (long i = 0; i < actions.count; ++i) {
      actions_cpp.emplace_back(actions.items[i] ? actions.items[i] : "");
    }
    return nativeapi::NotificationManager::GetInstance().ShowLocal(std::string(tag ? tag : ""), std::string(title ? title : ""), std::string(subtitle ? subtitle : ""), std::string(message ? message : ""), is_silent, actions_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_show_local: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_show_local: unexpected exception");
    return false;
  }
}

bool native_notification_manager_remove(const char* tag) {
  try {
    return nativeapi::NotificationManager::GetInstance().Remove(std::string(tag ? tag : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_remove: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_remove: unexpected exception");
    return false;
  }
}

char* native_notification_manager_get_last_error(void) {
  try {
    return to_c_str(nativeapi::NotificationManager::GetInstance().GetLastError());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_get_last_error: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_notification_manager_get_last_error: unexpected exception");
    return nullptr;
  }
}

native_listener_id_t native_notification_manager_add_listener(native_notification_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) {
    return 0;
  }
  try {
    return static_cast<native_listener_id_t>(nativeapi::NotificationManager::GetInstance().AddListener<nativeapi::NotificationEvent>(
        [callback, holder](const nativeapi::NotificationEvent& event) {
          if (holder->revoked()) return;
          native_notification_event_t c_event = {};
          struct EventGuard {
            native_notification_event_t* value;
            ~EventGuard() { free_c_notification_event(value); }
          } guard{&c_event};
          if (!to_c_notification_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

native_listener_id_t native_notification_manager_add_listener_async(native_notification_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) return 0;
  try {
    auto registration = std::make_shared<nativeapi::capi::EventDeliveryRegistration>(holder);
    return static_cast<native_listener_id_t>(nativeapi::detail::EventListenerDispatch::AddListener<nativeapi::NotificationEvent>(nativeapi::NotificationManager::GetInstance(),
        [callback, registration](const nativeapi::NotificationEvent& event) {
          if (registration->context->holder->revoked()) return;
          std::shared_ptr<nativeapi::EventRequest> request;
          auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
          native_event_delivery_t delivery = 0;
          try {
            auto payload = std::shared_ptr<native_notification_event_t>(new native_notification_event_t{}, [](native_notification_event_t* value) { free_c_notification_event(value); delete value; });
            if (!to_c_notification_event(event, payload.get())) { if (request) request->Cancel(); return; }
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

bool native_notification_manager_remove_listener(native_listener_id_t listener_id) {
  try {
    return nativeapi::NotificationManager::GetInstance().RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
}

bool to_c_notification_event(const nativeapi::NotificationEvent& event, native_notification_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_notification_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::NotificationActivatedEvent*>(&event)) {
    out->type = NATIVE_NOTIFICATION_EVENT_TYPE_ACTIVATED;
    out->data.activated.argument = to_c_str(typed->GetArgument());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::NotificationShownEvent*>(&event)) {
    out->type = NATIVE_NOTIFICATION_EVENT_TYPE_SHOWN;
    out->data.shown.tag = to_c_str(typed->GetTag());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::NotificationClosedEvent*>(&event)) {
    out->type = NATIVE_NOTIFICATION_EVENT_TYPE_CLOSED;
    out->data.closed.tag = to_c_str(typed->GetTag());
    out->data.closed.reason = to_c_notification_close_reason(typed->GetReason());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::NotificationFailedEvent*>(&event)) {
    out->type = NATIVE_NOTIFICATION_EVENT_TYPE_FAILED;
    out->data.failed.tag = to_c_str(typed->GetTag());
    out->data.failed.message = to_c_str(typed->GetMessage());
    return true;
  }
  return false;
}

void free_c_notification_event(native_notification_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_NOTIFICATION_EVENT_TYPE_ACTIVATED) {
    free_c_str(value->data.activated.argument);
    value->data.activated.argument = nullptr;
  }
  if (value->type == NATIVE_NOTIFICATION_EVENT_TYPE_SHOWN) {
    free_c_str(value->data.shown.tag);
    value->data.shown.tag = nullptr;
  }
  if (value->type == NATIVE_NOTIFICATION_EVENT_TYPE_CLOSED) {
    free_c_str(value->data.closed.tag);
    value->data.closed.tag = nullptr;
  }
  if (value->type == NATIVE_NOTIFICATION_EVENT_TYPE_FAILED) {
    free_c_str(value->data.failed.tag);
    value->data.failed.tag = nullptr;
    free_c_str(value->data.failed.message);
    value->data.failed.message = nullptr;
  }
}

