// Toggle, Checkbox, Slider, Picker, ProgressBar, and Separator on GTK 4 / GTK 3.

#include "../../view_controls.h"

#ifndef NATIVEAPI_EXCLUDE_VIEW_CONTROLS

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "view_internal_linux.h"

namespace nativeapi {

namespace {

constexpr const char* kExtControlHookKey = "NativeAPIExtControlHook";
constexpr const char* kProgressPulseTimerKey = "NativeAPIProgressPulseTimer";

ViewInternal::NativeControl Adopt(GtkWidget* widget) {
  if (!widget) {
    return ViewInternal::NativeControl{nullptr};
  }
  g_object_ref_sink(widget);
#if !NATIVEAPI_GTK4
  gtk_widget_show_all(widget);
#endif
  return ViewInternal::NativeControl{widget};
}

struct GtkExtControlHook {
  GtkWidget* widget = nullptr;
  gulong signal_id = 0;
  std::function<void(bool)> bool_cb;
  std::function<void(double)> double_cb;
  std::function<void(int)> int_cb;
};

void DestroyGtkExtControlHook(gpointer data) {
  auto* hook = static_cast<GtkExtControlHook*>(data);
  if (!hook) {
    return;
  }
  if (hook->widget && G_IS_OBJECT(hook->widget) && hook->signal_id != 0 &&
      g_signal_handler_is_connected(hook->widget, hook->signal_id)) {
    g_signal_handler_disconnect(hook->widget, hook->signal_id);
  }
  hook->widget = nullptr;
  hook->signal_id = 0;
  delete hook;
}

void ClearHook(GtkWidget* widget) {
  if (widget && G_IS_OBJECT(widget)) {
    g_object_set_data(G_OBJECT(widget), kExtControlHookKey, nullptr);
  }
}

void OnToggleActiveChanged(GObject* obj, GParamSpec*, gpointer data) {
  auto* hook = static_cast<GtkExtControlHook*>(data);
  if (!hook || !hook->bool_cb || !GTK_IS_SWITCH(obj)) {
    return;
  }
  auto cb = hook->bool_cb;
  cb(gtk_switch_get_active(GTK_SWITCH(obj)) != FALSE);
}

void OnCheckboxToggled(GtkWidget* widget, gpointer data) {
  auto* hook = static_cast<GtkExtControlHook*>(data);
  if (!hook || !hook->bool_cb) {
    return;
  }
#if NATIVEAPI_GTK4
  const bool checked =
      GTK_IS_CHECK_BUTTON(widget) && gtk_check_button_get_active(GTK_CHECK_BUTTON(widget)) != FALSE;
#else
  const bool checked = GTK_IS_TOGGLE_BUTTON(widget) &&
                       gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(widget)) != FALSE;
#endif
  auto cb = hook->bool_cb;
  cb(checked);
}

void OnSliderValueChanged(GtkRange* range, gpointer data) {
  auto* hook = static_cast<GtkExtControlHook*>(data);
  if (!hook || !hook->double_cb || !GTK_IS_RANGE(range)) {
    return;
  }
  auto cb = hook->double_cb;
  cb(gtk_range_get_value(range));
}

#if NATIVEAPI_GTK4
void OnDropDownSelectedChanged(GObject* obj, GParamSpec*, gpointer data) {
  auto* hook = static_cast<GtkExtControlHook*>(data);
  if (!hook || !hook->int_cb || !GTK_IS_DROP_DOWN(obj)) {
    return;
  }
  const guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(obj));
  auto cb = hook->int_cb;
  cb(selected == GTK_INVALID_LIST_POSITION ? -1 : static_cast<int>(selected));
}
#else
void OnComboBoxChanged(GtkComboBox* combo, gpointer data) {
  auto* hook = static_cast<GtkExtControlHook*>(data);
  if (!hook || !hook->int_cb || !GTK_IS_COMBO_BOX(combo)) {
    return;
  }
  auto cb = hook->int_cb;
  cb(static_cast<int>(gtk_combo_box_get_active(combo)));
}
#endif

struct ProgressPulseState {
  GtkWidget* widget = nullptr;
  guint source_id = 0;
};

gboolean PulseProgressBar(gpointer data) {
  auto* state = static_cast<ProgressPulseState*>(data);
  if (!state || !state->widget || !GTK_IS_PROGRESS_BAR(state->widget)) {
    return G_SOURCE_REMOVE;
  }
  gtk_progress_bar_pulse(GTK_PROGRESS_BAR(state->widget));
  return G_SOURCE_CONTINUE;
}

void DestroyProgressPulseState(gpointer data) {
  auto* state = static_cast<ProgressPulseState*>(data);
  if (!state) {
    return;
  }
  if (state->source_id != 0) {
    g_source_remove(state->source_id);
    state->source_id = 0;
  }
  state->widget = nullptr;
  delete state;
}

}  // namespace

namespace detail {

// ---------------------------------------------------------------------------
// Toggle (GtkSwitch)
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeToggle(bool is_checked) {
  GtkWidget* sw = gtk_switch_new();
  if (sw) {
    gtk_switch_set_active(GTK_SWITCH(sw), is_checked ? TRUE : FALSE);
  }
  return Adopt(sw);
}

void ApplyNativeToggleChecked(ViewInternal::Impl& impl, bool is_checked) {
  GtkWidget* widget = impl.platform ? impl.platform->widget : nullptr;
  if (widget && GTK_IS_SWITCH(widget)) {
    gtk_switch_set_active(GTK_SWITCH(widget), is_checked ? TRUE : FALSE);
  }
}

void HookNativeToggle(ViewInternal::Impl& impl, std::function<void(bool)> on_change) {
  GtkWidget* widget = impl.platform ? impl.platform->widget : nullptr;
  if (!widget || !GTK_IS_SWITCH(widget)) {
    return;
  }
  ClearHook(widget);
  if (!on_change) {
    return;
  }
  auto* hook = new GtkExtControlHook();
  hook->widget = widget;
  hook->bool_cb = std::move(on_change);
  hook->signal_id =
      g_signal_connect(widget, "notify::active", G_CALLBACK(OnToggleActiveChanged), hook);
  g_object_set_data_full(G_OBJECT(widget), kExtControlHookKey, hook, DestroyGtkExtControlHook);
}

// ---------------------------------------------------------------------------
// Checkbox (GtkCheckButton)
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeCheckbox(const std::string& text, bool is_checked) {
  GtkWidget* cb = gtk_check_button_new_with_label(text.c_str());
  if (cb) {
#if NATIVEAPI_GTK4
    gtk_check_button_set_active(GTK_CHECK_BUTTON(cb), is_checked ? TRUE : FALSE);
#else
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(cb), is_checked ? TRUE : FALSE);
#endif
  }
  return Adopt(cb);
}

void ApplyNativeCheckboxText(ViewInternal::Impl& impl, const std::string& text) {
  GtkWidget* widget = impl.platform ? impl.platform->widget : nullptr;
  if (!widget) {
    return;
  }
#if NATIVEAPI_GTK4
  if (GTK_IS_CHECK_BUTTON(widget)) {
    gtk_check_button_set_label(GTK_CHECK_BUTTON(widget), text.c_str());
  }
#else
  if (GTK_IS_BUTTON(widget)) {
    gtk_button_set_label(GTK_BUTTON(widget), text.c_str());
  }
#endif
}

void ApplyNativeCheckboxChecked(ViewInternal::Impl& impl, bool is_checked) {
  GtkWidget* widget = impl.platform ? impl.platform->widget : nullptr;
  if (!widget) {
    return;
  }
#if NATIVEAPI_GTK4
  if (GTK_IS_CHECK_BUTTON(widget)) {
    gtk_check_button_set_active(GTK_CHECK_BUTTON(widget), is_checked ? TRUE : FALSE);
  }
#else
  if (GTK_IS_TOGGLE_BUTTON(widget)) {
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(widget), is_checked ? TRUE : FALSE);
  }
#endif
}

void HookNativeCheckbox(ViewInternal::Impl& impl, std::function<void(bool)> on_change) {
  GtkWidget* widget = impl.platform ? impl.platform->widget : nullptr;
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return;
  }
#if NATIVEAPI_GTK4
  if (!GTK_IS_CHECK_BUTTON(widget)) {
    return;
  }
#else
  if (!GTK_IS_TOGGLE_BUTTON(widget)) {
    return;
  }
#endif
  ClearHook(widget);
  if (!on_change) {
    return;
  }
  auto* hook = new GtkExtControlHook();
  hook->widget = widget;
  hook->bool_cb = std::move(on_change);
  hook->signal_id = g_signal_connect(widget, "toggled", G_CALLBACK(OnCheckboxToggled), hook);
  g_object_set_data_full(G_OBJECT(widget), kExtControlHookKey, hook, DestroyGtkExtControlHook);
}

// ---------------------------------------------------------------------------
// Slider (GtkScale)
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeSlider(double min_value, double max_value, double value) {
  const double safe_max = max_value > min_value ? max_value : min_value + 1.0;
  const double step = (safe_max - min_value) / 100.0;
  GtkWidget* scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, min_value, safe_max, step);
  if (scale) {
    gtk_scale_set_draw_value(GTK_SCALE(scale), FALSE);
    gtk_range_set_value(GTK_RANGE(scale), value);
  }
  return Adopt(scale);
}

void ApplyNativeSliderRange(ViewInternal::Impl& impl, double min_value, double max_value) {
  GtkWidget* widget = impl.platform ? impl.platform->widget : nullptr;
  if (widget && GTK_IS_RANGE(widget)) {
    const double safe_max = max_value > min_value ? max_value : min_value + 1e-6;
    gtk_range_set_range(GTK_RANGE(widget), min_value, safe_max);
  }
}

void ApplyNativeSliderValue(ViewInternal::Impl& impl, double value) {
  GtkWidget* widget = impl.platform ? impl.platform->widget : nullptr;
  if (widget && GTK_IS_RANGE(widget)) {
    gtk_range_set_value(GTK_RANGE(widget), value);
  }
}

void ApplyNativeSliderStep(ViewInternal::Impl& impl,
                           double step,
                           double min_value,
                           double max_value) {
  GtkWidget* widget = impl.platform ? impl.platform->widget : nullptr;
  if (widget && GTK_IS_RANGE(widget)) {
    const double inc =
        step > 0.0 ? step : (max_value > min_value ? (max_value - min_value) / 100.0 : 0.01);
    gtk_range_set_increments(GTK_RANGE(widget), inc, inc * 5.0);
  }
}

void HookNativeSlider(ViewInternal::Impl& impl, std::function<void(double)> on_change) {
  GtkWidget* widget = impl.platform ? impl.platform->widget : nullptr;
  if (!widget || !GTK_IS_RANGE(widget)) {
    return;
  }
  ClearHook(widget);
  if (!on_change) {
    return;
  }
  auto* hook = new GtkExtControlHook();
  hook->widget = widget;
  hook->double_cb = std::move(on_change);
  hook->signal_id =
      g_signal_connect(widget, "value-changed", G_CALLBACK(OnSliderValueChanged), hook);
  g_object_set_data_full(G_OBJECT(widget), kExtControlHookKey, hook, DestroyGtkExtControlHook);
}

// ---------------------------------------------------------------------------
// Picker (GTK 4 GtkDropDown / GTK 3 GtkComboBoxText)
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativePicker() {
#if NATIVEAPI_GTK4
  GtkStringList* model = gtk_string_list_new(nullptr);
  GtkWidget* dropdown = gtk_drop_down_new(G_LIST_MODEL(model), nullptr);
  if (dropdown) {
    gtk_drop_down_set_selected(GTK_DROP_DOWN(dropdown), GTK_INVALID_LIST_POSITION);
  }
  return Adopt(dropdown);
#else
  GtkWidget* combo = gtk_combo_box_text_new();
  return Adopt(combo);
#endif
}

void ApplyNativePickerItems(ViewInternal::Impl& impl,
                            const std::vector<std::string>& items,
                            int selected_index) {
  GtkWidget* widget = impl.platform ? impl.platform->widget : nullptr;
  if (!widget) {
    return;
  }
#if NATIVEAPI_GTK4
  if (!GTK_IS_DROP_DOWN(widget)) {
    return;
  }
  std::vector<const char*> c_items;
  c_items.reserve(items.size() + 1);
  for (const auto& item : items) {
    c_items.push_back(item.c_str());
  }
  c_items.push_back(nullptr);
  GtkStringList* list = gtk_string_list_new(c_items.data());
  gtk_drop_down_set_model(GTK_DROP_DOWN(widget), G_LIST_MODEL(list));
  g_object_unref(list);
  gtk_drop_down_set_selected(
      GTK_DROP_DOWN(widget),
      selected_index >= 0 ? static_cast<guint>(selected_index) : GTK_INVALID_LIST_POSITION);
#else
  if (!GTK_IS_COMBO_BOX_TEXT(widget)) {
    return;
  }
  gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(widget));
  for (const auto& item : items) {
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(widget), item.c_str());
  }
  gtk_combo_box_set_active(GTK_COMBO_BOX(widget), selected_index);
#endif
}

void ApplyNativePickerSelectedIndex(ViewInternal::Impl& impl, int selected_index) {
  GtkWidget* widget = impl.platform ? impl.platform->widget : nullptr;
  if (!widget) {
    return;
  }
#if NATIVEAPI_GTK4
  if (GTK_IS_DROP_DOWN(widget)) {
    gtk_drop_down_set_selected(
        GTK_DROP_DOWN(widget),
        selected_index >= 0 ? static_cast<guint>(selected_index) : GTK_INVALID_LIST_POSITION);
  }
#else
  if (GTK_IS_COMBO_BOX(widget)) {
    gtk_combo_box_set_active(GTK_COMBO_BOX(widget), selected_index);
  }
#endif
}

void HookNativePicker(ViewInternal::Impl& impl, std::function<void(int)> on_change) {
  GtkWidget* widget = impl.platform ? impl.platform->widget : nullptr;
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return;
  }
#if NATIVEAPI_GTK4
  if (!GTK_IS_DROP_DOWN(widget)) {
    return;
  }
#else
  if (!GTK_IS_COMBO_BOX(widget)) {
    return;
  }
#endif
  ClearHook(widget);
  if (!on_change) {
    return;
  }
  auto* hook = new GtkExtControlHook();
  hook->widget = widget;
  hook->int_cb = std::move(on_change);
#if NATIVEAPI_GTK4
  hook->signal_id =
      g_signal_connect(widget, "notify::selected", G_CALLBACK(OnDropDownSelectedChanged), hook);
#else
  hook->signal_id = g_signal_connect(widget, "changed", G_CALLBACK(OnComboBoxChanged), hook);
#endif
  g_object_set_data_full(G_OBJECT(widget), kExtControlHookKey, hook, DestroyGtkExtControlHook);
}

// ---------------------------------------------------------------------------
// ProgressBar (GtkProgressBar)
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeProgressBar(double value) {
  GtkWidget* bar = gtk_progress_bar_new();
  if (bar) {
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(bar), value);
  }
  return Adopt(bar);
}

void ApplyNativeProgressBarValue(ViewInternal::Impl& impl, double value) {
  GtkWidget* widget = impl.platform ? impl.platform->widget : nullptr;
  if (widget && GTK_IS_PROGRESS_BAR(widget)) {
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(widget), value);
  }
}

void ApplyNativeProgressBarIndeterminate(ViewInternal::Impl& impl, bool is_indeterminate) {
  GtkWidget* widget = impl.platform ? impl.platform->widget : nullptr;
  if (!widget || !GTK_IS_PROGRESS_BAR(widget)) {
    return;
  }
  if (!is_indeterminate) {
    g_object_set_data(G_OBJECT(widget), kProgressPulseTimerKey, nullptr);
    return;
  }
  if (!g_object_get_data(G_OBJECT(widget), kProgressPulseTimerKey)) {
    auto* state = new ProgressPulseState();
    state->widget = widget;
    state->source_id = g_timeout_add(80, PulseProgressBar, state);
    g_object_set_data_full(G_OBJECT(widget), kProgressPulseTimerKey, state,
                           DestroyProgressPulseState);
  }
}

// ---------------------------------------------------------------------------
// Separator (GtkSeparator)
// ---------------------------------------------------------------------------

ViewInternal::NativeControl CreateNativeSeparator(SeparatorOrientation orientation) {
  const GtkOrientation gtk_orientation = orientation == SeparatorOrientation::Vertical
                                             ? GTK_ORIENTATION_VERTICAL
                                             : GTK_ORIENTATION_HORIZONTAL;
  GtkWidget* sep = gtk_separator_new(gtk_orientation);
  return Adopt(sep);
}

void ApplyNativeSeparatorOrientation(ViewInternal::Impl& impl, SeparatorOrientation orientation) {
  GtkWidget* widget = impl.platform ? impl.platform->widget : nullptr;
  if (widget && GTK_IS_ORIENTABLE(widget)) {
    const GtkOrientation gtk_orientation = orientation == SeparatorOrientation::Vertical
                                               ? GTK_ORIENTATION_VERTICAL
                                               : GTK_ORIENTATION_HORIZONTAL;
    gtk_orientable_set_orientation(GTK_ORIENTABLE(widget), gtk_orientation);
  }
}

}  // namespace detail
}  // namespace nativeapi

#endif  // NATIVEAPI_EXCLUDE_VIEW_CONTROLS
