// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "drop_target_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../window.h"
#include "window_c.h"
#include "../drag_source.h"
#include "drag_source_c.h"
#include "../drop_target.h"

native_drop_target_t native_drop_target_create(native_window_t window) {
  return nativeapi::capi::Call<native_drop_target_t>("native_drop_target_create", 0, [&]() -> native_drop_target_t {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    return nativeapi::capi::Insert(std::make_shared<nativeapi::DropTarget>(window_cpp));
  });
}

bool native_drop_target_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_drop_target_is_supported", false, [&]() -> bool { return nativeapi::DropTarget::IsSupported(); });
}

native_window_id_t native_drop_target_get_window_id(native_drop_target_t drop_target) {
  return nativeapi::capi::WithHandle<nativeapi::DropTarget, native_window_id_t>(drop_target, "native_drop_target_get_window_id", 0, [&](const auto& self) -> native_window_id_t { return self->GetWindowId(); });
}

void native_drop_target_set_drop_operation(native_drop_target_t drop_target, native_drag_operation_t operation) {
  nativeapi::capi::WithHandleVoid<nativeapi::DropTarget>(drop_target, "native_drop_target_set_drop_operation", [&](const auto& self) { self->SetDropOperation(to_cpp_drag_operation(operation)); });
}

native_drag_operation_t native_drop_target_get_drop_operation(native_drop_target_t drop_target) {
  return nativeapi::capi::WithHandle<nativeapi::DropTarget, native_drag_operation_t>(drop_target, "native_drop_target_get_drop_operation", static_cast<native_drag_operation_t>(0), [&](const auto& self) -> native_drag_operation_t { return to_c_drag_operation(self->GetDropOperation()); });
}

void native_drop_target_set_enabled(native_drop_target_t drop_target, bool is_enabled) {
  nativeapi::capi::WithHandleVoid<nativeapi::DropTarget>(drop_target, "native_drop_target_set_enabled", [&](const auto& self) { self->SetEnabled(is_enabled); });
}

bool native_drop_target_is_enabled(native_drop_target_t drop_target) {
  return nativeapi::capi::WithHandle<nativeapi::DropTarget, bool>(drop_target, "native_drop_target_is_enabled", false, [&](const auto& self) -> bool { return self->IsEnabled(); });
}

bool native_drop_target_is_active(native_drop_target_t drop_target) {
  return nativeapi::capi::WithHandle<nativeapi::DropTarget, bool>(drop_target, "native_drop_target_is_active", false, [&](const auto& self) -> bool { return self->IsActive(); });
}

void native_drop_target_release_temporary_files(native_drop_target_t drop_target) {
  nativeapi::capi::WithHandleVoid<nativeapi::DropTarget>(drop_target, "native_drop_target_release_temporary_files", [&](const auto& self) { self->ReleaseTemporaryFiles(); });
}

void native_drop_target_free(native_drop_target_t drop_target) { nativeapi::capi::Release(drop_target); }

native_listener_id_t native_drop_target_add_listener(native_drop_target_t drop_target, native_drop_target_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::DropTarget>(drop_target);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::DropTargetEvent, native_drop_target_event_t, to_c_drop_target_event, free_c_drop_target_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_drop_target_add_listener_async(native_drop_target_t drop_target, native_drop_target_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::DropTarget>(drop_target);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::DropTargetEvent, native_drop_target_event_t, to_c_drop_target_event, free_c_drop_target_event>(*self, callback, std::move(holder), [](const nativeapi::DropTargetEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_drop_target_remove_listener(native_drop_target_t drop_target, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::DropTarget>(drop_target);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool to_c_drop_target_event(const nativeapi::DropTargetEvent& event, native_drop_target_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_drop_target_event_t{};
  out->window_id = event.GetWindowId();
  out->position = to_c_point(event.GetPosition());
  if (const auto* typed = dynamic_cast<const nativeapi::DropTargetEnteredEvent*>(&event)) {
    out->type = NATIVE_DROP_TARGET_EVENT_TYPE_ENTERED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::DropTargetMovedEvent*>(&event)) {
    out->type = NATIVE_DROP_TARGET_EVENT_TYPE_MOVED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::DropTargetExitedEvent*>(&event)) {
    out->type = NATIVE_DROP_TARGET_EVENT_TYPE_EXITED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::DropTargetDroppedEvent*>(&event)) {
    out->type = NATIVE_DROP_TARGET_EVENT_TYPE_DROPPED;
    out->data.dropped.file_paths = to_c_string_list(typed->GetFilePaths());
    out->data.dropped.text = to_c_str(typed->GetText());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::DropTargetValidatingEvent*>(&event)) {
    out->type = NATIVE_DROP_TARGET_EVENT_TYPE_VALIDATING;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::DropTargetReceivingEvent*>(&event)) {
    out->type = NATIVE_DROP_TARGET_EVENT_TYPE_RECEIVING;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::DropTargetFailedEvent*>(&event)) {
    out->type = NATIVE_DROP_TARGET_EVENT_TYPE_FAILED;
    out->data.failed.message = to_c_str(typed->GetMessage());
    return true;
  }
  return false;
}

void free_c_drop_target_event(native_drop_target_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_DROP_TARGET_EVENT_TYPE_DROPPED) {
    native_string_list_free(&value->data.dropped.file_paths);
    free_c_str(value->data.dropped.text);
    value->data.dropped.text = nullptr;
  }
  if (value->type == NATIVE_DROP_TARGET_EVENT_TYPE_FAILED) {
    free_c_str(value->data.failed.message);
    value->data.failed.message = nullptr;
  }
}

