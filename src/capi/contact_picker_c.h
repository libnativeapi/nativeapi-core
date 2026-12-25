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
  NATIVE_CONTACT_PICK_STATUS_OK = 0,
  NATIVE_CONTACT_PICK_STATUS_CANCELLED = 1,
  NATIVE_CONTACT_PICK_STATUS_FAILED = 2,
  NATIVE_CONTACT_PICK_STATUS_UNSUPPORTED = 3,
} native_contact_pick_status_t;

/// Opaque ContactPickSession handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_CONTACT_PICK_SESSION rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_contact_pick_session_t;

/// Never refers to a live ContactPickSession.
#define NATIVE_INVALID_CONTACT_PICK_SESSION ((native_contact_pick_session_t)0)

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_contact_picker_pick_contacts_callback_t)(native_contact_pick_session_t arg0, native_event_delivery_t delivery, void* user_data);

/// Opaque PickedContact handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_PICKED_CONTACT rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_picked_contact_t;

/// Never refers to a live PickedContact.
#define NATIVE_INVALID_PICKED_CONTACT ((native_picked_contact_t)0)

/// Owning list of PickedContact handles.
typedef struct {
  native_picked_contact_t* picked_contacts;
  long count;
} native_picked_contact_list_t;

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_picked_contact_get_identifier(native_picked_contact_t picked_contact);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_picked_contact_get_display_name(native_picked_contact_t picked_contact);

FFI_PLUGIN_EXPORT
native_string_list_t native_picked_contact_get_phone_numbers(native_picked_contact_t picked_contact);

FFI_PLUGIN_EXPORT
native_string_list_t native_picked_contact_get_emails(native_picked_contact_t picked_contact);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_picked_contact_free(native_picked_contact_t picked_contact);

/// Frees the array and releases every handle it contains.
FFI_PLUGIN_EXPORT
void native_picked_contact_list_free(native_picked_contact_list_t* list);

/// Frees only the array; the caller takes over the handles.
FFI_PLUGIN_EXPORT
void native_picked_contact_list_release(native_picked_contact_list_t* list);

FFI_PLUGIN_EXPORT
native_contact_pick_status_t native_contact_pick_session_get_status(native_contact_pick_session_t contact_pick_session);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_contact_pick_session_get_error_message(native_contact_pick_session_t contact_pick_session);

FFI_PLUGIN_EXPORT
native_picked_contact_list_t native_contact_pick_session_get_contacts(native_contact_pick_session_t contact_pick_session);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_contact_pick_session_free(native_contact_pick_session_t contact_pick_session);

FFI_PLUGIN_EXPORT
bool native_contact_picker_is_supported(void);

FFI_PLUGIN_EXPORT
void native_contact_picker_pick_contacts(bool allow_multiple, native_contact_picker_pick_contacts_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include "../contact_picker.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_contact_pick_status_t to_c_contact_pick_status(nativeapi::ContactPickStatus value);
inline nativeapi::ContactPickStatus to_cpp_contact_pick_status(native_contact_pick_status_t value);

inline native_contact_pick_status_t to_c_contact_pick_status(nativeapi::ContactPickStatus value) {
  switch (value) {
    case nativeapi::ContactPickStatus::Ok:
      return NATIVE_CONTACT_PICK_STATUS_OK;
    case nativeapi::ContactPickStatus::Cancelled:
      return NATIVE_CONTACT_PICK_STATUS_CANCELLED;
    case nativeapi::ContactPickStatus::Failed:
      return NATIVE_CONTACT_PICK_STATUS_FAILED;
    case nativeapi::ContactPickStatus::Unsupported:
      return NATIVE_CONTACT_PICK_STATUS_UNSUPPORTED;
    default:
      return NATIVE_CONTACT_PICK_STATUS_OK;
  }
}

inline nativeapi::ContactPickStatus to_cpp_contact_pick_status(native_contact_pick_status_t value) {
  switch (value) {
    case NATIVE_CONTACT_PICK_STATUS_OK:
      return nativeapi::ContactPickStatus::Ok;
    case NATIVE_CONTACT_PICK_STATUS_CANCELLED:
      return nativeapi::ContactPickStatus::Cancelled;
    case NATIVE_CONTACT_PICK_STATUS_FAILED:
      return nativeapi::ContactPickStatus::Failed;
    case NATIVE_CONTACT_PICK_STATUS_UNSUPPORTED:
      return nativeapi::ContactPickStatus::Unsupported;
    default:
      return static_cast<nativeapi::ContactPickStatus>(value);
  }
}

#endif  // __cplusplus
