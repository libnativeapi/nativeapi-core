// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
#include "string_utils_c.h"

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

typedef unsigned int native_file_watch_id_t;

typedef enum {
  NATIVE_FILE_PATH_KIND_UNKNOWN = 0,
  NATIVE_FILE_PATH_KIND_FILE = 1,
  NATIVE_FILE_PATH_KIND_DIRECTORY = 2,
} native_file_path_kind_t;

typedef enum {
  NATIVE_FILE_READ_TEXT_STATUS_OK = 0,
  NATIVE_FILE_READ_TEXT_STATUS_INVALID_PATH = 1,
  NATIVE_FILE_READ_TEXT_STATUS_NOT_FOUND = 2,
  NATIVE_FILE_READ_TEXT_STATUS_PERMISSION_DENIED = 3,
  NATIVE_FILE_READ_TEXT_STATUS_TOO_LARGE = 4,
  NATIVE_FILE_READ_TEXT_STATUS_INVALID_UTF8 = 5,
  NATIVE_FILE_READ_TEXT_STATUS_NOT_A_FILE = 6,
  NATIVE_FILE_READ_TEXT_STATUS_IO_ERROR = 7,
  NATIVE_FILE_READ_TEXT_STATUS_UNSUPPORTED = 8,
} native_file_read_text_status_t;

typedef struct native_file_import_result_t native_file_import_result_t;
/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_file_manager_import_uri_to_cache_async_callback_t)(const native_file_import_result_t* arg0, native_event_delivery_t delivery, void* user_data);

typedef void (*native_file_manager_export_file_to_uri_async_callback_t)(bool arg0, void* user_data);

typedef struct {
  native_file_read_text_status_t status;
  char* content;
} native_file_read_text_result_t;

typedef struct {
  bool success;
  unsigned long long total_bytes;
  unsigned long long used_bytes;
  unsigned long long available_bytes;
} native_disk_space_t;

struct native_file_import_result_t {
  native_file_read_text_status_t status;
  char* local_path;
  char* display_name;
  char* mime_type;
  long long byte_size;
};

/// Which concrete FileWatchEvent arrived.
typedef enum {
  NATIVE_FILE_WATCH_EVENT_TYPE_CHANGED = 0,
} native_file_watch_event_type_t;

/// One FileWatchEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_file_watch_event_type_t type;
  native_file_watch_id_t watch_id;
  char* path;
} native_file_watch_event_t;

typedef void (*native_file_watch_event_callback_t)(const native_file_watch_event_t* event, void* user_data);
typedef void (*native_file_watch_event_callback_t_async)(const native_file_watch_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_file_read_text_result_free(native_file_read_text_result_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_disk_space_free(native_disk_space_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_file_import_result_free(native_file_import_result_t* value);

FFI_PLUGIN_EXPORT
bool native_file_manager_is_supported(void);

FFI_PLUGIN_EXPORT
native_file_path_kind_t native_file_manager_get_path_kind(const char* path);

FFI_PLUGIN_EXPORT
bool native_file_manager_is_disk_space_supported(void);

FFI_PLUGIN_EXPORT
native_string_list_t native_file_manager_get_disk_mount_points(void);

FFI_PLUGIN_EXPORT
native_disk_space_t native_file_manager_get_disk_space_for_path(const char* path);

FFI_PLUGIN_EXPORT
bool native_file_manager_is_directory_watching_supported(void);

FFI_PLUGIN_EXPORT
bool native_file_manager_reveal(const char* path);

FFI_PLUGIN_EXPORT
bool native_file_manager_open_path(const char* path);

FFI_PLUGIN_EXPORT
bool native_file_manager_move_to_trash(const char* path);

FFI_PLUGIN_EXPORT
bool native_file_manager_open_path_with_application(const char* path, const char* application_path);

FFI_PLUGIN_EXPORT
native_file_watch_id_t native_file_manager_watch_directory(const char* path);

FFI_PLUGIN_EXPORT
bool native_file_manager_unwatch_directory(native_file_watch_id_t watch_id);

FFI_PLUGIN_EXPORT
bool native_file_manager_is_watching_directory(native_file_watch_id_t watch_id);

FFI_PLUGIN_EXPORT
native_file_read_text_result_t native_file_manager_read_utf8_text_file(const char* path, unsigned long max_bytes);

FFI_PLUGIN_EXPORT
bool native_file_manager_write_private_utf8_text_file_atomically(const char* path, const char* text);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_file_manager_get_user_config_directory(void);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_file_manager_get_user_state_directory(void);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_file_manager_get_documents_directory(void);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_file_manager_get_cache_directory(void);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_file_manager_get_temp_directory(void);

FFI_PLUGIN_EXPORT
void native_file_manager_import_uri_to_cache_async(const char* uri, native_file_manager_import_uri_to_cache_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_file_manager_export_file_to_uri_async(const char* source_path, const char* destination_uri, native_file_manager_export_file_to_uri_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

/// Registers @p callback for every FileWatchEvent this FileManager emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_file_manager_add_listener(native_file_watch_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_file_manager_add_listener_async(native_file_watch_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_file_manager_remove_listener(native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class FileWatchEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_file_watch_event(const nativeapi::FileWatchEvent& event, native_file_watch_event_t* out);
/// Releases everything to_c_file_watch_event() allocated.
void free_c_file_watch_event(native_file_watch_event_t* value);

#endif

#ifdef __cplusplus
#include "../file_manager.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_file_path_kind_t to_c_file_path_kind(nativeapi::FilePathKind value);
inline nativeapi::FilePathKind to_cpp_file_path_kind(native_file_path_kind_t value);
inline native_file_read_text_status_t to_c_file_read_text_status(nativeapi::FileReadTextStatus value);
inline nativeapi::FileReadTextStatus to_cpp_file_read_text_status(native_file_read_text_status_t value);
inline native_file_read_text_result_t to_c_file_read_text_result(const nativeapi::FileReadTextResult& value);
inline nativeapi::FileReadTextResult to_cpp_file_read_text_result(const native_file_read_text_result_t& value);
inline native_disk_space_t to_c_disk_space(const nativeapi::DiskSpace& value);
inline nativeapi::DiskSpace to_cpp_disk_space(const native_disk_space_t& value);
inline native_file_import_result_t to_c_file_import_result(const nativeapi::FileImportResult& value);
inline nativeapi::FileImportResult to_cpp_file_import_result(const native_file_import_result_t& value);

inline native_file_path_kind_t to_c_file_path_kind(nativeapi::FilePathKind value) {
  switch (value) {
    case nativeapi::FilePathKind::Unknown:
      return NATIVE_FILE_PATH_KIND_UNKNOWN;
    case nativeapi::FilePathKind::File:
      return NATIVE_FILE_PATH_KIND_FILE;
    case nativeapi::FilePathKind::Directory:
      return NATIVE_FILE_PATH_KIND_DIRECTORY;
    default:
      return NATIVE_FILE_PATH_KIND_UNKNOWN;
  }
}

inline nativeapi::FilePathKind to_cpp_file_path_kind(native_file_path_kind_t value) {
  switch (value) {
    case NATIVE_FILE_PATH_KIND_UNKNOWN:
      return nativeapi::FilePathKind::Unknown;
    case NATIVE_FILE_PATH_KIND_FILE:
      return nativeapi::FilePathKind::File;
    case NATIVE_FILE_PATH_KIND_DIRECTORY:
      return nativeapi::FilePathKind::Directory;
    default:
      return static_cast<nativeapi::FilePathKind>(value);
  }
}

inline native_file_read_text_status_t to_c_file_read_text_status(nativeapi::FileReadTextStatus value) {
  switch (value) {
    case nativeapi::FileReadTextStatus::Ok:
      return NATIVE_FILE_READ_TEXT_STATUS_OK;
    case nativeapi::FileReadTextStatus::InvalidPath:
      return NATIVE_FILE_READ_TEXT_STATUS_INVALID_PATH;
    case nativeapi::FileReadTextStatus::NotFound:
      return NATIVE_FILE_READ_TEXT_STATUS_NOT_FOUND;
    case nativeapi::FileReadTextStatus::PermissionDenied:
      return NATIVE_FILE_READ_TEXT_STATUS_PERMISSION_DENIED;
    case nativeapi::FileReadTextStatus::TooLarge:
      return NATIVE_FILE_READ_TEXT_STATUS_TOO_LARGE;
    case nativeapi::FileReadTextStatus::InvalidUtf8:
      return NATIVE_FILE_READ_TEXT_STATUS_INVALID_UTF8;
    case nativeapi::FileReadTextStatus::NotAFile:
      return NATIVE_FILE_READ_TEXT_STATUS_NOT_A_FILE;
    case nativeapi::FileReadTextStatus::IoError:
      return NATIVE_FILE_READ_TEXT_STATUS_IO_ERROR;
    case nativeapi::FileReadTextStatus::Unsupported:
      return NATIVE_FILE_READ_TEXT_STATUS_UNSUPPORTED;
    default:
      return NATIVE_FILE_READ_TEXT_STATUS_OK;
  }
}

inline nativeapi::FileReadTextStatus to_cpp_file_read_text_status(native_file_read_text_status_t value) {
  switch (value) {
    case NATIVE_FILE_READ_TEXT_STATUS_OK:
      return nativeapi::FileReadTextStatus::Ok;
    case NATIVE_FILE_READ_TEXT_STATUS_INVALID_PATH:
      return nativeapi::FileReadTextStatus::InvalidPath;
    case NATIVE_FILE_READ_TEXT_STATUS_NOT_FOUND:
      return nativeapi::FileReadTextStatus::NotFound;
    case NATIVE_FILE_READ_TEXT_STATUS_PERMISSION_DENIED:
      return nativeapi::FileReadTextStatus::PermissionDenied;
    case NATIVE_FILE_READ_TEXT_STATUS_TOO_LARGE:
      return nativeapi::FileReadTextStatus::TooLarge;
    case NATIVE_FILE_READ_TEXT_STATUS_INVALID_UTF8:
      return nativeapi::FileReadTextStatus::InvalidUtf8;
    case NATIVE_FILE_READ_TEXT_STATUS_NOT_A_FILE:
      return nativeapi::FileReadTextStatus::NotAFile;
    case NATIVE_FILE_READ_TEXT_STATUS_IO_ERROR:
      return nativeapi::FileReadTextStatus::IoError;
    case NATIVE_FILE_READ_TEXT_STATUS_UNSUPPORTED:
      return nativeapi::FileReadTextStatus::Unsupported;
    default:
      return static_cast<nativeapi::FileReadTextStatus>(value);
  }
}

inline native_file_read_text_result_t to_c_file_read_text_result(const nativeapi::FileReadTextResult& value) {
  native_file_read_text_result_t result = {};
  result.status = to_c_file_read_text_status(value.status);
  result.content = to_c_str(value.content);
  return result;
}

inline bool try_to_cpp_file_read_text_result(const native_file_read_text_result_t& value, nativeapi::FileReadTextResult& result) {
  result = {};
  result.status = to_cpp_file_read_text_status(value.status);
  result.content = value.content ? value.content : "";
  return true;
}

inline nativeapi::FileReadTextResult to_cpp_file_read_text_result(const native_file_read_text_result_t& value) {
  nativeapi::FileReadTextResult result = {};
  (void)try_to_cpp_file_read_text_result(value, result);
  return result;
}

inline native_disk_space_t to_c_disk_space(const nativeapi::DiskSpace& value) {
  native_disk_space_t result = {};
  result.success = value.success;
  result.total_bytes = value.total_bytes;
  result.used_bytes = value.used_bytes;
  result.available_bytes = value.available_bytes;
  return result;
}

inline bool try_to_cpp_disk_space(const native_disk_space_t& value, nativeapi::DiskSpace& result) {
  result = {};
  result.success = value.success;
  result.total_bytes = value.total_bytes;
  result.used_bytes = value.used_bytes;
  result.available_bytes = value.available_bytes;
  return true;
}

inline nativeapi::DiskSpace to_cpp_disk_space(const native_disk_space_t& value) {
  nativeapi::DiskSpace result = {};
  (void)try_to_cpp_disk_space(value, result);
  return result;
}

inline native_file_import_result_t to_c_file_import_result(const nativeapi::FileImportResult& value) {
  native_file_import_result_t result = {};
  result.status = to_c_file_read_text_status(value.status);
  result.local_path = to_c_str(value.local_path);
  result.display_name = to_c_str(value.display_name);
  result.mime_type = to_c_str(value.mime_type);
  result.byte_size = value.byte_size;
  return result;
}

inline bool try_to_cpp_file_import_result(const native_file_import_result_t& value, nativeapi::FileImportResult& result) {
  result = {};
  result.status = to_cpp_file_read_text_status(value.status);
  result.local_path = value.local_path ? value.local_path : "";
  result.display_name = value.display_name ? value.display_name : "";
  result.mime_type = value.mime_type ? value.mime_type : "";
  result.byte_size = value.byte_size;
  return true;
}

inline nativeapi::FileImportResult to_cpp_file_import_result(const native_file_import_result_t& value) {
  nativeapi::FileImportResult result = {};
  (void)try_to_cpp_file_import_result(value, result);
  return result;
}

#endif  // __cplusplus
