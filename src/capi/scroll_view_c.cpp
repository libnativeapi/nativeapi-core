// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "scroll_view_c.h"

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
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../view.h"
#include "view_c.h"
#include "../scroll_view.h"

native_scroll_view_t native_scroll_view_create(void) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::ScrollView>());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_create: unexpected exception");
    return 0;
  }
}

native_view_t native_scroll_view_get_content_view(native_scroll_view_t scroll_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ScrollView>(scroll_view);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetContentView());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_get_content_view: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_get_content_view: unexpected exception");
    return 0;
  }
}

void native_scroll_view_set_content_size(native_scroll_view_t scroll_view, native_size_t size) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ScrollView>(scroll_view);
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
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_set_content_size: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_set_content_size: unexpected exception");
    return;
  }
}

native_size_t native_scroll_view_get_content_size(native_scroll_view_t scroll_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ScrollView>(scroll_view);
  if (!self) {
    native_size_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetContentSize();
    return to_c_size(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_get_content_size: unexpected exception: " << e.what());
    native_size_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_get_content_size: unexpected exception");
    native_size_t result = {};
    return result;
  }
}

void native_scroll_view_set_scroll_axes(native_scroll_view_t scroll_view, bool horizontal, bool vertical) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ScrollView>(scroll_view);
  if (!self) {
    return;
  }
  try {
    self->SetScrollAxes(horizontal, vertical);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_set_scroll_axes: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_set_scroll_axes: unexpected exception");
    return;
  }
}

bool native_scroll_view_is_horizontal_scroll_enabled(native_scroll_view_t scroll_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ScrollView>(scroll_view);
  if (!self) {
    return false;
  }
  try {
    return self->IsHorizontalScrollEnabled();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_is_horizontal_scroll_enabled: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_is_horizontal_scroll_enabled: unexpected exception");
    return false;
  }
}

bool native_scroll_view_is_vertical_scroll_enabled(native_scroll_view_t scroll_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ScrollView>(scroll_view);
  if (!self) {
    return false;
  }
  try {
    return self->IsVerticalScrollEnabled();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_is_vertical_scroll_enabled: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_is_vertical_scroll_enabled: unexpected exception");
    return false;
  }
}

void native_scroll_view_set_shows_scroll_indicators(native_scroll_view_t scroll_view, bool show) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ScrollView>(scroll_view);
  if (!self) {
    return;
  }
  try {
    self->SetShowsScrollIndicators(show);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_set_shows_scroll_indicators: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_set_shows_scroll_indicators: unexpected exception");
    return;
  }
}

bool native_scroll_view_get_shows_scroll_indicators(native_scroll_view_t scroll_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ScrollView>(scroll_view);
  if (!self) {
    return false;
  }
  try {
    return self->GetShowsScrollIndicators();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_get_shows_scroll_indicators: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_get_shows_scroll_indicators: unexpected exception");
    return false;
  }
}

void native_scroll_view_set_scroll_offset(native_scroll_view_t scroll_view, native_point_t offset, bool animated) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ScrollView>(scroll_view);
  if (!self) {
    return;
  }
  try {
    nativeapi::Point offset_cpp = {};
    if (!try_to_cpp_point(offset, offset_cpp)) {
        return;
    }
    self->SetScrollOffset(offset_cpp, animated);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_set_scroll_offset: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_set_scroll_offset: unexpected exception");
    return;
  }
}

native_point_t native_scroll_view_get_scroll_offset(native_scroll_view_t scroll_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ScrollView>(scroll_view);
  if (!self) {
    native_point_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetScrollOffset();
    return to_c_point(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_get_scroll_offset: unexpected exception: " << e.what());
    native_point_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_get_scroll_offset: unexpected exception");
    native_point_t result = {};
    return result;
  }
}

void native_scroll_view_set_scrolled_handler(native_scroll_view_t scroll_view, native_scroll_view_set_scrolled_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ScrollView>(scroll_view);
  if (!self) {
    return;
  }
  try {
    std::optional<std::function<void(double, double)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](double arg0, double arg1) { if (!handler_holder->revoked()) handler(arg0, arg1, handler_holder->get()); };
    }
    self->SetScrolledHandler(handler_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_set_scrolled_handler: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_scroll_view_set_scrolled_handler: unexpected exception");
    return;
  }
}

void native_scroll_view_free(native_scroll_view_t scroll_view) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(scroll_view);
}

