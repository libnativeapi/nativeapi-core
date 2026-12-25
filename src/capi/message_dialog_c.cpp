// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "message_dialog_c.h"
#include "capi_helpers.h"
#include "../dialog.h"
#include "dialog_c.h"
#include "../window.h"
#include "window_c.h"
#include "../message_dialog.h"

native_message_dialog_t native_message_dialog_create(const char* title, const char* message) {
  return nativeapi::capi::Call<native_message_dialog_t>("native_message_dialog_create", 0, [&]() -> native_message_dialog_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::MessageDialog>(std::string(title ? title : ""), std::string(message ? message : ""))); });
}

bool native_message_dialog_is_extended_supported(void) {
  return nativeapi::capi::Call<bool>("native_message_dialog_is_extended_supported", false, [&]() -> bool { return nativeapi::MessageDialog::IsExtendedSupported(); });
}

bool native_message_dialog_set_buttons(native_message_dialog_t message_dialog, const char* primary, const char* secondary, const char* close) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, bool>(message_dialog, "native_message_dialog_set_buttons", false, [&](const auto& self) -> bool { return self->SetButtons(std::string(primary ? primary : ""), std::string(secondary ? secondary : ""), std::string(close ? close : "")); });
}

bool native_message_dialog_set_default_button(native_message_dialog_t message_dialog, native_message_dialog_result_t button) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, bool>(message_dialog, "native_message_dialog_set_default_button", false, [&](const auto& self) -> bool { return self->SetDefaultButton(to_cpp_message_dialog_result(button)); });
}

bool native_message_dialog_set_parent_window(native_message_dialog_t message_dialog, native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, bool>(message_dialog, "native_message_dialog_set_parent_window", false, [&](const auto& self) -> bool {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    return self->SetParentWindow(window_cpp);
  });
}

native_message_dialog_result_t native_message_dialog_get_result(native_message_dialog_t message_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, native_message_dialog_result_t>(message_dialog, "native_message_dialog_get_result", static_cast<native_message_dialog_result_t>(NATIVE_MESSAGE_DIALOG_RESULT_NONE), [&](const auto& self) -> native_message_dialog_result_t { return to_c_message_dialog_result(self->GetResult()); });
}

bool native_message_dialog_is_open(native_message_dialog_t message_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, bool>(message_dialog, "native_message_dialog_is_open", false, [&](const auto& self) -> bool { return self->IsOpen(); });
}

bool native_message_dialog_set_input_enabled(native_message_dialog_t message_dialog, bool enabled) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, bool>(message_dialog, "native_message_dialog_set_input_enabled", false, [&](const auto& self) -> bool { return self->SetInputEnabled(enabled); });
}

bool native_message_dialog_set_input_text(native_message_dialog_t message_dialog, const char* text) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, bool>(message_dialog, "native_message_dialog_set_input_text", false, [&](const auto& self) -> bool { return self->SetInputText(std::string(text ? text : "")); });
}

char* native_message_dialog_get_input_text(native_message_dialog_t message_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, char*>(message_dialog, "native_message_dialog_get_input_text", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetInputText()); });
}

bool native_message_dialog_set_checkbox(native_message_dialog_t message_dialog, const char* label, bool checked) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, bool>(message_dialog, "native_message_dialog_set_checkbox", false, [&](const auto& self) -> bool { return self->SetCheckbox(std::string(label ? label : ""), checked); });
}

bool native_message_dialog_is_checkbox_checked(native_message_dialog_t message_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, bool>(message_dialog, "native_message_dialog_is_checkbox_checked", false, [&](const auto& self) -> bool { return self->IsCheckboxChecked(); });
}

bool native_message_dialog_set_progress(native_message_dialog_t message_dialog, double value) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, bool>(message_dialog, "native_message_dialog_set_progress", false, [&](const auto& self) -> bool { return self->SetProgress(value); });
}

void native_message_dialog_set_title(native_message_dialog_t message_dialog, const char* title) {
  nativeapi::capi::WithHandleVoid<nativeapi::MessageDialog>(message_dialog, "native_message_dialog_set_title", [&](const auto& self) { self->SetTitle(std::string(title ? title : "")); });
}

char* native_message_dialog_get_title(native_message_dialog_t message_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, char*>(message_dialog, "native_message_dialog_get_title", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetTitle()); });
}

void native_message_dialog_set_message(native_message_dialog_t message_dialog, const char* message) {
  nativeapi::capi::WithHandleVoid<nativeapi::MessageDialog>(message_dialog, "native_message_dialog_set_message", [&](const auto& self) { self->SetMessage(std::string(message ? message : "")); });
}

char* native_message_dialog_get_message(native_message_dialog_t message_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, char*>(message_dialog, "native_message_dialog_get_message", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetMessage()); });
}

native_dialog_modality_t native_message_dialog_get_modality(native_message_dialog_t message_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, native_dialog_modality_t>(message_dialog, "native_message_dialog_get_modality", static_cast<native_dialog_modality_t>(0), [&](const auto& self) -> native_dialog_modality_t { return to_c_dialog_modality(self->GetModality()); });
}

void native_message_dialog_set_modality(native_message_dialog_t message_dialog, native_dialog_modality_t modality) {
  nativeapi::capi::WithHandleVoid<nativeapi::MessageDialog>(message_dialog, "native_message_dialog_set_modality", [&](const auto& self) { self->SetModality(to_cpp_dialog_modality(modality)); });
}

bool native_message_dialog_open(native_message_dialog_t message_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, bool>(message_dialog, "native_message_dialog_open", false, [&](const auto& self) -> bool { return self->Open(); });
}

void native_message_dialog_open_async(native_message_dialog_t message_dialog, native_message_dialog_open_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::MessageDialog>(message_dialog, "native_message_dialog_open_async", [&](const auto& self) {
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    self->OpenAsync(callback_cpp);
  });
}

bool native_message_dialog_close(native_message_dialog_t message_dialog) {
  return nativeapi::capi::WithHandle<nativeapi::MessageDialog, bool>(message_dialog, "native_message_dialog_close", false, [&](const auto& self) -> bool { return self->Close(); });
}

void native_message_dialog_free(native_message_dialog_t message_dialog) { nativeapi::capi::Release(message_dialog); }

