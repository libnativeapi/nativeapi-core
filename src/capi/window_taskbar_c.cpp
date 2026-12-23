// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "window_taskbar_c.h"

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
#include "../image.h"
#include "image_c.h"
#include "../window_taskbar.h"

void native_taskbar_flash_options_free(native_taskbar_flash_options_t* value) {
  if (!value) {
    return;
  }
}

native_taskbar_thumbnail_button_t native_taskbar_thumbnail_button_create(native_image_t icon, const char* tooltip) {
  try {
    auto icon_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(icon);
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::TaskbarThumbnailButton>(icon_cpp, std::string(tooltip ? tooltip : "")));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_create: unexpected exception");
    return 0;
  }
}

native_taskbar_thumbnail_button_id_t native_taskbar_thumbnail_button_get_id(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return 0;
  }
  try {
    return self->GetId();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_get_id: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_get_id: unexpected exception");
    return 0;
  }
}

void native_taskbar_thumbnail_button_set_icon(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, native_image_t icon) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return;
  }
  try {
    auto icon_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(icon);
    self->SetIcon(icon_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_set_icon: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_set_icon: unexpected exception");
    return;
  }
}

native_image_t native_taskbar_thumbnail_button_get_icon(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetIcon());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_get_icon: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_get_icon: unexpected exception");
    return 0;
  }
}

void native_taskbar_thumbnail_button_set_tooltip(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, const char* tooltip) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return;
  }
  try {
    self->SetTooltip(std::string(tooltip ? tooltip : ""));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_set_tooltip: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_set_tooltip: unexpected exception");
    return;
  }
}

char* native_taskbar_thumbnail_button_get_tooltip(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetTooltip());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_get_tooltip: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_get_tooltip: unexpected exception");
    return nullptr;
  }
}

void native_taskbar_thumbnail_button_set_enabled(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, bool is_enabled) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return;
  }
  try {
    self->SetEnabled(is_enabled);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_set_enabled: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_set_enabled: unexpected exception");
    return;
  }
}

bool native_taskbar_thumbnail_button_is_enabled(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return false;
  }
  try {
    return self->IsEnabled();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_is_enabled: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_is_enabled: unexpected exception");
    return false;
  }
}

void native_taskbar_thumbnail_button_set_visible(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, bool is_visible) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return;
  }
  try {
    self->SetVisible(is_visible);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_set_visible: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_set_visible: unexpected exception");
    return;
  }
}

bool native_taskbar_thumbnail_button_is_visible(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return false;
  }
  try {
    return self->IsVisible();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_is_visible: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_is_visible: unexpected exception");
    return false;
  }
}

void native_taskbar_thumbnail_button_set_interactive(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, bool is_interactive) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return;
  }
  try {
    self->SetInteractive(is_interactive);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_set_interactive: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_set_interactive: unexpected exception");
    return;
  }
}

bool native_taskbar_thumbnail_button_is_interactive(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return false;
  }
  try {
    return self->IsInteractive();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_is_interactive: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_is_interactive: unexpected exception");
    return false;
  }
}

void native_taskbar_thumbnail_button_set_has_background(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, bool has_background) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return;
  }
  try {
    self->SetHasBackground(has_background);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_set_has_background: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_set_has_background: unexpected exception");
    return;
  }
}

bool native_taskbar_thumbnail_button_has_background(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return false;
  }
  try {
    return self->HasBackground();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_has_background: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_has_background: unexpected exception");
    return false;
  }
}

void native_taskbar_thumbnail_button_set_dismiss_on_click(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, bool is_dismiss_on_click) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return;
  }
  try {
    self->SetDismissOnClick(is_dismiss_on_click);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_set_dismiss_on_click: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_set_dismiss_on_click: unexpected exception");
    return;
  }
}

bool native_taskbar_thumbnail_button_is_dismiss_on_click(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return false;
  }
  try {
    return self->IsDismissOnClick();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_is_dismiss_on_click: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_taskbar_thumbnail_button_is_dismiss_on_click: unexpected exception");
    return false;
  }
}

void native_taskbar_thumbnail_button_free(native_taskbar_thumbnail_button_t taskbar_thumbnail_button) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(taskbar_thumbnail_button);
}

void native_taskbar_thumbnail_button_list_free(native_taskbar_thumbnail_button_list_t* list) {
  if (!list || !list->taskbar_thumbnail_buttons) {
    return;
  }
  for (long i = 0; i < list->count; ++i) {
    nativeapi::HandleTable::GetInstance().Release(list->taskbar_thumbnail_buttons[i]);
  }
  delete[] list->taskbar_thumbnail_buttons;
  list->taskbar_thumbnail_buttons = nullptr;
  list->count = 0;
}

void native_taskbar_thumbnail_button_list_release(native_taskbar_thumbnail_button_list_t* list) {
  if (!list) {
    return;
  }
  delete[] list->taskbar_thumbnail_buttons;
  list->taskbar_thumbnail_buttons = nullptr;
  list->count = 0;
}

native_listener_id_t native_taskbar_thumbnail_button_add_listener(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, native_taskbar_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) {
    return 0;
  }
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return 0;
  }
  try {
    return static_cast<native_listener_id_t>(self->AddListener<nativeapi::TaskbarEvent>(
        [callback, holder](const nativeapi::TaskbarEvent& event) {
          if (holder->revoked()) return;
          native_taskbar_event_t c_event = {};
          struct EventGuard {
            native_taskbar_event_t* value;
            ~EventGuard() { free_c_taskbar_event(value); }
          } guard{&c_event};
          if (!to_c_taskbar_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

native_listener_id_t native_taskbar_thumbnail_button_add_listener_async(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, native_taskbar_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) return 0;
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return 0;
  }
  try {
    auto registration = std::make_shared<nativeapi::capi::EventDeliveryRegistration>(holder);
    return static_cast<native_listener_id_t>(nativeapi::detail::EventListenerDispatch::AddListener<nativeapi::TaskbarEvent>(*self,
        [callback, registration](const nativeapi::TaskbarEvent& event) {
          if (registration->context->holder->revoked()) return;
          std::shared_ptr<nativeapi::EventRequest> request;
          auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
          native_event_delivery_t delivery = 0;
          try {
            auto payload = std::shared_ptr<native_taskbar_event_t>(new native_taskbar_event_t{}, [](native_taskbar_event_t* value) { free_c_taskbar_event(value); delete value; });
            if (!to_c_taskbar_event(event, payload.get())) { if (request) request->Cancel(); return; }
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

bool native_taskbar_thumbnail_button_remove_listener(native_taskbar_thumbnail_button_t taskbar_thumbnail_button, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(taskbar_thumbnail_button);
  if (!self) {
    return false;
  }
  try {
    return self->RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
}

bool native_window_taskbar_is_supported(void) {
  try {
    return nativeapi::WindowTaskbar::IsSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_is_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_is_supported: unexpected exception");
    return false;
  }
}

unsigned long native_window_taskbar_get_max_thumbnail_button_count(void) {
  try {
    return nativeapi::WindowTaskbar::GetMaxThumbnailButtonCount();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_max_thumbnail_button_count: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_max_thumbnail_button_count: unexpected exception");
    return 0;
  }
}

bool native_window_taskbar_set_progress_state(native_window_taskbar_t window_taskbar, native_taskbar_progress_state_t state) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return false;
  }
  try {
    return self->SetProgressState(to_cpp_taskbar_progress_state(state));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_set_progress_state: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_set_progress_state: unexpected exception");
    return false;
  }
}

native_taskbar_progress_state_t native_window_taskbar_get_progress_state(native_window_taskbar_t window_taskbar) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return (native_taskbar_progress_state_t)NATIVE_TASKBAR_PROGRESS_STATE_NONE;
  }
  try {
    return to_c_taskbar_progress_state(self->GetProgressState());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_progress_state: unexpected exception: " << e.what());
    return (native_taskbar_progress_state_t)NATIVE_TASKBAR_PROGRESS_STATE_NONE;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_progress_state: unexpected exception");
    return (native_taskbar_progress_state_t)NATIVE_TASKBAR_PROGRESS_STATE_NONE;
  }
}

bool native_window_taskbar_set_progress_value(native_window_taskbar_t window_taskbar, double progress) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return false;
  }
  try {
    return self->SetProgressValue(progress);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_set_progress_value: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_set_progress_value: unexpected exception");
    return false;
  }
}

double native_window_taskbar_get_progress_value(native_window_taskbar_t window_taskbar) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return 0;
  }
  try {
    return self->GetProgressValue();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_progress_value: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_progress_value: unexpected exception");
    return 0;
  }
}

bool native_window_taskbar_set_overlay_icon(native_window_taskbar_t window_taskbar, native_image_t icon, const char* description) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return false;
  }
  try {
    auto icon_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(icon);
    return self->SetOverlayIcon(icon_cpp, std::string(description ? description : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_set_overlay_icon: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_set_overlay_icon: unexpected exception");
    return false;
  }
}

native_image_t native_window_taskbar_get_overlay_icon(native_window_taskbar_t window_taskbar) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetOverlayIcon());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_overlay_icon: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_overlay_icon: unexpected exception");
    return 0;
  }
}

char* native_window_taskbar_get_overlay_icon_description(native_window_taskbar_t window_taskbar) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetOverlayIconDescription());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_overlay_icon_description: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_overlay_icon_description: unexpected exception");
    return nullptr;
  }
}

bool native_window_taskbar_set_thumbnail(native_window_taskbar_t window_taskbar, native_image_t thumbnail) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return false;
  }
  try {
    auto thumbnail_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(thumbnail);
    return self->SetThumbnail(thumbnail_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_set_thumbnail: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_set_thumbnail: unexpected exception");
    return false;
  }
}

native_image_t native_window_taskbar_get_thumbnail(native_window_taskbar_t window_taskbar) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetThumbnail());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_thumbnail: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_thumbnail: unexpected exception");
    return 0;
  }
}

bool native_window_taskbar_reset_thumbnail(native_window_taskbar_t window_taskbar) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return false;
  }
  try {
    return self->ResetThumbnail();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_reset_thumbnail: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_reset_thumbnail: unexpected exception");
    return false;
  }
}

bool native_window_taskbar_add_thumbnail_button(native_window_taskbar_t window_taskbar, native_taskbar_thumbnail_button_t button) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return false;
  }
  try {
    auto button_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(button);
    return self->AddThumbnailButton(button_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_add_thumbnail_button: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_add_thumbnail_button: unexpected exception");
    return false;
  }
}

bool native_window_taskbar_insert_thumbnail_button(native_window_taskbar_t window_taskbar, unsigned long index, native_taskbar_thumbnail_button_t button) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return false;
  }
  try {
    auto button_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(button);
    return self->InsertThumbnailButton(index, button_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_insert_thumbnail_button: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_insert_thumbnail_button: unexpected exception");
    return false;
  }
}

bool native_window_taskbar_remove_thumbnail_button(native_window_taskbar_t window_taskbar, native_taskbar_thumbnail_button_t button) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return false;
  }
  try {
    auto button_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TaskbarThumbnailButton>(button);
    return self->RemoveThumbnailButton(button_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_remove_thumbnail_button: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_remove_thumbnail_button: unexpected exception");
    return false;
  }
}

bool native_window_taskbar_remove_thumbnail_button_by_id(native_window_taskbar_t window_taskbar, native_taskbar_thumbnail_button_id_t button_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return false;
  }
  try {
    return self->RemoveThumbnailButtonById(button_id);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_remove_thumbnail_button_by_id: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_remove_thumbnail_button_by_id: unexpected exception");
    return false;
  }
}

bool native_window_taskbar_remove_thumbnail_button_at(native_window_taskbar_t window_taskbar, unsigned long index) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return false;
  }
  try {
    return self->RemoveThumbnailButtonAt(index);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_remove_thumbnail_button_at: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_remove_thumbnail_button_at: unexpected exception");
    return false;
  }
}

void native_window_taskbar_clear_thumbnail_buttons(native_window_taskbar_t window_taskbar) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return;
  }
  try {
    self->ClearThumbnailButtons();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_clear_thumbnail_buttons: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_clear_thumbnail_buttons: unexpected exception");
    return;
  }
}

unsigned long native_window_taskbar_get_thumbnail_button_count(native_window_taskbar_t window_taskbar) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return 0;
  }
  try {
    return self->GetThumbnailButtonCount();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_thumbnail_button_count: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_thumbnail_button_count: unexpected exception");
    return 0;
  }
}

native_taskbar_thumbnail_button_t native_window_taskbar_get_thumbnail_button_at(native_window_taskbar_t window_taskbar, unsigned long index) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetThumbnailButtonAt(index));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_thumbnail_button_at: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_thumbnail_button_at: unexpected exception");
    return 0;
  }
}

native_taskbar_thumbnail_button_t native_window_taskbar_get_thumbnail_button_by_id(native_window_taskbar_t window_taskbar, native_taskbar_thumbnail_button_id_t button_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetThumbnailButtonById(button_id));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_thumbnail_button_by_id: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_thumbnail_button_by_id: unexpected exception");
    return 0;
  }
}

native_taskbar_thumbnail_button_list_t native_window_taskbar_get_all_thumbnail_buttons(native_window_taskbar_t window_taskbar) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    native_taskbar_thumbnail_button_list_t empty = {};
    return empty;
  }
  try {
    const auto items = self->GetAllThumbnailButtons();
    native_taskbar_thumbnail_button_list_t list = {};
    if (items.empty()) {
      return list;
    }
    list.taskbar_thumbnail_buttons = new (std::nothrow) native_taskbar_thumbnail_button_t[items.size()]();
    if (!list.taskbar_thumbnail_buttons) {
      return list;
    }
    size_t inserted = 0;
    try {
      for (size_t i = 0; i < items.size(); ++i) {
        list.taskbar_thumbnail_buttons[i] = nativeapi::HandleTable::GetInstance().Insert(items[i]);
        ++inserted;
      }
    } catch (...) {
      for (size_t i = 0; i < inserted; ++i) {
        nativeapi::HandleTable::GetInstance().Release(list.taskbar_thumbnail_buttons[i]);
      }
      delete[] list.taskbar_thumbnail_buttons;
      list.taskbar_thumbnail_buttons = nullptr;
      list.count = 0;
      throw;
    }
    list.count = static_cast<long>(items.size());
    return list;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_all_thumbnail_buttons: unexpected exception: " << e.what());
    native_taskbar_thumbnail_button_list_t empty = {};
    return empty;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_get_all_thumbnail_buttons: unexpected exception");
    native_taskbar_thumbnail_button_list_t empty = {};
    return empty;
  }
}

bool native_window_taskbar_start_flashing(native_window_taskbar_t window_taskbar, native_taskbar_flash_options_t options) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return false;
  }
  try {
    nativeapi::TaskbarFlashOptions options_cpp = {};
    if (!try_to_cpp_taskbar_flash_options(options, options_cpp)) {
        return false;
    }
    return self->StartFlashing(options_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_start_flashing: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_start_flashing: unexpected exception");
    return false;
  }
}

bool native_window_taskbar_stop_flashing(native_window_taskbar_t window_taskbar) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return false;
  }
  try {
    return self->StopFlashing();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_stop_flashing: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_taskbar_stop_flashing: unexpected exception");
    return false;
  }
}

void native_window_taskbar_free(native_window_taskbar_t window_taskbar) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(window_taskbar);
}

native_listener_id_t native_window_taskbar_add_listener(native_window_taskbar_t window_taskbar, native_taskbar_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) {
    return 0;
  }
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return 0;
  }
  try {
    return static_cast<native_listener_id_t>(self->AddListener<nativeapi::TaskbarEvent>(
        [callback, holder](const nativeapi::TaskbarEvent& event) {
          if (holder->revoked()) return;
          native_taskbar_event_t c_event = {};
          struct EventGuard {
            native_taskbar_event_t* value;
            ~EventGuard() { free_c_taskbar_event(value); }
          } guard{&c_event};
          if (!to_c_taskbar_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

native_listener_id_t native_window_taskbar_add_listener_async(native_window_taskbar_t window_taskbar, native_taskbar_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) return 0;
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return 0;
  }
  try {
    auto registration = std::make_shared<nativeapi::capi::EventDeliveryRegistration>(holder);
    return static_cast<native_listener_id_t>(nativeapi::detail::EventListenerDispatch::AddListener<nativeapi::TaskbarEvent>(*self,
        [callback, registration](const nativeapi::TaskbarEvent& event) {
          if (registration->context->holder->revoked()) return;
          std::shared_ptr<nativeapi::EventRequest> request;
          auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
          native_event_delivery_t delivery = 0;
          try {
            auto payload = std::shared_ptr<native_taskbar_event_t>(new native_taskbar_event_t{}, [](native_taskbar_event_t* value) { free_c_taskbar_event(value); delete value; });
            if (!to_c_taskbar_event(event, payload.get())) { if (request) request->Cancel(); return; }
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

bool native_window_taskbar_remove_listener(native_window_taskbar_t window_taskbar, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowTaskbar>(window_taskbar);
  if (!self) {
    return false;
  }
  try {
    return self->RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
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

