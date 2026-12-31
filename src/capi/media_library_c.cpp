// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "media_library_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../image.h"
#include "image_c.h"
#include "../media_library.h"

void native_media_save_result_free(native_media_save_result_t* value) {
  if (!value) return;
  free_c_str(value->asset_uri);
  value->asset_uri = nullptr;
  free_c_str(value->error_message);
  value->error_message = nullptr;
}

bool native_media_library_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_media_library_is_supported", false, [&]() -> bool { return nativeapi::MediaLibrary::GetInstance().IsSupported(); });
}

void native_media_library_save_image(native_image_t image, const char* album_name, native_media_library_save_image_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_media_library_save_image", [&]() {
    auto image_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(image);
    std::function<void(nativeapi::MediaSaveResult)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](nativeapi::MediaSaveResult arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_media_save_result_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_media_save_result_free(&value->arg0);
            delete value;
          });
          payload->arg0 = to_c_media_save_result(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(&payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::MediaLibrary::GetInstance().SaveImage(image_cpp, std::string(album_name ? album_name : ""), callback_cpp);
  });
}

void native_media_library_save_image_file(const char* file_path, const char* album_name, native_media_library_save_image_file_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_media_library_save_image_file", [&]() {
    std::function<void(nativeapi::MediaSaveResult)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](nativeapi::MediaSaveResult arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_media_save_result_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_media_save_result_free(&value->arg0);
            delete value;
          });
          payload->arg0 = to_c_media_save_result(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(&payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::MediaLibrary::GetInstance().SaveImageFile(std::string(file_path ? file_path : ""), std::string(album_name ? album_name : ""), callback_cpp);
  });
}

void native_media_library_save_video_file(const char* file_path, const char* album_name, native_media_library_save_video_file_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_media_library_save_video_file", [&]() {
    std::function<void(nativeapi::MediaSaveResult)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](nativeapi::MediaSaveResult arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_media_save_result_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_media_save_result_free(&value->arg0);
            delete value;
          });
          payload->arg0 = to_c_media_save_result(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(&payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::MediaLibrary::GetInstance().SaveVideoFile(std::string(file_path ? file_path : ""), std::string(album_name ? album_name : ""), callback_cpp);
  });
}

