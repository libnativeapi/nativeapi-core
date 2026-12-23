// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "notification_manager_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../notification_manager.h"

bool native_notification_manager_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_notification_manager_is_supported", false, [&]() -> bool { return nativeapi::NotificationManager::GetInstance().IsSupported(); });
}

bool native_notification_manager_initialize(void) {
  return nativeapi::capi::Call<bool>("native_notification_manager_initialize", false, [&]() -> bool { return nativeapi::NotificationManager::GetInstance().Initialize(); });
}

bool native_notification_manager_initialize_for_app(const char* app_name, native_notification_shortcut_policy_t shortcut_policy) {
  return nativeapi::capi::Call<bool>("native_notification_manager_initialize_for_app", false, [&]() -> bool { return nativeapi::NotificationManager::GetInstance().InitializeForApp(std::string(app_name ? app_name : ""), to_cpp_notification_shortcut_policy(shortcut_policy)); });
}

void native_notification_manager_shutdown(void) {
  nativeapi::capi::CallVoid("native_notification_manager_shutdown", [&]() { nativeapi::NotificationManager::GetInstance().Shutdown(); });
}

bool native_notification_manager_show(const char* title, const char* message, const char* tag, const char* button_label) {
  return nativeapi::capi::Call<bool>("native_notification_manager_show", false, [&]() -> bool { return nativeapi::NotificationManager::GetInstance().Show(std::string(title ? title : ""), std::string(message ? message : ""), std::string(tag ? tag : ""), std::string(button_label ? button_label : "")); });
}

bool native_notification_manager_show_local(const char* tag, const char* title, const char* subtitle, const char* message, bool is_silent, native_string_list_t actions) {
  return nativeapi::capi::Call<bool>("native_notification_manager_show_local", false, [&]() -> bool {
    std::vector<std::string> actions_cpp;
    for (long i = 0; i < actions.count; ++i) {
      actions_cpp.emplace_back(actions.items[i] ? actions.items[i] : "");
    }
    return nativeapi::NotificationManager::GetInstance().ShowLocal(std::string(tag ? tag : ""), std::string(title ? title : ""), std::string(subtitle ? subtitle : ""), std::string(message ? message : ""), is_silent, actions_cpp);
  });
}

bool native_notification_manager_remove(const char* tag) {
  return nativeapi::capi::Call<bool>("native_notification_manager_remove", false, [&]() -> bool { return nativeapi::NotificationManager::GetInstance().Remove(std::string(tag ? tag : "")); });
}

char* native_notification_manager_get_last_error(void) {
  return nativeapi::capi::Call<char*>("native_notification_manager_get_last_error", nullptr, [&]() -> char* { return to_c_str(nativeapi::NotificationManager::GetInstance().GetLastError()); });
}

native_listener_id_t native_notification_manager_add_listener(native_notification_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::NotificationEvent, native_notification_event_t, to_c_notification_event, free_c_notification_event>(nativeapi::NotificationManager::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_notification_manager_add_listener_async(native_notification_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::NotificationEvent, native_notification_event_t, to_c_notification_event, free_c_notification_event>(nativeapi::NotificationManager::GetInstance(), callback, std::move(holder), [](const nativeapi::NotificationEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_notification_manager_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::NotificationManager::GetInstance(), listener_id);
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

