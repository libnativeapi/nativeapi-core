// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "accessibility_manager_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../accessibility_manager.h"

void native_accessibility_display_preferences_free(native_accessibility_display_preferences_t* value) { (void)value; }

void native_accessibility_manager_enable(void) {
  nativeapi::capi::CallVoid("native_accessibility_manager_enable", [&]() { nativeapi::AccessibilityManager::GetInstance().Enable(); });
}

bool native_accessibility_manager_is_enabled(void) {
  return nativeapi::capi::Call<bool>("native_accessibility_manager_is_enabled", false, [&]() -> bool { return nativeapi::AccessibilityManager::GetInstance().IsEnabled(); });
}

bool native_accessibility_manager_open_permission_settings(void) {
  return nativeapi::capi::Call<bool>("native_accessibility_manager_open_permission_settings", false, [&]() -> bool { return nativeapi::AccessibilityManager::GetInstance().OpenPermissionSettings(); });
}

bool native_accessibility_manager_is_display_preferences_supported(void) {
  return nativeapi::capi::Call<bool>("native_accessibility_manager_is_display_preferences_supported", false, [&]() -> bool { return nativeapi::AccessibilityManager::GetInstance().IsDisplayPreferencesSupported(); });
}

native_accessibility_display_preferences_t native_accessibility_manager_get_display_preferences(void) {
  return nativeapi::capi::Call<native_accessibility_display_preferences_t>("native_accessibility_manager_get_display_preferences", native_accessibility_display_preferences_t{}, [&]() -> native_accessibility_display_preferences_t { return to_c_accessibility_display_preferences(nativeapi::AccessibilityManager::GetInstance().GetDisplayPreferences()); });
}

bool native_accessibility_manager_is_announcement_supported(void) {
  return nativeapi::capi::Call<bool>("native_accessibility_manager_is_announcement_supported", false, [&]() -> bool { return nativeapi::AccessibilityManager::GetInstance().IsAnnouncementSupported(); });
}

bool native_accessibility_manager_announce(const char* message, native_accessibility_announcement_priority_t priority) {
  return nativeapi::capi::Call<bool>("native_accessibility_manager_announce", false, [&]() -> bool { return nativeapi::AccessibilityManager::GetInstance().Announce(std::string(message ? message : ""), to_cpp_accessibility_announcement_priority(priority)); });
}

native_listener_id_t native_accessibility_manager_add_listener(native_accessibility_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::AccessibilityEvent, native_accessibility_event_t, to_c_accessibility_event, free_c_accessibility_event>(nativeapi::AccessibilityManager::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_accessibility_manager_add_listener_async(native_accessibility_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::AccessibilityEvent, native_accessibility_event_t, to_c_accessibility_event, free_c_accessibility_event>(nativeapi::AccessibilityManager::GetInstance(), callback, std::move(holder), [](const nativeapi::AccessibilityEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_accessibility_manager_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::AccessibilityManager::GetInstance(), listener_id);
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

