// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "url_opener_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../url_opener.h"

void native_url_open_result_free(native_url_open_result_t* value) {
  if (!value) return;
  free_c_str(value->error_message);
  value->error_message = nullptr;
}

bool native_url_opener_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_url_opener_is_supported", false, [&]() -> bool { return nativeapi::UrlOpener::GetInstance().IsSupported(); });
}

bool native_url_opener_can_open(const char* url) {
  return nativeapi::capi::Call<bool>("native_url_opener_can_open", false, [&]() -> bool { return nativeapi::UrlOpener::GetInstance().CanOpen(std::string(url ? url : "")); });
}

native_url_open_result_t native_url_opener_open(const char* url) {
  return nativeapi::capi::Call<native_url_open_result_t>("native_url_opener_open", native_url_open_result_t{}, [&]() -> native_url_open_result_t { return to_c_url_open_result(nativeapi::UrlOpener::GetInstance().Open(std::string(url ? url : ""))); });
}

void native_url_opener_open_async(const char* url, native_url_opener_open_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_url_opener_open_async", [&]() {
    std::function<void(nativeapi::UrlOpenResult)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](nativeapi::UrlOpenResult arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_url_open_result_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_url_open_result_free(&value->arg0);
            delete value;
          });
          payload->arg0 = to_c_url_open_result(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(&payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::UrlOpener::GetInstance().OpenAsync(std::string(url ? url : ""), callback_cpp);
  });
}

