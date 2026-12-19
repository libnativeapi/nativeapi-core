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

typedef unsigned int native_file_watch_id_t;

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

FFI_PLUGIN_EXPORT
bool native_file_manager_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_file_manager_is_directory_watching_supported(void);

FFI_PLUGIN_EXPORT
bool native_file_manager_reveal(const char* path);

FFI_PLUGIN_EXPORT
bool native_file_manager_open_path(const char* path);

FFI_PLUGIN_EXPORT
native_file_watch_id_t native_file_manager_watch_directory(const char* path);

FFI_PLUGIN_EXPORT
bool native_file_manager_unwatch_directory(native_file_watch_id_t watch_id);

FFI_PLUGIN_EXPORT
bool native_file_manager_is_watching_directory(native_file_watch_id_t watch_id);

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
