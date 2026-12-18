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

typedef enum {
  NATIVE_NOTIFICATION_SHORTCUT_POLICY_REQUIRE_CREATE = 0,
  NATIVE_NOTIFICATION_SHORTCUT_POLICY_REQUIRE_NO_CREATE = 1,
  NATIVE_NOTIFICATION_SHORTCUT_POLICY_IGNORE = 2,
} native_notification_shortcut_policy_t;

typedef enum {
  NATIVE_NOTIFICATION_CLOSE_REASON_UNKNOWN = 0,
  NATIVE_NOTIFICATION_CLOSE_REASON_USER_CANCELED = 1,
  NATIVE_NOTIFICATION_CLOSE_REASON_TIMED_OUT = 2,
} native_notification_close_reason_t;

/// Which concrete NotificationEvent arrived.
typedef enum {
  NATIVE_NOTIFICATION_EVENT_TYPE_ACTIVATED = 0,
  NATIVE_NOTIFICATION_EVENT_TYPE_SHOWN = 1,
  NATIVE_NOTIFICATION_EVENT_TYPE_CLOSED = 2,
  NATIVE_NOTIFICATION_EVENT_TYPE_FAILED = 3,
} native_notification_event_type_t;

/// One NotificationEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_notification_event_type_t type;
  union {
    struct {
      char* argument;
    } activated;
    struct {
      char* tag;
    } shown;
    struct {
      char* tag;
      native_notification_close_reason_t reason;
    } closed;
    struct {
      char* tag;
      char* message;
    } failed;
  } data;
} native_notification_event_t;

typedef void (*native_notification_event_callback_t)(const native_notification_event_t* event, void* user_data);
typedef void (*native_notification_event_callback_t_async)(const native_notification_event_t* event, native_event_delivery_t delivery, void* user_data);

FFI_PLUGIN_EXPORT
bool native_notification_manager_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_notification_manager_initialize(void);

FFI_PLUGIN_EXPORT
bool native_notification_manager_initialize_for_app(const char* app_name, native_notification_shortcut_policy_t shortcut_policy);

FFI_PLUGIN_EXPORT
void native_notification_manager_shutdown(void);

FFI_PLUGIN_EXPORT
bool native_notification_manager_show(const char* title, const char* message, const char* tag, const char* button_label);

FFI_PLUGIN_EXPORT
bool native_notification_manager_show_local(const char* tag, const char* title, const char* subtitle, const char* message, bool is_silent, native_string_list_t actions);

FFI_PLUGIN_EXPORT
bool native_notification_manager_remove(const char* tag);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_notification_manager_get_last_error(void);

/// Registers @p callback for every NotificationEvent this NotificationManager emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_notification_manager_add_listener(native_notification_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_notification_manager_add_listener_async(native_notification_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_notification_manager_remove_listener(native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class NotificationEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_notification_event(const nativeapi::NotificationEvent& event, native_notification_event_t* out);
/// Releases everything to_c_notification_event() allocated.
void free_c_notification_event(native_notification_event_t* value);

#endif

#ifdef __cplusplus
#include "../notification_manager.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_notification_shortcut_policy_t to_c_notification_shortcut_policy(nativeapi::NotificationShortcutPolicy value);
inline nativeapi::NotificationShortcutPolicy to_cpp_notification_shortcut_policy(native_notification_shortcut_policy_t value);
inline native_notification_close_reason_t to_c_notification_close_reason(nativeapi::NotificationCloseReason value);
inline nativeapi::NotificationCloseReason to_cpp_notification_close_reason(native_notification_close_reason_t value);

inline native_notification_shortcut_policy_t to_c_notification_shortcut_policy(nativeapi::NotificationShortcutPolicy value) {
  switch (value) {
    case nativeapi::NotificationShortcutPolicy::RequireCreate:
      return NATIVE_NOTIFICATION_SHORTCUT_POLICY_REQUIRE_CREATE;
    case nativeapi::NotificationShortcutPolicy::RequireNoCreate:
      return NATIVE_NOTIFICATION_SHORTCUT_POLICY_REQUIRE_NO_CREATE;
    case nativeapi::NotificationShortcutPolicy::Ignore:
      return NATIVE_NOTIFICATION_SHORTCUT_POLICY_IGNORE;
    default:
      return NATIVE_NOTIFICATION_SHORTCUT_POLICY_REQUIRE_CREATE;
  }
}

inline nativeapi::NotificationShortcutPolicy to_cpp_notification_shortcut_policy(native_notification_shortcut_policy_t value) {
  switch (value) {
    case NATIVE_NOTIFICATION_SHORTCUT_POLICY_REQUIRE_CREATE:
      return nativeapi::NotificationShortcutPolicy::RequireCreate;
    case NATIVE_NOTIFICATION_SHORTCUT_POLICY_REQUIRE_NO_CREATE:
      return nativeapi::NotificationShortcutPolicy::RequireNoCreate;
    case NATIVE_NOTIFICATION_SHORTCUT_POLICY_IGNORE:
      return nativeapi::NotificationShortcutPolicy::Ignore;
    default:
      return static_cast<nativeapi::NotificationShortcutPolicy>(value);
  }
}

inline native_notification_close_reason_t to_c_notification_close_reason(nativeapi::NotificationCloseReason value) {
  switch (value) {
    case nativeapi::NotificationCloseReason::Unknown:
      return NATIVE_NOTIFICATION_CLOSE_REASON_UNKNOWN;
    case nativeapi::NotificationCloseReason::UserCanceled:
      return NATIVE_NOTIFICATION_CLOSE_REASON_USER_CANCELED;
    case nativeapi::NotificationCloseReason::TimedOut:
      return NATIVE_NOTIFICATION_CLOSE_REASON_TIMED_OUT;
    default:
      return NATIVE_NOTIFICATION_CLOSE_REASON_UNKNOWN;
  }
}

inline nativeapi::NotificationCloseReason to_cpp_notification_close_reason(native_notification_close_reason_t value) {
  switch (value) {
    case NATIVE_NOTIFICATION_CLOSE_REASON_UNKNOWN:
      return nativeapi::NotificationCloseReason::Unknown;
    case NATIVE_NOTIFICATION_CLOSE_REASON_USER_CANCELED:
      return nativeapi::NotificationCloseReason::UserCanceled;
    case NATIVE_NOTIFICATION_CLOSE_REASON_TIMED_OUT:
      return nativeapi::NotificationCloseReason::TimedOut;
    default:
      return static_cast<nativeapi::NotificationCloseReason>(value);
  }
}

#endif  // __cplusplus
