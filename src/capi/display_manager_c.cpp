// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "display_manager_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../display.h"
#include "display_c.h"
#include "../display_manager.h"

native_display_list_t native_display_manager_get_all(void) {
  return nativeapi::capi::Call<native_display_list_t>("native_display_manager_get_all", native_display_list_t{}, [&]() -> native_display_list_t { return nativeapi::capi::MakeSharedHandleList<native_display_list_t, native_display_t, &native_display_list_t::displays>(nativeapi::DisplayManager::GetInstance().GetAll()); });
}

native_display_t native_display_manager_get_primary(void) {
  return nativeapi::capi::Call<native_display_t>("native_display_manager_get_primary", 0, [&]() -> native_display_t { return nativeapi::capi::Insert(nativeapi::DisplayManager::GetInstance().GetPrimary()); });
}

native_point_t native_display_manager_get_cursor_position(void) {
  return nativeapi::capi::Call<native_point_t>("native_display_manager_get_cursor_position", native_point_t{}, [&]() -> native_point_t { return to_c_point(nativeapi::DisplayManager::GetInstance().GetCursorPosition()); });
}

native_display_t native_display_manager_get_display_containing(native_point_t point) {
  return nativeapi::capi::Call<native_display_t>("native_display_manager_get_display_containing", 0, [&]() -> native_display_t {
    nativeapi::Point point_cpp = {};
    if (!try_to_cpp_point(point, point_cpp)) {
        return 0;
    }
    return nativeapi::capi::Insert(nativeapi::DisplayManager::GetInstance().GetDisplayContaining(point_cpp));
  });
}

native_display_t native_display_manager_get_display_at_cursor(void) {
  return nativeapi::capi::Call<native_display_t>("native_display_manager_get_display_at_cursor", 0, [&]() -> native_display_t { return nativeapi::capi::Insert(nativeapi::DisplayManager::GetInstance().GetDisplayAtCursor()); });
}

native_listener_id_t native_display_manager_add_listener(native_display_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::DisplayEvent, native_display_event_t, to_c_display_event, free_c_display_event>(nativeapi::DisplayManager::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_display_manager_add_listener_async(native_display_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::DisplayEvent, native_display_event_t, to_c_display_event, free_c_display_event>(nativeapi::DisplayManager::GetInstance(), callback, std::move(holder), [](const nativeapi::DisplayEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_display_manager_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::DisplayManager::GetInstance(), listener_id);
}

