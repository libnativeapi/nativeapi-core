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

typedef unsigned int native_timer_id_t;

typedef unsigned int native_frame_clock_id_t;

/// Opaque Timer handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_TIMER rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_timer_t;

/// Never refers to a live Timer.
#define NATIVE_INVALID_TIMER ((native_timer_t)0)

/// Opaque FrameClock handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_FRAME_CLOCK rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_frame_clock_t;

/// Never refers to a live FrameClock.
#define NATIVE_INVALID_FRAME_CLOCK ((native_frame_clock_t)0)

/// Which concrete TimerEvent arrived.
typedef enum {
  NATIVE_TIMER_EVENT_TYPE_TICK = 0,
} native_timer_event_type_t;

/// One TimerEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_timer_event_type_t type;
  native_timer_id_t timer_id;
} native_timer_event_t;

typedef void (*native_timer_event_callback_t)(const native_timer_event_t* event, void* user_data);
typedef void (*native_timer_event_callback_t_async)(const native_timer_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Which concrete FrameClockEvent arrived.
typedef enum {
  NATIVE_FRAME_CLOCK_EVENT_TYPE_TICK = 0,
} native_frame_clock_event_type_t;

/// One FrameClockEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_frame_clock_event_type_t type;
  native_frame_clock_id_t frame_clock_id;
  unsigned long long frame_count;
  double delta_seconds;
} native_frame_clock_event_t;

typedef void (*native_frame_clock_event_callback_t)(const native_frame_clock_event_t* event, void* user_data);
typedef void (*native_frame_clock_event_callback_t_async)(const native_frame_clock_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Creates a Timer instance; release it with native_timer_free().
FFI_PLUGIN_EXPORT
native_timer_t native_timer_create(void);

FFI_PLUGIN_EXPORT
bool native_timer_is_supported(void);

FFI_PLUGIN_EXPORT
native_timer_id_t native_timer_get_id(native_timer_t timer);

FFI_PLUGIN_EXPORT
void native_timer_set_interval(native_timer_t timer, double interval_ms);

FFI_PLUGIN_EXPORT
double native_timer_get_interval(native_timer_t timer);

FFI_PLUGIN_EXPORT
bool native_timer_set_repeating(native_timer_t timer, bool is_repeating);

FFI_PLUGIN_EXPORT
bool native_timer_is_repeating(native_timer_t timer);

FFI_PLUGIN_EXPORT
bool native_timer_start(native_timer_t timer);

FFI_PLUGIN_EXPORT
bool native_timer_stop(native_timer_t timer);

FFI_PLUGIN_EXPORT
bool native_timer_is_active(native_timer_t timer);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_timer_free(native_timer_t timer);

/// Registers @p callback for every TimerEvent this Timer emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_timer_add_listener(native_timer_t timer, native_timer_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_timer_add_listener_async(native_timer_t timer, native_timer_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_timer_remove_listener(native_timer_t timer, native_listener_id_t listener_id);

/// Creates a FrameClock instance; release it with native_frame_clock_free().
FFI_PLUGIN_EXPORT
native_frame_clock_t native_frame_clock_create(void);

FFI_PLUGIN_EXPORT
bool native_frame_clock_is_supported(void);

FFI_PLUGIN_EXPORT
native_frame_clock_id_t native_frame_clock_get_id(native_frame_clock_t frame_clock);

FFI_PLUGIN_EXPORT
bool native_frame_clock_set_frame_rate(native_frame_clock_t frame_clock, double frame_rate);

FFI_PLUGIN_EXPORT
double native_frame_clock_get_frame_rate(native_frame_clock_t frame_clock);

FFI_PLUGIN_EXPORT
double native_frame_clock_get_interval(native_frame_clock_t frame_clock);

FFI_PLUGIN_EXPORT
bool native_frame_clock_start(native_frame_clock_t frame_clock);

FFI_PLUGIN_EXPORT
bool native_frame_clock_stop(native_frame_clock_t frame_clock);

FFI_PLUGIN_EXPORT
bool native_frame_clock_is_active(native_frame_clock_t frame_clock);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_frame_clock_free(native_frame_clock_t frame_clock);

/// Registers @p callback for every FrameClockEvent this FrameClock emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_frame_clock_add_listener(native_frame_clock_t frame_clock, native_frame_clock_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_frame_clock_add_listener_async(native_frame_clock_t frame_clock, native_frame_clock_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_frame_clock_remove_listener(native_frame_clock_t frame_clock, native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class TimerEvent;
class FrameClockEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_timer_event(const nativeapi::TimerEvent& event, native_timer_event_t* out);
/// Releases everything to_c_timer_event() allocated.
void free_c_timer_event(native_timer_event_t* value);

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_frame_clock_event(const nativeapi::FrameClockEvent& event, native_frame_clock_event_t* out);
/// Releases everything to_c_frame_clock_event() allocated.
void free_c_frame_clock_event(native_frame_clock_event_t* value);

#endif
