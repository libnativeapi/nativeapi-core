// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "web_auth_session_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../window.h"
#include "window_c.h"
#include "../web_auth_session.h"

void native_web_auth_result_free(native_web_auth_result_t* value) {
  if (!value) return;
  free_c_str(value->callback_url);
  value->callback_url = nullptr;
  free_c_str(value->error_message);
  value->error_message = nullptr;
}

native_web_auth_session_t native_web_auth_session_create(const char* auth_url, const char* callback_scheme) {
  return nativeapi::capi::Call<native_web_auth_session_t>("native_web_auth_session_create", 0, [&]() -> native_web_auth_session_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::WebAuthSession>(std::string(auth_url ? auth_url : ""), std::string(callback_scheme ? callback_scheme : ""))); });
}

bool native_web_auth_session_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_web_auth_session_is_supported", false, [&]() -> bool { return nativeapi::WebAuthSession::IsSupported(); });
}

bool native_web_auth_session_is_ephemeral_supported(void) {
  return nativeapi::capi::Call<bool>("native_web_auth_session_is_ephemeral_supported", false, [&]() -> bool { return nativeapi::WebAuthSession::IsEphemeralSupported(); });
}

char* native_web_auth_session_get_auth_url(native_web_auth_session_t web_auth_session) {
  return nativeapi::capi::WithHandle<nativeapi::WebAuthSession, char*>(web_auth_session, "native_web_auth_session_get_auth_url", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetAuthUrl()); });
}

char* native_web_auth_session_get_callback_scheme(native_web_auth_session_t web_auth_session) {
  return nativeapi::capi::WithHandle<nativeapi::WebAuthSession, char*>(web_auth_session, "native_web_auth_session_get_callback_scheme", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetCallbackScheme()); });
}

void native_web_auth_session_set_callback_https_target(native_web_auth_session_t web_auth_session, const char* host, const char* path) {
  nativeapi::capi::WithHandleVoid<nativeapi::WebAuthSession>(web_auth_session, "native_web_auth_session_set_callback_https_target", [&](const auto& self) { self->SetCallbackHttpsTarget(std::string(host ? host : ""), std::string(path ? path : "")); });
}

char* native_web_auth_session_get_callback_https_host(native_web_auth_session_t web_auth_session) {
  return nativeapi::capi::WithHandle<nativeapi::WebAuthSession, char*>(web_auth_session, "native_web_auth_session_get_callback_https_host", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetCallbackHttpsHost()); });
}

char* native_web_auth_session_get_callback_https_path(native_web_auth_session_t web_auth_session) {
  return nativeapi::capi::WithHandle<nativeapi::WebAuthSession, char*>(web_auth_session, "native_web_auth_session_get_callback_https_path", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetCallbackHttpsPath()); });
}

void native_web_auth_session_set_prefers_ephemeral(native_web_auth_session_t web_auth_session, bool is_ephemeral) {
  nativeapi::capi::WithHandleVoid<nativeapi::WebAuthSession>(web_auth_session, "native_web_auth_session_set_prefers_ephemeral", [&](const auto& self) { self->SetPrefersEphemeral(is_ephemeral); });
}

bool native_web_auth_session_is_prefers_ephemeral(native_web_auth_session_t web_auth_session) {
  return nativeapi::capi::WithHandle<nativeapi::WebAuthSession, bool>(web_auth_session, "native_web_auth_session_is_prefers_ephemeral", false, [&](const auto& self) -> bool { return self->IsPrefersEphemeral(); });
}

void native_web_auth_session_set_parent_window(native_web_auth_session_t web_auth_session, native_window_t window) {
  nativeapi::capi::WithHandleVoid<nativeapi::WebAuthSession>(web_auth_session, "native_web_auth_session_set_parent_window", [&](const auto& self) {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    self->SetParentWindow(window_cpp);
  });
}

native_window_t native_web_auth_session_get_parent_window(native_web_auth_session_t web_auth_session) {
  return nativeapi::capi::WithHandle<nativeapi::WebAuthSession, native_window_t>(web_auth_session, "native_web_auth_session_get_parent_window", 0, [&](const auto& self) -> native_window_t { return nativeapi::capi::Insert(self->GetParentWindow()); });
}

bool native_web_auth_session_is_active(native_web_auth_session_t web_auth_session) {
  return nativeapi::capi::WithHandle<nativeapi::WebAuthSession, bool>(web_auth_session, "native_web_auth_session_is_active", false, [&](const auto& self) -> bool { return self->IsActive(); });
}

bool native_web_auth_session_start(native_web_auth_session_t web_auth_session, native_web_auth_session_start_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  return nativeapi::capi::WithHandle<nativeapi::WebAuthSession, bool>(web_auth_session, "native_web_auth_session_start", false, [&](const auto& self) -> bool {
    std::function<void(nativeapi::WebAuthResult)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](nativeapi::WebAuthResult arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_web_auth_result_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_web_auth_result_free(&value->arg0);
            delete value;
          });
          payload->arg0 = to_c_web_auth_result(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(&payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    return self->Start(callback_cpp);
  });
}

void native_web_auth_session_cancel(native_web_auth_session_t web_auth_session) {
  nativeapi::capi::WithHandleVoid<nativeapi::WebAuthSession>(web_auth_session, "native_web_auth_session_cancel", [&](const auto& self) { self->Cancel(); });
}

void native_web_auth_session_free(native_web_auth_session_t web_auth_session) { nativeapi::capi::Release(web_auth_session); }

