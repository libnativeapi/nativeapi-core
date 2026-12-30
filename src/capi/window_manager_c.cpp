// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "window_manager_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../window.h"
#include "window_c.h"
#include "../window_manager.h"

native_window_t native_window_manager_get(native_window_id_t id) {
  return nativeapi::capi::Call<native_window_t>("native_window_manager_get", 0, [&]() -> native_window_t { return nativeapi::capi::Insert(nativeapi::WindowManager::GetInstance().Get(id)); });
}

native_window_list_t native_window_manager_get_all(void) {
  return nativeapi::capi::Call<native_window_list_t>("native_window_manager_get_all", native_window_list_t{}, [&]() -> native_window_list_t { return nativeapi::capi::MakeSharedHandleList<native_window_list_t, native_window_t, &native_window_list_t::windows>(nativeapi::WindowManager::GetInstance().GetAll()); });
}

native_window_t native_window_manager_get_current(void) {
  return nativeapi::capi::Call<native_window_t>("native_window_manager_get_current", 0, [&]() -> native_window_t { return nativeapi::capi::Insert(nativeapi::WindowManager::GetInstance().GetCurrent()); });
}

native_window_t native_window_manager_get_focused(void) {
  return nativeapi::capi::Call<native_window_t>("native_window_manager_get_focused", 0, [&]() -> native_window_t { return nativeapi::capi::Insert(nativeapi::WindowManager::GetInstance().GetFocused()); });
}

native_window_t native_window_manager_get_key_window(void) {
  return nativeapi::capi::Call<native_window_t>("native_window_manager_get_key_window", 0, [&]() -> native_window_t { return nativeapi::capi::Insert(nativeapi::WindowManager::GetInstance().GetKeyWindow()); });
}

native_window_t native_window_manager_get_main_window(void) {
  return nativeapi::capi::Call<native_window_t>("native_window_manager_get_main_window", 0, [&]() -> native_window_t { return nativeapi::capi::Insert(nativeapi::WindowManager::GetInstance().GetMainWindow()); });
}

native_window_t native_window_manager_get_window_at_point(native_point_t point, native_window_id_t excluded_window_id) {
  return nativeapi::capi::Call<native_window_t>("native_window_manager_get_window_at_point", 0, [&]() -> native_window_t {
    nativeapi::Point point_cpp = {};
    if (!try_to_cpp_point(point, point_cpp)) {
        return 0;
    }
    return nativeapi::capi::Insert(nativeapi::WindowManager::GetInstance().GetWindowAtPoint(point_cpp, excluded_window_id));
  });
}

void native_window_manager_set_will_show_hook(native_window_manager_set_will_show_hook_callback_t hook, void* hook_user_data, native_release_user_data_t hook_release_user_data) {
  auto hook_holder = nativeapi::capi::UserData::Make(hook_user_data, hook_release_user_data);
  nativeapi::capi::CallVoid("native_window_manager_set_will_show_hook", [&]() {
    std::optional<std::function<void(unsigned int)>> hook_cpp;
    if (hook) {
      hook_cpp = [hook, hook_holder](unsigned int arg0) { if (!hook_holder->revoked()) hook(arg0, hook_holder->get()); };
    }
    nativeapi::WindowManager::GetInstance().SetWillShowHook(hook_cpp);
  });
}

void native_window_manager_set_will_hide_hook(native_window_manager_set_will_hide_hook_callback_t hook, void* hook_user_data, native_release_user_data_t hook_release_user_data) {
  auto hook_holder = nativeapi::capi::UserData::Make(hook_user_data, hook_release_user_data);
  nativeapi::capi::CallVoid("native_window_manager_set_will_hide_hook", [&]() {
    std::optional<std::function<void(unsigned int)>> hook_cpp;
    if (hook) {
      hook_cpp = [hook, hook_holder](unsigned int arg0) { if (!hook_holder->revoked()) hook(arg0, hook_holder->get()); };
    }
    nativeapi::WindowManager::GetInstance().SetWillHideHook(hook_cpp);
  });
}

bool native_window_manager_has_will_show_hook(void) {
  return nativeapi::capi::Call<bool>("native_window_manager_has_will_show_hook", false, [&]() -> bool { return nativeapi::WindowManager::GetInstance().HasWillShowHook(); });
}

bool native_window_manager_has_will_hide_hook(void) {
  return nativeapi::capi::Call<bool>("native_window_manager_has_will_hide_hook", false, [&]() -> bool { return nativeapi::WindowManager::GetInstance().HasWillHideHook(); });
}

void native_window_manager_handle_will_show(native_window_id_t id) {
  nativeapi::capi::CallVoid("native_window_manager_handle_will_show", [&]() { nativeapi::WindowManager::GetInstance().HandleWillShow(id); });
}

void native_window_manager_handle_will_hide(native_window_id_t id) {
  nativeapi::capi::CallVoid("native_window_manager_handle_will_hide", [&]() { nativeapi::WindowManager::GetInstance().HandleWillHide(id); });
}

bool native_window_manager_call_original_show(native_window_id_t id) {
  return nativeapi::capi::Call<bool>("native_window_manager_call_original_show", false, [&]() -> bool { return nativeapi::WindowManager::GetInstance().CallOriginalShow(id); });
}

bool native_window_manager_call_original_hide(native_window_id_t id) {
  return nativeapi::capi::Call<bool>("native_window_manager_call_original_hide", false, [&]() -> bool { return nativeapi::WindowManager::GetInstance().CallOriginalHide(id); });
}

native_listener_id_t native_window_manager_add_listener(native_window_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::WindowEvent, native_window_event_t, to_c_window_event, free_c_window_event>(nativeapi::WindowManager::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_window_manager_add_listener_async(native_window_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::WindowEvent, native_window_event_t, to_c_window_event, free_c_window_event>(nativeapi::WindowManager::GetInstance(), callback, std::move(holder), [](const nativeapi::WindowEvent& event) -> std::shared_ptr<nativeapi::EventRequest> {
    std::shared_ptr<nativeapi::EventRequest> request;
    if (const auto* typed = dynamic_cast<const nativeapi::WindowCloseRequestedEvent*>(&event)) request = typed->GetRequest();
    return request;
  });
}

bool native_window_manager_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::WindowManager::GetInstance(), listener_id);
}

