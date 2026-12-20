// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "file_dialog_c.h"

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
#include "../foundation/handle_table.h"
#include "../dialog.h"
#include "dialog_c.h"
#include "../window.h"
#include "window_c.h"
#include "../file_dialog.h"

native_file_dialog_t native_file_dialog_create(native_file_dialog_mode_t mode) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::FileDialog>(to_cpp_file_dialog_mode(mode)));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_create: unexpected exception");
    return 0;
  }
}

bool native_file_dialog_is_supported(void) {
  try {
    return nativeapi::FileDialog::IsSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_is_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_is_supported: unexpected exception");
    return false;
  }
}

bool native_file_dialog_is_mode_supported(native_file_dialog_mode_t mode) {
  try {
    return nativeapi::FileDialog::IsModeSupported(to_cpp_file_dialog_mode(mode));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_is_mode_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_is_mode_supported: unexpected exception");
    return false;
  }
}

bool native_file_dialog_set_parent_window(native_file_dialog_t file_dialog, native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return false;
  }
  try {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    return self->SetParentWindow(window_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_set_parent_window: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_set_parent_window: unexpected exception");
    return false;
  }
}

bool native_file_dialog_set_file_types(native_file_dialog_t file_dialog, native_string_list_t extensions) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return false;
  }
  try {
    std::vector<std::string> extensions_cpp;
    for (long i = 0; i < extensions.count; ++i) {
      extensions_cpp.emplace_back(extensions.items[i] ? extensions.items[i] : "");
    }
    return self->SetFileTypes(extensions_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_set_file_types: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_set_file_types: unexpected exception");
    return false;
  }
}

bool native_file_dialog_set_suggested_file_name(native_file_dialog_t file_dialog, const char* name) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return false;
  }
  try {
    return self->SetSuggestedFileName(std::string(name ? name : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_set_suggested_file_name: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_set_suggested_file_name: unexpected exception");
    return false;
  }
}

bool native_file_dialog_set_prompt(native_file_dialog_t file_dialog, const char* prompt) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return false;
  }
  try {
    return self->SetPrompt(std::string(prompt ? prompt : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_set_prompt: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_set_prompt: unexpected exception");
    return false;
  }
}

char* native_file_dialog_get_prompt(native_file_dialog_t file_dialog) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetPrompt());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_prompt: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_prompt: unexpected exception");
    return nullptr;
  }
}

bool native_file_dialog_set_message(native_file_dialog_t file_dialog, const char* message) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return false;
  }
  try {
    return self->SetMessage(std::string(message ? message : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_set_message: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_set_message: unexpected exception");
    return false;
  }
}

char* native_file_dialog_get_message(native_file_dialog_t file_dialog) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetMessage());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_message: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_message: unexpected exception");
    return nullptr;
  }
}

bool native_file_dialog_set_can_create_directories(native_file_dialog_t file_dialog, bool can_create_directories) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return false;
  }
  try {
    return self->SetCanCreateDirectories(can_create_directories);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_set_can_create_directories: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_set_can_create_directories: unexpected exception");
    return false;
  }
}

bool native_file_dialog_get_can_create_directories(native_file_dialog_t file_dialog) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return false;
  }
  try {
    return self->GetCanCreateDirectories();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_can_create_directories: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_can_create_directories: unexpected exception");
    return false;
  }
}

native_dialog_modality_t native_file_dialog_get_modality(native_file_dialog_t file_dialog) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return (native_dialog_modality_t)0;
  }
  try {
    return to_c_dialog_modality(self->GetModality());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_modality: unexpected exception: " << e.what());
    return (native_dialog_modality_t)0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_modality: unexpected exception");
    return (native_dialog_modality_t)0;
  }
}

void native_file_dialog_set_modality(native_file_dialog_t file_dialog, native_dialog_modality_t modality) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return;
  }
  try {
    self->SetModality(to_cpp_dialog_modality(modality));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_set_modality: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_set_modality: unexpected exception");
    return;
  }
}

bool native_file_dialog_open(native_file_dialog_t file_dialog) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return false;
  }
  try {
    return self->Open();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_open: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_open: unexpected exception");
    return false;
  }
}

void native_file_dialog_open_async(native_file_dialog_t file_dialog, native_file_dialog_open_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return;
  }
  try {
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    self->OpenAsync(callback_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_open_async: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_open_async: unexpected exception");
    return;
  }
}

bool native_file_dialog_close(native_file_dialog_t file_dialog) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return false;
  }
  try {
    return self->Close();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_close: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_close: unexpected exception");
    return false;
  }
}

native_file_dialog_result_t native_file_dialog_get_result(native_file_dialog_t file_dialog) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return (native_file_dialog_result_t)NATIVE_FILE_DIALOG_RESULT_NONE;
  }
  try {
    return to_c_file_dialog_result(self->GetResult());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_result: unexpected exception: " << e.what());
    return (native_file_dialog_result_t)NATIVE_FILE_DIALOG_RESULT_NONE;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_result: unexpected exception");
    return (native_file_dialog_result_t)NATIVE_FILE_DIALOG_RESULT_NONE;
  }
}

native_string_list_t native_file_dialog_get_paths(native_file_dialog_t file_dialog) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    native_string_list_t empty = {};
    return empty;
  }
  try {
    return to_c_string_list(self->GetPaths());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_paths: unexpected exception: " << e.what());
    native_string_list_t empty = {};
    return empty;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_paths: unexpected exception");
    native_string_list_t empty = {};
    return empty;
  }
}

unsigned long native_file_dialog_get_selected_file_count(native_file_dialog_t file_dialog) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return 0;
  }
  try {
    return self->GetSelectedFileCount();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_selected_file_count: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_selected_file_count: unexpected exception");
    return 0;
  }
}

char* native_file_dialog_get_selected_file_name(native_file_dialog_t file_dialog, unsigned long index) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetSelectedFileName(index));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_selected_file_name: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_selected_file_name: unexpected exception");
    return nullptr;
  }
}

char* native_file_dialog_get_selected_file_mime_type(native_file_dialog_t file_dialog, unsigned long index) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetSelectedFileMimeType(index));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_selected_file_mime_type: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_selected_file_mime_type: unexpected exception");
    return nullptr;
  }
}

char* native_file_dialog_get_selected_file_data_base64(native_file_dialog_t file_dialog, unsigned long index) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetSelectedFileDataBase64(index));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_selected_file_data_base64: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_selected_file_data_base64: unexpected exception");
    return nullptr;
  }
}

void native_file_dialog_clear_selected_files(native_file_dialog_t file_dialog) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return;
  }
  try {
    self->ClearSelectedFiles();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_clear_selected_files: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_clear_selected_files: unexpected exception");
    return;
  }
}

char* native_file_dialog_get_last_error(native_file_dialog_t file_dialog) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::FileDialog>(file_dialog);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetLastError());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_last_error: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_file_dialog_get_last_error: unexpected exception");
    return nullptr;
  }
}

void native_file_dialog_free(native_file_dialog_t file_dialog) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(file_dialog);
}

