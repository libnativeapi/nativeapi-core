// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "view_c.h"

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
#include "../image.h"
#include "image_c.h"
#include "../window.h"
#include "window_c.h"
#include "../view.h"

void native_text_range_free(native_text_range_t* value) {
  if (!value) {
    return;
  }
}

void native_text_measure_options_free(native_text_measure_options_t* value) {
  if (!value) {
    return;
  }
  free_c_str(value->font_family);
  value->font_family = nullptr;
}

void native_font_metrics_options_free(native_font_metrics_options_t* value) {
  if (!value) {
    return;
  }
  free_c_str(value->font_family);
  value->font_family = nullptr;
}

void native_font_metrics_free(native_font_metrics_t* value) {
  if (!value) {
    return;
  }
  free_c_str(value->resolved_family);
  value->resolved_family = nullptr;
}

void native_view_frame_update_free(native_view_frame_update_t* value) {
  if (!value) {
    return;
  }
  native_rectangle_free(&value->frame);
}

void native_text_run_free(native_text_run_t* value) {
  if (!value) {
    return;
  }
  free_c_str(value->text);
  value->text = nullptr;
  free_c_str(value->font_family);
  value->font_family = nullptr;
  native_color_free(&value->foreground);
}

native_view_t native_view_create(void) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::View>());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_create: unexpected exception");
    return 0;
  }
}

native_view_t native_view_create_with_native_view(void* native_view) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::View>(native_view));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_create_with_native_view: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_create_with_native_view: unexpected exception");
    return 0;
  }
}

bool native_view_is_supported(void) {
  try {
    return nativeapi::View::IsSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_supported: unexpected exception");
    return false;
  }
}

bool native_view_is_backend_supported(native_view_backend_t backend) {
  try {
    return nativeapi::View::IsBackendSupported(to_cpp_view_backend(backend));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_backend_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_backend_supported: unexpected exception");
    return false;
  }
}

bool native_view_set_default_backend(native_view_backend_t backend) {
  try {
    return nativeapi::View::SetDefaultBackend(to_cpp_view_backend(backend));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_default_backend: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_default_backend: unexpected exception");
    return false;
  }
}

native_view_backend_t native_view_get_default_backend(void) {
  try {
    return to_c_view_backend(nativeapi::View::GetDefaultBackend());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_default_backend: unexpected exception: " << e.what());
    return (native_view_backend_t)NATIVE_VIEW_BACKEND_NATIVE;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_default_backend: unexpected exception");
    return (native_view_backend_t)NATIVE_VIEW_BACKEND_NATIVE;
  }
}

void native_view_begin_updates(void) {
  try {
    nativeapi::View::BeginUpdates();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_begin_updates: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_begin_updates: unexpected exception");
    return;
  }
}

void native_view_end_updates(bool redraw) {
  try {
    nativeapi::View::EndUpdates(redraw);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_end_updates: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_end_updates: unexpected exception");
    return;
  }
}

bool native_view_is_updating(void) {
  try {
    return nativeapi::View::IsUpdating();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_updating: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_updating: unexpected exception");
    return false;
  }
}

void native_view_set_frames(const native_view_frame_update_t* updates, size_t updates_count) {
  try {
    if (updates_count > 0 && !updates) {
        return;
    }
    std::vector<nativeapi::ViewFrameUpdate> updates_cpp;
    updates_cpp.reserve(updates_count);
    for (size_t i = 0; i < updates_count; ++i) {
      updates_cpp.emplace_back();
      if (!try_to_cpp_view_frame_update(updates[i], updates_cpp.back())) {
          return;
      }
    }
    nativeapi::View::SetFrames(updates_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_frames: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_frames: unexpected exception");
    return;
  }
}

native_size_t native_view_measure_text(const char* text, native_text_measure_options_t options) {
  try {
    nativeapi::TextMeasureOptions options_cpp = {};
    if (!try_to_cpp_text_measure_options(options, options_cpp)) {
        native_size_t result = {};
        return result;
    }
    const auto cpp_result = nativeapi::View::MeasureText(std::string(text ? text : ""), options_cpp);
    return to_c_size(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_measure_text: unexpected exception: " << e.what());
    native_size_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_measure_text: unexpected exception");
    native_size_t result = {};
    return result;
  }
}

native_font_metrics_t native_view_measure_font_metrics(native_font_metrics_options_t options) {
  try {
    nativeapi::FontMetricsOptions options_cpp = {};
    if (!try_to_cpp_font_metrics_options(options, options_cpp)) {
        native_font_metrics_t result = {};
        return result;
    }
    const auto cpp_result = nativeapi::View::MeasureFontMetrics(options_cpp);
    return to_c_font_metrics(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_measure_font_metrics: unexpected exception: " << e.what());
    native_font_metrics_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_measure_font_metrics: unexpected exception");
    native_font_metrics_t result = {};
    return result;
  }
}

bool native_view_request_update(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return false;
  }
  try {
    return self->RequestUpdate();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_request_update: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_request_update: unexpected exception");
    return false;
  }
}

void native_view_cancel_update(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->CancelUpdate();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_cancel_update: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_cancel_update: unexpected exception");
    return;
  }
}

bool native_view_is_update_pending(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return false;
  }
  try {
    return self->IsUpdatePending();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_update_pending: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_update_pending: unexpected exception");
    return false;
  }
}

native_view_id_t native_view_get_id(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return 0;
  }
  try {
    return self->GetId();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_id: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_id: unexpected exception");
    return 0;
  }
}

native_view_backend_t native_view_get_backend(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return (native_view_backend_t)NATIVE_VIEW_BACKEND_NATIVE;
  }
  try {
    return to_c_view_backend(self->GetBackend());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_backend: unexpected exception: " << e.what());
    return (native_view_backend_t)NATIVE_VIEW_BACKEND_NATIVE;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_backend: unexpected exception");
    return (native_view_backend_t)NATIVE_VIEW_BACKEND_NATIVE;
  }
}

void native_view_add_subview(native_view_t view, native_view_t subview) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    auto subview_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(subview);
    self->AddSubview(subview_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_add_subview: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_add_subview: unexpected exception");
    return;
  }
}

void native_view_insert_subview(native_view_t view, unsigned long index, native_view_t subview) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    auto subview_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(subview);
    self->InsertSubview(index, subview_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_insert_subview: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_insert_subview: unexpected exception");
    return;
  }
}

bool native_view_remove_subview(native_view_t view, native_view_t subview) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return false;
  }
  try {
    auto subview_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(subview);
    return self->RemoveSubview(subview_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_remove_subview: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_remove_subview: unexpected exception");
    return false;
  }
}

bool native_view_remove_subview_at(native_view_t view, unsigned long index) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return false;
  }
  try {
    return self->RemoveSubviewAt(index);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_remove_subview_at: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_remove_subview_at: unexpected exception");
    return false;
  }
}

void native_view_clear_subviews(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->ClearSubviews();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_clear_subviews: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_clear_subviews: unexpected exception");
    return;
  }
}

unsigned long native_view_get_subview_count(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return 0;
  }
  try {
    return self->GetSubviewCount();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_subview_count: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_subview_count: unexpected exception");
    return 0;
  }
}

native_view_t native_view_get_subview_at(native_view_t view, unsigned long index) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetSubviewAt(index));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_subview_at: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_subview_at: unexpected exception");
    return 0;
  }
}

native_view_list_t native_view_get_subviews(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    native_view_list_t empty = {};
    return empty;
  }
  try {
    const auto items = self->GetSubviews();
    native_view_list_t list = {};
    if (items.empty()) {
      return list;
    }
    list.views = new (std::nothrow) native_view_t[items.size()]();
    if (!list.views) {
      return list;
    }
    size_t inserted = 0;
    try {
      for (size_t i = 0; i < items.size(); ++i) {
        list.views[i] = nativeapi::HandleTable::GetInstance().Insert(items[i]);
        ++inserted;
      }
    } catch (...) {
      for (size_t i = 0; i < inserted; ++i) {
        nativeapi::HandleTable::GetInstance().Release(list.views[i]);
      }
      delete[] list.views;
      list.views = nullptr;
      list.count = 0;
      throw;
    }
    list.count = static_cast<long>(items.size());
    return list;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_subviews: unexpected exception: " << e.what());
    native_view_list_t empty = {};
    return empty;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_subviews: unexpected exception");
    native_view_list_t empty = {};
    return empty;
  }
}

native_view_t native_view_get_parent(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetParent());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_parent: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_parent: unexpected exception");
    return 0;
  }
}

native_window_t native_view_get_window(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetWindow());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_window: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_window: unexpected exception");
    return 0;
  }
}

void native_view_set_frame(native_view_t view, native_rectangle_t frame) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    nativeapi::Rectangle frame_cpp = {};
    if (!try_to_cpp_rectangle(frame, frame_cpp)) {
        return;
    }
    self->SetFrame(frame_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_frame: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_frame: unexpected exception");
    return;
  }
}

native_rectangle_t native_view_get_frame(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    native_rectangle_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetFrame();
    return to_c_rectangle(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_frame: unexpected exception: " << e.what());
    native_rectangle_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_frame: unexpected exception");
    native_rectangle_t result = {};
    return result;
  }
}

native_rectangle_t native_view_get_bounds_in_root(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    native_rectangle_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetBoundsInRoot();
    return to_c_rectangle(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_bounds_in_root: unexpected exception: " << e.what());
    native_rectangle_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_bounds_in_root: unexpected exception");
    native_rectangle_t result = {};
    return result;
  }
}

void native_view_set_preferred_size(native_view_t view, native_size_t size) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    nativeapi::Size size_cpp = {};
    if (!try_to_cpp_size(size, size_cpp)) {
        return;
    }
    self->SetPreferredSize(size_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_preferred_size: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_preferred_size: unexpected exception");
    return;
  }
}

native_size_t native_view_get_preferred_size(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    native_size_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetPreferredSize();
    return to_c_size(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_preferred_size: unexpected exception: " << e.what());
    native_size_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_preferred_size: unexpected exception");
    native_size_t result = {};
    return result;
  }
}

native_size_t native_view_get_intrinsic_size(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    native_size_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetIntrinsicSize();
    return to_c_size(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_intrinsic_size: unexpected exception: " << e.what());
    native_size_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_intrinsic_size: unexpected exception");
    native_size_t result = {};
    return result;
  }
}

void native_view_set_flex(native_view_t view, double flex) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->SetFlex(flex);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_flex: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_flex: unexpected exception");
    return;
  }
}

double native_view_get_flex(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return 0;
  }
  try {
    return self->GetFlex();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_flex: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_flex: unexpected exception");
    return 0;
  }
}

void native_view_set_alignment(native_view_t view, native_view_alignment_t alignment) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->SetAlignment(to_cpp_view_alignment(alignment));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_alignment: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_alignment: unexpected exception");
    return;
  }
}

native_view_alignment_t native_view_get_alignment(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return (native_view_alignment_t)NATIVE_VIEW_ALIGNMENT_STRETCH;
  }
  try {
    return to_c_view_alignment(self->GetAlignment());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_alignment: unexpected exception: " << e.what());
    return (native_view_alignment_t)NATIVE_VIEW_ALIGNMENT_STRETCH;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_alignment: unexpected exception");
    return (native_view_alignment_t)NATIVE_VIEW_ALIGNMENT_STRETCH;
  }
}

void native_view_set_layout(native_view_t view, native_view_layout_t layout) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->SetLayout(to_cpp_view_layout(layout));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_layout: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_layout: unexpected exception");
    return;
  }
}

native_view_layout_t native_view_get_layout(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return (native_view_layout_t)NATIVE_VIEW_LAYOUT_ABSOLUTE;
  }
  try {
    return to_c_view_layout(self->GetLayout());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_layout: unexpected exception: " << e.what());
    return (native_view_layout_t)NATIVE_VIEW_LAYOUT_ABSOLUTE;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_layout: unexpected exception");
    return (native_view_layout_t)NATIVE_VIEW_LAYOUT_ABSOLUTE;
  }
}

void native_view_set_spacing(native_view_t view, double spacing) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->SetSpacing(spacing);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_spacing: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_spacing: unexpected exception");
    return;
  }
}

double native_view_get_spacing(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return 0;
  }
  try {
    return self->GetSpacing();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_spacing: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_spacing: unexpected exception");
    return 0;
  }
}

void native_view_set_padding(native_view_t view, native_edge_insets_t padding) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    nativeapi::EdgeInsets padding_cpp = {};
    if (!try_to_cpp_edge_insets(padding, padding_cpp)) {
        return;
    }
    self->SetPadding(padding_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_padding: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_padding: unexpected exception");
    return;
  }
}

native_edge_insets_t native_view_get_padding(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    native_edge_insets_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetPadding();
    return to_c_edge_insets(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_padding: unexpected exception: " << e.what());
    native_edge_insets_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_padding: unexpected exception");
    native_edge_insets_t result = {};
    return result;
  }
}

void native_view_set_visible(native_view_t view, bool is_visible) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->SetVisible(is_visible);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_visible: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_visible: unexpected exception");
    return;
  }
}

bool native_view_is_visible(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return false;
  }
  try {
    return self->IsVisible();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_visible: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_visible: unexpected exception");
    return false;
  }
}

void native_view_set_enabled(native_view_t view, bool is_enabled) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->SetEnabled(is_enabled);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_enabled: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_enabled: unexpected exception");
    return;
  }
}

bool native_view_is_enabled(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return false;
  }
  try {
    return self->IsEnabled();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_enabled: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_enabled: unexpected exception");
    return false;
  }
}

void native_view_set_background_color(native_view_t view, native_color_t color) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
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
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_background_color: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_background_color: unexpected exception");
    return;
  }
}

native_color_t native_view_get_background_color(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    native_color_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetBackgroundColor();
    return to_c_color(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_background_color: unexpected exception: " << e.what());
    native_color_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_background_color: unexpected exception");
    native_color_t result = {};
    return result;
  }
}

void native_view_set_border(native_view_t view, native_color_t color, double width) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetBorder(color_cpp, width);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_border: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_border: unexpected exception");
    return;
  }
}

native_color_t native_view_get_border_color(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    native_color_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetBorderColor();
    return to_c_color(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_border_color: unexpected exception: " << e.what());
    native_color_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_border_color: unexpected exception");
    native_color_t result = {};
    return result;
  }
}

double native_view_get_border_width(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return 0;
  }
  try {
    return self->GetBorderWidth();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_border_width: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_border_width: unexpected exception");
    return 0;
  }
}

void native_view_set_corner_radius(native_view_t view, double radius) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->SetCornerRadius(radius);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_corner_radius: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_corner_radius: unexpected exception");
    return;
  }
}

double native_view_get_corner_radius(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return 0;
  }
  try {
    return self->GetCornerRadius();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_corner_radius: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_corner_radius: unexpected exception");
    return 0;
  }
}

void native_view_set_opacity(native_view_t view, double opacity) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->SetOpacity(opacity);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_opacity: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_opacity: unexpected exception");
    return;
  }
}

double native_view_get_opacity(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return 0;
  }
  try {
    return self->GetOpacity();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_opacity: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_opacity: unexpected exception");
    return 0;
  }
}

void native_view_set_clip_to_bounds(native_view_t view, bool is_clip_to_bounds) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->SetClipToBounds(is_clip_to_bounds);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_clip_to_bounds: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_clip_to_bounds: unexpected exception");
    return;
  }
}

bool native_view_is_clip_to_bounds(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return false;
  }
  try {
    return self->IsClipToBounds();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_clip_to_bounds: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_clip_to_bounds: unexpected exception");
    return false;
  }
}

void native_view_set_hit_test_visible(native_view_t view, bool is_hit_test_visible) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->SetHitTestVisible(is_hit_test_visible);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_hit_test_visible: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_hit_test_visible: unexpected exception");
    return;
  }
}

bool native_view_is_hit_test_visible(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return false;
  }
  try {
    return self->IsHitTestVisible();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_hit_test_visible: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_hit_test_visible: unexpected exception");
    return false;
  }
}

void native_view_set_inactive_hover_enabled(native_view_t view, bool is_inactive_hover_enabled) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->SetInactiveHoverEnabled(is_inactive_hover_enabled);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_inactive_hover_enabled: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_inactive_hover_enabled: unexpected exception");
    return;
  }
}

bool native_view_is_inactive_hover_enabled(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return false;
  }
  try {
    return self->IsInactiveHoverEnabled();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_inactive_hover_enabled: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_inactive_hover_enabled: unexpected exception");
    return false;
  }
}

void native_view_set_shadow(native_view_t view, native_color_t color, double radius, double offset_x, double offset_y) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetShadow(color_cpp, radius, offset_x, offset_y);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_shadow: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_shadow: unexpected exception");
    return;
  }
}

void native_view_clear_shadow(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->ClearShadow();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_clear_shadow: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_clear_shadow: unexpected exception");
    return;
  }
}

bool native_view_has_shadow(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return false;
  }
  try {
    return self->HasShadow();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_has_shadow: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_has_shadow: unexpected exception");
    return false;
  }
}

void native_view_set_transform(native_view_t view, double scale_x, double scale_y, double rotation_degrees) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->SetTransform(scale_x, scale_y, rotation_degrees);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_transform: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_transform: unexpected exception");
    return;
  }
}

void native_view_reset_transform(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->ResetTransform();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_reset_transform: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_reset_transform: unexpected exception");
    return;
  }
}

void native_view_set_tooltip(native_view_t view, const char* tooltip) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    std::optional<std::string> tooltip_cpp;
    if (tooltip) {
      tooltip_cpp = std::string(tooltip);
    }
    self->SetTooltip(tooltip_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_tooltip: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_tooltip: unexpected exception");
    return;
  }
}

char* native_view_get_tooltip(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return nullptr;
  }
  try {
    const auto cpp_result = self->GetTooltip();
    return cpp_result ? (cpp_result->empty() ? new char[1]{0} : to_c_str(*cpp_result)) : nullptr;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_tooltip: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_tooltip: unexpected exception");
    return nullptr;
  }
}

void native_view_set_cursor(native_view_t view, native_view_cursor_t cursor) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->SetCursor(to_cpp_view_cursor(cursor));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_cursor: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_cursor: unexpected exception");
    return;
  }
}

native_view_cursor_t native_view_get_cursor(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return (native_view_cursor_t)NATIVE_VIEW_CURSOR_INHERIT;
  }
  try {
    return to_c_view_cursor(self->GetCursor());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_cursor: unexpected exception: " << e.what());
    return (native_view_cursor_t)NATIVE_VIEW_CURSOR_INHERIT;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_cursor: unexpected exception");
    return (native_view_cursor_t)NATIVE_VIEW_CURSOR_INHERIT;
  }
}

void native_view_set_accessibility_label(native_view_t view, const char* label) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    std::optional<std::string> label_cpp;
    if (label) {
      label_cpp = std::string(label);
    }
    self->SetAccessibilityLabel(label_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_accessibility_label: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_set_accessibility_label: unexpected exception");
    return;
  }
}

char* native_view_get_accessibility_label(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return nullptr;
  }
  try {
    const auto cpp_result = self->GetAccessibilityLabel();
    return cpp_result ? (cpp_result->empty() ? new char[1]{0} : to_c_str(*cpp_result)) : nullptr;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_accessibility_label: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_get_accessibility_label: unexpected exception");
    return nullptr;
  }
}

void native_view_focus(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->Focus();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_focus: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_focus: unexpected exception");
    return;
  }
}

void native_view_blur(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return;
  }
  try {
    self->Blur();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_blur: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_blur: unexpected exception");
    return;
  }
}

bool native_view_is_focused(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return false;
  }
  try {
    return self->IsFocused();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_focused: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_view_is_focused: unexpected exception");
    return false;
  }
}

void* native_view_get_native_object(native_view_t view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return nullptr;
  }
  return self->GetNativeObject();
}

void native_view_free(native_view_t view) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(view);
}

void native_view_list_free(native_view_list_t* list) {
  if (!list || !list->views) {
    return;
  }
  for (long i = 0; i < list->count; ++i) {
    nativeapi::HandleTable::GetInstance().Release(list->views[i]);
  }
  delete[] list->views;
  list->views = nullptr;
  list->count = 0;
}

void native_view_list_release(native_view_list_t* list) {
  if (!list) {
    return;
  }
  delete[] list->views;
  list->views = nullptr;
  list->count = 0;
}

native_listener_id_t native_view_add_listener(native_view_t view, native_view_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) {
    return 0;
  }
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return 0;
  }
  try {
    return static_cast<native_listener_id_t>(self->AddListener<nativeapi::ViewEvent>(
        [callback, holder](const nativeapi::ViewEvent& event) {
          if (holder->revoked()) return;
          native_view_event_t c_event = {};
          struct EventGuard {
            native_view_event_t* value;
            ~EventGuard() { free_c_view_event(value); }
          } guard{&c_event};
          if (!to_c_view_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

native_listener_id_t native_view_add_listener_async(native_view_t view, native_view_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) return 0;
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return 0;
  }
  try {
    auto registration = std::make_shared<nativeapi::capi::EventDeliveryRegistration>(holder);
    return static_cast<native_listener_id_t>(nativeapi::detail::EventListenerDispatch::AddListener<nativeapi::ViewEvent>(*self,
        [callback, registration](const nativeapi::ViewEvent& event) {
          if (registration->context->holder->revoked()) return;
          std::shared_ptr<nativeapi::EventRequest> request;
          if (const auto* typed = dynamic_cast<const nativeapi::ViewKeyEvent*>(&event)) request = typed->GetRequest();
          if (const auto* typed = dynamic_cast<const nativeapi::TextViewPasteRequestedEvent*>(&event)) request = typed->GetRequest();
          auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
          native_event_delivery_t delivery = 0;
          try {
            auto payload = std::shared_ptr<native_view_event_t>(new native_view_event_t{}, [](native_view_event_t* value) { free_c_view_event(value); delete value; });
            if (!to_c_view_event(event, payload.get())) { if (request) request->Cancel(); return; }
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

bool native_view_remove_listener(native_view_t view, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  if (!self) {
    return false;
  }
  try {
    return self->RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
}

native_label_t native_label_create(const char* text) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::Label>(std::string(text ? text : "")));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_create: unexpected exception");
    return 0;
  }
}

void native_label_set_text(native_label_t label, const char* text) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return;
  }
  try {
    self->SetText(std::string(text ? text : ""));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_text: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_text: unexpected exception");
    return;
  }
}

char* native_label_get_text(native_label_t label) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetText());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_text: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_text: unexpected exception");
    return nullptr;
  }
}

void native_label_set_text_color(native_label_t label, native_color_t color) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return;
  }
  try {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetTextColor(color_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_text_color: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_text_color: unexpected exception");
    return;
  }
}

native_color_t native_label_get_text_color(native_label_t label) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    native_color_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetTextColor();
    return to_c_color(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_text_color: unexpected exception: " << e.what());
    native_color_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_text_color: unexpected exception");
    native_color_t result = {};
    return result;
  }
}

void native_label_set_font_size(native_label_t label, double size) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return;
  }
  try {
    self->SetFontSize(size);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_font_size: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_font_size: unexpected exception");
    return;
  }
}

double native_label_get_font_size(native_label_t label) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return 0;
  }
  try {
    return self->GetFontSize();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_font_size: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_font_size: unexpected exception");
    return 0;
  }
}

void native_label_set_font_family(native_label_t label, const char* family) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return;
  }
  try {
    std::optional<std::string> family_cpp;
    if (family) {
      family_cpp = std::string(family);
    }
    self->SetFontFamily(family_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_font_family: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_font_family: unexpected exception");
    return;
  }
}

char* native_label_get_font_family(native_label_t label) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return nullptr;
  }
  try {
    const auto cpp_result = self->GetFontFamily();
    return cpp_result ? (cpp_result->empty() ? new char[1]{0} : to_c_str(*cpp_result)) : nullptr;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_font_family: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_font_family: unexpected exception");
    return nullptr;
  }
}

void native_label_set_font_weight(native_label_t label, int weight) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return;
  }
  try {
    self->SetFontWeight(weight);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_font_weight: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_font_weight: unexpected exception");
    return;
  }
}

int native_label_get_font_weight(native_label_t label) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return 0;
  }
  try {
    return self->GetFontWeight();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_font_weight: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_font_weight: unexpected exception");
    return 0;
  }
}

void native_label_set_text_alignment(native_label_t label, native_text_alignment_t alignment) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return;
  }
  try {
    self->SetTextAlignment(to_cpp_text_alignment(alignment));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_text_alignment: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_text_alignment: unexpected exception");
    return;
  }
}

native_text_alignment_t native_label_get_text_alignment(native_label_t label) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return (native_text_alignment_t)NATIVE_TEXT_ALIGNMENT_START;
  }
  try {
    return to_c_text_alignment(self->GetTextAlignment());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_text_alignment: unexpected exception: " << e.what());
    return (native_text_alignment_t)NATIVE_TEXT_ALIGNMENT_START;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_text_alignment: unexpected exception");
    return (native_text_alignment_t)NATIVE_TEXT_ALIGNMENT_START;
  }
}

void native_label_set_line_limit(native_label_t label, int limit) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return;
  }
  try {
    self->SetLineLimit(limit);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_line_limit: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_line_limit: unexpected exception");
    return;
  }
}

int native_label_get_line_limit(native_label_t label) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return 0;
  }
  try {
    return self->GetLineLimit();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_line_limit: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_line_limit: unexpected exception");
    return 0;
  }
}

void native_label_set_line_height(native_label_t label, double height) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return;
  }
  try {
    self->SetLineHeight(height);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_line_height: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_line_height: unexpected exception");
    return;
  }
}

double native_label_get_line_height(native_label_t label) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return 0;
  }
  try {
    return self->GetLineHeight();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_line_height: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_line_height: unexpected exception");
    return 0;
  }
}

void native_label_set_line_spacing(native_label_t label, double spacing) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return;
  }
  try {
    self->SetLineSpacing(spacing);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_line_spacing: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_line_spacing: unexpected exception");
    return;
  }
}

double native_label_get_line_spacing(native_label_t label) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return 0;
  }
  try {
    return self->GetLineSpacing();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_line_spacing: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_line_spacing: unexpected exception");
    return 0;
  }
}

void native_label_set_tracking(native_label_t label, double tracking) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return;
  }
  try {
    self->SetTracking(tracking);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_tracking: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_tracking: unexpected exception");
    return;
  }
}

double native_label_get_tracking(native_label_t label) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return 0;
  }
  try {
    return self->GetTracking();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_tracking: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_get_tracking: unexpected exception");
    return 0;
  }
}

void native_label_set_text_runs(native_label_t label, const native_text_run_t* runs, size_t runs_count) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return;
  }
  try {
    if (runs_count > 0 && !runs) {
        return;
    }
    std::vector<nativeapi::TextRun> runs_cpp;
    runs_cpp.reserve(runs_count);
    for (size_t i = 0; i < runs_count; ++i) {
      runs_cpp.emplace_back();
      if (!try_to_cpp_text_run(runs[i], runs_cpp.back())) {
          return;
      }
    }
    self->SetTextRuns(runs_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_text_runs: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_set_text_runs: unexpected exception");
    return;
  }
}

void native_label_clear_text_runs(native_label_t label) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Label>(label);
  if (!self) {
    return;
  }
  try {
    self->ClearTextRuns();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_clear_text_runs: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_label_clear_text_runs: unexpected exception");
    return;
  }
}

void native_label_free(native_label_t label) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(label);
}

native_button_t native_button_create(const char* text) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::Button>(std::string(text ? text : "")));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_create: unexpected exception");
    return 0;
  }
}

void native_button_set_text(native_button_t button, const char* text) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Button>(button);
  if (!self) {
    return;
  }
  try {
    self->SetText(std::string(text ? text : ""));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_set_text: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_set_text: unexpected exception");
    return;
  }
}

char* native_button_get_text(native_button_t button) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Button>(button);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetText());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_get_text: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_get_text: unexpected exception");
    return nullptr;
  }
}

void native_button_set_font_size(native_button_t button, double size) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Button>(button);
  if (!self) {
    return;
  }
  try {
    self->SetFontSize(size);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_set_font_size: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_set_font_size: unexpected exception");
    return;
  }
}

double native_button_get_font_size(native_button_t button) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Button>(button);
  if (!self) {
    return 0;
  }
  try {
    return self->GetFontSize();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_get_font_size: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_get_font_size: unexpected exception");
    return 0;
  }
}

void native_button_set_font_family(native_button_t button, const char* family) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Button>(button);
  if (!self) {
    return;
  }
  try {
    std::optional<std::string> family_cpp;
    if (family) {
      family_cpp = std::string(family);
    }
    self->SetFontFamily(family_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_set_font_family: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_set_font_family: unexpected exception");
    return;
  }
}

char* native_button_get_font_family(native_button_t button) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Button>(button);
  if (!self) {
    return nullptr;
  }
  try {
    const auto cpp_result = self->GetFontFamily();
    return cpp_result ? (cpp_result->empty() ? new char[1]{0} : to_c_str(*cpp_result)) : nullptr;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_get_font_family: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_get_font_family: unexpected exception");
    return nullptr;
  }
}

void native_button_set_font_weight(native_button_t button, int weight) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Button>(button);
  if (!self) {
    return;
  }
  try {
    self->SetFontWeight(weight);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_set_font_weight: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_set_font_weight: unexpected exception");
    return;
  }
}

int native_button_get_font_weight(native_button_t button) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Button>(button);
  if (!self) {
    return 0;
  }
  try {
    return self->GetFontWeight();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_get_font_weight: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_button_get_font_weight: unexpected exception");
    return 0;
  }
}

void native_button_free(native_button_t button) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(button);
}

native_text_field_t native_text_field_create(const char* text) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::TextField>(std::string(text ? text : "")));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_create: unexpected exception");
    return 0;
  }
}

void native_text_field_set_text(native_text_field_t text_field, const char* text) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return;
  }
  try {
    self->SetText(std::string(text ? text : ""));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_text: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_text: unexpected exception");
    return;
  }
}

char* native_text_field_get_text(native_text_field_t text_field) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetText());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_text: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_text: unexpected exception");
    return nullptr;
  }
}

void native_text_field_set_text_color(native_text_field_t text_field, native_color_t color) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return;
  }
  try {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetTextColor(color_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_text_color: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_text_color: unexpected exception");
    return;
  }
}

native_color_t native_text_field_get_text_color(native_text_field_t text_field) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    native_color_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetTextColor();
    return to_c_color(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_text_color: unexpected exception: " << e.what());
    native_color_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_text_color: unexpected exception");
    native_color_t result = {};
    return result;
  }
}

void native_text_field_set_font_size(native_text_field_t text_field, double size) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return;
  }
  try {
    self->SetFontSize(size);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_font_size: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_font_size: unexpected exception");
    return;
  }
}

double native_text_field_get_font_size(native_text_field_t text_field) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return 0;
  }
  try {
    return self->GetFontSize();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_font_size: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_font_size: unexpected exception");
    return 0;
  }
}

void native_text_field_set_font_family(native_text_field_t text_field, const char* family) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return;
  }
  try {
    std::optional<std::string> family_cpp;
    if (family) {
      family_cpp = std::string(family);
    }
    self->SetFontFamily(family_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_font_family: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_font_family: unexpected exception");
    return;
  }
}

char* native_text_field_get_font_family(native_text_field_t text_field) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return nullptr;
  }
  try {
    const auto cpp_result = self->GetFontFamily();
    return cpp_result ? (cpp_result->empty() ? new char[1]{0} : to_c_str(*cpp_result)) : nullptr;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_font_family: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_font_family: unexpected exception");
    return nullptr;
  }
}

void native_text_field_set_font_weight(native_text_field_t text_field, int weight) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return;
  }
  try {
    self->SetFontWeight(weight);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_font_weight: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_font_weight: unexpected exception");
    return;
  }
}

int native_text_field_get_font_weight(native_text_field_t text_field) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return 0;
  }
  try {
    return self->GetFontWeight();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_font_weight: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_font_weight: unexpected exception");
    return 0;
  }
}

void native_text_field_set_text_alignment(native_text_field_t text_field, native_text_alignment_t alignment) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return;
  }
  try {
    self->SetTextAlignment(to_cpp_text_alignment(alignment));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_text_alignment: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_text_alignment: unexpected exception");
    return;
  }
}

native_text_alignment_t native_text_field_get_text_alignment(native_text_field_t text_field) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return (native_text_alignment_t)NATIVE_TEXT_ALIGNMENT_START;
  }
  try {
    return to_c_text_alignment(self->GetTextAlignment());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_text_alignment: unexpected exception: " << e.what());
    return (native_text_alignment_t)NATIVE_TEXT_ALIGNMENT_START;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_text_alignment: unexpected exception");
    return (native_text_alignment_t)NATIVE_TEXT_ALIGNMENT_START;
  }
}

void native_text_field_set_placeholder(native_text_field_t text_field, const char* placeholder) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return;
  }
  try {
    std::optional<std::string> placeholder_cpp;
    if (placeholder) {
      placeholder_cpp = std::string(placeholder);
    }
    self->SetPlaceholder(placeholder_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_placeholder: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_placeholder: unexpected exception");
    return;
  }
}

char* native_text_field_get_placeholder(native_text_field_t text_field) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return nullptr;
  }
  try {
    const auto cpp_result = self->GetPlaceholder();
    return cpp_result ? (cpp_result->empty() ? new char[1]{0} : to_c_str(*cpp_result)) : nullptr;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_placeholder: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_placeholder: unexpected exception");
    return nullptr;
  }
}

void native_text_field_set_editable(native_text_field_t text_field, bool is_editable) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return;
  }
  try {
    self->SetEditable(is_editable);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_editable: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_editable: unexpected exception");
    return;
  }
}

bool native_text_field_is_editable(native_text_field_t text_field) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return false;
  }
  try {
    return self->IsEditable();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_is_editable: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_is_editable: unexpected exception");
    return false;
  }
}

void native_text_field_set_secure(native_text_field_t text_field, bool is_secure) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return;
  }
  try {
    self->SetSecure(is_secure);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_secure: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_secure: unexpected exception");
    return;
  }
}

bool native_text_field_is_secure(native_text_field_t text_field) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return false;
  }
  try {
    return self->IsSecure();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_is_secure: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_is_secure: unexpected exception");
    return false;
  }
}

void native_text_field_set_multiline(native_text_field_t text_field, bool is_multiline) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return;
  }
  try {
    self->SetMultiline(is_multiline);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_multiline: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_multiline: unexpected exception");
    return;
  }
}

bool native_text_field_is_multiline(native_text_field_t text_field) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return false;
  }
  try {
    return self->IsMultiline();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_is_multiline: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_is_multiline: unexpected exception");
    return false;
  }
}

void native_text_field_set_bordered(native_text_field_t text_field, bool is_bordered) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return;
  }
  try {
    self->SetBordered(is_bordered);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_bordered: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_bordered: unexpected exception");
    return;
  }
}

bool native_text_field_is_bordered(native_text_field_t text_field) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return false;
  }
  try {
    return self->IsBordered();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_is_bordered: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_is_bordered: unexpected exception");
    return false;
  }
}

void native_text_field_set_selection(native_text_field_t text_field, native_text_range_t range) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return;
  }
  try {
    nativeapi::TextRange range_cpp = {};
    if (!try_to_cpp_text_range(range, range_cpp)) {
        return;
    }
    self->SetSelection(range_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_selection: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_set_selection: unexpected exception");
    return;
  }
}

native_text_range_t native_text_field_get_selection(native_text_field_t text_field) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    native_text_range_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetSelection();
    return to_c_text_range(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_selection: unexpected exception: " << e.what());
    native_text_range_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_get_selection: unexpected exception");
    native_text_range_t result = {};
    return result;
  }
}

bool native_text_field_is_composing(native_text_field_t text_field) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextField>(text_field);
  if (!self) {
    return false;
  }
  try {
    return self->IsComposing();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_is_composing: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_field_is_composing: unexpected exception");
    return false;
  }
}

void native_text_field_free(native_text_field_t text_field) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(text_field);
}

native_text_view_t native_text_view_create(const char* text) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::TextView>(std::string(text ? text : "")));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_create: unexpected exception");
    return 0;
  }
}

void native_text_view_set_text(native_text_view_t text_view, const char* text) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return;
  }
  try {
    self->SetText(std::string(text ? text : ""));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_text: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_text: unexpected exception");
    return;
  }
}

char* native_text_view_get_text(native_text_view_t text_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetText());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_text: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_text: unexpected exception");
    return nullptr;
  }
}

void native_text_view_set_editable(native_text_view_t text_view, bool is_editable) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return;
  }
  try {
    self->SetEditable(is_editable);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_editable: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_editable: unexpected exception");
    return;
  }
}

bool native_text_view_is_editable(native_text_view_t text_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return false;
  }
  try {
    return self->IsEditable();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_is_editable: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_is_editable: unexpected exception");
    return false;
  }
}

void native_text_view_set_selectable(native_text_view_t text_view, bool is_selectable) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return;
  }
  try {
    self->SetSelectable(is_selectable);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_selectable: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_selectable: unexpected exception");
    return;
  }
}

bool native_text_view_is_selectable(native_text_view_t text_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return false;
  }
  try {
    return self->IsSelectable();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_is_selectable: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_is_selectable: unexpected exception");
    return false;
  }
}

void native_text_view_set_font_size(native_text_view_t text_view, double font_size) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return;
  }
  try {
    self->SetFontSize(font_size);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_font_size: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_font_size: unexpected exception");
    return;
  }
}

double native_text_view_get_font_size(native_text_view_t text_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return 0;
  }
  try {
    return self->GetFontSize();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_font_size: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_font_size: unexpected exception");
    return 0;
  }
}

void native_text_view_set_line_height(native_text_view_t text_view, double line_height) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return;
  }
  try {
    self->SetLineHeight(line_height);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_line_height: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_line_height: unexpected exception");
    return;
  }
}

double native_text_view_get_line_height(native_text_view_t text_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return 0;
  }
  try {
    return self->GetLineHeight();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_line_height: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_line_height: unexpected exception");
    return 0;
  }
}

void native_text_view_set_selection_color(native_text_view_t text_view, native_color_t selection_color) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return;
  }
  try {
    nativeapi::Color selection_color_cpp = {};
    if (!try_to_cpp_color(selection_color, selection_color_cpp)) {
        return;
    }
    self->SetSelectionColor(selection_color_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_selection_color: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_selection_color: unexpected exception");
    return;
  }
}

native_color_t native_text_view_get_selection_color(native_text_view_t text_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    native_color_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetSelectionColor();
    return to_c_color(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_selection_color: unexpected exception: " << e.what());
    native_color_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_selection_color: unexpected exception");
    native_color_t result = {};
    return result;
  }
}

void native_text_view_set_placeholder(native_text_view_t text_view, const char* placeholder) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return;
  }
  try {
    std::optional<std::string> placeholder_cpp;
    if (placeholder) {
      placeholder_cpp = std::string(placeholder);
    }
    self->SetPlaceholder(placeholder_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_placeholder: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_placeholder: unexpected exception");
    return;
  }
}

char* native_text_view_get_placeholder(native_text_view_t text_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return nullptr;
  }
  try {
    const auto cpp_result = self->GetPlaceholder();
    return cpp_result ? (cpp_result->empty() ? new char[1]{0} : to_c_str(*cpp_result)) : nullptr;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_placeholder: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_placeholder: unexpected exception");
    return nullptr;
  }
}

void native_text_view_set_placeholder_color(native_text_view_t text_view, native_color_t placeholder_color) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return;
  }
  try {
    nativeapi::Color placeholder_color_cpp = {};
    if (!try_to_cpp_color(placeholder_color, placeholder_color_cpp)) {
        return;
    }
    self->SetPlaceholderColor(placeholder_color_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_placeholder_color: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_placeholder_color: unexpected exception");
    return;
  }
}

native_color_t native_text_view_get_placeholder_color(native_text_view_t text_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    native_color_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetPlaceholderColor();
    return to_c_color(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_placeholder_color: unexpected exception: " << e.what());
    native_color_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_placeholder_color: unexpected exception");
    native_color_t result = {};
    return result;
  }
}

void native_text_view_set_placeholder_wrapped(native_text_view_t text_view, bool is_placeholder_wrapped) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return;
  }
  try {
    self->SetPlaceholderWrapped(is_placeholder_wrapped);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_placeholder_wrapped: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_placeholder_wrapped: unexpected exception");
    return;
  }
}

bool native_text_view_is_placeholder_wrapped(native_text_view_t text_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return false;
  }
  try {
    return self->IsPlaceholderWrapped();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_is_placeholder_wrapped: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_is_placeholder_wrapped: unexpected exception");
    return false;
  }
}

void native_text_view_set_submit_mode(native_text_view_t text_view, native_text_view_submit_mode_t submit_mode) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return;
  }
  try {
    self->SetSubmitMode(to_cpp_text_view_submit_mode(submit_mode));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_submit_mode: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_submit_mode: unexpected exception");
    return;
  }
}

native_text_view_submit_mode_t native_text_view_get_submit_mode(native_text_view_t text_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return (native_text_view_submit_mode_t)NATIVE_TEXT_VIEW_SUBMIT_MODE_NEWLINE;
  }
  try {
    return to_c_text_view_submit_mode(self->GetSubmitMode());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_submit_mode: unexpected exception: " << e.what());
    return (native_text_view_submit_mode_t)NATIVE_TEXT_VIEW_SUBMIT_MODE_NEWLINE;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_submit_mode: unexpected exception");
    return (native_text_view_submit_mode_t)NATIVE_TEXT_VIEW_SUBMIT_MODE_NEWLINE;
  }
}

void native_text_view_set_accessibility_identifier(native_text_view_t text_view, const char* accessibility_identifier) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return;
  }
  try {
    std::optional<std::string> accessibility_identifier_cpp;
    if (accessibility_identifier) {
      accessibility_identifier_cpp = std::string(accessibility_identifier);
    }
    self->SetAccessibilityIdentifier(accessibility_identifier_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_accessibility_identifier: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_set_accessibility_identifier: unexpected exception");
    return;
  }
}

char* native_text_view_get_accessibility_identifier(native_text_view_t text_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return nullptr;
  }
  try {
    const auto cpp_result = self->GetAccessibilityIdentifier();
    return cpp_result ? (cpp_result->empty() ? new char[1]{0} : to_c_str(*cpp_result)) : nullptr;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_accessibility_identifier: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_accessibility_identifier: unexpected exception");
    return nullptr;
  }
}

bool native_text_view_is_composing(native_text_view_t text_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return false;
  }
  try {
    return self->IsComposing();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_is_composing: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_is_composing: unexpected exception");
    return false;
  }
}

void native_text_view_select_all(native_text_view_t text_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return;
  }
  try {
    self->SelectAll();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_select_all: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_select_all: unexpected exception");
    return;
  }
}

double native_text_view_get_content_height(native_text_view_t text_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::TextView>(text_view);
  if (!self) {
    return 0;
  }
  try {
    return self->GetContentHeight();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_content_height: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_text_view_get_content_height: unexpected exception");
    return 0;
  }
}

void native_text_view_free(native_text_view_t text_view) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(text_view);
}

native_image_view_t native_image_view_create(void) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::ImageView>());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_image_view_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_image_view_create: unexpected exception");
    return 0;
  }
}

void native_image_view_set_image(native_image_view_t image_view, native_image_t image) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ImageView>(image_view);
  if (!self) {
    return;
  }
  try {
    auto image_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(image);
    self->SetImage(image_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_image_view_set_image: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_image_view_set_image: unexpected exception");
    return;
  }
}

native_image_t native_image_view_get_image(native_image_view_t image_view) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ImageView>(image_view);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->GetImage());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_image_view_get_image: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_image_view_get_image: unexpected exception");
    return 0;
  }
}

void native_image_view_free(native_image_view_t image_view) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(image_view);
}

bool to_c_view_event(const nativeapi::ViewEvent& event, native_view_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_view_event_t{};
  out->view_id = event.GetViewId();
  if (const auto* typed = dynamic_cast<const nativeapi::ViewFocusedEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_FOCUSED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ViewBlurredEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_BLURRED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ButtonClickedEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_BUTTON_CLICKED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::TextFieldChangedEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_TEXT_FIELD_CHANGED;
    out->data.text_field_changed.text = to_c_str(typed->GetText());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::TextFieldSubmittedEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_TEXT_FIELD_SUBMITTED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ViewUpdatingEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_UPDATING;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ViewResizedEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_RESIZED;
    out->data.resized.new_size = to_c_size(typed->GetNewSize());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ViewPointerEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_POINTER;
    out->data.pointer.kind = to_c_view_pointer_event_kind(typed->GetKind());
    out->data.pointer.root_x = typed->GetRootX();
    out->data.pointer.root_y = typed->GetRootY();
    out->data.pointer.modifiers = typed->GetModifiers();
    out->data.pointer.click_count = typed->GetClickCount();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ViewScrollEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_SCROLL;
    out->data.scroll.root_x = typed->GetRootX();
    out->data.scroll.root_y = typed->GetRootY();
    out->data.scroll.delta_x = typed->GetDeltaX();
    out->data.scroll.delta_y = typed->GetDeltaY();
    out->data.scroll.modifiers = typed->GetModifiers();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ViewKeyEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_KEY;
    out->data.key.key_code = typed->GetKeyCode();
    out->data.key.key_down = typed->GetKeyDown();
    out->data.key.modifiers = typed->GetModifiers();
    out->data.key.characters = to_c_str(typed->GetCharacters());
    out->data.key.request = nativeapi::HandleTable::GetInstance().Insert(typed->GetRequest());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::TextViewChangedEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_TEXT_VIEW_CHANGED;
    out->data.text_view_changed.text = to_c_str(typed->GetText());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::TextViewSubmittedEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_TEXT_VIEW_SUBMITTED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::TextViewContentHeightChangedEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_TEXT_VIEW_CONTENT_HEIGHT_CHANGED;
    out->data.text_view_content_height_changed.content_height = typed->GetContentHeight();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::TextViewPasteRequestedEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_TEXT_VIEW_PASTE_REQUESTED;
    out->data.text_view_paste_requested.request = nativeapi::HandleTable::GetInstance().Insert(typed->GetRequest());
    return true;
  }
  return false;
}

void free_c_view_event(native_view_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_VIEW_EVENT_TYPE_TEXT_FIELD_CHANGED) {
    free_c_str(value->data.text_field_changed.text);
    value->data.text_field_changed.text = nullptr;
  }
  if (value->type == NATIVE_VIEW_EVENT_TYPE_KEY) {
    free_c_str(value->data.key.characters);
    value->data.key.characters = nullptr;
    nativeapi::HandleTable::GetInstance().Release(value->data.key.request);
    value->data.key.request = 0;
  }
  if (value->type == NATIVE_VIEW_EVENT_TYPE_TEXT_VIEW_CHANGED) {
    free_c_str(value->data.text_view_changed.text);
    value->data.text_view_changed.text = nullptr;
  }
  if (value->type == NATIVE_VIEW_EVENT_TYPE_TEXT_VIEW_PASTE_REQUESTED) {
    nativeapi::HandleTable::GetInstance().Release(value->data.text_view_paste_requested.request);
    value->data.text_view_paste_requested.request = 0;
  }
}

