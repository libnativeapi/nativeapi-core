// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "secure_storage_c.h"
#include "capi_helpers.h"
#include "../secure_storage.h"

void native_secure_read_result_free(native_secure_read_result_t* value) {
  if (!value) return;
  free_c_str(value->value);
  value->value = nullptr;
}

native_secure_storage_t native_secure_storage_create(void) {
  return nativeapi::capi::Call<native_secure_storage_t>("native_secure_storage_create", 0, [&]() -> native_secure_storage_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::SecureStorage>()); });
}

native_secure_storage_t native_secure_storage_create_with_scope(const char* scope) {
  return nativeapi::capi::Call<native_secure_storage_t>("native_secure_storage_create_with_scope", 0, [&]() -> native_secure_storage_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::SecureStorage>(std::string(scope ? scope : ""))); });
}

bool native_secure_storage_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_secure_storage_is_supported", false, [&]() -> bool { return nativeapi::SecureStorage::IsSupported(); });
}

bool native_secure_storage_is_available(void) {
  return nativeapi::capi::Call<bool>("native_secure_storage_is_available", false, [&]() -> bool { return nativeapi::SecureStorage::IsAvailable(); });
}

void native_secure_storage_set_accessibility(native_secure_storage_t secure_storage, native_secure_storage_accessibility_t accessibility) {
  nativeapi::capi::WithHandleVoid<nativeapi::SecureStorage>(secure_storage, "native_secure_storage_set_accessibility", [&](const auto& self) { self->SetAccessibility(to_cpp_secure_storage_accessibility(accessibility)); });
}

native_secure_storage_accessibility_t native_secure_storage_get_accessibility(native_secure_storage_t secure_storage) {
  return nativeapi::capi::WithHandle<nativeapi::SecureStorage, native_secure_storage_accessibility_t>(secure_storage, "native_secure_storage_get_accessibility", static_cast<native_secure_storage_accessibility_t>(NATIVE_SECURE_STORAGE_ACCESSIBILITY_AFTER_FIRST_UNLOCK), [&](const auto& self) -> native_secure_storage_accessibility_t { return to_c_secure_storage_accessibility(self->GetAccessibility()); });
}

void native_secure_storage_set_interaction_allowed(native_secure_storage_t secure_storage, bool is_interaction_allowed) {
  nativeapi::capi::WithHandleVoid<nativeapi::SecureStorage>(secure_storage, "native_secure_storage_set_interaction_allowed", [&](const auto& self) { self->SetInteractionAllowed(is_interaction_allowed); });
}

bool native_secure_storage_is_interaction_allowed(native_secure_storage_t secure_storage) {
  return nativeapi::capi::WithHandle<nativeapi::SecureStorage, bool>(secure_storage, "native_secure_storage_is_interaction_allowed", false, [&](const auto& self) -> bool { return self->IsInteractionAllowed(); });
}

bool native_secure_storage_set(native_secure_storage_t secure_storage, const char* key, const char* value) {
  return nativeapi::capi::WithHandle<nativeapi::SecureStorage, bool>(secure_storage, "native_secure_storage_set", false, [&](const auto& self) -> bool { return self->Set(std::string(key ? key : ""), std::string(value ? value : "")); });
}

char* native_secure_storage_get(native_secure_storage_t secure_storage, const char* key, const char* default_value) {
  return nativeapi::capi::WithHandle<nativeapi::SecureStorage, char*>(secure_storage, "native_secure_storage_get", nullptr, [&](const auto& self) -> char* { return to_c_str(self->Get(std::string(key ? key : ""), std::string(default_value ? default_value : ""))); });
}

bool native_secure_storage_remove(native_secure_storage_t secure_storage, const char* key) {
  return nativeapi::capi::WithHandle<nativeapi::SecureStorage, bool>(secure_storage, "native_secure_storage_remove", false, [&](const auto& self) -> bool { return self->Remove(std::string(key ? key : "")); });
}

bool native_secure_storage_clear(native_secure_storage_t secure_storage) {
  return nativeapi::capi::WithHandle<nativeapi::SecureStorage, bool>(secure_storage, "native_secure_storage_clear", false, [&](const auto& self) -> bool { return self->Clear(); });
}

bool native_secure_storage_contains(native_secure_storage_t secure_storage, const char* key) {
  return nativeapi::capi::WithHandle<nativeapi::SecureStorage, bool>(secure_storage, "native_secure_storage_contains", false, [&](const auto& self) -> bool { return self->Contains(std::string(key ? key : "")); });
}

native_string_list_t native_secure_storage_get_keys(native_secure_storage_t secure_storage) {
  return nativeapi::capi::WithHandle<nativeapi::SecureStorage, native_string_list_t>(secure_storage, "native_secure_storage_get_keys", native_string_list_t{}, [&](const auto& self) -> native_string_list_t { return to_c_string_list(self->GetKeys()); });
}

unsigned long native_secure_storage_get_size(native_secure_storage_t secure_storage) {
  return nativeapi::capi::WithHandle<nativeapi::SecureStorage, unsigned long>(secure_storage, "native_secure_storage_get_size", 0, [&](const auto& self) -> unsigned long { return self->GetSize(); });
}

native_string_map_t native_secure_storage_get_all(native_secure_storage_t secure_storage) {
  return nativeapi::capi::WithHandle<nativeapi::SecureStorage, native_string_map_t>(secure_storage, "native_secure_storage_get_all", native_string_map_t{}, [&](const auto& self) -> native_string_map_t { return to_c_string_map(self->GetAll()); });
}

native_secure_read_result_t native_secure_storage_read(native_secure_storage_t secure_storage, const char* key) {
  return nativeapi::capi::WithHandle<nativeapi::SecureStorage, native_secure_read_result_t>(secure_storage, "native_secure_storage_read", native_secure_read_result_t{}, [&](const auto& self) -> native_secure_read_result_t { return to_c_secure_read_result(self->Read(std::string(key ? key : ""))); });
}

bool native_secure_storage_write_base64(native_secure_storage_t secure_storage, const char* key, const char* base64_data) {
  return nativeapi::capi::WithHandle<nativeapi::SecureStorage, bool>(secure_storage, "native_secure_storage_write_base64", false, [&](const auto& self) -> bool { return self->WriteBase64(std::string(key ? key : ""), std::string(base64_data ? base64_data : "")); });
}

native_secure_read_result_t native_secure_storage_read_base64(native_secure_storage_t secure_storage, const char* key) {
  return nativeapi::capi::WithHandle<nativeapi::SecureStorage, native_secure_read_result_t>(secure_storage, "native_secure_storage_read_base64", native_secure_read_result_t{}, [&](const auto& self) -> native_secure_read_result_t { return to_c_secure_read_result(self->ReadBase64(std::string(key ? key : ""))); });
}

native_string_list_t native_secure_storage_get_keys_with_prefix(native_secure_storage_t secure_storage, const char* prefix) {
  return nativeapi::capi::WithHandle<nativeapi::SecureStorage, native_string_list_t>(secure_storage, "native_secure_storage_get_keys_with_prefix", native_string_list_t{}, [&](const auto& self) -> native_string_list_t { return to_c_string_list(self->GetKeysWithPrefix(std::string(prefix ? prefix : ""))); });
}

char* native_secure_storage_get_scope(native_secure_storage_t secure_storage) {
  return nativeapi::capi::WithHandle<nativeapi::SecureStorage, char*>(secure_storage, "native_secure_storage_get_scope", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetScope()); });
}

void native_secure_storage_free(native_secure_storage_t secure_storage) { nativeapi::capi::Release(secure_storage); }

