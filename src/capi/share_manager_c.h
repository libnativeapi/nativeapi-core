// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
#include "string_utils_c.h"
typedef uint64_t native_image_t;
typedef uint64_t native_window_t;

#include "geometry_c.h"
#include "image_c.h"
#include "window_c.h"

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
  NATIVE_SHARE_STATUS_NONE = 0,
  NATIVE_SHARE_STATUS_COMPLETED = 1,
  NATIVE_SHARE_STATUS_CANCELED = 2,
  NATIVE_SHARE_STATUS_FAILED = 3,
  NATIVE_SHARE_STATUS_UNSUPPORTED = 4,
} native_share_status_t;

typedef struct native_share_result_t native_share_result_t;
/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_share_manager_share_callback_t)(const native_share_result_t* arg0, native_event_delivery_t delivery, void* user_data);

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_share_manager_share_anchored_callback_t)(const native_share_result_t* arg0, native_event_delivery_t delivery, void* user_data);

typedef struct {
  char* text;
  char* url;
  char* title;
  native_image_t image;
  native_string_list_t file_paths;
  char* mime_type;
  native_window_t parent_window;
} native_share_content_t;

struct native_share_result_t {
  native_share_status_t status;
  char* chosen_target;
  char* error_message;
};

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_share_content_free(native_share_content_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_share_result_free(native_share_result_t* value);

FFI_PLUGIN_EXPORT
bool native_share_manager_is_supported(void);

FFI_PLUGIN_EXPORT
void native_share_manager_share(native_share_content_t content, native_share_manager_share_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_share_manager_share_anchored(native_share_content_t content, native_rectangle_t anchor_rect, native_share_manager_share_anchored_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../share_manager.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

#include <cstdlib>
#include <stdexcept>
#include "../foundation/handle_table.h"
inline native_share_status_t to_c_share_status(nativeapi::ShareStatus value);
inline nativeapi::ShareStatus to_cpp_share_status(native_share_status_t value);
inline native_share_content_t to_c_share_content(const nativeapi::ShareContent& value);
inline nativeapi::ShareContent to_cpp_share_content(const native_share_content_t& value);
inline native_share_result_t to_c_share_result(const nativeapi::ShareResult& value);
inline nativeapi::ShareResult to_cpp_share_result(const native_share_result_t& value);

inline native_share_status_t to_c_share_status(nativeapi::ShareStatus value) {
  switch (value) {
    case nativeapi::ShareStatus::None:
      return NATIVE_SHARE_STATUS_NONE;
    case nativeapi::ShareStatus::Completed:
      return NATIVE_SHARE_STATUS_COMPLETED;
    case nativeapi::ShareStatus::Canceled:
      return NATIVE_SHARE_STATUS_CANCELED;
    case nativeapi::ShareStatus::Failed:
      return NATIVE_SHARE_STATUS_FAILED;
    case nativeapi::ShareStatus::Unsupported:
      return NATIVE_SHARE_STATUS_UNSUPPORTED;
    default:
      return NATIVE_SHARE_STATUS_NONE;
  }
}

inline nativeapi::ShareStatus to_cpp_share_status(native_share_status_t value) {
  switch (value) {
    case NATIVE_SHARE_STATUS_NONE:
      return nativeapi::ShareStatus::None;
    case NATIVE_SHARE_STATUS_COMPLETED:
      return nativeapi::ShareStatus::Completed;
    case NATIVE_SHARE_STATUS_CANCELED:
      return nativeapi::ShareStatus::Canceled;
    case NATIVE_SHARE_STATUS_FAILED:
      return nativeapi::ShareStatus::Failed;
    case NATIVE_SHARE_STATUS_UNSUPPORTED:
      return nativeapi::ShareStatus::Unsupported;
    default:
      return static_cast<nativeapi::ShareStatus>(value);
  }
}

inline native_share_content_t to_c_share_content(const nativeapi::ShareContent& value) {
  native_share_content_t result = {};
  result.text = value.text ? (value.text->empty() ? new char[1]{0} : to_c_str(*value.text)) : nullptr;
  result.url = value.url ? (value.url->empty() ? new char[1]{0} : to_c_str(*value.url)) : nullptr;
  result.title = value.title ? (value.title->empty() ? new char[1]{0} : to_c_str(*value.title)) : nullptr;
  result.image = nativeapi::HandleTable::GetInstance().Insert(value.image);
  result.file_paths = to_c_string_list(value.file_paths);
  result.mime_type = to_c_str(value.mime_type);
  result.parent_window = nativeapi::HandleTable::GetInstance().Insert(value.parent_window);
  return result;
}

inline bool try_to_cpp_share_content(const native_share_content_t& value, nativeapi::ShareContent& result) {
  result = {};
  if (value.text) result.text = std::string(value.text);
  if (value.url) result.url = std::string(value.url);
  if (value.title) result.title = std::string(value.title);
  result.image = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(value.image);
  if (value.image && !result.image) return false;
  if (value.file_paths.count < 0 || (value.file_paths.count && !value.file_paths.items)) return false;
  for (long i = 0; i < value.file_paths.count; ++i) {
    if (!value.file_paths.items[i]) return false;
    result.file_paths.emplace_back(value.file_paths.items[i]);
  }
  result.mime_type = value.mime_type ? value.mime_type : "";
  result.parent_window = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(value.parent_window);
  if (value.parent_window && !result.parent_window) return false;
  return true;
}

inline nativeapi::ShareContent to_cpp_share_content(const native_share_content_t& value) {
  nativeapi::ShareContent result = {};
  (void)try_to_cpp_share_content(value, result);
  return result;
}

inline native_share_result_t to_c_share_result(const nativeapi::ShareResult& value) {
  native_share_result_t result = {};
  result.status = to_c_share_status(value.status);
  result.chosen_target = to_c_str(value.chosen_target);
  result.error_message = to_c_str(value.error_message);
  return result;
}

inline bool try_to_cpp_share_result(const native_share_result_t& value, nativeapi::ShareResult& result) {
  result = {};
  result.status = to_cpp_share_status(value.status);
  result.chosen_target = value.chosen_target ? value.chosen_target : "";
  result.error_message = value.error_message ? value.error_message : "";
  return true;
}

inline nativeapi::ShareResult to_cpp_share_result(const native_share_result_t& value) {
  nativeapi::ShareResult result = {};
  (void)try_to_cpp_share_result(value, result);
  return result;
}

#endif  // __cplusplus
