// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "window_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../foundation/color.h"
#include "color_c.h"
#include "../foundation/event_request.h"
#include "event_request_c.h"
#include "../image.h"
#include "image_c.h"
#include "../window_shape.h"
#include "window_shape_c.h"
#include "../window_shadow.h"
#include "window_shadow_c.h"
#include "../view.h"
#include "view_c.h"
#include "../window_taskbar.h"
#include "window_taskbar_c.h"
#include "../window.h"

void native_popup_window_options_free(native_popup_window_options_t* value) { (void)value; }

native_window_t native_window_create(void) {
  return nativeapi::capi::Call<native_window_t>("native_window_create", 0, [&]() -> native_window_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::Window>()); });
}

native_window_t native_window_create_with_native_window(void* native_window) {
  return nativeapi::capi::Call<native_window_t>("native_window_create_with_native_window", 0, [&]() -> native_window_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::Window>(native_window)); });
}

bool native_window_is_close_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_close_supported", false, [&]() -> bool { return nativeapi::Window::IsCloseSupported(); });
}

bool native_window_close(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_close", false, [&](const auto& self) -> bool { return self->Close(); });
}

native_window_id_t native_window_get_id(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_window_id_t>(window, "native_window_get_id", 0, [&](const auto& self) -> native_window_id_t { return self->GetId(); });
}

native_window_number_t native_window_get_native_number(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_window_number_t>(window, "native_window_get_native_number", 0, [&](const auto& self) -> native_window_number_t { return self->GetNativeNumber(); });
}

native_view_t native_window_get_content_view(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_view_t>(window, "native_window_get_content_view", 0, [&](const auto& self) -> native_view_t { return nativeapi::capi::Insert(self->GetContentView()); });
}

native_image_t native_window_capture_content_image(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_image_t>(window, "native_window_capture_content_image", 0, [&](const auto& self) -> native_image_t { return nativeapi::capi::Insert(self->CaptureContentImage()); });
}

void native_window_focus(native_window_t window) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_focus", [&](const auto& self) { self->Focus(); });
}

void native_window_blur(native_window_t window) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_blur", [&](const auto& self) { self->Blur(); });
}

bool native_window_is_focused(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_focused", false, [&](const auto& self) -> bool { return self->IsFocused(); });
}

bool native_window_is_key_window(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_key_window", false, [&](const auto& self) -> bool { return self->IsKeyWindow(); });
}

bool native_window_is_key_window_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_key_window_supported", false, [&]() -> bool { return nativeapi::Window::IsKeyWindowSupported(); });
}

bool native_window_is_main_window(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_main_window", false, [&](const auto& self) -> bool { return self->IsMainWindow(); });
}

bool native_window_is_main_window_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_main_window_supported", false, [&]() -> bool { return nativeapi::Window::IsMainWindowSupported(); });
}

unsigned int native_window_get_current_modifiers(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, unsigned int>(window, "native_window_get_current_modifiers", 0, [&](const auto& self) -> unsigned int { return self->GetCurrentModifiers(); });
}

bool native_window_is_caps_lock_on(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_caps_lock_on", false, [&](const auto& self) -> bool { return self->IsCapsLockOn(); });
}

native_window_focus_id_t native_window_save_focus(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_window_focus_id_t>(window, "native_window_save_focus", 0, [&](const auto& self) -> native_window_focus_id_t { return self->SaveFocus(); });
}

void native_window_clear_focus(native_window_t window) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_clear_focus", [&](const auto& self) { self->ClearFocus(); });
}

bool native_window_restore_focus(native_window_t window, native_window_focus_id_t focus_id) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_restore_focus", false, [&](const auto& self) -> bool { return self->RestoreFocus(focus_id); });
}

bool native_window_discard_saved_focus(native_window_t window, native_window_focus_id_t focus_id) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_discard_saved_focus", false, [&](const auto& self) -> bool { return self->DiscardSavedFocus(focus_id); });
}

bool native_window_is_text_composing(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_text_composing", false, [&](const auto& self) -> bool { return self->IsTextComposing(); });
}

void native_window_show(native_window_t window) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_show", [&](const auto& self) { self->Show(); });
}

void native_window_show_inactive(native_window_t window) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_show_inactive", [&](const auto& self) { self->ShowInactive(); });
}

void native_window_hide(native_window_t window) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_hide", [&](const auto& self) { self->Hide(); });
}

bool native_window_is_visible(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_visible", false, [&](const auto& self) -> bool { return self->IsVisible(); });
}

native_window_occlusion_state_t native_window_get_occlusion_state(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_window_occlusion_state_t>(window, "native_window_get_occlusion_state", static_cast<native_window_occlusion_state_t>(NATIVE_WINDOW_OCCLUSION_STATE_UNKNOWN), [&](const auto& self) -> native_window_occlusion_state_t { return to_c_window_occlusion_state(self->GetOcclusionState()); });
}

bool native_window_is_occlusion_state_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_occlusion_state_supported", false, [&]() -> bool { return nativeapi::Window::IsOcclusionStateSupported(); });
}

void native_window_maximize(native_window_t window) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_maximize", [&](const auto& self) { self->Maximize(); });
}

bool native_window_set_maximized_vertically(native_window_t window, bool is_maximized_vertically) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_maximized_vertically", false, [&](const auto& self) -> bool { return self->SetMaximizedVertically(is_maximized_vertically); });
}

bool native_window_is_maximized_vertically(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_maximized_vertically", false, [&](const auto& self) -> bool { return self->IsMaximizedVertically(); });
}

bool native_window_is_vertical_maximize_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_vertical_maximize_supported", false, [&]() -> bool { return nativeapi::Window::IsVerticalMaximizeSupported(); });
}

bool native_window_dock(native_window_t window, native_window_dock_side_t side, double width) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_dock", false, [&](const auto& self) -> bool { return self->Dock(to_cpp_window_dock_side(side), width); });
}

bool native_window_undock(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_undock", false, [&](const auto& self) -> bool { return self->Undock(); });
}

native_window_dock_side_t native_window_get_dock_side(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_window_dock_side_t>(window, "native_window_get_dock_side", static_cast<native_window_dock_side_t>(NATIVE_WINDOW_DOCK_SIDE_NONE), [&](const auto& self) -> native_window_dock_side_t { return to_c_window_dock_side(self->GetDockSide()); });
}

bool native_window_is_docking_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_docking_supported", false, [&]() -> bool { return nativeapi::Window::IsDockingSupported(); });
}

void native_window_unmaximize(native_window_t window) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_unmaximize", [&](const auto& self) { self->Unmaximize(); });
}

bool native_window_is_maximized(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_maximized", false, [&](const auto& self) -> bool { return self->IsMaximized(); });
}

void native_window_minimize(native_window_t window) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_minimize", [&](const auto& self) { self->Minimize(); });
}

void native_window_restore(native_window_t window) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_restore", [&](const auto& self) { self->Restore(); });
}

bool native_window_is_minimized(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_minimized", false, [&](const auto& self) -> bool { return self->IsMinimized(); });
}

void native_window_set_full_screen(native_window_t window, bool is_full_screen) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_full_screen", [&](const auto& self) { self->SetFullScreen(is_full_screen); });
}

bool native_window_is_full_screen(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_full_screen", false, [&](const auto& self) -> bool { return self->IsFullScreen(); });
}

void native_window_set_bounds(native_window_t window, native_rectangle_t bounds) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_bounds", [&](const auto& self) {
    nativeapi::Rectangle bounds_cpp = {};
    if (!try_to_cpp_rectangle(bounds, bounds_cpp)) {
        return;
    }
    self->SetBounds(bounds_cpp);
  });
}

bool native_window_animate_bounds(native_window_t window, native_rectangle_t bounds) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_animate_bounds", false, [&](const auto& self) -> bool {
    nativeapi::Rectangle bounds_cpp = {};
    if (!try_to_cpp_rectangle(bounds, bounds_cpp)) {
        return false;
    }
    return self->AnimateBounds(bounds_cpp);
  });
}

bool native_window_is_bounds_animation_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_bounds_animation_supported", false, [&]() -> bool { return nativeapi::Window::IsBoundsAnimationSupported(); });
}

native_rectangle_t native_window_get_bounds(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_rectangle_t>(window, "native_window_get_bounds", native_rectangle_t{}, [&](const auto& self) -> native_rectangle_t { return to_c_rectangle(self->GetBounds()); });
}

void native_window_set_content_bounds(native_window_t window, native_rectangle_t bounds) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_content_bounds", [&](const auto& self) {
    nativeapi::Rectangle bounds_cpp = {};
    if (!try_to_cpp_rectangle(bounds, bounds_cpp)) {
        return;
    }
    self->SetContentBounds(bounds_cpp);
  });
}

native_rectangle_t native_window_get_content_bounds(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_rectangle_t>(window, "native_window_get_content_bounds", native_rectangle_t{}, [&](const auto& self) -> native_rectangle_t { return to_c_rectangle(self->GetContentBounds()); });
}

native_point_t native_window_client_to_screen(native_window_t window, native_point_t client_point) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_point_t>(window, "native_window_client_to_screen", native_point_t{}, [&](const auto& self) -> native_point_t {
    nativeapi::Point client_point_cpp = {};
    if (!try_to_cpp_point(client_point, client_point_cpp)) {
        return native_point_t{};
    }
    return to_c_point(self->ClientToScreen(client_point_cpp));
  });
}

native_point_t native_window_screen_to_client(native_window_t window, native_point_t screen_point) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_point_t>(window, "native_window_screen_to_client", native_point_t{}, [&](const auto& self) -> native_point_t {
    nativeapi::Point screen_point_cpp = {};
    if (!try_to_cpp_point(screen_point, screen_point_cpp)) {
        return native_point_t{};
    }
    return to_c_point(self->ScreenToClient(screen_point_cpp));
  });
}

native_rectangle_t native_window_client_rect_to_screen(native_window_t window, native_rectangle_t client_rect) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_rectangle_t>(window, "native_window_client_rect_to_screen", native_rectangle_t{}, [&](const auto& self) -> native_rectangle_t {
    nativeapi::Rectangle client_rect_cpp = {};
    if (!try_to_cpp_rectangle(client_rect, client_rect_cpp)) {
        return native_rectangle_t{};
    }
    return to_c_rectangle(self->ClientRectToScreen(client_rect_cpp));
  });
}

native_rectangle_t native_window_screen_rect_to_client(native_window_t window, native_rectangle_t screen_rect) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_rectangle_t>(window, "native_window_screen_rect_to_client", native_rectangle_t{}, [&](const auto& self) -> native_rectangle_t {
    nativeapi::Rectangle screen_rect_cpp = {};
    if (!try_to_cpp_rectangle(screen_rect, screen_rect_cpp)) {
        return native_rectangle_t{};
    }
    return to_c_rectangle(self->ScreenRectToClient(screen_rect_cpp));
  });
}

native_edge_insets_t native_window_get_frame_insets(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_edge_insets_t>(window, "native_window_get_frame_insets", native_edge_insets_t{}, [&](const auto& self) -> native_edge_insets_t { return to_c_edge_insets(self->GetFrameInsets()); });
}

double native_window_get_scale_factor(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, double>(window, "native_window_get_scale_factor", 0, [&](const auto& self) -> double { return self->GetScaleFactor(); });
}

void native_window_set_size(native_window_t window, native_size_t size, bool animate) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_size", [&](const auto& self) {
    nativeapi::Size size_cpp = {};
    if (!try_to_cpp_size(size, size_cpp)) {
        return;
    }
    self->SetSize(size_cpp, animate);
  });
}

native_size_t native_window_get_size(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_size_t>(window, "native_window_get_size", native_size_t{}, [&](const auto& self) -> native_size_t { return to_c_size(self->GetSize()); });
}

void native_window_set_content_size(native_window_t window, native_size_t size) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_content_size", [&](const auto& self) {
    nativeapi::Size size_cpp = {};
    if (!try_to_cpp_size(size, size_cpp)) {
        return;
    }
    self->SetContentSize(size_cpp);
  });
}

native_size_t native_window_get_content_size(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_size_t>(window, "native_window_get_content_size", native_size_t{}, [&](const auto& self) -> native_size_t { return to_c_size(self->GetContentSize()); });
}

void native_window_set_minimum_size(native_window_t window, native_size_t size) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_minimum_size", [&](const auto& self) {
    nativeapi::Size size_cpp = {};
    if (!try_to_cpp_size(size, size_cpp)) {
        return;
    }
    self->SetMinimumSize(size_cpp);
  });
}

native_size_t native_window_get_minimum_size(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_size_t>(window, "native_window_get_minimum_size", native_size_t{}, [&](const auto& self) -> native_size_t { return to_c_size(self->GetMinimumSize()); });
}

void native_window_set_maximum_size(native_window_t window, native_size_t size) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_maximum_size", [&](const auto& self) {
    nativeapi::Size size_cpp = {};
    if (!try_to_cpp_size(size, size_cpp)) {
        return;
    }
    self->SetMaximumSize(size_cpp);
  });
}

native_size_t native_window_get_maximum_size(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_size_t>(window, "native_window_get_maximum_size", native_size_t{}, [&](const auto& self) -> native_size_t { return to_c_size(self->GetMaximumSize()); });
}

void native_window_set_aspect_ratio(native_window_t window, double aspect_ratio) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_aspect_ratio", [&](const auto& self) { self->SetAspectRatio(aspect_ratio); });
}

double native_window_get_aspect_ratio(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, double>(window, "native_window_get_aspect_ratio", 0, [&](const auto& self) -> double { return self->GetAspectRatio(); });
}

void native_window_set_resizable(native_window_t window, bool is_resizable) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_resizable", [&](const auto& self) { self->SetResizable(is_resizable); });
}

bool native_window_is_resizable(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_resizable", false, [&](const auto& self) -> bool { return self->IsResizable(); });
}

void native_window_set_movable(native_window_t window, bool is_movable) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_movable", [&](const auto& self) { self->SetMovable(is_movable); });
}

bool native_window_is_movable(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_movable", false, [&](const auto& self) -> bool { return self->IsMovable(); });
}

void native_window_set_minimizable(native_window_t window, bool is_minimizable) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_minimizable", [&](const auto& self) { self->SetMinimizable(is_minimizable); });
}

bool native_window_is_minimizable(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_minimizable", false, [&](const auto& self) -> bool { return self->IsMinimizable(); });
}

void native_window_set_maximizable(native_window_t window, bool is_maximizable) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_maximizable", [&](const auto& self) { self->SetMaximizable(is_maximizable); });
}

bool native_window_is_maximizable(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_maximizable", false, [&](const auto& self) -> bool { return self->IsMaximizable(); });
}

void native_window_set_full_screenable(native_window_t window, bool is_full_screenable) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_full_screenable", [&](const auto& self) { self->SetFullScreenable(is_full_screenable); });
}

bool native_window_is_full_screenable(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_full_screenable", false, [&](const auto& self) -> bool { return self->IsFullScreenable(); });
}

void native_window_set_closable(native_window_t window, bool is_closable) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_closable", [&](const auto& self) { self->SetClosable(is_closable); });
}

bool native_window_is_closable(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_closable", false, [&](const auto& self) -> bool { return self->IsClosable(); });
}

void native_window_set_window_control_buttons_visible(native_window_t window, bool is_visible) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_window_control_buttons_visible", [&](const auto& self) { self->SetWindowControlButtonsVisible(is_visible); });
}

bool native_window_is_window_control_buttons_visible(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_window_control_buttons_visible", false, [&](const auto& self) -> bool { return self->IsWindowControlButtonsVisible(); });
}

void native_window_set_always_on_top(native_window_t window, bool is_always_on_top) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_always_on_top", [&](const auto& self) { self->SetAlwaysOnTop(is_always_on_top); });
}

bool native_window_is_always_on_top(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_always_on_top", false, [&](const auto& self) -> bool { return self->IsAlwaysOnTop(); });
}

bool native_window_set_level(native_window_t window, native_window_level_t level) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_level", false, [&](const auto& self) -> bool { return self->SetLevel(to_cpp_window_level(level)); });
}

native_window_level_t native_window_get_level(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_window_level_t>(window, "native_window_get_level", static_cast<native_window_level_t>(NATIVE_WINDOW_LEVEL_NORMAL), [&](const auto& self) -> native_window_level_t { return to_c_window_level(self->GetLevel()); });
}

void native_window_set_always_on_bottom(native_window_t window, bool is_always_on_bottom) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_always_on_bottom", [&](const auto& self) { self->SetAlwaysOnBottom(is_always_on_bottom); });
}

bool native_window_is_always_on_bottom(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_always_on_bottom", false, [&](const auto& self) -> bool { return self->IsAlwaysOnBottom(); });
}

bool native_window_set_parent_window(native_window_t window, native_window_t parent) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_parent_window", false, [&](const auto& self) -> bool {
    auto parent_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(parent);
    return self->SetParentWindow(parent_cpp);
  });
}

native_window_t native_window_get_parent_window(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_window_t>(window, "native_window_get_parent_window", 0, [&](const auto& self) -> native_window_t { return nativeapi::capi::Insert(self->GetParentWindow()); });
}

void native_window_set_non_activating(native_window_t window, bool is_non_activating) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_non_activating", [&](const auto& self) { self->SetNonActivating(is_non_activating); });
}

bool native_window_is_non_activating(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_non_activating", false, [&](const auto& self) -> bool { return self->IsNonActivating(); });
}

bool native_window_set_light_dismiss(native_window_t window, bool is_light_dismiss) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_light_dismiss", false, [&](const auto& self) -> bool { return self->SetLightDismiss(is_light_dismiss); });
}

bool native_window_is_light_dismiss(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_light_dismiss", false, [&](const auto& self) -> bool { return self->IsLightDismiss(); });
}

bool native_window_set_popup_window(native_window_t window, native_window_t parent, native_popup_window_options_t options) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_popup_window", false, [&](const auto& self) -> bool {
    auto parent_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(parent);
    nativeapi::PopupWindowOptions options_cpp = {};
    if (!try_to_cpp_popup_window_options(options, options_cpp)) {
        return false;
    }
    return self->SetPopupWindow(parent_cpp, options_cpp);
  });
}

bool native_window_is_popup_window(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_popup_window", false, [&](const auto& self) -> bool { return self->IsPopupWindow(); });
}

native_popup_window_options_t native_window_get_popup_window_options(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_popup_window_options_t>(window, "native_window_get_popup_window_options", native_popup_window_options_t{}, [&](const auto& self) -> native_popup_window_options_t { return to_c_popup_window_options(self->GetPopupWindowOptions()); });
}

void native_window_set_position(native_window_t window, native_point_t point) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_position", [&](const auto& self) {
    nativeapi::Point point_cpp = {};
    if (!try_to_cpp_point(point, point_cpp)) {
        return;
    }
    self->SetPosition(point_cpp);
  });
}

native_point_t native_window_get_position(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_point_t>(window, "native_window_get_position", native_point_t{}, [&](const auto& self) -> native_point_t { return to_c_point(self->GetPosition()); });
}

bool native_window_is_positioning_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_positioning_supported", false, [&]() -> bool { return nativeapi::Window::IsPositioningSupported(); });
}

void native_window_center(native_window_t window) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_center", [&](const auto& self) { self->Center(); });
}

void native_window_center_on_active_display(native_window_t window) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_center_on_active_display", [&](const auto& self) { self->CenterOnActiveDisplay(); });
}

void native_window_set_title(native_window_t window, const char* title) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_title", [&](const auto& self) { self->SetTitle(std::string(title ? title : "")); });
}

char* native_window_get_title(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, char*>(window, "native_window_get_title", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetTitle()); });
}

bool native_window_set_title_bar_colors(native_window_t window, native_color_t background, native_color_t foreground) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_title_bar_colors", false, [&](const auto& self) -> bool {
    nativeapi::Color background_cpp = {};
    if (!try_to_cpp_color(background, background_cpp)) {
        return false;
    }
    nativeapi::Color foreground_cpp = {};
    if (!try_to_cpp_color(foreground, foreground_cpp)) {
        return false;
    }
    return self->SetTitleBarColors(background_cpp, foreground_cpp);
  });
}

bool native_window_reset_title_bar_colors(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_reset_title_bar_colors", false, [&](const auto& self) -> bool { return self->ResetTitleBarColors(); });
}

bool native_window_set_frameless(native_window_t window, bool is_frameless) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_frameless", false, [&](const auto& self) -> bool { return self->SetFrameless(is_frameless); });
}

bool native_window_is_frameless(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_frameless", false, [&](const auto& self) -> bool { return self->IsFrameless(); });
}

void native_window_set_title_bar_style(native_window_t window, native_title_bar_style_t style) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_title_bar_style", [&](const auto& self) { self->SetTitleBarStyle(to_cpp_title_bar_style(style)); });
}

native_title_bar_style_t native_window_get_title_bar_style(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_title_bar_style_t>(window, "native_window_get_title_bar_style", static_cast<native_title_bar_style_t>(NATIVE_TITLE_BAR_STYLE_NORMAL), [&](const auto& self) -> native_title_bar_style_t { return to_c_title_bar_style(self->GetTitleBarStyle()); });
}

bool native_window_set_corner_preference(native_window_t window, native_window_corner_preference_t preference) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_corner_preference", false, [&](const auto& self) -> bool { return self->SetCornerPreference(to_cpp_window_corner_preference(preference)); });
}

native_window_corner_preference_t native_window_get_corner_preference(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_window_corner_preference_t>(window, "native_window_get_corner_preference", static_cast<native_window_corner_preference_t>(NATIVE_WINDOW_CORNER_PREFERENCE_DEFAULT), [&](const auto& self) -> native_window_corner_preference_t { return to_c_window_corner_preference(self->GetCornerPreference()); });
}

bool native_window_is_corner_preference_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_corner_preference_supported", false, [&]() -> bool { return nativeapi::Window::IsCornerPreferenceSupported(); });
}

bool native_window_set_corner_radius(native_window_t window, double radius) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_corner_radius", false, [&](const auto& self) -> bool { return self->SetCornerRadius(radius); });
}

double native_window_get_corner_radius(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, double>(window, "native_window_get_corner_radius", 0, [&](const auto& self) -> double { return self->GetCornerRadius(); });
}

bool native_window_has_attached_sheet(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_has_attached_sheet", false, [&](const auto& self) -> bool { return self->HasAttachedSheet(); });
}

void native_window_set_accessibility_title(native_window_t window, const char* title) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_accessibility_title", [&](const auto& self) { self->SetAccessibilityTitle(std::string(title ? title : "")); });
}

char* native_window_get_accessibility_title(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, char*>(window, "native_window_get_accessibility_title", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetAccessibilityTitle()); });
}

void native_window_set_close_button_accessibility_identifier(native_window_t window, const char* identifier) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_close_button_accessibility_identifier", [&](const auto& self) { self->SetCloseButtonAccessibilityIdentifier(std::string(identifier ? identifier : "")); });
}

char* native_window_get_close_button_accessibility_identifier(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, char*>(window, "native_window_get_close_button_accessibility_identifier", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetCloseButtonAccessibilityIdentifier()); });
}

bool native_window_set_content_under_title_bar(native_window_t window, bool is_content_under_title_bar) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_content_under_title_bar", false, [&](const auto& self) -> bool { return self->SetContentUnderTitleBar(is_content_under_title_bar); });
}

bool native_window_is_content_under_title_bar(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_content_under_title_bar", false, [&](const auto& self) -> bool { return self->IsContentUnderTitleBar(); });
}

bool native_window_is_content_under_title_bar_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_content_under_title_bar_supported", false, [&]() -> bool { return nativeapi::Window::IsContentUnderTitleBarSupported(); });
}

bool native_window_set_content_protection(native_window_t window, bool is_content_protected) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_content_protection", false, [&](const auto& self) -> bool { return self->SetContentProtection(is_content_protected); });
}

bool native_window_is_content_protected(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_content_protected", false, [&](const auto& self) -> bool { return self->IsContentProtected(); });
}

bool native_window_is_content_protection_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_content_protection_supported", false, [&]() -> bool { return nativeapi::Window::IsContentProtectionSupported(); });
}

void native_window_set_has_shadow(native_window_t window, bool has_shadow) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_has_shadow", [&](const auto& self) { self->SetHasShadow(has_shadow); });
}

bool native_window_has_shadow(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_has_shadow", false, [&](const auto& self) -> bool { return self->HasShadow(); });
}

bool native_window_set_custom_shadow(native_window_t window, native_window_shadow_t shadow) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_custom_shadow", false, [&](const auto& self) -> bool {
    auto shadow_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowShadow>(shadow);
    return self->SetCustomShadow(shadow_cpp);
  });
}

native_window_shadow_t native_window_get_custom_shadow(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_window_shadow_t>(window, "native_window_get_custom_shadow", 0, [&](const auto& self) -> native_window_shadow_t { return nativeapi::capi::Insert(self->GetCustomShadow()); });
}

void native_window_set_opacity(native_window_t window, float opacity) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_opacity", [&](const auto& self) { self->SetOpacity(opacity); });
}

float native_window_get_opacity(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, float>(window, "native_window_get_opacity", 0, [&](const auto& self) -> float { return self->GetOpacity(); });
}

bool native_window_set_visual_effect(native_window_t window, native_visual_effect_t effect) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_visual_effect", false, [&](const auto& self) -> bool { return self->SetVisualEffect(to_cpp_visual_effect(effect)); });
}

native_visual_effect_t native_window_get_visual_effect(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_visual_effect_t>(window, "native_window_get_visual_effect", static_cast<native_visual_effect_t>(NATIVE_VISUAL_EFFECT_NONE), [&](const auto& self) -> native_visual_effect_t { return to_c_visual_effect(self->GetVisualEffect()); });
}

bool native_window_is_visual_effect_supported(native_visual_effect_t effect) {
  return nativeapi::capi::Call<bool>("native_window_is_visual_effect_supported", false, [&]() -> bool { return nativeapi::Window::IsVisualEffectSupported(to_cpp_visual_effect(effect)); });
}

bool native_window_set_brightness(native_window_t window, native_brightness_t brightness) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_brightness", false, [&](const auto& self) -> bool { return self->SetBrightness(to_cpp_brightness(brightness)); });
}

native_brightness_t native_window_get_brightness(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_brightness_t>(window, "native_window_get_brightness", static_cast<native_brightness_t>(NATIVE_BRIGHTNESS_SYSTEM), [&](const auto& self) -> native_brightness_t { return to_c_brightness(self->GetBrightness()); });
}

bool native_window_is_brightness_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_brightness_supported", false, [&]() -> bool { return nativeapi::Window::IsBrightnessSupported(); });
}

bool native_window_is_status_bar_window(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_status_bar_window", false, [&](const auto& self) -> bool { return self->IsStatusBarWindow(); });
}

bool native_window_set_shape(native_window_t window, native_window_shape_t shape) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_shape", false, [&](const auto& self) -> bool {
    auto shape_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowShape>(shape);
    return self->SetShape(shape_cpp);
  });
}

bool native_window_is_shaped(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_shaped", false, [&](const auto& self) -> bool { return self->IsShaped(); });
}

bool native_window_is_shape_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_shape_supported", false, [&]() -> bool { return nativeapi::Window::IsShapeSupported(); });
}

bool native_window_set_input_shape(native_window_t window, native_window_shape_t shape) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_input_shape", false, [&](const auto& self) -> bool {
    auto shape_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::WindowShape>(shape);
    return self->SetInputShape(shape_cpp);
  });
}

bool native_window_is_input_shaped(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_input_shaped", false, [&](const auto& self) -> bool { return self->IsInputShaped(); });
}

bool native_window_is_input_shape_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_input_shape_supported", false, [&]() -> bool { return nativeapi::Window::IsInputShapeSupported(); });
}

void native_window_set_background_color(native_window_t window, native_color_t color) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_background_color", [&](const auto& self) {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetBackgroundColor(color_cpp);
  });
}

native_color_t native_window_get_background_color(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_color_t>(window, "native_window_get_background_color", native_color_t{}, [&](const auto& self) -> native_color_t { return to_c_color(self->GetBackgroundColor()); });
}

void native_window_set_visible_on_all_workspaces(native_window_t window, bool is_visible_on_all_workspaces) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_visible_on_all_workspaces", [&](const auto& self) { self->SetVisibleOnAllWorkspaces(is_visible_on_all_workspaces); });
}

bool native_window_is_visible_on_all_workspaces(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_visible_on_all_workspaces", false, [&](const auto& self) -> bool { return self->IsVisibleOnAllWorkspaces(); });
}

bool native_window_set_visible_on_full_screen(native_window_t window, bool is_visible_on_full_screen) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_visible_on_full_screen", false, [&](const auto& self) -> bool { return self->SetVisibleOnFullScreen(is_visible_on_full_screen); });
}

bool native_window_is_visible_on_full_screen(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_visible_on_full_screen", false, [&](const auto& self) -> bool { return self->IsVisibleOnFullScreen(); });
}

bool native_window_is_visible_on_full_screen_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_visible_on_full_screen_supported", false, [&]() -> bool { return nativeapi::Window::IsVisibleOnFullScreenSupported(); });
}

bool native_window_grab_keyboard(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_grab_keyboard", false, [&](const auto& self) -> bool { return self->GrabKeyboard(); });
}

bool native_window_ungrab_keyboard(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_ungrab_keyboard", false, [&](const auto& self) -> bool { return self->UngrabKeyboard(); });
}

bool native_window_is_keyboard_grabbed(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_keyboard_grabbed", false, [&](const auto& self) -> bool { return self->IsKeyboardGrabbed(); });
}

bool native_window_is_keyboard_grab_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_keyboard_grab_supported", false, [&]() -> bool { return nativeapi::Window::IsKeyboardGrabSupported(); });
}

void native_window_set_visible_in_taskbar(native_window_t window, bool is_visible_in_taskbar) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_visible_in_taskbar", [&](const auto& self) { self->SetVisibleInTaskbar(is_visible_in_taskbar); });
}

bool native_window_is_visible_in_taskbar(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_visible_in_taskbar", false, [&](const auto& self) -> bool { return self->IsVisibleInTaskbar(); });
}

native_window_taskbar_t native_window_get_taskbar(native_window_t window) {
#if defined(NATIVEAPI_EXCLUDE_WINDOW_TASKBAR)
  (void)window;
  return 0;
#else
  return nativeapi::capi::WithHandle<nativeapi::Window, native_window_taskbar_t>(window, "native_window_get_taskbar", 0, [&](const auto& self) -> native_window_taskbar_t { return nativeapi::capi::Insert(self->GetTaskbar()); });
#endif
}

bool native_window_set_ignore_mouse_events(native_window_t window, bool is_ignore_mouse_events, bool forward) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_ignore_mouse_events", false, [&](const auto& self) -> bool { return self->SetIgnoreMouseEvents(is_ignore_mouse_events, forward); });
}

bool native_window_is_ignore_mouse_events(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_ignore_mouse_events", false, [&](const auto& self) -> bool { return self->IsIgnoreMouseEvents(); });
}

bool native_window_is_mouse_move_forwarding_enabled(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_mouse_move_forwarding_enabled", false, [&](const auto& self) -> bool { return self->IsMouseMoveForwardingEnabled(); });
}

bool native_window_is_mouse_move_forwarding_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_mouse_move_forwarding_supported", false, [&]() -> bool { return nativeapi::Window::IsMouseMoveForwardingSupported(); });
}

void native_window_set_focusable(native_window_t window, bool is_focusable) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_set_focusable", [&](const auto& self) { self->SetFocusable(is_focusable); });
}

bool native_window_is_focusable(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_focusable", false, [&](const auto& self) -> bool { return self->IsFocusable(); });
}

bool native_window_show_system_menu(native_window_t window, native_point_t position) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_show_system_menu", false, [&](const auto& self) -> bool {
    nativeapi::Point position_cpp = {};
    if (!try_to_cpp_point(position, position_cpp)) {
        return false;
    }
    return self->ShowSystemMenu(position_cpp);
  });
}

bool native_window_is_system_menu_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_system_menu_supported", false, [&]() -> bool { return nativeapi::Window::IsSystemMenuSupported(); });
}

bool native_window_set_maximize_button_bounds(native_window_t window, native_rectangle_t bounds) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_maximize_button_bounds", false, [&](const auto& self) -> bool {
    nativeapi::Rectangle bounds_cpp = {};
    if (!try_to_cpp_rectangle(bounds, bounds_cpp)) {
        return false;
    }
    return self->SetMaximizeButtonBounds(bounds_cpp);
  });
}

native_rectangle_t native_window_get_maximize_button_bounds(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_rectangle_t>(window, "native_window_get_maximize_button_bounds", native_rectangle_t{}, [&](const auto& self) -> native_rectangle_t { return to_c_rectangle(self->GetMaximizeButtonBounds()); });
}

bool native_window_is_maximize_button_bounds_supported(void) {
  return nativeapi::capi::Call<bool>("native_window_is_maximize_button_bounds_supported", false, [&]() -> bool { return nativeapi::Window::IsMaximizeButtonBoundsSupported(); });
}

bool native_window_perform_title_bar_double_click(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_perform_title_bar_double_click", false, [&](const auto& self) -> bool { return self->PerformTitleBarDoubleClick(); });
}

void native_window_start_dragging(native_window_t window) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_start_dragging", [&](const auto& self) { self->StartDragging(); });
}

void native_window_start_resizing(native_window_t window, native_resize_edge_t edge) {
  nativeapi::capi::WithHandleVoid<nativeapi::Window>(window, "native_window_start_resizing", [&](const auto& self) { self->StartResizing(to_cpp_resize_edge(edge)); });
}

native_edge_insets_t native_window_get_safe_area_insets(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_edge_insets_t>(window, "native_window_get_safe_area_insets", native_edge_insets_t{}, [&](const auto& self) -> native_edge_insets_t { return to_c_edge_insets(self->GetSafeAreaInsets()); });
}

native_edge_insets_t native_window_get_keyboard_insets(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_edge_insets_t>(window, "native_window_get_keyboard_insets", native_edge_insets_t{}, [&](const auto& self) -> native_edge_insets_t { return to_c_edge_insets(self->GetKeyboardInsets()); });
}

bool native_window_set_edge_to_edge(native_window_t window, bool is_edge_to_edge) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_edge_to_edge", false, [&](const auto& self) -> bool { return self->SetEdgeToEdge(is_edge_to_edge); });
}

bool native_window_is_edge_to_edge(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_edge_to_edge", false, [&](const auto& self) -> bool { return self->IsEdgeToEdge(); });
}

bool native_window_set_system_bar_content_brightness(native_window_t window, native_brightness_t brightness) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_system_bar_content_brightness", false, [&](const auto& self) -> bool { return self->SetSystemBarContentBrightness(to_cpp_brightness(brightness)); });
}

native_brightness_t native_window_get_system_bar_content_brightness(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_brightness_t>(window, "native_window_get_system_bar_content_brightness", static_cast<native_brightness_t>(NATIVE_BRIGHTNESS_SYSTEM), [&](const auto& self) -> native_brightness_t { return to_c_brightness(self->GetSystemBarContentBrightness()); });
}

bool native_window_set_keep_screen_on(native_window_t window, bool is_keep_screen_on) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_keep_screen_on", false, [&](const auto& self) -> bool { return self->SetKeepScreenOn(is_keep_screen_on); });
}

bool native_window_is_keep_screen_on(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_is_keep_screen_on", false, [&](const auto& self) -> bool { return self->IsKeepScreenOn(); });
}

bool native_window_set_preferred_orientation(native_window_t window, native_window_orientation_t orientation) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_preferred_orientation", false, [&](const auto& self) -> bool { return self->SetPreferredOrientation(to_cpp_window_orientation(orientation)); });
}

native_window_orientation_t native_window_get_preferred_orientation(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, native_window_orientation_t>(window, "native_window_get_preferred_orientation", static_cast<native_window_orientation_t>(NATIVE_WINDOW_ORIENTATION_UNSPECIFIED), [&](const auto& self) -> native_window_orientation_t { return to_c_window_orientation(self->GetPreferredOrientation()); });
}

bool native_window_set_screen_luminance(native_window_t window, double luminance) {
  return nativeapi::capi::WithHandle<nativeapi::Window, bool>(window, "native_window_set_screen_luminance", false, [&](const auto& self) -> bool { return self->SetScreenLuminance(luminance); });
}

double native_window_get_screen_luminance(native_window_t window) {
  return nativeapi::capi::WithHandle<nativeapi::Window, double>(window, "native_window_get_screen_luminance", 0, [&](const auto& self) -> double { return self->GetScreenLuminance(); });
}

void* native_window_get_native_object(native_window_t window) { return nativeapi::capi::GetNativeObject<nativeapi::Window>(window); }
void native_window_free(native_window_t window) { nativeapi::capi::Release(window); }
void native_window_list_free(native_window_list_t* list) { nativeapi::capi::FreeHandleList<native_window_list_t, native_window_t, &native_window_list_t::windows>(list); }
void native_window_list_release(native_window_list_t* list) { nativeapi::capi::ReleaseHandleList<native_window_list_t, native_window_t, &native_window_list_t::windows>(list); }

native_listener_id_t native_window_add_listener(native_window_t window, native_window_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::WindowEvent, native_window_event_t, to_c_window_event, free_c_window_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_window_add_listener_async(native_window_t window, native_window_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::WindowEvent, native_window_event_t, to_c_window_event, free_c_window_event>(*self, callback, std::move(holder), [](const nativeapi::WindowEvent& event) -> std::shared_ptr<nativeapi::EventRequest> {
    std::shared_ptr<nativeapi::EventRequest> request;
    if (const auto* typed = dynamic_cast<const nativeapi::WindowCloseRequestedEvent*>(&event)) request = typed->GetRequest();
    return request;
  }) : 0;
}

bool native_window_remove_listener(native_window_t window, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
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
  if (const auto* typed = dynamic_cast<const nativeapi::WindowSafeAreaInsetsChangedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_SAFE_AREA_INSETS_CHANGED;
    out->data.safe_area_insets_changed.safe_area_insets = to_c_edge_insets(typed->GetSafeAreaInsets());
    out->data.safe_area_insets_changed.keyboard_insets = to_c_edge_insets(typed->GetKeyboardInsets());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowBecameKeyEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_BECAME_KEY;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowResignedKeyEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_RESIGNED_KEY;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowBecameMainEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_BECAME_MAIN;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowResignedMainEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_RESIGNED_MAIN;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::WindowPasteRequestedEvent*>(&event)) {
    out->type = NATIVE_WINDOW_EVENT_TYPE_PASTE_REQUESTED;
    (void)typed;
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

