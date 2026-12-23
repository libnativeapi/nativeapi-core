// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "window_c.h"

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
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../foundation/color.h"
#include "color_c.h"
#include "../foundation/event_request.h"
#include "event_request_c.h"
#include "../window_shape.h"
#include "window_shape_c.h"
#include "../window_shadow.h"
#include "window_shadow_c.h"
#include "../view.h"
#include "view_c.h"
#include "../window_taskbar.h"
#include "window_taskbar_c.h"
#include "../window.h"

native_window_t native_window_create(void) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::Window>());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_create: unexpected exception");
    return 0;
  }
}

native_window_t native_window_create_with_native_window(void* native_window) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::Window>(native_window));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_create_with_native_window: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_create_with_native_window: unexpected exception");
    return 0;
  }
}

bool native_window_is_close_supported(void) {
  try {
    return nativeapi::Window::IsCloseSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_close_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_close_supported: unexpected exception");
    return false;
  }
}

bool native_window_close(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->Close();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_close: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_close: unexpected exception");
    return false;
  }
}

native_window_id_t native_window_get_id(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return 0;
  }
  try {
    return self->GetId();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_id: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_id: unexpected exception");
    return 0;
  }
}

native_window_number_t native_window_get_native_number(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return 0;
  }
  try {
    return self->GetNativeNumber();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_native_number: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_native_number: unexpected exception");
    return 0;
  }
}

native_view_t native_window_get_content_view(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetContentView());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_content_view: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_content_view: unexpected exception");
    return 0;
  }
}

void native_window_focus(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->Focus();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_focus: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_focus: unexpected exception");
    return;
  }
}

void native_window_blur(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->Blur();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_blur: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_blur: unexpected exception");
    return;
  }
}

bool native_window_is_focused(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsFocused();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_focused: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_focused: unexpected exception");
    return false;
  }
}

unsigned int native_window_get_current_modifiers(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return 0;
  }
  try {
    return self->GetCurrentModifiers();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_current_modifiers: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_current_modifiers: unexpected exception");
    return 0;
  }
}

bool native_window_is_caps_lock_on(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsCapsLockOn();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_caps_lock_on: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_caps_lock_on: unexpected exception");
    return false;
  }
}

native_window_focus_id_t native_window_save_focus(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return 0;
  }
  try {
    return self->SaveFocus();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_save_focus: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_save_focus: unexpected exception");
    return 0;
  }
}

void native_window_clear_focus(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->ClearFocus();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_clear_focus: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_clear_focus: unexpected exception");
    return;
  }
}

bool native_window_restore_focus(native_window_t window, native_window_focus_id_t focus_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->RestoreFocus(focus_id);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_restore_focus: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_restore_focus: unexpected exception");
    return false;
  }
}

bool native_window_discard_saved_focus(native_window_t window, native_window_focus_id_t focus_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->DiscardSavedFocus(focus_id);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_discard_saved_focus: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_discard_saved_focus: unexpected exception");
    return false;
  }
}

bool native_window_is_text_composing(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsTextComposing();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_text_composing: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_text_composing: unexpected exception");
    return false;
  }
}

void native_window_show(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->Show();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_show: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_show: unexpected exception");
    return;
  }
}

void native_window_show_inactive(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->ShowInactive();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_show_inactive: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_show_inactive: unexpected exception");
    return;
  }
}

void native_window_hide(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->Hide();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_hide: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_hide: unexpected exception");
    return;
  }
}

bool native_window_is_visible(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsVisible();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_visible: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_visible: unexpected exception");
    return false;
  }
}

native_window_occlusion_state_t native_window_get_occlusion_state(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return (native_window_occlusion_state_t)NATIVE_WINDOW_OCCLUSION_STATE_UNKNOWN;
  }
  try {
    return to_c_window_occlusion_state(self->GetOcclusionState());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_occlusion_state: unexpected exception: " << e.what());
    return (native_window_occlusion_state_t)NATIVE_WINDOW_OCCLUSION_STATE_UNKNOWN;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_occlusion_state: unexpected exception");
    return (native_window_occlusion_state_t)NATIVE_WINDOW_OCCLUSION_STATE_UNKNOWN;
  }
}

bool native_window_is_occlusion_state_supported(void) {
  try {
    return nativeapi::Window::IsOcclusionStateSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_occlusion_state_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_occlusion_state_supported: unexpected exception");
    return false;
  }
}

void native_window_maximize(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->Maximize();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_maximize: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_maximize: unexpected exception");
    return;
  }
}

bool native_window_set_maximized_vertically(native_window_t window, bool is_maximized_vertically) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->SetMaximizedVertically(is_maximized_vertically);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_maximized_vertically: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_maximized_vertically: unexpected exception");
    return false;
  }
}

bool native_window_is_maximized_vertically(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsMaximizedVertically();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_maximized_vertically: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_maximized_vertically: unexpected exception");
    return false;
  }
}

bool native_window_is_vertical_maximize_supported(void) {
  try {
    return nativeapi::Window::IsVerticalMaximizeSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_vertical_maximize_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_vertical_maximize_supported: unexpected exception");
    return false;
  }
}

bool native_window_dock(native_window_t window, native_window_dock_side_t side, double width) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->Dock(to_cpp_window_dock_side(side), width);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_dock: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_dock: unexpected exception");
    return false;
  }
}

bool native_window_undock(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->Undock();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_undock: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_undock: unexpected exception");
    return false;
  }
}

native_window_dock_side_t native_window_get_dock_side(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return (native_window_dock_side_t)NATIVE_WINDOW_DOCK_SIDE_NONE;
  }
  try {
    return to_c_window_dock_side(self->GetDockSide());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_dock_side: unexpected exception: " << e.what());
    return (native_window_dock_side_t)NATIVE_WINDOW_DOCK_SIDE_NONE;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_dock_side: unexpected exception");
    return (native_window_dock_side_t)NATIVE_WINDOW_DOCK_SIDE_NONE;
  }
}

bool native_window_is_docking_supported(void) {
  try {
    return nativeapi::Window::IsDockingSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_docking_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_docking_supported: unexpected exception");
    return false;
  }
}

void native_window_unmaximize(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->Unmaximize();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_unmaximize: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_unmaximize: unexpected exception");
    return;
  }
}

bool native_window_is_maximized(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsMaximized();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_maximized: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_maximized: unexpected exception");
    return false;
  }
}

void native_window_minimize(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->Minimize();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_minimize: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_minimize: unexpected exception");
    return;
  }
}

void native_window_restore(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->Restore();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_restore: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_restore: unexpected exception");
    return;
  }
}

bool native_window_is_minimized(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsMinimized();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_minimized: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_minimized: unexpected exception");
    return false;
  }
}

void native_window_set_full_screen(native_window_t window, bool is_full_screen) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetFullScreen(is_full_screen);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_full_screen: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_full_screen: unexpected exception");
    return;
  }
}

bool native_window_is_full_screen(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsFullScreen();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_full_screen: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_full_screen: unexpected exception");
    return false;
  }
}

void native_window_set_bounds(native_window_t window, native_rectangle_t bounds) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    nativeapi::Rectangle bounds_cpp = {};
    if (!try_to_cpp_rectangle(bounds, bounds_cpp)) {
        return;
    }
    self->SetBounds(bounds_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_bounds: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_bounds: unexpected exception");
    return;
  }
}

bool native_window_animate_bounds(native_window_t window, native_rectangle_t bounds) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    nativeapi::Rectangle bounds_cpp = {};
    if (!try_to_cpp_rectangle(bounds, bounds_cpp)) {
        return false;
    }
    return self->AnimateBounds(bounds_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_animate_bounds: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_animate_bounds: unexpected exception");
    return false;
  }
}

bool native_window_is_bounds_animation_supported(void) {
  try {
    return nativeapi::Window::IsBoundsAnimationSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_bounds_animation_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_bounds_animation_supported: unexpected exception");
    return false;
  }
}

native_rectangle_t native_window_get_bounds(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    native_rectangle_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetBounds();
    return to_c_rectangle(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_bounds: unexpected exception: " << e.what());
    native_rectangle_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_bounds: unexpected exception");
    native_rectangle_t result = {};
    return result;
  }
}

void native_window_set_content_bounds(native_window_t window, native_rectangle_t bounds) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    nativeapi::Rectangle bounds_cpp = {};
    if (!try_to_cpp_rectangle(bounds, bounds_cpp)) {
        return;
    }
    self->SetContentBounds(bounds_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_content_bounds: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_content_bounds: unexpected exception");
    return;
  }
}

native_rectangle_t native_window_get_content_bounds(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    native_rectangle_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetContentBounds();
    return to_c_rectangle(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_content_bounds: unexpected exception: " << e.what());
    native_rectangle_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_content_bounds: unexpected exception");
    native_rectangle_t result = {};
    return result;
  }
}

native_point_t native_window_client_to_screen(native_window_t window, native_point_t client_point) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    native_point_t result = {};
    return result;
  }
  try {
    nativeapi::Point client_point_cpp = {};
    if (!try_to_cpp_point(client_point, client_point_cpp)) {
        native_point_t result = {};
        return result;
    }
    const auto cpp_result = self->ClientToScreen(client_point_cpp);
    return to_c_point(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_client_to_screen: unexpected exception: " << e.what());
    native_point_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_client_to_screen: unexpected exception");
    native_point_t result = {};
    return result;
  }
}

native_point_t native_window_screen_to_client(native_window_t window, native_point_t screen_point) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    native_point_t result = {};
    return result;
  }
  try {
    nativeapi::Point screen_point_cpp = {};
    if (!try_to_cpp_point(screen_point, screen_point_cpp)) {
        native_point_t result = {};
        return result;
    }
    const auto cpp_result = self->ScreenToClient(screen_point_cpp);
    return to_c_point(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_screen_to_client: unexpected exception: " << e.what());
    native_point_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_screen_to_client: unexpected exception");
    native_point_t result = {};
    return result;
  }
}

native_edge_insets_t native_window_get_frame_insets(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    native_edge_insets_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetFrameInsets();
    return to_c_edge_insets(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_frame_insets: unexpected exception: " << e.what());
    native_edge_insets_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_frame_insets: unexpected exception");
    native_edge_insets_t result = {};
    return result;
  }
}

void native_window_set_size(native_window_t window, native_size_t size, bool animate) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    nativeapi::Size size_cpp = {};
    if (!try_to_cpp_size(size, size_cpp)) {
        return;
    }
    self->SetSize(size_cpp, animate);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_size: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_size: unexpected exception");
    return;
  }
}

native_size_t native_window_get_size(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    native_size_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetSize();
    return to_c_size(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_size: unexpected exception: " << e.what());
    native_size_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_size: unexpected exception");
    native_size_t result = {};
    return result;
  }
}

void native_window_set_content_size(native_window_t window, native_size_t size) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    nativeapi::Size size_cpp = {};
    if (!try_to_cpp_size(size, size_cpp)) {
        return;
    }
    self->SetContentSize(size_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_content_size: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_content_size: unexpected exception");
    return;
  }
}

native_size_t native_window_get_content_size(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    native_size_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetContentSize();
    return to_c_size(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_content_size: unexpected exception: " << e.what());
    native_size_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_content_size: unexpected exception");
    native_size_t result = {};
    return result;
  }
}

void native_window_set_minimum_size(native_window_t window, native_size_t size) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    nativeapi::Size size_cpp = {};
    if (!try_to_cpp_size(size, size_cpp)) {
        return;
    }
    self->SetMinimumSize(size_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_minimum_size: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_minimum_size: unexpected exception");
    return;
  }
}

native_size_t native_window_get_minimum_size(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    native_size_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetMinimumSize();
    return to_c_size(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_minimum_size: unexpected exception: " << e.what());
    native_size_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_minimum_size: unexpected exception");
    native_size_t result = {};
    return result;
  }
}

void native_window_set_maximum_size(native_window_t window, native_size_t size) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    nativeapi::Size size_cpp = {};
    if (!try_to_cpp_size(size, size_cpp)) {
        return;
    }
    self->SetMaximumSize(size_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_maximum_size: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_maximum_size: unexpected exception");
    return;
  }
}

native_size_t native_window_get_maximum_size(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    native_size_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetMaximumSize();
    return to_c_size(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_maximum_size: unexpected exception: " << e.what());
    native_size_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_maximum_size: unexpected exception");
    native_size_t result = {};
    return result;
  }
}

void native_window_set_aspect_ratio(native_window_t window, double aspect_ratio) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetAspectRatio(aspect_ratio);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_aspect_ratio: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_aspect_ratio: unexpected exception");
    return;
  }
}

double native_window_get_aspect_ratio(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return 0;
  }
  try {
    return self->GetAspectRatio();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_aspect_ratio: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_aspect_ratio: unexpected exception");
    return 0;
  }
}

void native_window_set_resizable(native_window_t window, bool is_resizable) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetResizable(is_resizable);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_resizable: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_resizable: unexpected exception");
    return;
  }
}

bool native_window_is_resizable(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsResizable();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_resizable: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_resizable: unexpected exception");
    return false;
  }
}

void native_window_set_movable(native_window_t window, bool is_movable) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetMovable(is_movable);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_movable: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_movable: unexpected exception");
    return;
  }
}

bool native_window_is_movable(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsMovable();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_movable: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_movable: unexpected exception");
    return false;
  }
}

void native_window_set_minimizable(native_window_t window, bool is_minimizable) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetMinimizable(is_minimizable);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_minimizable: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_minimizable: unexpected exception");
    return;
  }
}

bool native_window_is_minimizable(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsMinimizable();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_minimizable: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_minimizable: unexpected exception");
    return false;
  }
}

void native_window_set_maximizable(native_window_t window, bool is_maximizable) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetMaximizable(is_maximizable);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_maximizable: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_maximizable: unexpected exception");
    return;
  }
}

bool native_window_is_maximizable(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsMaximizable();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_maximizable: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_maximizable: unexpected exception");
    return false;
  }
}

void native_window_set_full_screenable(native_window_t window, bool is_full_screenable) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetFullScreenable(is_full_screenable);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_full_screenable: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_full_screenable: unexpected exception");
    return;
  }
}

bool native_window_is_full_screenable(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsFullScreenable();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_full_screenable: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_full_screenable: unexpected exception");
    return false;
  }
}

void native_window_set_closable(native_window_t window, bool is_closable) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetClosable(is_closable);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_closable: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_closable: unexpected exception");
    return;
  }
}

bool native_window_is_closable(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsClosable();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_closable: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_closable: unexpected exception");
    return false;
  }
}

void native_window_set_window_control_buttons_visible(native_window_t window, bool is_visible) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetWindowControlButtonsVisible(is_visible);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_window_control_buttons_visible: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_window_control_buttons_visible: unexpected exception");
    return;
  }
}

bool native_window_is_window_control_buttons_visible(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsWindowControlButtonsVisible();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_window_control_buttons_visible: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_window_control_buttons_visible: unexpected exception");
    return false;
  }
}

void native_window_set_always_on_top(native_window_t window, bool is_always_on_top) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetAlwaysOnTop(is_always_on_top);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_always_on_top: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_always_on_top: unexpected exception");
    return;
  }
}

bool native_window_is_always_on_top(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsAlwaysOnTop();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_always_on_top: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_always_on_top: unexpected exception");
    return false;
  }
}

bool native_window_set_level(native_window_t window, native_window_level_t level) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->SetLevel(to_cpp_window_level(level));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_level: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_level: unexpected exception");
    return false;
  }
}

native_window_level_t native_window_get_level(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return (native_window_level_t)NATIVE_WINDOW_LEVEL_NORMAL;
  }
  try {
    return to_c_window_level(self->GetLevel());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_level: unexpected exception: " << e.what());
    return (native_window_level_t)NATIVE_WINDOW_LEVEL_NORMAL;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_level: unexpected exception");
    return (native_window_level_t)NATIVE_WINDOW_LEVEL_NORMAL;
  }
}

void native_window_set_always_on_bottom(native_window_t window, bool is_always_on_bottom) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetAlwaysOnBottom(is_always_on_bottom);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_always_on_bottom: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_always_on_bottom: unexpected exception");
    return;
  }
}

bool native_window_is_always_on_bottom(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsAlwaysOnBottom();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_always_on_bottom: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_always_on_bottom: unexpected exception");
    return false;
  }
}

bool native_window_set_parent_window(native_window_t window, native_window_t parent) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    auto parent_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(parent);
    return self->SetParentWindow(parent_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_parent_window: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_parent_window: unexpected exception");
    return false;
  }
}

native_window_t native_window_get_parent_window(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetParentWindow());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_parent_window: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_parent_window: unexpected exception");
    return 0;
  }
}

void native_window_set_non_activating(native_window_t window, bool is_non_activating) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetNonActivating(is_non_activating);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_non_activating: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_non_activating: unexpected exception");
    return;
  }
}

bool native_window_is_non_activating(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsNonActivating();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_non_activating: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_non_activating: unexpected exception");
    return false;
  }
}

bool native_window_set_light_dismiss(native_window_t window, bool is_light_dismiss) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->SetLightDismiss(is_light_dismiss);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_light_dismiss: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_light_dismiss: unexpected exception");
    return false;
  }
}

bool native_window_is_light_dismiss(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsLightDismiss();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_light_dismiss: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_light_dismiss: unexpected exception");
    return false;
  }
}

void native_window_set_position(native_window_t window, native_point_t point) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    nativeapi::Point point_cpp = {};
    if (!try_to_cpp_point(point, point_cpp)) {
        return;
    }
    self->SetPosition(point_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_position: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_position: unexpected exception");
    return;
  }
}

native_point_t native_window_get_position(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    native_point_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetPosition();
    return to_c_point(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_position: unexpected exception: " << e.what());
    native_point_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_position: unexpected exception");
    native_point_t result = {};
    return result;
  }
}

void native_window_center(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->Center();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_center: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_center: unexpected exception");
    return;
  }
}

void native_window_set_title(native_window_t window, const char* title) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetTitle(std::string(title ? title : ""));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_title: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_title: unexpected exception");
    return;
  }
}

char* native_window_get_title(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetTitle());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_title: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_title: unexpected exception");
    return nullptr;
  }
}

bool native_window_set_title_bar_colors(native_window_t window, native_color_t background, native_color_t foreground) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    nativeapi::Color background_cpp = {};
    if (!try_to_cpp_color(background, background_cpp)) {
        return false;
    }
    nativeapi::Color foreground_cpp = {};
    if (!try_to_cpp_color(foreground, foreground_cpp)) {
        return false;
    }
    return self->SetTitleBarColors(background_cpp, foreground_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_title_bar_colors: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_title_bar_colors: unexpected exception");
    return false;
  }
}

bool native_window_reset_title_bar_colors(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->ResetTitleBarColors();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_reset_title_bar_colors: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_reset_title_bar_colors: unexpected exception");
    return false;
  }
}

bool native_window_set_frameless(native_window_t window, bool is_frameless) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->SetFrameless(is_frameless);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_frameless: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_frameless: unexpected exception");
    return false;
  }
}

bool native_window_is_frameless(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsFrameless();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_frameless: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_frameless: unexpected exception");
    return false;
  }
}

void native_window_set_title_bar_style(native_window_t window, native_title_bar_style_t style) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetTitleBarStyle(to_cpp_title_bar_style(style));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_title_bar_style: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_title_bar_style: unexpected exception");
    return;
  }
}

native_title_bar_style_t native_window_get_title_bar_style(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return (native_title_bar_style_t)NATIVE_TITLE_BAR_STYLE_NORMAL;
  }
  try {
    return to_c_title_bar_style(self->GetTitleBarStyle());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_title_bar_style: unexpected exception: " << e.what());
    return (native_title_bar_style_t)NATIVE_TITLE_BAR_STYLE_NORMAL;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_title_bar_style: unexpected exception");
    return (native_title_bar_style_t)NATIVE_TITLE_BAR_STYLE_NORMAL;
  }
}

bool native_window_set_corner_preference(native_window_t window, native_window_corner_preference_t preference) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->SetCornerPreference(to_cpp_window_corner_preference(preference));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_corner_preference: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_corner_preference: unexpected exception");
    return false;
  }
}

native_window_corner_preference_t native_window_get_corner_preference(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return (native_window_corner_preference_t)NATIVE_WINDOW_CORNER_PREFERENCE_DEFAULT;
  }
  try {
    return to_c_window_corner_preference(self->GetCornerPreference());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_corner_preference: unexpected exception: " << e.what());
    return (native_window_corner_preference_t)NATIVE_WINDOW_CORNER_PREFERENCE_DEFAULT;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_corner_preference: unexpected exception");
    return (native_window_corner_preference_t)NATIVE_WINDOW_CORNER_PREFERENCE_DEFAULT;
  }
}

bool native_window_is_corner_preference_supported(void) {
  try {
    return nativeapi::Window::IsCornerPreferenceSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_corner_preference_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_corner_preference_supported: unexpected exception");
    return false;
  }
}

bool native_window_set_content_under_title_bar(native_window_t window, bool is_content_under_title_bar) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->SetContentUnderTitleBar(is_content_under_title_bar);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_content_under_title_bar: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_content_under_title_bar: unexpected exception");
    return false;
  }
}

bool native_window_is_content_under_title_bar(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsContentUnderTitleBar();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_content_under_title_bar: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_content_under_title_bar: unexpected exception");
    return false;
  }
}

bool native_window_is_content_under_title_bar_supported(void) {
  try {
    return nativeapi::Window::IsContentUnderTitleBarSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_content_under_title_bar_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_content_under_title_bar_supported: unexpected exception");
    return false;
  }
}

bool native_window_set_content_protection(native_window_t window, bool is_content_protected) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->SetContentProtection(is_content_protected);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_content_protection: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_content_protection: unexpected exception");
    return false;
  }
}

bool native_window_is_content_protected(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsContentProtected();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_content_protected: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_content_protected: unexpected exception");
    return false;
  }
}

bool native_window_is_content_protection_supported(void) {
  try {
    return nativeapi::Window::IsContentProtectionSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_content_protection_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_content_protection_supported: unexpected exception");
    return false;
  }
}

void native_window_set_has_shadow(native_window_t window, bool has_shadow) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetHasShadow(has_shadow);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_has_shadow: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_has_shadow: unexpected exception");
    return;
  }
}

bool native_window_has_shadow(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->HasShadow();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_has_shadow: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_has_shadow: unexpected exception");
    return false;
  }
}

bool native_window_set_custom_shadow(native_window_t window, native_window_shadow_t shadow) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    auto shadow_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowShadow>(shadow);
    return self->SetCustomShadow(shadow_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_custom_shadow: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_custom_shadow: unexpected exception");
    return false;
  }
}

native_window_shadow_t native_window_get_custom_shadow(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetCustomShadow());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_custom_shadow: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_custom_shadow: unexpected exception");
    return 0;
  }
}

void native_window_set_opacity(native_window_t window, float opacity) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetOpacity(opacity);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_opacity: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_opacity: unexpected exception");
    return;
  }
}

float native_window_get_opacity(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return 0;
  }
  try {
    return self->GetOpacity();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_opacity: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_opacity: unexpected exception");
    return 0;
  }
}

bool native_window_set_visual_effect(native_window_t window, native_visual_effect_t effect) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->SetVisualEffect(to_cpp_visual_effect(effect));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_visual_effect: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_visual_effect: unexpected exception");
    return false;
  }
}

native_visual_effect_t native_window_get_visual_effect(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return (native_visual_effect_t)NATIVE_VISUAL_EFFECT_NONE;
  }
  try {
    return to_c_visual_effect(self->GetVisualEffect());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_visual_effect: unexpected exception: " << e.what());
    return (native_visual_effect_t)NATIVE_VISUAL_EFFECT_NONE;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_visual_effect: unexpected exception");
    return (native_visual_effect_t)NATIVE_VISUAL_EFFECT_NONE;
  }
}

bool native_window_is_visual_effect_supported(native_visual_effect_t effect) {
  try {
    return nativeapi::Window::IsVisualEffectSupported(to_cpp_visual_effect(effect));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_visual_effect_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_visual_effect_supported: unexpected exception");
    return false;
  }
}

bool native_window_set_brightness(native_window_t window, native_brightness_t brightness) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->SetBrightness(to_cpp_brightness(brightness));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_brightness: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_brightness: unexpected exception");
    return false;
  }
}

native_brightness_t native_window_get_brightness(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return (native_brightness_t)NATIVE_BRIGHTNESS_SYSTEM;
  }
  try {
    return to_c_brightness(self->GetBrightness());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_brightness: unexpected exception: " << e.what());
    return (native_brightness_t)NATIVE_BRIGHTNESS_SYSTEM;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_brightness: unexpected exception");
    return (native_brightness_t)NATIVE_BRIGHTNESS_SYSTEM;
  }
}

bool native_window_is_brightness_supported(void) {
  try {
    return nativeapi::Window::IsBrightnessSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_brightness_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_brightness_supported: unexpected exception");
    return false;
  }
}

bool native_window_is_status_bar_window(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsStatusBarWindow();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_status_bar_window: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_status_bar_window: unexpected exception");
    return false;
  }
}

bool native_window_set_shape(native_window_t window, native_window_shape_t shape) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    auto shape_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowShape>(shape);
    return self->SetShape(shape_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_shape: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_shape: unexpected exception");
    return false;
  }
}

bool native_window_is_shaped(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsShaped();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_shaped: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_shaped: unexpected exception");
    return false;
  }
}

bool native_window_is_shape_supported(void) {
  try {
    return nativeapi::Window::IsShapeSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_shape_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_shape_supported: unexpected exception");
    return false;
  }
}

bool native_window_set_input_shape(native_window_t window, native_window_shape_t shape) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    auto shape_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowShape>(shape);
    return self->SetInputShape(shape_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_input_shape: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_input_shape: unexpected exception");
    return false;
  }
}

bool native_window_is_input_shaped(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsInputShaped();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_input_shaped: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_input_shaped: unexpected exception");
    return false;
  }
}

bool native_window_is_input_shape_supported(void) {
  try {
    return nativeapi::Window::IsInputShapeSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_input_shape_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_input_shape_supported: unexpected exception");
    return false;
  }
}

void native_window_set_background_color(native_window_t window, native_color_t color) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetBackgroundColor(color_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_background_color: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_background_color: unexpected exception");
    return;
  }
}

native_color_t native_window_get_background_color(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    native_color_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetBackgroundColor();
    return to_c_color(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_background_color: unexpected exception: " << e.what());
    native_color_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_background_color: unexpected exception");
    native_color_t result = {};
    return result;
  }
}

void native_window_set_visible_on_all_workspaces(native_window_t window, bool is_visible_on_all_workspaces) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetVisibleOnAllWorkspaces(is_visible_on_all_workspaces);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_visible_on_all_workspaces: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_visible_on_all_workspaces: unexpected exception");
    return;
  }
}

bool native_window_is_visible_on_all_workspaces(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsVisibleOnAllWorkspaces();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_visible_on_all_workspaces: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_visible_on_all_workspaces: unexpected exception");
    return false;
  }
}

bool native_window_set_visible_on_full_screen(native_window_t window, bool is_visible_on_full_screen) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->SetVisibleOnFullScreen(is_visible_on_full_screen);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_visible_on_full_screen: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_visible_on_full_screen: unexpected exception");
    return false;
  }
}

bool native_window_is_visible_on_full_screen(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsVisibleOnFullScreen();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_visible_on_full_screen: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_visible_on_full_screen: unexpected exception");
    return false;
  }
}

bool native_window_is_visible_on_full_screen_supported(void) {
  try {
    return nativeapi::Window::IsVisibleOnFullScreenSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_visible_on_full_screen_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_visible_on_full_screen_supported: unexpected exception");
    return false;
  }
}

bool native_window_grab_keyboard(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->GrabKeyboard();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_grab_keyboard: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_grab_keyboard: unexpected exception");
    return false;
  }
}

bool native_window_ungrab_keyboard(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->UngrabKeyboard();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_ungrab_keyboard: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_ungrab_keyboard: unexpected exception");
    return false;
  }
}

bool native_window_is_keyboard_grabbed(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsKeyboardGrabbed();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_keyboard_grabbed: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_keyboard_grabbed: unexpected exception");
    return false;
  }
}

bool native_window_is_keyboard_grab_supported(void) {
  try {
    return nativeapi::Window::IsKeyboardGrabSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_keyboard_grab_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_keyboard_grab_supported: unexpected exception");
    return false;
  }
}

void native_window_set_visible_in_taskbar(native_window_t window, bool is_visible_in_taskbar) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetVisibleInTaskbar(is_visible_in_taskbar);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_visible_in_taskbar: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_visible_in_taskbar: unexpected exception");
    return;
  }
}

bool native_window_is_visible_in_taskbar(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsVisibleInTaskbar();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_visible_in_taskbar: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_visible_in_taskbar: unexpected exception");
    return false;
  }
}

native_window_taskbar_t native_window_get_taskbar(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetTaskbar());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_taskbar: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_taskbar: unexpected exception");
    return 0;
  }
}

bool native_window_set_ignore_mouse_events(native_window_t window, bool is_ignore_mouse_events, bool forward) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->SetIgnoreMouseEvents(is_ignore_mouse_events, forward);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_ignore_mouse_events: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_ignore_mouse_events: unexpected exception");
    return false;
  }
}

bool native_window_is_ignore_mouse_events(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsIgnoreMouseEvents();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_ignore_mouse_events: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_ignore_mouse_events: unexpected exception");
    return false;
  }
}

bool native_window_is_mouse_move_forwarding_enabled(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsMouseMoveForwardingEnabled();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_mouse_move_forwarding_enabled: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_mouse_move_forwarding_enabled: unexpected exception");
    return false;
  }
}

bool native_window_is_mouse_move_forwarding_supported(void) {
  try {
    return nativeapi::Window::IsMouseMoveForwardingSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_mouse_move_forwarding_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_mouse_move_forwarding_supported: unexpected exception");
    return false;
  }
}

void native_window_set_focusable(native_window_t window, bool is_focusable) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->SetFocusable(is_focusable);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_focusable: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_focusable: unexpected exception");
    return;
  }
}

bool native_window_is_focusable(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->IsFocusable();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_focusable: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_focusable: unexpected exception");
    return false;
  }
}

bool native_window_show_system_menu(native_window_t window, native_point_t position) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    nativeapi::Point position_cpp = {};
    if (!try_to_cpp_point(position, position_cpp)) {
        return false;
    }
    return self->ShowSystemMenu(position_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_show_system_menu: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_show_system_menu: unexpected exception");
    return false;
  }
}

bool native_window_is_system_menu_supported(void) {
  try {
    return nativeapi::Window::IsSystemMenuSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_system_menu_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_system_menu_supported: unexpected exception");
    return false;
  }
}

bool native_window_set_maximize_button_bounds(native_window_t window, native_rectangle_t bounds) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    nativeapi::Rectangle bounds_cpp = {};
    if (!try_to_cpp_rectangle(bounds, bounds_cpp)) {
        return false;
    }
    return self->SetMaximizeButtonBounds(bounds_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_maximize_button_bounds: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_set_maximize_button_bounds: unexpected exception");
    return false;
  }
}

native_rectangle_t native_window_get_maximize_button_bounds(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    native_rectangle_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetMaximizeButtonBounds();
    return to_c_rectangle(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_maximize_button_bounds: unexpected exception: " << e.what());
    native_rectangle_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_get_maximize_button_bounds: unexpected exception");
    native_rectangle_t result = {};
    return result;
  }
}

bool native_window_is_maximize_button_bounds_supported(void) {
  try {
    return nativeapi::Window::IsMaximizeButtonBoundsSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_maximize_button_bounds_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_is_maximize_button_bounds_supported: unexpected exception");
    return false;
  }
}

bool native_window_perform_title_bar_double_click(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->PerformTitleBarDoubleClick();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_perform_title_bar_double_click: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_perform_title_bar_double_click: unexpected exception");
    return false;
  }
}

void native_window_start_dragging(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->StartDragging();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_start_dragging: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_start_dragging: unexpected exception");
    return;
  }
}

void native_window_start_resizing(native_window_t window, native_resize_edge_t edge) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return;
  }
  try {
    self->StartResizing(to_cpp_resize_edge(edge));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_start_resizing: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_window_start_resizing: unexpected exception");
    return;
  }
}

void* native_window_get_native_object(native_window_t window) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return nullptr;
  }
  return self->GetNativeObject();
}

void native_window_free(native_window_t window) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(window);
}

void native_window_list_free(native_window_list_t* list) {
  if (!list || !list->windows) {
    return;
  }
  for (long i = 0; i < list->count; ++i) {
    nativeapi::HandleTable::GetInstance().Release(list->windows[i]);
  }
  delete[] list->windows;
  list->windows = nullptr;
  list->count = 0;
}

void native_window_list_release(native_window_list_t* list) {
  if (!list) {
    return;
  }
  delete[] list->windows;
  list->windows = nullptr;
  list->count = 0;
}

native_listener_id_t native_window_add_listener(native_window_t window, native_window_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) {
    return 0;
  }
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return 0;
  }
  try {
    return static_cast<native_listener_id_t>(self->AddListener<nativeapi::WindowEvent>(
        [callback, holder](const nativeapi::WindowEvent& event) {
          if (holder->revoked()) return;
          native_window_event_t c_event = {};
          struct EventGuard {
            native_window_event_t* value;
            ~EventGuard() { free_c_window_event(value); }
          } guard{&c_event};
          if (!to_c_window_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

native_listener_id_t native_window_add_listener_async(native_window_t window, native_window_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) return 0;
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return 0;
  }
  try {
    auto registration = std::make_shared<nativeapi::capi::EventDeliveryRegistration>(holder);
    return static_cast<native_listener_id_t>(nativeapi::detail::EventListenerDispatch::AddListener<nativeapi::WindowEvent>(*self,
        [callback, registration](const nativeapi::WindowEvent& event) {
          if (registration->context->holder->revoked()) return;
          std::shared_ptr<nativeapi::EventRequest> request;
          if (const auto* typed = dynamic_cast<const nativeapi::WindowCloseRequestedEvent*>(&event)) request = typed->GetRequest();
          auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
          native_event_delivery_t delivery = 0;
          try {
            auto payload = std::shared_ptr<native_window_event_t>(new native_window_event_t{}, [](native_window_event_t* value) { free_c_window_event(value); delete value; });
            if (!to_c_window_event(event, payload.get())) { if (request) request->Cancel(); return; }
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

bool native_window_remove_listener(native_window_t window, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  if (!self) {
    return false;
  }
  try {
    return self->RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
}

bool to_c_window_event(const nativeapi::WindowEvent& event, native_window_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_window_event_t{};
  out->window_id = event.GetWindowId();
  if (const auto* typed = dynamic_cast<const nativeapi::WindowFocusedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_FOCUSED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowBlurredEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_BLURRED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowMinimizedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_MINIMIZED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowMaximizedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_MAXIMIZED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowRestoredEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_RESTORED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowMovedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_MOVED;
    out->data.moved.new_position = to_c_point(typed->GetNewPosition());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowResizedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_RESIZED;
    out->data.resized.new_size = to_c_size(typed->GetNewSize());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowCreatedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_CREATED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowClosedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_CLOSED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowEnteredFullScreenEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_ENTERED_FULL_SCREEN;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowExitedFullScreenEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_EXITED_FULL_SCREEN;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowCloseRequestedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_CLOSE_REQUESTED;
    out->data.close_requested.request = nativeapi::HandleTable::GetInstance().Insert(typed->GetRequest());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowPropertyChangedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_PROPERTY_CHANGED;
    out->data.property_changed.property = to_c_window_property(typed->GetProperty());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowOcclusionChangedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_OCCLUSION_CHANGED;
    out->data.occlusion_changed.occlusion_state = to_c_window_occlusion_state(typed->GetOcclusionState());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowDockedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_DOCKED;
    out->data.docked.side = to_c_window_dock_side(typed->GetSide());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowUndockedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_UNDOCKED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowScaleFactorChangedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_SCALE_FACTOR_CHANGED;
    out->data.scale_factor_changed.scale_factor = typed->GetScaleFactor();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowDismissRequestedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_DISMISS_REQUESTED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowModifiersChangedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_MODIFIERS_CHANGED;
    out->data.modifiers_changed.modifiers = typed->GetModifiers();
    return true;
  }
  return false;
}

void free_c_window_event(native_window_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_WINDOW_EVENT_TYPE_CLOSE_REQUESTED) {
    nativeapi::HandleTable::GetInstance().Release(value->data.close_requested.request);
    value->data.close_requested.request = 0;
  }
}

