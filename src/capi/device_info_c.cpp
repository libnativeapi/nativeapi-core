// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "device_info_c.h"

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
#include "../device_info.h"

char* native_device_info_get_name(void) {
  try {
    return to_c_str(nativeapi::DeviceInfo::GetInstance().GetName());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_device_info_get_name: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_device_info_get_name: unexpected exception");
    return nullptr;
  }
}

char* native_device_info_get_model(void) {
  try {
    return to_c_str(nativeapi::DeviceInfo::GetInstance().GetModel());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_device_info_get_model: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_device_info_get_model: unexpected exception");
    return nullptr;
  }
}

char* native_device_info_get_manufacturer(void) {
  try {
    return to_c_str(nativeapi::DeviceInfo::GetInstance().GetManufacturer());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_device_info_get_manufacturer: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_device_info_get_manufacturer: unexpected exception");
    return nullptr;
  }
}

char* native_device_info_get_os_name(void) {
  try {
    return to_c_str(nativeapi::DeviceInfo::GetInstance().GetOsName());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_device_info_get_os_name: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_device_info_get_os_name: unexpected exception");
    return nullptr;
  }
}

char* native_device_info_get_os_version(void) {
  try {
    return to_c_str(nativeapi::DeviceInfo::GetInstance().GetOsVersion());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_device_info_get_os_version: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_device_info_get_os_version: unexpected exception");
    return nullptr;
  }
}

char* native_device_info_get_kernel_version(void) {
  try {
    return to_c_str(nativeapi::DeviceInfo::GetInstance().GetKernelVersion());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_device_info_get_kernel_version: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_device_info_get_kernel_version: unexpected exception");
    return nullptr;
  }
}

char* native_device_info_get_architecture(void) {
  try {
    return to_c_str(nativeapi::DeviceInfo::GetInstance().GetArchitecture());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_device_info_get_architecture: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_device_info_get_architecture: unexpected exception");
    return nullptr;
  }
}

