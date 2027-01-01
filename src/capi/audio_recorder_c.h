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
  NATIVE_AUDIO_RECORD_FORMAT_AAC_M4A = 0,
  NATIVE_AUDIO_RECORD_FORMAT_WAV_PCM16 = 1,
  NATIVE_AUDIO_RECORD_FORMAT_OPUS_OGG = 2,
} native_audio_record_format_t;

typedef enum {
  NATIVE_AUDIO_RECORDER_STATE_IDLE = 0,
  NATIVE_AUDIO_RECORDER_STATE_RECORDING = 1,
  NATIVE_AUDIO_RECORDER_STATE_PAUSED = 2,
  NATIVE_AUDIO_RECORDER_STATE_STOPPING = 3,
  NATIVE_AUDIO_RECORDER_STATE_ERROR = 4,
} native_audio_recorder_state_t;

typedef struct {
  char* output_path;
  native_audio_record_format_t format;
  int sample_rate;
  int channels;
  int bit_rate;
  int meter_interval_ms;
} native_audio_file_record_options_t;

typedef struct {
  int sample_rate;
  int channels;
  int frame_duration_ms;
  int meter_interval_ms;
} native_audio_stream_record_options_t;

/// Opaque AudioRecorder handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_AUDIO_RECORDER rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_audio_recorder_t;

/// Never refers to a live AudioRecorder.
#define NATIVE_INVALID_AUDIO_RECORDER ((native_audio_recorder_t)0)

/// Which concrete AudioRecorderEvent arrived.
typedef enum {
  NATIVE_AUDIO_RECORDER_EVENT_TYPE_STARTED = 0,
  NATIVE_AUDIO_RECORDER_EVENT_TYPE_SAMPLES = 1,
  NATIVE_AUDIO_RECORDER_EVENT_TYPE_METER = 2,
  NATIVE_AUDIO_RECORDER_EVENT_TYPE_COMPLETED = 3,
  NATIVE_AUDIO_RECORDER_EVENT_TYPE_CANCELLED = 4,
  NATIVE_AUDIO_RECORDER_EVENT_TYPE_FAILED = 5,
} native_audio_recorder_event_type_t;

/// One AudioRecorderEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_audio_recorder_event_type_t type;
  union {
    struct {
      char* pcm_base64;
      int sample_rate;
      int channels;
      int frame_count;
    } samples;
    struct {
      double peak_decibels;
      double rms_decibels;
    } meter;
    struct {
      char* file_path;
      double duration;
    } completed;
    struct {
      char* message;
    } failed;
  } data;
} native_audio_recorder_event_t;

typedef void (*native_audio_recorder_event_callback_t)(const native_audio_recorder_event_t* event, void* user_data);
typedef void (*native_audio_recorder_event_callback_t_async)(const native_audio_recorder_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_audio_file_record_options_free(native_audio_file_record_options_t* value);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_audio_stream_record_options_free(native_audio_stream_record_options_t* value);

/// Creates a AudioRecorder instance; release it with native_audio_recorder_free().
FFI_PLUGIN_EXPORT
native_audio_recorder_t native_audio_recorder_create(void);

FFI_PLUGIN_EXPORT
bool native_audio_recorder_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_audio_recorder_is_format_supported(native_audio_record_format_t format);

FFI_PLUGIN_EXPORT
bool native_audio_recorder_start_to_file(native_audio_recorder_t audio_recorder, native_audio_file_record_options_t options);

FFI_PLUGIN_EXPORT
bool native_audio_recorder_start_stream(native_audio_recorder_t audio_recorder, native_audio_stream_record_options_t options);

FFI_PLUGIN_EXPORT
bool native_audio_recorder_pause(native_audio_recorder_t audio_recorder);

FFI_PLUGIN_EXPORT
bool native_audio_recorder_resume(native_audio_recorder_t audio_recorder);

FFI_PLUGIN_EXPORT
bool native_audio_recorder_stop(native_audio_recorder_t audio_recorder);

FFI_PLUGIN_EXPORT
bool native_audio_recorder_cancel(native_audio_recorder_t audio_recorder);

FFI_PLUGIN_EXPORT
native_audio_recorder_state_t native_audio_recorder_get_state(native_audio_recorder_t audio_recorder);

FFI_PLUGIN_EXPORT
bool native_audio_recorder_is_active(native_audio_recorder_t audio_recorder);

FFI_PLUGIN_EXPORT
double native_audio_recorder_get_duration(native_audio_recorder_t audio_recorder);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_audio_recorder_free(native_audio_recorder_t audio_recorder);

/// Registers @p callback for every AudioRecorderEvent this AudioRecorder emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_audio_recorder_add_listener(native_audio_recorder_t audio_recorder, native_audio_recorder_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_audio_recorder_add_listener_async(native_audio_recorder_t audio_recorder, native_audio_recorder_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_audio_recorder_remove_listener(native_audio_recorder_t audio_recorder, native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class AudioRecorderEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_audio_recorder_event(const nativeapi::AudioRecorderEvent& event, native_audio_recorder_event_t* out);
/// Releases everything to_c_audio_recorder_event() allocated.
void free_c_audio_recorder_event(native_audio_recorder_event_t* value);

#endif

#ifdef __cplusplus
#include "../audio_recorder.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_audio_record_format_t to_c_audio_record_format(nativeapi::AudioRecordFormat value);
inline nativeapi::AudioRecordFormat to_cpp_audio_record_format(native_audio_record_format_t value);
inline native_audio_recorder_state_t to_c_audio_recorder_state(nativeapi::AudioRecorderState value);
inline nativeapi::AudioRecorderState to_cpp_audio_recorder_state(native_audio_recorder_state_t value);
inline native_audio_file_record_options_t to_c_audio_file_record_options(const nativeapi::AudioFileRecordOptions& value);
inline nativeapi::AudioFileRecordOptions to_cpp_audio_file_record_options(const native_audio_file_record_options_t& value);
inline native_audio_stream_record_options_t to_c_audio_stream_record_options(const nativeapi::AudioStreamRecordOptions& value);
inline nativeapi::AudioStreamRecordOptions to_cpp_audio_stream_record_options(const native_audio_stream_record_options_t& value);

inline native_audio_record_format_t to_c_audio_record_format(nativeapi::AudioRecordFormat value) {
  switch (value) {
    case nativeapi::AudioRecordFormat::AacM4a:
      return NATIVE_AUDIO_RECORD_FORMAT_AAC_M4A;
    case nativeapi::AudioRecordFormat::WavPcm16:
      return NATIVE_AUDIO_RECORD_FORMAT_WAV_PCM16;
    case nativeapi::AudioRecordFormat::OpusOgg:
      return NATIVE_AUDIO_RECORD_FORMAT_OPUS_OGG;
    default:
      return NATIVE_AUDIO_RECORD_FORMAT_AAC_M4A;
  }
}

inline nativeapi::AudioRecordFormat to_cpp_audio_record_format(native_audio_record_format_t value) {
  switch (value) {
    case NATIVE_AUDIO_RECORD_FORMAT_AAC_M4A:
      return nativeapi::AudioRecordFormat::AacM4a;
    case NATIVE_AUDIO_RECORD_FORMAT_WAV_PCM16:
      return nativeapi::AudioRecordFormat::WavPcm16;
    case NATIVE_AUDIO_RECORD_FORMAT_OPUS_OGG:
      return nativeapi::AudioRecordFormat::OpusOgg;
    default:
      return static_cast<nativeapi::AudioRecordFormat>(value);
  }
}

inline native_audio_recorder_state_t to_c_audio_recorder_state(nativeapi::AudioRecorderState value) {
  switch (value) {
    case nativeapi::AudioRecorderState::Idle:
      return NATIVE_AUDIO_RECORDER_STATE_IDLE;
    case nativeapi::AudioRecorderState::Recording:
      return NATIVE_AUDIO_RECORDER_STATE_RECORDING;
    case nativeapi::AudioRecorderState::Paused:
      return NATIVE_AUDIO_RECORDER_STATE_PAUSED;
    case nativeapi::AudioRecorderState::Stopping:
      return NATIVE_AUDIO_RECORDER_STATE_STOPPING;
    case nativeapi::AudioRecorderState::Error:
      return NATIVE_AUDIO_RECORDER_STATE_ERROR;
    default:
      return NATIVE_AUDIO_RECORDER_STATE_IDLE;
  }
}

inline nativeapi::AudioRecorderState to_cpp_audio_recorder_state(native_audio_recorder_state_t value) {
  switch (value) {
    case NATIVE_AUDIO_RECORDER_STATE_IDLE:
      return nativeapi::AudioRecorderState::Idle;
    case NATIVE_AUDIO_RECORDER_STATE_RECORDING:
      return nativeapi::AudioRecorderState::Recording;
    case NATIVE_AUDIO_RECORDER_STATE_PAUSED:
      return nativeapi::AudioRecorderState::Paused;
    case NATIVE_AUDIO_RECORDER_STATE_STOPPING:
      return nativeapi::AudioRecorderState::Stopping;
    case NATIVE_AUDIO_RECORDER_STATE_ERROR:
      return nativeapi::AudioRecorderState::Error;
    default:
      return static_cast<nativeapi::AudioRecorderState>(value);
  }
}

inline native_audio_file_record_options_t to_c_audio_file_record_options(const nativeapi::AudioFileRecordOptions& value) {
  native_audio_file_record_options_t result = {};
  result.output_path = to_c_str(value.output_path);
  result.format = to_c_audio_record_format(value.format);
  result.sample_rate = value.sample_rate;
  result.channels = value.channels;
  result.bit_rate = value.bit_rate;
  result.meter_interval_ms = value.meter_interval_ms;
  return result;
}

inline bool try_to_cpp_audio_file_record_options(const native_audio_file_record_options_t& value, nativeapi::AudioFileRecordOptions& result) {
  result = {};
  result.output_path = value.output_path ? value.output_path : "";
  result.format = to_cpp_audio_record_format(value.format);
  result.sample_rate = value.sample_rate;
  result.channels = value.channels;
  result.bit_rate = value.bit_rate;
  result.meter_interval_ms = value.meter_interval_ms;
  return true;
}

inline nativeapi::AudioFileRecordOptions to_cpp_audio_file_record_options(const native_audio_file_record_options_t& value) {
  nativeapi::AudioFileRecordOptions result = {};
  (void)try_to_cpp_audio_file_record_options(value, result);
  return result;
}

inline native_audio_stream_record_options_t to_c_audio_stream_record_options(const nativeapi::AudioStreamRecordOptions& value) {
  native_audio_stream_record_options_t result = {};
  result.sample_rate = value.sample_rate;
  result.channels = value.channels;
  result.frame_duration_ms = value.frame_duration_ms;
  result.meter_interval_ms = value.meter_interval_ms;
  return result;
}

inline bool try_to_cpp_audio_stream_record_options(const native_audio_stream_record_options_t& value, nativeapi::AudioStreamRecordOptions& result) {
  result = {};
  result.sample_rate = value.sample_rate;
  result.channels = value.channels;
  result.frame_duration_ms = value.frame_duration_ms;
  result.meter_interval_ms = value.meter_interval_ms;
  return true;
}

inline nativeapi::AudioStreamRecordOptions to_cpp_audio_stream_record_options(const native_audio_stream_record_options_t& value) {
  nativeapi::AudioStreamRecordOptions result = {};
  (void)try_to_cpp_audio_stream_record_options(value, result);
  return result;
}

#endif  // __cplusplus
