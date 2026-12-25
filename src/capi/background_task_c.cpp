// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "background_task_c.h"
#include "capi_helpers.h"
#include "../background_task.h"

bool native_background_task_manager_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_background_task_manager_is_supported", false, [&]() -> bool { return nativeapi::BackgroundTaskManager::GetInstance().IsSupported(); });
}

native_background_task_id_t native_background_task_manager_begin_task(const char* reason, native_background_task_manager_begin_task_callback_t on_expiration, void* on_expiration_user_data, native_release_user_data_t on_expiration_release_user_data) {
  auto on_expiration_holder = nativeapi::capi::UserData::Make(on_expiration_user_data, on_expiration_release_user_data);
  return nativeapi::capi::Call<native_background_task_id_t>("native_background_task_manager_begin_task", 0, [&]() -> native_background_task_id_t {
    std::function<void()> on_expiration_cpp;
    if (on_expiration) {
      on_expiration_cpp = [on_expiration, on_expiration_holder]() { if (!on_expiration_holder->revoked()) on_expiration(on_expiration_holder->get()); };
    }
    return nativeapi::BackgroundTaskManager::GetInstance().BeginTask(std::string(reason ? reason : ""), on_expiration_cpp);
  });
}

bool native_background_task_manager_end_task(native_background_task_id_t task_id) {
  return nativeapi::capi::Call<bool>("native_background_task_manager_end_task", false, [&]() -> bool { return nativeapi::BackgroundTaskManager::GetInstance().EndTask(task_id); });
}

long long native_background_task_manager_get_remaining_time_ms(native_background_task_id_t task_id) {
  return nativeapi::capi::Call<long long>("native_background_task_manager_get_remaining_time_ms", 0, [&]() -> long long { return nativeapi::BackgroundTaskManager::GetInstance().GetRemainingTimeMs(task_id); });
}

