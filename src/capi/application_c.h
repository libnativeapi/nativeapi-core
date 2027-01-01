// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
#include "string_utils_c.h"
typedef uint64_t native_event_request_t;
typedef uint64_t native_image_t;
typedef uint64_t native_menu_t;
typedef uint64_t native_window_t;

#include "event_request_c.h"
#include "image_c.h"
#include "menu_c.h"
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
  NATIVE_LOG_LEVEL_OFF = 0,
  NATIVE_LOG_LEVEL_ERROR = 1,
  NATIVE_LOG_LEVEL_WARNING = 2,
  NATIVE_LOG_LEVEL_INFO = 3,
  NATIVE_LOG_LEVEL_DEBUG = 4,
  NATIVE_LOG_LEVEL_TRACE = 5,
} native_log_level_t;

typedef enum {
  NATIVE_SYSTEM_SHUTDOWN_REASON_UNKNOWN = 0,
  NATIVE_SYSTEM_SHUTDOWN_REASON_SHUTDOWN = 1,
  NATIVE_SYSTEM_SHUTDOWN_REASON_LOGOFF = 2,
} native_system_shutdown_reason_t;

typedef enum {
  NATIVE_SYSTEM_SESSION_CHANGE_REASON_UNKNOWN = 0,
  NATIVE_SYSTEM_SESSION_CHANGE_REASON_CONSOLE_CONNECT = 1,
  NATIVE_SYSTEM_SESSION_CHANGE_REASON_CONSOLE_DISCONNECT = 2,
  NATIVE_SYSTEM_SESSION_CHANGE_REASON_REMOTE_CONNECT = 3,
  NATIVE_SYSTEM_SESSION_CHANGE_REASON_REMOTE_DISCONNECT = 4,
  NATIVE_SYSTEM_SESSION_CHANGE_REASON_SESSION_LOGON = 5,
  NATIVE_SYSTEM_SESSION_CHANGE_REASON_SESSION_LOGOFF = 6,
  NATIVE_SYSTEM_SESSION_CHANGE_REASON_SESSION_LOCK = 7,
  NATIVE_SYSTEM_SESSION_CHANGE_REASON_SESSION_UNLOCK = 8,
  NATIVE_SYSTEM_SESSION_CHANGE_REASON_REMOTE_CONTROL = 9,
} native_system_session_change_reason_t;

typedef enum {
  NATIVE_APPLICATION_LIFECYCLE_PHASE_ACTIVE = 0,
  NATIVE_APPLICATION_LIFECYCLE_PHASE_INACTIVE = 1,
  NATIVE_APPLICATION_LIFECYCLE_PHASE_BACKGROUND = 2,
} native_application_lifecycle_phase_t;

typedef enum {
  NATIVE_MEMORY_PRESSURE_LEVEL_MODERATE = 0,
  NATIVE_MEMORY_PRESSURE_LEVEL_LOW = 1,
  NATIVE_MEMORY_PRESSURE_LEVEL_CRITICAL = 2,
} native_memory_pressure_level_t;

typedef struct {
  char* identifier;
  char* name;
  native_image_t icon;
} native_application_metadata_t;

typedef struct {
  unsigned long process_id;
  char* identifier;
  char* name;
} native_frontmost_application_t;

/// Opaque RunningApplication handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_RUNNING_APPLICATION rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_running_application_t;

/// Never refers to a live RunningApplication.
#define NATIVE_INVALID_RUNNING_APPLICATION ((native_running_application_t)0)

/// Owning list of RunningApplication handles.
typedef struct {
  native_running_application_t* running_applications;
  long count;
} native_running_application_list_t;

/// Which concrete ApplicationEvent arrived.
typedef enum {
  NATIVE_APPLICATION_EVENT_TYPE_STARTED = 0,
  NATIVE_APPLICATION_EVENT_TYPE_EXITING = 1,
  NATIVE_APPLICATION_EVENT_TYPE_ACTIVATED = 2,
  NATIVE_APPLICATION_EVENT_TYPE_DEACTIVATED = 3,
  NATIVE_APPLICATION_EVENT_TYPE_QUIT_REQUESTED = 4,
  NATIVE_APPLICATION_EVENT_TYPE_SYSTEM_BRIGHTNESS_CHANGED = 5,
  NATIVE_APPLICATION_EVENT_TYPE_SECOND_INSTANCE = 6,
  NATIVE_APPLICATION_EVENT_TYPE_REOPENED = 7,
  NATIVE_APPLICATION_EVENT_TYPE_SYSTEM_SHUTDOWN = 8,
  NATIVE_APPLICATION_EVENT_TYPE_SYSTEM_SESSION_CHANGED = 9,
  NATIVE_APPLICATION_EVENT_TYPE_RUNNING_APPLICATION_LAUNCHED = 10,
  NATIVE_APPLICATION_EVENT_TYPE_RUNNING_APPLICATION_TERMINATED = 11,
  NATIVE_APPLICATION_EVENT_TYPE_LIFECYCLE_PHASE_CHANGED = 12,
  NATIVE_APPLICATION_EVENT_TYPE_MEMORY_WARNING = 13,
  NATIVE_APPLICATION_EVENT_TYPE_LOCALE_CHANGED = 14,
} native_application_event_type_t;

/// One ApplicationEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_application_event_type_t type;
  union {
    struct {
      int exit_code;
    } exiting;
    struct {
      native_event_request_t request;
    } quit_requested;
    struct {
      native_brightness_t brightness;
    } system_brightness_changed;
    struct {
      native_string_list_t arguments;
      char* working_directory;
    } second_instance;
    struct {
      bool has_visible_windows;
    } reopened;
    struct {
      native_system_shutdown_reason_t shutdown_reason;
    } system_shutdown;
    struct {
      native_system_session_change_reason_t session_change_reason;
      int session_id;
    } system_session_changed;
    struct {
      native_running_application_t application;
    } running_application_launched;
    struct {
      native_running_application_t application;
    } running_application_terminated;
    struct {
      native_application_lifecycle_phase_t phase;
    } lifecycle_phase_changed;
    struct {
      native_memory_pressure_level_t level;
    } memory_warning;
    struct {
      char* locale;
    } locale_changed;
  } data;
} native_application_event_t;

typedef void (*native_application_event_callback_t)(const native_application_event_t* event, void* user_data);
typedef void (*native_application_event_callback_t_async)(const native_application_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_application_metadata_free(native_application_metadata_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_frontmost_application_free(native_frontmost_application_t* value);

FFI_PLUGIN_EXPORT
unsigned long native_running_application_get_process_id(native_running_application_t running_application);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_running_application_get_identifier(native_running_application_t running_application);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_running_application_get_name(native_running_application_t running_application);

/// Caller owns the returned handle; release it with native_image_free().
FFI_PLUGIN_EXPORT
native_image_t native_running_application_get_icon(native_running_application_t running_application);

FFI_PLUGIN_EXPORT
bool native_running_application_is_frontmost(native_running_application_t running_application);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_running_application_free(native_running_application_t running_application);

/// Frees the array and releases every handle it contains.
FFI_PLUGIN_EXPORT
void native_running_application_list_free(native_running_application_list_t* list);

/// Frees only the array; the caller takes over the handles.
FFI_PLUGIN_EXPORT
void native_running_application_list_release(native_running_application_list_t* list);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_application_get_environment_value(const char* name);

FFI_PLUGIN_EXPORT
bool native_application_set_identifier(const char* identifier);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_application_get_identifier(void);

FFI_PLUGIN_EXPORT
int native_application_run(void);

FFI_PLUGIN_EXPORT
int native_application_run_with_window(native_window_t window);

FFI_PLUGIN_EXPORT
void native_application_quit(int exit_code);

FFI_PLUGIN_EXPORT
bool native_application_is_running(void);

FFI_PLUGIN_EXPORT
bool native_application_is_single_instance(void);

FFI_PLUGIN_EXPORT
bool native_application_request_single_instance_lock(const char* identifier, native_string_list_t arguments);

FFI_PLUGIN_EXPORT
bool native_application_has_single_instance_lock(void);

FFI_PLUGIN_EXPORT
void native_application_release_single_instance_lock(void);

FFI_PLUGIN_EXPORT
bool native_application_show(void);

FFI_PLUGIN_EXPORT
bool native_application_hide(void);

FFI_PLUGIN_EXPORT
bool native_application_is_visible(void);

FFI_PLUGIN_EXPORT
bool native_application_set_icon(const char* icon_path);

FFI_PLUGIN_EXPORT
bool native_application_set_icon_image(native_image_t image);

FFI_PLUGIN_EXPORT
bool native_application_reset_icon(void);

FFI_PLUGIN_EXPORT
bool native_application_set_terminate_after_last_window_closed(bool is_enabled);

FFI_PLUGIN_EXPORT
bool native_application_should_terminate_after_last_window_closed(void);

FFI_PLUGIN_EXPORT
bool native_application_is_active(void);

FFI_PLUGIN_EXPORT
native_application_lifecycle_phase_t native_application_get_lifecycle_phase(void);

FFI_PLUGIN_EXPORT
bool native_application_deactivate(void);

FFI_PLUGIN_EXPORT
bool native_application_set_dock_icon_visible(bool visible);

FFI_PLUGIN_EXPORT
bool native_application_set_progress_bar(double progress);

FFI_PLUGIN_EXPORT
bool native_application_set_badge_label(const char* label);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_application_get_badge_label(void);

FFI_PLUGIN_EXPORT
bool native_application_set_brightness(native_brightness_t brightness);

FFI_PLUGIN_EXPORT
native_brightness_t native_application_get_system_brightness(void);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_application_get_system_locale(void);

FFI_PLUGIN_EXPORT
native_string_list_t native_application_get_preferred_languages(void);

FFI_PLUGIN_EXPORT
bool native_application_set_menu_bar(native_menu_t menu);

/// Caller owns the returned handle; release it with native_window_free().
FFI_PLUGIN_EXPORT
native_window_t native_application_get_primary_window(void);

FFI_PLUGIN_EXPORT
void native_application_set_primary_window(native_window_t window);

FFI_PLUGIN_EXPORT
native_window_list_t native_application_get_all_windows(void);

FFI_PLUGIN_EXPORT
native_frontmost_application_t native_application_get_frontmost_application(void);

FFI_PLUGIN_EXPORT
native_running_application_list_t native_application_get_running_applications(void);

FFI_PLUGIN_EXPORT
native_application_metadata_t native_application_resolve_app_metadata(const char* identifier_or_path);

FFI_PLUGIN_EXPORT
void native_application_set_log_level(native_log_level_t level);

FFI_PLUGIN_EXPORT
native_log_level_t native_application_get_log_level(void);

FFI_PLUGIN_EXPORT
bool native_application_set_log_file(const char* path);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_application_get_log_file(void);

/// Registers @p callback for every ApplicationEvent this Application emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_application_add_listener(native_application_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_application_add_listener_async(native_application_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_application_remove_listener(native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class ApplicationEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_application_event(const nativeapi::ApplicationEvent& event, native_application_event_t* out);
/// Releases everything to_c_application_event() allocated.
void free_c_application_event(native_application_event_t* value);

#endif

#ifdef __cplusplus
#include "../application.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

#include <cstdlib>
#include <stdexcept>
#include "../foundation/handle_table.h"
inline native_log_level_t to_c_log_level(nativeapi::LogLevel value);
inline nativeapi::LogLevel to_cpp_log_level(native_log_level_t value);
inline native_system_shutdown_reason_t to_c_system_shutdown_reason(nativeapi::SystemShutdownReason value);
inline nativeapi::SystemShutdownReason to_cpp_system_shutdown_reason(native_system_shutdown_reason_t value);
inline native_system_session_change_reason_t to_c_system_session_change_reason(nativeapi::SystemSessionChangeReason value);
inline nativeapi::SystemSessionChangeReason to_cpp_system_session_change_reason(native_system_session_change_reason_t value);
inline native_application_lifecycle_phase_t to_c_application_lifecycle_phase(nativeapi::ApplicationLifecyclePhase value);
inline nativeapi::ApplicationLifecyclePhase to_cpp_application_lifecycle_phase(native_application_lifecycle_phase_t value);
inline native_memory_pressure_level_t to_c_memory_pressure_level(nativeapi::MemoryPressureLevel value);
inline nativeapi::MemoryPressureLevel to_cpp_memory_pressure_level(native_memory_pressure_level_t value);
inline native_application_metadata_t to_c_application_metadata(const nativeapi::ApplicationMetadata& value);
inline nativeapi::ApplicationMetadata to_cpp_application_metadata(const native_application_metadata_t& value);
inline native_frontmost_application_t to_c_frontmost_application(const nativeapi::FrontmostApplication& value);
inline nativeapi::FrontmostApplication to_cpp_frontmost_application(const native_frontmost_application_t& value);

inline native_log_level_t to_c_log_level(nativeapi::LogLevel value) {
  switch (value) {
    case nativeapi::LogLevel::Off:
      return NATIVE_LOG_LEVEL_OFF;
    case nativeapi::LogLevel::Error:
      return NATIVE_LOG_LEVEL_ERROR;
    case nativeapi::LogLevel::Warning:
      return NATIVE_LOG_LEVEL_WARNING;
    case nativeapi::LogLevel::Info:
      return NATIVE_LOG_LEVEL_INFO;
    case nativeapi::LogLevel::Debug:
      return NATIVE_LOG_LEVEL_DEBUG;
    case nativeapi::LogLevel::Trace:
      return NATIVE_LOG_LEVEL_TRACE;
    default:
      return NATIVE_LOG_LEVEL_OFF;
  }
}

inline nativeapi::LogLevel to_cpp_log_level(native_log_level_t value) {
  switch (value) {
    case NATIVE_LOG_LEVEL_OFF:
      return nativeapi::LogLevel::Off;
    case NATIVE_LOG_LEVEL_ERROR:
      return nativeapi::LogLevel::Error;
    case NATIVE_LOG_LEVEL_WARNING:
      return nativeapi::LogLevel::Warning;
    case NATIVE_LOG_LEVEL_INFO:
      return nativeapi::LogLevel::Info;
    case NATIVE_LOG_LEVEL_DEBUG:
      return nativeapi::LogLevel::Debug;
    case NATIVE_LOG_LEVEL_TRACE:
      return nativeapi::LogLevel::Trace;
    default:
      return static_cast<nativeapi::LogLevel>(value);
  }
}

inline native_system_shutdown_reason_t to_c_system_shutdown_reason(nativeapi::SystemShutdownReason value) {
  switch (value) {
    case nativeapi::SystemShutdownReason::Unknown:
      return NATIVE_SYSTEM_SHUTDOWN_REASON_UNKNOWN;
    case nativeapi::SystemShutdownReason::Shutdown:
      return NATIVE_SYSTEM_SHUTDOWN_REASON_SHUTDOWN;
    case nativeapi::SystemShutdownReason::Logoff:
      return NATIVE_SYSTEM_SHUTDOWN_REASON_LOGOFF;
    default:
      return NATIVE_SYSTEM_SHUTDOWN_REASON_UNKNOWN;
  }
}

inline nativeapi::SystemShutdownReason to_cpp_system_shutdown_reason(native_system_shutdown_reason_t value) {
  switch (value) {
    case NATIVE_SYSTEM_SHUTDOWN_REASON_UNKNOWN:
      return nativeapi::SystemShutdownReason::Unknown;
    case NATIVE_SYSTEM_SHUTDOWN_REASON_SHUTDOWN:
      return nativeapi::SystemShutdownReason::Shutdown;
    case NATIVE_SYSTEM_SHUTDOWN_REASON_LOGOFF:
      return nativeapi::SystemShutdownReason::Logoff;
    default:
      return static_cast<nativeapi::SystemShutdownReason>(value);
  }
}

inline native_system_session_change_reason_t to_c_system_session_change_reason(nativeapi::SystemSessionChangeReason value) {
  switch (value) {
    case nativeapi::SystemSessionChangeReason::Unknown:
      return NATIVE_SYSTEM_SESSION_CHANGE_REASON_UNKNOWN;
    case nativeapi::SystemSessionChangeReason::ConsoleConnect:
      return NATIVE_SYSTEM_SESSION_CHANGE_REASON_CONSOLE_CONNECT;
    case nativeapi::SystemSessionChangeReason::ConsoleDisconnect:
      return NATIVE_SYSTEM_SESSION_CHANGE_REASON_CONSOLE_DISCONNECT;
    case nativeapi::SystemSessionChangeReason::RemoteConnect:
      return NATIVE_SYSTEM_SESSION_CHANGE_REASON_REMOTE_CONNECT;
    case nativeapi::SystemSessionChangeReason::RemoteDisconnect:
      return NATIVE_SYSTEM_SESSION_CHANGE_REASON_REMOTE_DISCONNECT;
    case nativeapi::SystemSessionChangeReason::SessionLogon:
      return NATIVE_SYSTEM_SESSION_CHANGE_REASON_SESSION_LOGON;
    case nativeapi::SystemSessionChangeReason::SessionLogoff:
      return NATIVE_SYSTEM_SESSION_CHANGE_REASON_SESSION_LOGOFF;
    case nativeapi::SystemSessionChangeReason::SessionLock:
      return NATIVE_SYSTEM_SESSION_CHANGE_REASON_SESSION_LOCK;
    case nativeapi::SystemSessionChangeReason::SessionUnlock:
      return NATIVE_SYSTEM_SESSION_CHANGE_REASON_SESSION_UNLOCK;
    case nativeapi::SystemSessionChangeReason::RemoteControl:
      return NATIVE_SYSTEM_SESSION_CHANGE_REASON_REMOTE_CONTROL;
    default:
      return NATIVE_SYSTEM_SESSION_CHANGE_REASON_UNKNOWN;
  }
}

inline nativeapi::SystemSessionChangeReason to_cpp_system_session_change_reason(native_system_session_change_reason_t value) {
  switch (value) {
    case NATIVE_SYSTEM_SESSION_CHANGE_REASON_UNKNOWN:
      return nativeapi::SystemSessionChangeReason::Unknown;
    case NATIVE_SYSTEM_SESSION_CHANGE_REASON_CONSOLE_CONNECT:
      return nativeapi::SystemSessionChangeReason::ConsoleConnect;
    case NATIVE_SYSTEM_SESSION_CHANGE_REASON_CONSOLE_DISCONNECT:
      return nativeapi::SystemSessionChangeReason::ConsoleDisconnect;
    case NATIVE_SYSTEM_SESSION_CHANGE_REASON_REMOTE_CONNECT:
      return nativeapi::SystemSessionChangeReason::RemoteConnect;
    case NATIVE_SYSTEM_SESSION_CHANGE_REASON_REMOTE_DISCONNECT:
      return nativeapi::SystemSessionChangeReason::RemoteDisconnect;
    case NATIVE_SYSTEM_SESSION_CHANGE_REASON_SESSION_LOGON:
      return nativeapi::SystemSessionChangeReason::SessionLogon;
    case NATIVE_SYSTEM_SESSION_CHANGE_REASON_SESSION_LOGOFF:
      return nativeapi::SystemSessionChangeReason::SessionLogoff;
    case NATIVE_SYSTEM_SESSION_CHANGE_REASON_SESSION_LOCK:
      return nativeapi::SystemSessionChangeReason::SessionLock;
    case NATIVE_SYSTEM_SESSION_CHANGE_REASON_SESSION_UNLOCK:
      return nativeapi::SystemSessionChangeReason::SessionUnlock;
    case NATIVE_SYSTEM_SESSION_CHANGE_REASON_REMOTE_CONTROL:
      return nativeapi::SystemSessionChangeReason::RemoteControl;
    default:
      return static_cast<nativeapi::SystemSessionChangeReason>(value);
  }
}

inline native_application_lifecycle_phase_t to_c_application_lifecycle_phase(nativeapi::ApplicationLifecyclePhase value) {
  switch (value) {
    case nativeapi::ApplicationLifecyclePhase::Active:
      return NATIVE_APPLICATION_LIFECYCLE_PHASE_ACTIVE;
    case nativeapi::ApplicationLifecyclePhase::Inactive:
      return NATIVE_APPLICATION_LIFECYCLE_PHASE_INACTIVE;
    case nativeapi::ApplicationLifecyclePhase::Background:
      return NATIVE_APPLICATION_LIFECYCLE_PHASE_BACKGROUND;
    default:
      return NATIVE_APPLICATION_LIFECYCLE_PHASE_ACTIVE;
  }
}

inline nativeapi::ApplicationLifecyclePhase to_cpp_application_lifecycle_phase(native_application_lifecycle_phase_t value) {
  switch (value) {
    case NATIVE_APPLICATION_LIFECYCLE_PHASE_ACTIVE:
      return nativeapi::ApplicationLifecyclePhase::Active;
    case NATIVE_APPLICATION_LIFECYCLE_PHASE_INACTIVE:
      return nativeapi::ApplicationLifecyclePhase::Inactive;
    case NATIVE_APPLICATION_LIFECYCLE_PHASE_BACKGROUND:
      return nativeapi::ApplicationLifecyclePhase::Background;
    default:
      return static_cast<nativeapi::ApplicationLifecyclePhase>(value);
  }
}

inline native_memory_pressure_level_t to_c_memory_pressure_level(nativeapi::MemoryPressureLevel value) {
  switch (value) {
    case nativeapi::MemoryPressureLevel::Moderate:
      return NATIVE_MEMORY_PRESSURE_LEVEL_MODERATE;
    case nativeapi::MemoryPressureLevel::Low:
      return NATIVE_MEMORY_PRESSURE_LEVEL_LOW;
    case nativeapi::MemoryPressureLevel::Critical:
      return NATIVE_MEMORY_PRESSURE_LEVEL_CRITICAL;
    default:
      return NATIVE_MEMORY_PRESSURE_LEVEL_MODERATE;
  }
}

inline nativeapi::MemoryPressureLevel to_cpp_memory_pressure_level(native_memory_pressure_level_t value) {
  switch (value) {
    case NATIVE_MEMORY_PRESSURE_LEVEL_MODERATE:
      return nativeapi::MemoryPressureLevel::Moderate;
    case NATIVE_MEMORY_PRESSURE_LEVEL_LOW:
      return nativeapi::MemoryPressureLevel::Low;
    case NATIVE_MEMORY_PRESSURE_LEVEL_CRITICAL:
      return nativeapi::MemoryPressureLevel::Critical;
    default:
      return static_cast<nativeapi::MemoryPressureLevel>(value);
  }
}

inline native_application_metadata_t to_c_application_metadata(const nativeapi::ApplicationMetadata& value) {
  native_application_metadata_t result = {};
  result.identifier = to_c_str(value.identifier);
  result.name = to_c_str(value.name);
  result.icon = nativeapi::HandleTable::GetInstance().Insert(value.icon);
  return result;
}

inline bool try_to_cpp_application_metadata(const native_application_metadata_t& value, nativeapi::ApplicationMetadata& result) {
  result = {};
  result.identifier = value.identifier ? value.identifier : "";
  result.name = value.name ? value.name : "";
  result.icon = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(value.icon);
  if (value.icon && !result.icon) return false;
  return true;
}

inline nativeapi::ApplicationMetadata to_cpp_application_metadata(const native_application_metadata_t& value) {
  nativeapi::ApplicationMetadata result = {};
  (void)try_to_cpp_application_metadata(value, result);
  return result;
}

inline native_frontmost_application_t to_c_frontmost_application(const nativeapi::FrontmostApplication& value) {
  native_frontmost_application_t result = {};
  result.process_id = value.process_id;
  result.identifier = to_c_str(value.identifier);
  result.name = to_c_str(value.name);
  return result;
}

inline bool try_to_cpp_frontmost_application(const native_frontmost_application_t& value, nativeapi::FrontmostApplication& result) {
  result = {};
  result.process_id = value.process_id;
  result.identifier = value.identifier ? value.identifier : "";
  result.name = value.name ? value.name : "";
  return true;
}

inline nativeapi::FrontmostApplication to_cpp_frontmost_application(const native_frontmost_application_t& value) {
  nativeapi::FrontmostApplication result = {};
  (void)try_to_cpp_frontmost_application(value, result);
  return result;
}

#endif  // __cplusplus
