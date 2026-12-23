// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "accessibility_manager_c.h"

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
#include "../accessibility_manager.h"

void native_accessibility_display_preferences_free(native_accessibility_display_preferences_t* value) {
  if (!value) {
    return;
  }
}

void native_accessibility_manager_enable(void) {
  try {
    nativeapi::AccessibilityManager::GetInstance().Enable();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_enable: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_enable: unexpected exception");
    return;
  }
}

bool native_accessibility_manager_is_enabled(void) {
  try {
    return nativeapi::AccessibilityManager::GetInstance().IsEnabled();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_is_enabled: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_is_enabled: unexpected exception");
    return false;
  }
}

bool native_accessibility_manager_is_display_preferences_supported(void) {
  try {
    return nativeapi::AccessibilityManager::GetInstance().IsDisplayPreferencesSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_is_display_preferences_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_is_display_preferences_supported: unexpected exception");
    return false;
  }
}

native_accessibility_display_preferences_t native_accessibility_manager_get_display_preferences(void) {
  try {
    const auto cpp_result = nativeapi::AccessibilityManager::GetInstance().GetDisplayPreferences();
    return to_c_accessibility_display_preferences(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_get_display_preferences: unexpected exception: " << e.what());
    native_accessibility_display_preferences_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_get_display_preferences: unexpected exception");
    native_accessibility_display_preferences_t result = {};
    return result;
  }
}

bool native_accessibility_manager_is_announcement_supported(void) {
  try {
    return nativeapi::AccessibilityManager::GetInstance().IsAnnouncementSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_is_announcement_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_is_announcement_supported: unexpected exception");
    return false;
  }
}

bool native_accessibility_manager_announce(const char* message, native_accessibility_announcement_priority_t priority) {
  try {
    return nativeapi::AccessibilityManager::GetInstance().Announce(std::string(message ? message : ""), to_cpp_accessibility_announcement_priority(priority));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_announce: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_announce: unexpected exception");
    return false;
  }
}

native_listener_id_t native_accessibility_manager_add_listener(native_accessibility_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) {
    return 0;
  }
  try {
    return static_cast<native_listener_id_t>(nativeapi::AccessibilityManager::GetInstance().AddListener<nativeapi::AccessibilityEvent>(
        [callback, holder](const nativeapi::AccessibilityEvent& event) {
          if (holder->revoked()) return;
          native_accessibility_event_t c_event = {};
          struct EventGuard {
            native_accessibility_event_t* value;
            ~EventGuard() { free_c_accessibility_event(value); }
          } guard{&c_event};
          if (!to_c_accessibility_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

native_listener_id_t native_accessibility_manager_add_listener_async(native_accessibility_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) return 0;
  try {
    auto registration = std::make_shared<nativeapi::capi::EventDeliveryRegistration>(holder);
    return static_cast<native_listener_id_t>(nativeapi::detail::EventListenerDispatch::AddListener<nativeapi::AccessibilityEvent>(nativeapi::AccessibilityManager::GetInstance(),
        [callback, registration](const nativeapi::AccessibilityEvent& event) {
          if (registration->context->holder->revoked()) return;
          std::shared_ptr<nativeapi::EventRequest> request;
          auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
          native_event_delivery_t delivery = 0;
          try {
            auto payload = std::shared_ptr<native_accessibility_event_t>(new native_accessibility_event_t{}, [](native_accessibility_event_t* value) { free_c_accessibility_event(value); delete value; });
            if (!to_c_accessibility_event(event, payload.get())) { if (request) request->Cancel(); return; }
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

bool native_accessibility_manager_remove_listener(native_listener_id_t listener_id) {
  try {
    return nativeapi::AccessibilityManager::GetInstance().RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
}

bool to_c_accessibility_event(const nativeapi::AccessibilityEvent& event, native_accessibility_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_accessibility_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::AccessibilityDisplayPreferencesChangedEvent*>(&event)) {
    out->type = NATIVE_ACCESSIBILITY_EVENT_TYPE_DISPLAY_PREFERENCES_CHANGED;
    out->data.display_preferences_changed.preferences = to_c_accessibility_display_preferences(typed->GetPreferences());
    return true;
  }
  return false;
}

void free_c_accessibility_event(native_accessibility_event_t* value) {
  if (!value) {
    return;
  }
}

