// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "system_colors_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/color.h"
#include "color_c.h"
#include "../window.h"
#include "window_c.h"
#include "../system_colors.h"

void native_system_color_entry_free(native_system_color_entry_t* value) {
  if (!value) return;
  native_color_free(&value->color);
}

native_system_color_entry_t native_system_colors_snapshot_get_color(native_system_colors_snapshot_t system_colors_snapshot, native_system_color_role_t role) {
  return nativeapi::capi::Call<native_system_color_entry_t>("native_system_colors_snapshot_get_color", native_system_color_entry_t{}, [&]() -> native_system_color_entry_t {
    const auto self = to_cpp_system_colors_snapshot(system_colors_snapshot);
    return to_c_system_color_entry(self.GetColor(to_cpp_system_color_role(role)));
  });
}

void native_system_colors_snapshot_free(native_system_colors_snapshot_t* value) {
  if (!value) return;
  native_system_color_entry_free(&value->primary_text);
  native_system_color_entry_free(&value->secondary_text);
  native_system_color_entry_free(&value->disabled_text);
  native_system_color_entry_free(&value->window_background);
  native_system_color_entry_free(&value->control_background);
  native_system_color_entry_free(&value->separator);
  native_system_color_entry_free(&value->accent);
  native_system_color_entry_free(&value->selected_background);
  native_system_color_entry_free(&value->selected_text);
  native_system_color_entry_free(&value->unfocused_selected_background);
  native_system_color_entry_free(&value->unfocused_selected_text);
  native_system_color_entry_free(&value->focus_ring);
}

bool native_system_colors_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_system_colors_is_supported", false, [&]() -> bool { return nativeapi::SystemColors::GetInstance().IsSupported(); });
}

bool native_system_colors_is_backend_supported(native_system_color_backend_t backend) {
  return nativeapi::capi::Call<bool>("native_system_colors_is_backend_supported", false, [&]() -> bool { return nativeapi::SystemColors::GetInstance().IsBackendSupported(to_cpp_system_color_backend(backend)); });
}

bool native_system_colors_is_per_window_appearance_supported(native_system_color_backend_t backend) {
  return nativeapi::capi::Call<bool>("native_system_colors_is_per_window_appearance_supported", false, [&]() -> bool { return nativeapi::SystemColors::GetInstance().IsPerWindowAppearanceSupported(to_cpp_system_color_backend(backend)); });
}

native_system_colors_snapshot_t native_system_colors_get_system_snapshot(native_system_color_backend_t backend) {
  return nativeapi::capi::Call<native_system_colors_snapshot_t>("native_system_colors_get_system_snapshot", native_system_colors_snapshot_t{}, [&]() -> native_system_colors_snapshot_t { return to_c_system_colors_snapshot(nativeapi::SystemColors::GetInstance().GetSystemSnapshot(to_cpp_system_color_backend(backend))); });
}

native_system_colors_snapshot_t native_system_colors_get_window_snapshot(native_window_t window, native_system_color_backend_t backend) {
  return nativeapi::capi::Call<native_system_colors_snapshot_t>("native_system_colors_get_window_snapshot", native_system_colors_snapshot_t{}, [&]() -> native_system_colors_snapshot_t {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    return to_c_system_colors_snapshot(nativeapi::SystemColors::GetInstance().GetWindowSnapshot(window_cpp, to_cpp_system_color_backend(backend)));
  });
}

native_system_color_entry_t native_system_colors_get_system_color(native_system_color_role_t role, native_system_color_backend_t backend) {
  return nativeapi::capi::Call<native_system_color_entry_t>("native_system_colors_get_system_color", native_system_color_entry_t{}, [&]() -> native_system_color_entry_t { return to_c_system_color_entry(nativeapi::SystemColors::GetInstance().GetSystemColor(to_cpp_system_color_role(role), to_cpp_system_color_backend(backend))); });
}

native_system_color_entry_t native_system_colors_get_window_color(native_window_t window, native_system_color_role_t role, native_system_color_backend_t backend) {
  return nativeapi::capi::Call<native_system_color_entry_t>("native_system_colors_get_window_color", native_system_color_entry_t{}, [&]() -> native_system_color_entry_t {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    return to_c_system_color_entry(nativeapi::SystemColors::GetInstance().GetWindowColor(window_cpp, to_cpp_system_color_role(role), to_cpp_system_color_backend(backend)));
  });
}

bool native_system_colors_observe_window(native_window_t window, native_system_color_backend_t backend) {
  return nativeapi::capi::Call<bool>("native_system_colors_observe_window", false, [&]() -> bool {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    return nativeapi::SystemColors::GetInstance().ObserveWindow(window_cpp, to_cpp_system_color_backend(backend));
  });
}

bool native_system_colors_unobserve_window(native_window_id_t window_id) {
  return nativeapi::capi::Call<bool>("native_system_colors_unobserve_window", false, [&]() -> bool { return nativeapi::SystemColors::GetInstance().UnobserveWindow(window_id); });
}

bool native_system_colors_is_observing_window(native_window_id_t window_id) {
  return nativeapi::capi::Call<bool>("native_system_colors_is_observing_window", false, [&]() -> bool { return nativeapi::SystemColors::GetInstance().IsObservingWindow(window_id); });
}

bool native_system_colors_refresh(void) {
  return nativeapi::capi::Call<bool>("native_system_colors_refresh", false, [&]() -> bool { return nativeapi::SystemColors::GetInstance().Refresh(); });
}

bool native_system_colors_refresh_window(native_window_t window, native_system_color_backend_t backend) {
  return nativeapi::capi::Call<bool>("native_system_colors_refresh_window", false, [&]() -> bool {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    return nativeapi::SystemColors::GetInstance().RefreshWindow(window_cpp, to_cpp_system_color_backend(backend));
  });
}

native_listener_id_t native_system_colors_add_listener(native_system_colors_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::SystemColorsEvent, native_system_colors_event_t, to_c_system_colors_event, free_c_system_colors_event>(nativeapi::SystemColors::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_system_colors_add_listener_async(native_system_colors_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::SystemColorsEvent, native_system_colors_event_t, to_c_system_colors_event, free_c_system_colors_event>(nativeapi::SystemColors::GetInstance(), callback, std::move(holder), [](const nativeapi::SystemColorsEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_system_colors_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::SystemColors::GetInstance(), listener_id);
}

bool to_c_system_colors_event(const nativeapi::SystemColorsEvent& event, native_system_colors_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_system_colors_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::SystemColorsChangedEvent*>(&event)) {
    out->type = NATIVE_SYSTEM_COLORS_EVENT_TYPE_CHANGED;
    out->data.changed.window_id = typed->GetWindowId();
    out->data.changed.change_reason = to_c_system_color_change_reason(typed->GetChangeReason());
    out->data.changed.snapshot = to_c_system_colors_snapshot(typed->GetSnapshot());
    return true;
  }
  return false;
}

void free_c_system_colors_event(native_system_colors_event_t* value) {
  if (!value) {
    return;
  }
}

