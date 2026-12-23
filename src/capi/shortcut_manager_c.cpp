// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "shortcut_manager_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../shortcut.h"
#include "shortcut_c.h"
#include "../shortcut_manager.h"

bool native_shortcut_manager_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_shortcut_manager_is_supported", false, [&]() -> bool { return nativeapi::ShortcutManager::GetInstance().IsSupported(); });
}

native_shortcut_t native_shortcut_manager_register_with_accelerator_and_callback(const char* accelerator, native_shortcut_manager_register_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  return nativeapi::capi::Call<native_shortcut_t>("native_shortcut_manager_register_with_accelerator_and_callback", 0, [&]() -> native_shortcut_t {
    std::function<void()> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder]() { if (!callback_holder->revoked()) callback(callback_holder->get()); };
    }
    return nativeapi::capi::Insert(nativeapi::ShortcutManager::GetInstance().Register(std::string(accelerator ? accelerator : ""), callback_cpp));
  });
}

native_shortcut_t native_shortcut_manager_register_with_options(native_shortcut_options_t options) {
  return nativeapi::capi::Call<native_shortcut_t>("native_shortcut_manager_register_with_options", 0, [&]() -> native_shortcut_t {
    nativeapi::ShortcutOptions options_cpp = {};
    if (!try_to_cpp_shortcut_options(options, options_cpp)) {
        return 0;
    }
    return nativeapi::capi::Insert(nativeapi::ShortcutManager::GetInstance().Register(options_cpp));
  });
}

native_shortcut_id_t native_shortcut_manager_request_registration(native_shortcut_options_t options, const char* registration_key) {
  return nativeapi::capi::Call<native_shortcut_id_t>("native_shortcut_manager_request_registration", 0, [&]() -> native_shortcut_id_t {
    nativeapi::ShortcutOptions options_cpp = {};
    if (!try_to_cpp_shortcut_options(options, options_cpp)) {
        return 0;
    }
    return nativeapi::ShortcutManager::GetInstance().RequestRegistration(options_cpp, std::string(registration_key ? registration_key : ""));
  });
}

bool native_shortcut_manager_cancel_registration(native_shortcut_id_t request_id) {
  return nativeapi::capi::Call<bool>("native_shortcut_manager_cancel_registration", false, [&]() -> bool { return nativeapi::ShortcutManager::GetInstance().CancelRegistration(request_id); });
}

unsigned long native_shortcut_manager_cancel_pending_registrations(const char* registration_key_prefix) {
  return nativeapi::capi::Call<unsigned long>("native_shortcut_manager_cancel_pending_registrations", 0, [&]() -> unsigned long { return nativeapi::ShortcutManager::GetInstance().CancelPendingRegistrations(std::string(registration_key_prefix ? registration_key_prefix : "")); });
}

bool native_shortcut_manager_is_registration_pending(native_shortcut_id_t request_id) {
  return nativeapi::capi::Call<bool>("native_shortcut_manager_is_registration_pending", false, [&]() -> bool { return nativeapi::ShortcutManager::GetInstance().IsRegistrationPending(request_id); });
}

bool native_shortcut_manager_unregister_with_id(native_shortcut_id_t id) {
  return nativeapi::capi::Call<bool>("native_shortcut_manager_unregister_with_id", false, [&]() -> bool { return nativeapi::ShortcutManager::GetInstance().Unregister(id); });
}

bool native_shortcut_manager_unregister_with_accelerator(const char* accelerator) {
  return nativeapi::capi::Call<bool>("native_shortcut_manager_unregister_with_accelerator", false, [&]() -> bool { return nativeapi::ShortcutManager::GetInstance().Unregister(std::string(accelerator ? accelerator : "")); });
}

int native_shortcut_manager_unregister_all(void) {
  return nativeapi::capi::Call<int>("native_shortcut_manager_unregister_all", 0, [&]() -> int { return nativeapi::ShortcutManager::GetInstance().UnregisterAll(); });
}

native_shortcut_t native_shortcut_manager_get_with_id(native_shortcut_id_t id) {
  return nativeapi::capi::Call<native_shortcut_t>("native_shortcut_manager_get_with_id", 0, [&]() -> native_shortcut_t { return nativeapi::capi::Insert(nativeapi::ShortcutManager::GetInstance().Get(id)); });
}

native_shortcut_t native_shortcut_manager_get_with_accelerator(const char* accelerator) {
  return nativeapi::capi::Call<native_shortcut_t>("native_shortcut_manager_get_with_accelerator", 0, [&]() -> native_shortcut_t { return nativeapi::capi::Insert(nativeapi::ShortcutManager::GetInstance().Get(std::string(accelerator ? accelerator : ""))); });
}

native_shortcut_list_t native_shortcut_manager_get_all(void) {
  return nativeapi::capi::Call<native_shortcut_list_t>("native_shortcut_manager_get_all", native_shortcut_list_t{}, [&]() -> native_shortcut_list_t { return nativeapi::capi::MakeSharedHandleList<native_shortcut_list_t, native_shortcut_t, &native_shortcut_list_t::shortcuts>(nativeapi::ShortcutManager::GetInstance().GetAll()); });
}

native_shortcut_list_t native_shortcut_manager_get_by_scope(native_shortcut_scope_t scope) {
  return nativeapi::capi::Call<native_shortcut_list_t>("native_shortcut_manager_get_by_scope", native_shortcut_list_t{}, [&]() -> native_shortcut_list_t { return nativeapi::capi::MakeSharedHandleList<native_shortcut_list_t, native_shortcut_t, &native_shortcut_list_t::shortcuts>(nativeapi::ShortcutManager::GetInstance().GetByScope(to_cpp_shortcut_scope(scope))); });
}

bool native_shortcut_manager_is_available(const char* accelerator) {
  return nativeapi::capi::Call<bool>("native_shortcut_manager_is_available", false, [&]() -> bool { return nativeapi::ShortcutManager::GetInstance().IsAvailable(std::string(accelerator ? accelerator : "")); });
}

bool native_shortcut_manager_is_valid_accelerator(const char* accelerator) {
  return nativeapi::capi::Call<bool>("native_shortcut_manager_is_valid_accelerator", false, [&]() -> bool { return nativeapi::ShortcutManager::GetInstance().IsValidAccelerator(std::string(accelerator ? accelerator : "")); });
}

void native_shortcut_manager_set_enabled(bool enabled) {
  nativeapi::capi::CallVoid("native_shortcut_manager_set_enabled", [&]() { nativeapi::ShortcutManager::GetInstance().SetEnabled(enabled); });
}

bool native_shortcut_manager_is_enabled(void) {
  return nativeapi::capi::Call<bool>("native_shortcut_manager_is_enabled", false, [&]() -> bool { return nativeapi::ShortcutManager::GetInstance().IsEnabled(); });
}

void native_shortcut_manager_emit_shortcut_activated(native_shortcut_id_t id, const char* accelerator) {
  nativeapi::capi::CallVoid("native_shortcut_manager_emit_shortcut_activated", [&]() { nativeapi::ShortcutManager::GetInstance().EmitShortcutActivated(id, std::string(accelerator ? accelerator : "")); });
}

native_listener_id_t native_shortcut_manager_add_listener(native_shortcut_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::ShortcutEvent, native_shortcut_event_t, to_c_shortcut_event, free_c_shortcut_event>(nativeapi::ShortcutManager::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_shortcut_manager_add_listener_async(native_shortcut_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::ShortcutEvent, native_shortcut_event_t, to_c_shortcut_event, free_c_shortcut_event>(nativeapi::ShortcutManager::GetInstance(), callback, std::move(holder), [](const nativeapi::ShortcutEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_shortcut_manager_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::ShortcutManager::GetInstance(), listener_id);
}

