// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "protocol_handler_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../protocol_handler.h"

bool native_protocol_handler_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_protocol_handler_is_supported", false, [&]() -> bool { return nativeapi::ProtocolHandler::GetInstance().IsSupported(); });
}

bool native_protocol_handler_register(const char* scheme) {
  return nativeapi::capi::Call<bool>("native_protocol_handler_register", false, [&]() -> bool { return nativeapi::ProtocolHandler::GetInstance().Register(std::string(scheme ? scheme : "")); });
}

char* native_protocol_handler_get_initial_url(void) {
  return nativeapi::capi::Call<char*>("native_protocol_handler_get_initial_url", nullptr, [&]() -> char* { return nativeapi::capi::OptionalToCStr(nativeapi::ProtocolHandler::GetInstance().GetInitialUrl()); });
}

native_listener_id_t native_protocol_handler_add_listener(native_protocol_handler_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::ProtocolHandlerEvent, native_protocol_handler_event_t, to_c_protocol_handler_event, free_c_protocol_handler_event>(nativeapi::ProtocolHandler::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_protocol_handler_add_listener_async(native_protocol_handler_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::ProtocolHandlerEvent, native_protocol_handler_event_t, to_c_protocol_handler_event, free_c_protocol_handler_event>(nativeapi::ProtocolHandler::GetInstance(), callback, std::move(holder), [](const nativeapi::ProtocolHandlerEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_protocol_handler_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::ProtocolHandler::GetInstance(), listener_id);
}

bool to_c_protocol_handler_event(const nativeapi::ProtocolHandlerEvent& event, native_protocol_handler_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_protocol_handler_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::ProtocolUrlReceivedEvent*>(&event)) {
    out->type = NATIVE_PROTOCOL_HANDLER_EVENT_TYPE_PROTOCOL_URL_RECEIVED;
    out->data.protocol_url_received.url = to_c_str(typed->GetUrl());
    return true;
  }
  return false;
}

void free_c_protocol_handler_event(native_protocol_handler_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_PROTOCOL_HANDLER_EVENT_TYPE_PROTOCOL_URL_RECEIVED) {
    free_c_str(value->data.protocol_url_received.url);
    value->data.protocol_url_received.url = nullptr;
  }
}

