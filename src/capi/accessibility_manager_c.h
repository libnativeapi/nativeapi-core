// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"

#if _WIN32
#define FFI_PLUGIN_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#define FFI_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define FFI_PLUGIN_EXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_NORMAL = 0,
  NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_HIGH = 1,
} native_accessibility_announcement_priority_t;

FFI_PLUGIN_EXPORT
void native_accessibility_manager_enable(void);

FFI_PLUGIN_EXPORT
bool native_accessibility_manager_is_enabled(void);

FFI_PLUGIN_EXPORT
bool native_accessibility_manager_is_announcement_supported(void);

FFI_PLUGIN_EXPORT
bool native_accessibility_manager_announce(const char* message, native_accessibility_announcement_priority_t priority);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../accessibility_manager.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_accessibility_announcement_priority_t to_c_accessibility_announcement_priority(nativeapi::AccessibilityAnnouncementPriority value);
inline nativeapi::AccessibilityAnnouncementPriority to_cpp_accessibility_announcement_priority(native_accessibility_announcement_priority_t value);

inline native_accessibility_announcement_priority_t to_c_accessibility_announcement_priority(nativeapi::AccessibilityAnnouncementPriority value) {
  switch (value) {
    case nativeapi::AccessibilityAnnouncementPriority::Normal:
      return NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_NORMAL;
    case nativeapi::AccessibilityAnnouncementPriority::High:
      return NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_HIGH;
    default:
      return NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_NORMAL;
  }
}

inline nativeapi::AccessibilityAnnouncementPriority to_cpp_accessibility_announcement_priority(native_accessibility_announcement_priority_t value) {
  switch (value) {
    case NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_NORMAL:
      return nativeapi::AccessibilityAnnouncementPriority::Normal;
    case NATIVE_ACCESSIBILITY_ANNOUNCEMENT_PRIORITY_HIGH:
      return nativeapi::AccessibilityAnnouncementPriority::High;
    default:
      return static_cast<nativeapi::AccessibilityAnnouncementPriority>(value);
  }
}

#endif  // __cplusplus
