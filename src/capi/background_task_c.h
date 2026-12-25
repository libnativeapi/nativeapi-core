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

typedef unsigned long long native_background_task_id_t;

typedef void (*native_background_task_manager_begin_task_callback_t)(void* user_data);

FFI_PLUGIN_EXPORT
bool native_background_task_manager_is_supported(void);

FFI_PLUGIN_EXPORT
native_background_task_id_t native_background_task_manager_begin_task(const char* reason, native_background_task_manager_begin_task_callback_t on_expiration, void* on_expiration_user_data, native_release_user_data_t on_expiration_release_user_data);

FFI_PLUGIN_EXPORT
bool native_background_task_manager_end_task(native_background_task_id_t task_id);

FFI_PLUGIN_EXPORT
long long native_background_task_manager_get_remaining_time_ms(native_background_task_id_t task_id);

#ifdef __cplusplus
}
#endif
