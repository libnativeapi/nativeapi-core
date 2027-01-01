// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "file_dialog_c.h"
#include "capi_helpers.h"
#include "../dialog.h"
#include "dialog_c.h"
#include "../window.h"
#include "window_c.h"
#include "../file_dialog.h"

native_file_dialog_t native_file_dialog_create(native_file_dialog_mode_t mode) {
  return nativeapi::capi::Call<native_file_dialog_t>("native_file_dialog_create", 0, [&]() -> native_file_dialog_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::FileDialog>(to_cpp_file_dialog_mode(mode))); });
}

bool native_file_dialog_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_file_dialog_is_supported", false, [&]() -> bool { return nativeapi::FileDialog::IsSupported(); });
}

bool native_file_dialog_is_mode_supported(native_file_dialog_mode_t mode) {
  return nativeapi::capi::Call<bool>("native_file_dialog_is_mode_supported", false, [&]() -> bool { return nativeapi::FileDialog::IsModeSupported(to_cpp_file_dialog_mode(mode)); });
}

bool native_file_dialog_set_parent_window(native_file_dialog_t file_dialog, native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, bool>(file_dialog, "native_file_dialog_set_parent_window", false, [&](const auto& self) -> bool {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    return self->SetParentWindow(window_cpp);
  });
}

bool native_file_dialog_set_file_types(native_file_dialog_t file_dialog, native_string_list_t extensions) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, bool>(file_dialog, "native_file_dialog_set_file_types", false, [&](const auto& self) -> bool {
    std::vector<std::string> extensions_cpp;
    for (long i = 0; i < extensions.count; ++i) {
      extensions_cpp.emplace_back(extensions.items[i] ? extensions.items[i] : "");
    }
    return self->SetFileTypes(extensions_cpp);
  });
}

bool native_file_dialog_set_suggested_file_name(native_file_dialog_t file_dialog, const char* name) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, bool>(file_dialog, "native_file_dialog_set_suggested_file_name", false, [&](const auto& self) -> bool { return self->SetSuggestedFileName(std::string(name ? name : "")); });
}

bool native_file_dialog_set_prompt(native_file_dialog_t file_dialog, const char* prompt) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, bool>(file_dialog, "native_file_dialog_set_prompt", false, [&](const auto& self) -> bool { return self->SetPrompt(std::string(prompt ? prompt : "")); });
}

char* native_file_dialog_get_prompt(native_file_dialog_t file_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, char*>(file_dialog, "native_file_dialog_get_prompt", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetPrompt()); });
}

bool native_file_dialog_set_message(native_file_dialog_t file_dialog, const char* message) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, bool>(file_dialog, "native_file_dialog_set_message", false, [&](const auto& self) -> bool { return self->SetMessage(std::string(message ? message : "")); });
}

char* native_file_dialog_get_message(native_file_dialog_t file_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, char*>(file_dialog, "native_file_dialog_get_message", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetMessage()); });
}

bool native_file_dialog_set_can_create_directories(native_file_dialog_t file_dialog, bool can_create_directories) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, bool>(file_dialog, "native_file_dialog_set_can_create_directories", false, [&](const auto& self) -> bool { return self->SetCanCreateDirectories(can_create_directories); });
}

bool native_file_dialog_get_can_create_directories(native_file_dialog_t file_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, bool>(file_dialog, "native_file_dialog_get_can_create_directories", false, [&](const auto& self) -> bool { return self->GetCanCreateDirectories(); });
}

native_dialog_modality_t native_file_dialog_get_modality(native_file_dialog_t file_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, native_dialog_modality_t>(file_dialog, "native_file_dialog_get_modality", static_cast<native_dialog_modality_t>(0), [&](const auto& self) -> native_dialog_modality_t { return to_c_dialog_modality(self->GetModality()); });
}

void native_file_dialog_set_modality(native_file_dialog_t file_dialog, native_dialog_modality_t modality) {
  nativeapi::capi::WithHandleVoid<nativeapi::FileDialog>(file_dialog, "native_file_dialog_set_modality", [&](const auto& self) { self->SetModality(to_cpp_dialog_modality(modality)); });
}

bool native_file_dialog_open(native_file_dialog_t file_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, bool>(file_dialog, "native_file_dialog_open", false, [&](const auto& self) -> bool { return self->Open(); });
}

void native_file_dialog_open_async(native_file_dialog_t file_dialog, native_file_dialog_open_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::FileDialog>(file_dialog, "native_file_dialog_open_async", [&](const auto& self) {
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    self->OpenAsync(callback_cpp);
  });
}

bool native_file_dialog_close(native_file_dialog_t file_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, bool>(file_dialog, "native_file_dialog_close", false, [&](const auto& self) -> bool { return self->Close(); });
}

native_file_dialog_result_t native_file_dialog_get_result(native_file_dialog_t file_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, native_file_dialog_result_t>(file_dialog, "native_file_dialog_get_result", static_cast<native_file_dialog_result_t>(NATIVE_FILE_DIALOG_RESULT_NONE), [&](const auto& self) -> native_file_dialog_result_t { return to_c_file_dialog_result(self->GetResult()); });
}

native_string_list_t native_file_dialog_get_paths(native_file_dialog_t file_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, native_string_list_t>(file_dialog, "native_file_dialog_get_paths", native_string_list_t{}, [&](const auto& self) -> native_string_list_t { return to_c_string_list(self->GetPaths()); });
}

unsigned long native_file_dialog_get_selected_file_count(native_file_dialog_t file_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, unsigned long>(file_dialog, "native_file_dialog_get_selected_file_count", 0, [&](const auto& self) -> unsigned long { return self->GetSelectedFileCount(); });
}

char* native_file_dialog_get_selected_file_name(native_file_dialog_t file_dialog, unsigned long index) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, char*>(file_dialog, "native_file_dialog_get_selected_file_name", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetSelectedFileName(index)); });
}

char* native_file_dialog_get_selected_file_mime_type(native_file_dialog_t file_dialog, unsigned long index) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, char*>(file_dialog, "native_file_dialog_get_selected_file_mime_type", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetSelectedFileMimeType(index)); });
}

char* native_file_dialog_get_selected_file_data_base64(native_file_dialog_t file_dialog, unsigned long index) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, char*>(file_dialog, "native_file_dialog_get_selected_file_data_base64", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetSelectedFileDataBase64(index)); });
}

long long native_file_dialog_get_selected_file_size(native_file_dialog_t file_dialog, unsigned long index) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, long long>(file_dialog, "native_file_dialog_get_selected_file_size", 0, [&](const auto& self) -> long long { return self->GetSelectedFileSize(index); });
}

void native_file_dialog_copy_selected_file_to_path_async(native_file_dialog_t file_dialog, unsigned long index, const char* destination_path, native_file_dialog_copy_selected_file_to_path_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::FileDialog>(file_dialog, "native_file_dialog_copy_selected_file_to_path_async", [&](const auto& self) {
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    self->CopySelectedFileToPathAsync(index, std::string(destination_path ? destination_path : ""), callback_cpp);
  });
}

void native_file_dialog_write_saved_file_from_path_async(native_file_dialog_t file_dialog, const char* source_path, native_file_dialog_write_saved_file_from_path_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::FileDialog>(file_dialog, "native_file_dialog_write_saved_file_from_path_async", [&](const auto& self) {
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    self->WriteSavedFileFromPathAsync(std::string(source_path ? source_path : ""), callback_cpp);
  });
}

void native_file_dialog_clear_selected_files(native_file_dialog_t file_dialog) {
  nativeapi::capi::WithHandleVoid<nativeapi::FileDialog>(file_dialog, "native_file_dialog_clear_selected_files", [&](const auto& self) { self->ClearSelectedFiles(); });
}

char* native_file_dialog_get_last_error(native_file_dialog_t file_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::FileDialog, char*>(file_dialog, "native_file_dialog_get_last_error", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetLastError()); });
}

void native_file_dialog_free(native_file_dialog_t file_dialog) { nativeapi::capi::Release(file_dialog); }

