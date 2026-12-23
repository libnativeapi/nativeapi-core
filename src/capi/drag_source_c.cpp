// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "drag_source_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../image.h"
#include "image_c.h"
#include "../window.h"
#include "window_c.h"
#include "../drag_source.h"

native_drag_source_t native_drag_source_create(void) {
  return nativeapi::capi::Call<native_drag_source_t>("native_drag_source_create", 0, [&]() -> native_drag_source_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::DragSource>()); });
}

bool native_drag_source_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_drag_source_is_supported", false, [&]() -> bool { return nativeapi::DragSource::IsSupported(); });
}

bool native_drag_source_is_position_supported(void) {
  return nativeapi::capi::Call<bool>("native_drag_source_is_position_supported", false, [&]() -> bool { return nativeapi::DragSource::IsPositionSupported(); });
}

bool native_drag_source_is_operation_selection_supported(void) {
  return nativeapi::capi::Call<bool>("native_drag_source_is_operation_selection_supported", false, [&]() -> bool { return nativeapi::DragSource::IsOperationSelectionSupported(); });
}

void native_drag_source_set_file_paths(native_drag_source_t drag_source, native_string_list_t file_paths) {
  nativeapi::capi::WithHandleVoid<nativeapi::DragSource>(drag_source, "native_drag_source_set_file_paths", [&](const auto& self) {
    std::vector<std::string> file_paths_cpp;
    for (long i = 0; i < file_paths.count; ++i) {
      file_paths_cpp.emplace_back(file_paths.items[i] ? file_paths.items[i] : "");
    }
    self->SetFilePaths(file_paths_cpp);
  });
}

native_string_list_t native_drag_source_get_file_paths(native_drag_source_t drag_source) {
  return nativeapi::capi::WithHandle<nativeapi::DragSource, native_string_list_t>(drag_source, "native_drag_source_get_file_paths", native_string_list_t{}, [&](const auto& self) -> native_string_list_t { return to_c_string_list(self->GetFilePaths()); });
}

void native_drag_source_set_text(native_drag_source_t drag_source, const char* text) {
  nativeapi::capi::WithHandleVoid<nativeapi::DragSource>(drag_source, "native_drag_source_set_text", [&](const auto& self) {
    std::optional<std::string> text_cpp;
    if (text) {
      text_cpp = std::string(text);
    }
    self->SetText(text_cpp);
  });
}

char* native_drag_source_get_text(native_drag_source_t drag_source) {
  return nativeapi::capi::WithHandle<nativeapi::DragSource, char*>(drag_source, "native_drag_source_get_text", nullptr, [&](const auto& self) -> char* { return nativeapi::capi::OptionalToCStr(self->GetText()); });
}

void native_drag_source_set_image(native_drag_source_t drag_source, native_image_t image) {
  nativeapi::capi::WithHandleVoid<nativeapi::DragSource>(drag_source, "native_drag_source_set_image", [&](const auto& self) {
    auto image_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(image);
    self->SetImage(image_cpp);
  });
}

native_image_t native_drag_source_get_image(native_drag_source_t drag_source) {
  return nativeapi::capi::WithHandle<nativeapi::DragSource, native_image_t>(drag_source, "native_drag_source_get_image", 0, [&](const auto& self) -> native_image_t { return nativeapi::capi::Insert(self->GetImage()); });
}

void native_drag_source_set_drag_operation(native_drag_source_t drag_source, native_drag_operation_t operation) {
  nativeapi::capi::WithHandleVoid<nativeapi::DragSource>(drag_source, "native_drag_source_set_drag_operation", [&](const auto& self) { self->SetDragOperation(to_cpp_drag_operation(operation)); });
}

native_drag_operation_t native_drag_source_get_drag_operation(native_drag_source_t drag_source) {
  return nativeapi::capi::WithHandle<nativeapi::DragSource, native_drag_operation_t>(drag_source, "native_drag_source_get_drag_operation", static_cast<native_drag_operation_t>(NATIVE_DRAG_OPERATION_NONE), [&](const auto& self) -> native_drag_operation_t { return to_c_drag_operation(self->GetDragOperation()); });
}

bool native_drag_source_start_dragging(native_drag_source_t drag_source, native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::DragSource, bool>(drag_source, "native_drag_source_start_dragging", false, [&](const auto& self) -> bool {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    return self->StartDragging(window_cpp);
  });
}

bool native_drag_source_is_dragging(native_drag_source_t drag_source) {
  return nativeapi::capi::WithHandle<nativeapi::DragSource, bool>(drag_source, "native_drag_source_is_dragging", false, [&](const auto& self) -> bool { return self->IsDragging(); });
}

void native_drag_source_free(native_drag_source_t drag_source) { nativeapi::capi::Release(drag_source); }

native_listener_id_t native_drag_source_add_listener(native_drag_source_t drag_source, native_drag_source_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::DragSource>(drag_source);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::DragSourceEvent, native_drag_source_event_t, to_c_drag_source_event, free_c_drag_source_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_drag_source_add_listener_async(native_drag_source_t drag_source, native_drag_source_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::DragSource>(drag_source);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::DragSourceEvent, native_drag_source_event_t, to_c_drag_source_event, free_c_drag_source_event>(*self, callback, std::move(holder), [](const nativeapi::DragSourceEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_drag_source_remove_listener(native_drag_source_t drag_source, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::DragSource>(drag_source);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool to_c_drag_source_event(const nativeapi::DragSourceEvent& event, native_drag_source_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_drag_source_event_t{};
  out->window_id = event.GetWindowId();
  out->position = to_c_point(event.GetPosition());
  if (const auto* typed = dynamic_cast<const nativeapi::DragSourceEndedEvent*>(&event)) {
    out->type = NATIVE_DRAG_SOURCE_EVENT_TYPE_ENDED;
    out->data.ended.operation = to_c_drag_operation(typed->GetOperation());
    return true;
  }
  return false;
}

void free_c_drag_source_event(native_drag_source_event_t* value) {
  if (!value) {
    return;
  }
}

