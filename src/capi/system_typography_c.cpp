// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "system_typography_c.h"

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
#include "event_delivery.h"
#include "../foundation/handle_table.h"
#include "../system_typography.h"

void native_system_font_info_free(native_system_font_info_t* value) {
  if (!value) {
    return;
  }
  free_c_str(value->family_name);
  value->family_name = nullptr;
}

void native_control_sizing_metrics_free(native_control_sizing_metrics_t* value) {
  if (!value) {
    return;
  }
}

void native_system_typography_snapshot_free(native_system_typography_snapshot_t* value) {
  if (!value) {
    return;
  }
  native_system_font_info_free(&value->body_font);
  native_system_font_info_free(&value->label_font);
  native_system_font_info_free(&value->monospace_font);
}

void native_control_size_list_free(native_control_size_list_t* list) {
  if (!list) {
    return;
  }
  std::free(list->values);
  list->values = nullptr;
  list->count = 0;
}

bool native_system_typography_is_supported(void) {
  try {
    return nativeapi::SystemTypography::GetInstance().IsSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_system_typography_is_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_system_typography_is_supported: unexpected exception");
    return false;
  }
}

native_system_typography_snapshot_t native_system_typography_get_snapshot(void) {
  try {
    const auto cpp_result = nativeapi::SystemTypography::GetInstance().GetSnapshot();
    return to_c_system_typography_snapshot(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_system_typography_get_snapshot: unexpected exception: " << e.what());
    native_system_typography_snapshot_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_system_typography_get_snapshot: unexpected exception");
    native_system_typography_snapshot_t result = {};
    return result;
  }
}

native_system_font_info_t native_system_typography_get_body_font(void) {
  try {
    const auto cpp_result = nativeapi::SystemTypography::GetInstance().GetBodyFont();
    return to_c_system_font_info(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_system_typography_get_body_font: unexpected exception: " << e.what());
    native_system_font_info_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_system_typography_get_body_font: unexpected exception");
    native_system_font_info_t result = {};
    return result;
  }
}

native_control_sizing_metrics_t native_system_typography_get_control_sizing(native_control_size_t size) {
  try {
    const auto cpp_result = nativeapi::SystemTypography::GetInstance().GetControlSizing(to_cpp_control_size(size));
    return to_c_control_sizing_metrics(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_system_typography_get_control_sizing: unexpected exception: " << e.what());
    native_control_sizing_metrics_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_system_typography_get_control_sizing: unexpected exception");
    native_control_sizing_metrics_t result = {};
    return result;
  }
}

native_control_size_list_t native_system_typography_get_supported_control_sizes(void) {
  try {
    const auto items = nativeapi::SystemTypography::GetInstance().GetSupportedControlSizes();
    return to_c_ControlSize_list(items);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_system_typography_get_supported_control_sizes: unexpected exception: " << e.what());
    native_control_size_list_t empty = {};
    return empty;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_system_typography_get_supported_control_sizes: unexpected exception");
    native_control_size_list_t empty = {};
    return empty;
  }
}

bool native_system_typography_refresh(void) {
  try {
    return nativeapi::SystemTypography::GetInstance().Refresh();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_system_typography_refresh: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_system_typography_refresh: unexpected exception");
    return false;
  }
}

native_listener_id_t native_system_typography_add_listener(native_system_typography_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) {
    return 0;
  }
  try {
    return static_cast<native_listener_id_t>(nativeapi::SystemTypography::GetInstance().AddListener<nativeapi::SystemTypographyEvent>(
        [callback, holder](const nativeapi::SystemTypographyEvent& event) {
          if (holder->revoked()) return;
          native_system_typography_event_t c_event = {};
          struct EventGuard {
            native_system_typography_event_t* value;
            ~EventGuard() { free_c_system_typography_event(value); }
          } guard{&c_event};
          if (!to_c_system_typography_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

native_listener_id_t native_system_typography_add_listener_async(native_system_typography_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) return 0;
  try {
    auto registration = std::make_shared<nativeapi::capi::EventDeliveryRegistration>(holder);
    return static_cast<native_listener_id_t>(nativeapi::detail::EventListenerDispatch::AddListener<nativeapi::SystemTypographyEvent>(nativeapi::SystemTypography::GetInstance(),
        [callback, registration](const nativeapi::SystemTypographyEvent& event) {
          if (registration->context->holder->revoked()) return;
          std::shared_ptr<nativeapi::EventRequest> request;
          auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
          native_event_delivery_t delivery = 0;
          try {
            auto payload = std::shared_ptr<native_system_typography_event_t>(new native_system_typography_event_t{}, [](native_system_typography_event_t* value) { free_c_system_typography_event(value); delete value; });
            if (!to_c_system_typography_event(event, payload.get())) { if (request) request->Cancel(); return; }
            auto* event_pointer = payload.get();
            auto lease = std::make_shared<nativeapi::capi::EventDelivery>(registration->context, std::move(payload), std::move(vote));
            delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
            callback(event_pointer, delivery, registration->context->holder->get());
          } catch (...) {
            if (request) request->Cancel();
            if (delivery) native_event_delivery_complete(delivery, false);
          }
        }, registration->context->active));
  } catch (...) {
    return 0;
  }
}

bool native_system_typography_remove_listener(native_listener_id_t listener_id) {
  try {
    return nativeapi::SystemTypography::GetInstance().RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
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
}

