// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "launch_at_login_c.h"
#include "capi_helpers.h"
#include "../launch_at_login.h"

native_launch_at_login_t native_launch_at_login_create(void) {
  return nativeapi::capi::Call<native_launch_at_login_t>("native_launch_at_login_create", 0, [&]() -> native_launch_at_login_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::LaunchAtLogin>()); });
}

native_launch_at_login_t native_launch_at_login_create_with_id(const char* id) {
  return nativeapi::capi::Call<native_launch_at_login_t>("native_launch_at_login_create_with_id", 0, [&]() -> native_launch_at_login_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::LaunchAtLogin>(std::string(id ? id : ""))); });
}

native_launch_at_login_t native_launch_at_login_create_with_id_and_display_name(const char* id, const char* display_name) {
  return nativeapi::capi::Call<native_launch_at_login_t>("native_launch_at_login_create_with_id_and_display_name", 0, [&]() -> native_launch_at_login_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::LaunchAtLogin>(std::string(id ? id : ""), std::string(display_name ? display_name : ""))); });
}

bool native_launch_at_login_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_launch_at_login_is_supported", false, [&]() -> bool { return nativeapi::LaunchAtLogin::IsSupported(); });
}

char* native_launch_at_login_get_id(native_launch_at_login_t launch_at_login) {
  return nativeapi::capi::WithHandle<nativeapi::LaunchAtLogin, char*>(launch_at_login, "native_launch_at_login_get_id", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetId()); });
}

char* native_launch_at_login_get_display_name(native_launch_at_login_t launch_at_login) {
  return nativeapi::capi::WithHandle<nativeapi::LaunchAtLogin, char*>(launch_at_login, "native_launch_at_login_get_display_name", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetDisplayName()); });
}

bool native_launch_at_login_set_display_name(native_launch_at_login_t launch_at_login, const char* display_name) {
  return nativeapi::capi::WithHandle<nativeapi::LaunchAtLogin, bool>(launch_at_login, "native_launch_at_login_set_display_name", false, [&](const auto& self) -> bool { return self->SetDisplayName(std::string(display_name ? display_name : "")); });
}

bool native_launch_at_login_set_program(native_launch_at_login_t launch_at_login, const char* executable_path, native_string_list_t arguments) {
  return nativeapi::capi::WithHandle<nativeapi::LaunchAtLogin, bool>(launch_at_login, "native_launch_at_login_set_program", false, [&](const auto& self) -> bool {
    std::vector<std::string> arguments_cpp;
    for (long i = 0; i < arguments.count; ++i) {
      arguments_cpp.emplace_back(arguments.items[i] ? arguments.items[i] : "");
    }
    return self->SetProgram(std::string(executable_path ? executable_path : ""), arguments_cpp);
  });
}

char* native_launch_at_login_get_executable_path(native_launch_at_login_t launch_at_login) {
  return nativeapi::capi::WithHandle<nativeapi::LaunchAtLogin, char*>(launch_at_login, "native_launch_at_login_get_executable_path", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetExecutablePath()); });
}

native_string_list_t native_launch_at_login_get_arguments(native_launch_at_login_t launch_at_login) {
  return nativeapi::capi::WithHandle<nativeapi::LaunchAtLogin, native_string_list_t>(launch_at_login, "native_launch_at_login_get_arguments", native_string_list_t{}, [&](const auto& self) -> native_string_list_t { return to_c_string_list(self->GetArguments()); });
}

bool native_launch_at_login_enable(native_launch_at_login_t launch_at_login) {
  return nativeapi::capi::WithHandle<nativeapi::LaunchAtLogin, bool>(launch_at_login, "native_launch_at_login_enable", false, [&](const auto& self) -> bool { return self->Enable(); });
}

bool native_launch_at_login_disable(native_launch_at_login_t launch_at_login) {
  return nativeapi::capi::WithHandle<nativeapi::LaunchAtLogin, bool>(launch_at_login, "native_launch_at_login_disable", false, [&](const auto& self) -> bool { return self->Disable(); });
}

bool native_launch_at_login_is_enabled(native_launch_at_login_t launch_at_login) {
  return nativeapi::capi::WithHandle<nativeapi::LaunchAtLogin, bool>(launch_at_login, "native_launch_at_login_is_enabled", false, [&](const auto& self) -> bool { return self->IsEnabled(); });
}

void native_launch_at_login_free(native_launch_at_login_t launch_at_login) { nativeapi::capi::Release(launch_at_login); }

