// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "http_client_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../http_client.h"

void native_http_request_options_free(native_http_request_options_t* value) {
  if (!value) return;
  native_string_map_free(&value->headers);
}

void native_http_response_free(native_http_response_t* value) {
  if (!value) return;
  native_string_map_free(&value->headers);
  free_native_bytes(value->body);
  value->body = {nullptr, 0};
  free_c_str(value->error_message);
  value->error_message = nullptr;
}

native_http_client_t native_http_client_create(void) {
  return nativeapi::capi::Call<native_http_client_t>("native_http_client_create", 0, [&]() -> native_http_client_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::HttpClient>()); });
}

bool native_http_client_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_http_client_is_supported", false, [&]() -> bool { return nativeapi::HttpClient::IsSupported(); });
}

native_http_client_id_t native_http_client_get_id(native_http_client_t http_client) {
  return nativeapi::capi::WithHandle<nativeapi::HttpClient, native_http_client_id_t>(http_client, "native_http_client_get_id", 0, [&](const auto& self) -> native_http_client_id_t { return self->GetId(); });
}

bool native_http_client_start(native_http_client_t http_client, const char* url, native_http_request_options_t options) {
  return nativeapi::capi::WithHandle<nativeapi::HttpClient, bool>(http_client, "native_http_client_start", false, [&](const auto& self) -> bool {
    nativeapi::HttpRequestOptions options_cpp = {};
    if (!try_to_cpp_http_request_options(options, options_cpp)) {
        return false;
    }
    return self->Start(std::string(url ? url : ""), options_cpp);
  });
}

void native_http_client_cancel(native_http_client_t http_client) {
  nativeapi::capi::WithHandleVoid<nativeapi::HttpClient>(http_client, "native_http_client_cancel", [&](const auto& self) { self->Cancel(); });
}

bool native_http_client_is_active(native_http_client_t http_client) {
  return nativeapi::capi::WithHandle<nativeapi::HttpClient, bool>(http_client, "native_http_client_is_active", false, [&](const auto& self) -> bool { return self->IsActive(); });
}

char* native_http_client_get_url(native_http_client_t http_client) {
  return nativeapi::capi::WithHandle<nativeapi::HttpClient, char*>(http_client, "native_http_client_get_url", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetUrl()); });
}

void native_http_client_free(native_http_client_t http_client) { nativeapi::capi::Release(http_client); }

native_listener_id_t native_http_client_add_listener(native_http_client_t http_client, native_http_client_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::HttpClient>(http_client);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::HttpClientEvent, native_http_client_event_t, to_c_http_client_event, free_c_http_client_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_http_client_add_listener_async(native_http_client_t http_client, native_http_client_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::HttpClient>(http_client);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::HttpClientEvent, native_http_client_event_t, to_c_http_client_event, free_c_http_client_event>(*self, callback, std::move(holder), [](const nativeapi::HttpClientEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_http_client_remove_listener(native_http_client_t http_client, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::HttpClient>(http_client);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool to_c_http_client_event(const nativeapi::HttpClientEvent& event, native_http_client_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_http_client_event_t{};
  out->client_id = event.GetClientId();
  if (const auto* typed = dynamic_cast<const nativeapi::HttpClientProgressEvent*>(&event)) {
    out->type = NATIVE_HTTP_CLIENT_EVENT_TYPE_PROGRESS;
    out->data.progress.bytes_received = typed->GetBytesReceived();
    out->data.progress.content_length = typed->GetContentLength();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::HttpClientResponseEvent*>(&event)) {
    out->type = NATIVE_HTTP_CLIENT_EVENT_TYPE_RESPONSE;
    out->data.response.status_code = typed->GetStatusCode();
    out->data.response.headers = to_c_string_map(typed->GetHeaders());
    out->data.response.body = to_c_bytes(typed->GetBody());
    out->data.response.content_length = typed->GetContentLength();
    out->data.response.bytes_received = typed->GetBytesReceived();
    out->data.response.error = to_c_http_error_code(typed->GetError());
    out->data.response.error_message = to_c_str(typed->GetErrorMessage());
    out->data.response.response = to_c_http_response(typed->GetResponse());
    return true;
  }
  return false;
}

void free_c_http_client_event(native_http_client_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_HTTP_CLIENT_EVENT_TYPE_RESPONSE) {
    native_string_map_free(&value->data.response.headers);
    free_native_bytes(value->data.response.body);
    value->data.response.body = {nullptr, 0};
    free_c_str(value->data.response.error_message);
    value->data.response.error_message = nullptr;
    native_http_response_free(&value->data.response.response);
  }
}

