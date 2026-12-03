// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "app_info_c.h"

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
#include "../app_info.h"

char* native_app_info_get_name(void) {
  try {
    return to_c_str(nativeapi::AppInfo::GetInstance().GetName());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_app_info_get_name: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_app_info_get_name: unexpected exception");
    return nullptr;
  }
}

char* native_app_info_get_identifier(void) {
  try {
    return to_c_str(nativeapi::AppInfo::GetInstance().GetIdentifier());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_app_info_get_identifier: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_app_info_get_identifier: unexpected exception");
    return nullptr;
  }
}

char* native_app_info_get_version(void) {
  try {
    return to_c_str(nativeapi::AppInfo::GetInstance().GetVersion());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_app_info_get_version: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_app_info_get_version: unexpected exception");
    return nullptr;
  }
}

char* native_app_info_get_build_number(void) {
  try {
    return to_c_str(nativeapi::AppInfo::GetInstance().GetBuildNumber());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_app_info_get_build_number: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_app_info_get_build_number: unexpected exception");
    return nullptr;
  }
}

