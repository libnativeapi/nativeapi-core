// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "accessibility_manager_c.h"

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
#include "../accessibility_manager.h"

void native_accessibility_manager_enable(void) {
  try {
    nativeapi::AccessibilityManager::GetInstance().Enable();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_enable: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_enable: unexpected exception");
    return;
  }
}

bool native_accessibility_manager_is_enabled(void) {
  try {
    return nativeapi::AccessibilityManager::GetInstance().IsEnabled();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_is_enabled: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_is_enabled: unexpected exception");
    return false;
  }
}

bool native_accessibility_manager_is_announcement_supported(void) {
  try {
    return nativeapi::AccessibilityManager::GetInstance().IsAnnouncementSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_is_announcement_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_is_announcement_supported: unexpected exception");
    return false;
  }
}

bool native_accessibility_manager_announce(const char* message, native_accessibility_announcement_priority_t priority) {
  try {
    return nativeapi::AccessibilityManager::GetInstance().Announce(std::string(message ? message : ""), to_cpp_accessibility_announcement_priority(priority));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_announce: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_accessibility_manager_announce: unexpected exception");
    return false;
  }
}

