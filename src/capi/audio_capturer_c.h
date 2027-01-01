// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
typedef uint64_t native_running_application_t;

#include "application_c.h"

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

/// Arguments are borrowed until event_delivery_complete(delivery, ...), which is required exactly once.
typedef void (*native_audio_capturer_set_pcm_callback_t)(native_bytes_view_t arg0, native_event_delivery_t delivery, void* user_data);

typedef struct {
  unsigned long process_id;
  char* application_identifier;
  bool exclude_own_audio;
  int sample_rate;
  int channel_count;
  bool deliver_on_audio_thread;
} native_audio_capture_options_t;

/// Opaque AudioCapturer handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_AUDIO_CAPTURER rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_audio_capturer_t;

/// Never refers to a live AudioCapturer.
#define NATIVE_INVALID_AUDIO_CAPTURER ((native_audio_capturer_t)0)

/// Which concrete AudioCaptureEvent arrived.
typedef enum {
  NATIVE_AUDIO_CAPTURE_EVENT_TYPE_SAMPLES = 0,
  NATIVE_AUDIO_CAPTURE_EVENT_TYPE_STOPPED = 1,
} native_audio_capture_event_type_t;

/// One AudioCaptureEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_audio_capture_event_type_t type;
  union {
    struct {
      char* pcm_base64;
    } samples;
    struct {
      char* message;
    } stopped;
  } data;
} native_audio_capture_event_t;

typedef void (*native_audio_capture_event_callback_t)(const native_audio_capture_event_t* event, void* user_data);
typedef void (*native_audio_capture_event_callback_t_async)(const native_audio_capture_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_audio_capture_options_free(native_audio_capture_options_t* value);

/// Creates a AudioCapturer instance; release it with native_audio_capturer_free().
FFI_PLUGIN_EXPORT
native_audio_capturer_t native_audio_capturer_create(void);

FFI_PLUGIN_EXPORT
bool native_audio_capturer_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_audio_capturer_is_application_capture_supported(void);

FFI_PLUGIN_EXPORT
bool native_audio_capturer_is_own_audio_exclusion_supported(void);

FFI_PLUGIN_EXPORT
native_running_application_list_t native_audio_capturer_get_running_applications(void);

FFI_PLUGIN_EXPORT
bool native_audio_capturer_set_pcm_callback(native_audio_capturer_t audio_capturer, native_audio_capturer_set_pcm_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data);

FFI_PLUGIN_EXPORT
bool native_audio_capturer_clear_pcm_callback(native_audio_capturer_t audio_capturer);

FFI_PLUGIN_EXPORT
bool native_audio_capturer_start(native_audio_capturer_t audio_capturer, unsigned long process_id, bool exclude_own_audio);

FFI_PLUGIN_EXPORT
bool native_audio_capturer_start_with_options(native_audio_capturer_t audio_capturer, native_audio_capture_options_t options);

FFI_PLUGIN_EXPORT
bool native_audio_capturer_pause(native_audio_capturer_t audio_capturer);

FFI_PLUGIN_EXPORT
bool native_audio_capturer_resume(native_audio_capturer_t audio_capturer);

FFI_PLUGIN_EXPORT
bool native_audio_capturer_stop(native_audio_capturer_t audio_capturer);

FFI_PLUGIN_EXPORT
bool native_audio_capturer_is_active(native_audio_capturer_t audio_capturer);

FFI_PLUGIN_EXPORT
bool native_audio_capturer_is_paused(native_audio_capturer_t audio_capturer);

FFI_PLUGIN_EXPORT
int native_audio_capturer_get_sample_rate(native_audio_capturer_t audio_capturer);

FFI_PLUGIN_EXPORT
int native_audio_capturer_get_channel_count(native_audio_capturer_t audio_capturer);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_audio_capturer_free(native_audio_capturer_t audio_capturer);

/// Registers @p callback for every AudioCaptureEvent this AudioCapturer emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_audio_capturer_add_listener(native_audio_capturer_t audio_capturer, native_audio_capture_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_audio_capturer_add_listener_async(native_audio_capturer_t audio_capturer, native_audio_capture_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_audio_capturer_remove_listener(native_audio_capturer_t audio_capturer, native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class AudioCaptureEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_audio_capture_event(const nativeapi::AudioCaptureEvent& event, native_audio_capture_event_t* out);
/// Releases everything to_c_audio_capture_event() allocated.
void free_c_audio_capture_event(native_audio_capture_event_t* value);

#endif

#ifdef __cplusplus
#include "../audio_capturer.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_audio_capture_options_t to_c_audio_capture_options(const nativeapi::AudioCaptureOptions& value);
inline nativeapi::AudioCaptureOptions to_cpp_audio_capture_options(const native_audio_capture_options_t& value);

inline native_audio_capture_options_t to_c_audio_capture_options(const nativeapi::AudioCaptureOptions& value) {
  native_audio_capture_options_t result = {};
  result.process_id = value.process_id;
  result.application_identifier = to_c_str(value.application_identifier);
  result.exclude_own_audio = value.exclude_own_audio;
  result.sample_rate = value.sample_rate;
  result.channel_count = value.channel_count;
  result.deliver_on_audio_thread = value.deliver_on_audio_thread;
  return result;
}

inline bool try_to_cpp_audio_capture_options(const native_audio_capture_options_t& value, nativeapi::AudioCaptureOptions& result) {
  result = {};
  result.process_id = value.process_id;
  result.application_identifier = value.application_identifier ? value.application_identifier : "";
  result.exclude_own_audio = value.exclude_own_audio;
  result.sample_rate = value.sample_rate;
  result.channel_count = value.channel_count;
  result.deliver_on_audio_thread = value.deliver_on_audio_thread;
  return true;
}

inline nativeapi::AudioCaptureOptions to_cpp_audio_capture_options(const native_audio_capture_options_t& value) {
  nativeapi::AudioCaptureOptions result = {};
  (void)try_to_cpp_audio_capture_options(value, result);
  return result;
}

#endif  // __cplusplus
