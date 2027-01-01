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

int native_device_info_get_os_api_level(void) {
  return nativeapi::capi::Call<int>("native_device_info_get_os_api_level", 0, [&]() -> int { return nativeapi::DeviceInfo::GetInstance().GetOsApiLevel(); });
}

native_device_form_factor_t native_device_info_get_form_factor(void) {
  return nativeapi::capi::Call<native_device_form_factor_t>("native_device_info_get_form_factor", static_cast<native_device_form_factor_t>(NATIVE_DEVICE_FORM_FACTOR_UNKNOWN), [&]() -> native_device_form_factor_t { return to_c_device_form_factor(nativeapi::DeviceInfo::GetInstance().GetFormFactor()); });
}

native_desktop_environment_t native_device_info_get_desktop_environment(void) {
  return nativeapi::capi::Call<native_desktop_environment_t>("native_device_info_get_desktop_environment", static_cast<native_desktop_environment_t>(NATIVE_DESKTOP_ENVIRONMENT_UNKNOWN), [&]() -> native_desktop_environment_t { return to_c_desktop_environment(nativeapi::DeviceInfo::GetInstance().GetDesktopEnvironment()); });
}

native_desktop_environment_t native_device_info_resolve_desktop_environment(native_string_list_t environment, const char* os_name) {
  return nativeapi::capi::Call<native_desktop_environment_t>("native_device_info_resolve_desktop_environment", static_cast<native_desktop_environment_t>(NATIVE_DESKTOP_ENVIRONMENT_UNKNOWN), [&]() -> native_desktop_environment_t {
    std::vector<std::string> environment_cpp;
    for (long i = 0; i < environment.count; ++i) {
      environment_cpp.emplace_back(environment.items[i] ? environment.items[i] : "");
    }
    return to_c_desktop_environment(nativeapi::DeviceInfo::GetInstance().ResolveDesktopEnvironment(environment_cpp, std::string(os_name ? os_name : "")));
  });
}

bool native_device_info_is_touch_input_detection_supported(void) {
  return nativeapi::capi::Call<bool>("native_device_info_is_touch_input_detection_supported", false, [&]() -> bool { return nativeapi::DeviceInfo::GetInstance().IsTouchInputDetectionSupported(); });
}

bool native_device_info_has_touch_input(void) {
  return nativeapi::capi::Call<bool>("native_device_info_has_touch_input", false, [&]() -> bool { return nativeapi::DeviceInfo::GetInstance().HasTouchInput(); });
}

char* native_device_info_get_kernel_version(void) {
  return nativeapi::capi::Call<char*>("native_device_info_get_kernel_version", nullptr, [&]() -> char* { return to_c_str(nativeapi::DeviceInfo::GetInstance().GetKernelVersion()); });
}

char* native_device_info_get_architecture(void) {
  return nativeapi::capi::Call<char*>("native_device_info_get_architecture", nullptr, [&]() -> char* { return to_c_str(nativeapi::DeviceInfo::GetInstance().GetArchitecture()); });
}

