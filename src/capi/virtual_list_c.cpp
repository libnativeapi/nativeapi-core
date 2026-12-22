// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "virtual_list_c.h"

#include <cstdio>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "string_utils_c.h"
#include "user_data.h"
#include "../foundation/log.h"
#include "../foundation/handle_table.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../view.h"
#include "view_c.h"
#include "../virtual_list.h"

native_virtual_list_t native_virtual_list_create(void) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::VirtualList>());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_create: unexpected exception");
    return 0;
  }
}

void native_virtual_list_set_item_count(native_virtual_list_t virtual_list, int count) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return;
  }
  try {
    self->SetItemCount(count);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_item_count: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_item_count: unexpected exception");
    return;
  }
}

int native_virtual_list_get_item_count(native_virtual_list_t virtual_list) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return 0;
  }
  try {
    return self->GetItemCount();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_get_item_count: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_get_item_count: unexpected exception");
    return 0;
  }
}

void native_virtual_list_set_vertical(native_virtual_list_t virtual_list, bool is_vertical) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return;
  }
  try {
    self->SetVertical(is_vertical);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_vertical: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_vertical: unexpected exception");
    return;
  }
}

bool native_virtual_list_is_vertical(native_virtual_list_t virtual_list) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return false;
  }
  try {
    return self->IsVertical();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_is_vertical: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_is_vertical: unexpected exception");
    return false;
  }
}

void native_virtual_list_set_spacing(native_virtual_list_t virtual_list, double spacing) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return;
  }
  try {
    self->SetSpacing(spacing);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_spacing: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_spacing: unexpected exception");
    return;
  }
}

double native_virtual_list_get_spacing(native_virtual_list_t virtual_list) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return 0;
  }
  try {
    return self->GetSpacing();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_get_spacing: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_get_spacing: unexpected exception");
    return 0;
  }
}

void native_virtual_list_set_estimated_item_extent(native_virtual_list_t virtual_list, double extent) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return;
  }
  try {
    self->SetEstimatedItemExtent(extent);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_estimated_item_extent: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_estimated_item_extent: unexpected exception");
    return;
  }
}

double native_virtual_list_get_estimated_item_extent(native_virtual_list_t virtual_list) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return 0;
  }
  try {
    return self->GetEstimatedItemExtent();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_get_estimated_item_extent: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_get_estimated_item_extent: unexpected exception");
    return 0;
  }
}

void native_virtual_list_set_slot_content_view(native_virtual_list_t virtual_list, long long slot_id, native_view_t content_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return;
  }
  try {
    auto content_view_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(content_view);
    self->SetSlotContentView(slot_id, content_view_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_slot_content_view: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_slot_content_view: unexpected exception");
    return;
  }
}

void native_virtual_list_set_slot_extent(native_virtual_list_t virtual_list, long long slot_id, double extent) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return;
  }
  try {
    self->SetSlotExtent(slot_id, extent);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_slot_extent: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_slot_extent: unexpected exception");
    return;
  }
}

native_rectangle_t native_virtual_list_get_slot_frame(native_virtual_list_t virtual_list, long long slot_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    native_rectangle_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetSlotFrame(slot_id);
    return to_c_rectangle(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_get_slot_frame: unexpected exception: " << e.what());
    native_rectangle_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_get_slot_frame: unexpected exception");
    native_rectangle_t result = {};
    return result;
  }
}

native_point_t native_virtual_list_get_scroll_offset(native_virtual_list_t virtual_list) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    native_point_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetScrollOffset();
    return to_c_point(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_get_scroll_offset: unexpected exception: " << e.what());
    native_point_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_get_scroll_offset: unexpected exception");
    native_point_t result = {};
    return result;
  }
}

void native_virtual_list_scroll_to_index(native_virtual_list_t virtual_list, int index, bool animated) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return;
  }
  try {
    self->ScrollToIndex(index, animated);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_scroll_to_index: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_scroll_to_index: unexpected exception");
    return;
  }
}

void native_virtual_list_reload_data(native_virtual_list_t virtual_list) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return;
  }
  try {
    self->ReloadData();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_reload_data: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_reload_data: unexpected exception");
    return;
  }
}

void native_virtual_list_set_bind_slot_handler(native_virtual_list_t virtual_list, native_virtual_list_set_bind_slot_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return;
  }
  try {
    std::optional<std::function<void(long long, int)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](long long arg0, int arg1) { if (!handler_holder->revoked()) handler(arg0, arg1, handler_holder->get()); };
    }
    self->SetBindSlotHandler(handler_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_bind_slot_handler: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_bind_slot_handler: unexpected exception");
    return;
  }
}

void native_virtual_list_set_recycle_slot_handler(native_virtual_list_t virtual_list, native_virtual_list_set_recycle_slot_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return;
  }
  try {
    std::optional<std::function<void(long long)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](long long arg0) { if (!handler_holder->revoked()) handler(arg0, handler_holder->get()); };
    }
    self->SetRecycleSlotHandler(handler_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_recycle_slot_handler: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_recycle_slot_handler: unexpected exception");
    return;
  }
}

void native_virtual_list_set_teardown_slot_handler(native_virtual_list_t virtual_list, native_virtual_list_set_teardown_slot_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return;
  }
  try {
    std::optional<std::function<void(long long)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](long long arg0) { if (!handler_holder->revoked()) handler(arg0, handler_holder->get()); };
    }
    self->SetTeardownSlotHandler(handler_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_teardown_slot_handler: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_teardown_slot_handler: unexpected exception");
    return;
  }
}

void native_virtual_list_set_scrolled_handler(native_virtual_list_t virtual_list, native_virtual_list_set_scrolled_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::VirtualList>(virtual_list);
  if (!self) {
    return;
  }
  try {
    std::optional<std::function<void(double, double)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](double arg0, double arg1) { if (!handler_holder->revoked()) handler(arg0, arg1, handler_holder->get()); };
    }
    self->SetScrolledHandler(handler_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_scrolled_handler: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_virtual_list_set_scrolled_handler: unexpected exception");
    return;
  }
}

void native_virtual_list_free(native_virtual_list_t virtual_list) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(virtual_list);
}

