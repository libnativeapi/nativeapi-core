// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "window_taskbar_c.h"

#include <cstdio>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "string_utils_c.h"
#include "user_data.h"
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_create");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_get_id");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_set_icon");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_get_icon");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_set_tooltip");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_get_tooltip");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_set_enabled");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_is_enabled");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_set_visible");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_is_visible");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_set_interactive");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_is_interactive");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_set_has_background");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_has_background");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_set_dismiss_on_click");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_taskbar_thumbnail_button_is_dismiss_on_click");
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
          if (!to_c_taskbar_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
          free_c_taskbar_event(&c_event);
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_is_supported");
    return false;
  }
}

unsigned long native_window_taskbar_get_max_thumbnail_button_count(void) {
  try {
    return nativeapi::WindowTaskbar::GetMaxThumbnailButtonCount();
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_get_max_thumbnail_button_count");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_set_progress_state");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_get_progress_state");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_set_progress_value");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_get_progress_value");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_set_overlay_icon");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_get_overlay_icon");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_get_overlay_icon_description");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_set_thumbnail");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_get_thumbnail");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_reset_thumbnail");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_add_thumbnail_button");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_insert_thumbnail_button");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_remove_thumbnail_button");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_remove_thumbnail_button_by_id");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_remove_thumbnail_button_at");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_clear_thumbnail_buttons");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_get_thumbnail_button_count");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_get_thumbnail_button_at");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_get_thumbnail_button_by_id");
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
    list.taskbar_thumbnail_buttons = new (std::nothrow) native_taskbar_thumbnail_button_t[items.size()];
    if (!list.taskbar_thumbnail_buttons) {
      return list;
    }
    for (size_t i = 0; i < items.size(); ++i) {
      list.taskbar_thumbnail_buttons[i] = nativeapi::HandleTable::GetInstance().Insert(items[i]);
    }
    list.count = static_cast<long>(items.size());
    return list;
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_get_all_thumbnail_buttons");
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
    auto options_cpp = to_cpp_taskbar_flash_options(options);
    return self->StartFlashing(options_cpp);
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_start_flashing");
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
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_window_taskbar_stop_flashing");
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
          if (!to_c_taskbar_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
          free_c_taskbar_event(&c_event);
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

