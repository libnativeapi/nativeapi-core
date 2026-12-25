// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "biometric_auth_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../biometric_auth.h"

void native_biometric_auth_options_free(native_biometric_auth_options_t* value) {
  if (!value) return;
  free_c_str(value->title);
  value->title = nullptr;
  free_c_str(value->subtitle);
  value->subtitle = nullptr;
  free_c_str(value->fallback_button_title);
  value->fallback_button_title = nullptr;
}

void native_biometric_auth_result_free(native_biometric_auth_result_t* value) {
  if (!value) return;
  free_c_str(value->error_message);
  value->error_message = nullptr;
}

void native_biometric_type_list_free(native_biometric_type_list_t* list) { nativeapi::capi::FreeEnumList(list); }

bool native_biometric_auth_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_biometric_auth_is_supported", false, [&]() -> bool { return nativeapi::BiometricAuth::GetInstance().IsSupported(); });
}

native_biometric_availability_t native_biometric_auth_get_availability(void) {
  return nativeapi::capi::Call<native_biometric_availability_t>("native_biometric_auth_get_availability", static_cast<native_biometric_availability_t>(NATIVE_BIOMETRIC_AVAILABILITY_UNKNOWN), [&]() -> native_biometric_availability_t { return to_c_biometric_availability(nativeapi::BiometricAuth::GetInstance().GetAvailability()); });
}

bool native_biometric_auth_is_device_credential_available(void) {
  return nativeapi::capi::Call<bool>("native_biometric_auth_is_device_credential_available", false, [&]() -> bool { return nativeapi::BiometricAuth::GetInstance().IsDeviceCredentialAvailable(); });
}

native_biometric_type_list_t native_biometric_auth_get_available_types(void) {
  return nativeapi::capi::Call<native_biometric_type_list_t>("native_biometric_auth_get_available_types", native_biometric_type_list_t{}, [&]() -> native_biometric_type_list_t { return to_c_BiometricType_list(nativeapi::BiometricAuth::GetInstance().GetAvailableTypes()); });
}

native_biometric_auth_request_id_t native_biometric_auth_authenticate(const char* reason, native_biometric_auth_options_t options, native_biometric_auth_authenticate_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  return nativeapi::capi::Call<native_biometric_auth_request_id_t>("native_biometric_auth_authenticate", 0, [&]() -> native_biometric_auth_request_id_t {
    nativeapi::BiometricAuthOptions options_cpp = {};
    if (!try_to_cpp_biometric_auth_options(options, options_cpp)) {
        return 0;
    }
    std::function<void(nativeapi::BiometricAuthResult)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](nativeapi::BiometricAuthResult arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_biometric_auth_result_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_biometric_auth_result_free(&value->arg0);
            delete value;
          });
          payload->arg0 = to_c_biometric_auth_result(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(&payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    return nativeapi::BiometricAuth::GetInstance().Authenticate(std::string(reason ? reason : ""), options_cpp, callback_cpp);
  });
}

bool native_biometric_auth_cancel_authentication(native_biometric_auth_request_id_t request_id) {
  return nativeapi::capi::Call<bool>("native_biometric_auth_cancel_authentication", false, [&]() -> bool { return nativeapi::BiometricAuth::GetInstance().CancelAuthentication(request_id); });
}

bool native_biometric_auth_is_authentication_pending(native_biometric_auth_request_id_t request_id) {
  return nativeapi::capi::Call<bool>("native_biometric_auth_is_authentication_pending", false, [&]() -> bool { return nativeapi::BiometricAuth::GetInstance().IsAuthenticationPending(request_id); });
}

