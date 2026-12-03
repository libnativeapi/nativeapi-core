// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "launch_at_login_c.h"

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
#include "../foundation/handle_table.h"
#include "../launch_at_login.h"

native_launch_at_login_t native_launch_at_login_create(void) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::LaunchAtLogin>());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_create: unexpected exception");
    return 0;
  }
}

native_launch_at_login_t native_launch_at_login_create_with_id(const char* id) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::LaunchAtLogin>(std::string(id ? id : "")));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_create_with_id: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_create_with_id: unexpected exception");
    return 0;
  }
}

native_launch_at_login_t native_launch_at_login_create_with_id_and_display_name(const char* id, const char* display_name) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::LaunchAtLogin>(std::string(id ? id : ""), std::string(display_name ? display_name : "")));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_create_with_id_and_display_name: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_create_with_id_and_display_name: unexpected exception");
    return 0;
  }
}

bool native_launch_at_login_is_supported(void) {
  try {
    return nativeapi::LaunchAtLogin::IsSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_is_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_is_supported: unexpected exception");
    return false;
  }
}

char* native_launch_at_login_get_id(native_launch_at_login_t launch_at_login) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::LaunchAtLogin>(launch_at_login);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetId());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_get_id: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_get_id: unexpected exception");
    return nullptr;
  }
}

char* native_launch_at_login_get_display_name(native_launch_at_login_t launch_at_login) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::LaunchAtLogin>(launch_at_login);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetDisplayName());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_get_display_name: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_get_display_name: unexpected exception");
    return nullptr;
  }
}

bool native_launch_at_login_set_display_name(native_launch_at_login_t launch_at_login, const char* display_name) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::LaunchAtLogin>(launch_at_login);
  if (!self) {
    return false;
  }
  try {
    return self->SetDisplayName(std::string(display_name ? display_name : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_set_display_name: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_set_display_name: unexpected exception");
    return false;
  }
}

bool native_launch_at_login_set_program(native_launch_at_login_t launch_at_login, const char* executable_path, native_string_list_t arguments) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::LaunchAtLogin>(launch_at_login);
  if (!self) {
    return false;
  }
  try {
    std::vector<std::string> arguments_cpp;
    for (long i = 0; i < arguments.count; ++i) {
      arguments_cpp.emplace_back(arguments.items[i] ? arguments.items[i] : "");
    }
    return self->SetProgram(std::string(executable_path ? executable_path : ""), arguments_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_set_program: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_set_program: unexpected exception");
    return false;
  }
}

char* native_launch_at_login_get_executable_path(native_launch_at_login_t launch_at_login) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::LaunchAtLogin>(launch_at_login);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetExecutablePath());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_get_executable_path: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_get_executable_path: unexpected exception");
    return nullptr;
  }
}

native_string_list_t native_launch_at_login_get_arguments(native_launch_at_login_t launch_at_login) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::LaunchAtLogin>(launch_at_login);
  if (!self) {
    native_string_list_t empty = {};
    return empty;
  }
  try {
    return to_c_string_list(self->GetArguments());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_get_arguments: unexpected exception: " << e.what());
    native_string_list_t empty = {};
    return empty;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_get_arguments: unexpected exception");
    native_string_list_t empty = {};
    return empty;
  }
}

bool native_launch_at_login_enable(native_launch_at_login_t launch_at_login) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::LaunchAtLogin>(launch_at_login);
  if (!self) {
    return false;
  }
  try {
    return self->Enable();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_enable: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_enable: unexpected exception");
    return false;
  }
}

bool native_launch_at_login_disable(native_launch_at_login_t launch_at_login) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::LaunchAtLogin>(launch_at_login);
  if (!self) {
    return false;
  }
  try {
    return self->Disable();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_disable: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_disable: unexpected exception");
    return false;
  }
}

bool native_launch_at_login_is_enabled(native_launch_at_login_t launch_at_login) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::LaunchAtLogin>(launch_at_login);
  if (!self) {
    return false;
  }
  try {
    return self->IsEnabled();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_is_enabled: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_launch_at_login_is_enabled: unexpected exception");
    return false;
  }
}

void native_launch_at_login_free(native_launch_at_login_t launch_at_login) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(launch_at_login);
}

