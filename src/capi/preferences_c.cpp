// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "preferences_c.h"
#include "capi_helpers.h"
#include "../preferences.h"

native_preferences_t native_preferences_create(void) {
  return nativeapi::capi::Call<native_preferences_t>("native_preferences_create", 0, [&]() -> native_preferences_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::Preferences>()); });
}

native_preferences_t native_preferences_create_with_scope(const char* scope) {
  return nativeapi::capi::Call<native_preferences_t>("native_preferences_create_with_scope", 0, [&]() -> native_preferences_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::Preferences>(std::string(scope ? scope : ""))); });
}

bool native_preferences_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_preferences_is_supported", false, [&]() -> bool { return nativeapi::Preferences::IsSupported(); });
}

bool native_preferences_set(native_preferences_t preferences, const char* key, const char* value) {
  return nativeapi::capi::WithHandle<nativeapi::Preferences, bool>(preferences, "native_preferences_set", false, [&](const auto& self) -> bool { return self->Set(std::string(key ? key : ""), std::string(value ? value : "")); });
}

char* native_preferences_get(native_preferences_t preferences, const char* key, const char* default_value) {
  return nativeapi::capi::WithHandle<nativeapi::Preferences, char*>(preferences, "native_preferences_get", nullptr, [&](const auto& self) -> char* { return to_c_str(self->Get(std::string(key ? key : ""), std::string(default_value ? default_value : ""))); });
}

char* native_preferences_get_optional(native_preferences_t preferences, const char* key) {
  return nativeapi::capi::WithHandle<nativeapi::Preferences, char*>(preferences, "native_preferences_get_optional", nullptr, [&](const auto& self) -> char* { return nativeapi::capi::OptionalToCStr(self->GetOptional(std::string(key ? key : ""))); });
}

bool native_preferences_remove(native_preferences_t preferences, const char* key) {
  return nativeapi::capi::WithHandle<nativeapi::Preferences, bool>(preferences, "native_preferences_remove", false, [&](const auto& self) -> bool { return self->Remove(std::string(key ? key : "")); });
}

bool native_preferences_clear(native_preferences_t preferences) {
  return nativeapi::capi::WithHandle<nativeapi::Preferences, bool>(preferences, "native_preferences_clear", false, [&](const auto& self) -> bool { return self->Clear(); });
}

bool native_preferences_contains(native_preferences_t preferences, const char* key) {
  return nativeapi::capi::WithHandle<nativeapi::Preferences, bool>(preferences, "native_preferences_contains", false, [&](const auto& self) -> bool { return self->Contains(std::string(key ? key : "")); });
}

native_string_list_t native_preferences_get_keys(native_preferences_t preferences) {
  return nativeapi::capi::WithHandle<nativeapi::Preferences, native_string_list_t>(preferences, "native_preferences_get_keys", native_string_list_t{}, [&](const auto& self) -> native_string_list_t { return to_c_string_list(self->GetKeys()); });
}

unsigned long native_preferences_get_size(native_preferences_t preferences) {
  return nativeapi::capi::WithHandle<nativeapi::Preferences, unsigned long>(preferences, "native_preferences_get_size", 0, [&](const auto& self) -> unsigned long { return self->GetSize(); });
}

native_string_map_t native_preferences_get_all(native_preferences_t preferences) {
  return nativeapi::capi::WithHandle<nativeapi::Preferences, native_string_map_t>(preferences, "native_preferences_get_all", native_string_map_t{}, [&](const auto& self) -> native_string_map_t { return to_c_string_map(self->GetAll()); });
}

char* native_preferences_get_scope(native_preferences_t preferences) {
  return nativeapi::capi::WithHandle<nativeapi::Preferences, char*>(preferences, "native_preferences_get_scope", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetScope()); });
}

void native_preferences_free(native_preferences_t preferences) { nativeapi::capi::Release(preferences); }

