// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "window_taskbar_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../image.h"
#include "image_c.h"
#include "../window_taskbar.h"

void native_taskbar_flash_options_free(native_taskbar_flash_options_t* value) { (void)value; }

native_taskbar_thumbnail_button_t native_taskbar_thumbnail_button_create(native_image_t icon, const char* tooltip) {
  return nativeapi::capi::Call<native_taskbar_thumbnail_button_t>("native_taskbar_thumbnail_button_create", 0, [&]() -> native_taskbar_thumbnail_button_t {
    auto icon_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(icon);
    return nativeapi::capi::Insert(std::make_shared<nativeapi::TaskbarThumbnailButton>(icon_cpp, std::string(tooltip ? tooltip : "")));
  });
}

native_taskbar_thumbnail_button_id_t native_taskbar_thumbnail_button_get_id(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  return nativeapi::capi::WithHandle<nativeapi::TaskbarThumbnailButton, native_taskbar_thumbnail_button_id_t>(taskbar_thumbnail_button, "native_taskbar_thumbnail_button_get_id", 0, [&](const auto& self) -> native_taskbar_thumbnail_button_id_t { return self->GetId(); });
}

void native_taskbar_thumbnail_button_set_icon(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, native_image_t icon) {
  nativeapi::capi::WithHandleVoid<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button, "native_taskbar_thumbnail_button_set_icon", [&](const auto& self) {
    auto icon_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(icon);
    self->SetIcon(icon_cpp);
  });
}

native_image_t native_taskbar_thumbnail_button_get_icon(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  return nativeapi::capi::WithHandle<nativeapi::TaskbarThumbnailButton, native_image_t>(taskbar_thumbnail_button, "native_taskbar_thumbnail_button_get_icon", 0, [&](const auto& self) -> native_image_t { return nativeapi::capi::Insert(self->GetIcon()); });
}

void native_taskbar_thumbnail_button_set_tooltip(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, const char* tooltip) {
  nativeapi::capi::WithHandleVoid<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button, "native_taskbar_thumbnail_button_set_tooltip", [&](const auto& self) { self->SetTooltip(std::string(tooltip ? tooltip : "")); });
}

char* native_taskbar_thumbnail_button_get_tooltip(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  return nativeapi::capi::WithHandle<nativeapi::TaskbarThumbnailButton, char*>(taskbar_thumbnail_button, "native_taskbar_thumbnail_button_get_tooltip", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetTooltip()); });
}

void native_taskbar_thumbnail_button_set_enabled(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, bool is_enabled) {
  nativeapi::capi::WithHandleVoid<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button, "native_taskbar_thumbnail_button_set_enabled", [&](const auto& self) { self->SetEnabled(is_enabled); });
}

bool native_taskbar_thumbnail_button_is_enabled(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  return nativeapi::capi::WithHandle<nativeapi::TaskbarThumbnailButton, bool>(taskbar_thumbnail_button, "native_taskbar_thumbnail_button_is_enabled", false, [&](const auto& self) -> bool { return self->IsEnabled(); });
}

void native_taskbar_thumbnail_button_set_visible(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, bool is_visible) {
  nativeapi::capi::WithHandleVoid<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button, "native_taskbar_thumbnail_button_set_visible", [&](const auto& self) { self->SetVisible(is_visible); });
}

bool native_taskbar_thumbnail_button_is_visible(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  return nativeapi::capi::WithHandle<nativeapi::TaskbarThumbnailButton, bool>(taskbar_thumbnail_button, "native_taskbar_thumbnail_button_is_visible", false, [&](const auto& self) -> bool { return self->IsVisible(); });
}

void native_taskbar_thumbnail_button_set_interactive(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, bool is_interactive) {
  nativeapi::capi::WithHandleVoid<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button, "native_taskbar_thumbnail_button_set_interactive", [&](const auto& self) { self->SetInteractive(is_interactive); });
}

bool native_taskbar_thumbnail_button_is_interactive(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  return nativeapi::capi::WithHandle<nativeapi::TaskbarThumbnailButton, bool>(taskbar_thumbnail_button, "native_taskbar_thumbnail_button_is_interactive", false, [&](const auto& self) -> bool { return self->IsInteractive(); });
}

void native_taskbar_thumbnail_button_set_has_background(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, bool has_background) {
  nativeapi::capi::WithHandleVoid<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button, "native_taskbar_thumbnail_button_set_has_background", [&](const auto& self) { self->SetHasBackground(has_background); });
}

bool native_taskbar_thumbnail_button_has_background(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  return nativeapi::capi::WithHandle<nativeapi::TaskbarThumbnailButton, bool>(taskbar_thumbnail_button, "native_taskbar_thumbnail_button_has_background", false, [&](const auto& self) -> bool { return self->HasBackground(); });
}

void native_taskbar_thumbnail_button_set_dismiss_on_click(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, bool is_dismiss_on_click) {
  nativeapi::capi::WithHandleVoid<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button, "native_taskbar_thumbnail_button_set_dismiss_on_click", [&](const auto& self) { self->SetDismissOnClick(is_dismiss_on_click); });
}

bool native_taskbar_thumbnail_button_is_dismiss_on_click(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  return nativeapi::capi::WithHandle<nativeapi::TaskbarThumbnailButton, bool>(taskbar_thumbnail_button, "native_taskbar_thumbnail_button_is_dismiss_on_click", false, [&](const auto& self) -> bool { return self->IsDismissOnClick(); });
}

void native_taskbar_thumbnail_button_free(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) { nativeapi::capi::Release(taskbar_thumbnail_button); }
void native_taskbar_thumbnail_button_list_free(native_taskbar_thumbnail_button_list_t* list) { nativeapi::capi::FreeHandleList<native_taskbar_thumbnail_button_list_t, native_taskbar_thumbnail_button_t, &native_taskbar_thumbnail_button_list_t::taskbar_thumbnail_buttons>(list); }
void native_taskbar_thumbnail_button_list_release(native_taskbar_thumbnail_button_list_t* list) { nativeapi::capi::ReleaseHandleList<native_taskbar_thumbnail_button_list_t, native_taskbar_thumbnail_button_t, &native_taskbar_thumbnail_button_list_t::taskbar_thumbnail_buttons>(list); }

native_listener_id_t native_taskbar_thumbnail_button_add_listener(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, native_taskbar_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::TaskbarEvent, native_taskbar_event_t, to_c_taskbar_event, free_c_taskbar_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_taskbar_thumbnail_button_add_listener_async(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, native_taskbar_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::TaskbarEvent, native_taskbar_event_t, to_c_taskbar_event, free_c_taskbar_event>(*self, callback, std::move(holder), [](const nativeapi::TaskbarEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_taskbar_thumbnail_button_remove_listener(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool native_window_taskbar_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_taskbar_is_supported", false, [&]() -> bool { return nativeapi::WindowTaskbar::IsSupported(); });
}

unsigned long native_window_taskbar_get_max_thumbnail_button_count(void) {
  return nativeapi::capi::Call<unsigned long>("native_window_taskbar_get_max_thumbnail_button_count", 0, [&]() -> unsigned long { return nativeapi::WindowTaskbar::GetMaxThumbnailButtonCount(); });
}

bool native_window_taskbar_set_progress_state(native_window_taskbar_t window_taskbar, native_taskbar_progress_state_t state) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, bool>(window_taskbar, "native_window_taskbar_set_progress_state", false, [&](const auto& self) -> bool { return self->SetProgressState(to_cpp_taskbar_progress_state(state)); });
}

native_taskbar_progress_state_t native_window_taskbar_get_progress_state(native_window_taskbar_t window_taskbar) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, native_taskbar_progress_state_t>(window_taskbar, "native_window_taskbar_get_progress_state", static_cast<native_taskbar_progress_state_t>(NATIVE_TASKBAR_PROGRESS_STATE_NONE), [&](const auto& self) -> native_taskbar_progress_state_t { return to_c_taskbar_progress_state(self->GetProgressState()); });
}

bool native_window_taskbar_set_progress_value(native_window_taskbar_t window_taskbar, double progress) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, bool>(window_taskbar, "native_window_taskbar_set_progress_value", false, [&](const auto& self) -> bool { return self->SetProgressValue(progress); });
}

double native_window_taskbar_get_progress_value(native_window_taskbar_t window_taskbar) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, double>(window_taskbar, "native_window_taskbar_get_progress_value", 0, [&](const auto& self) -> double { return self->GetProgressValue(); });
}

bool native_window_taskbar_set_overlay_icon(native_window_taskbar_t window_taskbar, native_image_t icon, const char* description) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, bool>(window_taskbar, "native_window_taskbar_set_overlay_icon", false, [&](const auto& self) -> bool {
    auto icon_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(icon);
    return self->SetOverlayIcon(icon_cpp, std::string(description ? description : ""));
  });
}

native_image_t native_window_taskbar_get_overlay_icon(native_window_taskbar_t window_taskbar) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, native_image_t>(window_taskbar, "native_window_taskbar_get_overlay_icon", 0, [&](const auto& self) -> native_image_t { return nativeapi::capi::Insert(self->GetOverlayIcon()); });
}

char* native_window_taskbar_get_overlay_icon_description(native_window_taskbar_t window_taskbar) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, char*>(window_taskbar, "native_window_taskbar_get_overlay_icon_description", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetOverlayIconDescription()); });
}

bool native_window_taskbar_set_thumbnail(native_window_taskbar_t window_taskbar, native_image_t thumbnail) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, bool>(window_taskbar, "native_window_taskbar_set_thumbnail", false, [&](const auto& self) -> bool {
    auto thumbnail_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(thumbnail);
    return self->SetThumbnail(thumbnail_cpp);
  });
}

native_image_t native_window_taskbar_get_thumbnail(native_window_taskbar_t window_taskbar) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, native_image_t>(window_taskbar, "native_window_taskbar_get_thumbnail", 0, [&](const auto& self) -> native_image_t { return nativeapi::capi::Insert(self->GetThumbnail()); });
}

bool native_window_taskbar_reset_thumbnail(native_window_taskbar_t window_taskbar) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, bool>(window_taskbar, "native_window_taskbar_reset_thumbnail", false, [&](const auto& self) -> bool { return self->ResetThumbnail(); });
}

bool native_window_taskbar_add_thumbnail_button(native_window_taskbar_t window_taskbar, native_taskbar_thumbnail_button_t button) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, bool>(window_taskbar, "native_window_taskbar_add_thumbnail_button", false, [&](const auto& self) -> bool {
    auto button_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(button);
    return self->AddThumbnailButton(button_cpp);
  });
}

bool native_window_taskbar_insert_thumbnail_button(native_window_taskbar_t window_taskbar, unsigned long index, native_taskbar_thumbnail_button_t button) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, bool>(window_taskbar, "native_window_taskbar_insert_thumbnail_button", false, [&](const auto& self) -> bool {
    auto button_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(button);
    return self->InsertThumbnailButton(index, button_cpp);
  });
}

bool native_window_taskbar_remove_thumbnail_button(native_window_taskbar_t window_taskbar, native_taskbar_thumbnail_button_t button) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, bool>(window_taskbar, "native_window_taskbar_remove_thumbnail_button", false, [&](const auto& self) -> bool {
    auto button_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(button);
    return self->RemoveThumbnailButton(button_cpp);
  });
}

bool native_window_taskbar_remove_thumbnail_button_by_id(native_window_taskbar_t window_taskbar, native_taskbar_thumbnail_button_id_t button_id) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, bool>(window_taskbar, "native_window_taskbar_remove_thumbnail_button_by_id", false, [&](const auto& self) -> bool { return self->RemoveThumbnailButtonById(button_id); });
}

bool native_window_taskbar_remove_thumbnail_button_at(native_window_taskbar_t window_taskbar, unsigned long index) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, bool>(window_taskbar, "native_window_taskbar_remove_thumbnail_button_at", false, [&](const auto& self) -> bool { return self->RemoveThumbnailButtonAt(index); });
}

void native_window_taskbar_clear_thumbnail_buttons(native_window_taskbar_t window_taskbar) {
  nativeapi::capi::WithHandleVoid<nativeapi::WindowTaskbar>(window_taskbar, "native_window_taskbar_clear_thumbnail_buttons", [&](const auto& self) { self->ClearThumbnailButtons(); });
}

unsigned long native_window_taskbar_get_thumbnail_button_count(native_window_taskbar_t window_taskbar) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, unsigned long>(window_taskbar, "native_window_taskbar_get_thumbnail_button_count", 0, [&](const auto& self) -> unsigned long { return self->GetThumbnailButtonCount(); });
}

native_taskbar_thumbnail_button_t native_window_taskbar_get_thumbnail_button_at(native_window_taskbar_t window_taskbar, unsigned long index) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, native_taskbar_thumbnail_button_t>(window_taskbar, "native_window_taskbar_get_thumbnail_button_at", 0, [&](const auto& self) -> native_taskbar_thumbnail_button_t { return nativeapi::capi::Insert(self->GetThumbnailButtonAt(index)); });
}

native_taskbar_thumbnail_button_t native_window_taskbar_get_thumbnail_button_by_id(native_window_taskbar_t window_taskbar, native_taskbar_thumbnail_button_id_t button_id) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, native_taskbar_thumbnail_button_t>(window_taskbar, "native_window_taskbar_get_thumbnail_button_by_id", 0, [&](const auto& self) -> native_taskbar_thumbnail_button_t { return nativeapi::capi::Insert(self->GetThumbnailButtonById(button_id)); });
}

native_taskbar_thumbnail_button_list_t native_window_taskbar_get_all_thumbnail_buttons(native_window_taskbar_t window_taskbar) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, native_taskbar_thumbnail_button_list_t>(window_taskbar, "native_window_taskbar_get_all_thumbnail_buttons", native_taskbar_thumbnail_button_list_t{}, [&](const auto& self) -> native_taskbar_thumbnail_button_list_t { return nativeapi::capi::MakeSharedHandleList<native_taskbar_thumbnail_button_list_t, native_taskbar_thumbnail_button_t, &native_taskbar_thumbnail_button_list_t::taskbar_thumbnail_buttons>(self->GetAllThumbnailButtons()); });
}

bool native_window_taskbar_start_flashing(native_window_taskbar_t window_taskbar, native_taskbar_flash_options_t options) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, bool>(window_taskbar, "native_window_taskbar_start_flashing", false, [&](const auto& self) -> bool {
    nativeapi::TaskbarFlashOptions options_cpp = {};
    if (!try_to_cpp_taskbar_flash_options(options, options_cpp)) {
        return false;
    }
    return self->StartFlashing(options_cpp);
  });
}

bool native_window_taskbar_stop_flashing(native_window_taskbar_t window_taskbar) {
  return nativeapi::capi::WithHandle<nativeapi::WindowTaskbar, bool>(window_taskbar, "native_window_taskbar_stop_flashing", false, [&](const auto& self) -> bool { return self->StopFlashing(); });
}

void native_window_taskbar_free(native_window_taskbar_t window_taskbar) { nativeapi::capi::Release(window_taskbar); }

native_listener_id_t native_window_taskbar_add_listener(native_window_taskbar_t window_taskbar, native_taskbar_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::TaskbarEvent, native_taskbar_event_t, to_c_taskbar_event, free_c_taskbar_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_window_taskbar_add_listener_async(native_window_taskbar_t window_taskbar, native_taskbar_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::TaskbarEvent, native_taskbar_event_t, to_c_taskbar_event, free_c_taskbar_event>(*self, callback, std::move(holder), [](const nativeapi::TaskbarEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_window_taskbar_remove_listener(native_window_taskbar_t window_taskbar, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool to_c_taskbar_event(const nativeapi::TaskbarEvent& event, native_taskbar_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_taskbar_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::TaskbarThumbnailButtonClickedEvent*>(&event)) {
    out->type = NATIVE_TASKBAR_EVENT_TYPE_THUMBNAIL_BUTTON_CLICKED;
    out->data.thumbnail_button_clicked.button_id = typed->GetButtonId();
    return true;
  }
  return false;
}

void free_c_taskbar_event(native_taskbar_event_t* value) {
  if (!value) {
    return;
  }
}

