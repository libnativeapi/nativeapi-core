// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "file_manager_c.h"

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
#include "../file_manager.h"

bool native_file_manager_is_supported(void) {
  try {
    return nativeapi::FileManager::GetInstance().IsSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_is_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_is_supported: unexpected exception");
    return false;
  }
}

bool native_file_manager_reveal(const char* path) {
  try {
    return nativeapi::FileManager::GetInstance().Reveal(std::string(path ? path : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_reveal: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_reveal: unexpected exception");
    return false;
  }
}

bool native_file_manager_open_path(const char* path) {
  try {
    return nativeapi::FileManager::GetInstance().OpenPath(std::string(path ? path : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_open_path: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_open_path: unexpected exception");
    return false;
  }
}

char* native_file_manager_get_user_config_directory(void) {
  try {
    return to_c_str(nativeapi::FileManager::GetInstance().GetUserConfigDirectory());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_get_user_config_directory: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_get_user_config_directory: unexpected exception");
    return nullptr;
  }
}

char* native_file_manager_get_user_state_directory(void) {
  try {
    return to_c_str(nativeapi::FileManager::GetInstance().GetUserStateDirectory());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_get_user_state_directory: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_get_user_state_directory: unexpected exception");
    return nullptr;
  }
}

