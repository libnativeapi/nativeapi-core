// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stddef.h>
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
  NATIVE_NFC_TNF_TYPE_EMPTY = 0,
  NATIVE_NFC_TNF_TYPE_WELL_KNOWN = 1,
  NATIVE_NFC_TNF_TYPE_MIME_MEDIA = 2,
  NATIVE_NFC_TNF_TYPE_ABSOLUTE_URI = 3,
  NATIVE_NFC_TNF_TYPE_EXTERNAL = 4,
  NATIVE_NFC_TNF_TYPE_UNKNOWN = 5,
  NATIVE_NFC_TNF_TYPE_UNCHANGED = 6,
} native_nfc_tnf_type_t;

typedef enum {
  NATIVE_NFC_SESSION_STOP_REASON_USER_CANCELLED = 0,
  NATIVE_NFC_SESSION_STOP_REASON_COMPLETED = 1,
  NATIVE_NFC_SESSION_STOP_REASON_TIMEOUT = 2,
  NATIVE_NFC_SESSION_STOP_REASON_SYSTEM_ERROR = 3,
  NATIVE_NFC_SESSION_STOP_REASON_UNSUPPORTED = 4,
} native_nfc_session_stop_reason_t;

typedef void (*native_nfc_tag_write_ndef_callback_t)(bool arg0, void* user_data);

typedef struct {
  native_nfc_tnf_type_t tnf;
  char* type_base64;
  char* id_base64;
  char* payload_base64;
  char* decoded_text_or_uri;
} native_nfc_ndef_record_t;

/// Opaque NfcTag handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_NFC_TAG rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_nfc_tag_t;

/// Never refers to a live NfcTag.
#define NATIVE_INVALID_NFC_TAG ((native_nfc_tag_t)0)

/// Which concrete NfcEvent arrived.
typedef enum {
  NATIVE_NFC_EVENT_TYPE_TAG_DISCOVERED = 0,
  NATIVE_NFC_EVENT_TYPE_SESSION_STOPPED = 1,
} native_nfc_event_type_t;

/// One NfcEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_nfc_event_type_t type;
  union {
    struct {
      native_nfc_tag_t tag;
    } tag_discovered;
    struct {
      native_nfc_session_stop_reason_t reason;
      char* message;
    } session_stopped;
  } data;
} native_nfc_event_t;

typedef void (*native_nfc_event_callback_t)(const native_nfc_event_t* event, void* user_data);
typedef void (*native_nfc_event_callback_t_async)(const native_nfc_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_nfc_ndef_record_free(native_nfc_ndef_record_t* value);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_nfc_tag_get_identifier_hex(native_nfc_tag_t nfc_tag);

FFI_PLUGIN_EXPORT
bool native_nfc_tag_is_writable(native_nfc_tag_t nfc_tag);

FFI_PLUGIN_EXPORT
int native_nfc_tag_get_max_capacity_bytes(native_nfc_tag_t nfc_tag);

FFI_PLUGIN_EXPORT
unsigned long native_nfc_tag_get_record_count(native_nfc_tag_t nfc_tag);

FFI_PLUGIN_EXPORT
native_nfc_ndef_record_t native_nfc_tag_get_record_at(native_nfc_tag_t nfc_tag, unsigned long index);

FFI_PLUGIN_EXPORT
void native_nfc_tag_write_ndef(native_nfc_tag_t nfc_tag, const native_nfc_ndef_record_t* records, size_t records_count, native_nfc_tag_write_ndef_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_nfc_tag_free(native_nfc_tag_t nfc_tag);

FFI_PLUGIN_EXPORT
bool native_nfc_manager_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_nfc_manager_is_ndef_write_supported(void);

FFI_PLUGIN_EXPORT
bool native_nfc_manager_is_enabled(void);

FFI_PLUGIN_EXPORT
bool native_nfc_manager_start_tag_session(const char* alert_message, bool invalidate_after_first_read);

FFI_PLUGIN_EXPORT
void native_nfc_manager_set_session_alert_message(const char* alert_message);

FFI_PLUGIN_EXPORT
void native_nfc_manager_stop_tag_session(void);

FFI_PLUGIN_EXPORT
bool native_nfc_manager_is_session_active(void);

/// Registers @p callback for every NfcEvent this NfcManager emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_nfc_manager_add_listener(native_nfc_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_nfc_manager_add_listener_async(native_nfc_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_nfc_manager_remove_listener(native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class NfcEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_nfc_event(const nativeapi::NfcEvent& event, native_nfc_event_t* out);
/// Releases everything to_c_nfc_event() allocated.
void free_c_nfc_event(native_nfc_event_t* value);

#endif

#ifdef __cplusplus
#include "../nfc.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_nfc_tnf_type_t to_c_nfc_tnf_type(nativeapi::NfcTnfType value);
inline nativeapi::NfcTnfType to_cpp_nfc_tnf_type(native_nfc_tnf_type_t value);
inline native_nfc_session_stop_reason_t to_c_nfc_session_stop_reason(nativeapi::NfcSessionStopReason value);
inline nativeapi::NfcSessionStopReason to_cpp_nfc_session_stop_reason(native_nfc_session_stop_reason_t value);
inline native_nfc_ndef_record_t to_c_nfc_ndef_record(const nativeapi::NfcNdefRecord& value);
inline nativeapi::NfcNdefRecord to_cpp_nfc_ndef_record(const native_nfc_ndef_record_t& value);

inline native_nfc_tnf_type_t to_c_nfc_tnf_type(nativeapi::NfcTnfType value) {
  switch (value) {
    case nativeapi::NfcTnfType::Empty:
      return NATIVE_NFC_TNF_TYPE_EMPTY;
    case nativeapi::NfcTnfType::WellKnown:
      return NATIVE_NFC_TNF_TYPE_WELL_KNOWN;
    case nativeapi::NfcTnfType::MimeMedia:
      return NATIVE_NFC_TNF_TYPE_MIME_MEDIA;
    case nativeapi::NfcTnfType::AbsoluteUri:
      return NATIVE_NFC_TNF_TYPE_ABSOLUTE_URI;
    case nativeapi::NfcTnfType::External:
      return NATIVE_NFC_TNF_TYPE_EXTERNAL;
    case nativeapi::NfcTnfType::Unknown:
      return NATIVE_NFC_TNF_TYPE_UNKNOWN;
    case nativeapi::NfcTnfType::Unchanged:
      return NATIVE_NFC_TNF_TYPE_UNCHANGED;
    default:
      return NATIVE_NFC_TNF_TYPE_EMPTY;
  }
}

inline nativeapi::NfcTnfType to_cpp_nfc_tnf_type(native_nfc_tnf_type_t value) {
  switch (value) {
    case NATIVE_NFC_TNF_TYPE_EMPTY:
      return nativeapi::NfcTnfType::Empty;
    case NATIVE_NFC_TNF_TYPE_WELL_KNOWN:
      return nativeapi::NfcTnfType::WellKnown;
    case NATIVE_NFC_TNF_TYPE_MIME_MEDIA:
      return nativeapi::NfcTnfType::MimeMedia;
    case NATIVE_NFC_TNF_TYPE_ABSOLUTE_URI:
      return nativeapi::NfcTnfType::AbsoluteUri;
    case NATIVE_NFC_TNF_TYPE_EXTERNAL:
      return nativeapi::NfcTnfType::External;
    case NATIVE_NFC_TNF_TYPE_UNKNOWN:
      return nativeapi::NfcTnfType::Unknown;
    case NATIVE_NFC_TNF_TYPE_UNCHANGED:
      return nativeapi::NfcTnfType::Unchanged;
    default:
      return static_cast<nativeapi::NfcTnfType>(value);
  }
}

inline native_nfc_session_stop_reason_t to_c_nfc_session_stop_reason(nativeapi::NfcSessionStopReason value) {
  switch (value) {
    case nativeapi::NfcSessionStopReason::UserCancelled:
      return NATIVE_NFC_SESSION_STOP_REASON_USER_CANCELLED;
    case nativeapi::NfcSessionStopReason::Completed:
      return NATIVE_NFC_SESSION_STOP_REASON_COMPLETED;
    case nativeapi::NfcSessionStopReason::Timeout:
      return NATIVE_NFC_SESSION_STOP_REASON_TIMEOUT;
    case nativeapi::NfcSessionStopReason::SystemError:
      return NATIVE_NFC_SESSION_STOP_REASON_SYSTEM_ERROR;
    case nativeapi::NfcSessionStopReason::Unsupported:
      return NATIVE_NFC_SESSION_STOP_REASON_UNSUPPORTED;
    default:
      return NATIVE_NFC_SESSION_STOP_REASON_USER_CANCELLED;
  }
}

inline nativeapi::NfcSessionStopReason to_cpp_nfc_session_stop_reason(native_nfc_session_stop_reason_t value) {
  switch (value) {
    case NATIVE_NFC_SESSION_STOP_REASON_USER_CANCELLED:
      return nativeapi::NfcSessionStopReason::UserCancelled;
    case NATIVE_NFC_SESSION_STOP_REASON_COMPLETED:
      return nativeapi::NfcSessionStopReason::Completed;
    case NATIVE_NFC_SESSION_STOP_REASON_TIMEOUT:
      return nativeapi::NfcSessionStopReason::Timeout;
    case NATIVE_NFC_SESSION_STOP_REASON_SYSTEM_ERROR:
      return nativeapi::NfcSessionStopReason::SystemError;
    case NATIVE_NFC_SESSION_STOP_REASON_UNSUPPORTED:
      return nativeapi::NfcSessionStopReason::Unsupported;
    default:
      return static_cast<nativeapi::NfcSessionStopReason>(value);
  }
}

inline native_nfc_ndef_record_t to_c_nfc_ndef_record(const nativeapi::NfcNdefRecord& value) {
  native_nfc_ndef_record_t result = {};
  result.tnf = to_c_nfc_tnf_type(value.tnf);
  result.type_base64 = to_c_str(value.type_base64);
  result.id_base64 = to_c_str(value.id_base64);
  result.payload_base64 = to_c_str(value.payload_base64);
  result.decoded_text_or_uri = to_c_str(value.decoded_text_or_uri);
  return result;
}

inline bool try_to_cpp_nfc_ndef_record(const native_nfc_ndef_record_t& value, nativeapi::NfcNdefRecord& result) {
  result = {};
  result.tnf = to_cpp_nfc_tnf_type(value.tnf);
  result.type_base64 = value.type_base64 ? value.type_base64 : "";
  result.id_base64 = value.id_base64 ? value.id_base64 : "";
  result.payload_base64 = value.payload_base64 ? value.payload_base64 : "";
  result.decoded_text_or_uri = value.decoded_text_or_uri ? value.decoded_text_or_uri : "";
  return true;
}

inline nativeapi::NfcNdefRecord to_cpp_nfc_ndef_record(const native_nfc_ndef_record_t& value) {
  nativeapi::NfcNdefRecord result = {};
  (void)try_to_cpp_nfc_ndef_record(value, result);
  return result;
}

#endif  // __cplusplus
