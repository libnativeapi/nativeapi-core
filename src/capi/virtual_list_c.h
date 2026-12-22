// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
typedef uint64_t native_view_t;

#include "geometry_c.h"
#include "view_c.h"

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

typedef void (*native_virtual_list_set_bind_slot_handler_callback_t)(long long arg0, int arg1, void* user_data);

typedef void (*native_virtual_list_set_recycle_slot_handler_callback_t)(long long arg0, void* user_data);

typedef void (*native_virtual_list_set_teardown_slot_handler_callback_t)(long long arg0, void* user_data);

typedef void (*native_virtual_list_set_scrolled_handler_callback_t)(double arg0, double arg1, void* user_data);

/// Opaque VirtualList handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_VIRTUAL_LIST rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
///
/// A VirtualList is a View: this handle is accepted wherever a native_view_t is,
/// including its listener registration.
typedef uint64_t native_virtual_list_t;

/// Never refers to a live VirtualList.
#define NATIVE_INVALID_VIRTUAL_LIST ((native_virtual_list_t)0)

/// Creates a VirtualList instance; release it with native_virtual_list_free().
FFI_PLUGIN_EXPORT
native_virtual_list_t native_virtual_list_create(void);

FFI_PLUGIN_EXPORT
void native_virtual_list_set_item_count(native_virtual_list_t virtual_list, int count);

FFI_PLUGIN_EXPORT
int native_virtual_list_get_item_count(native_virtual_list_t virtual_list);

FFI_PLUGIN_EXPORT
void native_virtual_list_set_vertical(native_virtual_list_t virtual_list, bool is_vertical);

FFI_PLUGIN_EXPORT
bool native_virtual_list_is_vertical(native_virtual_list_t virtual_list);

FFI_PLUGIN_EXPORT
void native_virtual_list_set_spacing(native_virtual_list_t virtual_list, double spacing);

FFI_PLUGIN_EXPORT
double native_virtual_list_get_spacing(native_virtual_list_t virtual_list);

FFI_PLUGIN_EXPORT
void native_virtual_list_set_estimated_item_extent(native_virtual_list_t virtual_list, double extent);

FFI_PLUGIN_EXPORT
double native_virtual_list_get_estimated_item_extent(native_virtual_list_t virtual_list);

FFI_PLUGIN_EXPORT
void native_virtual_list_set_slot_content_view(native_virtual_list_t virtual_list, long long slot_id, native_view_t content_view);

FFI_PLUGIN_EXPORT
void native_virtual_list_set_slot_extent(native_virtual_list_t virtual_list, long long slot_id, double extent);

FFI_PLUGIN_EXPORT
native_rectangle_t native_virtual_list_get_slot_frame(native_virtual_list_t virtual_list, long long slot_id);

FFI_PLUGIN_EXPORT
native_point_t native_virtual_list_get_scroll_offset(native_virtual_list_t virtual_list);

FFI_PLUGIN_EXPORT
void native_virtual_list_scroll_to_index(native_virtual_list_t virtual_list, int index, bool animated);

FFI_PLUGIN_EXPORT
void native_virtual_list_reload_data(native_virtual_list_t virtual_list);

FFI_PLUGIN_EXPORT
void native_virtual_list_set_bind_slot_handler(native_virtual_list_t virtual_list, native_virtual_list_set_bind_slot_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data);

FFI_PLUGIN_EXPORT
void native_virtual_list_set_recycle_slot_handler(native_virtual_list_t virtual_list, native_virtual_list_set_recycle_slot_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data);

FFI_PLUGIN_EXPORT
void native_virtual_list_set_teardown_slot_handler(native_virtual_list_t virtual_list, native_virtual_list_set_teardown_slot_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data);

FFI_PLUGIN_EXPORT
void native_virtual_list_set_scrolled_handler(native_virtual_list_t virtual_list, native_virtual_list_set_scrolled_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_virtual_list_free(native_virtual_list_t virtual_list);

#ifdef __cplusplus
}
#endif
