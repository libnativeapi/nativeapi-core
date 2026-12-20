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

typedef struct {
  native_file_read_text_status_t status;
  char* content;
} native_file_read_text_result_t;

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_file_read_text_result_free(native_file_read_text_result_t* value);

FFI_PLUGIN_EXPORT
bool native_file_manager_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_file_manager_reveal(const char* path);

FFI_PLUGIN_EXPORT
bool native_file_manager_open_path(const char* path);

FFI_PLUGIN_EXPORT
native_file_read_text_result_t native_file_manager_read_utf8_text_file(const char* path, unsigned long max_bytes);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_file_manager_get_user_config_directory(void);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_file_manager_get_user_state_directory(void);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../file_manager.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_file_read_text_status_t to_c_file_read_text_status(nativeapi::FileReadTextStatus value);
inline nativeapi::FileReadTextStatus to_cpp_file_read_text_status(native_file_read_text_status_t value);
inline native_file_read_text_result_t to_c_file_read_text_result(const nativeapi::FileReadTextResult& value);
inline nativeapi::FileReadTextResult to_cpp_file_read_text_result(const native_file_read_text_result_t& value);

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

#endif  // __cplusplus
