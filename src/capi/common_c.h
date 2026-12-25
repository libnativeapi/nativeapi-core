// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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

/// Identifies one registered event listener.
typedef uint64_t native_listener_id_t;

/// Returned by add_listener when registration failed.
#define NATIVE_INVALID_LISTENER_ID ((native_listener_id_t)0)

/// Takes back the `user_data` passed with a callback.
///
/// Every function taking a callback also takes one of these (may be NULL).
/// The core calls it exactly once per call — including when the call fails
/// or the callback is NULL — after the last time it can call that callback:
/// when a listener is removed, a callback replaced, a registration ended, or
/// its owner destroyed. It runs on the main thread, never inside the call
/// that let the callback go.
typedef void (*native_release_user_data_t)(void* user_data);

/// Owns an asynchronous event payload until acknowledged exactly once.
typedef uint64_t native_event_delivery_t;
/// Creates an independently owned reference; returns zero for invalid handles.
FFI_PLUGIN_EXPORT uint64_t native_handle_retain(uint64_t handle);
/// Whether the originating listener is still registered. False for stale handles.
FFI_PLUGIN_EXPORT bool native_event_delivery_is_active(native_event_delivery_t delivery);
/// Releases the payload and its borrowed handles; accept resolves the implicit request vote.
/// Pass false on failure. Returns false for duplicate, stale or type-confused handles.
FFI_PLUGIN_EXPORT bool native_event_delivery_complete(native_event_delivery_t delivery, bool accept);

/// Releases a handle of any type for a garbage collector's native finalizer,
/// such as Dart's NativeFinalizer, which runs it on an arbitrary thread and
/// also when the runtime shuts down (a Flutter hot restart, for one). `handle`
/// is the handle's value cast to a pointer; the release itself runs on the
/// main thread. Stale or invalid handles are ignored.
FFI_PLUGIN_EXPORT void native_handle_finalize(void* handle);

/// 64-bit-safe variant of `handle_finalize` taking the handle value directly,
/// avoiding pointer truncation on 32-bit targets.
FFI_PLUGIN_EXPORT void native_handle_finalize_u64(uint64_t handle);

/// Allocates a heap box holding a 64-bit handle for `void*`-only native
/// finalizers on 32-bit targets. Release with `handle_box_free` when detached
/// or let `handle_finalize_box` consume and finalize it.
FFI_PLUGIN_EXPORT void* native_handle_box(uint64_t handle);
FFI_PLUGIN_EXPORT void native_handle_box_free(void* boxed_handle);
FFI_PLUGIN_EXPORT void native_handle_finalize_box(void* boxed_handle);

/// Tells the core a binding's runtime is gone for this user_data, from a
/// native finalizer like the one above: from now on it calls neither the
/// callback that travels with it nor its release. Safe from any thread.
/// A binding must not pass a revoked value again.
FFI_PLUGIN_EXPORT void native_user_data_revoke(void* user_data);

/// Borrowed read-only binary buffer passed into the C ABI or callbacks.
/// `data` may be NULL when `length == 0`.
typedef struct {
  const uint8_t* data;
  size_t length;
} native_bytes_view_t;

/// Owned heap-allocated binary buffer returned by the C ABI or stored in structs.
/// Free with free_native_bytes(). `data` may be NULL when `length == 0`.
typedef struct {
  uint8_t* data;
  size_t length;
} native_bytes_t;

/// Frees a buffer returned by the C ABI. Safe when `bytes.data` is NULL.
FFI_PLUGIN_EXPORT void free_native_bytes(native_bytes_t bytes);

#ifdef __cplusplus
}

#include <vector>

/// Copies a C++ byte vector into an owning `native_bytes_t` buffer.
/// Caller must free the result with `free_native_bytes()`.
native_bytes_t to_c_bytes(const std::vector<uint8_t>& value);

/// Copies a borrowed `native_bytes_view_t` into a C++ byte vector.
/// Returns false when `length > 0` and `data == nullptr`.
inline bool try_to_cpp_bytes(native_bytes_view_t view, std::vector<uint8_t>& out) {
  if (view.length > 0 && !view.data) return false;
  if (view.length == 0) {
    out.clear();
  } else {
    out.assign(view.data, view.data + view.length);
  }
  return true;
}

/// Copies a `native_bytes_t` buffer into a C++ byte vector.
/// Returns false when `length > 0` and `data == nullptr`.
inline bool try_to_cpp_bytes(native_bytes_t bytes, std::vector<uint8_t>& out) {
  return try_to_cpp_bytes(native_bytes_view_t{bytes.data, bytes.length}, out);
}
#endif
