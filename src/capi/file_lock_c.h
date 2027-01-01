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

typedef unsigned int native_file_lock_id_t;

/// Opaque FileLock handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_FILE_LOCK rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_file_lock_t;

/// Never refers to a live FileLock.
#define NATIVE_INVALID_FILE_LOCK ((native_file_lock_t)0)

/// Creates a FileLock instance; release it with native_file_lock_free().
FFI_PLUGIN_EXPORT
native_file_lock_t native_file_lock_create(const char* path);

FFI_PLUGIN_EXPORT
bool native_file_lock_is_supported(void);

FFI_PLUGIN_EXPORT
native_file_lock_id_t native_file_lock_get_id(native_file_lock_t file_lock);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_file_lock_get_path(native_file_lock_t file_lock);

FFI_PLUGIN_EXPORT
bool native_file_lock_lock(native_file_lock_t file_lock);

FFI_PLUGIN_EXPORT
bool native_file_lock_try_lock(native_file_lock_t file_lock);

FFI_PLUGIN_EXPORT
bool native_file_lock_unlock(native_file_lock_t file_lock);

FFI_PLUGIN_EXPORT
bool native_file_lock_is_locked(native_file_lock_t file_lock);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_file_lock_free(native_file_lock_t file_lock);

#ifdef __cplusplus
}
#endif
