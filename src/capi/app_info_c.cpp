// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "app_info_c.h"
#include "capi_helpers.h"
#include "../app_info.h"

char* native_app_info_get_name(void) {
  return nativeapi::capi::Call<char*>("native_app_info_get_name", nullptr, [&]() -> char* { return to_c_str(nativeapi::AppInfo::GetInstance().GetName()); });
}

char* native_app_info_get_identifier(void) {
  return nativeapi::capi::Call<char*>("native_app_info_get_identifier", nullptr, [&]() -> char* { return to_c_str(nativeapi::AppInfo::GetInstance().GetIdentifier()); });
}

char* native_app_info_get_version(void) {
  return nativeapi::capi::Call<char*>("native_app_info_get_version", nullptr, [&]() -> char* { return to_c_str(nativeapi::AppInfo::GetInstance().GetVersion()); });
}

char* native_app_info_get_build_number(void) {
  return nativeapi::capi::Call<char*>("native_app_info_get_build_number", nullptr, [&]() -> char* { return to_c_str(nativeapi::AppInfo::GetInstance().GetBuildNumber()); });
}

