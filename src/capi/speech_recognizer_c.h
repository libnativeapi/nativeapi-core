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

typedef enum {
  NATIVE_SPEECH_AUTHORIZATION_STATUS_NOT_DETERMINED = 0,
  NATIVE_SPEECH_AUTHORIZATION_STATUS_AUTHORIZED = 1,
  NATIVE_SPEECH_AUTHORIZATION_STATUS_DENIED = 2,
  NATIVE_SPEECH_AUTHORIZATION_STATUS_UNAVAILABLE = 3,
} native_speech_authorization_status_t;

typedef enum {
  NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_NONE = 0,
  NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_MICROPHONE_PERMISSION_DENIED = 1,
  NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_SPEECH_PERMISSION_DENIED = 2,
  NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_UNSUPPORTED_PLATFORM = 3,
  NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_LANGUAGE_UNSUPPORTED = 4,
  NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_RECOGNIZER_UNAVAILABLE = 5,
  NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_AUDIO_INPUT_UNAVAILABLE = 6,
  NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_START_FAILED = 7,
  NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_INTERRUPTED = 8,
  NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_RECOGNITION_FAILED = 9,
} native_speech_recognizer_error_code_t;

typedef struct native_speech_authorization_result_t native_speech_authorization_result_t;
/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_speech_recognizer_request_authorization_callback_t)(const native_speech_authorization_result_t* arg0, native_event_delivery_t delivery, void* user_data);

struct native_speech_authorization_result_t {
  native_speech_authorization_status_t status;
};

typedef struct {
  char* language;
  bool report_partial_results;
  bool enable_audio_level;
} native_speech_recognition_options_t;

/// Opaque SpeechRecognizer handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_SPEECH_RECOGNIZER rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_speech_recognizer_t;

/// Never refers to a live SpeechRecognizer.
#define NATIVE_INVALID_SPEECH_RECOGNIZER ((native_speech_recognizer_t)0)

/// Which concrete SpeechRecognizerEvent arrived.
typedef enum {
  NATIVE_SPEECH_RECOGNIZER_EVENT_TYPE_SPEECH_RECOGNITION_PARTIAL = 0,
  NATIVE_SPEECH_RECOGNIZER_EVENT_TYPE_SPEECH_RECOGNITION_FINAL = 1,
  NATIVE_SPEECH_RECOGNIZER_EVENT_TYPE_SPEECH_RECOGNITION_AUDIO_LEVEL = 2,
  NATIVE_SPEECH_RECOGNIZER_EVENT_TYPE_SPEECH_RECOGNITION_INTERRUPTED = 3,
  NATIVE_SPEECH_RECOGNIZER_EVENT_TYPE_SPEECH_RECOGNITION_FAILED = 4,
} native_speech_recognizer_event_type_t;

/// One SpeechRecognizerEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_speech_recognizer_event_type_t type;
  union {
    struct {
      char* transcript;
    } speech_recognition_partial;
    struct {
      char* transcript;
    } speech_recognition_final;
    struct {
      double level;
    } speech_recognition_audio_level;
    struct {
      char* partial_transcript;
    } speech_recognition_interrupted;
    struct {
      native_speech_recognizer_error_code_t error_code;
      char* error_message;
      char* partial_transcript;
    } speech_recognition_failed;
  } data;
} native_speech_recognizer_event_t;

typedef void (*native_speech_recognizer_event_callback_t)(const native_speech_recognizer_event_t* event, void* user_data);
typedef void (*native_speech_recognizer_event_callback_t_async)(const native_speech_recognizer_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_speech_authorization_result_free(native_speech_authorization_result_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_speech_recognition_options_free(native_speech_recognition_options_t* value);

/// Creates a SpeechRecognizer instance; release it with native_speech_recognizer_free().
FFI_PLUGIN_EXPORT
native_speech_recognizer_t native_speech_recognizer_create(void);

FFI_PLUGIN_EXPORT
bool native_speech_recognizer_is_supported(void);

FFI_PLUGIN_EXPORT
native_speech_authorization_status_t native_speech_recognizer_get_authorization_status(native_speech_recognizer_t speech_recognizer);

FFI_PLUGIN_EXPORT
void native_speech_recognizer_request_authorization(native_speech_recognizer_t speech_recognizer, native_speech_recognizer_request_authorization_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
bool native_speech_recognizer_start(native_speech_recognizer_t speech_recognizer, native_speech_recognition_options_t options);

FFI_PLUGIN_EXPORT
void native_speech_recognizer_stop(native_speech_recognizer_t speech_recognizer);

FFI_PLUGIN_EXPORT
void native_speech_recognizer_cancel(native_speech_recognizer_t speech_recognizer);

FFI_PLUGIN_EXPORT
bool native_speech_recognizer_is_listening(native_speech_recognizer_t speech_recognizer);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_speech_recognizer_get_transcript(native_speech_recognizer_t speech_recognizer);

FFI_PLUGIN_EXPORT
double native_speech_recognizer_get_audio_level(native_speech_recognizer_t speech_recognizer);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_speech_recognizer_free(native_speech_recognizer_t speech_recognizer);

/// Registers @p callback for every SpeechRecognizerEvent this SpeechRecognizer emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_speech_recognizer_add_listener(native_speech_recognizer_t speech_recognizer, native_speech_recognizer_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_speech_recognizer_add_listener_async(native_speech_recognizer_t speech_recognizer, native_speech_recognizer_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_speech_recognizer_remove_listener(native_speech_recognizer_t speech_recognizer, native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class SpeechRecognizerEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_speech_recognizer_event(const nativeapi::SpeechRecognizerEvent& event, native_speech_recognizer_event_t* out);
/// Releases everything to_c_speech_recognizer_event() allocated.
void free_c_speech_recognizer_event(native_speech_recognizer_event_t* value);

#endif

#ifdef __cplusplus
#include "../speech_recognizer.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_speech_authorization_status_t to_c_speech_authorization_status(nativeapi::SpeechAuthorizationStatus value);
inline nativeapi::SpeechAuthorizationStatus to_cpp_speech_authorization_status(native_speech_authorization_status_t value);
inline native_speech_recognizer_error_code_t to_c_speech_recognizer_error_code(nativeapi::SpeechRecognizerErrorCode value);
inline nativeapi::SpeechRecognizerErrorCode to_cpp_speech_recognizer_error_code(native_speech_recognizer_error_code_t value);
inline native_speech_authorization_result_t to_c_speech_authorization_result(const nativeapi::SpeechAuthorizationResult& value);
inline nativeapi::SpeechAuthorizationResult to_cpp_speech_authorization_result(const native_speech_authorization_result_t& value);
inline native_speech_recognition_options_t to_c_speech_recognition_options(const nativeapi::SpeechRecognitionOptions& value);
inline nativeapi::SpeechRecognitionOptions to_cpp_speech_recognition_options(const native_speech_recognition_options_t& value);

inline native_speech_authorization_status_t to_c_speech_authorization_status(nativeapi::SpeechAuthorizationStatus value) {
  switch (value) {
    case nativeapi::SpeechAuthorizationStatus::NotDetermined:
      return NATIVE_SPEECH_AUTHORIZATION_STATUS_NOT_DETERMINED;
    case nativeapi::SpeechAuthorizationStatus::Authorized:
      return NATIVE_SPEECH_AUTHORIZATION_STATUS_AUTHORIZED;
    case nativeapi::SpeechAuthorizationStatus::Denied:
      return NATIVE_SPEECH_AUTHORIZATION_STATUS_DENIED;
    case nativeapi::SpeechAuthorizationStatus::Unavailable:
      return NATIVE_SPEECH_AUTHORIZATION_STATUS_UNAVAILABLE;
    default:
      return NATIVE_SPEECH_AUTHORIZATION_STATUS_NOT_DETERMINED;
  }
}

inline nativeapi::SpeechAuthorizationStatus to_cpp_speech_authorization_status(native_speech_authorization_status_t value) {
  switch (value) {
    case NATIVE_SPEECH_AUTHORIZATION_STATUS_NOT_DETERMINED:
      return nativeapi::SpeechAuthorizationStatus::NotDetermined;
    case NATIVE_SPEECH_AUTHORIZATION_STATUS_AUTHORIZED:
      return nativeapi::SpeechAuthorizationStatus::Authorized;
    case NATIVE_SPEECH_AUTHORIZATION_STATUS_DENIED:
      return nativeapi::SpeechAuthorizationStatus::Denied;
    case NATIVE_SPEECH_AUTHORIZATION_STATUS_UNAVAILABLE:
      return nativeapi::SpeechAuthorizationStatus::Unavailable;
    default:
      return static_cast<nativeapi::SpeechAuthorizationStatus>(value);
  }
}

inline native_speech_recognizer_error_code_t to_c_speech_recognizer_error_code(nativeapi::SpeechRecognizerErrorCode value) {
  switch (value) {
    case nativeapi::SpeechRecognizerErrorCode::None:
      return NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_NONE;
    case nativeapi::SpeechRecognizerErrorCode::MicrophonePermissionDenied:
      return NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_MICROPHONE_PERMISSION_DENIED;
    case nativeapi::SpeechRecognizerErrorCode::SpeechPermissionDenied:
      return NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_SPEECH_PERMISSION_DENIED;
    case nativeapi::SpeechRecognizerErrorCode::UnsupportedPlatform:
      return NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_UNSUPPORTED_PLATFORM;
    case nativeapi::SpeechRecognizerErrorCode::LanguageUnsupported:
      return NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_LANGUAGE_UNSUPPORTED;
    case nativeapi::SpeechRecognizerErrorCode::RecognizerUnavailable:
      return NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_RECOGNIZER_UNAVAILABLE;
    case nativeapi::SpeechRecognizerErrorCode::AudioInputUnavailable:
      return NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_AUDIO_INPUT_UNAVAILABLE;
    case nativeapi::SpeechRecognizerErrorCode::StartFailed:
      return NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_START_FAILED;
    case nativeapi::SpeechRecognizerErrorCode::Interrupted:
      return NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_INTERRUPTED;
    case nativeapi::SpeechRecognizerErrorCode::RecognitionFailed:
      return NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_RECOGNITION_FAILED;
    default:
      return NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_NONE;
  }
}

inline nativeapi::SpeechRecognizerErrorCode to_cpp_speech_recognizer_error_code(native_speech_recognizer_error_code_t value) {
  switch (value) {
    case NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_NONE:
      return nativeapi::SpeechRecognizerErrorCode::None;
    case NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_MICROPHONE_PERMISSION_DENIED:
      return nativeapi::SpeechRecognizerErrorCode::MicrophonePermissionDenied;
    case NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_SPEECH_PERMISSION_DENIED:
      return nativeapi::SpeechRecognizerErrorCode::SpeechPermissionDenied;
    case NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_UNSUPPORTED_PLATFORM:
      return nativeapi::SpeechRecognizerErrorCode::UnsupportedPlatform;
    case NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_LANGUAGE_UNSUPPORTED:
      return nativeapi::SpeechRecognizerErrorCode::LanguageUnsupported;
    case NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_RECOGNIZER_UNAVAILABLE:
      return nativeapi::SpeechRecognizerErrorCode::RecognizerUnavailable;
    case NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_AUDIO_INPUT_UNAVAILABLE:
      return nativeapi::SpeechRecognizerErrorCode::AudioInputUnavailable;
    case NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_START_FAILED:
      return nativeapi::SpeechRecognizerErrorCode::StartFailed;
    case NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_INTERRUPTED:
      return nativeapi::SpeechRecognizerErrorCode::Interrupted;
    case NATIVE_SPEECH_RECOGNIZER_ERROR_CODE_RECOGNITION_FAILED:
      return nativeapi::SpeechRecognizerErrorCode::RecognitionFailed;
    default:
      return static_cast<nativeapi::SpeechRecognizerErrorCode>(value);
  }
}

inline native_speech_authorization_result_t to_c_speech_authorization_result(const nativeapi::SpeechAuthorizationResult& value) {
  native_speech_authorization_result_t result = {};
  result.status = to_c_speech_authorization_status(value.status);
  return result;
}

inline bool try_to_cpp_speech_authorization_result(const native_speech_authorization_result_t& value, nativeapi::SpeechAuthorizationResult& result) {
  result = {};
  result.status = to_cpp_speech_authorization_status(value.status);
  return true;
}

inline nativeapi::SpeechAuthorizationResult to_cpp_speech_authorization_result(const native_speech_authorization_result_t& value) {
  nativeapi::SpeechAuthorizationResult result = {};
  (void)try_to_cpp_speech_authorization_result(value, result);
  return result;
}

inline native_speech_recognition_options_t to_c_speech_recognition_options(const nativeapi::SpeechRecognitionOptions& value) {
  native_speech_recognition_options_t result = {};
  result.language = to_c_str(value.language);
  result.report_partial_results = value.report_partial_results;
  result.enable_audio_level = value.enable_audio_level;
  return result;
}

inline bool try_to_cpp_speech_recognition_options(const native_speech_recognition_options_t& value, nativeapi::SpeechRecognitionOptions& result) {
  result = {};
  result.language = value.language ? value.language : "";
  result.report_partial_results = value.report_partial_results;
  result.enable_audio_level = value.enable_audio_level;
  return true;
}

inline nativeapi::SpeechRecognitionOptions to_cpp_speech_recognition_options(const native_speech_recognition_options_t& value) {
  nativeapi::SpeechRecognitionOptions result = {};
  (void)try_to_cpp_speech_recognition_options(value, result);
  return result;
}

#endif  // __cplusplus
