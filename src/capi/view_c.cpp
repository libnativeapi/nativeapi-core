// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "view_c.h"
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
#include "../window.h"
#include "window_c.h"
#include "../view.h"

void native_text_range_free(native_text_range_t* value) { (void)value; }

void native_text_measure_options_free(native_text_measure_options_t* value) {
  if (!value) return;
  free_c_str(value->font_family);
  value->font_family = nullptr;
}

void native_font_metrics_options_free(native_font_metrics_options_t* value) {
  if (!value) return;
  free_c_str(value->font_family);
  value->font_family = nullptr;
}

void native_font_metrics_free(native_font_metrics_t* value) {
  if (!value) return;
  free_c_str(value->resolved_family);
  value->resolved_family = nullptr;
}

void native_view_frame_update_free(native_view_frame_update_t* value) {
  if (!value) return;
  native_rectangle_free(&value->frame);
}

void native_text_run_free(native_text_run_t* value) {
  if (!value) return;
  free_c_str(value->text);
  value->text = nullptr;
  free_c_str(value->font_family);
  value->font_family = nullptr;
  native_color_free(&value->foreground);
}

void native_text_layout_options_free(native_text_layout_options_t* value) {
  if (!value) return;
  free_c_str(value->font_family);
  value->font_family = nullptr;
}

void native_text_layout_metrics_free(native_text_layout_metrics_t* value) {
  if (!value) return;
  native_size_free(&value->size);
  native_rectangle_free(&value->logical_bounds);
  native_rectangle_free(&value->ink_bounds);
  native_edge_insets_free(&value->content_insets);
  native_edge_insets_free(&value->clip_margins);
}

void native_text_metrics_free(native_text_metrics_t* value) {
  if (!value) return;
  native_rectangle_free(&value->layout_bounds);
  native_rectangle_free(&value->ink_bounds);
  native_rectangle_free(&value->clipped_ink_bounds);
  native_edge_insets_free(&value->ink_overhang);
  native_edge_insets_free(&value->safety_margin);
  native_size_free(&value->measured_size);
}

void native_view_text_diagnostics_free(native_view_text_diagnostics_t* value) {
  if (!value) return;
  free_c_str(value->requested_font_family);
  value->requested_font_family = nullptr;
  free_c_str(value->actual_font_family);
  value->actual_font_family = nullptr;
  native_rectangle_free(&value->ink_bounds);
  native_rectangle_free(&value->layout_bounds);
}

void native_view_diagnostics_free(native_view_diagnostics_t* value) {
  if (!value) return;
  free_c_str(value->backend_name);
  value->backend_name = nullptr;
  native_rectangle_free(&value->requested_frame);
  native_rectangle_free(&value->actual_frame);
  native_rectangle_free(&value->bounds_in_root);
  native_rectangle_free(&value->visible_bounds_in_root);
  native_rectangle_free(&value->screen_bounds);
  native_rectangle_free(&value->visible_screen_bounds);
  native_rectangle_free(&value->parent_clip_bounds_in_root);
  native_rectangle_free(&value->scroll_viewport_bounds_in_root);
  native_view_text_diagnostics_free(&value->text);
}

void native_control_measure_options_free(native_control_measure_options_t* value) {
  if (!value) return;
  free_c_str(value->text);
  value->text = nullptr;
  free_c_str(value->font_family);
  value->font_family = nullptr;
}

void native_control_measure_result_free(native_control_measure_result_t* value) {
  if (!value) return;
  native_size_free(&value->natural_size);
  native_size_free(&value->minimum_size);
  native_edge_insets_free(&value->content_insets);
}

void native_view_interaction_state_free(native_view_interaction_state_t* value) { (void)value; }

native_view_t native_view_create(void) {
  return nativeapi::capi::Call<native_view_t>("native_view_create", 0, [&]() -> native_view_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::View>()); });
}

native_view_t native_view_create_with_native_view(void* native_view) {
  return nativeapi::capi::Call<native_view_t>("native_view_create_with_native_view", 0, [&]() -> native_view_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::View>(native_view)); });
}

bool native_view_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_view_is_supported", false, [&]() -> bool { return nativeapi::View::IsSupported(); });
}

bool native_view_is_backend_supported(native_view_backend_t backend) {
  return nativeapi::capi::Call<bool>("native_view_is_backend_supported", false, [&]() -> bool { return nativeapi::View::IsBackendSupported(to_cpp_view_backend(backend)); });
}

bool native_view_set_default_backend(native_view_backend_t backend) {
  return nativeapi::capi::Call<bool>("native_view_set_default_backend", false, [&]() -> bool { return nativeapi::View::SetDefaultBackend(to_cpp_view_backend(backend)); });
}

native_view_backend_t native_view_get_default_backend(void) {
  return nativeapi::capi::Call<native_view_backend_t>("native_view_get_default_backend", static_cast<native_view_backend_t>(NATIVE_VIEW_BACKEND_NATIVE), [&]() -> native_view_backend_t { return to_c_view_backend(nativeapi::View::GetDefaultBackend()); });
}

native_view_feature_support_t native_view_get_backend_feature_support(native_view_backend_t backend, native_view_feature_t feature) {
  return nativeapi::capi::Call<native_view_feature_support_t>("native_view_get_backend_feature_support", static_cast<native_view_feature_support_t>(NATIVE_VIEW_FEATURE_SUPPORT_UNKNOWN), [&]() -> native_view_feature_support_t { return to_c_view_feature_support(nativeapi::View::GetBackendFeatureSupport(to_cpp_view_backend(backend), to_cpp_view_feature(feature))); });
}

void native_view_begin_updates(void) {
  nativeapi::capi::CallVoid("native_view_begin_updates", [&]() { nativeapi::View::BeginUpdates(); });
}

void native_view_end_updates(bool redraw) {
  nativeapi::capi::CallVoid("native_view_end_updates", [&]() { nativeapi::View::EndUpdates(redraw); });
}

bool native_view_is_updating(void) {
  return nativeapi::capi::Call<bool>("native_view_is_updating", false, [&]() -> bool { return nativeapi::View::IsUpdating(); });
}

void native_view_set_frames(const native_view_frame_update_t* updates, size_t updates_count) {
  nativeapi::capi::CallVoid("native_view_set_frames", [&]() {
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
  });
}

native_size_t native_view_measure_text(const char* text, native_text_measure_options_t options) {
  return nativeapi::capi::Call<native_size_t>("native_view_measure_text", native_size_t{}, [&]() -> native_size_t {
    nativeapi::TextMeasureOptions options_cpp = {};
    if (!try_to_cpp_text_measure_options(options, options_cpp)) {
        return native_size_t{};
    }
    return to_c_size(nativeapi::View::MeasureText(std::string(text ? text : ""), options_cpp));
  });
}

native_text_metrics_t native_view_measure_text_metrics(const char* text, native_text_measure_options_t options) {
  return nativeapi::capi::Call<native_text_metrics_t>("native_view_measure_text_metrics", native_text_metrics_t{}, [&]() -> native_text_metrics_t {
    nativeapi::TextMeasureOptions options_cpp = {};
    if (!try_to_cpp_text_measure_options(options, options_cpp)) {
        return native_text_metrics_t{};
    }
    return to_c_text_metrics(nativeapi::View::MeasureTextMetrics(std::string(text ? text : ""), options_cpp));
  });
}

native_font_metrics_t native_view_measure_font_metrics(native_font_metrics_options_t options) {
  return nativeapi::capi::Call<native_font_metrics_t>("native_view_measure_font_metrics", native_font_metrics_t{}, [&]() -> native_font_metrics_t {
    nativeapi::FontMetricsOptions options_cpp = {};
    if (!try_to_cpp_font_metrics_options(options, options_cpp)) {
        return native_font_metrics_t{};
    }
    return to_c_font_metrics(nativeapi::View::MeasureFontMetrics(options_cpp));
  });
}

native_text_layout_metrics_t native_view_measure_text_layout(const char* text, native_text_layout_options_t options) {
  return nativeapi::capi::Call<native_text_layout_metrics_t>("native_view_measure_text_layout", native_text_layout_metrics_t{}, [&]() -> native_text_layout_metrics_t {
    nativeapi::TextLayoutOptions options_cpp = {};
    if (!try_to_cpp_text_layout_options(options, options_cpp)) {
        return native_text_layout_metrics_t{};
    }
    return to_c_text_layout_metrics(nativeapi::View::MeasureTextLayout(std::string(text ? text : ""), options_cpp));
  });
}

native_text_layout_metrics_t native_view_measure_text_runs_layout(const native_text_run_t* runs, size_t runs_count, native_text_layout_options_t options) {
  return nativeapi::capi::Call<native_text_layout_metrics_t>("native_view_measure_text_runs_layout", native_text_layout_metrics_t{}, [&]() -> native_text_layout_metrics_t {
    if (runs_count > 0 && !runs) {
        return native_text_layout_metrics_t{};
    }
    std::vector<nativeapi::TextRun> runs_cpp;
    runs_cpp.reserve(runs_count);
    for (size_t i = 0; i < runs_count; ++i) {
      runs_cpp.emplace_back();
      if (!try_to_cpp_text_run(runs[i], runs_cpp.back())) {
          return native_text_layout_metrics_t{};
      }
    }
    nativeapi::TextLayoutOptions options_cpp = {};
    if (!try_to_cpp_text_layout_options(options, options_cpp)) {
        return native_text_layout_metrics_t{};
    }
    return to_c_text_layout_metrics(nativeapi::View::MeasureTextRunsLayout(runs_cpp, options_cpp));
  });
}

native_control_measure_result_t native_view_measure_control(native_control_measure_options_t options, native_string_list_t items, native_window_t window) {
  return nativeapi::capi::Call<native_control_measure_result_t>("native_view_measure_control", native_control_measure_result_t{}, [&]() -> native_control_measure_result_t {
    nativeapi::ControlMeasureOptions options_cpp = {};
    if (!try_to_cpp_control_measure_options(options, options_cpp)) {
        return native_control_measure_result_t{};
    }
    std::vector<std::string> items_cpp;
    for (long i = 0; i < items.count; ++i) {
      items_cpp.emplace_back(items.items[i] ? items.items[i] : "");
    }
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    return to_c_control_measure_result(nativeapi::View::MeasureControl(options_cpp, items_cpp, window_cpp));
  });
}

void native_view_release_control_measure_resources(void) {
  nativeapi::capi::CallVoid("native_view_release_control_measure_resources", [&]() { nativeapi::View::ReleaseControlMeasureResources(); });
}

bool native_view_request_update(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, bool>(view, "native_view_request_update", false, [&](const auto& self) -> bool { return self->RequestUpdate(); });
}

void native_view_cancel_update(native_view_t view) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_cancel_update", [&](const auto& self) { self->CancelUpdate(); });
}

bool native_view_is_update_pending(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, bool>(view, "native_view_is_update_pending", false, [&](const auto& self) -> bool { return self->IsUpdatePending(); });
}

native_view_frame_stage_t native_view_get_guaranteed_frame_stage(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_view_frame_stage_t>(view, "native_view_get_guaranteed_frame_stage", static_cast<native_view_frame_stage_t>(NATIVE_VIEW_FRAME_STAGE_NONE), [&](const auto& self) -> native_view_frame_stage_t { return to_c_view_frame_stage(self->GetGuaranteedFrameStage()); });
}

unsigned long long native_view_request_frame_notification(native_view_t view, native_view_frame_stage_t required_stage) {
  return nativeapi::capi::WithHandle<nativeapi::View, unsigned long long>(view, "native_view_request_frame_notification", 0, [&](const auto& self) -> unsigned long long { return self->RequestFrameNotification(to_cpp_view_frame_stage(required_stage)); });
}

bool native_view_cancel_frame_notification(native_view_t view, unsigned long long update_id) {
  return nativeapi::capi::WithHandle<nativeapi::View, bool>(view, "native_view_cancel_frame_notification", false, [&](const auto& self) -> bool { return self->CancelFrameNotification(update_id); });
}

void native_view_cancel_all_frame_notifications(native_view_t view) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_cancel_all_frame_notifications", [&](const auto& self) { self->CancelAllFrameNotifications(); });
}

bool native_view_has_pending_frame_notifications(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, bool>(view, "native_view_has_pending_frame_notifications", false, [&](const auto& self) -> bool { return self->HasPendingFrameNotifications(); });
}

native_view_id_t native_view_get_id(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_view_id_t>(view, "native_view_get_id", 0, [&](const auto& self) -> native_view_id_t { return self->GetId(); });
}

native_view_backend_t native_view_get_backend(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_view_backend_t>(view, "native_view_get_backend", static_cast<native_view_backend_t>(NATIVE_VIEW_BACKEND_NATIVE), [&](const auto& self) -> native_view_backend_t { return to_c_view_backend(self->GetBackend()); });
}

native_view_feature_support_t native_view_get_feature_support(native_view_t view, native_view_feature_t feature) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_view_feature_support_t>(view, "native_view_get_feature_support", static_cast<native_view_feature_support_t>(NATIVE_VIEW_FEATURE_SUPPORT_UNKNOWN), [&](const auto& self) -> native_view_feature_support_t { return to_c_view_feature_support(self->GetFeatureSupport(to_cpp_view_feature(feature))); });
}

void native_view_add_subview(native_view_t view, native_view_t subview) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_add_subview", [&](const auto& self) {
    auto subview_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(subview);
    self->AddSubview(subview_cpp);
  });
}

void native_view_insert_subview(native_view_t view, unsigned long index, native_view_t subview) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_insert_subview", [&](const auto& self) {
    auto subview_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(subview);
    self->InsertSubview(index, subview_cpp);
  });
}

bool native_view_remove_subview(native_view_t view, native_view_t subview) {
  return nativeapi::capi::WithHandle<nativeapi::View, bool>(view, "native_view_remove_subview", false, [&](const auto& self) -> bool {
    auto subview_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(subview);
    return self->RemoveSubview(subview_cpp);
  });
}

bool native_view_remove_subview_at(native_view_t view, unsigned long index) {
  return nativeapi::capi::WithHandle<nativeapi::View, bool>(view, "native_view_remove_subview_at", false, [&](const auto& self) -> bool { return self->RemoveSubviewAt(index); });
}

void native_view_clear_subviews(native_view_t view) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_clear_subviews", [&](const auto& self) { self->ClearSubviews(); });
}

unsigned long native_view_get_subview_count(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, unsigned long>(view, "native_view_get_subview_count", 0, [&](const auto& self) -> unsigned long { return self->GetSubviewCount(); });
}

native_view_t native_view_get_subview_at(native_view_t view, unsigned long index) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_view_t>(view, "native_view_get_subview_at", 0, [&](const auto& self) -> native_view_t { return nativeapi::capi::Insert(self->GetSubviewAt(index)); });
}

native_view_list_t native_view_get_subviews(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_view_list_t>(view, "native_view_get_subviews", native_view_list_t{}, [&](const auto& self) -> native_view_list_t { return nativeapi::capi::MakeSharedHandleList<native_view_list_t, native_view_t, &native_view_list_t::views>(self->GetSubviews()); });
}

native_view_t native_view_get_parent(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_view_t>(view, "native_view_get_parent", 0, [&](const auto& self) -> native_view_t { return nativeapi::capi::Insert(self->GetParent()); });
}

native_window_t native_view_get_window(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_window_t>(view, "native_view_get_window", 0, [&](const auto& self) -> native_window_t { return nativeapi::capi::Insert(self->GetWindow()); });
}

void native_view_set_frame(native_view_t view, native_rectangle_t frame) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_frame", [&](const auto& self) {
    nativeapi::Rectangle frame_cpp = {};
    if (!try_to_cpp_rectangle(frame, frame_cpp)) {
        return;
    }
    self->SetFrame(frame_cpp);
  });
}

native_rectangle_t native_view_get_frame(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_rectangle_t>(view, "native_view_get_frame", native_rectangle_t{}, [&](const auto& self) -> native_rectangle_t { return to_c_rectangle(self->GetFrame()); });
}

native_rectangle_t native_view_get_bounds_in_root(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_rectangle_t>(view, "native_view_get_bounds_in_root", native_rectangle_t{}, [&](const auto& self) -> native_rectangle_t { return to_c_rectangle(self->GetBoundsInRoot()); });
}

native_view_diagnostics_t native_view_get_diagnostics(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_view_diagnostics_t>(view, "native_view_get_diagnostics", native_view_diagnostics_t{}, [&](const auto& self) -> native_view_diagnostics_t { return to_c_view_diagnostics(self->GetDiagnostics()); });
}

void native_view_set_preferred_size(native_view_t view, native_size_t size) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_preferred_size", [&](const auto& self) {
    nativeapi::Size size_cpp = {};
    if (!try_to_cpp_size(size, size_cpp)) {
        return;
    }
    self->SetPreferredSize(size_cpp);
  });
}

native_size_t native_view_get_preferred_size(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_size_t>(view, "native_view_get_preferred_size", native_size_t{}, [&](const auto& self) -> native_size_t { return to_c_size(self->GetPreferredSize()); });
}

native_size_t native_view_get_intrinsic_size(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_size_t>(view, "native_view_get_intrinsic_size", native_size_t{}, [&](const auto& self) -> native_size_t { return to_c_size(self->GetIntrinsicSize()); });
}

void native_view_set_flex(native_view_t view, double flex) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_flex", [&](const auto& self) { self->SetFlex(flex); });
}

double native_view_get_flex(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, double>(view, "native_view_get_flex", 0, [&](const auto& self) -> double { return self->GetFlex(); });
}

void native_view_set_alignment(native_view_t view, native_view_alignment_t alignment) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_alignment", [&](const auto& self) { self->SetAlignment(to_cpp_view_alignment(alignment)); });
}

native_view_alignment_t native_view_get_alignment(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_view_alignment_t>(view, "native_view_get_alignment", static_cast<native_view_alignment_t>(NATIVE_VIEW_ALIGNMENT_STRETCH), [&](const auto& self) -> native_view_alignment_t { return to_c_view_alignment(self->GetAlignment()); });
}

void native_view_set_layout(native_view_t view, native_view_layout_t layout) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_layout", [&](const auto& self) { self->SetLayout(to_cpp_view_layout(layout)); });
}

native_view_layout_t native_view_get_layout(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_view_layout_t>(view, "native_view_get_layout", static_cast<native_view_layout_t>(NATIVE_VIEW_LAYOUT_ABSOLUTE), [&](const auto& self) -> native_view_layout_t { return to_c_view_layout(self->GetLayout()); });
}

void native_view_set_spacing(native_view_t view, double spacing) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_spacing", [&](const auto& self) { self->SetSpacing(spacing); });
}

double native_view_get_spacing(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, double>(view, "native_view_get_spacing", 0, [&](const auto& self) -> double { return self->GetSpacing(); });
}

void native_view_set_padding(native_view_t view, native_edge_insets_t padding) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_padding", [&](const auto& self) {
    nativeapi::EdgeInsets padding_cpp = {};
    if (!try_to_cpp_edge_insets(padding, padding_cpp)) {
        return;
    }
    self->SetPadding(padding_cpp);
  });
}

native_edge_insets_t native_view_get_padding(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_edge_insets_t>(view, "native_view_get_padding", native_edge_insets_t{}, [&](const auto& self) -> native_edge_insets_t { return to_c_edge_insets(self->GetPadding()); });
}

void native_view_set_visible(native_view_t view, bool is_visible) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_visible", [&](const auto& self) { self->SetVisible(is_visible); });
}

bool native_view_is_visible(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, bool>(view, "native_view_is_visible", false, [&](const auto& self) -> bool { return self->IsVisible(); });
}

void native_view_set_enabled(native_view_t view, bool is_enabled) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_enabled", [&](const auto& self) { self->SetEnabled(is_enabled); });
}

bool native_view_is_enabled(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, bool>(view, "native_view_is_enabled", false, [&](const auto& self) -> bool { return self->IsEnabled(); });
}

void native_view_set_background_color(native_view_t view, native_color_t color) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_background_color", [&](const auto& self) {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetBackgroundColor(color_cpp);
  });
}

native_color_t native_view_get_background_color(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_color_t>(view, "native_view_get_background_color", native_color_t{}, [&](const auto& self) -> native_color_t { return to_c_color(self->GetBackgroundColor()); });
}

void native_view_set_border(native_view_t view, native_color_t color, double width) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_border", [&](const auto& self) {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetBorder(color_cpp, width);
  });
}

native_color_t native_view_get_border_color(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_color_t>(view, "native_view_get_border_color", native_color_t{}, [&](const auto& self) -> native_color_t { return to_c_color(self->GetBorderColor()); });
}

double native_view_get_border_width(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, double>(view, "native_view_get_border_width", 0, [&](const auto& self) -> double { return self->GetBorderWidth(); });
}

void native_view_set_corner_radius(native_view_t view, double radius) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_corner_radius", [&](const auto& self) { self->SetCornerRadius(radius); });
}

double native_view_get_corner_radius(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, double>(view, "native_view_get_corner_radius", 0, [&](const auto& self) -> double { return self->GetCornerRadius(); });
}

void native_view_set_opacity(native_view_t view, double opacity) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_opacity", [&](const auto& self) { self->SetOpacity(opacity); });
}

double native_view_get_opacity(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, double>(view, "native_view_get_opacity", 0, [&](const auto& self) -> double { return self->GetOpacity(); });
}

void native_view_set_clip_to_bounds(native_view_t view, bool is_clip_to_bounds) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_clip_to_bounds", [&](const auto& self) { self->SetClipToBounds(is_clip_to_bounds); });
}

bool native_view_is_clip_to_bounds(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, bool>(view, "native_view_is_clip_to_bounds", false, [&](const auto& self) -> bool { return self->IsClipToBounds(); });
}

void native_view_set_hit_test_visible(native_view_t view, bool is_hit_test_visible) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_hit_test_visible", [&](const auto& self) { self->SetHitTestVisible(is_hit_test_visible); });
}

bool native_view_is_hit_test_visible(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, bool>(view, "native_view_is_hit_test_visible", false, [&](const auto& self) -> bool { return self->IsHitTestVisible(); });
}

void native_view_set_inactive_hover_enabled(native_view_t view, bool is_inactive_hover_enabled) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_inactive_hover_enabled", [&](const auto& self) { self->SetInactiveHoverEnabled(is_inactive_hover_enabled); });
}

bool native_view_is_inactive_hover_enabled(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, bool>(view, "native_view_is_inactive_hover_enabled", false, [&](const auto& self) -> bool { return self->IsInactiveHoverEnabled(); });
}

void native_view_set_shadow(native_view_t view, native_color_t color, double radius, double offset_x, double offset_y) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_shadow", [&](const auto& self) {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetShadow(color_cpp, radius, offset_x, offset_y);
  });
}

void native_view_clear_shadow(native_view_t view) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_clear_shadow", [&](const auto& self) { self->ClearShadow(); });
}

bool native_view_has_shadow(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, bool>(view, "native_view_has_shadow", false, [&](const auto& self) -> bool { return self->HasShadow(); });
}

void native_view_set_transform(native_view_t view, double scale_x, double scale_y, double rotation_degrees) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_transform", [&](const auto& self) { self->SetTransform(scale_x, scale_y, rotation_degrees); });
}

void native_view_reset_transform(native_view_t view) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_reset_transform", [&](const auto& self) { self->ResetTransform(); });
}

void native_view_set_tooltip(native_view_t view, const char* tooltip) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_tooltip", [&](const auto& self) {
    std::optional<std::string> tooltip_cpp;
    if (tooltip) {
      tooltip_cpp = std::string(tooltip);
    }
    self->SetTooltip(tooltip_cpp);
  });
}

char* native_view_get_tooltip(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, char*>(view, "native_view_get_tooltip", nullptr, [&](const auto& self) -> char* { return nativeapi::capi::OptionalToCStr(self->GetTooltip()); });
}

void native_view_set_cursor(native_view_t view, native_view_cursor_t cursor) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_cursor", [&](const auto& self) { self->SetCursor(to_cpp_view_cursor(cursor)); });
}

native_view_cursor_t native_view_get_cursor(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_view_cursor_t>(view, "native_view_get_cursor", static_cast<native_view_cursor_t>(NATIVE_VIEW_CURSOR_INHERIT), [&](const auto& self) -> native_view_cursor_t { return to_c_view_cursor(self->GetCursor()); });
}

void native_view_set_accessibility_label(native_view_t view, const char* label) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_set_accessibility_label", [&](const auto& self) {
    std::optional<std::string> label_cpp;
    if (label) {
      label_cpp = std::string(label);
    }
    self->SetAccessibilityLabel(label_cpp);
  });
}

char* native_view_get_accessibility_label(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, char*>(view, "native_view_get_accessibility_label", nullptr, [&](const auto& self) -> char* { return nativeapi::capi::OptionalToCStr(self->GetAccessibilityLabel()); });
}

void native_view_focus(native_view_t view) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_focus", [&](const auto& self) { self->Focus(); });
}

void native_view_blur(native_view_t view) {
  nativeapi::capi::WithHandleVoid<nativeapi::View>(view, "native_view_blur", [&](const auto& self) { self->Blur(); });
}

bool native_view_is_focused(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, bool>(view, "native_view_is_focused", false, [&](const auto& self) -> bool { return self->IsFocused(); });
}

native_view_interaction_state_t native_view_get_interaction_state(native_view_t view) {
  return nativeapi::capi::WithHandle<nativeapi::View, native_view_interaction_state_t>(view, "native_view_get_interaction_state", native_view_interaction_state_t{}, [&](const auto& self) -> native_view_interaction_state_t { return to_c_view_interaction_state(self->GetInteractionState()); });
}

void* native_view_get_native_object(native_view_t view) { return nativeapi::capi::GetNativeObject<nativeapi::View>(view); }
void native_view_free(native_view_t view) { nativeapi::capi::Release(view); }
void native_view_list_free(native_view_list_t* list) { nativeapi::capi::FreeHandleList<native_view_list_t, native_view_t, &native_view_list_t::views>(list); }
void native_view_list_release(native_view_list_t* list) { nativeapi::capi::ReleaseHandleList<native_view_list_t, native_view_t, &native_view_list_t::views>(list); }

native_listener_id_t native_view_add_listener(native_view_t view, native_view_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::ViewEvent, native_view_event_t, to_c_view_event, free_c_view_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_view_add_listener_async(native_view_t view, native_view_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::ViewEvent, native_view_event_t, to_c_view_event, free_c_view_event>(*self, callback, std::move(holder), [](const nativeapi::ViewEvent& event) -> std::shared_ptr<nativeapi::EventRequest> {
    std::shared_ptr<nativeapi::EventRequest> request;
    if (const auto* typed = dynamic_cast<const nativeapi::ViewKeyEvent*>(&event)) request = typed->GetRequest();
    if (const auto* typed = dynamic_cast<const nativeapi::TextViewPasteRequestedEvent*>(&event)) request = typed->GetRequest();
    return request;
  }) : 0;
}

bool native_view_remove_listener(native_view_t view, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::View>(view);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

native_label_t native_label_create(const char* text) {
  return nativeapi::capi::Call<native_label_t>("native_label_create", 0, [&]() -> native_label_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::Label>(std::string(text ? text : ""))); });
}

void native_label_set_text(native_label_t label, const char* text) {
  nativeapi::capi::WithHandleVoid<nativeapi::Label>(label, "native_label_set_text", [&](const auto& self) { self->SetText(std::string(text ? text : "")); });
}

char* native_label_get_text(native_label_t label) {
  return nativeapi::capi::WithHandle<nativeapi::Label, char*>(label, "native_label_get_text", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetText()); });
}

void native_label_set_text_color(native_label_t label, native_color_t color) {
  nativeapi::capi::WithHandleVoid<nativeapi::Label>(label, "native_label_set_text_color", [&](const auto& self) {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetTextColor(color_cpp);
  });
}

native_color_t native_label_get_text_color(native_label_t label) {
  return nativeapi::capi::WithHandle<nativeapi::Label, native_color_t>(label, "native_label_get_text_color", native_color_t{}, [&](const auto& self) -> native_color_t { return to_c_color(self->GetTextColor()); });
}

void native_label_set_font_size(native_label_t label, double size) {
  nativeapi::capi::WithHandleVoid<nativeapi::Label>(label, "native_label_set_font_size", [&](const auto& self) { self->SetFontSize(size); });
}

double native_label_get_font_size(native_label_t label) {
  return nativeapi::capi::WithHandle<nativeapi::Label, double>(label, "native_label_get_font_size", 0, [&](const auto& self) -> double { return self->GetFontSize(); });
}

void native_label_set_font_family(native_label_t label, const char* family) {
  nativeapi::capi::WithHandleVoid<nativeapi::Label>(label, "native_label_set_font_family", [&](const auto& self) {
    std::optional<std::string> family_cpp;
    if (family) {
      family_cpp = std::string(family);
    }
    self->SetFontFamily(family_cpp);
  });
}

char* native_label_get_font_family(native_label_t label) {
  return nativeapi::capi::WithHandle<nativeapi::Label, char*>(label, "native_label_get_font_family", nullptr, [&](const auto& self) -> char* { return nativeapi::capi::OptionalToCStr(self->GetFontFamily()); });
}

void native_label_set_font_weight(native_label_t label, int weight) {
  nativeapi::capi::WithHandleVoid<nativeapi::Label>(label, "native_label_set_font_weight", [&](const auto& self) { self->SetFontWeight(weight); });
}

int native_label_get_font_weight(native_label_t label) {
  return nativeapi::capi::WithHandle<nativeapi::Label, int>(label, "native_label_get_font_weight", 0, [&](const auto& self) -> int { return self->GetFontWeight(); });
}

void native_label_set_text_alignment(native_label_t label, native_text_alignment_t alignment) {
  nativeapi::capi::WithHandleVoid<nativeapi::Label>(label, "native_label_set_text_alignment", [&](const auto& self) { self->SetTextAlignment(to_cpp_text_alignment(alignment)); });
}

native_text_alignment_t native_label_get_text_alignment(native_label_t label) {
  return nativeapi::capi::WithHandle<nativeapi::Label, native_text_alignment_t>(label, "native_label_get_text_alignment", static_cast<native_text_alignment_t>(NATIVE_TEXT_ALIGNMENT_START), [&](const auto& self) -> native_text_alignment_t { return to_c_text_alignment(self->GetTextAlignment()); });
}

void native_label_set_text_vertical_alignment(native_label_t label, native_text_vertical_alignment_t alignment) {
  nativeapi::capi::WithHandleVoid<nativeapi::Label>(label, "native_label_set_text_vertical_alignment", [&](const auto& self) { self->SetTextVerticalAlignment(to_cpp_text_vertical_alignment(alignment)); });
}

native_text_vertical_alignment_t native_label_get_text_vertical_alignment(native_label_t label) {
  return nativeapi::capi::WithHandle<nativeapi::Label, native_text_vertical_alignment_t>(label, "native_label_get_text_vertical_alignment", static_cast<native_text_vertical_alignment_t>(NATIVE_TEXT_VERTICAL_ALIGNMENT_TOP), [&](const auto& self) -> native_text_vertical_alignment_t { return to_c_text_vertical_alignment(self->GetTextVerticalAlignment()); });
}

native_text_layout_metrics_t native_label_get_text_layout_metrics(native_label_t label) {
  return nativeapi::capi::WithHandle<nativeapi::Label, native_text_layout_metrics_t>(label, "native_label_get_text_layout_metrics", native_text_layout_metrics_t{}, [&](const auto& self) -> native_text_layout_metrics_t { return to_c_text_layout_metrics(self->GetTextLayoutMetrics()); });
}

void native_label_set_line_limit(native_label_t label, int limit) {
  nativeapi::capi::WithHandleVoid<nativeapi::Label>(label, "native_label_set_line_limit", [&](const auto& self) { self->SetLineLimit(limit); });
}

int native_label_get_line_limit(native_label_t label) {
  return nativeapi::capi::WithHandle<nativeapi::Label, int>(label, "native_label_get_line_limit", 0, [&](const auto& self) -> int { return self->GetLineLimit(); });
}

void native_label_set_truncation_mode(native_label_t label, native_text_truncation_mode_t mode) {
  nativeapi::capi::WithHandleVoid<nativeapi::Label>(label, "native_label_set_truncation_mode", [&](const auto& self) { self->SetTruncationMode(to_cpp_text_truncation_mode(mode)); });
}

native_text_truncation_mode_t native_label_get_truncation_mode(native_label_t label) {
  return nativeapi::capi::WithHandle<nativeapi::Label, native_text_truncation_mode_t>(label, "native_label_get_truncation_mode", static_cast<native_text_truncation_mode_t>(NATIVE_TEXT_TRUNCATION_MODE_TAIL), [&](const auto& self) -> native_text_truncation_mode_t { return to_c_text_truncation_mode(self->GetTruncationMode()); });
}

void native_label_set_line_height(native_label_t label, double height) {
  nativeapi::capi::WithHandleVoid<nativeapi::Label>(label, "native_label_set_line_height", [&](const auto& self) { self->SetLineHeight(height); });
}

double native_label_get_line_height(native_label_t label) {
  return nativeapi::capi::WithHandle<nativeapi::Label, double>(label, "native_label_get_line_height", 0, [&](const auto& self) -> double { return self->GetLineHeight(); });
}

void native_label_set_line_spacing(native_label_t label, double spacing) {
  nativeapi::capi::WithHandleVoid<nativeapi::Label>(label, "native_label_set_line_spacing", [&](const auto& self) { self->SetLineSpacing(spacing); });
}

double native_label_get_line_spacing(native_label_t label) {
  return nativeapi::capi::WithHandle<nativeapi::Label, double>(label, "native_label_get_line_spacing", 0, [&](const auto& self) -> double { return self->GetLineSpacing(); });
}

void native_label_set_tracking(native_label_t label, double tracking) {
  nativeapi::capi::WithHandleVoid<nativeapi::Label>(label, "native_label_set_tracking", [&](const auto& self) { self->SetTracking(tracking); });
}

double native_label_get_tracking(native_label_t label) {
  return nativeapi::capi::WithHandle<nativeapi::Label, double>(label, "native_label_get_tracking", 0, [&](const auto& self) -> double { return self->GetTracking(); });
}

void native_label_set_text_runs(native_label_t label, const native_text_run_t* runs, size_t runs_count) {
  nativeapi::capi::WithHandleVoid<nativeapi::Label>(label, "native_label_set_text_runs", [&](const auto& self) {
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
  });
}

void native_label_clear_text_runs(native_label_t label) {
  nativeapi::capi::WithHandleVoid<nativeapi::Label>(label, "native_label_clear_text_runs", [&](const auto& self) { self->ClearTextRuns(); });
}

void native_label_free(native_label_t label) { nativeapi::capi::Release(label); }

native_button_t native_button_create(const char* text) {
  return nativeapi::capi::Call<native_button_t>("native_button_create", 0, [&]() -> native_button_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::Button>(std::string(text ? text : ""))); });
}

void native_button_set_text(native_button_t button, const char* text) {
  nativeapi::capi::WithHandleVoid<nativeapi::Button>(button, "native_button_set_text", [&](const auto& self) { self->SetText(std::string(text ? text : "")); });
}

char* native_button_get_text(native_button_t button) {
  return nativeapi::capi::WithHandle<nativeapi::Button, char*>(button, "native_button_get_text", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetText()); });
}

void native_button_set_font_size(native_button_t button, double size) {
  nativeapi::capi::WithHandleVoid<nativeapi::Button>(button, "native_button_set_font_size", [&](const auto& self) { self->SetFontSize(size); });
}

double native_button_get_font_size(native_button_t button) {
  return nativeapi::capi::WithHandle<nativeapi::Button, double>(button, "native_button_get_font_size", 0, [&](const auto& self) -> double { return self->GetFontSize(); });
}

void native_button_set_font_family(native_button_t button, const char* family) {
  nativeapi::capi::WithHandleVoid<nativeapi::Button>(button, "native_button_set_font_family", [&](const auto& self) {
    std::optional<std::string> family_cpp;
    if (family) {
      family_cpp = std::string(family);
    }
    self->SetFontFamily(family_cpp);
  });
}

char* native_button_get_font_family(native_button_t button) {
  return nativeapi::capi::WithHandle<nativeapi::Button, char*>(button, "native_button_get_font_family", nullptr, [&](const auto& self) -> char* { return nativeapi::capi::OptionalToCStr(self->GetFontFamily()); });
}

void native_button_set_font_weight(native_button_t button, int weight) {
  nativeapi::capi::WithHandleVoid<nativeapi::Button>(button, "native_button_set_font_weight", [&](const auto& self) { self->SetFontWeight(weight); });
}

int native_button_get_font_weight(native_button_t button) {
  return nativeapi::capi::WithHandle<nativeapi::Button, int>(button, "native_button_get_font_weight", 0, [&](const auto& self) -> int { return self->GetFontWeight(); });
}

void native_button_free(native_button_t button) { nativeapi::capi::Release(button); }

native_text_field_t native_text_field_create(const char* text) {
  return nativeapi::capi::Call<native_text_field_t>("native_text_field_create", 0, [&]() -> native_text_field_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::TextField>(std::string(text ? text : ""))); });
}

void native_text_field_set_text(native_text_field_t text_field, const char* text) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextField>(text_field, "native_text_field_set_text", [&](const auto& self) { self->SetText(std::string(text ? text : "")); });
}

char* native_text_field_get_text(native_text_field_t text_field) {
  return nativeapi::capi::WithHandle<nativeapi::TextField, char*>(text_field, "native_text_field_get_text", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetText()); });
}

void native_text_field_set_text_color(native_text_field_t text_field, native_color_t color) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextField>(text_field, "native_text_field_set_text_color", [&](const auto& self) {
    nativeapi::Color color_cpp = {};
    if (!try_to_cpp_color(color, color_cpp)) {
        return;
    }
    self->SetTextColor(color_cpp);
  });
}

native_color_t native_text_field_get_text_color(native_text_field_t text_field) {
  return nativeapi::capi::WithHandle<nativeapi::TextField, native_color_t>(text_field, "native_text_field_get_text_color", native_color_t{}, [&](const auto& self) -> native_color_t { return to_c_color(self->GetTextColor()); });
}

void native_text_field_set_font_size(native_text_field_t text_field, double size) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextField>(text_field, "native_text_field_set_font_size", [&](const auto& self) { self->SetFontSize(size); });
}

double native_text_field_get_font_size(native_text_field_t text_field) {
  return nativeapi::capi::WithHandle<nativeapi::TextField, double>(text_field, "native_text_field_get_font_size", 0, [&](const auto& self) -> double { return self->GetFontSize(); });
}

void native_text_field_set_font_family(native_text_field_t text_field, const char* family) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextField>(text_field, "native_text_field_set_font_family", [&](const auto& self) {
    std::optional<std::string> family_cpp;
    if (family) {
      family_cpp = std::string(family);
    }
    self->SetFontFamily(family_cpp);
  });
}

char* native_text_field_get_font_family(native_text_field_t text_field) {
  return nativeapi::capi::WithHandle<nativeapi::TextField, char*>(text_field, "native_text_field_get_font_family", nullptr, [&](const auto& self) -> char* { return nativeapi::capi::OptionalToCStr(self->GetFontFamily()); });
}

void native_text_field_set_font_weight(native_text_field_t text_field, int weight) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextField>(text_field, "native_text_field_set_font_weight", [&](const auto& self) { self->SetFontWeight(weight); });
}

int native_text_field_get_font_weight(native_text_field_t text_field) {
  return nativeapi::capi::WithHandle<nativeapi::TextField, int>(text_field, "native_text_field_get_font_weight", 0, [&](const auto& self) -> int { return self->GetFontWeight(); });
}

void native_text_field_set_text_alignment(native_text_field_t text_field, native_text_alignment_t alignment) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextField>(text_field, "native_text_field_set_text_alignment", [&](const auto& self) { self->SetTextAlignment(to_cpp_text_alignment(alignment)); });
}

native_text_alignment_t native_text_field_get_text_alignment(native_text_field_t text_field) {
  return nativeapi::capi::WithHandle<nativeapi::TextField, native_text_alignment_t>(text_field, "native_text_field_get_text_alignment", static_cast<native_text_alignment_t>(NATIVE_TEXT_ALIGNMENT_START), [&](const auto& self) -> native_text_alignment_t { return to_c_text_alignment(self->GetTextAlignment()); });
}

void native_text_field_set_placeholder(native_text_field_t text_field, const char* placeholder) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextField>(text_field, "native_text_field_set_placeholder", [&](const auto& self) {
    std::optional<std::string> placeholder_cpp;
    if (placeholder) {
      placeholder_cpp = std::string(placeholder);
    }
    self->SetPlaceholder(placeholder_cpp);
  });
}

char* native_text_field_get_placeholder(native_text_field_t text_field) {
  return nativeapi::capi::WithHandle<nativeapi::TextField, char*>(text_field, "native_text_field_get_placeholder", nullptr, [&](const auto& self) -> char* { return nativeapi::capi::OptionalToCStr(self->GetPlaceholder()); });
}

void native_text_field_set_editable(native_text_field_t text_field, bool is_editable) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextField>(text_field, "native_text_field_set_editable", [&](const auto& self) { self->SetEditable(is_editable); });
}

bool native_text_field_is_editable(native_text_field_t text_field) {
  return nativeapi::capi::WithHandle<nativeapi::TextField, bool>(text_field, "native_text_field_is_editable", false, [&](const auto& self) -> bool { return self->IsEditable(); });
}

void native_text_field_set_secure(native_text_field_t text_field, bool is_secure) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextField>(text_field, "native_text_field_set_secure", [&](const auto& self) { self->SetSecure(is_secure); });
}

bool native_text_field_is_secure(native_text_field_t text_field) {
  return nativeapi::capi::WithHandle<nativeapi::TextField, bool>(text_field, "native_text_field_is_secure", false, [&](const auto& self) -> bool { return self->IsSecure(); });
}

void native_text_field_set_multiline(native_text_field_t text_field, bool is_multiline) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextField>(text_field, "native_text_field_set_multiline", [&](const auto& self) { self->SetMultiline(is_multiline); });
}

bool native_text_field_is_multiline(native_text_field_t text_field) {
  return nativeapi::capi::WithHandle<nativeapi::TextField, bool>(text_field, "native_text_field_is_multiline", false, [&](const auto& self) -> bool { return self->IsMultiline(); });
}

void native_text_field_set_bordered(native_text_field_t text_field, bool is_bordered) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextField>(text_field, "native_text_field_set_bordered", [&](const auto& self) { self->SetBordered(is_bordered); });
}

bool native_text_field_is_bordered(native_text_field_t text_field) {
  return nativeapi::capi::WithHandle<nativeapi::TextField, bool>(text_field, "native_text_field_is_bordered", false, [&](const auto& self) -> bool { return self->IsBordered(); });
}

void native_text_field_set_selection(native_text_field_t text_field, native_text_range_t range) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextField>(text_field, "native_text_field_set_selection", [&](const auto& self) {
    nativeapi::TextRange range_cpp = {};
    if (!try_to_cpp_text_range(range, range_cpp)) {
        return;
    }
    self->SetSelection(range_cpp);
  });
}

native_text_range_t native_text_field_get_selection(native_text_field_t text_field) {
  return nativeapi::capi::WithHandle<nativeapi::TextField, native_text_range_t>(text_field, "native_text_field_get_selection", native_text_range_t{}, [&](const auto& self) -> native_text_range_t { return to_c_text_range(self->GetSelection()); });
}

bool native_text_field_is_composing(native_text_field_t text_field) {
  return nativeapi::capi::WithHandle<nativeapi::TextField, bool>(text_field, "native_text_field_is_composing", false, [&](const auto& self) -> bool { return self->IsComposing(); });
}

void native_text_field_free(native_text_field_t text_field) { nativeapi::capi::Release(text_field); }

native_text_view_t native_text_view_create(const char* text) {
  return nativeapi::capi::Call<native_text_view_t>("native_text_view_create", 0, [&]() -> native_text_view_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::TextView>(std::string(text ? text : ""))); });
}

void native_text_view_set_text(native_text_view_t text_view, const char* text) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextView>(text_view, "native_text_view_set_text", [&](const auto& self) { self->SetText(std::string(text ? text : "")); });
}

char* native_text_view_get_text(native_text_view_t text_view) {
  return nativeapi::capi::WithHandle<nativeapi::TextView, char*>(text_view, "native_text_view_get_text", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetText()); });
}

void native_text_view_set_editable(native_text_view_t text_view, bool is_editable) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextView>(text_view, "native_text_view_set_editable", [&](const auto& self) { self->SetEditable(is_editable); });
}

bool native_text_view_is_editable(native_text_view_t text_view) {
  return nativeapi::capi::WithHandle<nativeapi::TextView, bool>(text_view, "native_text_view_is_editable", false, [&](const auto& self) -> bool { return self->IsEditable(); });
}

void native_text_view_set_selectable(native_text_view_t text_view, bool is_selectable) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextView>(text_view, "native_text_view_set_selectable", [&](const auto& self) { self->SetSelectable(is_selectable); });
}

bool native_text_view_is_selectable(native_text_view_t text_view) {
  return nativeapi::capi::WithHandle<nativeapi::TextView, bool>(text_view, "native_text_view_is_selectable", false, [&](const auto& self) -> bool { return self->IsSelectable(); });
}

void native_text_view_set_font_size(native_text_view_t text_view, double font_size) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextView>(text_view, "native_text_view_set_font_size", [&](const auto& self) { self->SetFontSize(font_size); });
}

double native_text_view_get_font_size(native_text_view_t text_view) {
  return nativeapi::capi::WithHandle<nativeapi::TextView, double>(text_view, "native_text_view_get_font_size", 0, [&](const auto& self) -> double { return self->GetFontSize(); });
}

void native_text_view_set_line_height(native_text_view_t text_view, double line_height) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextView>(text_view, "native_text_view_set_line_height", [&](const auto& self) { self->SetLineHeight(line_height); });
}

double native_text_view_get_line_height(native_text_view_t text_view) {
  return nativeapi::capi::WithHandle<nativeapi::TextView, double>(text_view, "native_text_view_get_line_height", 0, [&](const auto& self) -> double { return self->GetLineHeight(); });
}

void native_text_view_set_selection_color(native_text_view_t text_view, native_color_t selection_color) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextView>(text_view, "native_text_view_set_selection_color", [&](const auto& self) {
    nativeapi::Color selection_color_cpp = {};
    if (!try_to_cpp_color(selection_color, selection_color_cpp)) {
        return;
    }
    self->SetSelectionColor(selection_color_cpp);
  });
}

native_color_t native_text_view_get_selection_color(native_text_view_t text_view) {
  return nativeapi::capi::WithHandle<nativeapi::TextView, native_color_t>(text_view, "native_text_view_get_selection_color", native_color_t{}, [&](const auto& self) -> native_color_t { return to_c_color(self->GetSelectionColor()); });
}

void native_text_view_set_placeholder(native_text_view_t text_view, const char* placeholder) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextView>(text_view, "native_text_view_set_placeholder", [&](const auto& self) {
    std::optional<std::string> placeholder_cpp;
    if (placeholder) {
      placeholder_cpp = std::string(placeholder);
    }
    self->SetPlaceholder(placeholder_cpp);
  });
}

char* native_text_view_get_placeholder(native_text_view_t text_view) {
  return nativeapi::capi::WithHandle<nativeapi::TextView, char*>(text_view, "native_text_view_get_placeholder", nullptr, [&](const auto& self) -> char* { return nativeapi::capi::OptionalToCStr(self->GetPlaceholder()); });
}

void native_text_view_set_placeholder_color(native_text_view_t text_view, native_color_t placeholder_color) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextView>(text_view, "native_text_view_set_placeholder_color", [&](const auto& self) {
    nativeapi::Color placeholder_color_cpp = {};
    if (!try_to_cpp_color(placeholder_color, placeholder_color_cpp)) {
        return;
    }
    self->SetPlaceholderColor(placeholder_color_cpp);
  });
}

native_color_t native_text_view_get_placeholder_color(native_text_view_t text_view) {
  return nativeapi::capi::WithHandle<nativeapi::TextView, native_color_t>(text_view, "native_text_view_get_placeholder_color", native_color_t{}, [&](const auto& self) -> native_color_t { return to_c_color(self->GetPlaceholderColor()); });
}

void native_text_view_set_placeholder_wrapped(native_text_view_t text_view, bool is_placeholder_wrapped) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextView>(text_view, "native_text_view_set_placeholder_wrapped", [&](const auto& self) { self->SetPlaceholderWrapped(is_placeholder_wrapped); });
}

bool native_text_view_is_placeholder_wrapped(native_text_view_t text_view) {
  return nativeapi::capi::WithHandle<nativeapi::TextView, bool>(text_view, "native_text_view_is_placeholder_wrapped", false, [&](const auto& self) -> bool { return self->IsPlaceholderWrapped(); });
}

void native_text_view_set_submit_mode(native_text_view_t text_view, native_text_view_submit_mode_t submit_mode) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextView>(text_view, "native_text_view_set_submit_mode", [&](const auto& self) { self->SetSubmitMode(to_cpp_text_view_submit_mode(submit_mode)); });
}

native_text_view_submit_mode_t native_text_view_get_submit_mode(native_text_view_t text_view) {
  return nativeapi::capi::WithHandle<nativeapi::TextView, native_text_view_submit_mode_t>(text_view, "native_text_view_get_submit_mode", static_cast<native_text_view_submit_mode_t>(NATIVE_TEXT_VIEW_SUBMIT_MODE_NEWLINE), [&](const auto& self) -> native_text_view_submit_mode_t { return to_c_text_view_submit_mode(self->GetSubmitMode()); });
}

void native_text_view_set_accessibility_identifier(native_text_view_t text_view, const char* accessibility_identifier) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextView>(text_view, "native_text_view_set_accessibility_identifier", [&](const auto& self) {
    std::optional<std::string> accessibility_identifier_cpp;
    if (accessibility_identifier) {
      accessibility_identifier_cpp = std::string(accessibility_identifier);
    }
    self->SetAccessibilityIdentifier(accessibility_identifier_cpp);
  });
}

char* native_text_view_get_accessibility_identifier(native_text_view_t text_view) {
  return nativeapi::capi::WithHandle<nativeapi::TextView, char*>(text_view, "native_text_view_get_accessibility_identifier", nullptr, [&](const auto& self) -> char* { return nativeapi::capi::OptionalToCStr(self->GetAccessibilityIdentifier()); });
}

bool native_text_view_is_composing(native_text_view_t text_view) {
  return nativeapi::capi::WithHandle<nativeapi::TextView, bool>(text_view, "native_text_view_is_composing", false, [&](const auto& self) -> bool { return self->IsComposing(); });
}

void native_text_view_select_all(native_text_view_t text_view) {
  nativeapi::capi::WithHandleVoid<nativeapi::TextView>(text_view, "native_text_view_select_all", [&](const auto& self) { self->SelectAll(); });
}

double native_text_view_get_content_height(native_text_view_t text_view) {
  return nativeapi::capi::WithHandle<nativeapi::TextView, double>(text_view, "native_text_view_get_content_height", 0, [&](const auto& self) -> double { return self->GetContentHeight(); });
}

void native_text_view_free(native_text_view_t text_view) { nativeapi::capi::Release(text_view); }

native_image_view_t native_image_view_create(void) {
  return nativeapi::capi::Call<native_image_view_t>("native_image_view_create", 0, [&]() -> native_image_view_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::ImageView>()); });
}

void native_image_view_set_image(native_image_view_t image_view, native_image_t image) {
  nativeapi::capi::WithHandleVoid<nativeapi::ImageView>(image_view, "native_image_view_set_image", [&](const auto& self) {
    auto image_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(image);
    self->SetImage(image_cpp);
  });
}

native_image_t native_image_view_get_image(native_image_view_t image_view) {
  return nativeapi::capi::WithHandle<nativeapi::ImageView, native_image_t>(image_view, "native_image_view_get_image", 0, [&](const auto& self) -> native_image_t { return nativeapi::capi::Insert(self->GetImage()); });
}

void native_image_view_free(native_image_view_t image_view) { nativeapi::capi::Release(image_view); }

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
  if (const auto* typed = dynamic_cast<const nativeapi::ViewInteractionStateChangedEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_INTERACTION_STATE_CHANGED;
    out->data.interaction_state_changed.state = to_c_view_interaction_state(typed->GetState());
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
  if (const auto* typed = dynamic_cast<const nativeapi::ViewFrameNotificationEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_FRAME_NOTIFICATION;
    out->data.frame_notification.update_id = typed->GetUpdateId();
    out->data.frame_notification.presented_update_id = typed->GetPresentedUpdateId();
    out->data.frame_notification.backend = to_c_view_backend(typed->GetBackend());
    out->data.frame_notification.requested_stage = to_c_view_frame_stage(typed->GetRequestedStage());
    out->data.frame_notification.reached_stage = to_c_view_frame_stage(typed->GetReachedStage());
    out->data.frame_notification.status = to_c_view_frame_notification_status(typed->GetStatus());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ViewMouseEnteredEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_MOUSE_ENTERED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ViewMouseExitedEvent*>(&event)) {
    out->type = NATIVE_VIEW_EVENT_TYPE_MOUSE_EXITED;
    (void)typed;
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

