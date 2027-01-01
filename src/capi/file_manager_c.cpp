// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "file_manager_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../file_manager.h"

void native_file_read_text_result_free(native_file_read_text_result_t* value) {
  if (!value) return;
  free_c_str(value->content);
  value->content = nullptr;
}

void native_disk_space_free(native_disk_space_t* value) { (void)value; }

bool native_file_manager_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_file_manager_is_supported", false, [&]() -> bool { return nativeapi::FileManager::GetInstance().IsSupported(); });
}

bool native_file_manager_is_disk_space_supported(void) {
  return nativeapi::capi::Call<bool>("native_file_manager_is_disk_space_supported", false, [&]() -> bool { return nativeapi::FileManager::GetInstance().IsDiskSpaceSupported(); });
}

native_string_list_t native_file_manager_get_disk_mount_points(void) {
  return nativeapi::capi::Call<native_string_list_t>("native_file_manager_get_disk_mount_points", native_string_list_t{}, [&]() -> native_string_list_t { return to_c_string_list(nativeapi::FileManager::GetInstance().GetDiskMountPoints()); });
}

native_disk_space_t native_file_manager_get_disk_space_for_path(const char* path) {
  return nativeapi::capi::Call<native_disk_space_t>("native_file_manager_get_disk_space_for_path", native_disk_space_t{}, [&]() -> native_disk_space_t { return to_c_disk_space(nativeapi::FileManager::GetInstance().GetDiskSpaceForPath(std::string(path ? path : ""))); });
}

bool native_file_manager_is_directory_watching_supported(void) {
  return nativeapi::capi::Call<bool>("native_file_manager_is_directory_watching_supported", false, [&]() -> bool { return nativeapi::FileManager::GetInstance().IsDirectoryWatchingSupported(); });
}

bool native_file_manager_reveal(const char* path) {
  return nativeapi::capi::Call<bool>("native_file_manager_reveal", false, [&]() -> bool { return nativeapi::FileManager::GetInstance().Reveal(std::string(path ? path : "")); });
}

bool native_file_manager_open_path(const char* path) {
  return nativeapi::capi::Call<bool>("native_file_manager_open_path", false, [&]() -> bool { return nativeapi::FileManager::GetInstance().OpenPath(std::string(path ? path : "")); });
}

native_file_watch_id_t native_file_manager_watch_directory(const char* path) {
  return nativeapi::capi::Call<native_file_watch_id_t>("native_file_manager_watch_directory", 0, [&]() -> native_file_watch_id_t { return nativeapi::FileManager::GetInstance().WatchDirectory(std::string(path ? path : "")); });
}

bool native_file_manager_unwatch_directory(native_file_watch_id_t watch_id) {
  return nativeapi::capi::Call<bool>("native_file_manager_unwatch_directory", false, [&]() -> bool { return nativeapi::FileManager::GetInstance().UnwatchDirectory(watch_id); });
}

bool native_file_manager_is_watching_directory(native_file_watch_id_t watch_id) {
  return nativeapi::capi::Call<bool>("native_file_manager_is_watching_directory", false, [&]() -> bool { return nativeapi::FileManager::GetInstance().IsWatchingDirectory(watch_id); });
}

native_file_read_text_result_t native_file_manager_read_utf8_text_file(const char* path, unsigned long max_bytes) {
  return nativeapi::capi::Call<native_file_read_text_result_t>("native_file_manager_read_utf8_text_file", native_file_read_text_result_t{}, [&]() -> native_file_read_text_result_t { return to_c_file_read_text_result(nativeapi::FileManager::GetInstance().ReadUtf8TextFile(std::string(path ? path : ""), max_bytes)); });
}

char* native_file_manager_get_user_config_directory(void) {
  return nativeapi::capi::Call<char*>("native_file_manager_get_user_config_directory", nullptr, [&]() -> char* { return to_c_str(nativeapi::FileManager::GetInstance().GetUserConfigDirectory()); });
}

char* native_file_manager_get_user_state_directory(void) {
  return nativeapi::capi::Call<char*>("native_file_manager_get_user_state_directory", nullptr, [&]() -> char* { return to_c_str(nativeapi::FileManager::GetInstance().GetUserStateDirectory()); });
}

native_listener_id_t native_file_manager_add_listener(native_file_watch_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::FileWatchEvent, native_file_watch_event_t, to_c_file_watch_event, free_c_file_watch_event>(nativeapi::FileManager::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_file_manager_add_listener_async(native_file_watch_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::FileWatchEvent, native_file_watch_event_t, to_c_file_watch_event, free_c_file_watch_event>(nativeapi::FileManager::GetInstance(), callback, std::move(holder), [](const nativeapi::FileWatchEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_file_manager_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::FileManager::GetInstance(), listener_id);
}

bool to_c_file_watch_event(const nativeapi::FileWatchEvent& event, native_file_watch_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_file_watch_event_t{};
  out->watch_id = event.GetWatchId();
  out->path = to_c_str(event.GetPath());
  if (const auto* typed = dynamic_cast<const nativeapi::FileWatchChangedEvent*>(&event)) {
    out->type = NATIVE_FILE_WATCH_EVENT_TYPE_CHANGED;
    (void)typed;
    return true;
  }
  return false;
}

void free_c_file_watch_event(native_file_watch_event_t* value) {
  if (!value) {
    return;
  }
  free_c_str(value->path);
  value->path = nullptr;
}

