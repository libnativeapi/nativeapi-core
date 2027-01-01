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

typedef void (*native_in_app_review_request_review_callback_t)(bool arg0, void* user_data);

typedef void (*native_in_app_review_open_store_listing_callback_t)(bool arg0, void* user_data);

FFI_PLUGIN_EXPORT
bool native_in_app_review_is_supported(void);

FFI_PLUGIN_EXPORT
void native_in_app_review_request_review(native_in_app_review_request_review_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_in_app_review_open_store_listing(const char* app_id, native_in_app_review_open_store_listing_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

#ifdef __cplusplus
}
#endif
