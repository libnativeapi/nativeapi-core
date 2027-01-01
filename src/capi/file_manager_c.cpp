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

void native_file_import_result_free(native_file_import_result_t* value) {
  if (!value) return;
  free_c_str(value->local_path);
  value->local_path = nullptr;
  free_c_str(value->display_name);
  value->display_name = nullptr;
  free_c_str(value->mime_type);
  value->mime_type = nullptr;
}

bool native_file_manager_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_file_manager_is_supported", false, [&]() -> bool { return nativeapi::FileManager::GetInstance().IsSupported(); });
}

native_file_path_kind_t native_file_manager_get_path_kind(const char* path) {
  return nativeapi::capi::Call<native_file_path_kind_t>("native_file_manager_get_path_kind", static_cast<native_file_path_kind_t>(NATIVE_FILE_PATH_KIND_UNKNOWN), [&]() -> native_file_path_kind_t { return to_c_file_path_kind(nativeapi::FileManager::GetInstance().GetPathKind(std::string(path ? path : ""))); });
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

bool native_file_manager_move_to_trash(const char* path) {
  return nativeapi::capi::Call<bool>("native_file_manager_move_to_trash", false, [&]() -> bool { return nativeapi::FileManager::GetInstance().MoveToTrash(std::string(path ? path : "")); });
}

bool native_file_manager_open_path_with_application(const char* path, const char* application_path) {
  return nativeapi::capi::Call<bool>("native_file_manager_open_path_with_application", false, [&]() -> bool { return nativeapi::FileManager::GetInstance().OpenPathWithApplication(std::string(path ? path : ""), std::string(application_path ? application_path : "")); });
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

bool native_file_manager_write_private_utf8_text_file_atomically(const char* path, const char* text) {
  return nativeapi::capi::Call<bool>("native_file_manager_write_private_utf8_text_file_atomically", false, [&]() -> bool { return nativeapi::FileManager::GetInstance().WritePrivateUtf8TextFileAtomically(std::string(path ? path : ""), std::string(text ? text : "")); });
}

char* native_file_manager_get_user_config_directory(void) {
  return nativeapi::capi::Call<char*>("native_file_manager_get_user_config_directory", nullptr, [&]() -> char* { return to_c_str(nativeapi::FileManager::GetInstance().GetUserConfigDirectory()); });
}

char* native_file_manager_get_user_state_directory(void) {
  return nativeapi::capi::Call<char*>("native_file_manager_get_user_state_directory", nullptr, [&]() -> char* { return to_c_str(nativeapi::FileManager::GetInstance().GetUserStateDirectory()); });
}

char* native_file_manager_get_documents_directory(void) {
  return nativeapi::capi::Call<char*>("native_file_manager_get_documents_directory", nullptr, [&]() -> char* { return to_c_str(nativeapi::FileManager::GetInstance().GetDocumentsDirectory()); });
}

char* native_file_manager_get_cache_directory(void) {
  return nativeapi::capi::Call<char*>("native_file_manager_get_cache_directory", nullptr, [&]() -> char* { return to_c_str(nativeapi::FileManager::GetInstance().GetCacheDirectory()); });
}

char* native_file_manager_get_temp_directory(void) {
  return nativeapi::capi::Call<char*>("native_file_manager_get_temp_directory", nullptr, [&]() -> char* { return to_c_str(nativeapi::FileManager::GetInstance().GetTempDirectory()); });
}

void native_file_manager_import_uri_to_cache_async(const char* uri, native_file_manager_import_uri_to_cache_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_file_manager_import_uri_to_cache_async", [&]() {
    std::function<void(nativeapi::FileImportResult)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](nativeapi::FileImportResult arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_file_import_result_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_file_import_result_free(&value->arg0);
            delete value;
          });
          payload->arg0 = to_c_file_import_result(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(&payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::FileManager::GetInstance().ImportUriToCacheAsync(std::string(uri ? uri : ""), callback_cpp);
  });
}

void native_file_manager_export_file_to_uri_async(const char* source_path, const char* destination_uri, native_file_manager_export_file_to_uri_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_file_manager_export_file_to_uri_async", [&]() {
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    nativeapi::FileManager::GetInstance().ExportFileToUriAsync(std::string(source_path ? source_path : ""), std::string(destination_uri ? destination_uri : ""), callback_cpp);
  });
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

