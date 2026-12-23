// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "shortcut_c.h"
#include "capi_helpers.h"
#include "../shortcut.h"

void native_shortcut_options_free(native_shortcut_options_t* value) {
  if (!value) return;
  free_c_str(value->accelerator);
  value->accelerator = nullptr;
  free_c_str(value->description);
  value->description = nullptr;
}

native_shortcut_t native_shortcut_create_with_id_and_options(native_shortcut_id_t id, native_shortcut_options_t options) {
  return nativeapi::capi::Call<native_shortcut_t>("native_shortcut_create_with_id_and_options", 0, [&]() -> native_shortcut_t {
    nativeapi::ShortcutOptions options_cpp = {};
    if (!try_to_cpp_shortcut_options(options, options_cpp)) {
        return 0;
    }
    return nativeapi::capi::Insert(std::make_shared<nativeapi::Shortcut>(id, options_cpp));
  });
}

native_shortcut_t native_shortcut_create_with_id_and_accelerator_and_callback(native_shortcut_id_t id, const char* accelerator, native_shortcut_create_with_id_and_accelerator_and_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  return nativeapi::capi::Call<native_shortcut_t>("native_shortcut_create_with_id_and_accelerator_and_callback", 0, [&]() -> native_shortcut_t {
    std::function<void()> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder]() { if (!callback_holder->revoked()) callback(callback_holder->get()); };
    }
    return nativeapi::capi::Insert(std::make_shared<nativeapi::Shortcut>(id, std::string(accelerator ? accelerator : ""), callback_cpp));
  });
}

native_shortcut_id_t native_shortcut_get_id(native_shortcut_t shortcut) {
  return nativeapi::capi::WithHandle<nativeapi::Shortcut, native_shortcut_id_t>(shortcut, "native_shortcut_get_id", 0, [&](const auto& self) -> native_shortcut_id_t { return self->GetId(); });
}

char* native_shortcut_get_accelerator(native_shortcut_t shortcut) {
  return nativeapi::capi::WithHandle<nativeapi::Shortcut, char*>(shortcut, "native_shortcut_get_accelerator", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetAccelerator()); });
}

char* native_shortcut_get_registration_key(native_shortcut_t shortcut) {
  return nativeapi::capi::WithHandle<nativeapi::Shortcut, char*>(shortcut, "native_shortcut_get_registration_key", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetRegistrationKey()); });
}

char* native_shortcut_get_trigger_description(native_shortcut_t shortcut) {
  return nativeapi::capi::WithHandle<nativeapi::Shortcut, char*>(shortcut, "native_shortcut_get_trigger_description", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetTriggerDescription()); });
}

char* native_shortcut_get_description(native_shortcut_t shortcut) {
  return nativeapi::capi::WithHandle<nativeapi::Shortcut, char*>(shortcut, "native_shortcut_get_description", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetDescription()); });
}

void native_shortcut_set_description(native_shortcut_t shortcut, const char* description) {
  nativeapi::capi::WithHandleVoid<nativeapi::Shortcut>(shortcut, "native_shortcut_set_description", [&](const auto& self) { self->SetDescription(std::string(description ? description : "")); });
}

native_shortcut_scope_t native_shortcut_get_scope(native_shortcut_t shortcut) {
  return nativeapi::capi::WithHandle<nativeapi::Shortcut, native_shortcut_scope_t>(shortcut, "native_shortcut_get_scope", static_cast<native_shortcut_scope_t>(NATIVE_SHORTCUT_SCOPE_GLOBAL), [&](const auto& self) -> native_shortcut_scope_t { return to_c_shortcut_scope(self->GetScope()); });
}

void native_shortcut_set_enabled(native_shortcut_t shortcut, bool enabled) {
  nativeapi::capi::WithHandleVoid<nativeapi::Shortcut>(shortcut, "native_shortcut_set_enabled", [&](const auto& self) { self->SetEnabled(enabled); });
}

bool native_shortcut_is_enabled(native_shortcut_t shortcut) {
  return nativeapi::capi::WithHandle<nativeapi::Shortcut, bool>(shortcut, "native_shortcut_is_enabled", false, [&](const auto& self) -> bool { return self->IsEnabled(); });
}

void native_shortcut_invoke(native_shortcut_t shortcut) {
  nativeapi::capi::WithHandleVoid<nativeapi::Shortcut>(shortcut, "native_shortcut_invoke", [&](const auto& self) { self->Invoke(); });
}

void native_shortcut_set_callback(native_shortcut_t shortcut, native_shortcut_set_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::Shortcut>(shortcut, "native_shortcut_set_callback", [&](const auto& self) {
    std::function<void()> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder]() { if (!callback_holder->revoked()) callback(callback_holder->get()); };
    }
    self->SetCallback(callback_cpp);
  });
}

void native_shortcut_free(native_shortcut_t shortcut) { nativeapi::capi::Release(shortcut); }
void native_shortcut_list_free(native_shortcut_list_t* list) { nativeapi::capi::FreeHandleList<native_shortcut_list_t, native_shortcut_t, &native_shortcut_list_t::shortcuts>(list); }
void native_shortcut_list_release(native_shortcut_list_t* list) { nativeapi::capi::ReleaseHandleList<native_shortcut_list_t, native_shortcut_t, &native_shortcut_list_t::shortcuts>(list); }

bool to_c_shortcut_event(const nativeapi::ShortcutEvent& event, native_shortcut_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_shortcut_event_t{};
  out->shortcut_id = event.GetShortcutId();
  out->accelerator = to_c_str(event.GetAccelerator());
  if (const auto* typed = dynamic_cast<const nativeapi::ShortcutActivatedEvent*>(&event)) {
    out->type = NATIVE_SHORTCUT_EVENT_TYPE_ACTIVATED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ShortcutRegisteredEvent*>(&event)) {
    out->type = NATIVE_SHORTCUT_EVENT_TYPE_REGISTERED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ShortcutUnregisteredEvent*>(&event)) {
    out->type = NATIVE_SHORTCUT_EVENT_TYPE_UNREGISTERED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ShortcutRegistrationFailedEvent*>(&event)) {
    out->type = NATIVE_SHORTCUT_EVENT_TYPE_REGISTRATION_FAILED;
    out->data.registration_failed.error_message = to_c_str(typed->GetErrorMessage());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ShortcutReleasedEvent*>(&event)) {
    out->type = NATIVE_SHORTCUT_EVENT_TYPE_RELEASED;
    (void)typed;
    return true;
  }
  return false;
}

void free_c_shortcut_event(native_shortcut_event_t* value) {
  if (!value) {
    return;
  }
  free_c_str(value->accelerator);
  value->accelerator = nullptr;
  if (value->type == NATIVE_SHORTCUT_EVENT_TYPE_REGISTRATION_FAILED) {
    free_c_str(value->data.registration_failed.error_message);
    value->data.registration_failed.error_message = nullptr;
  }
}

