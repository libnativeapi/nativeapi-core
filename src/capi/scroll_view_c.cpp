// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "scroll_view_c.h"
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../view.h"
#include "view_c.h"
#include "../scroll_view.h"

native_scroll_view_t native_scroll_view_create(void) {
  return nativeapi::capi::Call<native_scroll_view_t>("native_scroll_view_create", 0, [&]() -> native_scroll_view_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::ScrollView>()); });
}

native_view_t native_scroll_view_get_content_view(native_scroll_view_t scroll_view) {
  return nativeapi::capi::WithHandle<nativeapi::ScrollView, native_view_t>(scroll_view, "native_scroll_view_get_content_view", 0, [&](const auto& self) -> native_view_t { return nativeapi::capi::Insert(self->GetContentView()); });
}

void native_scroll_view_set_content_size(native_scroll_view_t scroll_view, native_size_t size) {
  nativeapi::capi::WithHandleVoid<nativeapi::ScrollView>(scroll_view, "native_scroll_view_set_content_size", [&](const auto& self) {
    nativeapi::Size size_cpp = {};
    if (!try_to_cpp_size(size, size_cpp)) {
        return;
    }
    self->SetContentSize(size_cpp);
  });
}

native_size_t native_scroll_view_get_content_size(native_scroll_view_t scroll_view) {
  return nativeapi::capi::WithHandle<nativeapi::ScrollView, native_size_t>(scroll_view, "native_scroll_view_get_content_size", native_size_t{}, [&](const auto& self) -> native_size_t { return to_c_size(self->GetContentSize()); });
}

void native_scroll_view_set_scroll_axes(native_scroll_view_t scroll_view, bool horizontal, bool vertical) {
  nativeapi::capi::WithHandleVoid<nativeapi::ScrollView>(scroll_view, "native_scroll_view_set_scroll_axes", [&](const auto& self) { self->SetScrollAxes(horizontal, vertical); });
}

bool native_scroll_view_is_horizontal_scroll_enabled(native_scroll_view_t scroll_view) {
  return nativeapi::capi::WithHandle<nativeapi::ScrollView, bool>(scroll_view, "native_scroll_view_is_horizontal_scroll_enabled", false, [&](const auto& self) -> bool { return self->IsHorizontalScrollEnabled(); });
}

bool native_scroll_view_is_vertical_scroll_enabled(native_scroll_view_t scroll_view) {
  return nativeapi::capi::WithHandle<nativeapi::ScrollView, bool>(scroll_view, "native_scroll_view_is_vertical_scroll_enabled", false, [&](const auto& self) -> bool { return self->IsVerticalScrollEnabled(); });
}

void native_scroll_view_set_shows_scroll_indicators(native_scroll_view_t scroll_view, bool show) {
  nativeapi::capi::WithHandleVoid<nativeapi::ScrollView>(scroll_view, "native_scroll_view_set_shows_scroll_indicators", [&](const auto& self) { self->SetShowsScrollIndicators(show); });
}

bool native_scroll_view_get_shows_scroll_indicators(native_scroll_view_t scroll_view) {
  return nativeapi::capi::WithHandle<nativeapi::ScrollView, bool>(scroll_view, "native_scroll_view_get_shows_scroll_indicators", false, [&](const auto& self) -> bool { return self->GetShowsScrollIndicators(); });
}

void native_scroll_view_set_scroll_offset(native_scroll_view_t scroll_view, native_point_t offset, bool animated) {
  nativeapi::capi::WithHandleVoid<nativeapi::ScrollView>(scroll_view, "native_scroll_view_set_scroll_offset", [&](const auto& self) {
    nativeapi::Point offset_cpp = {};
    if (!try_to_cpp_point(offset, offset_cpp)) {
        return;
    }
    self->SetScrollOffset(offset_cpp, animated);
  });
}

native_point_t native_scroll_view_get_scroll_offset(native_scroll_view_t scroll_view) {
  return nativeapi::capi::WithHandle<nativeapi::ScrollView, native_point_t>(scroll_view, "native_scroll_view_get_scroll_offset", native_point_t{}, [&](const auto& self) -> native_point_t { return to_c_point(self->GetScrollOffset()); });
}

void native_scroll_view_set_scrolled_handler(native_scroll_view_t scroll_view, native_scroll_view_set_scrolled_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::ScrollView>(scroll_view, "native_scroll_view_set_scrolled_handler", [&](const auto& self) {
    std::optional<std::function<void(double, double)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](double arg0, double arg1) { if (!handler_holder->revoked()) handler(arg0, arg1, handler_holder->get()); };
    }
    self->SetScrolledHandler(handler_cpp);
  });
}

void native_scroll_view_free(native_scroll_view_t scroll_view) { nativeapi::capi::Release(scroll_view); }

