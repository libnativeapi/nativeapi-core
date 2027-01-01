// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "system_typography_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../system_typography.h"

void native_system_font_info_free(native_system_font_info_t* value) {
  if (!value) return;
  free_c_str(value->family_name);
  value->family_name = nullptr;
}

void native_control_sizing_metrics_free(native_control_sizing_metrics_t* value) { (void)value; }

void native_system_typography_snapshot_free(native_system_typography_snapshot_t* value) {
  if (!value) return;
  native_system_font_info_free(&value->body_font);
  native_system_font_info_free(&value->label_font);
  native_system_font_info_free(&value->monospace_font);
}

void native_control_size_list_free(native_control_size_list_t* list) { nativeapi::capi::FreeEnumList(list); }

bool native_system_typography_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_system_typography_is_supported", false, [&]() -> bool { return nativeapi::SystemTypography::GetInstance().IsSupported(); });
}

native_system_typography_snapshot_t native_system_typography_get_snapshot(void) {
  return nativeapi::capi::Call<native_system_typography_snapshot_t>("native_system_typography_get_snapshot", native_system_typography_snapshot_t{}, [&]() -> native_system_typography_snapshot_t { return to_c_system_typography_snapshot(nativeapi::SystemTypography::GetInstance().GetSnapshot()); });
}

native_system_font_info_t native_system_typography_get_body_font(void) {
  return nativeapi::capi::Call<native_system_font_info_t>("native_system_typography_get_body_font", native_system_font_info_t{}, [&]() -> native_system_font_info_t { return to_c_system_font_info(nativeapi::SystemTypography::GetInstance().GetBodyFont()); });
}

native_control_sizing_metrics_t native_system_typography_get_control_sizing(native_control_size_t size) {
  return nativeapi::capi::Call<native_control_sizing_metrics_t>("native_system_typography_get_control_sizing", native_control_sizing_metrics_t{}, [&]() -> native_control_sizing_metrics_t { return to_c_control_sizing_metrics(nativeapi::SystemTypography::GetInstance().GetControlSizing(to_cpp_control_size(size))); });
}

native_control_size_list_t native_system_typography_get_supported_control_sizes(void) {
  return nativeapi::capi::Call<native_control_size_list_t>("native_system_typography_get_supported_control_sizes", native_control_size_list_t{}, [&]() -> native_control_size_list_t { return to_c_ControlSize_list(nativeapi::SystemTypography::GetInstance().GetSupportedControlSizes()); });
}

bool native_system_typography_refresh(void) {
  return nativeapi::capi::Call<bool>("native_system_typography_refresh", false, [&]() -> bool { return nativeapi::SystemTypography::GetInstance().Refresh(); });
}

native_listener_id_t native_system_typography_add_listener(native_system_typography_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::SystemTypographyEvent, native_system_typography_event_t, to_c_system_typography_event, free_c_system_typography_event>(nativeapi::SystemTypography::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_system_typography_add_listener_async(native_system_typography_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::SystemTypographyEvent, native_system_typography_event_t, to_c_system_typography_event, free_c_system_typography_event>(nativeapi::SystemTypography::GetInstance(), callback, std::move(holder), [](const nativeapi::SystemTypographyEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_system_typography_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::SystemTypography::GetInstance(), listener_id);
}

bool to_c_system_typography_event(const nativeapi::SystemTypographyEvent& event, native_system_typography_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_system_typography_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::SystemTypographyChangedEvent*>(&event)) {
    out->type = NATIVE_SYSTEM_TYPOGRAPHY_EVENT_TYPE_CHANGED;
    out->data.changed.snapshot = to_c_system_typography_snapshot(typed->GetSnapshot());
    return true;
  }
  return false;
}

void free_c_system_typography_event(native_system_typography_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_SYSTEM_TYPOGRAPHY_EVENT_TYPE_CHANGED) {
    native_system_typography_snapshot_free(&value->data.changed.snapshot);
  }
}

