// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "device_info_c.h"
#include "capi_helpers.h"
#include "../device_info.h"

char* native_device_info_get_name(void) {
  return nativeapi::capi::Call<char*>("native_device_info_get_name", nullptr, [&]() -> char* { return to_c_str(nativeapi::DeviceInfo::GetInstance().GetName()); });
}

char* native_device_info_get_model(void) {
  return nativeapi::capi::Call<char*>("native_device_info_get_model", nullptr, [&]() -> char* { return to_c_str(nativeapi::DeviceInfo::GetInstance().GetModel()); });
}

char* native_device_info_get_manufacturer(void) {
  return nativeapi::capi::Call<char*>("native_device_info_get_manufacturer", nullptr, [&]() -> char* { return to_c_str(nativeapi::DeviceInfo::GetInstance().GetManufacturer()); });
}

char* native_device_info_get_os_name(void) {
  return nativeapi::capi::Call<char*>("native_device_info_get_os_name", nullptr, [&]() -> char* { return to_c_str(nativeapi::DeviceInfo::GetInstance().GetOsName()); });
}

char* native_device_info_get_os_version(void) {
  return nativeapi::capi::Call<char*>("native_device_info_get_os_version", nullptr, [&]() -> char* { return to_c_str(nativeapi::DeviceInfo::GetInstance().GetOsVersion()); });
}

char* native_device_info_get_kernel_version(void) {
  return nativeapi::capi::Call<char*>("native_device_info_get_kernel_version", nullptr, [&]() -> char* { return to_c_str(nativeapi::DeviceInfo::GetInstance().GetKernelVersion()); });
}

char* native_device_info_get_architecture(void) {
  return nativeapi::capi::Call<char*>("native_device_info_get_architecture", nullptr, [&]() -> char* { return to_c_str(nativeapi::DeviceInfo::GetInstance().GetArchitecture()); });
}

