// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "permission_manager_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../permission_manager.h"

void native_permission_request_item_free(native_permission_request_item_t* value) { (void)value; }

void native_permission_result_free(native_permission_result_t* value) {
  if (!value) return;
  free_c_str(value->error_message);
  value->error_message = nullptr;
}

void native_permission_list_free(native_permission_list_t* list) { nativeapi::capi::FreeEnumList(list); }
void native_permission_status_list_free(native_permission_status_list_t* list) { nativeapi::capi::FreeEnumList(list); }

native_permission_list_t native_permission_batch_result_get_permissions(native_permission_batch_result_t permission_batch_result) {
  return nativeapi::capi::WithHandle<nativeapi::PermissionBatchResult, native_permission_list_t>(permission_batch_result, "native_permission_batch_result_get_permissions", native_permission_list_t{}, [&](const auto& self) -> native_permission_list_t { return to_c_Permission_list(self->GetPermissions()); });
}

native_permission_status_list_t native_permission_batch_result_get_statuses(native_permission_batch_result_t permission_batch_result) {
  return nativeapi::capi::WithHandle<nativeapi::PermissionBatchResult, native_permission_status_list_t>(permission_batch_result, "native_permission_batch_result_get_statuses", native_permission_status_list_t{}, [&](const auto& self) -> native_permission_status_list_t { return to_c_PermissionStatus_list(self->GetStatuses()); });
}

native_permission_status_t native_permission_batch_result_get_status_for(native_permission_batch_result_t permission_batch_result, native_permission_t permission) {
  return nativeapi::capi::WithHandle<nativeapi::PermissionBatchResult, native_permission_status_t>(permission_batch_result, "native_permission_batch_result_get_status_for", static_cast<native_permission_status_t>(NATIVE_PERMISSION_STATUS_NOT_DETERMINED), [&](const auto& self) -> native_permission_status_t { return to_c_permission_status(self->GetStatusFor(to_cpp_permission(permission))); });
}

bool native_permission_batch_result_is_all_granted(native_permission_batch_result_t permission_batch_result) {
  return nativeapi::capi::WithHandle<nativeapi::PermissionBatchResult, bool>(permission_batch_result, "native_permission_batch_result_is_all_granted", false, [&](const auto& self) -> bool { return self->IsAllGranted(); });
}

char* native_permission_batch_result_get_error_message(native_permission_batch_result_t permission_batch_result) {
  return nativeapi::capi::WithHandle<nativeapi::PermissionBatchResult, char*>(permission_batch_result, "native_permission_batch_result_get_error_message", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetErrorMessage()); });
}

void native_permission_batch_result_free(native_permission_batch_result_t permission_batch_result) { nativeapi::capi::Release(permission_batch_result); }

bool native_permission_manager_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_permission_manager_is_supported", false, [&]() -> bool { return nativeapi::PermissionManager::GetInstance().IsSupported(); });
}

bool native_permission_manager_is_permission_supported(native_permission_t permission) {
  return nativeapi::capi::Call<bool>("native_permission_manager_is_permission_supported", false, [&]() -> bool { return nativeapi::PermissionManager::GetInstance().IsPermissionSupported(to_cpp_permission(permission)); });
}

native_permission_status_t native_permission_manager_get_status(native_permission_t permission) {
  return nativeapi::capi::Call<native_permission_status_t>("native_permission_manager_get_status", static_cast<native_permission_status_t>(NATIVE_PERMISSION_STATUS_NOT_DETERMINED), [&]() -> native_permission_status_t { return to_c_permission_status(nativeapi::PermissionManager::GetInstance().GetStatus(to_cpp_permission(permission))); });
}

bool native_permission_manager_is_rationale_recommended(native_permission_t permission) {
  return nativeapi::capi::Call<bool>("native_permission_manager_is_rationale_recommended", false, [&]() -> bool { return nativeapi::PermissionManager::GetInstance().IsRationaleRecommended(to_cpp_permission(permission)); });
}

void native_permission_manager_request(native_permission_t permission, native_permission_manager_request_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_permission_manager_request", [&]() {
    std::function<void(nativeapi::PermissionResult)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](nativeapi::PermissionResult arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_permission_result_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_permission_result_free(&value->arg0);
            delete value;
          });
          payload->arg0 = to_c_permission_result(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(&payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::PermissionManager::GetInstance().Request(to_cpp_permission(permission), callback_cpp);
  });
}

void native_permission_manager_request_multiple(const native_permission_request_item_t* items, size_t items_count, native_permission_manager_request_multiple_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_permission_manager_request_multiple", [&]() {
    if (items_count > 0 && !items) {
        return;
    }
    std::vector<nativeapi::PermissionRequestItem> items_cpp;
    items_cpp.reserve(items_count);
    for (size_t i = 0; i < items_count; ++i) {
      items_cpp.emplace_back();
      if (!try_to_cpp_permission_request_item(items[i], items_cpp.back())) {
          return;
      }
    }
    std::function<void(std::shared_ptr<nativeapi::PermissionBatchResult>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](std::shared_ptr<nativeapi::PermissionBatchResult> arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_permission_batch_result_t arg0{};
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
    nativeapi::PermissionManager::GetInstance().RequestMultiple(items_cpp, callback_cpp);
  });
}

void native_permission_manager_open_app_settings_async(native_permission_manager_open_app_settings_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_permission_manager_open_app_settings_async", [&]() {
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    nativeapi::PermissionManager::GetInstance().OpenAppSettingsAsync(callback_cpp);
  });
}

