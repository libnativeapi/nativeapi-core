// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "share_manager_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../image.h"
#include "image_c.h"
#include "../window.h"
#include "window_c.h"
#include "../share_manager.h"

void native_share_content_free(native_share_content_t* value) {
  if (!value) return;
  free_c_str(value->text);
  value->text = nullptr;
  free_c_str(value->url);
  value->url = nullptr;
  free_c_str(value->title);
  value->title = nullptr;
  nativeapi::HandleTable::GetInstance().Release(value->image); value->image = 0;
  native_string_list_free(&value->file_paths);
  free_c_str(value->mime_type);
  value->mime_type = nullptr;
  nativeapi::HandleTable::GetInstance().Release(value->parent_window); value->parent_window = 0;
}

void native_share_result_free(native_share_result_t* value) {
  if (!value) return;
  free_c_str(value->chosen_target);
  value->chosen_target = nullptr;
  free_c_str(value->error_message);
  value->error_message = nullptr;
}

bool native_share_manager_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_share_manager_is_supported", false, [&]() -> bool { return nativeapi::ShareManager::GetInstance().IsSupported(); });
}

void native_share_manager_share(native_share_content_t content, native_share_manager_share_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_share_manager_share", [&]() {
    nativeapi::ShareContent content_cpp = {};
    if (!try_to_cpp_share_content(content, content_cpp)) {
        return;
    }
    std::function<void(nativeapi::ShareResult)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](nativeapi::ShareResult arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_share_result_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_share_result_free(&value->arg0);
            delete value;
          });
          payload->arg0 = to_c_share_result(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(&payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::ShareManager::GetInstance().Share(content_cpp, callback_cpp);
  });
}

void native_share_manager_share_anchored(native_share_content_t content, native_rectangle_t anchor_rect, native_share_manager_share_anchored_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_share_manager_share_anchored", [&]() {
    nativeapi::ShareContent content_cpp = {};
    if (!try_to_cpp_share_content(content, content_cpp)) {
        return;
    }
    nativeapi::Rectangle anchor_rect_cpp = {};
    if (!try_to_cpp_rectangle(anchor_rect, anchor_rect_cpp)) {
        return;
    }
    std::function<void(nativeapi::ShareResult)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](nativeapi::ShareResult arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_share_result_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_share_result_free(&value->arg0);
            delete value;
          });
          payload->arg0 = to_c_share_result(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(&payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::ShareManager::GetInstance().ShareAnchored(content_cpp, anchor_rect_cpp, callback_cpp);
  });
}

