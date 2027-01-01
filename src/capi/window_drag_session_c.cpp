// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "window_drag_session_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../window.h"
#include "window_c.h"
#include "../window_drag_session.h"

native_window_drag_session_t native_window_drag_session_create(void) {
  return nativeapi::capi::Call<native_window_drag_session_t>("native_window_drag_session_create", 0, [&]() -> native_window_drag_session_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::WindowDragSession>()); });
}

bool native_window_drag_session_is_recommended_for_captured_gesture(void) {
  return nativeapi::capi::Call<bool>("native_window_drag_session_is_recommended_for_captured_gesture", false, [&]() -> bool { return nativeapi::WindowDragSession::IsRecommendedForCapturedGesture(); });
}

native_rectangle_t native_window_drag_session_get_resize_handle_bounds(native_size_t size, double thickness, native_resize_edge_t edge) {
  return nativeapi::capi::Call<native_rectangle_t>("native_window_drag_session_get_resize_handle_bounds", native_rectangle_t{}, [&]() -> native_rectangle_t {
    nativeapi::Size size_cpp = {};
    if (!try_to_cpp_size(size, size_cpp)) {
        return native_rectangle_t{};
    }
    return to_c_rectangle(nativeapi::WindowDragSession::GetResizeHandleBounds(size_cpp, thickness, to_cpp_resize_edge(edge)));
  });
}

bool native_window_drag_session_has_reached_drag_threshold(native_point_t displacement) {
  return nativeapi::capi::Call<bool>("native_window_drag_session_has_reached_drag_threshold", false, [&]() -> bool {
    nativeapi::Point displacement_cpp = {};
    if (!try_to_cpp_point(displacement, displacement_cpp)) {
        return false;
    }
    return nativeapi::WindowDragSession::HasReachedDragThreshold(displacement_cpp);
  });
}

bool native_window_drag_session_start(native_window_drag_session_t window_drag_session, native_window_t window, native_point_t anchor) {
  return nativeapi::capi::WithHandle<nativeapi::WindowDragSession, bool>(window_drag_session, "native_window_drag_session_start", false, [&](const auto& self) -> bool {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    nativeapi::Point anchor_cpp = {};
    if (!try_to_cpp_point(anchor, anchor_cpp)) {
        return false;
    }
    return self->Start(window_cpp, anchor_cpp);
  });
}

void native_window_drag_session_cancel(native_window_drag_session_t window_drag_session) {
  nativeapi::capi::WithHandleVoid<nativeapi::WindowDragSession>(window_drag_session, "native_window_drag_session_cancel", [&](const auto& self) { self->Cancel(); });
}

bool native_window_drag_session_is_active(native_window_drag_session_t window_drag_session) {
  return nativeapi::capi::WithHandle<nativeapi::WindowDragSession, bool>(window_drag_session, "native_window_drag_session_is_active", false, [&](const auto& self) -> bool { return self->IsActive(); });
}

native_window_id_t native_window_drag_session_get_window_id(native_window_drag_session_t window_drag_session) {
  return nativeapi::capi::WithHandle<nativeapi::WindowDragSession, native_window_id_t>(window_drag_session, "native_window_drag_session_get_window_id", 0, [&](const auto& self) -> native_window_id_t { return self->GetWindowId(); });
}

native_point_t native_window_drag_session_get_anchor(native_window_drag_session_t window_drag_session) {
  return nativeapi::capi::WithHandle<nativeapi::WindowDragSession, native_point_t>(window_drag_session, "native_window_drag_session_get_anchor", native_point_t{}, [&](const auto& self) -> native_point_t { return to_c_point(self->GetAnchor()); });
}

void native_window_drag_session_free(native_window_drag_session_t window_drag_session) { nativeapi::capi::Release(window_drag_session); }

native_listener_id_t native_window_drag_session_add_listener(native_window_drag_session_t window_drag_session, native_window_drag_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowDragSession>(window_drag_session);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::WindowDragEvent, native_window_drag_event_t, to_c_window_drag_event, free_c_window_drag_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_window_drag_session_add_listener_async(native_window_drag_session_t window_drag_session, native_window_drag_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowDragSession>(window_drag_session);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::WindowDragEvent, native_window_drag_event_t, to_c_window_drag_event, free_c_window_drag_event>(*self, callback, std::move(holder), [](const nativeapi::WindowDragEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_window_drag_session_remove_listener(native_window_drag_session_t window_drag_session, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowDragSession>(window_drag_session);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool to_c_window_drag_event(const nativeapi::WindowDragEvent& event, native_window_drag_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_window_drag_event_t{};
  out->window_id = event.GetWindowId();
  out->cursor_position = to_c_point(event.GetCursorPosition());
  if (const auto* typed = dynamic_cast<const nativeapi::WindowDragMovedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_DRAG_EVENT_TYPE_MOVED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowDragEndedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_DRAG_EVENT_TYPE_ENDED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowDragCancelledEvent*>(&event)) {
    out->type = NATIVE_WINDOW_DRAG_EVENT_TYPE_CANCELLED;
    (void)typed;
    return true;
  }
  return false;
}

void free_c_window_drag_event(native_window_drag_event_t* value) {
  if (!value) {
    return;
  }
}

