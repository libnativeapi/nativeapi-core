// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "file_manager_c.h"

#include <cstdio>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "string_utils_c.h"
#include "user_data.h"
#include "../foundation/log.h"
#include "event_delivery.h"
#include "../foundation/handle_table.h"
#include "../file_manager.h"

void native_file_read_text_result_free(native_file_read_text_result_t* value) {
  if (!value) {
    return;
  }
  free_c_str(value->content);
  value->content = nullptr;
}

bool native_file_manager_is_supported(void) {
  try {
    return nativeapi::FileManager::GetInstance().IsSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_is_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_is_supported: unexpected exception");
    return false;
  }
}

bool native_file_manager_is_directory_watching_supported(void) {
  try {
    return nativeapi::FileManager::GetInstance().IsDirectoryWatchingSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_is_directory_watching_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_is_directory_watching_supported: unexpected exception");
    return false;
  }
}

bool native_file_manager_reveal(const char* path) {
  try {
    return nativeapi::FileManager::GetInstance().Reveal(std::string(path ? path : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_reveal: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_reveal: unexpected exception");
    return false;
  }
}

bool native_file_manager_open_path(const char* path) {
  try {
    return nativeapi::FileManager::GetInstance().OpenPath(std::string(path ? path : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_open_path: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_open_path: unexpected exception");
    return false;
  }
}

native_file_watch_id_t native_file_manager_watch_directory(const char* path) {
  try {
    return nativeapi::FileManager::GetInstance().WatchDirectory(std::string(path ? path : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_watch_directory: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_watch_directory: unexpected exception");
    return 0;
  }
}

bool native_file_manager_unwatch_directory(native_file_watch_id_t watch_id) {
  try {
    return nativeapi::FileManager::GetInstance().UnwatchDirectory(watch_id);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_unwatch_directory: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_unwatch_directory: unexpected exception");
    return false;
  }
}

bool native_file_manager_is_watching_directory(native_file_watch_id_t watch_id) {
  try {
    return nativeapi::FileManager::GetInstance().IsWatchingDirectory(watch_id);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_is_watching_directory: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_is_watching_directory: unexpected exception");
    return false;
  }
}

native_file_read_text_result_t native_file_manager_read_utf8_text_file(const char* path, unsigned long max_bytes) {
  try {
    const auto cpp_result = nativeapi::FileManager::GetInstance().ReadUtf8TextFile(std::string(path ? path : ""), max_bytes);
    return to_c_file_read_text_result(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_read_utf8_text_file: unexpected exception: " << e.what());
    native_file_read_text_result_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_read_utf8_text_file: unexpected exception");
    native_file_read_text_result_t result = {};
    return result;
  }
}

char* native_file_manager_get_user_config_directory(void) {
  try {
    return to_c_str(nativeapi::FileManager::GetInstance().GetUserConfigDirectory());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_get_user_config_directory: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_get_user_config_directory: unexpected exception");
    return nullptr;
  }
}

char* native_file_manager_get_user_state_directory(void) {
  try {
    return to_c_str(nativeapi::FileManager::GetInstance().GetUserStateDirectory());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_get_user_state_directory: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_manager_get_user_state_directory: unexpected exception");
    return nullptr;
  }
}

native_listener_id_t native_file_manager_add_listener(native_file_watch_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) {
    return 0;
  }
  try {
    return static_cast<native_listener_id_t>(nativeapi::FileManager::GetInstance().AddListener<nativeapi::FileWatchEvent>(
        [callback, holder](const nativeapi::FileWatchEvent& event) {
          if (holder->revoked()) return;
          native_file_watch_event_t c_event = {};
          struct EventGuard {
            native_file_watch_event_t* value;
            ~EventGuard() { free_c_file_watch_event(value); }
          } guard{&c_event};
          if (!to_c_file_watch_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

native_listener_id_t native_file_manager_add_listener_async(native_file_watch_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) return 0;
  try {
    auto registration = std::make_shared<nativeapi::capi::EventDeliveryRegistration>(holder);
    return static_cast<native_listener_id_t>(nativeapi::detail::EventListenerDispatch::AddListener<nativeapi::FileWatchEvent>(nativeapi::FileManager::GetInstance(),
        [callback, registration](const nativeapi::FileWatchEvent& event) {
          if (registration->context->holder->revoked()) return;
          std::shared_ptr<nativeapi::EventRequest> request;
          auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
          native_event_delivery_t delivery = 0;
          try {
            auto payload = std::shared_ptr<native_file_watch_event_t>(new native_file_watch_event_t{}, [](native_file_watch_event_t* value) { free_c_file_watch_event(value); delete value; });
            if (!to_c_file_watch_event(event, payload.get())) { if (request) request->Cancel(); return; }
            auto* event_pointer = payload.get();
            auto lease = std::make_shared<nativeapi::capi::EventDelivery>(registration->context, std::move(payload), std::move(vote));
            delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
            callback(event_pointer, delivery, registration->context->holder->get());
          } catch (...) {
            if (request) request->Cancel();
            if (delivery) native_event_delivery_complete(delivery, false);
          }
        }, registration->context->active));
  } catch (...) {
    return 0;
  }
}

bool native_file_manager_remove_listener(native_listener_id_t listener_id) {
  try {
    return nativeapi::FileManager::GetInstance().RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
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

