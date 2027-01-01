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
  NATIVE_SPEECH_SYNTHESIZER_STATE_IDLE = 0,
  NATIVE_SPEECH_SYNTHESIZER_STATE_SPEAKING = 1,
  NATIVE_SPEECH_SYNTHESIZER_STATE_PAUSED = 2,
} native_speech_synthesizer_state_t;

typedef struct {
  char* language;
  char* voice_id;
  double rate;
  double pitch;
  double volume;
} native_speech_synthesis_options_t;

/// Opaque SpeechVoice handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_SPEECH_VOICE rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_speech_voice_t;

/// Never refers to a live SpeechVoice.
#define NATIVE_INVALID_SPEECH_VOICE ((native_speech_voice_t)0)

/// Owning list of SpeechVoice handles.
typedef struct {
  native_speech_voice_t* speech_voices;
  long count;
} native_speech_voice_list_t;

/// Opaque SpeechSynthesizer handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_SPEECH_SYNTHESIZER rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_speech_synthesizer_t;

/// Never refers to a live SpeechSynthesizer.
#define NATIVE_INVALID_SPEECH_SYNTHESIZER ((native_speech_synthesizer_t)0)

/// Which concrete SpeechSynthesizerEvent arrived.
typedef enum {
  NATIVE_SPEECH_SYNTHESIZER_EVENT_TYPE_STATE_CHANGED = 0,
  NATIVE_SPEECH_SYNTHESIZER_EVENT_TYPE_COMPLETED = 1,
  NATIVE_SPEECH_SYNTHESIZER_EVENT_TYPE_CANCELLED = 2,
  NATIVE_SPEECH_SYNTHESIZER_EVENT_TYPE_FAILED = 3,
} native_speech_synthesizer_event_type_t;

/// One SpeechSynthesizerEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_speech_synthesizer_event_type_t type;
  union {
    struct {
      native_speech_synthesizer_state_t state;
    } state_changed;
    struct {
      char* message;
    } failed;
  } data;
} native_speech_synthesizer_event_t;

typedef void (*native_speech_synthesizer_event_callback_t)(const native_speech_synthesizer_event_t* event, void* user_data);
typedef void (*native_speech_synthesizer_event_callback_t_async)(const native_speech_synthesizer_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Frees everything the struct owns.
FFI_PLUGIN_EXPORT
void native_speech_synthesis_options_free(native_speech_synthesis_options_t* value);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_speech_voice_get_id(native_speech_voice_t speech_voice);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_speech_voice_get_name(native_speech_voice_t speech_voice);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_speech_voice_get_language(native_speech_voice_t speech_voice);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_speech_voice_free(native_speech_voice_t speech_voice);

/// Frees the array and releases every handle it contains.
FFI_PLUGIN_EXPORT
void native_speech_voice_list_free(native_speech_voice_list_t* list);

/// Frees only the array; the caller takes over the handles.
FFI_PLUGIN_EXPORT
void native_speech_voice_list_release(native_speech_voice_list_t* list);

/// Creates a SpeechSynthesizer instance; release it with native_speech_synthesizer_free().
FFI_PLUGIN_EXPORT
native_speech_synthesizer_t native_speech_synthesizer_create(void);

FFI_PLUGIN_EXPORT
bool native_speech_synthesizer_is_supported(void);

FFI_PLUGIN_EXPORT
bool native_speech_synthesizer_speak(native_speech_synthesizer_t speech_synthesizer, const char* text, native_speech_synthesis_options_t options);

FFI_PLUGIN_EXPORT
bool native_speech_synthesizer_stop(native_speech_synthesizer_t speech_synthesizer);

FFI_PLUGIN_EXPORT
bool native_speech_synthesizer_pause(native_speech_synthesizer_t speech_synthesizer);

FFI_PLUGIN_EXPORT
bool native_speech_synthesizer_resume(native_speech_synthesizer_t speech_synthesizer);

FFI_PLUGIN_EXPORT
bool native_speech_synthesizer_is_speaking(native_speech_synthesizer_t speech_synthesizer);

FFI_PLUGIN_EXPORT
bool native_speech_synthesizer_is_paused(native_speech_synthesizer_t speech_synthesizer);

FFI_PLUGIN_EXPORT
native_speech_synthesizer_state_t native_speech_synthesizer_get_state(native_speech_synthesizer_t speech_synthesizer);

FFI_PLUGIN_EXPORT
native_speech_voice_list_t native_speech_synthesizer_get_available_voices(native_speech_synthesizer_t speech_synthesizer);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_speech_synthesizer_free(native_speech_synthesizer_t speech_synthesizer);

/// Registers @p callback for every SpeechSynthesizerEvent this SpeechSynthesizer emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_speech_synthesizer_add_listener(native_speech_synthesizer_t speech_synthesizer, native_speech_synthesizer_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_speech_synthesizer_add_listener_async(native_speech_synthesizer_t speech_synthesizer, native_speech_synthesizer_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_speech_synthesizer_remove_listener(native_speech_synthesizer_t speech_synthesizer, native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class SpeechSynthesizerEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_speech_synthesizer_event(const nativeapi::SpeechSynthesizerEvent& event, native_speech_synthesizer_event_t* out);
/// Releases everything to_c_speech_synthesizer_event() allocated.
void free_c_speech_synthesizer_event(native_speech_synthesizer_event_t* value);

#endif

#ifdef __cplusplus
#include "../speech_synthesizer.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_speech_synthesizer_state_t to_c_speech_synthesizer_state(nativeapi::SpeechSynthesizerState value);
inline nativeapi::SpeechSynthesizerState to_cpp_speech_synthesizer_state(native_speech_synthesizer_state_t value);
inline native_speech_synthesis_options_t to_c_speech_synthesis_options(const nativeapi::SpeechSynthesisOptions& value);
inline nativeapi::SpeechSynthesisOptions to_cpp_speech_synthesis_options(const native_speech_synthesis_options_t& value);

inline native_speech_synthesizer_state_t to_c_speech_synthesizer_state(nativeapi::SpeechSynthesizerState value) {
  switch (value) {
    case nativeapi::SpeechSynthesizerState::Idle:
      return NATIVE_SPEECH_SYNTHESIZER_STATE_IDLE;
    case nativeapi::SpeechSynthesizerState::Speaking:
      return NATIVE_SPEECH_SYNTHESIZER_STATE_SPEAKING;
    case nativeapi::SpeechSynthesizerState::Paused:
      return NATIVE_SPEECH_SYNTHESIZER_STATE_PAUSED;
    default:
      return NATIVE_SPEECH_SYNTHESIZER_STATE_IDLE;
  }
}

inline nativeapi::SpeechSynthesizerState to_cpp_speech_synthesizer_state(native_speech_synthesizer_state_t value) {
  switch (value) {
    case NATIVE_SPEECH_SYNTHESIZER_STATE_IDLE:
      return nativeapi::SpeechSynthesizerState::Idle;
    case NATIVE_SPEECH_SYNTHESIZER_STATE_SPEAKING:
      return nativeapi::SpeechSynthesizerState::Speaking;
    case NATIVE_SPEECH_SYNTHESIZER_STATE_PAUSED:
      return nativeapi::SpeechSynthesizerState::Paused;
    default:
      return static_cast<nativeapi::SpeechSynthesizerState>(value);
  }
}

inline native_speech_synthesis_options_t to_c_speech_synthesis_options(const nativeapi::SpeechSynthesisOptions& value) {
  native_speech_synthesis_options_t result = {};
  result.language = to_c_str(value.language);
  result.voice_id = to_c_str(value.voice_id);
  result.rate = value.rate;
  result.pitch = value.pitch;
  result.volume = value.volume;
  return result;
}

inline bool try_to_cpp_speech_synthesis_options(const native_speech_synthesis_options_t& value, nativeapi::SpeechSynthesisOptions& result) {
  result = {};
  result.language = value.language ? value.language : "";
  result.voice_id = value.voice_id ? value.voice_id : "";
  result.rate = value.rate;
  result.pitch = value.pitch;
  result.volume = value.volume;
  return true;
}

inline nativeapi::SpeechSynthesisOptions to_cpp_speech_synthesis_options(const native_speech_synthesis_options_t& value) {
  nativeapi::SpeechSynthesisOptions result = {};
  (void)try_to_cpp_speech_synthesis_options(value, result);
  return result;
}

#endif  // __cplusplus
