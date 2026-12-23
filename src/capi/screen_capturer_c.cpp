// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "screen_capturer_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../image.h"
#include "image_c.h"
#include "../capture_source.h"
#include "capture_source_c.h"
#include "../window.h"
#include "window_c.h"
#include "../screen_capturer.h"

void native_capture_source_selection_options_free(native_capture_source_selection_options_t* value) {
  if (!value) return;
  nativeapi::HandleTable::GetInstance().Release(value->parent_window); value->parent_window = 0;
}

void native_screen_capture_options_free(native_screen_capture_options_t* value) {
  if (!value) return;
  native_rectangle_free(&value->crop);
}

bool native_screen_capturer_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_screen_capturer_is_supported", false, [&]() -> bool { return nativeapi::ScreenCapturer::IsSupported(); });
}

bool native_screen_capturer_has_permission(void) {
  return nativeapi::capi::Call<bool>("native_screen_capturer_has_permission", false, [&]() -> bool { return nativeapi::ScreenCapturer::HasPermission(); });
}

bool native_screen_capturer_request_permission(void) {
  return nativeapi::capi::Call<bool>("native_screen_capturer_request_permission", false, [&]() -> bool { return nativeapi::ScreenCapturer::RequestPermission(); });
}

bool native_screen_capturer_open_permission_settings(void) {
  return nativeapi::capi::Call<bool>("native_screen_capturer_open_permission_settings", false, [&]() -> bool { return nativeapi::ScreenCapturer::OpenPermissionSettings(); });
}

bool native_screen_capturer_is_source_selection_supported(void) {
  return nativeapi::capi::Call<bool>("native_screen_capturer_is_source_selection_supported", false, [&]() -> bool { return nativeapi::ScreenCapturer::IsSourceSelectionSupported(); });
}

bool native_screen_capturer_is_direct_capture_supported(native_capture_source_type_t type) {
  return nativeapi::capi::Call<bool>("native_screen_capturer_is_direct_capture_supported", false, [&]() -> bool { return nativeapi::ScreenCapturer::IsDirectCaptureSupported(to_cpp_capture_source_type(type)); });
}

void native_screen_capturer_select_source(native_capture_source_selection_options_t options, native_screen_capturer_select_source_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_screen_capturer_select_source", [&]() {
    nativeapi::CaptureSourceSelectionOptions options_cpp = {};
    if (!try_to_cpp_capture_source_selection_options(options, options_cpp)) {
        return;
    }
    std::function<void(bool, std::shared_ptr<nativeapi::CaptureSource>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::shared_ptr<nativeapi::CaptureSource> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            native_capture_source_t arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            nativeapi::HandleTable::GetInstance().Release(value->arg1); value->arg1 = 0;
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = nativeapi::HandleTable::GetInstance().Insert(arg1);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::ScreenCapturer::SelectSource(options_cpp, callback_cpp);
  });
}

void native_screen_capturer_capture(native_capture_source_t source, native_screen_capture_options_t options, native_screen_capturer_capture_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_screen_capturer_capture", [&]() {
    auto source_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::CaptureSource>(source);
    nativeapi::ScreenCaptureOptions options_cpp = {};
    if (!try_to_cpp_screen_capture_options(options, options_cpp)) {
        return;
    }
    std::function<void(bool, std::shared_ptr<nativeapi::Image>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::shared_ptr<nativeapi::Image> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            native_image_t arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            nativeapi::HandleTable::GetInstance().Release(value->arg1); value->arg1 = 0;
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = nativeapi::HandleTable::GetInstance().Insert(arg1);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::ScreenCapturer::Capture(source_cpp, options_cpp, callback_cpp);
  });
}

