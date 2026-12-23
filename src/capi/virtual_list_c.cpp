// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "virtual_list_c.h"
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../view.h"
#include "view_c.h"
#include "../virtual_list.h"

native_virtual_list_t native_virtual_list_create(void) {
  return nativeapi::capi::Call<native_virtual_list_t>("native_virtual_list_create", 0, [&]() -> native_virtual_list_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::VirtualList>()); });
}

void native_virtual_list_set_item_count(native_virtual_list_t virtual_list, int count) {
  nativeapi::capi::WithHandleVoid<nativeapi::VirtualList>(virtual_list, "native_virtual_list_set_item_count", [&](const auto& self) { self->SetItemCount(count); });
}

int native_virtual_list_get_item_count(native_virtual_list_t virtual_list) {
  return nativeapi::capi::WithHandle<nativeapi::VirtualList, int>(virtual_list, "native_virtual_list_get_item_count", 0, [&](const auto& self) -> int { return self->GetItemCount(); });
}

void native_virtual_list_set_vertical(native_virtual_list_t virtual_list, bool is_vertical) {
  nativeapi::capi::WithHandleVoid<nativeapi::VirtualList>(virtual_list, "native_virtual_list_set_vertical", [&](const auto& self) { self->SetVertical(is_vertical); });
}

bool native_virtual_list_is_vertical(native_virtual_list_t virtual_list) {
  return nativeapi::capi::WithHandle<nativeapi::VirtualList, bool>(virtual_list, "native_virtual_list_is_vertical", false, [&](const auto& self) -> bool { return self->IsVertical(); });
}

void native_virtual_list_set_spacing(native_virtual_list_t virtual_list, double spacing) {
  nativeapi::capi::WithHandleVoid<nativeapi::VirtualList>(virtual_list, "native_virtual_list_set_spacing", [&](const auto& self) { self->SetSpacing(spacing); });
}

double native_virtual_list_get_spacing(native_virtual_list_t virtual_list) {
  return nativeapi::capi::WithHandle<nativeapi::VirtualList, double>(virtual_list, "native_virtual_list_get_spacing", 0, [&](const auto& self) -> double { return self->GetSpacing(); });
}

void native_virtual_list_set_estimated_item_extent(native_virtual_list_t virtual_list, double extent) {
  nativeapi::capi::WithHandleVoid<nativeapi::VirtualList>(virtual_list, "native_virtual_list_set_estimated_item_extent", [&](const auto& self) { self->SetEstimatedItemExtent(extent); });
}

double native_virtual_list_get_estimated_item_extent(native_virtual_list_t virtual_list) {
  return nativeapi::capi::WithHandle<nativeapi::VirtualList, double>(virtual_list, "native_virtual_list_get_estimated_item_extent", 0, [&](const auto& self) -> double { return self->GetEstimatedItemExtent(); });
}

void native_virtual_list_set_slot_content_view(native_virtual_list_t virtual_list, long long slot_id, native_view_t content_view) {
  nativeapi::capi::WithHandleVoid<nativeapi::VirtualList>(virtual_list, "native_virtual_list_set_slot_content_view", [&](const auto& self) {
    auto content_view_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(content_view);
    self->SetSlotContentView(slot_id, content_view_cpp);
  });
}

void native_virtual_list_set_slot_extent(native_virtual_list_t virtual_list, long long slot_id, double extent) {
  nativeapi::capi::WithHandleVoid<nativeapi::VirtualList>(virtual_list, "native_virtual_list_set_slot_extent", [&](const auto& self) { self->SetSlotExtent(slot_id, extent); });
}

native_rectangle_t native_virtual_list_get_slot_frame(native_virtual_list_t virtual_list, long long slot_id) {
  return nativeapi::capi::WithHandle<nativeapi::VirtualList, native_rectangle_t>(virtual_list, "native_virtual_list_get_slot_frame", native_rectangle_t{}, [&](const auto& self) -> native_rectangle_t { return to_c_rectangle(self->GetSlotFrame(slot_id)); });
}

native_point_t native_virtual_list_get_scroll_offset(native_virtual_list_t virtual_list) {
  return nativeapi::capi::WithHandle<nativeapi::VirtualList, native_point_t>(virtual_list, "native_virtual_list_get_scroll_offset", native_point_t{}, [&](const auto& self) -> native_point_t { return to_c_point(self->GetScrollOffset()); });
}

void native_virtual_list_scroll_to_index(native_virtual_list_t virtual_list, int index, bool animated) {
  nativeapi::capi::WithHandleVoid<nativeapi::VirtualList>(virtual_list, "native_virtual_list_scroll_to_index", [&](const auto& self) { self->ScrollToIndex(index, animated); });
}

void native_virtual_list_reload_data(native_virtual_list_t virtual_list) {
  nativeapi::capi::WithHandleVoid<nativeapi::VirtualList>(virtual_list, "native_virtual_list_reload_data", [&](const auto& self) { self->ReloadData(); });
}

void native_virtual_list_set_bind_slot_handler(native_virtual_list_t virtual_list, native_virtual_list_set_bind_slot_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::VirtualList>(virtual_list, "native_virtual_list_set_bind_slot_handler", [&](const auto& self) {
    std::optional<std::function<void(long long, int)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](long long arg0, int arg1) { if (!handler_holder->revoked()) handler(arg0, arg1, handler_holder->get()); };
    }
    self->SetBindSlotHandler(handler_cpp);
  });
}

void native_virtual_list_set_recycle_slot_handler(native_virtual_list_t virtual_list, native_virtual_list_set_recycle_slot_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::VirtualList>(virtual_list, "native_virtual_list_set_recycle_slot_handler", [&](const auto& self) {
    std::optional<std::function<void(long long)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](long long arg0) { if (!handler_holder->revoked()) handler(arg0, handler_holder->get()); };
    }
    self->SetRecycleSlotHandler(handler_cpp);
  });
}

void native_virtual_list_set_teardown_slot_handler(native_virtual_list_t virtual_list, native_virtual_list_set_teardown_slot_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::VirtualList>(virtual_list, "native_virtual_list_set_teardown_slot_handler", [&](const auto& self) {
    std::optional<std::function<void(long long)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](long long arg0) { if (!handler_holder->revoked()) handler(arg0, handler_holder->get()); };
    }
    self->SetTeardownSlotHandler(handler_cpp);
  });
}

void native_virtual_list_set_scrolled_handler(native_virtual_list_t virtual_list, native_virtual_list_set_scrolled_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::VirtualList>(virtual_list, "native_virtual_list_set_scrolled_handler", [&](const auto& self) {
    std::optional<std::function<void(double, double)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](double arg0, double arg1) { if (!handler_holder->revoked()) handler(arg0, arg1, handler_holder->get()); };
    }
    self->SetScrolledHandler(handler_cpp);
  });
}

void native_virtual_list_free(native_virtual_list_t virtual_list) { nativeapi::capi::Release(virtual_list); }

