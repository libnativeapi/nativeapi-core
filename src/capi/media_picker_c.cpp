// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "media_picker_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../image.h"
#include "image_c.h"
#include "../media_picker.h"

void native_media_pick_options_free(native_media_pick_options_t* value) { (void)value; }

void native_camera_capture_options_free(native_camera_capture_options_t* value) { (void)value; }

void native_camera_capture_result_free(native_camera_capture_result_t* value) {
  if (!value) return;
  nativeapi::HandleTable::GetInstance().Release(value->asset); value->asset = 0;
  free_c_str(value->error_message);
  value->error_message = nullptr;
}

native_media_type_t native_media_asset_get_media_type(native_media_asset_t media_asset) {
  return nativeapi::capi::WithHandle<nativeapi::MediaAsset, native_media_type_t>(media_asset, "native_media_asset_get_media_type", static_cast<native_media_type_t>(NATIVE_MEDIA_TYPE_UNKNOWN), [&](const auto& self) -> native_media_type_t { return to_c_media_type(self->GetMediaType()); });
}

char* native_media_asset_get_source_uri(native_media_asset_t media_asset) {
  return nativeapi::capi::WithHandle<nativeapi::MediaAsset, char*>(media_asset, "native_media_asset_get_source_uri", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetSourceUri()); });
}

char* native_media_asset_get_local_path(native_media_asset_t media_asset) {
  return nativeapi::capi::WithHandle<nativeapi::MediaAsset, char*>(media_asset, "native_media_asset_get_local_path", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetLocalPath()); });
}

char* native_media_asset_get_file_name(native_media_asset_t media_asset) {
  return nativeapi::capi::WithHandle<nativeapi::MediaAsset, char*>(media_asset, "native_media_asset_get_file_name", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetFileName()); });
}

char* native_media_asset_get_mime_type(native_media_asset_t media_asset) {
  return nativeapi::capi::WithHandle<nativeapi::MediaAsset, char*>(media_asset, "native_media_asset_get_mime_type", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetMimeType()); });
}

long long native_media_asset_get_byte_size(native_media_asset_t media_asset) {
  return nativeapi::capi::WithHandle<nativeapi::MediaAsset, long long>(media_asset, "native_media_asset_get_byte_size", 0, [&](const auto& self) -> long long { return self->GetByteSize(); });
}

native_size_t native_media_asset_get_pixel_size(native_media_asset_t media_asset) {
  return nativeapi::capi::WithHandle<nativeapi::MediaAsset, native_size_t>(media_asset, "native_media_asset_get_pixel_size", native_size_t{}, [&](const auto& self) -> native_size_t { return to_c_size(self->GetPixelSize()); });
}

double native_media_asset_get_duration(native_media_asset_t media_asset) {
  return nativeapi::capi::WithHandle<nativeapi::MediaAsset, double>(media_asset, "native_media_asset_get_duration", 0, [&](const auto& self) -> double { return self->GetDuration(); });
}

char* native_media_asset_get_paired_video_local_path(native_media_asset_t media_asset) {
  return nativeapi::capi::WithHandle<nativeapi::MediaAsset, char*>(media_asset, "native_media_asset_get_paired_video_local_path", nullptr, [&](const auto& self) -> char* { return nativeapi::capi::OptionalToCStr(self->GetPairedVideoLocalPath()); });
}

void native_media_asset_load_thumbnail(native_media_asset_t media_asset, int max_dimension_px, native_media_asset_load_thumbnail_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::MediaAsset>(media_asset, "native_media_asset_load_thumbnail", [&](const auto& self) {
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
    self->LoadThumbnail(max_dimension_px, callback_cpp);
  });
}

bool native_media_asset_release_local_copy(native_media_asset_t media_asset) {
  return nativeapi::capi::WithHandle<nativeapi::MediaAsset, bool>(media_asset, "native_media_asset_release_local_copy", false, [&](const auto& self) -> bool { return self->ReleaseLocalCopy(); });
}

void native_media_asset_free(native_media_asset_t media_asset) { nativeapi::capi::Release(media_asset); }
void native_media_asset_list_free(native_media_asset_list_t* list) { nativeapi::capi::FreeHandleList<native_media_asset_list_t, native_media_asset_t, &native_media_asset_list_t::media_assets>(list); }
void native_media_asset_list_release(native_media_asset_list_t* list) { nativeapi::capi::ReleaseHandleList<native_media_asset_list_t, native_media_asset_t, &native_media_asset_list_t::media_assets>(list); }

native_media_pick_status_t native_media_pick_session_get_status(native_media_pick_session_t media_pick_session) {
  return nativeapi::capi::WithHandle<nativeapi::MediaPickSession, native_media_pick_status_t>(media_pick_session, "native_media_pick_session_get_status", static_cast<native_media_pick_status_t>(NATIVE_MEDIA_PICK_STATUS_OK), [&](const auto& self) -> native_media_pick_status_t { return to_c_media_pick_status(self->GetStatus()); });
}

char* native_media_pick_session_get_error_message(native_media_pick_session_t media_pick_session) {
  return nativeapi::capi::WithHandle<nativeapi::MediaPickSession, char*>(media_pick_session, "native_media_pick_session_get_error_message", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetErrorMessage()); });
}

native_media_asset_list_t native_media_pick_session_get_assets(native_media_pick_session_t media_pick_session) {
  return nativeapi::capi::WithHandle<nativeapi::MediaPickSession, native_media_asset_list_t>(media_pick_session, "native_media_pick_session_get_assets", native_media_asset_list_t{}, [&](const auto& self) -> native_media_asset_list_t { return nativeapi::capi::MakeSharedHandleList<native_media_asset_list_t, native_media_asset_t, &native_media_asset_list_t::media_assets>(self->GetAssets()); });
}

void native_media_pick_session_free(native_media_pick_session_t media_pick_session) { nativeapi::capi::Release(media_pick_session); }

bool native_media_picker_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_media_picker_is_supported", false, [&]() -> bool { return nativeapi::MediaPicker::GetInstance().IsSupported(); });
}

bool native_media_picker_is_camera_supported(void) {
  return nativeapi::capi::Call<bool>("native_media_picker_is_camera_supported", false, [&]() -> bool { return nativeapi::MediaPicker::GetInstance().IsCameraSupported(); });
}

void native_media_picker_pick_media(native_media_pick_options_t options, native_media_picker_pick_media_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_media_picker_pick_media", [&]() {
    nativeapi::MediaPickOptions options_cpp = {};
    if (!try_to_cpp_media_pick_options(options, options_cpp)) {
        return;
    }
    std::function<void(std::shared_ptr<nativeapi::MediaPickSession>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](std::shared_ptr<nativeapi::MediaPickSession> arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_media_pick_session_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            nativeapi::HandleTable::GetInstance().Release(value->arg0); value->arg0 = 0;
            delete value;
          });
          payload->arg0 = nativeapi::HandleTable::GetInstance().Insert(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::MediaPicker::GetInstance().PickMedia(options_cpp, callback_cpp);
  });
}

void native_media_picker_capture_from_camera(native_camera_capture_options_t options, native_media_picker_capture_from_camera_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_media_picker_capture_from_camera", [&]() {
    nativeapi::CameraCaptureOptions options_cpp = {};
    if (!try_to_cpp_camera_capture_options(options, options_cpp)) {
        return;
    }
    std::function<void(nativeapi::CameraCaptureResult)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](nativeapi::CameraCaptureResult arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_camera_capture_result_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_camera_capture_result_free(&value->arg0);
            delete value;
          });
          payload->arg0 = to_c_camera_capture_result(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(&payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::MediaPicker::GetInstance().CaptureFromCamera(options_cpp, callback_cpp);
  });
}

