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

typedef enum {
  NATIVE_NOTIFICATION_PERMISSION_STATUS_NOT_DETERMINED = 0,
  NATIVE_NOTIFICATION_PERMISSION_STATUS_GRANTED = 1,
  NATIVE_NOTIFICATION_PERMISSION_STATUS_DENIED = 2,
  NATIVE_NOTIFICATION_PERMISSION_STATUS_PERMANENTLY_DENIED = 3,
  NATIVE_NOTIFICATION_PERMISSION_STATUS_PROVISIONAL = 4,
  NATIVE_NOTIFICATION_PERMISSION_STATUS_UNSUPPORTED = 5,
} native_notification_permission_status_t;

typedef enum {
  NATIVE_NOTIFICATION_IMPORTANCE_DEFAULT = 0,
  NATIVE_NOTIFICATION_IMPORTANCE_MIN = 1,
  NATIVE_NOTIFICATION_IMPORTANCE_LOW = 2,
  NATIVE_NOTIFICATION_IMPORTANCE_HIGH = 3,
} native_notification_importance_t;

typedef struct native_notification_permission_result_t native_notification_permission_result_t;
/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_notification_manager_get_permission_status_async_callback_t)(const native_notification_permission_result_t* arg0, native_event_delivery_t delivery, void* user_data);

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_notification_manager_request_permission_async_callback_t)(const native_notification_permission_result_t* arg0, native_event_delivery_t delivery, void* user_data);

typedef void (*native_notification_manager_post_async_callback_t)(bool arg0, void* user_data);

typedef struct {
  bool allow_alert;
  bool allow_sound;
  bool allow_badge;
  bool allow_provisional;
} native_notification_permission_options_t;

struct native_notification_permission_result_t {
  native_notification_permission_status_t status;
};

typedef struct {
  char* id;
  char* name;
  char* description;
  native_notification_importance_t importance;
  bool enable_sound;
  bool enable_vibration;
  bool show_badge;
} native_notification_channel_t;

typedef struct {
  char* tag;
  char* title;
  char* subtitle;
  char* body;
  char* channel_id;
  char* payload;
  native_string_list_t actions;
  bool is_silent;
  int badge_number;
  long long delay_ms;
} native_notification_request_t;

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
      char* tag;
      int action_index;
      char* payload;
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

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_notification_permission_options_free(native_notification_permission_options_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_notification_permission_result_free(native_notification_permission_result_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_notification_channel_free(native_notification_channel_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_notification_request_free(native_notification_request_t* value);

FFI_PLUGIN_EXPORT
bool native_notification_manager_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_notification_manager_initialize(void);

FFI_PLUGIN_EXPORT
bool native_notification_manager_initialize_for_app(const char* app_name, native_notification_shortcut_policy_t shortcut_policy);

FFI_PLUGIN_EXPORT
void native_notification_manager_shutdown(void);

FFI_PLUGIN_EXPORT
void native_notification_manager_get_permission_status_async(native_notification_manager_get_permission_status_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
void native_notification_manager_request_permission_async(native_notification_permission_options_t options, native_notification_manager_request_permission_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
bool native_notification_manager_register_channel(native_notification_channel_t channel);

FFI_PLUGIN_EXPORT
void native_notification_manager_post_async(native_notification_request_t request, native_notification_manager_post_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
bool native_notification_manager_show(const char* title, const char* message, const char* tag, const char* button_label);

FFI_PLUGIN_EXPORT
bool native_notification_manager_show_local(const char* tag, const char* title, const char* subtitle, const char* message, bool is_silent, native_string_list_t actions);

FFI_PLUGIN_EXPORT
bool native_notification_manager_remove(const char* tag);

FFI_PLUGIN_EXPORT
bool native_notification_manager_remove_all(void);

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

#include <cstdlib>
#include <stdexcept>
#include "../foundation/handle_table.h"
inline native_notification_shortcut_policy_t to_c_notification_shortcut_policy(nativeapi::NotificationShortcutPolicy value);
inline nativeapi::NotificationShortcutPolicy to_cpp_notification_shortcut_policy(native_notification_shortcut_policy_t value);
inline native_notification_close_reason_t to_c_notification_close_reason(nativeapi::NotificationCloseReason value);
inline nativeapi::NotificationCloseReason to_cpp_notification_close_reason(native_notification_close_reason_t value);
inline native_notification_permission_status_t to_c_notification_permission_status(nativeapi::NotificationPermissionStatus value);
inline nativeapi::NotificationPermissionStatus to_cpp_notification_permission_status(native_notification_permission_status_t value);
inline native_notification_importance_t to_c_notification_importance(nativeapi::NotificationImportance value);
inline nativeapi::NotificationImportance to_cpp_notification_importance(native_notification_importance_t value);
inline native_notification_permission_options_t to_c_notification_permission_options(const nativeapi::NotificationPermissionOptions& value);
inline nativeapi::NotificationPermissionOptions to_cpp_notification_permission_options(const native_notification_permission_options_t& value);
inline native_notification_permission_result_t to_c_notification_permission_result(const nativeapi::NotificationPermissionResult& value);
inline nativeapi::NotificationPermissionResult to_cpp_notification_permission_result(const native_notification_permission_result_t& value);
inline native_notification_channel_t to_c_notification_channel(const nativeapi::NotificationChannel& value);
inline nativeapi::NotificationChannel to_cpp_notification_channel(const native_notification_channel_t& value);
inline native_notification_request_t to_c_notification_request(const nativeapi::NotificationRequest& value);
inline nativeapi::NotificationRequest to_cpp_notification_request(const native_notification_request_t& value);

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

inline native_notification_permission_status_t to_c_notification_permission_status(nativeapi::NotificationPermissionStatus value) {
  switch (value) {
    case nativeapi::NotificationPermissionStatus::NotDetermined:
      return NATIVE_NOTIFICATION_PERMISSION_STATUS_NOT_DETERMINED;
    case nativeapi::NotificationPermissionStatus::Granted:
      return NATIVE_NOTIFICATION_PERMISSION_STATUS_GRANTED;
    case nativeapi::NotificationPermissionStatus::Denied:
      return NATIVE_NOTIFICATION_PERMISSION_STATUS_DENIED;
    case nativeapi::NotificationPermissionStatus::PermanentlyDenied:
      return NATIVE_NOTIFICATION_PERMISSION_STATUS_PERMANENTLY_DENIED;
    case nativeapi::NotificationPermissionStatus::Provisional:
      return NATIVE_NOTIFICATION_PERMISSION_STATUS_PROVISIONAL;
    case nativeapi::NotificationPermissionStatus::Unsupported:
      return NATIVE_NOTIFICATION_PERMISSION_STATUS_UNSUPPORTED;
    default:
      return NATIVE_NOTIFICATION_PERMISSION_STATUS_NOT_DETERMINED;
  }
}

inline nativeapi::NotificationPermissionStatus to_cpp_notification_permission_status(native_notification_permission_status_t value) {
  switch (value) {
    case NATIVE_NOTIFICATION_PERMISSION_STATUS_NOT_DETERMINED:
      return nativeapi::NotificationPermissionStatus::NotDetermined;
    case NATIVE_NOTIFICATION_PERMISSION_STATUS_GRANTED:
      return nativeapi::NotificationPermissionStatus::Granted;
    case NATIVE_NOTIFICATION_PERMISSION_STATUS_DENIED:
      return nativeapi::NotificationPermissionStatus::Denied;
    case NATIVE_NOTIFICATION_PERMISSION_STATUS_PERMANENTLY_DENIED:
      return nativeapi::NotificationPermissionStatus::PermanentlyDenied;
    case NATIVE_NOTIFICATION_PERMISSION_STATUS_PROVISIONAL:
      return nativeapi::NotificationPermissionStatus::Provisional;
    case NATIVE_NOTIFICATION_PERMISSION_STATUS_UNSUPPORTED:
      return nativeapi::NotificationPermissionStatus::Unsupported;
    default:
      return static_cast<nativeapi::NotificationPermissionStatus>(value);
  }
}

inline native_notification_importance_t to_c_notification_importance(nativeapi::NotificationImportance value) {
  switch (value) {
    case nativeapi::NotificationImportance::Default:
      return NATIVE_NOTIFICATION_IMPORTANCE_DEFAULT;
    case nativeapi::NotificationImportance::Min:
      return NATIVE_NOTIFICATION_IMPORTANCE_MIN;
    case nativeapi::NotificationImportance::Low:
      return NATIVE_NOTIFICATION_IMPORTANCE_LOW;
    case nativeapi::NotificationImportance::High:
      return NATIVE_NOTIFICATION_IMPORTANCE_HIGH;
    default:
      return NATIVE_NOTIFICATION_IMPORTANCE_DEFAULT;
  }
}

inline nativeapi::NotificationImportance to_cpp_notification_importance(native_notification_importance_t value) {
  switch (value) {
    case NATIVE_NOTIFICATION_IMPORTANCE_DEFAULT:
      return nativeapi::NotificationImportance::Default;
    case NATIVE_NOTIFICATION_IMPORTANCE_MIN:
      return nativeapi::NotificationImportance::Min;
    case NATIVE_NOTIFICATION_IMPORTANCE_LOW:
      return nativeapi::NotificationImportance::Low;
    case NATIVE_NOTIFICATION_IMPORTANCE_HIGH:
      return nativeapi::NotificationImportance::High;
    default:
      return static_cast<nativeapi::NotificationImportance>(value);
  }
}

inline native_notification_permission_options_t to_c_notification_permission_options(const nativeapi::NotificationPermissionOptions& value) {
  native_notification_permission_options_t result = {};
  result.allow_alert = value.allow_alert;
  result.allow_sound = value.allow_sound;
  result.allow_badge = value.allow_badge;
  result.allow_provisional = value.allow_provisional;
  return result;
}

inline bool try_to_cpp_notification_permission_options(const native_notification_permission_options_t& value, nativeapi::NotificationPermissionOptions& result) {
  result = {};
  result.allow_alert = value.allow_alert;
  result.allow_sound = value.allow_sound;
  result.allow_badge = value.allow_badge;
  result.allow_provisional = value.allow_provisional;
  return true;
}

inline nativeapi::NotificationPermissionOptions to_cpp_notification_permission_options(const native_notification_permission_options_t& value) {
  nativeapi::NotificationPermissionOptions result = {};
  (void)try_to_cpp_notification_permission_options(value, result);
  return result;
}

inline native_notification_permission_result_t to_c_notification_permission_result(const nativeapi::NotificationPermissionResult& value) {
  native_notification_permission_result_t result = {};
  result.status = to_c_notification_permission_status(value.status);
  return result;
}

inline bool try_to_cpp_notification_permission_result(const native_notification_permission_result_t& value, nativeapi::NotificationPermissionResult& result) {
  result = {};
  result.status = to_cpp_notification_permission_status(value.status);
  return true;
}

inline nativeapi::NotificationPermissionResult to_cpp_notification_permission_result(const native_notification_permission_result_t& value) {
  nativeapi::NotificationPermissionResult result = {};
  (void)try_to_cpp_notification_permission_result(value, result);
  return result;
}

inline native_notification_channel_t to_c_notification_channel(const nativeapi::NotificationChannel& value) {
  native_notification_channel_t result = {};
  result.id = to_c_str(value.id);
  result.name = to_c_str(value.name);
  result.description = to_c_str(value.description);
  result.importance = to_c_notification_importance(value.importance);
  result.enable_sound = value.enable_sound;
  result.enable_vibration = value.enable_vibration;
  result.show_badge = value.show_badge;
  return result;
}

inline bool try_to_cpp_notification_channel(const native_notification_channel_t& value, nativeapi::NotificationChannel& result) {
  result = {};
  result.id = value.id ? value.id : "";
  result.name = value.name ? value.name : "";
  result.description = value.description ? value.description : "";
  result.importance = to_cpp_notification_importance(value.importance);
  result.enable_sound = value.enable_sound;
  result.enable_vibration = value.enable_vibration;
  result.show_badge = value.show_badge;
  return true;
}

inline nativeapi::NotificationChannel to_cpp_notification_channel(const native_notification_channel_t& value) {
  nativeapi::NotificationChannel result = {};
  (void)try_to_cpp_notification_channel(value, result);
  return result;
}

inline native_notification_request_t to_c_notification_request(const nativeapi::NotificationRequest& value) {
  native_notification_request_t result = {};
  result.tag = to_c_str(value.tag);
  result.title = to_c_str(value.title);
  result.subtitle = to_c_str(value.subtitle);
  result.body = to_c_str(value.body);
  result.channel_id = to_c_str(value.channel_id);
  result.payload = to_c_str(value.payload);
  result.actions = to_c_string_list(value.actions);
  result.is_silent = value.is_silent;
  result.badge_number = value.badge_number;
  result.delay_ms = value.delay_ms;
  return result;
}

inline bool try_to_cpp_notification_request(const native_notification_request_t& value, nativeapi::NotificationRequest& result) {
  result = {};
  result.tag = value.tag ? value.tag : "";
  result.title = value.title ? value.title : "";
  result.subtitle = value.subtitle ? value.subtitle : "";
  result.body = value.body ? value.body : "";
  result.channel_id = value.channel_id ? value.channel_id : "";
  result.payload = value.payload ? value.payload : "";
  if (value.actions.count < 0 || (value.actions.count && !value.actions.items)) return false;
  for (long i = 0; i < value.actions.count; ++i) {
    if (!value.actions.items[i]) return false;
    result.actions.emplace_back(value.actions.items[i]);
  }
  result.is_silent = value.is_silent;
  result.badge_number = value.badge_number;
  result.delay_ms = value.delay_ms;
  return true;
}

inline nativeapi::NotificationRequest to_cpp_notification_request(const native_notification_request_t& value) {
  nativeapi::NotificationRequest result = {};
  (void)try_to_cpp_notification_request(value, result);
  return result;
}

#endif  // __cplusplus
